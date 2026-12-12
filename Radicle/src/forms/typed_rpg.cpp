#include "fo4/forms/typed_rpg.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

constexpr Signature sig_gmst = Signature::from_string("GMST");
constexpr Signature sig_mgef = Signature::from_string("MGEF");
constexpr Signature sig_armo = Signature::from_string("ARMO");
constexpr Signature sig_innr = Signature::from_string("INNR");
constexpr Signature sig_omod = Signature::from_string("OMOD");

constexpr Signature sig_edid = Signature::from_string("EDID");
constexpr Signature sig_full = Signature::from_string("FULL");
constexpr Signature sig_desc = Signature::from_string("DESC");
constexpr Signature sig_data = Signature::from_string("DATA");
constexpr Signature sig_dnam = Signature::from_string("DNAM");
constexpr Signature sig_fnam = Signature::from_string("FNAM");
constexpr Signature sig_dama = Signature::from_string("DAMA");
constexpr Signature sig_bod2 = Signature::from_string("BOD2");
constexpr Signature sig_inrd = Signature::from_string("INRD");
constexpr Signature sig_ksiz = Signature::from_string("KSIZ");
constexpr Signature sig_kwda = Signature::from_string("KWDA");
constexpr Signature sig_unam = Signature::from_string("UNAM");
constexpr Signature sig_vnam = Signature::from_string("VNAM");
constexpr Signature sig_wnam = Signature::from_string("WNAM");
constexpr Signature sig_xnam = Signature::from_string("XNAM");
constexpr Signature sig_ynam = Signature::from_string("YNAM");
constexpr Signature sig_lnam = Signature::from_string("LNAM");
constexpr Signature sig_mnam = Signature::from_string("MNAM");

constexpr std::size_t k_mgef_data_size = 152;
constexpr std::size_t k_armo_data_size = 12;
constexpr std::size_t k_armo_fnam_size = 8;
constexpr std::size_t k_armo_dama_stride = 8;
constexpr std::size_t k_bod2_min_size = 4;
constexpr std::size_t k_innr_xnam_size = 6;
constexpr std::size_t k_omod_data_min_size = 24;

void require_record(const Record& record, Signature expected) {
  if (record.header.signature != expected) {
    throw TypedRpgError(record.form_key.to_string() + " is not a " + expected.to_string());
  }
  try {
    require_decodable(record);
  } catch (const std::invalid_argument& error) {
    throw TypedRpgError(error.what());
  }
}

template <typename T>
T read_at(const Record& record, const Subrecord& sub, std::size_t offset) {
  static_assert(std::is_trivially_copyable_v<T>);
  if (offset + sizeof(T) > sub.data.size()) {
    throw TypedRpgError(record.form_key.to_string() + " " + sub.signature.to_string() +
                        " is shorter than " + std::to_string(offset + sizeof(T)) + " bytes");
  }
  T value{};
  std::memcpy(&value, sub.data.data() + offset, sizeof(T));
  return value;
}

std::string read_zstring(const Record& record, const Subrecord& sub) {
  const auto& bytes = sub.data;
  if (bytes.empty() || bytes.back() != std::byte{0} ||
      std::find(bytes.begin(), bytes.end() - 1, std::byte{0}) != bytes.end() - 1) {
    throw TypedRpgError(record.form_key.to_string() + " " + sub.signature.to_string() +
                        " must be one NUL-terminated string");
  }
  std::string text;
  text.reserve(bytes.size() - 1);
  for (std::size_t i = 0; i + 1 < bytes.size(); ++i) {
    text.push_back(static_cast<char>(std::to_integer<std::uint8_t>(bytes[i])));
  }
  return text;
}

schema::LocalizedString read_localized_text(const Plugin& plugin,
                                            const Record& record,
                                            const Subrecord& sub) {
  schema::LocalizedString result;
  if (plugin.header.tes4_flags.is_localized()) {
    if (sub.data.size() == 4) {
      result.id = read_at<std::uint32_t>(record, sub, 0);
    } else {
      result.raw_id = sub.data;
    }
    return result;
  }
  result.text = read_zstring(record, sub);
  return result;
}

