#include "fo4/environment/ui_hud_barter_decoders.hpp"

#include "fo4/schema/ctda.hpp"
#include "record_reader.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

using detail::Reader;

constexpr float k_rad_to_deg = 57.29577951308232f;
constexpr std::uint16_t k_ctda_fn_has_perk = 448;
constexpr std::uint32_t k_fact_flag_vendor = 0x00004000u;

std::uint8_t read_u8(const Subrecord& sub, std::size_t offset) {
  return std::to_integer<std::uint8_t>(sub.data[offset]);
}

std::int16_t read_i16(const Subrecord& sub, std::size_t offset) {
  std::int16_t value = 0;
  std::memcpy(&value, sub.data.data() + offset, sizeof(value));
  return value;
}

void read_weapon_vats(const Reader& reader, std::uint16_t version, UiBindingMetadata& out) {
  const std::size_t ap_cost_at = version >= 123 ? 112 : version >= 108 ? 108 : 111;
  const auto* dnam = reader.unique(Signature::from_string("DNAM"));
  if (dnam == nullptr || version < 87 || dnam->data.size() < ap_cost_at + 4) return;
  out.has_vats_data = true;
  out.vats_ap_cost = Reader::f32(*dnam, ap_cost_at);
}

std::optional<FormKey> non_empty_link(FormKey key) {
  if (key.owner().empty()) return std::nullopt;
  return key;
}

std::optional<FormKey> optional_link(const Reader& reader, Signature s) {
  const auto linked = reader.link(s);
  if (!linked) return std::nullopt;
  return non_empty_link(*linked);
}

std::optional<FormKey> optional_link_at(const Reader& reader,
                                        const Subrecord& sub,
                                        std::size_t offset) {
  return non_empty_link(reader.link_at(sub, offset));
}

std::optional<std::string> optional_zstring(const Reader& reader, Signature s) {
  const auto* sub = reader.unique(s);
  if (sub == nullptr) return std::nullopt;
  const auto text = zstring_view(sub->data);
  if (!text) return std::nullopt;
  return std::string(*text);
}

std::optional<schema::LocalizedString> optional_lstring(const Environment& env,
                                                        const Reader& reader,
                                                        Signature s) {
  const auto* sub = reader.unique(s);
  if (sub == nullptr) return std::nullopt;
  try {
    return schema::read_localized_string(env.plugin(reader.ref().plugin),
                                         reader.ref().record->header.signature,
                                         s,
                                         *sub);
  } catch (const std::exception& error) {
    reader.fail(s, error.what());
  }
}

bool read_gmst_float(const Environment& env,
                     std::string_view editor_id,
                     float& out,
                     std::uint32_t& overridden_count) {
  const auto* ref = env.find_by_editor_id(editor_id, Signature::from_string("GMST"));
  if (ref == nullptr || ref->record == nullptr) return false;
  const auto* data = Reader::unique(*ref->record, Signature::from_string("DATA"));
  if (data == nullptr || data->data.size() < 4) return false;
  out = Reader::f32(*data, 0);
  ++overridden_count;
  return true;
}

bool read_gmst_i32(const Environment& env,
                   std::string_view editor_id,
                   std::int32_t& out,
                   std::uint32_t& overridden_count) {
  const auto* ref = env.find_by_editor_id(editor_id, Signature::from_string("GMST"));
  if (ref == nullptr || ref->record == nullptr) return false;
  const auto* data = Reader::unique(*ref->record, Signature::from_string("DATA"));
  if (data == nullptr || data->data.size() < 4) return false;
  out = Reader::i32(*data, 0);
  ++overridden_count;
  return true;
}

float wrap_angle_deg(float deg) {
  float wrapped = std::fmod(deg + 180.0f, 360.0f);
  if (wrapped < 0.0f) wrapped += 360.0f;
  return wrapped - 180.0f;
}

std::uint32_t clamp_price_u32(double value, std::uint32_t min_value) {
  if (!std::isfinite(value)) return min_value;
  const double rounded = std::round(value);
  const double lo = static_cast<double>(min_value);
  const double hi = static_cast<double>(std::numeric_limits<std::uint32_t>::max());
  if (rounded <= lo) return min_value;
  if (rounded >= hi) return std::numeric_limits<std::uint32_t>::max();
  return static_cast<std::uint32_t>(rounded);
}

bool read_item_value_weight(const Record& record, std::uint32_t& out_value, float& out_weight) {
  const auto sig = record.header.signature;
  const auto* data = Reader::unique(record, Signature::from_string("DATA"));
  if (data == nullptr) return false;
  if ((sig == Signature::from_string("MISC") || sig == Signature::from_string("KEYM") ||
       sig == Signature::from_string("BOOK") || sig == Signature::from_string("NOTE") ||
       sig == Signature::from_string("ARMO")) &&
      data->data.size() >= 8) {
    out_value = Reader::u32(*data, 0);
    out_weight = Reader::f32(*data, 4);
    return true;
  }
  if (sig == Signature::from_string("WEAP") && data->data.size() >= 12) {
    out_value = Reader::u32(*data, 0);
    out_weight = Reader::f32(*data, 4);
    return true;
  }
  if (sig == Signature::from_string("AMMO") && data->data.size() >= 8) {
    out_value = Reader::u32(*data, 0);
    out_weight = Reader::f32(*data, 4);
    return true;
  }
  if (sig == Signature::from_string("ALCH") && data->data.size() >= 4) {
    out_weight = Reader::f32(*data, 0);
    const auto* enit = Reader::unique(record, Signature::from_string("ENIT"));
    out_value = (enit != nullptr && enit->data.size() >= 4) ? Reader::u32(*enit, 0) : 0u;
    return true;
  }
  return false;
}

