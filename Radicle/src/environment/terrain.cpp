#include "record_reader.hpp"

#include "fo4/environment/terrain.hpp"
#include "fo4/land/heightmap.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/environment/cell_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

// --- merged from src/environment/terrain.cpp ---
namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::size_t k_vhgt_size = 4 + k_land_vertices + 3;
constexpr std::size_t k_vertex3_size = k_land_vertices * 3;
constexpr std::size_t k_quadrant_span = (k_land_grid - 1) / 2;
constexpr std::size_t k_alpha_cells = k_land_alpha_grid * k_land_alpha_grid;

using AlphaGrid = std::array<float, k_alpha_cells>;
using VertexGrid = std::array<float, k_land_vertices>;
using TextureKey = std::optional<FormKey>;

std::optional<std::string_view> cstring(const Reader& reader, const Subrecord& sub) {
  const auto nul = std::find(sub.data.begin(), sub.data.end(), std::byte{0});
  if (nul == sub.data.end()) reader.fail(sub.signature, "is not NUL-terminated");
  const auto* begin = reinterpret_cast<const char*>(sub.data.data());
  return std::string_view{begin, static_cast<std::size_t>(nul - sub.data.begin())};
}

void require_signature(const RecordRef& ref, Signature expected) {
  if (ref.record == nullptr || ref.record->header.signature != expected) {
    throw WorldDecodeError("expected a " + expected.to_string() + " record");
  }
}

template <typename T>
T load_value(std::span<const std::byte> bytes, std::size_t offset) {
  T value{};
  std::memcpy(&value, bytes.data() + offset, sizeof(T));
  return value;
}

std::optional<FormKey> present_texture(const FormKey& texture) {
  if (texture.owner().empty()) return std::nullopt;
  return texture;
}

std::optional<FormKey> first_base_texture(const LandscapeData& land, std::uint8_t quadrant) {
  for (const auto& layer : land.layers) {
    if (layer.base && layer.quadrant == quadrant) return present_texture(layer.texture);
  }
  return std::nullopt;
}

AlphaGrid decode_alpha_grid(std::span<const std::byte> vtxt) {
  AlphaGrid grid{};
  for (std::size_t off = 0; off + k_land_alpha_entry_size <= vtxt.size(); off += k_land_alpha_entry_size) {
    const auto position = load_value<std::uint16_t>(vtxt, off);
    const auto opacity = load_value<float>(vtxt, off + 4);
    const std::size_t row = position / k_land_alpha_grid;
    const std::size_t col = position % k_land_alpha_grid;
    const float weight = opacity > 1.0f ? opacity * 0.01f : opacity;
    if (row < k_land_alpha_grid) grid[row * k_land_alpha_grid + col] = std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
  }
  return grid;
}

template <typename Grid>
Grid& slot(std::vector<std::pair<TextureKey, Grid>>& items, const TextureKey& key) {
  for (auto& item : items) {
    if (item.first == key) return item.second;
  }
  items.emplace_back(key, Grid{});
  return items.back().second;
}

std::vector<std::pair<TextureKey, AlphaGrid>> layered_quadrant(const LandscapeData& land, std::uint8_t quadrant) {
  std::vector<std::pair<TextureKey, AlphaGrid>> weights;
  for (const auto& layer : land.layers) {
    if (layer.base || layer.quadrant != quadrant || layer.alpha.empty()) continue;
    auto& own = slot(weights, present_texture(layer.texture));
    const auto alpha = decode_alpha_grid(layer.alpha);
    for (std::size_t i = 0; i < k_alpha_cells; ++i) own[i] += alpha[i];
  }
  auto& ground = slot(weights, first_base_texture(land, quadrant));
  for (std::size_t i = 0; i < k_alpha_cells; ++i) {
    float total = 0.0f;
    for (const auto& entry : weights) total += entry.second[i];
    ground[i] += std::max(1.0f - total, 0.0f);
    if (total <= 1.0f) continue;
    for (auto& entry : weights) entry.second[i] /= total;
  }
  return weights;
}

