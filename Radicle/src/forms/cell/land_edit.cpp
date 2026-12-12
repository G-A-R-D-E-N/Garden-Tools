#include "fo4/forms/land_edit.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/land/layers.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/core/signature.hpp"
#include "land_normals.hpp"
#include "../placed_reference_copy_internal.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

constexpr std::initializer_list<const char*> k_land_order = {
    "DATA", "VNML", "VHGT", "VCLR", "BTXT", "ATXT", "VTXT"};

struct Refusal {
  LandEditStatus status;
};

std::size_t rank_of(Signature field) {
  std::size_t rank = 0;
  for (const auto* text : k_land_order) {
    if (field == Signature::from_string(text)) return rank;
    ++rank;
  }
  return rank;
}

Subrecord* unique_subrecord(Record& record, Signature field) {
  return fo4::unique_subrecord(record, field, [&] { throw Refusal{LandEditStatus::malformed}; });
}

Subrecord* insertion_point(Record& record, Signature field) {
  const auto target = rank_of(field);
  return std::find_if(record.subrecords.begin(), record.subrecords.end(),
                      [&](const Subrecord& sub) { return rank_of(sub.signature) > target; });
}

void put(Record& record, Signature field, std::vector<std::byte> data) {
  if (auto* existing = unique_subrecord(record, field)) {
    existing->data = std::move(data);
    return;
  }
  Subrecord sub;
  sub.signature = field;
  sub.data = std::move(data);
  record.subrecords.insert(insertion_point(record, field), std::move(sub));
}

std::array<std::byte, 4> label_bytes(std::uint32_t value) {
  return {
      std::byte{static_cast<std::uint8_t>(value)},
      std::byte{static_cast<std::uint8_t>(value >> 8)},
      std::byte{static_cast<std::uint8_t>(value >> 16)},
      std::byte{static_cast<std::uint8_t>(value >> 24)},
  };
}

Group* find_bucket(Group& parent, GroupType type, std::uint32_t label) {
  const auto wanted = static_cast<std::int32_t>(type);
  for (auto& child : parent.children) {
    auto* group = std::get_if<Group>(&child);
    if (group == nullptr || group->header.group_type != wanted) continue;
    if (group->header.label_as_u32() == label) return group;
  }
  return nullptr;
}

Group* ensure_bucket(Group& parent, GroupType type, std::uint32_t label) {
  if (auto* existing = find_bucket(parent, type, label)) return existing;
  Group created;
  created.header.group_type = static_cast<std::int32_t>(type);
  created.header.label = label_bytes(label);
  auto position = parent.children.end();
  return &std::get<Group>(*parent.children.insert(position, std::move(created)));
}

Group* ensure_children_group_after(Group& parent, std::size_t record_index, std::uint32_t label) {
  if (record_index + 1 < parent.children.size()) {
    if (auto* next = std::get_if<Group>(&parent.children[record_index + 1])) {
      if (next->header.group_type == static_cast<std::int32_t>(GroupType::cell_children)) {
        next->header.label = label_bytes(label);
        return next;
      }
    }
  }
  Group created;
  created.header.group_type = static_cast<std::int32_t>(GroupType::cell_children);
  created.header.label = label_bytes(label);
  auto position = parent.children.begin() + static_cast<std::ptrdiff_t>(record_index + 1);
  auto inserted = parent.children.insert(position, std::move(created));
  return &std::get<Group>(*inserted);
}

struct CellLocation {
  Group* parent{nullptr};
  std::size_t index{0};
};

std::optional<CellLocation> find_cell_in(Group& group, const FormKey& cell) {
  for (std::size_t index = 0; index < group.children.size(); ++index) {
    if (auto* record = std::get_if<Record>(&group.children[index])) {
      if (record->header.signature == sig_cell && record->form_key == cell) {
        return CellLocation{&group, index};
      }
      continue;
    }
    if (auto found = find_cell_in(std::get<Group>(group.children[index]), cell)) return found;
  }
  return std::nullopt;
}