std::size_t count_keywords(const Record& record) {
  const auto* kwda = Reader::unique(record, Signature::from_string("KWDA"));
  if (kwda == nullptr) return 0;
  return kwda->data.size() / 4;
}

void read_vendor_from_faction(const Environment& env, const RecordRef& fact_ref, VendorInfo& out) {
  const Reader reader(env, fact_ref, Signature::from_string("FACT"));
  out.vendor_faction = fact_ref.record->form_key;
  if (const auto* data = reader.unique(Signature::from_string("DATA"));
      data != nullptr && data->data.size() >= 4) {
    if ((Reader::u32(*data, 0) & k_fact_flag_vendor) != 0u) out.is_vendor = true;
  }
  out.buy_sell_list = optional_link(reader, Signature::from_string("VEND"));
  out.merchant_container_ref = optional_link(reader, Signature::from_string("VENC"));
  if (const auto* venv = reader.unique(Signature::from_string("VENV"));
      venv != nullptr && venv->data.size() >= 10) {
    out.is_vendor = true;
    out.has_hours = true;
    out.start_hour = Reader::u16(*venv, 0);
    out.end_hour = Reader::u16(*venv, 2);
    out.radius = Reader::u16(*venv, 4);
    out.only_buys_stolen = read_u8(*venv, 8) != 0;
    out.not_buy_sell = read_u8(*venv, 9) != 0;
  }
  if (out.merchant_container_ref) {
    out.is_vendor = true;
    if (const auto* chest_ref = env.winner(*out.merchant_container_ref);
        chest_ref != nullptr && chest_ref->record != nullptr) {
      const Reader chest_reader(env, *chest_ref);
      out.merchant_container_base = optional_link(chest_reader, Signature::from_string("NAME"));
    }
  }
}

std::uint8_t lock_tier_from_level(const LockpickCurveConfig& cfg, std::uint8_t level) {
  if (level == 0) return 0;
  if (level >= 254) return 5;
  const auto lvl = static_cast<std::int32_t>(level);
  if (lvl <= cfg.max_level_novice) return 1;
  if (lvl <= cfg.max_level_advanced) return 2;
  if (lvl <= cfg.max_level_expert) return 3;
  return 4;
}

}  // namespace

HudStealthConfig decode_hud_stealth_config(const Environment& env) {
  HudStealthConfig out;
  read_gmst_float(env, "fMapMarkerMaxVisibleDistance", out.compass_max_visible_distance, out.overridden_count);
  read_gmst_float(env, "fMapMarkerMinVisibleDistance", out.compass_min_visible_distance, out.overridden_count);
  read_gmst_float(env, "fCompassIconMaxScale", out.compass_icon_max_scale, out.overridden_count);
  read_gmst_float(env, "fCompassIconMinScale", out.compass_icon_min_scale, out.overridden_count);
  read_gmst_float(env, "fSneakMaxDistance", out.sneak_max_distance, out.overridden_count);
  read_gmst_float(env, "fSneakRunningMult", out.sneak_running_mult, out.overridden_count);
  read_gmst_float(env, "fSneakLightMult", out.sneak_light_mult, out.overridden_count);
  read_gmst_float(env, "fSneakEquippedWeightBase", out.sneak_equipped_weight_base, out.overridden_count);
  read_gmst_float(env, "fSneakEquippedWeightMult", out.sneak_equipped_weight_mult, out.overridden_count);
  read_gmst_float(env, "fSneakActionMult", out.sneak_action_mult, out.overridden_count);
  read_gmst_i32(env, "iDetectionLevelCaution", out.detection_level_caution, out.overridden_count);
  read_gmst_i32(env, "iDetectionLevelDanger", out.detection_level_danger, out.overridden_count);
  read_gmst_float(env, "fActivatePickLength", out.activate_pick_length, out.overridden_count);
  read_gmst_float(env, "fActivatePickRadius", out.activate_pick_radius, out.overridden_count);
  read_gmst_float(env, "fPowerArmorBatteryDrainRate", out.power_armor_battery_drain_rate, out.overridden_count);
  read_gmst_float(env, "fPowerArmorLowBatteryThreshold", out.power_armor_low_battery_threshold, out.overridden_count);
  read_gmst_float(env, "fPowerArmorSprintDrainMult", out.power_armor_sprint_drain_mult, out.overridden_count);
  return out;
}

