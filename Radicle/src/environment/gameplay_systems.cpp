#include "fo4/environment/gameplay_systems.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "record_reader.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr std::size_t k_acbs_size = 20;
constexpr std::size_t k_snam_faction_size = 8;
constexpr std::size_t k_prps_entry_size = 8;
constexpr std::size_t k_bpnd_size = 101;
constexpr std::size_t k_fvpa_entry_size = 8;
constexpr std::size_t k_stat_dnam_size = 8;
constexpr std::size_t k_xrdo_size = 16;
constexpr std::size_t k_refr_data_size = 24;

std::int16_t read_i16(const Subrecord& sub, std::size_t offset) {
  std::int16_t value = 0;
  std::memcpy(&value, sub.data.data() + offset, sizeof(value));
  return value;
}

std::uint8_t read_u8(const Subrecord& sub, std::size_t offset) {
  return std::to_integer<std::uint8_t>(sub.data[offset]);
}

std::int8_t read_i8(const Subrecord& sub, std::size_t offset) {
  return static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub.data[offset]));
}

std::optional<FormKey> non_empty_link(FormKey key) {
  if (key.owner().empty()) return std::nullopt;
  return key;
}

std::optional<FormKey> optional_link(const Reader& reader, Signature sub_sig) {
  const auto linked = reader.link(sub_sig);
  if (!linked) return std::nullopt;
  return non_empty_link(*linked);
}

std::optional<std::string> optional_zstring(const Reader& reader, Signature sub_sig) {
  const auto* sub = reader.unique(sub_sig);
  if (sub == nullptr) return std::nullopt;
  const auto text = zstring_view(sub->data);
  if (!text) reader.fail(sub_sig, "must be a NUL-terminated string");
  return std::string(*text);
}

std::optional<schema::LocalizedString> optional_lstring(const Environment& env,
                                                        const Reader& reader,
                                                        Signature sub_sig) {
  const auto* sub = reader.unique(sub_sig);
  if (sub == nullptr) return std::nullopt;
  try {
    return schema::read_localized_string(env.plugin(reader.ref().plugin),
                                         reader.ref().record->header.signature,
                                         sub_sig,
                                         *sub);
  } catch (const std::exception& error) {
    reader.fail(sub_sig, error.what());
  }
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
  if (needle.empty() || haystack.size() < needle.size()) return false;
  for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for (std::size_t j = 0; j < needle.size(); ++j) {
      const auto a = static_cast<unsigned char>(haystack[i + j]);
      const auto b = static_cast<unsigned char>(needle[j]);
      if (std::tolower(a) != std::tolower(b)) {
        match = false;
        break;
      }
    }
    if (match) return true;
  }
  return false;
}

std::optional<std::string_view> winner_editor_id(const Environment& env, const FormKey& key) {
  const auto* ref = env.winner(key);
  if (ref == nullptr || ref->record == nullptr) return std::nullopt;
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature == Signature::from_string("EDID")) {
      return zstring_view(sub.data);
    }
  }
  return std::nullopt;
}

std::optional<float> gmst_float(const Environment& env, std::string_view editor_id) {
  const auto* named = env.find_by_editor_id(editor_id, Signature::from_string("GMST"));
  if (named == nullptr || named->record == nullptr) return std::nullopt;
  const auto* ref = env.winner(env.resolve_link(*named, named->record->header.form_id));
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) return std::nullopt;
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature == Signature::from_string("DATA") && sub.data.size() == 4) {
      return Reader::f32(sub, 0);
    }
  }
  return std::nullopt;
}

std::optional<std::int32_t> gmst_i32(const Environment& env, std::string_view editor_id) {
  const auto* ref = env.find_by_editor_id(editor_id, Signature::from_string("GMST"));
  if (ref == nullptr || ref->record == nullptr) return std::nullopt;
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature == Signature::from_string("DATA") && sub.data.size() == 4) {
      return Reader::i32(sub, 0);
    }
  }
  return std::nullopt;
}

void read_kwda(const Reader& reader, std::vector<FormKey>& out) {
  const auto* kwda = reader.unique(Signature::from_string("KWDA"));
  if (kwda == nullptr) return;
  if (kwda->data.size() % 4 != 0) reader.fail(kwda->signature, "must be a multiple of 4 bytes");
  out.reserve(kwda->data.size() / 4);
  for (std::size_t offset = 0; offset < kwda->data.size(); offset += 4) {
    if (auto key = non_empty_link(reader.link_at(*kwda, offset))) {
      out.push_back(std::move(*key));
    }
  }
}