std::optional<CellLocation> find_cell(Plugin& plugin, const FormKey& cell) {
  for (auto& group : plugin.groups) {
    if (auto found = find_cell_in(group, cell)) return found;
  }
  return std::nullopt;
}

Record* find_land_in(Group& group) {
  for (auto& child : group.children) {
    if (auto* record = std::get_if<Record>(&child)) {
      if (record->header.signature == sig_land) return record;
      continue;
    }
    if (auto* found = find_land_in(std::get<Group>(child))) return found;
  }
  return nullptr;
}

Record* find_land(Plugin& plugin, const FormKey& cell) {
  const auto location = find_cell(plugin, cell);
  if (!location.has_value() || location->index + 1 >= location->parent->children.size()) {
    return nullptr;
  }
  auto& parent = *location->parent;
  auto* children = std::get_if<Group>(&parent.children[location->index + 1]);
  if (children == nullptr ||
      children->header.group_type != static_cast<std::int32_t>(GroupType::cell_children)) {
    return nullptr;
  }
  return find_land_in(*children);
}

const Subrecord* subrecord_of(const Record& record, Signature field) {
  const Subrecord* found = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != field) continue;
    if (found != nullptr) throw Refusal{LandEditStatus::malformed};
    found = &sub;
  }
  return found;
}

