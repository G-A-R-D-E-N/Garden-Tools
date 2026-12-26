#include "npc_visual_detail.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace detail {

using env::Environment;
using env::RecordRef;

constexpr std::uint8_t k_head_part_male_flag = 0x02u;
constexpr std::uint8_t k_head_part_female_flag = 0x04u;
constexpr std::uint32_t k_head_part_misc_type = 0u;
constexpr std::uint32_t k_head_part_meatcap_type = 7u;
constexpr std::size_t k_ttec_stride = 14;

float read_f32_at(const Subrecord& subrecord, std::size_t offset) {
  float value = 0.0f;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(float));
  return value;
}

std::int16_t read_i16_at(const Subrecord& subrecord, std::size_t offset) {
  std::int16_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(std::int16_t));
  return value;
}

void read_localized_field(const Environment& env,
                          const RecordRef& ref,
                          const Subrecord& subrecord,
                          std::string& out_text,
                          std::uint32_t& out_string_id) {
  if (env.plugin(ref.plugin).header.tes4_flags.is_localized() && subrecord.data.size() == 4) {
    out_text.clear();
    out_string_id = read_u32(subrecord, 0);
    return;
  }
  out_text = zstring(subrecord);
  out_string_id = 0;
}

std::optional<ColorForm> resolve_color_form_key(const Environment& env,
                                                const std::optional<FormKey>& key,
                                                std::vector<std::string>* stubs) {
  if (!key) return std::nullopt;
  const auto* ref = winner_of(env, *key);
  if (ref == nullptr || ref->record->header.signature != sig_clfm) {
    add_stub(stubs, "color form " + key->to_string() + " is not a live CLFM record");
    return std::nullopt;
  }
  try {
    return decode_color_form(*ref);
  } catch (const NpcVisualError& e) {
    add_stub(stubs, "color form " + key->to_string() + ": " + e.what());
    return std::nullopt;
  }
}

HeadPart decode_head_part_record(const Environment& env, const RecordRef& ref) {
  HeadPart out;
  out.form_key = ref.record->form_key;
  if (const auto* edid = first_subrecord(*ref.record, sig_edid)) {
    out.editor_id = zstring(*edid);
  }
  if (const auto model = model_of(*ref.record, sig_modl)) {
    out.model_entry = npc_visual_mesh_entry(*model);
  }
  if (const auto* data = first_subrecord(*ref.record, sig_data); data != nullptr && !data->data.empty()) {
    out.flags = static_cast<std::uint8_t>(data->data[0]);
  }
  if (const auto* pnam = first_subrecord(*ref.record, sig_pnam); pnam != nullptr && pnam->data.size() >= 4) {
    out.part_type = read_u32(*pnam, 0);
  }
  if (const auto* tnam = first_subrecord(*ref.record, sig_tnam); tnam != nullptr && tnam->data.size() == 4) {
    out.texture_set = link_in(env, ref, *tnam, 0);
  }
  if (const auto* mods = first_subrecord(*ref.record, sig_mods); mods != nullptr && mods->data.size() == 4) {
    out.material_swap = link_in(env, ref, *mods, 0);
  }
  if (const auto* cnam = first_subrecord(*ref.record, sig_cnam); cnam != nullptr && cnam->data.size() == 4) {
    out.color = link_in(env, ref, *cnam, 0);
  }
  if (const auto* rnam = first_subrecord(*ref.record, sig_rnam); rnam != nullptr && rnam->data.size() == 4) {
    out.valid_races = link_in(env, ref, *rnam, 0);
  }
  std::optional<std::uint32_t> pending_tri_type;
  for (const auto& subrecord : ref.record->subrecords) {
    if (subrecord.signature == sig_hnam && subrecord.data.size() == 4) {
      if (const auto extra = link_in(env, ref, subrecord, 0)) {
        out.extra_parts.push_back(*extra);
      }
    } else if (subrecord.signature == sig_nam0 && subrecord.data.size() >= 4) {
      pending_tri_type = read_u32(subrecord, 0);
    } else if (subrecord.signature == sig_nam1) {
      auto path = zstring(subrecord);
      if (!path.empty()) {
        out.tri_parts.push_back(HeadPartTri{pending_tri_type.value_or(1u), npc_visual_mesh_entry(path)});
      }
      pending_tri_type.reset();
    }
  }
  return out;
}