CompassMarkerInfo resolve_compass_marker(const Environment& env,
                                         const RecordRef& ref,
                                         float viewer_x,
                                         float viewer_y,
                                         float viewer_z,
                                         float viewer_yaw_deg) {
  if (ref.record == nullptr) throw WorldDecodeError("compass marker record is null");
  const auto sig = ref.record->header.signature;
  if (sig != Signature::from_string("REFR") && sig != Signature::from_string("LCTN")) {
    throw WorldDecodeError("expected a REFR or LCTN record");
  }
  const Reader reader(env, ref);
  CompassMarkerInfo out;
  out.record = ref.record->form_key;

  const RecordRef* marker_ref = nullptr;
  if (sig == Signature::from_string("LCTN")) {
    out.location = ref.record->form_key;
    out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
    if (const auto mnam = optional_link(reader, Signature::from_string("MNAM"))) {
      out.marker_ref = *mnam;
      marker_ref = env.winner(*mnam);
    }
  } else {
    marker_ref = &ref;
    out.marker_ref = ref.record->form_key;
    out.location = optional_link(reader, Signature::from_string("XLCN"));
  }

  if (marker_ref != nullptr && marker_ref->record != nullptr) {
    const Reader mreader(env, *marker_ref);
    if (!out.full_name) {
      out.full_name = optional_lstring(env, mreader, Signature::from_string("FULL"));
    }
    out.has_map_marker = mreader.unique(Signature::from_string("XMRK")) != nullptr;
    if (const auto* tnam = mreader.unique(Signature::from_string("TNAM"));
        tnam != nullptr && tnam->data.size() >= 2) {
      out.marker_type = Reader::u16(*tnam, 0);
    }
    if (const auto* fnam = mreader.unique(Signature::from_string("FNAM"));
        fnam != nullptr && !fnam->data.empty()) {
      out.marker_flags = read_u8(*fnam, 0);
    }
    if (const auto* data = mreader.unique(Signature::from_string("DATA"));
        data != nullptr && data->data.size() >= 12) {
      out.has_position = true;
      out.world_pos = mreader.vec3(*data, 0);
      const float dx = out.world_pos[0] - viewer_x;
      const float dy = out.world_pos[1] - viewer_y;
      const float dz = out.world_pos[2] - viewer_z;
      out.delta_z = dz;
      out.distance_2d = std::sqrt(dx * dx + dy * dy);
      out.distance_3d = std::sqrt(dx * dx + dy * dy + dz * dz);
      const float world_bearing_deg = std::atan2(dx, dy) * k_rad_to_deg;
      out.bearing_deg = wrap_angle_deg(world_bearing_deg - viewer_yaw_deg);
      const auto cfg = decode_hud_stealth_config(env);
      out.within_visible_range = (out.distance_2d <= cfg.compass_max_visible_distance &&
                                  out.distance_2d >= cfg.compass_min_visible_distance);
    }
  }
  return out;
}

HolotapeInfo decode_holotape_info(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("NOTE"));
  HolotapeInfo out;
  out.record = ref.record->form_key;
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  if (const auto* dnam = reader.unique(Signature::from_string("DNAM"));
      dnam != nullptr && !dnam->data.empty()) {
    out.note_type = read_u8(*dnam, 0);
  }
  out.program_swf = optional_zstring(reader, Signature::from_string("PNAM"));
  out.target_form = optional_link(reader, Signature::from_string("SNAM"));
  out.model = optional_zstring(reader, Signature::from_string("MODL"));
  out.pickup_sound = optional_link(reader, Signature::from_string("YNAM"));
  out.putdown_sound = optional_link(reader, Signature::from_string("ZNAM"));
  if (const auto* data = reader.unique(Signature::from_string("DATA"));
      data != nullptr && data->data.size() >= 8) {
    out.value = Reader::u32(*data, 0);
    out.weight = Reader::f32(*data, 4);
  }
  const std::uint8_t ntype = out.note_type.value_or(255u);
  out.is_minigame = (ntype == 2u) && out.program_swf.has_value() && !out.program_swf->empty();
  out.has_terminal = (ntype == 3u) && out.target_form.has_value();
  out.has_voice_or_sound = (ntype == 0u || ntype == 1u);
  return out;
}