std::optional<land::LandHeightmap> heightmap_of(const Record& land) {
  const auto* vhgt = subrecord_of(land, sig_vhgt);
  if (vhgt == nullptr || vhgt->data.size() != land::k_vhgt_size) return std::nullopt;
  try {
    return land::decode_land_heightmap(vhgt->data);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::set<PluginKey> required_owners(const Plugin& source, const Record& source_land) {
  std::set<PluginKey> owners;
  if (!source.key.filename().empty()) owners.insert(source.key);
  detail::collect_record_link_owners(source, source_land, owners);
  return owners;
}

LandEditStatus copy_land_into_patch(Plugin& next,
                                    const env::Environment& environment,
                                    const FormKey& cell,
                                    const Record& source_land) {
  const auto* source_land_record = environment.cell_landscape(cell);
  if (source_land_record == nullptr) return LandEditStatus::land_missing;
  const auto& source = environment.plugin(source_land_record->plugin);
  const auto source_context = plugin_form_id_context(source);

  if (!find_cell(next, cell).has_value()) {
    const env::RecordRef* source_cell = nullptr;
    for (const auto& version : environment.versions(cell)) {
      if (version.record->header.signature == sig_cell) source_cell = &version;
    }
    if (source_cell == nullptr) return LandEditStatus::land_missing;
    if (copy_cell_as_override(next, environment.plugin(source_cell->plugin), cell) !=
        CellOverrideStatus::inserted) {
      return LandEditStatus::land_missing;
    }
    assign_record_form_keys(next);
  }

  const auto location = find_cell(next, cell);
  if (!location.has_value()) return LandEditStatus::malformed;
  auto& parent = *location->parent;
  const auto local_id = std::get<Record>(parent.children[location->index]).header.form_id.value();
  auto* children = ensure_children_group_after(parent, location->index, local_id);
  if (children == nullptr) return LandEditStatus::malformed;
  auto* bucket = ensure_bucket(*children, GroupType::cell_temporary_children, local_id);
  if (bucket == nullptr) return LandEditStatus::malformed;

  if (find_land_in(*bucket) != nullptr) return LandEditStatus::edited;

  detail::add_missing_masters(next, source, required_owners(source, source_land));
  const auto rebuilt_context = plugin_form_id_context(next);
  bucket->children.emplace_back(detail::copy_record_for_destination(
      source_land, source_land.form_key, source_context, rebuilt_context));
  return LandEditStatus::edited;
}

std::optional<LandEditStatus> cell_status(const fo4::env::Environment& environment, const FormKey& cell) {
  const auto versions = environment.versions(cell);
  const env::RecordRef* winner = nullptr;
  for (const auto& version : versions) {
    if (version.record->header.signature == sig_cell) winner = &version;
  }
  if (winner == nullptr) {
    return versions.empty() ? LandEditStatus::cell_missing : LandEditStatus::not_a_cell;
  }
  if (winner->record->header.flags.is_deleted()) return LandEditStatus::cell_deleted;
  return std::nullopt;
}

struct NeighbourLand {
  FormKey cell;
  land::LandHeightmap heightmap;
  land::HeightGrid heights{};
  std::optional<std::vector<std::byte>> vnml;
};

using Ring = std::array<std::optional<NeighbourLand>, 9>;
using GridRing = std::array<const land::HeightGrid*, 9>;

constexpr std::size_t ring_index(int dx, int dy) {
  return static_cast<std::size_t>((dy + 1) * 3 + dx + 1);
}

std::optional<NeighbourLand> neighbour_land(Plugin& patch,
                                            const env::Environment& environment,
                                            const FormKey& world,
                                            std::int32_t x,
                                            std::int32_t y) {
  try {
    const auto key = env::find_cell_at_grid(environment, world, x, y);
    if (!key.has_value()) return std::nullopt;
    const Record* land = find_land(patch, *key);
    if (land == nullptr) {
      const auto* source = environment.cell_landscape(*key);
      if (source == nullptr || source->record->header.flags.is_deleted()) return std::nullopt;
      land = source->record;
    }
    const auto heightmap = heightmap_of(*land);
    if (!heightmap.has_value()) return std::nullopt;
    NeighbourLand out{*key, *heightmap, land::land_heights(*heightmap), std::nullopt};
    const auto* vnml = subrecord_of(*land, sig_vnml);
    if (vnml != nullptr && vnml->data.size() == land::k_normals_size) out.vnml = vnml->data;
    return out;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

Ring locate_ring(Plugin& patch, const env::Environment& environment, const FormKey& cell) {
  Ring ring;
  try {
    const env::RecordRef* winner = nullptr;
    for (const auto& version : environment.versions(cell)) {
      if (version.record->header.signature == sig_cell) winner = &version;
    }
    if (winner == nullptr) throw std::runtime_error("no winning CELL");
    const auto data = env::decode_cell(environment, *winner);
    std::optional<env::CellGrid> grid = data.grid;
    if (const auto location = find_cell(patch, cell)) {
      const auto patched = cell_grid(std::get<Record>(location->parent->children[location->index]));
      if (patched.has_value()) grid = env::CellGrid{patched->first, patched->second, std::nullopt};
    }
    if (grid.has_value() && data.worldspace.has_value()) {
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
          if (dx == 0 && dy == 0) continue;
          ring[ring_index(dx, dy)] = neighbour_land(patch, environment, *data.worldspace, grid->x + dx, grid->y + dy);
        }
      }
    }
  } catch (const std::exception&) {
    ring = Ring{};
  }
  return ring;
}

const land::HeightGrid* grid_in(const GridRing& grids, int dx, int dy) {
  if (dx < -1 || dx > 1 || dy < -1 || dy > 1) return nullptr;
  return grids[ring_index(dx, dy)];
}

land::BorderHeights borders_at(const GridRing& grids, int dx, int dy) {
  return {grid_in(grids, dx + 1, dy),     grid_in(grids, dx - 1, dy),     grid_in(grids, dx, dy + 1),     grid_in(grids, dx, dy - 1),
          grid_in(grids, dx + 1, dy + 1), grid_in(grids, dx - 1, dy + 1), grid_in(grids, dx + 1, dy - 1), grid_in(grids, dx - 1, dy - 1)};
}

std::vector<std::byte> rebuilt_normals(const Ring& ring,
                                       std::span<const float> heights,
                                       const land::HeightGrid& previous,
                                       const Subrecord* shipped) {
  GridRing grids{};
  for (std::size_t index = 0; index < ring.size(); ++index) {
    if (ring[index]) grids[index] = &ring[index]->heights;
  }
  const auto borders = borders_at(grids, 0, 0);
  const auto computed = land::compute_land_normals(heights, borders);
  const bool keep_shipped = shipped != nullptr && shipped->data.size() == land::k_normals_size;
  const auto changed = land::changed_normal_vertices(previous, borders, heights, borders);
  std::vector<std::byte> out(land::k_normals_size);
  for (std::size_t vertex = 0; vertex < land::k_heightmap_vertices; ++vertex) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const auto at = vertex * 3 + axis;
      out[at] = (changed[vertex] || !keep_shipped)
                    ? static_cast<std::byte>(static_cast<std::uint8_t>(computed[at]))
                    : shipped->data[at];
    }
  }
  return out;
}