void read_prps(const Reader& reader, std::vector<CompanionActorValueProp>& out) {
  const auto* prps = reader.unique(Signature::from_string("PRPS"));
  if (prps == nullptr) return;
  if (prps->data.size() % k_prps_entry_size != 0) {
    reader.fail(prps->signature, "must be a multiple of 8 bytes");
  }
  out.reserve(prps->data.size() / k_prps_entry_size);
  for (std::size_t offset = 0; offset < prps->data.size(); offset += k_prps_entry_size) {
    out.push_back({reader.link_at(*prps, offset), Reader::f32(*prps, offset + 4)});
  }
}

void apply_activator_fields(const Environment& env,
                            const RecordRef& acti_ref,
                            RadioReceiverData& out) {
  const Reader reader(env, acti_ref, Signature::from_string("ACTI"));
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  out.model = optional_zstring(reader, Signature::from_string("MODL"));
  if (const auto* fnam = reader.sized(Signature::from_string("FNAM"), 2); fnam != nullptr) {
    const auto flags = Reader::u16(*fnam, 0);
    out.activator_flags = flags;
    out.is_radio_activator = (flags & 0x0010u) != 0;
  }
  out.radio_receiver_sound = optional_link(reader, Signature::from_string("RADR"));
  out.looping_sound = optional_link(reader, Signature::from_string("SNAM"));
  out.activate_sound = optional_link(reader, Signature::from_string("VNAM"));
  out.interaction_keyword = optional_link(reader, Signature::from_string("KNAM"));
}

void collect_topic_infos_from_group(
    const Environment& env,
    std::size_t plugin_index,
    const Group& group,
    const std::unordered_set<FormKey>& topic_keys,
    std::unordered_map<FormKey, std::vector<FormKey>>& topic_to_infos) {
  if (group.header.group_type == static_cast<std::int32_t>(GroupType::topic_children)) {
    const auto& plugin = env.plugin(plugin_index);
    const auto ctx = plugin_form_id_context(plugin);
    const auto parent_dial = resolve_plugin_link(RawFormId{group.header.label_as_u32()}, ctx);
    if (!parent_dial.owner().empty() && topic_keys.contains(parent_dial)) {
      auto& bucket = topic_to_infos[parent_dial];
      for (const auto& child : group.children) {
        if (const auto* rec = std::get_if<Record>(&child);
            rec != nullptr && rec->header.signature == Signature::from_string("INFO")) {
          bucket.push_back(rec->form_key);
        }
      }
    }
    return;
  }
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<Group>(&child); nested != nullptr) {
      collect_topic_infos_from_group(env, plugin_index, *nested, topic_keys, topic_to_infos);
    }
  }
}

}  // namespace

ActorValueInfoData decode_actor_value_info(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("AVIF"));
  ActorValueInfoData out;
  out.form_key = ref.record->form_key;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));
  out.abbreviation = optional_zstring(reader, Signature::from_string("ANAM"));
  if (const auto* avfl = reader.sized(Signature::from_string("AVFL"), 4); avfl != nullptr) {
    out.flags = Reader::u32(*avfl, 0);
  }
  if (const auto* nam0 = reader.sized(Signature::from_string("NAM0"), 4); nam0 != nullptr) {
    out.av_type = Reader::u32(*nam0, 0);
  }
  out.default_value = reader.f32(Signature::from_string("NAM1"));
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == Signature::from_string("ENUM")) {
      const auto text = zstring_view(sub.data);
      if (!text) reader.fail(sub.signature, "must be a NUL-terminated string");
      out.enum_names.emplace_back(*text);
    }
  }
  return out;
}