template <typename Link>
LandscapeData read_landscape(const Record& record, const Link& link) {
  LandscapeData data;
  const auto once = [&](bool present, const Subrecord& sub) {
    if (present) Reader::fail(record, sub.signature, "appears more than once");
  };
  const auto sized = [&](const Subrecord& sub, std::size_t size) {
    if (sub.data.size() != size) Reader::fail(record, sub.signature, "must be " + std::to_string(size) + " bytes");
  };
  std::optional<std::size_t> open_alpha;
  for (const auto& sub : record.subrecords) {
    const auto s = sub.signature;
    if (s == sig("DATA")) {
      once(data.flags.has_value(), sub);
      sized(sub, 4);
      data.flags = Reader::u32(sub, 0);
    } else if (s == sig("VHGT")) {
      once(data.height_offset.has_value(), sub);
      sized(sub, k_vhgt_size);
      data.height_offset = Reader::f32(sub, 0);
      data.heights = std::span<const std::byte>(sub.data).subspan(4, k_land_vertices);
    } else if (s == sig("VNML")) {
      once(!data.normals.empty(), sub);
      sized(sub, k_vertex3_size);
      data.normals = sub.data;
    } else if (s == sig("VCLR")) {
      once(!data.colors.empty(), sub);
      sized(sub, k_vertex3_size);
      data.colors = sub.data;
    } else if (s == sig("BTXT") || s == sig("ATXT")) {
      sized(sub, 8);
      LandLayer layer;
      layer.base = s == sig("BTXT");
      layer.texture = link(sub);
      layer.quadrant = std::to_integer<std::uint8_t>(sub.data[4]);
      layer.layer = Reader::u16(sub, 6);
      if (layer.quadrant > 3) Reader::fail(record, s, "has a quadrant outside 0..3");
      data.layers.push_back(layer);
      if (!layer.base) open_alpha = data.layers.size() - 1;
    } else if (s == sig("VTXT")) {
      if (!open_alpha) {
        Reader::fail(record, s, "does not follow an ATXT header");
      }
      if (sub.data.size() % k_land_alpha_entry_size != 0) {
        Reader::fail(record, s, "must be a multiple of 8 bytes");
      }
      data.layers[*open_alpha].alpha = sub.data;
      open_alpha.reset();
    }
  }
  return data;
}

}

LandscapeData decode_landscape(const Environment& env, const RecordRef& ref) {
  require_signature(ref, sig("LAND"));
  const Reader reader(env, ref);
  return read_landscape(*ref.record, [&](const Subrecord& sub) { return reader.link_at(sub, 0); });
}

LandscapeData decode_landscape(const Plugin& plugin, const Record& land) {
  if (land.header.signature != sig("LAND") || land.undecodable) {
    throw WorldDecodeError("expected a decodable LAND record");
  }
  const auto context = plugin_form_id_context(plugin);
  return read_landscape(land, [&](const Subrecord& sub) {
    return resolve_plugin_link(RawFormId{Reader::u32(sub, 0)}, context);
  });
}

std::optional<FormKey> decode_landscape_texture_set(const Environment& env, const RecordRef& ref) {
  require_signature(ref, sig("LTEX"));
  return Reader(env, ref).link(sig("TNAM"));
}

TextureSetData decode_texture_set(const Environment& env, const RecordRef& ref) {
  require_signature(ref, sig("TXST"));
  const Reader reader(env, ref);
  TextureSetData data;
  static constexpr std::array<Signature, 8> k_slots{
      sig("TX00"), sig("TX01"), sig("TX02"), sig("TX03"),
      sig("TX04"), sig("TX05"), sig("TX06"), sig("TX07"),
  };
  for (std::size_t slot = 0; slot < k_slots.size(); ++slot) {
    if (const auto* sub = reader.unique(k_slots[slot])) data.textures[slot] = cstring(reader, *sub);
  }
  if (const auto* sub = reader.unique(sig("MNAM"))) data.material = cstring(reader, *sub);
  if (const auto* sub = reader.sized(sig("DNAM"), 2)) data.flags = Reader::u16(*sub, 0);
  if (const auto* sub = reader.unique(sig("DODT"))) {
    if (sub->data.size() < 16) reader.fail(sub->signature, "is shorter than its width/height members");
    DecalData decal;
    std::array<std::optional<float>*, 6> members{&decal.min_width, &decal.max_width,
                                                 &decal.min_height, &decal.max_height,
                                                 &decal.depth, &decal.shininess};
    for (std::size_t i = 0; i < members.size() && (i + 1) * 4 <= sub->data.size(); ++i) {
      *members[i] = Reader::f32(*sub, i * 4);
    }
    data.decal = decal;
  }
  return data;
}