struct NeighbourCounts {
  std::size_t updated{0};
  std::size_t skipped{0};
};

bool neighbour_depends_on_change(std::span<const float> heights, const land::HeightGrid& previous, int dx, int dy) {
  constexpr std::size_t side = land::k_heightmap_side;
  const auto range = [](int d) { return d < 0 ? std::pair<std::size_t, std::size_t>{0, 1}
                                              : d > 0 ? std::pair<std::size_t, std::size_t>{side - 2, side - 1}
                                                      : std::pair<std::size_t, std::size_t>{0, side - 1}; };
  const auto [row_low, row_high] = range(dy);
  const auto [column_low, column_high] = range(dx);
  for (auto row = row_low; row <= row_high; ++row) {
    for (auto column = column_low; column <= column_high; ++column) {
      if (heights[row * side + column] != previous[row * side + column]) return true;
    }
  }
  return false;
}

struct PendingNeighbour {
  bool relevant{false};
  land::HeightGrid after{};
  std::optional<land::LandHeightmap> heightmap;
};

NeighbourCounts update_neighbours(Plugin& next,
                                  const env::Environment& environment,
                                  const Ring& ring,
                                  std::span<const float> heights,
                                  const land::HeightGrid& previous) {
  constexpr std::ptrdiff_t side = static_cast<std::ptrdiff_t>(land::k_heightmap_side);
  NeighbourCounts counts;
  land::HeightGrid edited_after{};
  std::copy(heights.begin(), heights.end(), edited_after.begin());
  std::array<PendingNeighbour, 9> pending;
  GridRing before{};
  GridRing after{};
  before[ring_index(0, 0)] = &previous;
  after[ring_index(0, 0)] = &edited_after;

  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      if (dx == 0 && dy == 0) continue;
      const auto index = ring_index(dx, dy);
      const bool depends = neighbour_depends_on_change(heights, previous, dx, dy);
      if (!ring[index]) {
        if (depends) ++counts.skipped;
        continue;
      }
      const auto& land = *ring[index];
      auto& item = pending[index];
      item.after = land.heights;
      before[index] = &land.heights;
      after[index] = &item.after;
      if (!depends) continue;
      item.relevant = true;
      bool shared_changed = false;
      for (std::ptrdiff_t row = 0; row < side; ++row) {
        for (std::ptrdiff_t column = 0; column < side; ++column) {
          const auto edited_row = row + (side - 1) * dy;
          const auto edited_column = column + (side - 1) * dx;
          if (edited_row < 0 || edited_row >= side || edited_column < 0 || edited_column >= side) continue;
          const auto from = static_cast<std::size_t>(edited_row * side + edited_column);
          if (heights[from] == previous[from]) continue;
          item.after[static_cast<std::size_t>(row * side + column)] = heights[from];
          shared_changed = true;
        }
      }
      if (shared_changed) {
        item.heightmap = land::make_land_heightmap(item.after, land.heightmap);
        if (!item.heightmap.has_value()) {
          item.after = land.heights;
          item.relevant = false;
          ++counts.skipped;
        }
      }
    }
  }

  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      const auto index = ring_index(dx, dy);
      if (!pending[index].relevant) continue;
      const auto& land = *ring[index];
      const auto& item = pending[index];
      std::optional<std::vector<std::byte>> vnml;
      if (land.vnml) {
        const auto after_borders = borders_at(after, dx, dy);
        const auto changed = land::changed_normal_vertices(land.heights, borders_at(before, dx, dy), item.after, after_borders);
        const auto computed = land::compute_land_normals(item.after, after_borders);
        vnml = *land.vnml;
        for (std::size_t vertex = 0; vertex < land::k_heightmap_vertices; ++vertex) {
          if (!changed[vertex]) continue;
          for (std::size_t axis = 0; axis < 3; ++axis) {
            (*vnml)[vertex * 3 + axis] = static_cast<std::byte>(static_cast<std::uint8_t>(computed[vertex * 3 + axis]));
          }
        }
      }
      const bool vnml_differs = vnml.has_value() && *vnml != *land.vnml;
      const bool vhgt_differs = item.heightmap.has_value() && *item.heightmap != land.heightmap;
      if (!vnml_differs && !vhgt_differs) continue;

      auto trial = next;
      try {
        if (find_land(trial, land.cell) == nullptr) {
          const auto* source = environment.cell_landscape(land.cell);
          if (source == nullptr || source->record->header.flags.is_deleted() ||
              copy_land_into_patch(trial, environment, land.cell, *source->record) != LandEditStatus::edited) {
            ++counts.skipped;
            continue;
          }
          assign_record_form_keys(trial);
        }
        auto* record = find_land(trial, land.cell);
        if (record == nullptr) {
          ++counts.skipped;
          continue;
        }
        if (vnml_differs) put(*record, sig_vnml, *vnml);
        if (vhgt_differs) {
          const auto bytes = land::encode_land_heightmap(*item.heightmap);
          put(*record, sig_vhgt, std::vector<std::byte>(bytes.begin(), bytes.end()));
        }
        fo4::detail::mark_record_modified(trial, *record);
        next = std::move(trial);
        ++counts.updated;
      } catch (const Refusal&) {
        ++counts.skipped;
      } catch (const std::exception&) {
        ++counts.skipped;
      }
    }
  }
  return counts;
}

}