PipboyCategoryInfo classify_pipboy_record(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("pipboy record is null");
  const Reader reader(env, ref);
  PipboyCategoryInfo out;
  out.record = ref.record->form_key;
  out.keyword_count = count_keywords(*ref.record);
  out.has_value_weight = read_item_value_weight(*ref.record, out.value, out.weight);

  const auto sig = ref.record->header.signature;
  if (sig == Signature::from_string("WEAP")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::weapons;
  } else if (sig == Signature::from_string("ARMO")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::apparel;
  } else if (sig == Signature::from_string("ALCH")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::aid;
  } else if (sig == Signature::from_string("AMMO")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::ammo;
  } else if (sig == Signature::from_string("OMOD")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::mods;
    out.is_mod = true;
  } else if (sig == Signature::from_string("NOTE")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::misc;
    out.is_holotape = true;
  } else if (sig == Signature::from_string("BOOK")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::misc;
    out.is_magazine_or_book = true;
  } else if (sig == Signature::from_string("KEYM")) {
    out.tab = PipboyTab::inv;
    out.subtab = PipboySubtab::misc;
    out.is_quest_item = true;
  } else if (sig == Signature::from_string("MISC")) {
    out.tab = PipboyTab::inv;
    const auto cvpa_sig = Signature::from_string("CVPA");
    const bool has_cvpa = std::any_of(
        ref.record->subrecords.begin(), ref.record->subrecords.end(),
        [&](const Subrecord& sub) { return sub.signature == cvpa_sig; });
    if (has_cvpa) {
      out.subtab = PipboySubtab::junk;
      out.is_junk = true;
    } else {
      out.subtab = PipboySubtab::misc;
    }
  } else if (sig == Signature::from_string("QUST")) {
    out.tab = PipboyTab::data;
    out.subtab = PipboySubtab::quests;
    out.is_quest_item = true;
  } else if (sig == Signature::from_string("PERK")) {
    out.tab = PipboyTab::stat;
    out.subtab = PipboySubtab::stats;
  } else if (sig == Signature::from_string("LCTN") || sig == Signature::from_string("REFR")) {
    out.tab = PipboyTab::map;
    out.subtab = PipboySubtab::world_map;
  } else if (sig == Signature::from_string("MUST") || sig == Signature::from_string("MUSC")) {
    out.tab = PipboyTab::radio;
    out.subtab = PipboySubtab::radio;
  }
  return out;
}

SpeechChallengeChances decode_speech_challenge_chances(const Environment& env) {
  SpeechChallengeChances out;
  std::uint32_t easy_count = 0;
  std::uint32_t medium_count = 0;
  std::uint32_t hard_count = 0;
  out.has_easy = read_gmst_float(env, "fSpeechChallengeEasyChance", out.easy_chance, easy_count);
  out.has_medium = read_gmst_float(env, "fSpeechChallengeMediumChance", out.medium_chance, medium_count);
  out.has_hard = read_gmst_float(env, "fSpeechChallengeHardChance", out.hard_chance, hard_count);
  return out;
}

FavoritesVatsDialogueUiConfig decode_favorites_vats_dialogue_ui_config(const Environment& env) {
  FavoritesVatsDialogueUiConfig out;
  read_gmst_i32(env, "iFavoritesCrossSlots", out.favorites_cross_slots, out.overridden_count);
  read_gmst_i32(env, "iFavoritesArmDepth", out.favorites_arm_depth, out.overridden_count);
  read_gmst_float(env, "fVATSMaxEngageDistance", out.vats_max_engage_distance, out.overridden_count);
  read_gmst_float(env, "fVATSHitChanceMult", out.vats_hit_chance_mult, out.overridden_count);
  read_gmst_float(env, "fAVDActionPointsBase", out.vats_action_points_base, out.overridden_count);
  read_gmst_float(env, "fVATSCriticalChargeBase", out.vats_critical_charge_base, out.overridden_count);
  read_gmst_float(env, "fVATSPlayerDamageMult", out.vats_player_damage_mult, out.overridden_count);
  read_gmst_float(env, "fVATSTimeScale", out.vats_time_scale, out.overridden_count);
  read_gmst_float(env, "fDialogueCameraMaxDistance", out.dialogue_camera_max_distance, out.overridden_count);
  read_gmst_float(env, "fDialogueSubtitleMaxDistance", out.dialogue_subtitle_max_distance, out.overridden_count);
  const auto speech = decode_speech_challenge_chances(env);
  out.speech_challenge_easy_chance = speech.easy_chance;
  out.speech_challenge_medium_chance = speech.medium_chance;
  out.speech_challenge_hard_chance = speech.hard_chance;
  if (speech.has_easy) ++out.overridden_count;
  if (speech.has_medium) ++out.overridden_count;
  if (speech.has_hard) ++out.overridden_count;
  return out;
}

UiBindingMetadata decode_ui_binding_metadata(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("ui binding record is null");
  const Reader reader(env, ref);
  UiBindingMetadata out;
  out.record = ref.record->form_key;
  out.equip_type = optional_link(reader, Signature::from_string("ETYP"));

  const auto sig = ref.record->header.signature;
  if (sig == Signature::from_string("WEAP")) {
    out.can_favorite = true;
    out.default_slot_group = 1;
    read_weapon_vats(reader, ref.record->header.form_version, out);
  } else if (sig == Signature::from_string("ALCH")) {
    out.can_favorite = true;
    out.default_slot_group = 2;
  } else if (sig == Signature::from_string("ARMO")) {
    out.can_favorite = true;
    out.default_slot_group = 3;
  } else if (sig == Signature::from_string("BPTD")) {
    out.has_vats_data = true;
    for (const auto& sub : ref.record->subrecords) {
      if (sub.signature == Signature::from_string("BPND")) ++out.vats_body_part_count;
    }
  } else if (sig == Signature::from_string("INFO")) {
    if (const auto* enam = reader.unique(Signature::from_string("ENAM"));
        enam != nullptr && enam->data.size() >= 2) {
      const auto flags = Reader::u16(*enam, 0);
      out.dialogue_response_slot = static_cast<std::uint8_t>((flags & 0x03u) + 1u);
    }
    if (const auto* iovr = reader.unique(Signature::from_string("IOVR"));
        iovr != nullptr && !iovr->data.empty()) {
      out.speech_challenge_level = read_u8(*iovr, 0);
    }
    out.camera_target_form = optional_link(reader, Signature::from_string("ANAM"));
    if (!out.camera_target_form) {
      out.camera_target_form = optional_link(reader, Signature::from_string("QNAM"));
    }
  } else if (sig == Signature::from_string("DIAL")) {
    if (const auto* data = reader.unique(Signature::from_string("DATA"));
        data != nullptr && data->data.size() >= 3) {
      out.dialogue_response_slot = read_u8(*data, 2);
    }
  }
  return out;
}