std::optional<FormKey> resolve_optional_link(const env::Environment& env,
                                             const env::RecordRef& ref,
                                             const Subrecord& sub,
                                             std::size_t offset) {
  const RawFormId raw{read_at<std::uint32_t>(*ref.record, sub, offset)};
  try {
    const auto key = env.resolve_link(ref, raw);
    if (key.owner().empty()) return std::nullopt;
    return key;
  } catch (const FormIdError& error) {
    throw TypedRpgError(ref.record->form_key.to_string() + " " + sub.signature.to_string() +
                        ": " + error.what());
  }
}

std::vector<FormKey> read_packed_formids(const env::Environment& env,
                                         const env::RecordRef& ref,
                                         const Subrecord& sub) {
  if (sub.data.size() % 4 != 0) {
    throw TypedRpgError(ref.record->form_key.to_string() + " " + sub.signature.to_string() +
                        " size must be a multiple of 4 bytes");
  }
  std::vector<FormKey> result;
  result.reserve(sub.data.size() / 4);
  for (std::size_t offset = 0; offset < sub.data.size(); offset += 4) {
    if (auto key = resolve_optional_link(env, ref, sub, offset)) {
      result.push_back(std::move(*key));
    }
  }
  return result;
}

bool contains_icase(std::string_view haystack, std::string_view needle) noexcept {
  if (needle.empty() || needle.size() > haystack.size()) return false;
  const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                              [](char a, char b) {
                                return std::tolower(static_cast<unsigned char>(a)) ==
                                       std::tolower(static_cast<unsigned char>(b));
                              });
  return it != haystack.end();
}

GameSettingKind classify_gmst_kind(std::string_view editor_id) noexcept {
  if (editor_id.empty()) return GameSettingKind::integer;
  const char prefix = static_cast<char>(std::tolower(static_cast<unsigned char>(editor_id.front())));
  if (prefix == 'f') return GameSettingKind::floating;
  if (prefix == 'b') return GameSettingKind::boolean;
  if (prefix == 's') return GameSettingKind::string;
  return GameSettingKind::integer;
}

}  // namespace

GameSettingInfo decode_game_setting(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  require_record(rec, sig_gmst);
  const auto& plugin = env.plugin(record.plugin);

  GameSettingInfo info;
  info.record = rec.form_key;

  const Subrecord* data_sub = nullptr;
  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = read_zstring(rec, sub);
    } else if (sub.signature == sig_data) {
      data_sub = &sub;
    }
  }

  info.kind = classify_gmst_kind(info.editor_id);
  if (data_sub == nullptr) return info;

  info.has_data = true;
  switch (info.kind) {
    case GameSettingKind::integer:
      if (data_sub->data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " GMST integer DATA must be 4 bytes");
      }
      info.int_value = read_at<std::int32_t>(rec, *data_sub, 0);
      break;
    case GameSettingKind::floating:
      if (data_sub->data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " GMST float DATA must be 4 bytes");
      }
      info.float_value = read_at<float>(rec, *data_sub, 0);
      break;
    case GameSettingKind::boolean:
      if (data_sub->data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " GMST boolean DATA must be 4 bytes");
      }
      info.bool_value = read_at<std::uint32_t>(rec, *data_sub, 0) != 0u;
      break;
    case GameSettingKind::string:
      info.string_value = read_localized_text(plugin, rec, *data_sub);
      break;
  }
  return info;
}

std::optional<GameSettingInfo> lookup_game_setting(const env::Environment& env,
                                                   std::string_view editor_id) {
  if (editor_id.empty()) return std::nullopt;
  const auto* ref = env.find_by_editor_id(editor_id, sig_gmst);
  if (ref == nullptr) return std::nullopt;
  const auto* winning = env.winner(ref->record->form_key);
  if (winning == nullptr || winning->record->header.flags.is_deleted() ||
      winning->record->header.signature != sig_gmst) {
    return std::nullopt;
  }
  return decode_game_setting(env, *winning);
}