CompanionAffinityConfig decode_companion_affinity_config(const Environment& env) {
  CompanionAffinityConfig cfg;
  const auto load = [&](std::string_view edid, float& target, std::uint32_t bit) {
    if (const auto val = gmst_float(env, edid)) {
      target = *val;
      cfg.gmst_override_mask |= (1u << bit);
    }
  };
  load("fCompanionAffinityHated", cfg.threshold_hated, 0);
  load("fCompanionAffinityDisliked", cfg.threshold_disliked, 1);
  load("fCompanionAffinityNeutral", cfg.threshold_neutral, 2);
  load("fCompanionAffinityLiked", cfg.threshold_liked, 3);
  load("fCompanionAffinityAdmired", cfg.threshold_admired, 4);
  load("fCompanionAffinityIdolized", cfg.threshold_idolized, 5);
  load("fCompanionAffinityInfatuated", cfg.threshold_infatuated, 6);
  load("fAffinityEventSizeSmall", cfg.event_size_small, 7);
  load("fAffinityEventSizeMedium", cfg.event_size_medium, 8);
  load("fAffinityEventSizeLarge", cfg.event_size_large, 9);
  load("fAffinityEventSizeHuge", cfg.event_size_huge, 10);
  load("fAffinityEventCooldownHours", cfg.event_cooldown_hours, 11);
  load("fCommandModeMaxDistance", cfg.command_max_distance, 12);
  return cfg;
}

CompanionAffinityTier classify_companion_affinity(float affinity,
                                                  const CompanionAffinityConfig& config) noexcept {
  if (affinity >= config.threshold_infatuated) return CompanionAffinityTier::infatuated;
  if (affinity >= config.threshold_idolized) return CompanionAffinityTier::idolized;
  if (affinity >= config.threshold_admired) return CompanionAffinityTier::admired;
  if (affinity >= config.threshold_liked) return CompanionAffinityTier::liked;
  if (affinity <= config.threshold_hated) return CompanionAffinityTier::hated;
  if (affinity <= config.threshold_disliked) return CompanionAffinityTier::disliked;
  return CompanionAffinityTier::neutral;
}

NpcCompanionMetadata decode_npc_companion_metadata(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("NPC_"));
  NpcCompanionMetadata out;
  out.npc = ref.record->form_key;

  if (const auto* acbs = reader.sized(Signature::from_string("ACBS"), k_acbs_size);
      acbs != nullptr) {
    out.acbs_flags = Reader::u32(*acbs, 0);
    out.disposition_base = read_i16(*acbs, 12);
    out.bleedout_override = Reader::u16(*acbs, 16);
    out.essential = (out.acbs_flags & 0x00000002u) != 0;
    out.unique = (out.acbs_flags & 0x00000020u) != 0;
    out.protected_actor = (out.acbs_flags & 0x00000800u) != 0;
    out.doesnt_bleed = (out.acbs_flags & 0x00010000u) != 0;
    out.is_ghost = (out.acbs_flags & 0x20000000u) != 0;
    out.no_bleedout_recovery = (out.acbs_flags & 0x40000000u) != 0;
    out.invulnerable = (out.acbs_flags & 0x80000000u) != 0;
  }

  out.voice_type = optional_link(reader, Signature::from_string("VTCK"));
  out.class_form = optional_link(reader, Signature::from_string("CNAM"));
  out.default_outfit = optional_link(reader, Signature::from_string("DOFT"));
  out.sleep_outfit = optional_link(reader, Signature::from_string("SOFT"));
  out.spectator_override_list = optional_link(reader, Signature::from_string("SPOR"));
  out.observe_dead_override_list = optional_link(reader, Signature::from_string("OCOR"));
  out.guard_warn_override_list = optional_link(reader, Signature::from_string("GWOR"));
  out.combat_override_list = optional_link(reader, Signature::from_string("ECOR"));

  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == Signature::from_string("PKID")) {
      if (sub.data.size() != 4) reader.fail(sub.signature, "must be 4 bytes");
      if (auto key = non_empty_link(reader.link_at(sub, 0))) {
        out.packages.push_back(std::move(*key));
      }
    } else if (sub.signature == Signature::from_string("SNAM")) {
      if (sub.data.size() != k_snam_faction_size) reader.fail(sub.signature, "must be 8 bytes");
      const auto faction_key = reader.link_at(sub, 0);
      if (!faction_key.owner().empty()) {
        out.factions.push_back({faction_key, read_i8(sub, 4)});
        if (const auto edid = winner_editor_id(env, faction_key);
            edid && contains_ci(*edid, "companion")) {
          out.is_companion_candidate = true;
        }
      }
    }
  }

  read_kwda(reader, out.keywords);
  for (const auto& kw : out.keywords) {
    if (const auto edid = winner_editor_id(env, kw);
        edid && (contains_ci(*edid, "companion") || contains_ci(*edid, "teammate"))) {
      out.is_companion_candidate = true;
    }
  }

  read_prps(reader, out.properties);
  for (const auto& prop : out.properties) {
    if (const auto edid = winner_editor_id(env, prop.actor_value);
        edid && contains_ci(*edid, "affinity")) {
      out.is_companion_candidate = true;
    }
  }

  return out;
}

