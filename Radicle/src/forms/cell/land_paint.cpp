#include "fo4/binary/raw.hpp"
#include "fo4/land/layers.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/form_links.hpp"
#include "land_edit_internal.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <set>
#include <string>
#include <utility>

namespace fo4::forms {

using namespace land_detail;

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
  std::array<int, 4> alphas{};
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
    if (visible_layer(layer) && ++alphas[layer.quadrant] > 12) throw Refusal{LandEditStatus::invalid_value};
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
      if (find_subrecord(*land, sig_atxt) || find_subrecord(*land, sig_btxt)) bits |= k_flag_layers;
    }
    if (bits != 0) add_data_flags(*land, bits);
    fo4::detail::mark_record_modified(next, *land);
  } catch (const Refusal& refusal) {
    return {refusal.status, {}};
  } catch (const FormIdError&) {
    return {LandEditStatus::invalid_value, {}};
  } catch (const CopyLocalizationError&) {
    throw;
  } catch (const std::exception&) {
    return {LandEditStatus::malformed, {}};
  }

  patch = std::move(next);
  return {LandEditStatus::edited, std::move(copied_from), 0, 0};
}

}  // namespace fo4::forms
