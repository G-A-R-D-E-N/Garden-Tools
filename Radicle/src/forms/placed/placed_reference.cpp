#include "fo4/forms/placed_reference.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <utility>
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "../placed_reference_copy_internal.hpp"

namespace fo4::forms {
namespace {

void write_u32_le(std::vector<std::byte>& data, std::size_t offset, std::uint32_t value) {
  if (offset > data.size() || data.size() - offset < 4) {
    throw PlacedReferenceError("placed-reference DATA payload is truncated");
  }
  data[offset] = std::byte{static_cast<std::uint8_t>(value)};
  data[offset + 1] = std::byte{static_cast<std::uint8_t>(value >> 8)};
  data[offset + 2] = std::byte{static_cast<std::uint8_t>(value >> 16)};
  data[offset + 3] = std::byte{static_cast<std::uint8_t>(value >> 24)};
}

void write_f32_le(std::vector<std::byte>& data, std::size_t offset, float value) {
  write_u32_le(data, offset, std::bit_cast<std::uint32_t>(value));
}

Subrecord* unique_subrecord(Record& record, Signature signature) {
  return fo4::unique_subrecord(record, signature, [&] { throw PlacedReferenceError(record.header.signature.to_string() + " contains duplicate " + signature.to_string() + " subrecords"); });
}

const Group* find_cell_children_group(const Group& group, std::uint32_t label) {
  const Group* found = nullptr;
  const auto visit = [&](const auto& self, const Group& current) -> void {
    if (current.header.group_type == static_cast<std::int32_t>(GroupType::cell_children) &&
        current.header.label_as_u32() == label) {
      if (found != nullptr) {
        throw PlacedReferenceError("duplicate CELL child groups for one cell FormID");
      }
      found = &current;
    }
    for (const auto& child : current.children) {
      const auto* nested = std::get_if<Group>(&child);
      if (nested != nullptr) self(self, *nested);
    }
  };
  visit(visit, group);
  return found;
}

const Group* find_cell_children_group(const Plugin& plugin, const FormKey& cell) {
  const auto label = encode_plugin_record_id(cell, plugin_form_id_context(plugin)).value();
  const Group* found = nullptr;
  for (const auto& group : plugin.groups) {
    const auto* candidate = find_cell_children_group(group, label);
    if (candidate == nullptr) continue;
    if (found != nullptr) {
      throw PlacedReferenceError("duplicate CELL child groups for one cell FormID");
    }
    found = candidate;
  }
  return found;
}

void collect_reference_records(const Plugin& plugin,
                               const Group& group,
                               bool persistent,
                               std::vector<PlacedReferenceView>& out) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      auto decoded = decode_placed_reference(plugin, *record, persistent);
      if (decoded.has_value()) out.push_back(std::move(*decoded));
      continue;
    }
    collect_reference_records(plugin, std::get<Group>(child), persistent, out);
  }
}

}

std::vector<PlacedReferenceView> placed_references_for_cell(
    const Plugin& plugin,
    const FormKey& cell) {
  const auto* children = find_cell_children_group(plugin, cell);
  if (children == nullptr) return {};

  std::vector<PlacedReferenceView> out;
  for (const auto& child : children->children) {
    const auto* group = std::get_if<Group>(&child);
    if (group == nullptr) continue;
    const auto type = static_cast<GroupType>(group->header.group_type);
    if (type == GroupType::cell_persistent_children) {
      collect_reference_records(plugin, *group, true, out);
    } else if (type == GroupType::cell_temporary_children) {
      collect_reference_records(plugin, *group, false, out);
    }
  }
  return out;
}