VatsConfig decode_vats_config(const Environment& env) {
  VatsConfig cfg;
  const auto load_any = [&](std::initializer_list<std::string_view> edids,
                            float& target,
                            std::uint32_t bit) {
    for (const auto edid : edids) {
      if (const auto val = gmst_float(env, edid)) {
        target = *val;
        cfg.gmst_override_mask |= (1u << bit);
        return;
      }
    }
  };
  load_any({"fVATSMinChance"}, cfg.min_chance, 0);
  load_any({"fVATSMaxChance"}, cfg.max_chance, 1);
  load_any({"fVATSTargetSelectCamTime"}, cfg.target_select_cam_time, 2);
  load_any({"fVATSCamZoomInTime"}, cfg.cam_zoom_in_time, 3);
  load_any({"fVATSMenuTimeScale", "fVATSTargetTimeScale"}, cfg.menu_time_scale, 4);
  load_any({"fVATSPlaybackTimeScale"}, cfg.playback_time_scale, 5);
  load_any({"fVATSMaxEngageDistance"}, cfg.max_engage_distance, 6);
  load_any({"fVATSActionPointsBase", "fVATSBaseAPCost"}, cfg.base_ap_cost, 7);
  load_any({"fVATSAPCostMeleeMult"}, cfg.melee_ap_mult, 8);
  load_any({"fVATSDistanceFactor"}, cfg.distance_factor, 9);
  load_any({"fVATSPerceptionBonus"}, cfg.perception_bonus, 10);
  load_any({"fCriticalMeterMax", "fVATSCritMeterMax"}, cfg.crit_meter_max, 11);
  load_any({"fVATSCritMeterFillBase"}, cfg.crit_meter_fill_base, 12);
  load_any({"fVATSCritMeterFillLuckMult"}, cfg.crit_meter_fill_luck_mult, 13);
  load_any({"fCriticalDamageMult", "fVATSCritDamageMult"}, cfg.crit_damage_mult, 14);
  load_any({"fVATSDamageMult"}, cfg.vats_damage_mult, 15);
  load_any({"fVATSPlayerDamageMult"}, cfg.player_damage_mult, 16);
  load_any({"fMysteriousStrangerChance", "fVATSStrangerChance"}, cfg.stranger_chance, 17);
  return cfg;
}

CombatGrenadeConfig decode_combat_grenade_config(const Environment& env) {
  CombatGrenadeConfig cfg;
  const auto load = [&](std::string_view edid, float& target, std::uint32_t bit) {
    if (const auto val = gmst_float(env, edid)) {
      target = *val;
      cfg.gmst_override_mask |= (1u << bit);
    }
  };
  load("fCombatRangedGrenadeThrowChanceMin", cfg.throw_chance_min, 0);
  load("fCombatRangedGrenadeThrowChanceMax", cfg.throw_chance_max, 1);
  load("fCombatRangedGrenadeThrowDelay", cfg.throw_delay, 2);
  load("fCombatRangedGrenadeThrowGroupDelay", cfg.throw_group_delay, 3);
  load("fCombatRangedGrenadeThrowMinimumRange", cfg.throw_minimum_range, 4);
  load("fCombatRangedGrenadeThrowUnreachableDelay", cfg.throw_unreachable_delay, 5);
  load("fCombatInventoryGrenadeEquipRange", cfg.inventory_equip_range, 6);
  return cfg;
}

float vats_compute_hit_chance(const VatsConfig& config,
                              float weapon_range,
                              float distance,
                              float body_part_to_hit_percent,
                              std::int32_t perception,
                              float accuracy_mult) noexcept {
  if (distance < 0.0f) distance = 0.0f;
  if (config.max_engage_distance > 0.0f && distance > config.max_engage_distance) {
    return 0.0f;
  }
  const float part_factor = std::clamp(body_part_to_hit_percent, 0.0f, 100.0f);
  const float effective_range = std::max(weapon_range, 1.0f);
  const float range_ratio = distance / effective_range;
  const float distance_penalty =
      std::max(0.0f, (range_ratio - 1.0f) * 100.0f * (1.0f + distance * config.distance_factor));
  const float perception_scale =
      1.0f + static_cast<float>(std::max<std::int32_t>(perception, 0)) * config.perception_bonus;
  const float raw =
      (part_factor - distance_penalty) * perception_scale * std::max(accuracy_mult, 0.0f);
  return std::clamp(raw, config.min_chance, config.max_chance);
}