BarterCurveConfig decode_barter_curve_config(const Environment& env) {
  BarterCurveConfig out;
  read_gmst_float(env, "fBarterMax", out.barter_max, out.overridden_count);
  read_gmst_float(env, "fBarterMin", out.barter_min, out.overridden_count);
  read_gmst_float(env, "fBarterBuyMin", out.barter_buy_min, out.overridden_count);
  read_gmst_float(env, "fBarterSellMax", out.barter_sell_max, out.overridden_count);
  read_gmst_float(env, "fBarterCharismaMult", out.charisma_slope, out.overridden_count);
  return out;
}

BarterPriceQuote evaluate_barter_prices(const BarterCurveConfig& cfg,
                                        float base_value,
                                        float charisma,
                                        float buy_perk_mult,
                                        float sell_perk_mult) {
  BarterPriceQuote out;
  const float safe_min_buy = (std::isfinite(cfg.barter_min) && std::isfinite(cfg.barter_buy_min))
                                 ? std::max(0.01f, std::max(cfg.barter_min, cfg.barter_buy_min))
                                 : 1.0f;
  const float safe_sell_max = (std::isfinite(cfg.barter_sell_max) && cfg.barter_sell_max > 0.0f)
                                  ? cfg.barter_sell_max
                                  : 0.0f;
  const float safe_charisma = std::isfinite(charisma) ? charisma : 0.0f;
  const float safe_buy_perk = (std::isfinite(buy_perk_mult) && buy_perk_mult > 0.0f) ? buy_perk_mult : 1.0f;
  const float safe_sell_perk = (std::isfinite(sell_perk_mult) && sell_perk_mult >= 0.0f) ? sell_perk_mult : 0.0f;
  const float raw_buy = (cfg.barter_max - safe_charisma * cfg.charisma_slope) * safe_buy_perk;
  out.buy_multiplier = std::isfinite(raw_buy) ? std::max(safe_min_buy, raw_buy) : safe_min_buy;
  const float raw_sell = (out.buy_multiplier > 0.0f ? (1.0f / out.buy_multiplier) : 0.0f) * safe_sell_perk;
  out.sell_multiplier = std::isfinite(raw_sell) ? std::clamp(raw_sell, 0.0f, safe_sell_max) : 0.0f;
  if (std::isfinite(base_value) && base_value > 0.0f) {
    out.buy_price = clamp_price_u32(static_cast<double>(base_value) * static_cast<double>(out.buy_multiplier), 1u);
    out.sell_price = clamp_price_u32(static_cast<double>(base_value) * static_cast<double>(out.sell_multiplier), 0u);
  }
  return out;
}

VendorInfo decode_vendor_info(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("vendor record is null");
  const auto sig = ref.record->header.signature;
  if (sig != Signature::from_string("FACT") && sig != Signature::from_string("NPC_")) {
    throw WorldDecodeError("expected a FACT or NPC_ record");
  }
  VendorInfo out;
  out.source_record = ref.record->form_key;
  if (sig == Signature::from_string("FACT")) {
    read_vendor_from_faction(env, ref, out);
    return out;
  }
  const Reader npc_reader(env, ref, Signature::from_string("NPC_"));
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != Signature::from_string("SNAM") || sub.data.size() < 4) continue;
    const auto fact_key = optional_link_at(npc_reader, sub, 0);
    if (!fact_key) continue;
    const auto* fact_ref = env.winner(*fact_key);
    if (fact_ref == nullptr || fact_ref->record == nullptr) continue;
    VendorInfo candidate;
    candidate.source_record = out.source_record;
    read_vendor_from_faction(env, *fact_ref, candidate);
    if (candidate.is_vendor) return candidate;
  }
  return out;
}