void collect_head_part_recursive(const Environment& env,
                                 const FormKey& key,
                                 std::set<FormKey>& seen,
                                 std::set<std::uint32_t>& present_types,
                                 std::vector<HeadPart>& out,
                                 std::vector<std::string>* stubs) {
  if (!seen.insert(key).second) return;
  const auto* ref = winner_of(env, key);
  if (ref == nullptr || ref->record->header.signature != sig_hdpt) {
    add_stub(stubs, "head part " + key.to_string() + " is not a live HDPT record");
    return;
  }
  HeadPart part = decode_head_part_record(env, *ref);
  present_types.insert(part.part_type);
  const auto extras = part.extra_parts;
  out.push_back(std::move(part));
  for (const auto& extra : extras) {
    collect_head_part_recursive(env, extra, seen, present_types, out, stubs);
  }
}

void collect_race_default_head_parts(const Environment& env,
                                     const RecordRef& race,
                                     bool female,
                                     std::set<FormKey>& seen,
                                     std::set<std::uint32_t>& present_types,
                                     std::vector<HeadPart>& out,
                                     std::vector<std::string>* stubs) {
  const std::uint8_t wanted_sex = female ? k_head_part_female_flag : k_head_part_male_flag;
  const std::uint8_t sex_mask = static_cast<std::uint8_t>(k_head_part_male_flag | k_head_part_female_flag);
  std::vector<std::uint32_t> ordered_types;
  std::vector<std::pair<std::uint32_t, FormKey>> sex_specific;
  std::vector<std::pair<std::uint32_t, FormKey>> sex_neutral;
  const auto has_entry = [](const std::vector<std::pair<std::uint32_t, FormKey>>& list, std::uint32_t type) {
    return std::any_of(list.begin(), list.end(), [&](const auto& pair) { return pair.first == type; });
  };
  for (const auto& subrecord : race.record->subrecords) {
    if (subrecord.signature != sig_head || subrecord.data.size() != 4) continue;
    const auto hdpt_key = link_in(env, race, subrecord, 0);
    if (!hdpt_key) continue;
    const auto* hdpt_ref = winner_of(env, *hdpt_key);
    if (hdpt_ref == nullptr || hdpt_ref->record->header.signature != sig_hdpt) continue;
    const auto* pnam = first_subrecord(*hdpt_ref->record, sig_pnam);
    if (pnam == nullptr || pnam->data.size() < 4) continue;
    const auto type = read_u32(*pnam, 0);
    if (type == k_head_part_misc_type || type == k_head_part_meatcap_type) continue;
    if (present_types.contains(type)) continue;
    const auto* data = first_subrecord(*hdpt_ref->record, sig_data);
    const std::uint8_t flags = (data != nullptr && !data->data.empty()) ? static_cast<std::uint8_t>(data->data[0]) : 0u;
    const std::uint8_t sex_bits = static_cast<std::uint8_t>(flags & sex_mask);
    if (sex_bits != 0 && (sex_bits & wanted_sex) == 0) continue;
    if (!has_entry(sex_specific, type) && !has_entry(sex_neutral, type)) {
      ordered_types.push_back(type);
    }
    if ((sex_bits & wanted_sex) != 0) {
      if (!has_entry(sex_specific, type)) sex_specific.emplace_back(type, *hdpt_key);
    } else if (!has_entry(sex_neutral, type)) {
      sex_neutral.emplace_back(type, *hdpt_key);
    }
  }
  const auto find_entry = [](const std::vector<std::pair<std::uint32_t, FormKey>>& list,
                             std::uint32_t type) -> std::optional<FormKey> {
    for (const auto& pair : list) {
      if (pair.first == type) return pair.second;
    }
    return std::nullopt;
  };
  for (const auto type : ordered_types) {
    if (present_types.contains(type)) continue;
    if (const auto chosen = find_entry(sex_specific, type)) {
      collect_head_part_recursive(env, *chosen, seen, present_types, out, stubs);
    } else if (const auto fallback = find_entry(sex_neutral, type)) {
      collect_head_part_recursive(env, *fallback, seen, present_types, out, stubs);
    }
  }
}