MagicEffectBodyInfo decode_magic_effect(const env::Environment& env, const env::RecordRef& record) {
  const auto& rec = *record.record;
  require_record(rec, sig_mgef);
  const auto& plugin = env.plugin(record.plugin);

  MagicEffectBodyInfo info;
  info.record = rec.form_key;

  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = read_zstring(rec, sub);
    } else if (sub.signature == sig_full) {
      info.full_name = read_localized_text(plugin, rec, sub);
    } else if (sub.signature == sig_dnam) {
      info.description = read_localized_text(plugin, rec, sub);
    } else if (sub.signature == sig_kwda) {
      info.keywords = read_packed_formids(env, record, sub);
    } else if (sub.signature == sig_data) {
      if (sub.data.size() != k_mgef_data_size) {
        throw TypedRpgError(rec.form_key.to_string() + " MGEF DATA must be 152 bytes");
      }
      info.has_data = true;
      info.flags = read_at<std::uint32_t>(rec, sub, 0);
      info.base_cost = read_at<float>(rec, sub, 4);
      info.associated_item_raw = read_at<std::uint32_t>(rec, sub, 8);
      info.magic_skill = read_at<std::int32_t>(rec, sub, 12);
      info.resist_value = resolve_optional_link(env, record, sub, 16);
      info.counter_effect_count = read_at<std::uint32_t>(rec, sub, 20);
      info.casting_light = resolve_optional_link(env, record, sub, 24);
      info.taper_weight = read_at<float>(rec, sub, 28);
      info.hit_shader = resolve_optional_link(env, record, sub, 32);
      info.enchant_shader = resolve_optional_link(env, record, sub, 36);
      info.minimum_skill_level = read_at<std::uint32_t>(rec, sub, 40);
      info.spellmaking_area = read_at<std::uint32_t>(rec, sub, 44);
      info.spellmaking_casting_time = read_at<float>(rec, sub, 48);
      info.taper_curve = read_at<float>(rec, sub, 52);
      info.taper_duration = read_at<float>(rec, sub, 56);
      info.second_av_weight = read_at<float>(rec, sub, 60);
      info.archetype = read_at<std::uint32_t>(rec, sub, 64);
      if (const auto assoc_offsets = mgef_assoc_item_formid_offsets(rec, sub);
          assoc_offsets && !assoc_offsets->empty()) {
        info.associated_item = resolve_optional_link(env, record, sub, assoc_offsets->front());
      }
      info.actor_value = resolve_optional_link(env, record, sub, 68);
      info.projectile = resolve_optional_link(env, record, sub, 72);
      info.explosion = resolve_optional_link(env, record, sub, 76);
      info.casting_type = read_at<std::uint32_t>(rec, sub, 80);
      info.delivery = read_at<std::uint32_t>(rec, sub, 84);
      info.second_actor_value = resolve_optional_link(env, record, sub, 88);
      info.casting_art = resolve_optional_link(env, record, sub, 92);
      info.hit_effect_art = resolve_optional_link(env, record, sub, 96);
      info.impact_data = resolve_optional_link(env, record, sub, 100);
      info.skill_usage_multiplier = read_at<float>(rec, sub, 104);
      info.dual_casting_art = resolve_optional_link(env, record, sub, 108);
      info.dual_casting_scale = read_at<float>(rec, sub, 112);
      info.enchant_art = resolve_optional_link(env, record, sub, 116);
      info.hit_visuals = resolve_optional_link(env, record, sub, 120);
      info.enchant_visuals = resolve_optional_link(env, record, sub, 124);
      info.equip_ability = resolve_optional_link(env, record, sub, 128);
      info.image_space_modifier = resolve_optional_link(env, record, sub, 132);
      info.perk_to_apply = resolve_optional_link(env, record, sub, 136);
      info.casting_sound_level = read_at<std::uint32_t>(rec, sub, 140);
      info.script_effect_ai_score = read_at<float>(rec, sub, 144);
      info.script_effect_ai_delay_time = read_at<float>(rec, sub, 148);
    }
  }
  return info;
}