std::optional<std::string_view> landscape_texture_diffuse(const Environment& env, const FormKey& ltex) {
  const auto* land_texture = env.winner(ltex);
  if (land_texture == nullptr) return std::nullopt;
  const auto set = decode_landscape_texture_set(env, *land_texture);
  if (!set || set->owner().empty()) return std::nullopt;
  const auto* texture_set = env.winner(*set);
  if (texture_set == nullptr) return std::nullopt;
  const auto diffuse = decode_texture_set(env, *texture_set).textures[0];
  if (!diffuse || diffuse->empty()) return std::nullopt;
  return diffuse;
}

std::optional<LandHeightGrid> decode_land_heights(const LandscapeData& land) {
  if (!land.height_offset || land.heights.size() != k_land_vertices) return std::nullopt;
  if (!std::isfinite(*land.height_offset)) return std::nullopt;
  fo4::land::LandHeightmap heightmap;
  heightmap.offset = *land.height_offset;
  for (std::size_t index = 0; index < k_land_vertices; ++index) {
    heightmap.deltas[index] = static_cast<std::int8_t>(std::to_integer<std::uint8_t>(land.heights[index]));
  }
  LandHeightGrid grid;
  grid.base = heightmap.offset;
  grid.heights = fo4::land::land_heights(heightmap);
  for (const auto height : grid.heights) {
    if (!std::isfinite(height)) return std::nullopt;
  }
  return grid;
}

std::vector<LandLayerGrid> decode_land_layers(const LandscapeData& land) {
  std::vector<LandLayerGrid> out;
  for (const auto& layer : land.layers) {
    LandLayerGrid grid{layer.base, layer.quadrant, layer.layer, present_texture(layer.texture), std::nullopt};
    if (!layer.base && !layer.alpha.empty()) grid.alpha = decode_alpha_grid(layer.alpha);
    out.push_back(std::move(grid));
  }
  return out;
}

std::vector<LandLayerAlpha> decode_layer_alpha(const LandscapeData& land) {
  std::vector<LandLayerAlpha> out;
  for (auto& layer : decode_land_layers(land)) {
    if (layer.alpha) out.push_back({layer.quadrant, layer.layer, std::move(layer.texture), *layer.alpha});
  }
  return out;
}

LandVertexWeights blend_cell_weights(const LandscapeData& land) {
  std::vector<std::pair<TextureKey, VertexGrid>> sums;
  std::array<std::uint32_t, k_land_vertices> counts{};
  for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) {
    const std::size_t x0 = (quadrant & 1) * k_quadrant_span;
    const std::size_t y0 = (quadrant >> 1) * k_quadrant_span;
    for (const auto& [texture, weights] : layered_quadrant(land, quadrant)) {
      auto& sum = slot(sums, texture);
      for (std::size_t y = 0; y < k_land_alpha_grid; ++y) {
        for (std::size_t x = 0; x < k_land_alpha_grid; ++x) {
          sum[(y0 + y) * k_land_grid + x0 + x] += weights[y * k_land_alpha_grid + x];
        }
      }
    }
    for (std::size_t y = 0; y < k_land_alpha_grid; ++y) {
      for (std::size_t x = 0; x < k_land_alpha_grid; ++x) {
        ++counts[(y0 + y) * k_land_grid + x0 + x];
      }
    }
  }
  LandVertexWeights out;
  for (std::uint8_t quadrant = 0; quadrant < 4; ++quadrant) {
    out.base[quadrant] = first_base_texture(land, quadrant);
  }
  for (auto& [texture, sum] : sums) {
    for (std::size_t i = 0; i < k_land_vertices; ++i) sum[i] /= static_cast<float>(counts[i]);
    if (texture) out.layers.emplace_back(*texture, sum);
  }
  return out;
}

}