float vats_compute_ap_cost(const VatsConfig& config,
                           float weapon_ap_cost,
                           float agility_mult,
                           bool is_melee) noexcept {
  const float base = weapon_ap_cost > 0.0f ? weapon_ap_cost : config.base_ap_cost;
  const float mode_mult = is_melee ? config.melee_ap_mult : 1.0f;
  const float cost = base * mode_mult * std::max(agility_mult, 0.05f);
  return std::max(cost, 1.0f);
}

float vats_compute_crit_fill(const VatsConfig& config,
                             std::int32_t luck,
                             float crit_mult) noexcept {
  const float raw = (config.crit_meter_fill_base +
                     static_cast<float>(std::max<std::int32_t>(luck, 0)) *
                         config.crit_meter_fill_luck_mult) *
                    std::max(crit_mult, 0.0f);
  return std::clamp(raw, 0.0f, std::max(config.crit_meter_max, 0.0f));
}

float vats_compute_limb_damage(const VatsConfig& config,
                               float base_damage,
                               float limb_damage_mult,
                               bool is_critical,
                               float extra_crit_mult) noexcept {
  if (base_damage <= 0.0f || limb_damage_mult <= 0.0f) return 0.0f;
  float dmg = base_damage * limb_damage_mult * config.vats_damage_mult;
  if (is_critical) {
    dmg *= config.crit_damage_mult * std::max(extra_crit_mult, 0.0f);
  }
  return std::max(dmg, 0.0f);
}

VatsBodyPartList decode_vats_body_parts(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("BPTD"));
  VatsBodyPartList out;
  out.bptd = ref.record->form_key;

  const auto bptn_sig = Signature::from_string("BPTN");
  const auto bpnn_sig = Signature::from_string("BPNN");
  const auto bpnt_sig = Signature::from_string("BPNT");
  const auto bpnd_sig = Signature::from_string("BPND");

  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == bptn_sig) {
      out.parts.emplace_back();
      try {
        out.parts.back().name = schema::read_localized_string(
            env.plugin(ref.plugin), ref.record->header.signature, bptn_sig, sub);
      } catch (const std::exception& error) {
        reader.fail(bptn_sig, error.what());
      }
    } else if (sub.signature == bpnn_sig) {
      if (out.parts.empty() || out.parts.back().part_node) {
        out.parts.emplace_back();
      }
      const auto text = zstring_view(sub.data);
      if (!text) reader.fail(bpnn_sig, "must be a NUL-terminated string");
      out.parts.back().part_node = std::string(*text);
    } else if (sub.signature == bpnt_sig) {
      if (out.parts.empty()) reader.fail(bpnt_sig, "appears outside a body part");
      const auto text = zstring_view(sub.data);
      if (!text) reader.fail(bpnt_sig, "must be a NUL-terminated string");
      out.parts.back().vats_target = std::string(*text);
    } else if (sub.signature == bpnd_sig) {
      if (out.parts.empty()) reader.fail(bpnd_sig, "appears outside a body part");
      if (sub.data.size() != k_bpnd_size) reader.fail(bpnd_sig, "must be 101 bytes");
      auto& part = out.parts.back();
      part.has_data = true;
      part.damage_mult = Reader::f32(sub, 0);
      part.flags = read_u8(sub, 64);
      part.part_type = read_u8(sub, 65);
      part.health_percent = read_u8(sub, 66);
      part.actor_value = non_empty_link(reader.link_at(sub, 67));
      part.to_hit_chance = read_u8(sub, 71);
      part.explodable_explosion_chance = read_u8(sub, 72);
      part.non_lethal_dismemberment_chance = read_u8(sub, 73);
      part.geometry_segment_index = read_u8(sub, 78);
      part.severable = (part.flags & 0x01u) != 0;
      part.hit_reaction = (part.flags & 0x02u) != 0;
      part.explodable = (part.flags & 0x08u) != 0;
      part.on_cripple = (part.flags & 0x20u) != 0;
    }
  }

  for (auto& part : out.parts) {
    part.is_vats_targetable =
        part.vats_target && !part.vats_target->empty() && part.has_data && part.to_hit_chance > 0;
  }

  return out;
}