QuickLootPreview resolve_quickloot_preview(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("quickloot record is null");
  const auto sig = ref.record->header.signature;
  if (sig != Signature::from_string("REFR") &&
      sig != Signature::from_string("CONT") &&
      sig != Signature::from_string("NPC_")) {
    throw WorldDecodeError("expected a REFR, CONT, or NPC_ record");
  }
  const Reader reader(env, ref);
  QuickLootPreview out;
  out.source_record = ref.record->form_key;

  const RecordRef* inventory_ref = &ref;
  if (sig == Signature::from_string("REFR")) {
    if (const auto* xloc = reader.unique(Signature::from_string("XLOC"));
        xloc != nullptr && !xloc->data.empty()) {
      out.lock_level = read_u8(*xloc, 0);
      out.is_locked = (out.lock_level > 0);
    }
    if (const auto xown = optional_link(reader, Signature::from_string("XOWN"))) {
      out.is_owned = true;
      out.owner = *xown;
    }
    if (const auto base = optional_link(reader, Signature::from_string("NAME"))) {
      out.base_record = *base;
      inventory_ref = env.winner(*base);
    } else {
      inventory_ref = nullptr;
    }
  } else {
    out.base_record = ref.record->form_key;
  }

  if (inventory_ref != nullptr && inventory_ref->record != nullptr) {
    const Reader inv_reader(env, *inventory_ref);
    out.display_name = optional_lstring(env, inv_reader, Signature::from_string("FULL"));
    for (const auto& sub : inventory_ref->record->subrecords) {
      if (sub.signature != Signature::from_string("CNTO") || sub.data.size() < 8) continue;
      const auto item_key = optional_link_at(inv_reader, sub, 0);
      if (!item_key) continue;
      QuickLootItem entry;
      entry.item = *item_key;
      entry.count = Reader::i32(sub, 4);
      if (const auto* item_ref = env.winner(*item_key);
          item_ref != nullptr && item_ref->record != nullptr) {
        entry.has_stats = read_item_value_weight(*item_ref->record, entry.unit_value, entry.unit_weight);
      }
      if (entry.count > 0) {
        const auto cnt = static_cast<std::uint32_t>(entry.count);
        out.total_item_count += cnt;
        if (entry.has_stats) {
          out.total_value += entry.unit_value * cnt;
          out.total_weight += entry.unit_weight * static_cast<float>(cnt);
        }
      }
      out.items.push_back(std::move(entry));
    }
  }
  out.is_empty = out.items.empty();
  return out;
}

LockpickCurveConfig decode_lockpick_curve_config(const Environment& env) {
  LockpickCurveConfig out;
  read_gmst_float(env, "fLockpickSkillSweetSpotBase", out.sweet_spot_base_deg, out.overridden_count);
  read_gmst_float(env, "fLockpickSkillSweetSpotMult", out.sweet_spot_level_mult, out.overridden_count);
  read_gmst_float(env, "fLockpickSkillPartialPickBase", out.partial_pick_base_deg, out.overridden_count);
  read_gmst_float(env, "fLockpickSkillPartialPickMult", out.partial_pick_level_mult, out.overridden_count);
  read_gmst_float(env, "fLockpickBreakBase", out.pick_break_base, out.overridden_count);
  read_gmst_float(env, "fLockpickBreakMult", out.pick_break_level_mult, out.overridden_count);
  read_gmst_i32(env, "iLockLevelMaxVeryEasy", out.max_level_novice, out.overridden_count);
  read_gmst_i32(env, "iLockLevelMaxEasy", out.max_level_advanced, out.overridden_count);
  read_gmst_i32(env, "iLockLevelMaxAverage", out.max_level_expert, out.overridden_count);
  read_gmst_i32(env, "iLockLevelMaxHard", out.max_level_master, out.overridden_count);
  return out;
}

LockpickDifficultyProfile evaluate_lockpick_difficulty(const LockpickCurveConfig& cfg,
                                                       std::uint8_t lock_level,
                                                       float perk_sweet_spot_mult) {
  LockpickDifficultyProfile out;
  out.tier = lock_tier_from_level(cfg, lock_level);
  const float lvl = static_cast<float>(lock_level);
  const float base_sweet = cfg.sweet_spot_base_deg + cfg.sweet_spot_level_mult * lvl;
  out.sweet_spot_angle_deg = std::max(2.0f, base_sweet * std::max(0.1f, perk_sweet_spot_mult));
  const float base_partial = cfg.partial_pick_base_deg + cfg.partial_pick_level_mult * lvl;
  out.partial_angle_deg = std::max(out.sweet_spot_angle_deg, base_partial);
  out.pick_break_rate = std::max(0.1f, cfg.pick_break_base + cfg.pick_break_level_mult * lvl);
  out.required_perk_rank = (out.tier >= 2 && out.tier <= 4) ? static_cast<std::uint8_t>(out.tier - 1u) : 0u;
  return out;
}