namespace fo4 {
namespace {

using detail::locate_mutable_record;
using detail::mark_record_modified;

constexpr Signature k_land = Signature::from_string("LAND");
constexpr Signature k_vhgt = Signature::from_string("VHGT");
constexpr Signature k_vnml = Signature::from_string("VNML");
constexpr Signature k_vclr = Signature::from_string("VCLR");
constexpr std::size_t k_vertex_vector_bytes = fo4::env::k_land_vertices * 3;
constexpr Signature k_btxt = Signature::from_string("BTXT");
constexpr Signature k_atxt = Signature::from_string("ATXT");
constexpr Signature k_vtxt = Signature::from_string("VTXT");
constexpr Signature k_ltex = Signature::from_string("LTEX");
constexpr Signature k_data = Signature::from_string("DATA");
constexpr std::uint16_t k_max_alpha_layer = 11;
constexpr Signature k_vtex = Signature::from_string("VTEX");
constexpr std::size_t k_quadrants = 4;
constexpr std::size_t k_texture_layer_bytes = 8;
constexpr std::size_t k_alpha_cells = fo4::env::k_land_alpha_grid * fo4::env::k_land_alpha_grid;

void push_little(std::vector<std::byte>& out, std::uint32_t value, std::size_t width) {
  for (std::size_t byte = 0; byte < width; ++byte) {
    out.push_back(std::byte{static_cast<std::uint8_t>((value >> (8 * byte)) & 0xFFu)});
  }
}

void push_float(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  push_little(out, bits, sizeof(bits));
}

std::optional<LandMutationStatus> texture_problem(const Plugin& plugin, const FormKey& texture) {
  if (texture.owner().empty()) return LandMutationStatus::texture_missing;
  if (texture.owner() == plugin.key) {
    const auto* local = find_record(plugin, texture);
    if (local == nullptr || local->header.signature != k_ltex) return LandMutationStatus::texture_mismatch;
  }
  return std::nullopt;
}

std::vector<std::byte> texture_layer_payload(const Plugin& plugin,
                                             const FormKey& texture,
                                             std::uint8_t quadrant,
                                             std::uint16_t layer) {
  std::vector<std::byte> out;
  out.reserve(k_texture_layer_bytes);
  push_little(out, static_cast<std::uint32_t>(encode_plugin_form_id(texture, plugin_form_id_context(plugin)).value()), 4);
  out.push_back(std::byte{quadrant});
  out.push_back(std::byte{0});
  push_little(out, layer, 2);
  return out;
}

std::vector<std::byte> alpha_entries(std::span<const float> alpha) {
  std::vector<std::byte> out;
  for (std::size_t cell = 0; cell < k_alpha_cells; ++cell) {
    if (alpha[cell] == 0.0f) continue;
    push_little(out, static_cast<std::uint32_t>(cell), 2);
    push_little(out, 0, 2);
    push_float(out, alpha[cell]);
  }
  return out;
}

bool alpha_values_valid(std::span<const float> alpha) {
  return std::all_of(alpha.begin(), alpha.end(), [](float value) {
    return std::isfinite(value) && value >= 0.0f && value <= 1.0f;
  });
}

std::size_t count_subrecords(const std::vector<Subrecord>& subs, Signature signature, std::size_t end) {
  std::size_t count = 0;
  for (std::size_t at = 0; at < end; ++at) {
    if (subs[at].signature == signature) ++count;
  }
  return count;
}

std::size_t vtex_position(const std::vector<Subrecord>& subs) {
  for (std::size_t at = 0; at < subs.size(); ++at) {
    if (subs[at].signature == k_vtex) return at;
  }
  return subs.size();
}

std::size_t first_subrecord(const Record& record, Signature signature) {
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature == signature) return at;
  }
  return record.subrecords.size();
}