WorkshopRecipeData decode_workshop_recipe(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("COBJ"));
  WorkshopRecipeData out;
  out.cobj = ref.record->form_key;
  out.workbench_keyword = optional_link(reader, Signature::from_string("BNAM"));
  out.created_object = optional_link(reader, Signature::from_string("CNAM"));
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));

  if (const auto* nam1 = reader.sized(Signature::from_string("NAM1"), 2); nam1 != nullptr) {
    out.created_count = Reader::u16(*nam1, 0);
  }
  if (const auto* nam3 = reader.sized(Signature::from_string("NAM3"), 2); nam3 != nullptr) {
    out.priority = Reader::u16(*nam3, 0);
  }

  if (const auto* fnam = reader.unique(Signature::from_string("FNAM")); fnam != nullptr) {
    if (fnam->data.size() % 4 != 0) reader.fail(fnam->signature, "must be a multiple of 4 bytes");
    out.category_keywords.reserve(fnam->data.size() / 4);
    for (std::size_t offset = 0; offset < fnam->data.size(); offset += 4) {
      if (auto key = non_empty_link(reader.link_at(*fnam, offset))) {
        out.category_keywords.push_back(std::move(*key));
      }
    }
  }

  if (const auto* fvpa = reader.unique(Signature::from_string("FVPA")); fvpa != nullptr) {
    if (fvpa->data.size() % k_fvpa_entry_size != 0) {
      reader.fail(fvpa->signature, "must be a multiple of 8 bytes");
    }
    out.components.reserve(fvpa->data.size() / k_fvpa_entry_size);
    for (std::size_t offset = 0; offset < fvpa->data.size(); offset += k_fvpa_entry_size) {
      out.components.push_back({reader.link_at(*fvpa, offset), Reader::u32(*fvpa, offset + 4)});
    }
  }

  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == Signature::from_string("CTDA")) {
      ++out.condition_count;
    }
  }

  if (out.workbench_keyword) {
    if (const auto edid = winner_editor_id(env, *out.workbench_keyword);
        edid && contains_ci(*edid, "scrap")) {
      out.kind = WorkshopRecipeKind::scrap;
    }
  }
  if (out.kind == WorkshopRecipeKind::unknown && out.created_object) {
    out.kind = WorkshopRecipeKind::build;
  }

  return out;
}

WorkshopStaticData decode_workshop_static(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("STAT"));
  WorkshopStaticData out;
  out.stat = ref.record->form_key;
  out.bounds = decode_object_bounds(*ref.record);
  out.model = optional_zstring(reader, Signature::from_string("MODL"));
  out.preview_transform = optional_link(reader, Signature::from_string("PTRN"));

  if (const auto* dnam = reader.sized(Signature::from_string("DNAM"), k_stat_dnam_size);
      dnam != nullptr) {
    out.max_angle = Reader::f32(*dnam, 0);
    out.directional_material = non_empty_link(reader.link_at(*dnam, 4));
  }

  read_kwda(reader, out.keywords);
  for (const auto& kw : out.keywords) {
    const auto edid = winner_editor_id(env, kw);
    if (!edid) continue;
    if (contains_ci(*edid, "unscrappable") || contains_ci(*edid, "cannotscrap")) {
      out.can_scrap = false;
    }
    if (contains_ci(*edid, "nostore") || contains_ci(*edid, "cannotstore")) {
      out.can_store = false;
    }
    if (contains_ci(*edid, "nomove") || contains_ci(*edid, "cannotmove")) {
      out.can_move = false;
    }
    if (contains_ci(*edid, "canbepowered") || contains_ci(*edid, "workshoppower")) {
      out.can_be_powered = true;
    }
    if (contains_ci(*edid, "snap")) {
      out.has_snap_behavior = true;
    }
  }

  read_prps(reader, out.properties);
  return out;
}

WorkshopKeywordData decode_workshop_keyword(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("KYWD"));
  WorkshopKeywordData out;
  out.kywd = ref.record->form_key;
  out.editor_id = optional_zstring(reader, Signature::from_string("EDID"));
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  out.notes = optional_zstring(reader, Signature::from_string("DNAM"));
  out.legacy_display_name = optional_zstring(reader, Signature::from_string("NNAM"));
  if (const auto* cnam = reader.sized(Signature::from_string("CNAM"), 4); cnam != nullptr) {
    out.color_rgba = std::array<std::uint8_t, 4>{
        read_u8(*cnam, 0), read_u8(*cnam, 1), read_u8(*cnam, 2), read_u8(*cnam, 3)};
  }
  if (const auto* tnam = reader.sized(Signature::from_string("TNAM"), 4); tnam != nullptr) {
    out.keyword_type = Reader::u32(*tnam, 0);
  }
  return out;
}