bool set_placed_reference_transform(
    Plugin& plugin,
    const FormKey& reference,
    const PositionRotation& transform) {
  auto next = plugin;
  assign_record_form_keys(next);

  Record* target = nullptr;
  visit_records(next, [&](Record& record) {
    if (target == nullptr && record.form_key == reference) target = &record;
  });
  if (target == nullptr) return false;
  if (!is_placed_reference_signature(target->header.signature)) {
    throw PlacedReferenceError("transform mutation requires a placed-reference record");
  }
  require_decodable(*target);
  if (!std::isfinite(transform.x) || !std::isfinite(transform.y) || !std::isfinite(transform.z) ||
      !std::isfinite(transform.rx) || !std::isfinite(transform.ry) || !std::isfinite(transform.rz)) {
    throw PlacedReferenceError("placed-reference values must be finite");
  }

  auto* data = unique_subrecord(*target, sig_data);
  if (data == nullptr) {
    throw PlacedReferenceError("placed reference is missing required DATA position/rotation");
  }
  if (data->data.size() != 24) {
    throw PlacedReferenceError("placed reference DATA must be exactly 24 bytes");
  }

  write_f32_le(data->data, 0, transform.x);
  write_f32_le(data->data, 4, transform.y);
  write_f32_le(data->data, 8, transform.z);
  write_f32_le(data->data, 12, transform.rx);
  write_f32_le(data->data, 16, transform.ry);
  write_f32_le(data->data, 20, transform.rz);

  target->original_range.clear();
  target->header.data_size = 0;
  target->uncompressed_size = 0;
  next.original_range.clear();
  plugin = std::move(next);
  return true;
}

}

// --- merged from placed/placed_reference_persistence.cpp ---
namespace fo4::forms {
namespace {

std::optional<FormKey> worldspace_of(const detail::RecordLocation& located) {
  for (std::size_t depth = located.path.size(); depth-- > 1;) {
    if (located.path[depth]->header.group_type != static_cast<std::int32_t>(GroupType::world_children)) continue;
    const auto* world = detail::preceding_record(*located.path[depth - 1], *located.path[depth]);
    if (world == nullptr || world->header.signature != sig_wrld) return std::nullopt;
    return world->form_key;
  }
  return std::nullopt;
}

bool copy_live_cell(Plugin& next, const env::Environment& env, const env::RecordRef& cell) {
  const auto metadata = env.metadata(cell);
  if (metadata.deleted) return false;
  copy_cell_as_override(next, env.plugin(cell.plugin), metadata.form_key);
  return true;
}

bool make_target_cell(Plugin& next, const env::Environment& env, const FormKey& reference, bool persistent) {
  const auto located = detail::locate_record(next, reference);
  const auto world = worldspace_of(located);
  if (!world || located.record == nullptr) return false;
  if (persistent) {
    if (find_persistent_exterior_cell(next, *world) != nullptr) return true;
    if (const auto* top = env.worldspace_top_cell(*world)) return copy_live_cell(next, env, *top);
    create_worldspace_persistent_cell(next, *world, 0);
    return true;
  }
  const auto view = decode_placed_reference(next, *located.record);
  if (!view || !detail::exterior_grid_in_range(view->transform.x) ||
      !detail::exterior_grid_in_range(view->transform.y)) {
    return false;
  }
  const auto x = detail::grid_coordinate(view->transform.x);
  const auto y = detail::grid_coordinate(view->transform.y);
  if (find_exterior_cell(next, *world, x, y) != nullptr) return true;
  for (const auto* cell : env.worldspace_cells(*world)) {
    const auto grid = cell_grid(*cell->record);
    if (grid && grid->first == x && grid->second == y) return copy_live_cell(next, env, *cell);
  }
  create_exterior_cell(next, ExteriorCellCreation{.worldspace = *world, .x = x, .y = y, .editor_id = std::nullopt, .flags = k_exterior_cell_default_flags});
  return true;
}

}

namespace detail {

bool ensure_persistence_target_cell(Plugin& next,
                                    const env::Environment& env,
                                    const FormKey& reference,
                                    bool persistent) {
  try {
    return make_target_cell(next, env, reference, persistent);
  } catch (const CellError&) {
    return false;
  }
}

}

}