LandMutationStatus land_record_status(Plugin& plugin, const FormKey& key, Record*& record) {
  record = locate_mutable_record(plugin, key);
  if (record == nullptr) return LandMutationStatus::record_missing;
  if (record->header.signature != k_land) return LandMutationStatus::record_mismatch;
  return LandMutationStatus::updated;
}

// The game's reload path skips BTXT and ATXT without this bit.
constexpr std::byte k_layer_data_flag{0x4};

// True when the record changed.
bool set_land_data_flags(Record& record, std::byte bits) {
  const std::size_t at = first_subrecord(record, k_data);
  if (at == record.subrecords.size()) {
    record.subrecords.insert(record.subrecords.begin(), Subrecord{k_data, {bits, std::byte{0}, std::byte{0}, std::byte{0}}, false});
    return true;
  }
  auto& data = record.subrecords[at].data;
  if (data.size() == 4 && (data[0] & bits) == bits) return false;
  data.resize(4);
  data[0] |= bits;
  return true;
}

LandMutationStatus replace_vertex_vectors(Plugin& plugin,
                                          const FormKey& key,
                                          Signature signature,
                                          std::span<const std::byte> bytes) {
  Record* record = nullptr;
  if (const auto status = land_record_status(plugin, key, record);
      status != LandMutationStatus::updated) {
    return status;
  }
  if (bytes.size() != k_vertex_vector_bytes) return LandMutationStatus::size_mismatch;
  const std::size_t at = first_subrecord(*record, signature);
  if (at == record->subrecords.size()) return LandMutationStatus::subrecord_missing;
  std::vector<std::byte> payload(bytes.begin(), bytes.end());
  const auto flag = signature == k_vclr ? std::byte{0x2} : std::byte{0x1};
  if (record->subrecords[at].data == payload) {
    if (!set_land_data_flags(*record, flag)) return LandMutationStatus::unchanged;
  } else {
    record->subrecords[at].data = std::move(payload);
    set_land_data_flags(*record, flag);
  }
  mark_record_modified(plugin, *record);
  return LandMutationStatus::updated;
}

}

LandMutationStatus set_land_heights(Plugin& plugin,
                                    const FormKey& key,
                                    std::span<const float> heights) {
  Record* record = nullptr;
  if (const auto status = land_record_status(plugin, key, record);
      status != LandMutationStatus::updated) {
    return status;
  }
  if (heights.size() != fo4::env::k_land_vertices) return LandMutationStatus::size_mismatch;
  for (const float height : heights) {
    if (!std::isfinite(height)) return LandMutationStatus::value_invalid;
  }
  const std::size_t at = first_subrecord(*record, k_vhgt);
  if (at == record->subrecords.size()) return LandMutationStatus::subrecord_missing;

  const auto& current = record->subrecords[at].data;
  const auto exact = [&](const fo4::land::LandHeightmap& candidate) {
    const auto decoded = fo4::land::land_heights(candidate);
    for (std::size_t index = 0; index < decoded.size(); ++index) {
      if (decoded[index] != heights[index]) return false;
    }
    return true;
  };

  const auto heightmap = current.size() == fo4::land::k_vhgt_size
      ? fo4::land::make_land_heightmap(heights, fo4::land::decode_land_heightmap(current))
      : fo4::land::make_land_heightmap(heights, std::round(heights[0] / fo4::land::k_land_height_scale));
  if (!heightmap) return LandMutationStatus::height_out_of_range;
  if (!exact(*heightmap)) return LandMutationStatus::height_unrepresentable;

  auto encoded = fo4::land::encode_land_heightmap(*heightmap);
  if (current.size() == fo4::land::k_vhgt_size) {
    std::copy(current.begin() + 4 + static_cast<std::ptrdiff_t>(fo4::land::k_heightmap_vertices),
              current.end(), encoded.begin() + 4 + static_cast<std::ptrdiff_t>(fo4::land::k_heightmap_vertices));
  }
  std::vector<std::byte> payload(encoded.begin(), encoded.end());
  if (current == payload) {
    if (!set_land_data_flags(*record, std::byte{0x1})) return LandMutationStatus::unchanged;
  } else {
    record->subrecords[at].data = std::move(payload);
    set_land_data_flags(*record, std::byte{0x1});
  }
  mark_record_modified(plugin, *record);
  return LandMutationStatus::updated;
}