ArmorResistanceInfo decode_armor_resistance(const env::Environment& env,
                                            const env::RecordRef& record) {
  const auto& rec = *record.record;
  require_record(rec, sig_armo);

  ArmorResistanceInfo info;
  info.record = rec.form_key;
  bool has_fnam = false;

  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = read_zstring(rec, sub);
    } else if (sub.signature == sig_data) {
      if (sub.data.size() != k_armo_data_size) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO DATA must be 12 bytes");
      }
      info.has_data = true;
      info.value = read_at<std::int32_t>(rec, sub, 0);
      info.weight = read_at<float>(rec, sub, 4);
      info.health = read_at<std::uint32_t>(rec, sub, 8);
    } else if (sub.signature == sig_fnam) {
      if (sub.data.size() != k_armo_fnam_size) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO FNAM must be 8 bytes");
      }
      has_fnam = true;
      info.has_armor_rating = true;
      info.armor_rating = read_at<std::uint16_t>(rec, sub, 0);
      info.base_addon_index = read_at<std::uint16_t>(rec, sub, 2);
      info.stagger_rating = read_at<std::uint8_t>(rec, sub, 4);
    } else if (sub.signature == sig_dnam && !has_fnam) {
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO DNAM must be 4 bytes");
      }
      info.has_armor_rating = true;
      info.armor_rating = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == sig_bod2) {
      if (sub.data.size() < k_bod2_min_size) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO BOD2 must be at least 4 bytes");
      }
      info.has_biped_flags = true;
      info.biped_slot_flags = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == sig_inrd) {
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO INRD must be 4 bytes");
      }
      info.instance_naming = resolve_optional_link(env, record, sub, 0);
    } else if (sub.signature == sig_dama) {
      if (sub.data.size() % k_armo_dama_stride != 0) {
        throw TypedRpgError(rec.form_key.to_string() + " ARMO DAMA size must be a multiple of 8 bytes");
      }
      for (std::size_t offset = 0; offset < sub.data.size(); offset += k_armo_dama_stride) {
        const auto damage_type = resolve_optional_link(env, record, sub, offset);
        const auto amount = read_at<std::uint32_t>(rec, sub, offset + 4);
        info.resistances.push_back(ArmorResistanceEntry{damage_type.value_or(FormKey{}), amount});
      }
    } else if (sub.signature == sig_kwda) {
      info.keywords = read_packed_formids(env, record, sub);
    }
  }
  return info;
}