template <typename T>
void filter_by_sex_if_present(std::vector<T>& items, bool female) {
  const bool has_match =
      std::any_of(items.begin(), items.end(), [&](const T& item) { return item.female == female; });
  if (!has_match) return;
  items.erase(std::remove_if(items.begin(), items.end(),
                             [&](const T& item) { return item.female != female; }),
              items.end());
}

RaceFaceGen decode_race_facegen_record(const Environment& env, const RecordRef& race, bool female) {
  RaceFaceGen out;
  out.race = race.record->form_key;
  out.female = female;
  if (const auto* edid = first_subrecord(*race.record, sig_edid)) {
    auto text = zstring(*edid);
    if (!text.empty()) out.race_editor_id = std::move(text);
  }
  if (const auto* hclf = first_subrecord(*race.record, sig_hclf)) {
    std::optional<FormKey> hair_key;
    if (hclf->data.size() >= 8) {
      hair_key = link_in(env, race, *hclf, female ? 4 : 0);
    } else if (hclf->data.size() == 4) {
      hair_key = link_in(env, race, *hclf, 0);
    }
    out.default_hair_color = resolve_color_form_key(env, hair_key, &out.stubs);
  }

  const bool has_nam0 = first_subrecord(*race.record, sig_nam0) != nullptr;
  bool in_head_data = !has_nam0;
  bool current_female = false;
  std::size_t tint_group_start = 0;
  std::string current_group_header_text;
  std::uint32_t current_group_header_id = 0;
  bool expect_option_ttgp = false;
  RaceTintLayer* current_tint = nullptr;
  RaceMorphGroup* current_group = nullptr;
  RaceMorphPreset* current_preset = nullptr;
  RaceMorphSlider* current_slider = nullptr;
  RaceFaceMorphRegion* current_region = nullptr;

  const auto& subrecords = race.record->subrecords;
  for (std::size_t i = 0; i < subrecords.size(); ++i) {
    const auto& sub = subrecords[i];
    if (sub.signature == sig_nam0) {
      in_head_data = true;
      tint_group_start = out.tint_layers.size();
      current_group_header_text.clear();
      current_group_header_id = 0;
      expect_option_ttgp = false;
      current_tint = nullptr;
      current_group = nullptr;
      current_preset = nullptr;
      current_slider = nullptr;
      current_region = nullptr;
      continue;
    }
    if (!in_head_data) continue;
    if (sub.signature == sig_mnam) {
      current_female = false;
      tint_group_start = out.tint_layers.size();
      current_group_header_text.clear();
      current_group_header_id = 0;
      expect_option_ttgp = false;
      current_tint = nullptr;
      current_group = nullptr;
      current_preset = nullptr;
      current_slider = nullptr;
      current_region = nullptr;
      continue;
    }
    if (sub.signature == sig_fnam) {
      current_female = true;
      tint_group_start = out.tint_layers.size();
      current_group_header_text.clear();
      current_group_header_id = 0;
      expect_option_ttgp = false;
      current_tint = nullptr;
      current_group = nullptr;
      current_preset = nullptr;
      current_slider = nullptr;
      current_region = nullptr;
      continue;
    }

    if ((sub.signature == sig_ctda || sub.signature == sig_cis1 || sub.signature == sig_cis2) && current_tint != nullptr) {
      current_tint->condition_end = i + 1;
      continue;
    }

    if (sub.signature == sig_ttge && sub.data.size() >= 4) {
      const std::uint32_t category_index = read_u32(sub, 0);
      for (std::size_t idx = tint_group_start; idx < out.tint_layers.size(); ++idx) {
        out.tint_layers[idx].category_index = category_index;
      }
      tint_group_start = out.tint_layers.size();
      current_group_header_text.clear();
      current_group_header_id = 0;
      expect_option_ttgp = false;
      current_tint = nullptr;
      continue;
    }
    if (sub.signature == sig_ttgp) {
      std::string text;
      std::uint32_t string_id = 0;
      read_localized_field(env, race, sub, text, string_id);
      if (expect_option_ttgp && current_tint != nullptr) {
        current_tint->group_name = std::move(text);
        current_tint->group_name_string_id = string_id;
        expect_option_ttgp = false;
      } else {
        tint_group_start = out.tint_layers.size();
        current_group_header_text = std::move(text);
        current_group_header_id = string_id;
        expect_option_ttgp = false;
        current_tint = nullptr;
      }
      continue;
    }
    if (sub.signature == sig_teti && sub.data.size() >= 4) {
      RaceTintLayer layer;
      layer.slot = read_u16(sub, 0);
      layer.index = read_u16(sub, 2);
      layer.condition_begin = layer.condition_end = i;
      layer.female = current_female;
      layer.group_name = current_group_header_text;
      layer.group_name_string_id = current_group_header_id;
      out.tint_layers.push_back(std::move(layer));
      current_tint = &out.tint_layers.back();
      expect_option_ttgp = true;
      continue;
    }
    if (sub.signature == sig_tini && sub.data.size() >= 2) {
      RaceTintLayer layer;
      layer.index = read_u16(sub, 0);
      layer.condition_begin = layer.condition_end = i;
      layer.female = current_female;
      layer.group_name = current_group_header_text;
      layer.group_name_string_id = current_group_header_id;
      out.tint_layers.push_back(std::move(layer));
      current_tint = &out.tint_layers.back();
      expect_option_ttgp = false;
      continue;
    }
    if (sub.signature == sig_ttef && current_tint != nullptr && sub.data.size() >= 2) {
      expect_option_ttgp = false;
      current_tint->flags = read_u16(sub, 0);
      continue;
    }
    if ((sub.signature == sig_ttet || sub.signature == sig_tint) && current_tint != nullptr) {
      expect_option_ttgp = false;
      auto path = npc_visual_texture_entry(zstring(sub));
      if (!path.empty()) current_tint->mask_textures.push_back(std::move(path));
      continue;
    }
    if (sub.signature == sig_tteb && current_tint != nullptr && sub.data.size() >= 4) {
      expect_option_ttgp = false;
      current_tint->blend_op = read_u32(sub, 0);
      continue;
    }
    if ((sub.signature == sig_tted || sub.signature == sig_tinv) && current_tint != nullptr && sub.data.size() >= 4) {
      expect_option_ttgp = false;
      current_tint->default_value = read_f32_at(sub, 0);
      continue;
    }
    if (sub.signature == sig_tinc && current_tint != nullptr && sub.data.size() >= 4) {
      expect_option_ttgp = false;
      const auto color_key = link_in(env, race, sub, 0);
      RaceTintTemplateColor entry;
      entry.color_form = color_key;
      entry.alpha = current_tint->default_value;
      entry.template_index = static_cast<std::uint16_t>(current_tint->template_colors.size());
      if (const auto resolved = resolve_color_form_key(env, color_key, &out.stubs)) {
        entry.rgba = resolved->rgba;
        entry.color_flags = resolved->flags;
        entry.remapping_index = resolved->remapping_index;
      }
      current_tint->template_colors.push_back(std::move(entry));
      continue;
    }
    if (sub.signature == sig_ttec && current_tint != nullptr) {
      expect_option_ttgp = false;
      for (std::size_t off = 0; off + k_ttec_stride <= sub.data.size(); off += k_ttec_stride) {
        const auto color_key = link_in(env, race, sub, off);
        RaceTintTemplateColor entry;
        entry.color_form = color_key;
        entry.alpha = read_f32_at(sub, off + 4);
        entry.template_index = read_u16(sub, off + 8);
        entry.blend_op = read_u32(sub, off + 10);
        if (const auto resolved = resolve_color_form_key(env, color_key, &out.stubs)) {
          entry.rgba = resolved->rgba;
          entry.color_flags = resolved->flags;
          entry.remapping_index = resolved->remapping_index;
        }
        current_tint->template_colors.push_back(std::move(entry));
      }
      continue;
    }

    if (sub.signature == sig_mpgn) {
      RaceMorphGroup group;
      group.name = zstring(sub);
      group.female = current_female;
      out.morph_groups.push_back(std::move(group));
      current_group = &out.morph_groups.back();
      current_preset = nullptr;
      continue;
    }
    if (sub.signature == sig_mppk && current_group != nullptr && sub.data.size() >= 2) {
      current_group->mask_index = read_u16(sub, 0);
      continue;
    }
    if (sub.signature == sig_mpgs && current_group != nullptr) {
      for (std::size_t off = 0; off + 4 <= sub.data.size(); off += 4) {
        current_group->slider_indices.push_back(read_u32(sub, off));
      }
      continue;
    }
    if (sub.signature == sig_mppi && sub.data.size() >= 4) {
      if (current_group == nullptr) {
        RaceMorphGroup group;
        group.female = current_female;
        out.morph_groups.push_back(std::move(group));
        current_group = &out.morph_groups.back();
      }
      RaceMorphPreset preset;
      preset.index = read_u32(sub, 0);
      current_group->presets.push_back(std::move(preset));
      current_preset = &current_group->presets.back();
      continue;
    }
    if (sub.signature == sig_mppn && current_preset != nullptr) {
      read_localized_field(env, race, sub, current_preset->name, current_preset->name_string_id);
      continue;
    }
    if (sub.signature == sig_mppm && current_preset != nullptr) {
      current_preset->morph_name = zstring(sub);
      continue;
    }
    if (sub.signature == sig_mppt && current_preset != nullptr && sub.data.size() == 4) {
      current_preset->texture_set = link_in(env, race, sub, 0);
      continue;
    }
    if (sub.signature == sig_mppf && current_preset != nullptr && !sub.data.empty()) {
      current_preset->playable = static_cast<std::uint8_t>(sub.data[0]) != 0;
      continue;
    }

    if (sub.signature == sig_msid && sub.data.size() >= 4) {
      RaceMorphSlider slider;
      slider.id = read_u32(sub, 0);
      slider.female = current_female;
      out.morph_sliders.push_back(std::move(slider));
      current_slider = &out.morph_sliders.back();
      continue;
    }
    if (sub.signature == sig_msm0 && current_slider != nullptr) {
      current_slider->min_morph_name = zstring(sub);
      continue;
    }
    if (sub.signature == sig_msm1 && current_slider != nullptr) {
      current_slider->max_morph_name = zstring(sub);
      continue;
    }

    if (sub.signature == sig_fmri && sub.data.size() >= 4) {
      RaceFaceMorphRegion region;
      region.index = read_u32(sub, 0);
      region.female = current_female;
      out.face_morph_regions.push_back(std::move(region));
      current_region = &out.face_morph_regions.back();
      continue;
    }
    if (sub.signature == sig_fmrn && current_region != nullptr) {
      read_localized_field(env, race, sub, current_region->name, current_region->name_string_id);
      continue;
    }
  }

  filter_by_sex_if_present(out.tint_layers, female);
  filter_by_sex_if_present(out.morph_groups, female);
  filter_by_sex_if_present(out.morph_sliders, female);
  filter_by_sex_if_present(out.face_morph_regions, female);

  std::set<FormKey> seen_hdpt;
  std::set<std::uint32_t> present_types;
  collect_race_default_head_parts(env, race, female, seen_hdpt, present_types, out.default_head_parts, &out.stubs);
  return out;
}
}

using detail::decode_race_facegen_record;
using detail::winner_of;

RaceFaceGen decode_race_facegen(const env::Environment& environment, const env::RecordRef& race_ref, bool female) {
  if (race_ref.record == nullptr || race_ref.record->header.signature != sig_race) {
    throw NpcVisualError("record is not a RACE");
  }
  const auto* race = winner_of(environment, race_ref.record->form_key);
  if (race == nullptr) {
    throw NpcVisualError("RACE " + race_ref.record->form_key.to_string() + " has no live winning record");
  }
  return decode_race_facegen_record(environment, *race, female);
}

std::vector<std::vector<CtdaCondition>> decode_race_tint_conditions(const env::Environment& environment,
                                                                    const env::RecordRef& race_ref, bool female) {
  const auto facegen = decode_race_facegen(environment, race_ref, female);
  const auto& record = *winner_of(environment, race_ref.record->form_key)->record;
  std::vector<std::vector<CtdaCondition>> out;
  out.reserve(facegen.tint_layers.size());
  for (const auto& layer : facegen.tint_layers) {
    out.push_back(read_ctda_conditions_in(record, layer.condition_begin, layer.condition_end));
  }
  return out;
}
}