namespace {

LandEditResult write_land(Plugin& patch,
                          const fo4::env::Environment& environment,
                          const FormKey& cell,
                          const land::LandHeightmap& heightmap,
                          std::span<const float> heights) {
  if (!std::isfinite(heightmap.offset)) return {LandEditStatus::invalid_value, {}};
  if (const auto status = cell_status(environment, cell)) return {*status, {}};

  auto next = patch;
  assign_record_form_keys(next);
  std::string copied_from;
  NeighbourCounts counts;

  try {
    if (find_land(next, cell) == nullptr) {
      const auto* source_land = environment.cell_landscape(cell);
      if (source_land == nullptr || source_land->record->header.flags.is_deleted()) {
        return {LandEditStatus::land_missing, {}};
      }
      copied_from = std::string(environment.plugin(source_land->plugin).key.filename());
      const auto status = copy_land_into_patch(next, environment, cell, *source_land->record);
      if (status != LandEditStatus::edited) return {status, {}};
      assign_record_form_keys(next);
    }

    auto* land = find_land(next, cell);
    if (land == nullptr) return {LandEditStatus::malformed, {}};
    const auto bytes = land::encode_land_heightmap(heightmap);
    land::HeightGrid previous{};
    Ring ring;
    if (!heights.empty()) {
      previous = land::land_heights(heightmap_of(*land).value_or(heightmap));
      ring = locate_ring(next, environment, cell);
      put(*land, sig_vnml, rebuilt_normals(ring, heights, previous, unique_subrecord(*land, sig_vnml)));
    }
    put(*land, sig_vhgt, std::vector<std::byte>(bytes.begin(), bytes.end()));
    fo4::detail::mark_record_modified(next, *land);
    if (!heights.empty()) counts = update_neighbours(next, environment, ring, heights, previous);
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  } catch (const std::exception&) {
    return {LandEditStatus::malformed, {}};
  }

  patch = std::move(next);
  return {LandEditStatus::edited, std::move(copied_from), counts.updated, counts.skipped};
}

}