WorkshopBudgetConfig decode_workshop_budget(const Environment& env,
                                            std::uint32_t triangles_used,
                                            std::uint32_t draws_used) {
  WorkshopBudgetConfig out;
  out.triangles_used = triangles_used;
  out.draws_used = draws_used;
  if (const auto max_tri = gmst_i32(env, "iWorkshopMaxTriangles"); max_tri && *max_tri > 0) {
    out.max_triangles = static_cast<std::uint32_t>(*max_tri);
    out.gmst_override_mask |= 0x01u;
  }
  if (const auto max_drw = gmst_i32(env, "iWorkshopMaxDraws"); max_drw && *max_drw > 0) {
    out.max_draws = static_cast<std::uint32_t>(*max_drw);
    out.gmst_override_mask |= 0x02u;
  }
  const float tri_pct =
      out.max_triangles > 0 ? static_cast<float>(triangles_used) / static_cast<float>(out.max_triangles) : 1.0f;
  const float draw_pct =
      out.max_draws > 0 ? static_cast<float>(draws_used) / static_cast<float>(out.max_draws) : 1.0f;
  out.percent_used = std::max(tri_pct, draw_pct) * 100.0f;
  out.over_budget = (triangles_used > out.max_triangles) || (draws_used > out.max_draws);
  return out;
}

RadioReceiverData decode_radio_receiver(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) {
    throw WorldDecodeError("expected an ACTI or REFR record");
  }
  const auto rec_sig = ref.record->header.signature;
  if (rec_sig != Signature::from_string("REFR") && rec_sig != Signature::from_string("ACTI")) {
    throw WorldDecodeError("expected an ACTI or REFR record");
  }
  const Reader reader(env, ref);
  RadioReceiverData out;
  out.form_key = ref.record->form_key;

  if (const auto* xrdo = reader.sized(Signature::from_string("XRDO"), k_xrdo_size);
      xrdo != nullptr) {
    out.has_xrdo = true;
    out.frequency = Reader::f32(*xrdo, 0);
    out.min_weak_distance = Reader::f32(*xrdo, 4);
    out.max_weak_distance = Reader::f32(*xrdo, 8);
    out.radio_flags = Reader::u32(*xrdo, 12);
    out.ignores_distance_checks = (out.radio_flags & 0x01u) != 0;
  }

  if (rec_sig == Signature::from_string("ACTI")) {
    out.base_activator = ref.record->form_key;
    apply_activator_fields(env, ref, out);
    return out;
  }

  if (const auto* data = reader.sized(Signature::from_string("DATA"), k_refr_data_size);
      data != nullptr) {
    out.has_placement = true;
    out.position = reader.vec3(*data, 0);
    out.rotation = reader.vec3(*data, 12);
  }
  if (const auto scale = reader.f32(Signature::from_string("XSCL"))) {
    out.scale = *scale;
  }
  out.base_activator = optional_link(reader, Signature::from_string("NAME"));
  if (out.base_activator) {
    if (const auto* base_ref = env.winner(*out.base_activator);
        base_ref != nullptr && base_ref->record != nullptr &&
        base_ref->record->header.signature == Signature::from_string("ACTI")) {
      apply_activator_fields(env, *base_ref, out);
    }
  }
  return out;
}

float radio_compute_signal_strength(const RadioReceiverData& receiver, float distance) noexcept {
  if (!receiver.has_xrdo) return 0.0f;
  if (receiver.ignores_distance_checks) return 1.0f;
  if (distance < 0.0f) distance = 0.0f;
  if (receiver.max_weak_distance <= 0.0f) return 1.0f;
  if (distance <= receiver.min_weak_distance) return 1.0f;
  if (distance >= receiver.max_weak_distance) return 0.0f;
  const float span = receiver.max_weak_distance - receiver.min_weak_distance;
  if (span <= 0.0f) return 0.0f;
  return std::clamp(1.0f - (distance - receiver.min_weak_distance) / span, 0.0f, 1.0f);
}

