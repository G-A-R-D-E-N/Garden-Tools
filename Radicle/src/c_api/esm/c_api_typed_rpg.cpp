#include "c_api_forms_internal.hpp"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/forms/typed_rpg.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct GameSettingHolder {
  radicle_game_setting_info view{};
  TextStore text;
};

struct MagicEffectHolder {
  radicle_magic_effect_info view{};
  TextStore text;
  std::vector<radicle_form_key> keywords;
};

struct ArmorResistanceHolder {
  radicle_armor_resistance_info view{};
  TextStore text;
  std::vector<radicle_armor_resistance_entry> resistances;
  std::vector<radicle_form_key> keywords;
};

struct InstanceNamingHolder {
  radicle_instance_naming_info view{};
  TextStore text;
  std::deque<std::vector<radicle_form_key>> keyword_lists;
  std::deque<std::vector<radicle_instance_naming_rule>> rule_lists;
  std::vector<radicle_instance_naming_ruleset> rulesets;
};

struct LegendaryModHolder {
  radicle_legendary_mod_info view{};
  TextStore text;
  std::vector<radicle_form_key> target_keywords;
  std::vector<radicle_form_key> filter_keywords;
};

radicle_status require_decodable_record(const fo4::Record& record) {
  try {
    fo4::require_decodable(record);
  } catch (const std::invalid_argument& error) {
    return fail(RADICLE_STATUS_PARSE_ERROR, error.what());
  }
  return RADICLE_STATUS_OK;
}

radicle_status require_signature(const radicle_record* record, const char* signature) {
  const auto& source = *to_ref(record)->record;
  if (source.header.signature != fo4::Signature::from_string(signature)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record has the wrong signature");
  }
  return require_decodable_record(source);
}