LandEditResult edit_land_heightmap(Plugin& patch,
                                   const fo4::env::Environment& environment,
                                   const FormKey& cell,
                                   const land::LandHeightmap& heightmap) {
  return write_land(patch, environment, cell, heightmap, {});
}

LandEditResult edit_land_heights(Plugin& patch,
                                 const fo4::env::Environment& environment,
                                 const FormKey& cell,
                                 std::span<const float> heights) {
  if (heights.size() != land::k_heightmap_vertices) return {LandEditStatus::invalid_value, {}};

  if (const auto status = cell_status(environment, cell)) return {*status, {}};

  std::optional<land::LandHeightmap> original;
  try {
    if (const auto* land = find_land(patch, cell)) {
      original = heightmap_of(*land);
      if (!original.has_value()) return {LandEditStatus::malformed, {}};
    } else {
      const auto* source_land = environment.cell_landscape(cell);
      if (source_land == nullptr || source_land->record->header.flags.is_deleted()) {
        return {LandEditStatus::land_missing, {}};
      }
      original = heightmap_of(*source_land->record);
      if (!original.has_value()) return {LandEditStatus::malformed, {}};
    }
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  }

  const auto rebuilt = land::make_land_heightmap(heights, *original);
  if (!rebuilt.has_value()) return {LandEditStatus::invalid_value, {}};
  return write_land(patch, environment, cell, *rebuilt, heights);
}