TerminalHackingInfo decode_terminal_hacking_info(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("terminal record is null");
  const auto sig = ref.record->header.signature;
  if (sig != Signature::from_string("TERM") && sig != Signature::from_string("REFR")) {
    throw WorldDecodeError("expected a TERM or REFR record");
  }
  TerminalHackingInfo out;
  const RecordRef* term_ref = &ref;
  if (sig == Signature::from_string("REFR")) {
    const Reader r(env, ref, Signature::from_string("REFR"));
    out.source_ref = ref.record->form_key;
    if (const auto* xloc = r.unique(Signature::from_string("XLOC"));
        xloc != nullptr && !xloc->data.empty()) {
      out.has_lock_level = true;
      out.lock_level = read_u8(*xloc, 0);
    }
    const auto base = optional_link(r, Signature::from_string("NAME"));
    if (!base) throw WorldDecodeError("REFR has no NAME base terminal");
    term_ref = env.winner(*base);
    if (term_ref == nullptr || term_ref->record == nullptr ||
        term_ref->record->header.signature != Signature::from_string("TERM")) {
      throw WorldDecodeError("REFR NAME does not resolve to a TERM record");
    }
  }

  const Reader treader(env, *term_ref, Signature::from_string("TERM"));
  out.terminal = term_ref->record->form_key;
  out.full_name = optional_lstring(env, treader, Signature::from_string("FULL"));
  out.header_text = optional_lstring(env, treader, Signature::from_string("NAM0"));
  out.welcome_text = optional_lstring(env, treader, Signature::from_string("WNAM"));

  if (!out.has_lock_level) {
    if (const auto* dnam = treader.unique(Signature::from_string("DNAM"));
        dnam != nullptr && !dnam->data.empty()) {
      out.has_lock_level = true;
      out.lock_level = read_u8(*dnam, 0);
    }
  }

  for (const auto& sub : term_ref->record->subrecords) {
    if (sub.signature == Signature::from_string("BTXT")) {
      ++out.body_text_count;
    } else if (sub.signature == Signature::from_string("ITXT")) {
      ++out.menu_item_count;
    } else if (sub.signature == Signature::from_string("TNAM") && sub.data.size() >= 4) {
      if (const auto sub_term = optional_link_at(treader, sub, 0)) {
        out.sub_terminals.push_back(*sub_term);
      }
    } else if (sub.signature == Signature::from_string("CNTO") && sub.data.size() >= 4) {
      if (const auto holo = optional_link_at(treader, sub, 0)) {
        out.holotapes.push_back(*holo);
      }
    }
  }

  const auto lock_cfg = decode_lockpick_curve_config(env);
  out.hacking_difficulty_tier = out.has_lock_level ? lock_tier_from_level(lock_cfg, out.lock_level) : 0u;
  out.required_perk_rank = (out.hacking_difficulty_tier >= 2 && out.hacking_difficulty_tier <= 4)
                               ? static_cast<std::uint8_t>(out.hacking_difficulty_tier - 1u)
                               : 0u;
  switch (out.hacking_difficulty_tier) {
    case 1: out.word_length = 4; break;
    case 2: out.word_length = 7; break;
    case 3: out.word_length = 9; break;
    case 4: out.word_length = 11; break;
    default: out.word_length = 4; break;
  }
  std::uint32_t ignored = 0;
  std::int32_t max_words = 12;
  std::int32_t max_attempts = 4;
  read_gmst_i32(env, "iHackingMaxWords", max_words, ignored);
  read_gmst_i32(env, "iHackingMaxAttempts", max_attempts, ignored);
  read_gmst_float(env, "fHackingLockoutSeconds", out.lockout_seconds, ignored);
  out.word_count = static_cast<std::uint32_t>(std::max<std::int32_t>(1, max_words));
  out.max_attempts = static_cast<std::uint32_t>(std::max<std::int32_t>(1, max_attempts));
  return out;
}