RadioStationData decode_radio_station(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("QUST"));
  RadioStationData out;
  out.quest = ref.record->form_key;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));

  if (const auto* dnam = reader.unique(Signature::from_string("DNAM")); dnam != nullptr) {
    if (dnam->data.size() < 4) reader.fail(dnam->signature, "must be at least 4 bytes");
    out.quest_flags = Reader::u16(*dnam, 0);
    out.quest_priority = read_u8(*dnam, 2);
    out.quest_type = read_u8(*dnam, 3);
  }

  const auto pnam_sig = Signature::from_string("PNAM");
  for (const auto* scen_ref : env.winners_of(Signature::from_string("SCEN"))) {
    if (scen_ref == nullptr || scen_ref->record == nullptr) continue;
    bool matches_quest = false;
    for (const auto& sub : scen_ref->record->subrecords) {
      if (sub.signature == pnam_sig && sub.data.size() == 4 &&
          env.resolve_link(*scen_ref, RawFormId{Reader::u32(sub, 0)}) == out.quest) {
        matches_quest = true;
        break;
      }
    }
    if (!matches_quest) continue;
    const auto scene = decode_scene(env, *scen_ref);
    if (!scene.parent_quest || *scene.parent_quest != out.quest) continue;
    const bool has_radio = std::any_of(scene.actions.begin(), scene.actions.end(),
                                       [](const SceneAction& action) {
                                         return action.type == static_cast<std::uint16_t>(SceneActionType::radio);
                                       });
    if (has_radio) ++out.radio_scene_count;
  }

  const auto qnam_sig = Signature::from_string("QNAM");
  std::vector<FormKey> ordered_topics;
  std::unordered_set<FormKey> topic_keys;
  for (const auto* dial_ref : env.winners_of(Signature::from_string("DIAL"))) {
    if (dial_ref == nullptr || dial_ref->record == nullptr) continue;
    bool matches_quest = false;
    for (const auto& sub : dial_ref->record->subrecords) {
      if (sub.signature == qnam_sig && sub.data.size() == 4 &&
          env.resolve_link(*dial_ref, RawFormId{Reader::u32(sub, 0)}) == out.quest) {
        matches_quest = true;
        break;
      }
    }
    if (matches_quest) {
      ordered_topics.push_back(dial_ref->record->form_key);
      topic_keys.insert(dial_ref->record->form_key);
    }
  }
  out.topic_count = ordered_topics.size();

  if (topic_keys.empty()) return out;

  std::unordered_map<FormKey, std::vector<FormKey>> topic_to_infos;
  for (std::size_t p = 0; p < env.plugins().size(); ++p) {
    const auto& plugin = env.plugin(p);
    for (const auto& group : plugin.groups) {
      collect_topic_infos_from_group(env, p, group, topic_keys, topic_to_infos);
    }
  }

  std::unordered_set<FormKey> seen_infos;
  for (const auto& topic_key : ordered_topics) {
    const auto it = topic_to_infos.find(topic_key);
    if (it == topic_to_infos.end()) continue;
    for (const auto& info_key : it->second) {
      if (!seen_infos.insert(info_key).second) continue;
      const auto* winner_ref = env.winner(info_key);
      if (winner_ref == nullptr || winner_ref->record == nullptr ||
          winner_ref->record->header.flags.is_deleted()) {
        continue;
      }
      const auto decoded = decode_dialogue_info(env, *winner_ref);
      RadioBroadcastEntry entry;
      entry.topic = topic_key;
      entry.info = info_key;
      entry.speaker = decoded.speaker;
      entry.shared_info = decoded.shared_info;
      entry.start_scene = decoded.start_scene;
      if (decoded.data) entry.info_flags = (*decoded.data)[0];
      if (const auto reset = decoded.reset_hours()) {
        entry.has_reset_hours = true;
        entry.reset_hours = *reset;
      }
      entry.response_count = decoded.responses.size();
      entry.condition_count = decoded.conditions.size();
      if (!decoded.responses.empty()) {
        const auto& first = decoded.responses.front();
        if (!first.sound.owner().empty()) entry.sound = first.sound;
        if (first.text.kind == NameKind::inline_text && !first.text.text.empty()) {
          entry.first_response_text = std::string(first.text.text);
        }
      }
      const bool has_spoken_text = entry.first_response_text && !entry.first_response_text->empty();
      entry.is_dj_commentary = entry.speaker.has_value() || has_spoken_text;
      entry.is_music_track = entry.sound.has_value() && !entry.is_dj_commentary;
      out.entries.push_back(std::move(entry));
    }
  }

  return out;
}

}  // namespace fo4::env