namespace {

constexpr Signature sig_vclr = Signature::from_string("VCLR");
constexpr Signature sig_atxt = Signature::from_string("ATXT");
constexpr Signature sig_vtxt = Signature::from_string("VTXT");
constexpr Signature sig_ltex = Signature::from_string("LTEX");
constexpr std::uint32_t k_flag_colors = 0x2;
constexpr std::uint32_t k_flag_layers = 0x4;
constexpr std::uint16_t k_base_layer = 0xFFFF;

std::vector<std::byte> layer_header(std::uint32_t texture, std::uint8_t quadrant, std::uint16_t layer) {
  std::vector<std::byte> out(8);
  binary::raw::write_u32(out, 0, texture);
  binary::raw::write_u8(out, 4, quadrant);
  binary::raw::write_u16(out, 6, layer);
  return out;
}

std::vector<std::byte> alpha_payload(const std::vector<float>& alpha) {
  std::vector<std::byte> out;
  for (std::size_t cell = 0; cell < alpha.size(); ++cell) {
    if (alpha[cell] == 0.0f) continue;
    const auto at = out.size();
    out.resize(at + 8);
    binary::raw::write_u16(out, at, static_cast<std::uint16_t>(cell));
    binary::raw::write_f32(out, at + 4, alpha[cell]);
  }
  return out;
}

bool visible_layer(const LandPaintLayer& layer) {
  return layer.base || std::any_of(layer.alpha.begin(), layer.alpha.end(), [](float value) { return value != 0.0f; });
}

void validate_paint(const LandPaint& paint) {
  if (paint.colors && paint.colors->size() != land::k_land_color_size) throw Refusal{LandEditStatus::invalid_value};
  if (!paint.layers) return;
  std::array<int, 4> bases{};
  for (const auto& layer : *paint.layers) {
    if (layer.quadrant > 3) throw Refusal{LandEditStatus::invalid_value};
    if (layer.base) {
      if (++bases[layer.quadrant] > 1) throw Refusal{LandEditStatus::invalid_value};
      continue;
    }
    if (layer.alpha.empty()) continue;  // no alpha = invisible layer, dropped on write
    if (layer.alpha.size() != k_land_alpha_cells) throw Refusal{LandEditStatus::invalid_value};
    for (const float value : layer.alpha) {
      if (!std::isfinite(value) || value < 0.0f || value > 1.0f) throw Refusal{LandEditStatus::invalid_value};
    }
  }
}

void require_land_textures(Plugin& next, const fo4::env::Environment& environment, const LandPaint& paint) {
  if (!paint.layers) return;
  for (const auto& layer : *paint.layers) {
    if (!visible_layer(layer) || layer.texture.owner().empty()) continue;
    if (layer.texture.owner() == next.key) {
      const auto* local = find_record(next, layer.texture);
      if (local == nullptr || local->header.signature != sig_ltex) throw Refusal{LandEditStatus::texture_invalid};
      continue;
    }
    const auto* winner = environment.winner(layer.texture);
    if (winner == nullptr || winner->record->header.signature != sig_ltex) {
      throw Refusal{LandEditStatus::texture_invalid};
    }
    detail::add_missing_masters(next, environment.plugin(winner->plugin), {layer.texture.owner()});
  }
}

using QuadrantTextures = std::array<std::set<FormKey>, 4>;

void add_existing_textures(const Record& land, const PluginFormIdContext& context, QuadrantTextures& out) {
  for (const auto& sub : land.subrecords) {
    if ((sub.signature != sig_btxt && sub.signature != sig_atxt) || sub.data.size() != 8) continue;
    const auto quadrant = std::to_integer<std::uint8_t>(sub.data[4]);
    const auto raw = binary::raw::read_u32(sub.data, 0);
    if (quadrant > 3 || raw == 0) continue;
    FormKey texture;
    try {
      texture = resolve_plugin_link(RawFormId{raw}, context);
    } catch (const FormIdError&) {
      continue;
    }
    out[quadrant].insert(texture);
  }
}

void check_texture_limit(const Plugin& next, const Record& land, const env::RecordRef* source_land,
                         const fo4::env::Environment& environment, const LandPaint& paint) {
  if (!paint.layers) return;
  QuadrantTextures before;
  add_existing_textures(land, plugin_form_id_context(next), before);
  if (source_land != nullptr && source_land->record != nullptr) {
    add_existing_textures(*source_land->record, plugin_form_id_context(environment.plugin(source_land->plugin)),
                          before);
  }
  QuadrantTextures after;
  for (const auto& layer : *paint.layers) {
    if (!visible_layer(layer) || layer.texture.owner().empty()) continue;
    after[layer.quadrant].insert(layer.texture);
  }
  for (std::size_t quadrant = 0; quadrant < after.size(); ++quadrant) {
    if (after[quadrant].size() > k_land_texture_limit && after[quadrant].size() > before[quadrant].size()) {
      throw Refusal{LandEditStatus::texture_limit};
    }
  }
}

void replace_layers(Record& land, const Plugin& next, const std::vector<LandPaintLayer>& layers) {
  const auto context = plugin_form_id_context(next);
  const auto id_of = [&](const LandPaintLayer& layer) -> std::uint32_t {
    if (layer.texture.owner().empty()) return 0;
    return static_cast<std::uint32_t>(encode_plugin_form_id(layer.texture, context).value());
  };
  std::erase_if(static_cast<std::vector<Subrecord>&>(land.subrecords), [](const Subrecord& sub) {
    return sub.signature == sig_btxt || sub.signature == sig_atxt || sub.signature == sig_vtxt;
  });
  std::vector<Subrecord> block;
  for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) {
    for (const auto& layer : layers) {
      if (layer.base && layer.quadrant == quadrant) {
        block.push_back(Subrecord{sig_btxt, layer_header(id_of(layer), quadrant, k_base_layer), false});
      }
    }
  }
  for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) {
    std::vector<const LandPaintLayer*> ordered;
    for (const auto& layer : layers) {
      if (!layer.base && layer.quadrant == quadrant && visible_layer(layer)) ordered.push_back(&layer);
    }
    std::stable_sort(ordered.begin(), ordered.end(),
                     [](const LandPaintLayer* a, const LandPaintLayer* b) { return a->layer < b->layer; });
    std::uint16_t index = 0;
    for (const auto* layer : ordered) {
      block.push_back(Subrecord{sig_atxt, layer_header(id_of(*layer), quadrant, index++), false});
      block.push_back(Subrecord{sig_vtxt, alpha_payload(layer->alpha), false});
    }
  }
  const auto at = std::find_if(land.subrecords.begin(), land.subrecords.end(),
                               [](const Subrecord& sub) { return rank_of(sub.signature) > rank_of(sig_vtxt); });
  land.subrecords.insert(at, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
}