template <class Fn>
radicle_status typed_rpg_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&]() -> radicle_status {
    try {
      return fn();
    } catch (const fo4::forms::TypedRpgError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_ui_text to_ui_text(TextStore& store,
                           const std::optional<fo4::schema::LocalizedString>& value) {
  radicle_ui_text out{};
  store.keep(value, out.kind, out.text, out.string_id);
  return out;
}

std::unique_ptr<GameSettingHolder> build_game_setting_holder(
    const radicle_env& env,
    const fo4::forms::GameSettingInfo& decoded) {
  auto holder = std::make_unique<GameSettingHolder>();
  auto& view = holder->view;
  view.record = to_c_key(env, decoded.record);
  view.editor_id = holder->text.keep(std::string_view(decoded.editor_id));
  view.kind = static_cast<radicle_game_setting_kind>(static_cast<int>(decoded.kind));
  view.has_data = static_cast<uint8_t>(decoded.has_data ? 1 : 0);
  view.int_value = decoded.int_value;
  view.float_value = decoded.float_value;
  view.bool_value = static_cast<uint8_t>(decoded.bool_value ? 1 : 0);
  holder->text.keep(decoded.string_value, view.string_kind, view.string_value, view.string_id);
  view.internal = holder.get();
  return holder;
}

}  // namespace

extern "C" {

radicle_status radicle_game_setting_decode(const radicle_env* env,
                                           const radicle_record* record,
                                           radicle_game_setting_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = require_signature(record, "GMST"); status != RADICLE_STATUS_OK) {
    return status;
  }
  return typed_rpg_guarded("unknown exception while decoding GMST", [&] {
    const auto decoded = fo4::forms::decode_game_setting(env->value, *to_ref(record));
    auto holder = build_game_setting_holder(*env, decoded);
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_game_setting_lookup(const radicle_env* env,
                                           const char* editor_id,
                                           radicle_game_setting_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (env == nullptr || editor_id == nullptr || *editor_id == '\0' || out_info == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, editor_id and out_info are required");
  }
  return typed_rpg_guarded("unknown exception while looking up GMST", [&] {
    const auto decoded = fo4::forms::lookup_game_setting(env->value, editor_id);
    if (!decoded) {
      return fail(RADICLE_STATUS_NOT_FOUND, "GMST not found for editor_id");
    }
    auto holder = build_game_setting_holder(*env, *decoded);
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_game_setting_free(radicle_game_setting_info* info) {
  if (info == nullptr) return;
  delete static_cast<GameSettingHolder*>(info->internal);
}

radicle_status radicle_magic_effect_decode(const radicle_env* env,
                                           const radicle_record* record,
                                           radicle_magic_effect_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = require_signature(record, "MGEF"); status != RADICLE_STATUS_OK) {
    return status;
  }
  return typed_rpg_guarded("unknown exception while decoding MGEF", [&] {
    const auto decoded = fo4::forms::decode_magic_effect(env->value, *to_ref(record));
    auto holder = std::make_unique<MagicEffectHolder>();
    auto& view = holder->view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = holder->text.keep(decoded.editor_id);
    holder->text.keep(decoded.full_name, view.full_name_kind, view.full_name,
                      view.full_name_string_id);
    holder->text.keep(decoded.description, view.description_kind, view.description,
                      view.description_string_id);
    view.has_data = static_cast<uint8_t>(decoded.has_data ? 1 : 0);
    view.flags = decoded.flags;
    view.base_cost = decoded.base_cost;
    view.associated_item_raw = decoded.associated_item_raw;
    view.has_associated_item_form = static_cast<uint8_t>(decoded.associated_item ? 1 : 0);
    view.associated_item = to_c_key(*env, decoded.associated_item);
    view.magic_skill = decoded.magic_skill;
    view.resist_value = to_c_key(*env, decoded.resist_value);
    view.counter_effect_count = decoded.counter_effect_count;
    view.casting_light = to_c_key(*env, decoded.casting_light);
    view.taper_weight = decoded.taper_weight;
    view.hit_shader = to_c_key(*env, decoded.hit_shader);
    view.enchant_shader = to_c_key(*env, decoded.enchant_shader);
    view.minimum_skill_level = decoded.minimum_skill_level;
    view.spellmaking_area = decoded.spellmaking_area;
    view.spellmaking_casting_time = decoded.spellmaking_casting_time;
    view.taper_curve = decoded.taper_curve;
    view.taper_duration = decoded.taper_duration;
    view.second_av_weight = decoded.second_av_weight;
    view.archetype = decoded.archetype;
    view.actor_value = to_c_key(*env, decoded.actor_value);
    view.projectile = to_c_key(*env, decoded.projectile);
    view.explosion = to_c_key(*env, decoded.explosion);
    view.casting_type = decoded.casting_type;
    view.delivery = decoded.delivery;
    view.second_actor_value = to_c_key(*env, decoded.second_actor_value);
    view.casting_art = to_c_key(*env, decoded.casting_art);
    view.hit_effect_art = to_c_key(*env, decoded.hit_effect_art);
    view.impact_data = to_c_key(*env, decoded.impact_data);
    view.skill_usage_multiplier = decoded.skill_usage_multiplier;
    view.dual_casting_art = to_c_key(*env, decoded.dual_casting_art);
    view.dual_casting_scale = decoded.dual_casting_scale;
    view.enchant_art = to_c_key(*env, decoded.enchant_art);
    view.hit_visuals = to_c_key(*env, decoded.hit_visuals);
    view.enchant_visuals = to_c_key(*env, decoded.enchant_visuals);
    view.equip_ability = to_c_key(*env, decoded.equip_ability);
    view.image_space_modifier = to_c_key(*env, decoded.image_space_modifier);
    view.perk_to_apply = to_c_key(*env, decoded.perk_to_apply);
    view.casting_sound_level = decoded.casting_sound_level;
    view.script_effect_ai_score = decoded.script_effect_ai_score;
    view.script_effect_ai_delay_time = decoded.script_effect_ai_delay_time;

    holder->keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) {
      holder->keywords.push_back(to_c_key(*env, kw));
    }
    view.keywords = holder->keywords.empty() ? nullptr : holder->keywords.data();
    view.keyword_count = holder->keywords.size();
    view.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_magic_effect_free(radicle_magic_effect_info* info) {
  if (info == nullptr) return;
  delete static_cast<MagicEffectHolder*>(info->internal);
}

radicle_status radicle_armor_resistance_decode(const radicle_env* env,
                                               const radicle_record* record,
                                               radicle_armor_resistance_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = require_signature(record, "ARMO"); status != RADICLE_STATUS_OK) {
    return status;
  }
  return typed_rpg_guarded("unknown exception while decoding ARMO resistances", [&] {
    const auto decoded = fo4::forms::decode_armor_resistance(env->value, *to_ref(record));
    auto holder = std::make_unique<ArmorResistanceHolder>();
    auto& view = holder->view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = holder->text.keep(decoded.editor_id);
    view.has_data = static_cast<uint8_t>(decoded.has_data ? 1 : 0);
    view.value = decoded.value;
    view.weight = decoded.weight;
    view.health = decoded.health;
    view.has_armor_rating = static_cast<uint8_t>(decoded.has_armor_rating ? 1 : 0);
    view.armor_rating = decoded.armor_rating;
    view.base_addon_index = decoded.base_addon_index;
    view.stagger_rating = decoded.stagger_rating;
    view.has_biped_flags = static_cast<uint8_t>(decoded.has_biped_flags ? 1 : 0);
    view.biped_slot_flags = decoded.biped_slot_flags;
    view.has_instance_naming = static_cast<uint8_t>(decoded.instance_naming ? 1 : 0);
    view.instance_naming = to_c_key(*env, decoded.instance_naming);

    holder->resistances.reserve(decoded.resistances.size());
    for (const auto& entry : decoded.resistances) {
      holder->resistances.push_back(radicle_armor_resistance_entry{
          to_c_key(*env, entry.damage_type), entry.amount});
    }
    view.resistances = holder->resistances.empty() ? nullptr : holder->resistances.data();
    view.resistance_count = holder->resistances.size();

    holder->keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) {
      holder->keywords.push_back(to_c_key(*env, kw));
    }
    view.keywords = holder->keywords.empty() ? nullptr : holder->keywords.data();
    view.keyword_count = holder->keywords.size();
    view.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_armor_resistance_free(radicle_armor_resistance_info* info) {
  if (info == nullptr) return;
  delete static_cast<ArmorResistanceHolder*>(info->internal);
}

radicle_status radicle_instance_naming_decode(const radicle_env* env,
                                              const radicle_record* record,
                                              radicle_instance_naming_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = require_signature(record, "INNR"); status != RADICLE_STATUS_OK) {
    return status;
  }
  return typed_rpg_guarded("unknown exception while decoding INNR", [&] {
    const auto decoded = fo4::forms::decode_instance_naming_rules(env->value, *to_ref(record));
    auto holder = std::make_unique<InstanceNamingHolder>();
    auto& view = holder->view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = holder->text.keep(decoded.editor_id);
    view.has_target = static_cast<uint8_t>(decoded.has_target ? 1 : 0);
    view.target = decoded.target;

    holder->rulesets.reserve(decoded.rulesets.size());
    for (const auto& rs : decoded.rulesets) {
      auto& c_rules = holder->rule_lists.emplace_back();
      c_rules.reserve(rs.rules.size());
      for (const auto& rule : rs.rules) {
        auto& c_kws = holder->keyword_lists.emplace_back();
        c_kws.reserve(rule.keywords.size());
        for (const auto& kw : rule.keywords) {
          c_kws.push_back(to_c_key(*env, kw));
        }
        radicle_instance_naming_rule c_rule{};
        c_rule.text = to_ui_text(holder->text, rule.text);
        c_rule.keywords = c_kws.empty() ? nullptr : c_kws.data();
        c_rule.keyword_count = c_kws.size();
        c_rule.has_property = static_cast<uint8_t>(rule.has_property ? 1 : 0);
        c_rule.property_value = rule.property_value;
        c_rule.property_target = rule.property_target;
        c_rule.property_operator = rule.property_operator;
        c_rule.has_name_index = static_cast<uint8_t>(rule.has_name_index ? 1 : 0);
        c_rule.name_index = rule.name_index;
        c_rules.push_back(c_rule);
      }
      radicle_instance_naming_ruleset c_rs{};
      c_rs.declared_count = rs.declared_count;
      c_rs.rules = c_rules.empty() ? nullptr : c_rules.data();
      c_rs.rule_count = c_rules.size();
      holder->rulesets.push_back(c_rs);
    }
    view.rulesets = holder->rulesets.empty() ? nullptr : holder->rulesets.data();
    view.ruleset_count = holder->rulesets.size();
    view.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_instance_naming_free(radicle_instance_naming_info* info) {
  if (info == nullptr) return;
  delete static_cast<InstanceNamingHolder*>(info->internal);
}

radicle_status radicle_legendary_mod_decode(const radicle_env* env,
                                            const radicle_record* record,
                                            radicle_legendary_mod_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (const auto status = require_env_record(env, record, out_info); status != RADICLE_STATUS_OK) {
    return status;
  }
  if (const auto status = require_signature(record, "OMOD"); status != RADICLE_STATUS_OK) {
    return status;
  }
  return typed_rpg_guarded("unknown exception while decoding OMOD legendary info", [&] {
    const auto decoded = fo4::forms::decode_legendary_mod_info(env->value, *to_ref(record));
    auto holder = std::make_unique<LegendaryModHolder>();
    auto& view = holder->view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = holder->text.keep(decoded.editor_id);
    view.full_name = to_ui_text(holder->text, decoded.full_name);
    view.description = to_ui_text(holder->text, decoded.description);
    view.has_data = static_cast<uint8_t>(decoded.has_data ? 1 : 0);
    view.include_count = decoded.include_count;
    view.property_count = decoded.property_count;
    view.form_type = decoded.form_type;
    view.max_rank = decoded.max_rank;
    view.level_tier_scaled_offset = decoded.level_tier_scaled_offset;
    view.has_attach_point = static_cast<uint8_t>(decoded.attach_point ? 1 : 0);
    view.attach_point = to_c_key(*env, decoded.attach_point);
    view.has_loose_mod = static_cast<uint8_t>(decoded.loose_mod ? 1 : 0);
    view.loose_mod = to_c_key(*env, decoded.loose_mod);

    holder->target_keywords.reserve(decoded.target_keywords.size());
    for (const auto& kw : decoded.target_keywords) {
      holder->target_keywords.push_back(to_c_key(*env, kw));
    }
    view.target_keywords = holder->target_keywords.empty() ? nullptr : holder->target_keywords.data();
    view.target_keyword_count = holder->target_keywords.size();

    holder->filter_keywords.reserve(decoded.filter_keywords.size());
    for (const auto& kw : decoded.filter_keywords) {
      holder->filter_keywords.push_back(to_c_key(*env, kw));
    }
    view.filter_keywords = holder->filter_keywords.empty() ? nullptr : holder->filter_keywords.data();
    view.filter_keyword_count = holder->filter_keywords.size();

    view.is_legendary = static_cast<uint8_t>(decoded.is_legendary ? 1 : 0);
    view.internal = holder.get();
    *out_info = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_legendary_mod_free(radicle_legendary_mod_info* info) {
  if (info == nullptr) return;
  delete static_cast<LegendaryModHolder*>(info->internal);
}

}  // extern "C"