CraftingRecipeResolved resolve_crafting_recipe(const Environment& env, const RecordRef& ref) {
  const Reader reader(env, ref, Signature::from_string("COBJ"));
  CraftingRecipeResolved out;
  out.recipe = ref.record->form_key;
  out.workbench_keyword = optional_link(reader, Signature::from_string("BNAM"));
  out.created_object = optional_link(reader, Signature::from_string("CNAM"));
  out.description = optional_lstring(env, reader, Signature::from_string("DESC"));

  if (const auto* intv = reader.unique(Signature::from_string("INTV"));
      intv != nullptr && intv->data.size() >= 2) {
    out.created_count = Reader::u16(*intv, 0);
    if (intv->data.size() >= 4) out.priority = Reader::u16(*intv, 2);
  }

  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature == Signature::from_string("FNAM")) {
      for (std::size_t off = 0; off + 4 <= sub.data.size(); off += 4) {
        const auto kw_key = optional_link_at(reader, sub, off);
        if (!kw_key) continue;
        CraftingCategoryEntry cat;
        cat.keyword = *kw_key;
        if (const auto* kw_ref = env.winner(*kw_key);
            kw_ref != nullptr && kw_ref->record != nullptr) {
          const Reader kw_reader(env, *kw_ref);
          cat.editor_id = optional_zstring(kw_reader, Signature::from_string("EDID"));
          cat.full_name = optional_lstring(env, kw_reader, Signature::from_string("FULL"));
        }
        out.categories.push_back(std::move(cat));
      }
    } else if (sub.signature == Signature::from_string("FVPA")) {
      for (std::size_t off = 0; off + 8 <= sub.data.size(); off += 8) {
        const auto form_key = optional_link_at(reader, sub, off);
        if (!form_key) continue;
        CraftingIngredient ing;
        ing.form = *form_key;
        ing.count = Reader::u32(sub, off + 4);
        if (const auto* target = env.winner(*form_key);
            target != nullptr && target->record != nullptr) {
          ing.is_component = (target->record->header.signature == Signature::from_string("CMPO"));
        }
        out.ingredients.push_back(std::move(ing));
      }
    }
  }

  try {
    for (const auto& cond : read_ctda_conditions(*ref.record)) {
      if (cond.function != k_ctda_fn_has_perk || cond.param1 == 0) continue;
      const auto perk_key = env.resolve_link(ref, RawFormId{static_cast<std::uint32_t>(cond.param1)});
      if (perk_key.owner().empty()) continue;
      const std::uint8_t op = cond.compare_operator();
      if (cond.use_global()) {
        if (op == 0u || op == 1u || op == 2u || op == 3u) {
          out.perk_gates.push_back(CraftingPerkGate{perk_key, 1u});
        }
        continue;
      }
      float cmp = 1.0f;
      std::memcpy(&cmp, &cond.comparison_raw, sizeof(cmp));
      if (!std::isfinite(cmp)) continue;
      float needed = 0.0f;
      if (op == 0u) {
        if (cmp <= 0.0f) continue;
        needed = std::round(cmp);
      } else if (op == 1u) {
        if (cmp != 0.0f) continue;
        needed = 1.0f;
      } else if (op == 2u) {
        needed = (cmp < 0.0f) ? 1.0f : (std::floor(cmp) + 1.0f);
      } else if (op == 3u) {
        if (cmp <= 0.0f) continue;
        needed = std::ceil(cmp);
      } else {
        continue;
      }
      const auto rank = static_cast<std::uint8_t>(std::clamp(needed, 1.0f, 255.0f));
      out.perk_gates.push_back(CraftingPerkGate{perk_key, rank});
    }
  } catch (const std::exception& error) {
    reader.fail(Signature::from_string("CTDA"), error.what());
  }

  if (out.created_object) {
    if (const auto* obj_ref = env.winner(*out.created_object);
        obj_ref != nullptr && obj_ref->record != nullptr) {
      const Reader obj_reader(env, *obj_ref);
      out.preview_model = optional_zstring(obj_reader, Signature::from_string("MODL"));
      if (!out.preview_model) {
        out.preview_model = optional_zstring(obj_reader, Signature::from_string("MOD2"));
      }
      out.preview_transform = optional_link(obj_reader, Signature::from_string("PTRN"));
      if (const auto* obnd = obj_reader.unique(Signature::from_string("OBND"));
          obnd != nullptr && obnd->data.size() >= 12) {
        out.has_preview_bounds = true;
        out.preview_bounds_min = {read_i16(*obnd, 0), read_i16(*obnd, 2), read_i16(*obnd, 4)};
        out.preview_bounds_max = {read_i16(*obnd, 6), read_i16(*obnd, 8), read_i16(*obnd, 10)};
      }
    }
  }

  return out;
}

CraftingCategoryMetadata decode_crafting_category(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) throw WorldDecodeError("crafting category record is null");
  const auto sig = ref.record->header.signature;
  if (sig != Signature::from_string("KYWD") &&
      sig != Signature::from_string("BOBJ") &&
      sig != Signature::from_string("FURN")) {
    throw WorldDecodeError("expected a KYWD, BOBJ, or FURN record");
  }
  const Reader reader(env, ref);
  CraftingCategoryMetadata out;
  out.record = ref.record->form_key;
  out.editor_id = optional_zstring(reader, Signature::from_string("EDID"));
  out.full_name = optional_lstring(env, reader, Signature::from_string("FULL"));
  if (const auto* cnam = reader.unique(Signature::from_string("CNAM"));
      cnam != nullptr && cnam->data.size() >= 4) {
    out.has_color = true;
    out.color_rgba = {read_u8(*cnam, 0), read_u8(*cnam, 1), read_u8(*cnam, 2), read_u8(*cnam, 3)};
  }
  if (const auto* tnam = reader.unique(Signature::from_string("TNAM"));
      tnam != nullptr && tnam->data.size() >= 4) {
    out.keyword_type = Reader::u32(*tnam, 0);
  }
  out.display_model = optional_zstring(reader, Signature::from_string("MODL"));
  if (!out.display_model) {
    out.display_model = optional_zstring(reader, Signature::from_string("DNAM"));
  }
  if (const auto* wbdt = reader.unique(Signature::from_string("WBDT"));
      wbdt != nullptr && !wbdt->data.empty()) {
    out.workbench_type = read_u8(*wbdt, 0);
  }
  out.associated_form = optional_link(reader, Signature::from_string("PNAM"));
  if (!out.associated_form) {
    out.associated_form = optional_link(reader, Signature::from_string("FNAM"));
  }
  return out;
}

}  // namespace fo4::env