LandMutationStatus set_land_normals(Plugin& plugin,
                                    const FormKey& key,
                                    std::span<const std::byte> normals) {
  return replace_vertex_vectors(plugin, key, k_vnml, normals);
}

LandMutationStatus set_land_vertex_colors(Plugin& plugin,
                                          const FormKey& key,
                                          std::span<const std::byte> colors) {
  return replace_vertex_vectors(plugin, key, k_vclr, colors);
}

LandMutationStatus set_land_base_texture(Plugin& plugin,
                                         const FormKey& key,
                                         std::uint8_t quadrant,
                                         const FormKey& texture,
                                         std::uint16_t layer) {
  Record* record = nullptr;
  if (const auto status = land_record_status(plugin, key, record);
      status != LandMutationStatus::updated) {
    return status;
  }
  if (quadrant >= k_quadrants) return LandMutationStatus::quadrant_invalid;
  if (const auto problem = texture_problem(plugin, texture)) return *problem;
  const auto payload = texture_layer_payload(plugin, texture, quadrant, layer);

  auto next = record->subrecords;
  std::size_t at = next.size();
  for (std::size_t index = 0; index < next.size(); ++index) {
    const auto& sub = next[index];
    if (sub.signature == k_btxt && sub.data.size() == k_texture_layer_bytes &&
        sub.data[4] == std::byte{quadrant}) {
      at = index;
      break;
    }
  }
  if (at != next.size()) {
    if (next[at].data == payload) {
      if (!set_land_data_flags(*record, k_layer_data_flag)) return LandMutationStatus::unchanged;
      mark_record_modified(plugin, *record);
      return LandMutationStatus::updated;
    }
    next[at].data = payload;
  } else {
    std::size_t position = vtex_position(next);
    for (std::size_t index = 0; index < next.size(); ++index) {
      if (next[index].signature == k_atxt || next[index].signature == k_vtxt) {
        position = index;
        break;
      }
    }
    next.insert(next.begin() + static_cast<std::ptrdiff_t>(position), Subrecord{k_btxt, payload, false});
  }
  record->subrecords = std::move(next);
  set_land_data_flags(*record, k_layer_data_flag);
  mark_record_modified(plugin, *record);
  return LandMutationStatus::updated;
}

LandMutationStatus add_land_alpha_layer(Plugin& plugin,
                                        const FormKey& key,
                                        std::uint8_t quadrant,
                                        const FormKey& texture,
                                        std::uint16_t layer,
                                        std::span<const float> alpha,
                                        std::size_t* out_index) {
  if (out_index != nullptr) *out_index = 0;
  Record* record = nullptr;
  if (const auto status = land_record_status(plugin, key, record);
      status != LandMutationStatus::updated) {
    return status;
  }
  if (quadrant >= k_quadrants) return LandMutationStatus::quadrant_invalid;
  if (layer > k_max_alpha_layer) return LandMutationStatus::layer_invalid;
  if (alpha.size() != k_alpha_cells) return LandMutationStatus::size_mismatch;
  if (!alpha_values_valid(alpha)) return LandMutationStatus::value_invalid;

  if (std::all_of(alpha.begin(), alpha.end(), [](float value) { return value == 0.0f; })) {
    return LandMutationStatus::value_invalid;
  }
  if (const auto problem = texture_problem(plugin, texture)) return *problem;
  for (const auto& sub : record->subrecords) {
    if (sub.signature != k_atxt || sub.data.size() != k_texture_layer_bytes || sub.data[4] != std::byte{quadrant}) continue;
    const int held = std::to_integer<int>(sub.data[6]) | (std::to_integer<int>(sub.data[7]) << 8);
    if (std::min(held, int{k_max_alpha_layer}) == layer) return LandMutationStatus::layer_exists;
  }

  auto next = record->subrecords;
  std::size_t position = vtex_position(next);
  for (std::size_t index = 0; index < next.size(); ++index) {
    if (next[index].signature == k_atxt || next[index].signature == k_vtxt) position = index + 1;
  }
  const std::size_t index = count_subrecords(next, k_atxt, position);
  next.insert(next.begin() + static_cast<std::ptrdiff_t>(position),
              Subrecord{k_atxt, texture_layer_payload(plugin, texture, quadrant, layer), false});
  next.insert(next.begin() + static_cast<std::ptrdiff_t>(position + 1),
              Subrecord{k_vtxt, alpha_entries(alpha), false});
  record->subrecords = std::move(next);
  set_land_data_flags(*record, k_layer_data_flag);
  mark_record_modified(plugin, *record);
  if (out_index != nullptr) *out_index = index;
  return LandMutationStatus::updated;
}

