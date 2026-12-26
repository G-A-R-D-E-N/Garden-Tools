#include "fo4/c_api_effect_records.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/core/exe_settings.hpp"
#include "fo4/c_api_records.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/c_api_script_set.h"

#include "c_api_forms_internal.hpp"

#include "fo4/forms/typed_rpg.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/pex_analysis/script_set.hpp"

#include <filesystem>
#include <map>
#include <set>

// --- c_api_typed_rpg.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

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

template <class Out, class Fn>
radicle_status decode_rpg_holder(const radicle_env* env,
                                 const radicle_record* record,
                                 const char* signature,
                                 Out** out_info,
                                 const char* what,
                                 Fn&& fn) {
  return guarded(env, record, out_info, what, [&](FirstArgT<Fn>& h) -> radicle_status {
    if (const auto status = require_signature(record, signature); status != RADICLE_STATUS_OK) return status;
    try {
      fn(h);
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::TypedRpgError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

void fill_game_setting(const radicle_env& env,
                       const fo4::forms::GameSettingInfo& decoded,
                       TextHolder<radicle_game_setting_info>& holder) {
  auto& view = holder.view;
  view.record = to_c_key(env, decoded.record);
  view.editor_id = holder.text.keep(std::string_view(decoded.editor_id));
  view.kind = static_cast<radicle_game_setting_kind>(static_cast<int>(decoded.kind));
  view.has_data = static_cast<uint8_t>(decoded.has_data ? 1 : 0);
  view.int_value = decoded.int_value;
  view.float_value = decoded.float_value;
  view.bool_value = static_cast<uint8_t>(decoded.bool_value ? 1 : 0);
  view.source = RADICLE_GAME_SETTING_SOURCE_RECORD;
  holder.text.keep(decoded.string_value, view.string_kind, view.string_value, view.string_id);
}

const fo4::core::ExeSettings* engine_defaults(const radicle_env& env) {
  std::call_once(env.exe_settings_once, [&] {
    std::optional<std::filesystem::path> exe;
    for (const auto& data : env.data_dirs) {
      if (!data.has_parent_path()) continue;
      const auto candidate = data.parent_path() / "Fallout4.exe";
      std::error_code ec;
      if (!std::filesystem::is_regular_file(candidate, ec)) continue;
      if (exe && !std::filesystem::equivalent(*exe, candidate, ec)) return;
      exe = candidate;
    }
    constexpr std::uintmax_t kMaxExeBytes = 256ULL * 1024 * 1024;
    std::error_code size_error;
    if (!exe || std::filesystem::file_size(*exe, size_error) > kMaxExeBytes) return;
    try {
      if (auto parsed = fo4::core::ExeSettings::parse(fo4::io::read_binary_file(*exe))) {
        env.exe_settings = std::make_shared<const fo4::core::ExeSettings>(std::move(*parsed));
      }
    } catch (const std::exception&) {
      env.exe_settings.reset();
    }
  });
  return env.exe_settings.get();
}

bool fill_engine_default(const radicle_env& env, std::string_view editor_id,
                         TextHolder<radicle_game_setting_info>& holder) {
  const auto* defaults = engine_defaults(env);
  const auto* setting = defaults == nullptr ? nullptr : defaults->find(editor_id);
  if (setting == nullptr) return false;
  auto& view = holder.view;
  view.editor_id = holder.text.keep(editor_id);
  view.has_data = 1;
  view.source = RADICLE_GAME_SETTING_SOURCE_ENGINE_DEFAULT;
  view.string_kind = RADICLE_NAME_ABSENT;
  switch (setting->type) {
    case fo4::core::ExeSettingType::boolean:
      view.kind = RADICLE_GAME_SETTING_BOOL;
      view.bool_value = setting->number != 0.0 ? 1 : 0;
      break;
    case fo4::core::ExeSettingType::floating:
      view.kind = RADICLE_GAME_SETTING_FLOAT;
      view.float_value = static_cast<float>(setting->number);
      break;
    case fo4::core::ExeSettingType::string:
      view.kind = RADICLE_GAME_SETTING_STRING;
      view.string_kind = RADICLE_NAME_INLINE;
      view.string_value = holder.text.keep(std::string_view(setting->text));
      break;
    default:
      view.kind = RADICLE_GAME_SETTING_INT;
      view.int_value = static_cast<int32_t>(static_cast<uint32_t>(static_cast<int64_t>(setting->number)));
      break;
  }
  return true;
}

radicle_status lookup_setting(const radicle_env* env, const char* editor_id, bool engine_default,
                              radicle_game_setting_info** out_info) {
  clear_error();
  if (out_info != nullptr) *out_info = nullptr;
  if (env == nullptr || editor_id == nullptr || *editor_id == '\0' || out_info == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, editor_id and out_info are required");
  }
  return typed_rpg_guarded("unknown exception while looking up GMST", [&] {
    const auto decoded = fo4::forms::lookup_game_setting(env->value, editor_id);
    auto holder = std::make_unique<TextHolder<radicle_game_setting_info>>();
    if (decoded) {
      fill_game_setting(*env, *decoded, *holder);
    } else if (!engine_default) {
      return fail(RADICLE_STATUS_NOT_FOUND, "GMST not found for editor_id");
    } else if (!fill_engine_default(*env, editor_id, *holder)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "no GMST record or engine default for editor_id");
    }
    return finish_holder(std::move(holder), out_info);
  });
}

}  // namespace

std::optional<float> radicle_c_forms_detail::engine_default_float(const radicle_env& env, std::string_view editor_id) {
  const auto* defaults = engine_defaults(env);
  const auto* setting = defaults == nullptr ? nullptr : defaults->find(editor_id);
  if (setting == nullptr || setting->type != fo4::core::ExeSettingType::floating) return std::nullopt;
  return static_cast<float>(setting->number);
}

std::optional<double> radicle_c_forms_detail::engine_default_number(const radicle_env& env, std::string_view editor_id) {
  const auto* defaults = engine_defaults(env);
  const auto* setting = defaults == nullptr ? nullptr : defaults->find(editor_id);
  if (setting == nullptr || setting->type == fo4::core::ExeSettingType::string) return std::nullopt;
  return setting->number;
}

extern "C" {

radicle_status radicle_game_setting_decode(const radicle_env* env, const radicle_record* record,
    radicle_game_setting_info** out_info) {
  return decode_rpg_holder(env, record, "GMST", out_info, "unknown exception while decoding GMST",
                           [&](TextHolder<radicle_game_setting_info>& h) {
    fill_game_setting(*env, fo4::forms::decode_game_setting(env->value, *to_ref(record)), h);
  });
}

radicle_status radicle_game_setting_lookup(const radicle_env* env, const char* editor_id,
    radicle_game_setting_info** out_info) {
  return lookup_setting(env, editor_id, false, out_info);
}

radicle_status radicle_game_setting_lookup_or_default(const radicle_env* env, const char* editor_id,
    radicle_game_setting_info** out_info) {
  return lookup_setting(env, editor_id, true, out_info);
}

void radicle_game_setting_free(radicle_game_setting_info* info) {
  free_holder<TextHolder<radicle_game_setting_info>>(info);
}

radicle_status radicle_magic_effect_decode(const radicle_env* env, const radicle_record* record,
    radicle_magic_effect_info** out_info) {
  return decode_rpg_holder(env, record, "MGEF", out_info, "unknown exception while decoding MGEF",
                           [&](MagicEffectHolder& h) {
    const auto decoded = fo4::forms::decode_magic_effect(env->value, *to_ref(record));
    auto& view = h.view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = h.text.keep(decoded.editor_id);
    h.text.keep(decoded.full_name, view.full_name_kind, view.full_name, view.full_name_string_id);
    h.text.keep(decoded.description, view.description_kind, view.description, view.description_string_id);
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

    h.keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) h.keywords.push_back(to_c_key(*env, kw));
    view.keywords = data_or_null(h.keywords);
    view.keyword_count = h.keywords.size();
  });
}

void radicle_magic_effect_free(radicle_magic_effect_info* info) {
  free_holder<MagicEffectHolder>(info);
}

radicle_status radicle_armor_resistance_decode(const radicle_env* env, const radicle_record* record,
    radicle_armor_resistance_info** out_info) {
  return decode_rpg_holder(env, record, "ARMO", out_info, "unknown exception while decoding ARMO resistances",
                           [&](ArmorResistanceHolder& h) {
    const auto decoded = fo4::forms::decode_armor_resistance(env->value, *to_ref(record));
    auto& view = h.view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = h.text.keep(decoded.editor_id);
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

    h.resistances.reserve(decoded.resistances.size());
    for (const auto& entry : decoded.resistances) {
      h.resistances.push_back(radicle_armor_resistance_entry{to_c_key(*env, entry.damage_type), entry.amount});
    }
    view.resistances = data_or_null(h.resistances);
    view.resistance_count = h.resistances.size();

    h.keywords.reserve(decoded.keywords.size());
    for (const auto& kw : decoded.keywords) h.keywords.push_back(to_c_key(*env, kw));
    view.keywords = data_or_null(h.keywords);
    view.keyword_count = h.keywords.size();
  });
}

void radicle_armor_resistance_free(radicle_armor_resistance_info* info) {
  free_holder<ArmorResistanceHolder>(info);
}

radicle_status radicle_damage_type_actor_value(const radicle_env* env, const radicle_record* record,
    radicle_form_key* out_key) {
  return guarded(env, record, out_key, "unknown exception while resolving a DMGT actor value",
                 [&](radicle_form_key& out) -> radicle_status {
    if (const auto status = require_signature(record, "DMGT"); status != RADICLE_STATUS_OK) return status;
    try {
      const auto avif = fo4::forms::resolve_damage_type_actor_value(env->value, *to_ref(record));
      if (!avif) return fail(RADICLE_STATUS_NOT_FOUND, "damage type names no loaded actor value");
      out = to_c_key(*env, avif);
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::TypedRpgError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_instance_naming_decode(const radicle_env* env, const radicle_record* record,
    radicle_instance_naming_info** out_info) {
  return decode_rpg_holder(env, record, "INNR", out_info, "unknown exception while decoding INNR",
                           [&](InstanceNamingHolder& h) {
    const auto decoded = fo4::forms::decode_instance_naming_rules(env->value, *to_ref(record));
    auto& view = h.view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = h.text.keep(decoded.editor_id);
    view.has_target = static_cast<uint8_t>(decoded.has_target ? 1 : 0);
    view.target = decoded.target;

    h.rulesets.reserve(decoded.rulesets.size());
    for (const auto& rs : decoded.rulesets) {
      auto& c_rules = h.rule_lists.emplace_back();
      c_rules.reserve(rs.rules.size());
      for (const auto& rule : rs.rules) {
        auto& c_kws = h.keyword_lists.emplace_back();
        c_kws.reserve(rule.keywords.size());
        for (const auto& kw : rule.keywords) c_kws.push_back(to_c_key(*env, kw));
        radicle_instance_naming_rule c_rule{};
        c_rule.text = to_ui_text(h.text, rule.text);
        c_rule.keywords = data_or_null(c_kws);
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
      c_rs.rules = data_or_null(c_rules);
      c_rs.rule_count = c_rules.size();
      h.rulesets.push_back(c_rs);
    }
    view.rulesets = data_or_null(h.rulesets);
    view.ruleset_count = h.rulesets.size();
  });
}

void radicle_instance_naming_free(radicle_instance_naming_info* info) {
  free_holder<InstanceNamingHolder>(info);
}

radicle_status radicle_legendary_mod_decode(const radicle_env* env, const radicle_record* record,
    radicle_legendary_mod_info** out_info) {
  return decode_rpg_holder(env, record, "OMOD", out_info, "unknown exception while decoding OMOD legendary info",
                           [&](LegendaryModHolder& h) {
    const auto decoded = fo4::forms::decode_legendary_mod_info(env->value, *to_ref(record));
    auto& view = h.view;
    view.record = to_c_key(*env, decoded.record);
    view.editor_id = h.text.keep(decoded.editor_id);
    view.full_name = to_ui_text(h.text, decoded.full_name);
    view.description = to_ui_text(h.text, decoded.description);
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

    h.target_keywords.reserve(decoded.target_keywords.size());
    for (const auto& kw : decoded.target_keywords) h.target_keywords.push_back(to_c_key(*env, kw));
    view.target_keywords = data_or_null(h.target_keywords);
    view.target_keyword_count = h.target_keywords.size();

    h.filter_keywords.reserve(decoded.filter_keywords.size());
    for (const auto& kw : decoded.filter_keywords) h.filter_keywords.push_back(to_c_key(*env, kw));
    view.filter_keywords = data_or_null(h.filter_keywords);
    view.filter_keyword_count = h.filter_keywords.size();

    view.is_legendary = static_cast<uint8_t>(decoded.is_legendary ? 1 : 0);
  });
}

void radicle_legendary_mod_free(radicle_legendary_mod_info* info) {
  free_holder<LegendaryModHolder>(info);
}

}  // extern "C"

// --- c_api_script_set.cpp ---
struct radicle_script_set_failure_entry {
  size_t archive_index{0};
  std::string path;
  std::string message;
};

struct radicle_script_set {
  std::unique_ptr<radicle_assets> owned;  // invariant: set only by radicle_script_set_open
  const radicle_assets* assets{nullptr};  // invariant: outlives the set
  std::vector<fo4::pex_analysis::ScriptWinner> winners;
  std::vector<radicle_script_set_failure_entry> failures;
  mutable std::unique_ptr<fo4::pex_analysis::ScriptLibrary> library;
};

struct radicle_script_census {
  fo4::pex_analysis::ScriptCensus value;
};

struct radicle_native_surface_entry {
  std::string script;
  std::string declaring_class;
  std::string native;
  size_t call_count{0};
  bool bound{false};
};

struct radicle_native_surface {
  std::vector<radicle_native_surface_entry> rows;
  std::vector<std::string> unresolved;
};

namespace {

radicle_asset_location to_c_location(const fo4::archive::AssetLocation& location) {
  if (location.origin == fo4::archive::AssetOrigin::loose) return {RADICLE_ASSET_LOOSE, 0, 0};
  return {RADICLE_ASSET_ARCHIVE, location.archive, location.entry};
}

radicle_script_set_candidate to_c_candidate(const fo4::pex_analysis::ScriptCandidate& candidate) {
  radicle_script_set_candidate out{};
  out.name = candidate.name.c_str();
  out.path = candidate.path.c_str();
  out.origin = candidate.kind == fo4::pex_analysis::ScriptSourceKind::loose ? RADICLE_ASSET_LOOSE
                                                                           : RADICLE_ASSET_ARCHIVE;
  out.container = candidate.container.c_str();
  out.load_index = candidate.load_index;
  out.size = candidate.size;
  out.location = to_c_location(candidate.location);
  return out;
}

bool valid_paths(const char* const* values, size_t count) {
  if (values == nullptr) return count == 0;
  for (size_t i = 0; i < count; ++i) {
    if (values[i] == nullptr) return false;
  }
  return true;
}

// Invariant: names compare without case for ASCII letters, the same rule the census uses for object names.
std::string fold_name(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
  }
  return out;
}

fo4::pex_analysis::ScriptLibrary& library_of(const radicle_script_set& set) {
  if (!set.library) {
    set.library = std::make_unique<fo4::pex_analysis::ScriptLibrary>(
        set.assets->value, std::span<const fo4::pex_analysis::ScriptWinner>(set.winners));
  }
  return *set.library;
}

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate script bytes"};

}  // namespace

extern "C" {

radicle_status radicle_script_set_resolve(const radicle_assets* assets,  const int32_t* root_load_index, 
    size_t root_load_index_count,  radicle_script_set** out_set) {
  clear_error();
  if (out_set != nullptr) *out_set = nullptr;
  if (!radicle_c_detail::all_present(assets, out_set)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets and out_set are required");
  if (root_load_index_count != 0 && root_load_index == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "root_load_index is required when its count is not zero");
  }
  if (root_load_index_count != 0 && root_load_index_count != assets->value.roots().size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a script set requires one load index per assets root");
  }
  return guarded("unknown exception while resolving the script set", [&] {
    const std::span<const std::int32_t> indexes =
        root_load_index == nullptr ? std::span<const std::int32_t>()
                                   : std::span<const std::int32_t>(root_load_index, root_load_index_count);
    auto set = std::make_unique<radicle_script_set>();
    set->winners = fo4::pex_analysis::resolve_script_set(assets->value, indexes);
    set->assets = assets;
    *out_set = set.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_script_set_open(const char* const* root_paths,  size_t root_count, 
    const char* const* archive_paths,  size_t archive_count,  radicle_archive_policy policy, 
    radicle_script_set** out_set) {
  clear_error();
  if (out_set != nullptr) *out_set = nullptr;
  if (out_set == nullptr || !valid_paths(root_paths, root_count) || !valid_paths(archive_paths, archive_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-NULL root paths, archive paths and out_set are required");
  }
  if (policy != RADICLE_ARCHIVE_POLICY_FAIL && policy != RADICLE_ARCHIVE_POLICY_SKIP) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the archive policy is not a known value");
  }
  return guarded("unknown exception while opening the script set", [&] {
    std::vector<std::filesystem::path> roots;
    for (size_t i = 0; i < root_count; ++i) roots.push_back(utf8_path(root_paths[i]));
    std::vector<std::filesystem::path> archives;
    for (size_t i = 0; i < archive_count; ++i) archives.push_back(utf8_path(archive_paths[i]));
    auto opened = fo4::archive::AssetResolver::open_roots(
        roots, archives,
        policy == RADICLE_ARCHIVE_POLICY_SKIP ? fo4::archive::ArchiveFailurePolicy::skip
                                              : fo4::archive::ArchiveFailurePolicy::fail);
    auto set = std::make_unique<radicle_script_set>();
    set->owned = std::make_unique<radicle_assets>(radicle_assets{std::move(opened.resolver)});
    set->assets = set->owned.get();
    for (const auto& failure : opened.failures) {
      set->failures.push_back({failure.index, fo4::io::utf8(failure.path), failure.message});
    }
    set->winners = fo4::pex_analysis::resolve_script_set(set->owned->value);
    *out_set = set.release();
    return RADICLE_STATUS_OK;
  });
}

size_t radicle_script_set_failure_count(const radicle_script_set* set) {
  clear_error();
  return set == nullptr ? 0 : set->failures.size();
}

radicle_status radicle_script_set_failure(const radicle_script_set* set,  size_t index, 
    radicle_script_set_failure_info* out_failure) {
  clear_error();
  if (out_failure != nullptr) *out_failure = {};
  if (!radicle_c_detail::all_present(set, out_failure)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "set and out_failure are required");
  if (index >= set->failures.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "failure index is out of range");
  const auto& failure = set->failures[index];
  *out_failure = {failure.archive_index, failure.path.c_str(), failure.message.c_str()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_set_parent_chain_valid(const radicle_script_set* set,  const char* object_name, 
    int32_t* out_valid) {
  clear_error();
  if (out_valid != nullptr) *out_valid = 0;
  if (!radicle_c_detail::all_present(set, object_name, out_valid))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "set, object_name and out_valid are required");
  return guarded("unknown exception while checking a parent chain", [&] {
    *out_valid = fo4::pex_analysis::parent_chain_valid(library_of(*set), object_name) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_script_set_census(const radicle_script_set* set, radicle_script_census** out_census) {
  clear_error();
  if (out_census != nullptr) *out_census = nullptr;
  if (!radicle_c_detail::all_present(set, out_census)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "set and out_census are required");
  return guarded("unknown exception while collecting the census", [&] {
    auto census = std::make_unique<radicle_script_census>();
    census->value = fo4::pex_analysis::collect_script_census(library_of(*set));
    *out_census = census.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_script_census_destroy(radicle_script_census* census) {
  clear_error();
  delete census;
}

radicle_status radicle_script_census_totals_get(const radicle_script_census* census, 
    radicle_script_census_totals* out_totals) {
  clear_error();
  if (out_totals != nullptr) *out_totals = {};
  if (!radicle_c_detail::all_present(census, out_totals))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "census and out_totals are required");
  const auto& value = census->value;
  *out_totals = {value.objects, value.unreadable.size(), value.sites.size(), value.script_calls,
                 value.unresolved.size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_census_site_get(const radicle_script_census* census,  size_t index, 
    radicle_script_census_site* out_site) {
  clear_error();
  if (out_site != nullptr) *out_site = {};
  if (!radicle_c_detail::all_present(census, out_site)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "census and out_site are required");
  if (index >= census->value.sites.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "site index is out of range");
  const auto& site = census->value.sites[index];
  *out_site = {site.script.c_str(), site.function.c_str(), site.instruction, site.is_static ? 1 : 0,
               site.target.c_str(), site.called_function.c_str()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_census_unresolved(const radicle_script_census* census,  size_t index, 
    const char** out_text) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (!radicle_c_detail::all_present(census, out_text)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "census and out_text are required");
  if (index >= census->value.unresolved.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unresolved index is out of range");
  *out_text = census->value.unresolved[index].c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_census_unreadable(const radicle_script_census* census,  size_t index, 
    const char** out_name) {
  clear_error();
  if (out_name != nullptr) *out_name = nullptr;
  if (!radicle_c_detail::all_present(census, out_name)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "census and out_name are required");
  if (index >= census->value.unreadable.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unreadable index is out of range");
  *out_name = census->value.unreadable[index].c_str();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_native_surface_build(const radicle_script_set* set,  const char* const* scripts, 
    size_t script_count,  const char* const* bound_natives,  size_t bound_count,  radicle_native_surface** out_surface
    ) {
  clear_error();
  if (out_surface != nullptr) *out_surface = nullptr;
  if (set == nullptr || out_surface == nullptr || !valid_paths(scripts, script_count) ||
      !valid_paths(bound_natives, bound_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "set and out_surface are required, and script and bound names must not be NULL");
  }
  return guarded("unknown exception while building the native surface", [&] {
    std::set<std::string> wanted;
    for (size_t i = 0; i < script_count; ++i) wanted.insert(fold_name(scripts[i]));
    std::set<std::string> bound;
    for (size_t i = 0; i < bound_count; ++i) bound.insert(fold_name(bound_natives[i]));

    const auto census = fo4::pex_analysis::collect_script_census(library_of(*set));
    auto surface = std::make_unique<radicle_native_surface>();
    std::map<std::string, radicle_native_surface_entry> grouped;
    for (const auto& site : census.sites) {
      if (!wanted.contains(fold_name(site.script))) continue;
      const std::string key = fold_name(site.script) + '\n' + fold_name(site.declaring_class) + '\n' +
                              fold_name(site.called_function);
      auto [it, inserted] = grouped.try_emplace(key);
      auto& entry = it->second;
      if (inserted) {
        entry.script = site.script;
        entry.declaring_class = site.declaring_class;
        entry.native = site.called_function;
        entry.bound = bound.contains(fold_name(site.declaring_class + "." + site.called_function));
      }
      ++entry.call_count;
    }
    surface->rows.reserve(grouped.size());
    for (auto& group : grouped) surface->rows.push_back(std::move(group.second));

    for (const auto& text : census.unresolved) {
      const auto bracket = text.find('[');
      if (bracket == std::string::npos) continue;
      if (wanted.contains(fold_name(std::string_view(text).substr(0, bracket)))) surface->unresolved.push_back(text);
    }
    *out_surface = surface.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_native_surface_destroy(radicle_native_surface* surface) {
  clear_error();
  delete surface;
}

size_t radicle_native_surface_count(const radicle_native_surface* surface) {
  clear_error();
  return surface == nullptr ? 0 : surface->rows.size();
}

radicle_status radicle_native_surface_row_get(const radicle_native_surface* surface,  size_t index, 
    radicle_native_surface_row* out_row) {
  clear_error();
  if (out_row != nullptr) *out_row = {};
  if (!radicle_c_detail::all_present(surface, out_row)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "surface and out_row are required");
  if (index >= surface->rows.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "row index is out of range");
  const auto& row = surface->rows[index];
  *out_row = {row.script.c_str(), row.declaring_class.c_str(), row.native.c_str(), row.call_count,
              row.bound ? 1 : 0};
  return RADICLE_STATUS_OK;
}

size_t radicle_native_surface_unresolved_count(const radicle_native_surface* surface) {
  clear_error();
  return surface == nullptr ? 0 : surface->unresolved.size();
}

radicle_status radicle_native_surface_unresolved(const radicle_native_surface* surface,  size_t index, 
    const char** out_text) {
  clear_error();
  if (out_text != nullptr) *out_text = nullptr;
  if (!radicle_c_detail::all_present(surface, out_text)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "surface and out_text are required");
  if (index >= surface->unresolved.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unresolved index is out of range");
  *out_text = surface->unresolved[index].c_str();
  return RADICLE_STATUS_OK;
}

size_t radicle_script_set_count(const radicle_script_set* set) {
  clear_error();
  return set == nullptr ? 0 : set->winners.size();
}

radicle_status radicle_script_set_get(const radicle_script_set* set,  size_t index, 
    radicle_script_set_winner* out_winner) {
  clear_error();
  if (out_winner != nullptr) *out_winner = {};
  if (!radicle_c_detail::all_present(set, out_winner)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "set and out_winner are required");
  if (index >= set->winners.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "winner index is out of range");
  const auto& winner = set->winners[index];
  out_winner->name = winner.winner.name.c_str();
  out_winner->winner = to_c_candidate(winner.winner);
  out_winner->replaced = static_cast<uint32_t>(winner.replaced);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_script_set_read(const radicle_script_set* set,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (!radicle_c_detail::all_present(set, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "set, out_bytes and out_size are required");
  if (index >= set->winners.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "winner index is out of range");
  return guarded("unknown exception while reading a script payload", [&] {
    return radicle_c_detail::copy_out_bytes(set->assets->value.read(set->winners[index].winner.location), out_bytes, out_size, k_copy_messages);
  });
}

void radicle_script_set_destroy(radicle_script_set* set) {
  clear_error();
  delete set;
}

}  // extern "C"