InstanceNamingInfo decode_instance_naming_rules(const env::Environment& env,
                                                const env::RecordRef& record) {
  const auto& rec = *record.record;
  require_record(rec, sig_innr);
  const auto& plugin = env.plugin(record.plugin);

  InstanceNamingInfo info;
  info.record = rec.form_key;

  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = read_zstring(rec, sub);
    } else if (sub.signature == sig_unam) {
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR UNAM must be 4 bytes");
      }
      info.has_target = true;
      info.target = read_at<std::uint32_t>(rec, sub, 0);
    } else if (sub.signature == sig_vnam) {
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR VNAM must be 4 bytes");
      }
      InstanceNamingRuleset ruleset;
      ruleset.declared_count = read_at<std::uint32_t>(rec, sub, 0);
      info.rulesets.push_back(std::move(ruleset));
    } else if (sub.signature == sig_wnam) {
      if (info.rulesets.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR WNAM appears before VNAM");
      }
      InstanceNamingRule rule;
      rule.text = read_localized_text(plugin, rec, sub);
      info.rulesets.back().rules.push_back(std::move(rule));
    } else if (sub.signature == sig_ksiz) {
      if (info.rulesets.empty() || info.rulesets.back().rules.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR KSIZ appears before WNAM");
      }
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR KSIZ must be 4 bytes");
      }
    } else if (sub.signature == sig_kwda) {
      if (info.rulesets.empty() || info.rulesets.back().rules.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR KWDA appears before WNAM");
      }
      info.rulesets.back().rules.back().keywords = read_packed_formids(env, record, sub);
    } else if (sub.signature == sig_xnam) {
      if (info.rulesets.empty() || info.rulesets.back().rules.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR XNAM appears before WNAM");
      }
      if (sub.data.size() != k_innr_xnam_size) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR XNAM must be 6 bytes");
      }
      auto& rule = info.rulesets.back().rules.back();
      rule.has_property = true;
      rule.property_value = read_at<float>(rec, sub, 0);
      rule.property_target = read_at<std::uint8_t>(rec, sub, 4);
      rule.property_operator = read_at<std::uint8_t>(rec, sub, 5);
    } else if (sub.signature == sig_ynam) {
      if (info.rulesets.empty() || info.rulesets.back().rules.empty()) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR YNAM appears before WNAM");
      }
      if (sub.data.size() != 2) {
        throw TypedRpgError(rec.form_key.to_string() + " INNR YNAM must be 2 bytes");
      }
      auto& rule = info.rulesets.back().rules.back();
      rule.has_name_index = true;
      rule.name_index = read_at<std::uint16_t>(rec, sub, 0);
    }
  }
  return info;
}

LegendaryModInfo decode_legendary_mod_info(const env::Environment& env,
                                           const env::RecordRef& record) {
  const auto& rec = *record.record;
  require_record(rec, sig_omod);
  const auto& plugin = env.plugin(record.plugin);

  LegendaryModInfo info;
  info.record = rec.form_key;

  for (const auto& sub : rec.subrecords) {
    if (sub.signature == sig_edid) {
      info.editor_id = read_zstring(rec, sub);
    } else if (sub.signature == sig_full) {
      info.full_name = read_localized_text(plugin, rec, sub);
    } else if (sub.signature == sig_desc) {
      info.description = read_localized_text(plugin, rec, sub);
    } else if (sub.signature == sig_data) {
      if (sub.data.size() < k_omod_data_min_size) {
        throw TypedRpgError(rec.form_key.to_string() + " OMOD DATA must be at least 24 bytes");
      }
      info.has_data = true;
      info.include_count = read_at<std::uint32_t>(rec, sub, 0);
      info.property_count = read_at<std::uint32_t>(rec, sub, 4);
      info.form_type = read_at<std::uint32_t>(rec, sub, 10);
      info.max_rank = read_at<std::uint8_t>(rec, sub, 14);
      info.level_tier_scaled_offset = read_at<std::uint8_t>(rec, sub, 15);
      info.attach_point = resolve_optional_link(env, record, sub, 16);
    } else if (sub.signature == sig_lnam) {
      if (sub.data.size() != 4) {
        throw TypedRpgError(rec.form_key.to_string() + " OMOD LNAM must be 4 bytes");
      }
      info.loose_mod = resolve_optional_link(env, record, sub, 0);
    } else if (sub.signature == sig_mnam) {
      info.target_keywords = read_packed_formids(env, record, sub);
    } else if (sub.signature == sig_fnam) {
      info.filter_keywords = read_packed_formids(env, record, sub);
    }
  }

  if (info.editor_id && contains_icase(*info.editor_id, "legendary")) {
    info.is_legendary = true;
  } else if (info.attach_point) {
    if (const auto* ap_ref = env.winner(*info.attach_point);
        ap_ref != nullptr && !ap_ref->record->header.flags.is_deleted()) {
      const auto meta = env.metadata(*ap_ref);
      if (meta.editor_id && contains_icase(*meta.editor_id, "legendary")) {
        info.is_legendary = true;
      }
    }
  }
  return info;
}

}  // namespace fo4::forms