LandMutationStatus remove_land_alpha_layer(Plugin& plugin, const FormKey& key, std::size_t index) {
  Record* record = nullptr;
  if (const auto status = land_record_status(plugin, key, record);
      status != LandMutationStatus::updated) {
    return status;
  }
  const std::size_t total = count_subrecords(record->subrecords, k_atxt, record->subrecords.size());
  if (total == 0) return LandMutationStatus::subrecord_missing;
  if (index >= total) return LandMutationStatus::index_out_of_range;

  auto next = record->subrecords;
  std::size_t seen = 0;
  std::size_t at = next.size();
  for (std::size_t position = 0; position < next.size(); ++position) {
    if (next[position].signature != k_atxt) continue;
    if (seen == index) {
      at = position;
      break;
    }
    ++seen;
  }
  next.erase(next.begin() + static_cast<std::ptrdiff_t>(at));
  for (std::size_t position = at; position < next.size() && next[position].signature != k_atxt; ++position) {
    if (next[position].signature != k_vtxt) continue;
    next.erase(next.begin() + static_cast<std::ptrdiff_t>(position));
    break;
  }
  record->subrecords = std::move(next);
  mark_record_modified(plugin, *record);
  return LandMutationStatus::updated;
}

}

namespace fo4::env {
namespace {

using detail::Reader;
void model(const Reader& r) {
  r.sized(sig("OBND"), 12);
  if (const auto* sub = r.unique(sig("MODL")); sub && !zstring_view(*sub)) r.fail(sub->signature, "invalid model path");
}

HarvestData harvest(const Reader& r) {
  HarvestData out;
  out.ingredient = r.link(sig("PFIG")); out.sound = r.link(sig("SNAM"));
  if (const auto* sub = r.sized(sig("PFPC"), 4)) {
    std::array<std::uint8_t, 4> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = std::to_integer<std::uint8_t>(sub->data[i]);
    out.seasons = bytes;
  }
  return out;
}

}

std::optional<GrassData> decode_grass(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("GRAS")); model(r);
  const auto* stored = r.unique(sig("DATA"));
  if (!stored) return std::nullopt;
  Subrecord prefix;
  prefix.data.resize(32);
  std::copy_n(stored->data.begin(), std::min(stored->data.size(), prefix.data.size()), prefix.data.begin());
  const auto* sub = &prefix;
  GrassData out;
  out.density = std::to_integer<std::uint8_t>(sub->data[0]);
  out.min_slope = std::to_integer<std::uint8_t>(sub->data[1]);
  out.max_slope = std::to_integer<std::uint8_t>(sub->data[2]);
  out.units_from_water = Reader::u16(*sub, 4); out.water_type = Reader::u32(*sub, 8);
  out.position_range = Reader::f32(*sub, 12); out.height_range = Reader::f32(*sub, 16);
  out.color_range = Reader::f32(*sub, 20); out.wave_period = Reader::f32(*sub, 24);
  out.flags = std::to_integer<std::uint8_t>(sub->data[28]);
  return out;
}

TreeData decode_tree(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("TREE")); model(r);
  TreeData out; out.harvest = harvest(r);
  if (const auto* sub = r.unique(sig("CNAM")); sub && sub->data.size() == 48) {
    std::array<float, 12> values{};
    for (std::size_t i = 0; i < values.size(); ++i) values[i] = Reader::f32(*sub, i * 4);
    out.wind = values;
  }
  return out;
}