void add_data_flags(Record& land, std::uint32_t bits) {
  auto* data = unique_subrecord(land, sig_data);
  std::uint32_t flags = 0;
  if (data != nullptr) {
    if (data->data.size() != 4) throw Refusal{LandEditStatus::malformed};
    flags = binary::raw::read_u32(data->data, 0);
  }
  std::vector<std::byte> bytes(4);
  binary::raw::write_u32(bytes, 0, flags | bits);
  put(land, sig_data, std::move(bytes));
}

}

LandEditResult edit_land_paint(Plugin& patch,
                               const fo4::env::Environment& environment,
                               const FormKey& cell,
                               const LandPaint& paint) {
  if (!paint.colors && !paint.layers) return {LandEditStatus::invalid_value, {}};
  if (const auto status = cell_status(environment, cell)) return {*status, {}};

  auto next = patch;
  assign_record_form_keys(next);
  std::string copied_from;
  try {
    validate_paint(paint);
    if (find_land(next, cell) == nullptr) {
      const auto* source_land = environment.cell_landscape(cell);
      if (source_land == nullptr || source_land->record->header.flags.is_deleted()) {
        return {LandEditStatus::land_missing, {}};
      }
      copied_from = std::string(environment.plugin(source_land->plugin).key.filename());
      const auto status = copy_land_into_patch(next, environment, cell, *source_land->record);
      if (status != LandEditStatus::edited) return {status, {}};
      assign_record_form_keys(next);
    }
    require_land_textures(next, environment, paint);
    assign_record_form_keys(next);

    auto* land = find_land(next, cell);
    if (land == nullptr) return {LandEditStatus::malformed, {}};
    check_texture_limit(next, *land, environment.cell_landscape(cell), environment, paint);
    std::uint32_t bits = 0;
    if (paint.colors) {
      put(*land, sig_vclr, *paint.colors);
      bits |= k_flag_colors;
    }
    if (paint.layers) {
      replace_layers(*land, next, *paint.layers);
      if (find_subrecord(*land, sig_atxt)) bits |= k_flag_layers;
    }
    if (bits != 0) add_data_flags(*land, bits);
    fo4::detail::mark_record_modified(next, *land);
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  } catch (const FormIdError&) {
    return {LandEditStatus::invalid_value, {}};
  } catch (const std::exception&) {
    return {LandEditStatus::malformed, {}};
  }

  patch = std::move(next);
  return {LandEditStatus::edited, std::move(copied_from), 0, 0};
}

std::vector<RawBytes> read_land_hires_heightfield(const Record& land) {
  if (land.header.signature != fo4::sig("LAND")) {
    throw TypedRecordError(land.form_key.to_string() + " is not a LAND");
  }
  std::vector<RawBytes> out;
  for (const auto& sub : land.subrecords) {
    if (sub.signature == fo4::sig("MPCD")) out.emplace_back(sub.data.begin(), sub.data.end());
  }
  return out;
}

std::vector<Subrecord> encode_land_hires_heightfield(const std::vector<RawBytes>& payloads) {
  std::vector<Subrecord> out;
  for (const auto& payload : payloads) out.push_back(make_subrecord(fo4::sig("MPCD"), payload));
  return out;
}

}