FloraData decode_flora(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("FLOR")); model(r);
  FloraData out; out.harvest = harvest(r);
  if (const auto* sub = r.sized(sig("FNAM"), 2)) out.flags = Reader::u16(*sub, 0);
  return out;
}

std::vector<FormKey> decode_landscape_grasses(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("LTEX"));
  std::vector<FormKey> out;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig("GNAM")) continue;
    if (sub.data.size() != 4) r.fail(sub.signature, "grass link must be four bytes");
    out.push_back(r.link_at(sub, 0));
  }
  return out;
}

std::vector<FormKey> landscape_grasses_runtime_view(const Environment& env, const RecordRef& ref) {
  auto links = decode_landscape_grasses(env, ref);
  std::erase_if(links, [](const FormKey& key) { return key.owner().empty(); });
  return links;
}

}

// --- merged from src/environment/cell_terrain.cpp ---
namespace fo4::env {
namespace {

CellTerrainLayer& layer_for(std::vector<CellTerrainLayer>& layers, std::string_view diffuse) {
  for (auto& layer : layers) {
    if (layer.diffuse == diffuse) return layer;
  }
  layers.push_back(CellTerrainLayer{std::string{diffuse}, {}});
  return layers.back();
}

float total_weight(const CellTerrainLayer& layer) {
  float total = 0.0f;
  for (const auto weight : layer.weights) total += weight;
  return total;
}

void normalise(std::vector<CellTerrainLayer>& layers) {
  for (std::size_t vertex = 0; vertex < k_land_vertices; ++vertex) {
    float total = 0.0f;
    for (const auto& layer : layers) total += layer.weights[vertex];
    if (total <= 0.0f) continue;
    for (auto& layer : layers) layer.weights[vertex] /= total;
  }
}

std::vector<CellTerrainLayer> textured_layers(const Environment& env, const LandscapeData& land,
                                              std::size_t max_layers) {
  std::vector<CellTerrainLayer> layers;
  for (const auto& [texture, weights] : blend_cell_weights(land).layers) {
    const auto diffuse = landscape_texture_diffuse(env, texture);
    if (!diffuse) continue;
    auto& layer = layer_for(layers, *diffuse);
    for (std::size_t vertex = 0; vertex < k_land_vertices; ++vertex) layer.weights[vertex] += weights[vertex];
  }
  std::vector<std::pair<float, std::size_t>> order;
  for (std::size_t index = 0; index < layers.size(); ++index) order.emplace_back(total_weight(layers[index]), index);
  std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  std::vector<CellTerrainLayer> kept;
  for (const auto& [weight, index] : order) {
    if (kept.size() == std::min(max_layers, k_cell_terrain_max_layers) || weight <= 0.0f) break;
    kept.push_back(std::move(layers[index]));
  }
  normalise(kept);
  return kept;
}

}

std::optional<CellTerrain> describe_cell_terrain(const Environment& env, const FormKey& world, std::int32_t grid_x,
                                                 std::int32_t grid_y, std::size_t max_layers) {
  const auto cell = find_cell_at_grid(env, world, grid_x, grid_y);
  if (!cell) return std::nullopt;
  const auto* land = env.cell_landscape(*cell);
  if (land == nullptr) return std::nullopt;
  const auto landscape = decode_landscape(env, *land);
  auto heights = decode_land_heights(landscape);
  if (!heights) throw WorldDecodeError("LAND has no usable VHGT heights");
  if (!landscape.colors.empty() && landscape.colors.size() != k_land_vertices * 3) {
    throw WorldDecodeError("LAND VCLR has the wrong size");
  }
  CellTerrain terrain;
  terrain.cell = *cell;
  terrain.grid_x = grid_x;
  terrain.grid_y = grid_y;
  terrain.heights = *heights;
  terrain.colors = landscape.colors;
  terrain.layers = textured_layers(env, landscape, max_layers);
  return terrain;
}

}
