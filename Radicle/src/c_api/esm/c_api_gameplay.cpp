#include "c_api_forms_internal.hpp"
#include "fo4/c_api_gameplay.h"
#include "fo4/forms/faction.hpp"
#include "fo4/forms/gameplay_rules.hpp"
#include "fo4/forms/npc.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cmath>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

struct GameplayHolder {
  radicle_npc_gameplay view{};
  TextStore text;
  std::vector<radicle_form_key> template_chain;
  std::vector<radicle_form_key> spells;
  std::vector<radicle_npc_faction_membership> factions;
  std::vector<radicle_npc_perk_rank> perks;
  std::vector<const char*> stubs;
};

struct InventoryHolder {
  radicle_npc_inventory view{};
  std::vector<radicle_npc_inventory_item> items;
};

radicle_status require_decodable_record(const fo4::Record& record) {
  try {
    fo4::require_decodable(record);
  } catch (const std::invalid_argument& error) {
    return fail(RADICLE_STATUS_PARSE_ERROR, error.what());
  }
  return RADICLE_STATUS_OK;
}

template <class Fn>
radicle_status gameplay_guarded(const char* what, Fn&& fn) {
  return guarded(what, [&]() -> radicle_status {
    try {
      return fn();
    } catch (const fo4::forms::GameplayError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::NpcError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::forms::FactionError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    } catch (const fo4::env::EnvironmentError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status check_key(const radicle_env* env,
                         radicle_form_key c_key,
                         fo4::Signature signature,
                         std::optional<fo4::FormKey>& out) {
  const auto key = to_form_key(c_key);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid record key is required");
  const auto* ref = env->value.winner(*key);
  if (ref == nullptr || ref->record->header.flags.is_deleted()) {
    return fail(RADICLE_STATUS_NOT_FOUND, "record is not in this environment");
  }
  if (ref->record->header.signature != signature) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record has the wrong signature");
  }
  if (const auto status = require_decodable_record(*ref->record); status != RADICLE_STATUS_OK) return status;
  out = key;
  return RADICLE_STATUS_OK;
}

radicle_status require_readable(const radicle_record* record, const char* signature) {
  const auto& source = *to_ref(record)->record;
  if (source.header.signature != fo4::Signature::from_string(signature)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record has the wrong signature");
  }
  return require_decodable_record(source);
}

radicle_npc_template_source to_c_template_source(const radicle_env& env, const fo4::forms::NpcTemplateSource& source) {
  radicle_npc_template_source view{};
  view.source = to_c_key(env, source.source);
  view.reason = static_cast<radicle_npc_template_reason>(static_cast<int>(source.reason));
  view.hops = source.hops;
  view.has_blocker = static_cast<uint8_t>(source.blocker ? 1 : 0);
  view.blocker = to_c_key(env, source.blocker);
  return view;
}

template <class Out, class Fn>
radicle_status decode_gameplay(const radicle_env* env,
                               const radicle_record* record,
                               const char* sig,
                               Out* out,
                               const char* what,
                               Fn&& fn) {
  clear_error();
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  *out = {};
  if (const auto status = require_readable(record, sig); status != RADICLE_STATUS_OK) return status;
  return gameplay_guarded(what, [&]() -> radicle_status {
    fn(*to_ref(record), *out);
    return RADICLE_STATUS_OK;
  });
}

template <class Out, class Fn>
radicle_status decode_gameplay_holder(const radicle_env* env,
                                      const radicle_record* record,
                                      const char* sig,
                                      Out** out,
                                      const char* what,
                                      Fn&& fn) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_readable(record, sig); status != RADICLE_STATUS_OK) return status;
  using Holder = FirstArgT<Fn>;
  return gameplay_guarded(what, [&]() -> radicle_status {
    auto holder = std::make_unique<Holder>();
    fn(*holder);
    return finish_holder(std::move(holder), out);
  });
}

template <class Write>
radicle_status read_actor_value_base(const radicle_env* env,
                                     const radicle_record* npc,
                                     radicle_form_key avif,
                                     const void* out,
                                     Write&& write) {
  clear_error();
  if (const auto status = require_env_record(env, npc, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  std::optional<fo4::FormKey> key;
  if (const auto status = check_key(env, avif, fo4::Signature::from_string("AVIF"), key);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while reading actor value base", [&] {
    write(fo4::forms::actor_value_base(env->value, ref, *key));
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_npc_gameplay_decode(const radicle_env* env,
                                           const radicle_record* npc,
                                           radicle_npc_gameplay** out_gameplay) {
  return decode_gameplay_holder(env, npc, "NPC_", out_gameplay, "unknown exception while decoding NPC_ gameplay",
                                [&](GameplayHolder& h) {
    const auto data = fo4::forms::decode_npc_gameplay(env->value, *to_ref(npc));
    auto& view = h.view;
    view.npc = to_c_key(*env, data.npc);
    view.configuration_flags = data.configuration_flags;
    view.level_raw = data.level_raw;
    view.calc_min_level = data.calc_min_level;
    view.calc_max_level = data.calc_max_level;
    view.template_flags = data.template_flags;
    view.level_is_multiplier = static_cast<uint8_t>(data.level_is_multiplier ? 1 : 0);
    view.has_race = static_cast<uint8_t>(data.race ? 1 : 0);
    view.race = to_c_key(*env, data.race);
    view.has_class = static_cast<uint8_t>(data.class_form ? 1 : 0);
    view.class_form = to_c_key(*env, data.class_form);
    view.has_combat_style = static_cast<uint8_t>(data.combat_style ? 1 : 0);
    view.combat_style = to_c_key(*env, data.combat_style);
    view.has_crime_faction = static_cast<uint8_t>(data.crime_faction ? 1 : 0);
    view.crime_faction = to_c_key(*env, data.crime_faction);
    view.has_template = static_cast<uint8_t>(data.template_base ? 1 : 0);
    view.template_base = to_c_key(*env, data.template_base);
    for (const auto& key : data.template_chain) h.template_chain.push_back(to_c_key(*env, key));
    for (const auto& key : data.spells) h.spells.push_back(to_c_key(*env, key));
    for (const auto& faction : data.factions) {
      h.factions.push_back({to_c_key(*env, faction.faction), static_cast<int32_t>(faction.rank)});
    }
    for (const auto& perk : data.perks) h.perks.push_back({to_c_key(*env, perk.perk), perk.rank});
    view.has_ai_data = static_cast<uint8_t>(data.ai ? 1 : 0);
    if (data.ai) {
      view.ai.aggression = data.ai->aggression;
      view.ai.confidence = data.ai->confidence;
      view.ai.energy_level = data.ai->energy_level;
      view.ai.morality = data.ai->morality;
      view.ai.mood = data.ai->mood;
      view.ai.assistance = data.ai->assistance;
    }
    view.has_calculated_stats = static_cast<uint8_t>(data.calculated ? 1 : 0);
    if (data.calculated) {
      view.calculated_health = data.calculated->health;
      view.calculated_action_points = data.calculated->action_points;
    }
    for (const auto& stub : data.stubs) h.stubs.push_back(h.text.keep(std::string_view(stub)));
    view.template_chain = data_or_null(h.template_chain);
    view.template_chain_count = h.template_chain.size();
    view.spells = data_or_null(h.spells);
    view.spell_count = h.spells.size();
    view.factions = data_or_null(h.factions);
    view.faction_count = h.factions.size();
    view.perks = data_or_null(h.perks);
    view.perk_count = h.perks.size();
    view.stubs = data_or_null(h.stubs);
    view.stub_count = h.stubs.size();
  });
}

void radicle_npc_gameplay_free(radicle_npc_gameplay* gameplay) {
  clear_error();
  free_holder<GameplayHolder>(gameplay);
}

radicle_status radicle_npc_inventory_decode(const radicle_env* env,
                                            const radicle_record* npc,
                                            radicle_npc_inventory** out_inventory) {
  return decode_gameplay_holder(env, npc, "NPC_", out_inventory, "unknown exception while decoding NPC_ inventory",
                                [&](InventoryHolder& h) {
    const auto& ref = *to_ref(npc);
    const auto items = fo4::forms::decode_npc_inventory(env->value.plugin(ref.plugin), ref.record->form_key);
    for (const auto& item : items) {
      radicle_npc_inventory_item row{};
      row.item = to_c_key(*env, item.item);
      row.count = item.count;
      if (item.extra_data) {
        row.has_extra = 1;
        row.has_owner = static_cast<uint8_t>(item.extra_data->owner ? 1 : 0);
        row.owner = to_c_key(*env, item.extra_data->owner);
        row.global_or_rank = item.extra_data->global_or_rank;
        row.condition = item.extra_data->condition;
      }
      h.items.push_back(row);
    }
    h.view.items = data_or_null(h.items);
    h.view.item_count = h.items.size();
  });
}

void radicle_npc_inventory_free(radicle_npc_inventory* inventory) {
  clear_error();
  free_holder<InventoryHolder>(inventory);
}

radicle_status radicle_npc_template_source_resolve(const radicle_env* env,
                                                   const radicle_record* npc,
                                                   uint32_t slot,
                                                   radicle_npc_template_source* out) {
  clear_error();
  if (const auto status = require_env_record(env, npc, out); status != RADICLE_STATUS_OK) return status;
  *out = radicle_npc_template_source{};
  if (slot > static_cast<uint32_t>(fo4::forms::NpcTemplateSlot::keywords)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "slot is not a template slot");
  }
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while resolving an NPC_ template slot", [&] {
    const auto result = fo4::forms::resolve_npc_template_source(
        env->value, ref, static_cast<fo4::forms::NpcTemplateSlot>(slot));
    *out = to_c_template_source(*env, result);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_npc_legendary_template_source_resolve(const radicle_env* env,
                                                             const radicle_record* npc,
                                                             uint32_t slot,
                                                             radicle_form_key legendary,
                                                             radicle_npc_template_source* out) {
  clear_error();
  if (const auto status = require_env_record(env, npc, out); status != RADICLE_STATUS_OK) return status;
  *out = radicle_npc_template_source{};
  if (slot > static_cast<uint32_t>(fo4::forms::NpcTemplateSlot::keywords)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "slot is not a template slot");
  }
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while resolving a legendary NPC_ template slot", [&] {
    const auto legendary_key = to_form_key(legendary);
    if (!legendary_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid legendary key is required");
    const auto result = fo4::forms::resolve_npc_legendary_template_source(
        env->value, ref, static_cast<fo4::forms::NpcTemplateSlot>(slot), *legendary_key);
    *out = to_c_template_source(*env, result);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_npc_package_list(const radicle_env* env,
                                        const radicle_record* npc,
                                        radicle_form_key** out_keys,
                                        size_t* out_count,
                                        radicle_npc_template_source* out_reason) {
  clear_error();
  if (out_keys == nullptr || out_count == nullptr || out_reason == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_keys, out_count and out_reason are required");
  }
  *out_keys = nullptr;
  *out_count = 0;
  *out_reason = radicle_npc_template_source{};
  if (const auto status = require_env_record(env, npc, out_keys); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while listing NPC_ packages", [&] {
    const auto result = fo4::forms::npc_package_list(env->value, ref);
    *out_reason = to_c_template_source(*env, result.source);
    const bool decided = result.source.reason == fo4::forms::NpcTemplateReason::own ||
                         result.source.reason == fo4::forms::NpcTemplateReason::template_npc;
    if (!decided) return RADICLE_STATUS_OK;
    std::vector<radicle_form_key> keys;
    for (const auto& key : result.keys) keys.push_back(to_c_key(*env, key));
    static constexpr radicle_c_detail::CopyMessages messages{"out_keys and out_count are required",
                                                              "failed to allocate the package key array"};
    return radicle_c_detail::copy_out(keys, out_keys, out_count, messages);
  });
}

radicle_status radicle_glob_value(const radicle_env* env,
                                  const radicle_record* glob,
                                  uint8_t constant_only,
                                  double* out_value,
                                  radicle_glob_reason* out_reason) {
  clear_error();
  if (out_value == nullptr || out_reason == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_value and out_reason are required");
  }
  *out_value = 0.0;
  *out_reason = RADICLE_GLOB_REASON_NO_VALUE;
  if (const auto status = require_env_record(env, glob, out_value); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(glob);
  if (const auto status = require_decodable_record(*ref.record); status != RADICLE_STATUS_OK) return status;
  return gameplay_guarded("unknown exception while reading a GLOB value", [&] {
    const auto result = fo4::forms::read_global_value(ref, constant_only != 0);
    *out_reason = static_cast<radicle_glob_reason>(static_cast<int>(result.reason));
    if (result.reason == fo4::forms::GlobalValueReason::ok) *out_value = result.value;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_npc_voice_type(const radicle_env* env,
                                      const radicle_record* npc,
                                      radicle_form_key* out_voice,
                                      radicle_npc_template_source* out_reason) {
  clear_error();
  if (out_voice == nullptr || out_reason == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_voice and out_reason are required");
  }
  *out_voice = radicle_form_key{};
  *out_reason = radicle_npc_template_source{};
  if (const auto status = require_env_record(env, npc, out_voice); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while resolving an NPC_ voice type", [&] {
    const auto result = fo4::forms::resolve_npc_voice_type(env->value, ref);
    *out_reason = to_c_template_source(*env, result.origin);
    *out_voice = to_c_key(*env, result.voice);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_actor_level_for_spawn(const radicle_env* env,
                                             const radicle_record* npc,
                                             uint32_t player_level,
                                             int32_t level_modifier,
                                             const radicle_form_key* encounter_zone,
                                             radicle_actor_level* out) {
  clear_error();
  if (const auto status = require_env_record(env, npc, out); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_readable(npc, "NPC_"); status != RADICLE_STATUS_OK) return status;
  std::optional<fo4::FormKey> zone;
  if (encounter_zone != nullptr) {
    if (const auto status = check_key(env, *encounter_zone, fo4::Signature::from_string("ECZN"), zone);
        status != RADICLE_STATUS_OK) {
      return status;
    }
  }
  const auto& ref = *to_ref(npc);
  return gameplay_guarded("unknown exception while computing spawn level", [&] {
    const auto level = fo4::forms::actor_level_for_spawn(
        env->value, ref, player_level, level_modifier, zone,
        [env](std::string_view editor_id) { return engine_default_float(*env, editor_id); });
    out->level = level.level;
    out->raw_level = level.raw_level;
    out->reason = static_cast<radicle_level_reason>(static_cast<int>(level.reason));
    out->zone_level = level.zone_level;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_encounter_zone_level(const radicle_env* env,
                                            const radicle_form_key* encounter_zone,
                                            uint32_t player_level,
                                            uint32_t* out_level,
                                            uint8_t* out_proven) {
  clear_error();
  if (out_level != nullptr) *out_level = 0;
  if (out_proven != nullptr) *out_proven = 0;
  if (env == nullptr || encounter_zone == nullptr || out_level == nullptr || out_proven == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, encounter_zone, out_level and out_proven are required");
  }
  std::optional<fo4::FormKey> zone;
  if (const auto status = check_key(env, *encounter_zone, fo4::Signature::from_string("ECZN"), zone);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  return gameplay_guarded("unknown exception while computing an encounter zone level", [&] {
    const auto level = fo4::forms::zone_level_of(
        env->value, *zone, player_level,
        [env](std::string_view editor_id) { return engine_default_float(*env, editor_id); });
    if (level) {
      *out_level = *level;
      *out_proven = 1;
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_faction_reaction(const radicle_env* env,
                                        const radicle_form_key* actor_factions,
                                        size_t actor_faction_count,
                                        const radicle_form_key* target_factions,
                                        size_t target_faction_count,
                                        radicle_faction_reaction_result* out) {
  clear_error();
  if (env == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and an output are required");
  }
  if ((actor_factions == nullptr && actor_faction_count != 0) ||
      (target_factions == nullptr && target_faction_count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "faction arrays are required when counts are non-zero");
  }
  std::vector<fo4::FormKey> actors;
  for (size_t i = 0; i < actor_faction_count; ++i) {
    std::optional<fo4::FormKey> key;
    if (const auto status = check_key(env, actor_factions[i], fo4::Signature::from_string("FACT"), key);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    actors.push_back(*key);
  }
  std::vector<fo4::FormKey> targets;
  for (size_t i = 0; i < target_faction_count; ++i) {
    std::optional<fo4::FormKey> key;
    if (const auto status = check_key(env, target_factions[i], fo4::Signature::from_string("FACT"), key);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    targets.push_back(*key);
  }
  return gameplay_guarded("unknown exception while resolving faction reaction", [&] {
    const auto result = fo4::forms::faction_reaction(env->value, actors, targets);
    out->reaction = static_cast<radicle_combat_reaction>(static_cast<int>(result.reaction));
    out->reason = static_cast<radicle_reaction_reason>(static_cast<int>(result.reason));
    out->has_decider = static_cast<uint8_t>(result.decider_actor_faction ? 1 : 0);
    out->decider_actor_faction = to_c_key(*env, result.decider_actor_faction);
    out->decider_target_faction = to_c_key(*env, result.decider_target_faction);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_actor_value_base(const radicle_env* env,
                                        const radicle_record* npc,
                                        radicle_form_key avif,
                                        radicle_actor_value_base_result* out) {
  return read_actor_value_base(env, npc, avif, out, [&](const fo4::forms::ActorValueBase& result) {
    constexpr float k_int32_float_limit = 2147483648.0f;
    const bool whole = std::trunc(result.base) == result.base && std::fabs(result.base) < k_int32_float_limit;
    out->base = whole ? static_cast<int32_t>(result.base) : 0;
    out->source = static_cast<radicle_av_source>(static_cast<int>(result.source));
    out->evidence = whole ? static_cast<radicle_av_evidence>(static_cast<int>(result.evidence))
                          : RADICLE_AV_EVIDENCE_UNPROVEN;
  });
}

radicle_status radicle_actor_value_base_ex(const radicle_env* env,
                                           const radicle_record* npc,
                                           radicle_form_key avif,
                                           radicle_actor_value_base_ex_result* out) {
  return read_actor_value_base(env, npc, avif, out, [&](const fo4::forms::ActorValueBase& result) {
    out->base = result.base;
    out->source = static_cast<radicle_av_source>(static_cast<int>(result.source));
    out->evidence = static_cast<radicle_av_evidence>(static_cast<int>(result.evidence));
  });
}

radicle_status radicle_combat_profile_decode(const radicle_env* env,
                                             const radicle_record* npc,
                                             radicle_combat_profile* out) {
  return decode_gameplay(env, npc, "NPC_", out, "unknown exception while decoding combat profile",
                         [&](const fo4::env::RecordRef& ref, radicle_combat_profile& dst) {
    const auto profile = fo4::forms::combat_profile(env->value, ref);
    dst.npc = to_c_key(*env, profile.npc);
    dst.has_style = static_cast<uint8_t>(profile.style ? 1 : 0);
    dst.style = to_c_key(*env, profile.style);
    dst.source = static_cast<radicle_combat_style_source>(static_cast<int>(profile.source));
  });
}

radicle_status radicle_crime_rules_decode(const radicle_env* env,
                                          const radicle_record* faction,
                                          radicle_crime_rules* out) {
  return decode_gameplay(env, faction, "FACT", out, "unknown exception while decoding crime rules",
                         [&](const fo4::env::RecordRef& ref, radicle_crime_rules& dst) {
    const auto rules = fo4::forms::decode_crime_rules(env->value, ref);
    dst.faction = to_c_key(*env, rules.faction);
    dst.has_crime_values = static_cast<uint8_t>(rules.values ? 1 : 0);
    if (rules.values) {
      dst.arrest = rules.values->arrest;
      dst.attack_on_sight = rules.values->attack_on_sight;
      dst.murder = rules.values->murder;
      dst.assault = rules.values->assault;
      dst.trespass = rules.values->trespass;
      dst.pickpocket = rules.values->pickpocket;
      dst.unknown = rules.values->unknown;
    }
    dst.has_steal_multiplier = static_cast<uint8_t>(rules.steal_multiplier ? 1 : 0);
    dst.steal_multiplier = rules.steal_multiplier.value_or(0.0f);
    dst.has_escape = static_cast<uint8_t>(rules.escape ? 1 : 0);
    dst.escape = rules.escape.value_or(0);
    dst.has_werewolf = static_cast<uint8_t>(rules.werewolf ? 1 : 0);
    dst.werewolf = rules.werewolf.value_or(0);
    dst.has_shared_crime_list = static_cast<uint8_t>(rules.shared_crime_list ? 1 : 0);
    dst.shared_crime_list = to_c_key(*env, rules.shared_crime_list);
  });
}

radicle_status radicle_ownership_check(const radicle_env* env,
                                       radicle_form_key owner,
                                       radicle_form_key actor,
                                       const radicle_npc_faction_membership* actor_factions,
                                       size_t actor_faction_count,
                                       int32_t required_rank,
                                       uint8_t* allowed) {
  clear_error();
  if (env == nullptr || allowed == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and an output are required");
  }
  if (actor_factions == nullptr && actor_faction_count != 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "actor_factions is required when the count is non-zero");
  }
  const auto owner_key = to_form_key(owner);
  const auto actor_key = to_form_key(actor);
  if (!owner_key || !actor_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "valid owner and actor keys are required");
  std::vector<fo4::forms::FactionMembership> memberships;
  for (size_t i = 0; i < actor_faction_count; ++i) {
    const auto key = to_form_key(actor_factions[i].faction);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid faction key is required");
    memberships.push_back({*key, actor_factions[i].rank});
  }
  return gameplay_guarded("unknown exception while checking ownership", [&] {
    *allowed = static_cast<uint8_t>(
      fo4::forms::ownership_allowed(env->value, *owner_key, *actor_key, memberships, required_rank) ? 1 : 0);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_encounter_zone_decode(const radicle_env* env,
                                             const radicle_record* eczn,
                                             radicle_encounter_zone* out_zone) {
  return decode_gameplay(env, eczn, "ECZN", out_zone, "unknown exception while decoding ECZN",
                         [&](const fo4::env::RecordRef& ref, radicle_encounter_zone& dst) {
    const auto data = fo4::forms::decode_encounter_zone(env->value, ref);
    dst.zone = to_c_key(*env, data.zone);
    dst.has_owner = static_cast<uint8_t>(data.owner ? 1 : 0);
    dst.owner = to_c_key(*env, data.owner);
    dst.has_location = static_cast<uint8_t>(data.location ? 1 : 0);
    dst.location = to_c_key(*env, data.location);
    dst.rank = data.rank;
    dst.min_level = data.min_level;
    dst.flags = data.flags;
    dst.max_level = data.max_level;
    dst.never_resets = static_cast<uint8_t>(data.never_resets() ? 1 : 0);
    dst.match_pc_below_min = static_cast<uint8_t>(data.match_pc_below_min() ? 1 : 0);
    dst.disable_combat_boundary = static_cast<uint8_t>(data.disable_combat_boundary() ? 1 : 0);
    dst.is_workshop = static_cast<uint8_t>(data.is_workshop() ? 1 : 0);
  });
}

radicle_status radicle_transform_decode(const radicle_env* env,
                                        const radicle_record* trns,
                                        radicle_transform_record* out_transform) {
  return decode_gameplay(env, trns, "TRNS", out_transform, "unknown exception while decoding TRNS",
                         [&](const fo4::env::RecordRef& ref, radicle_transform_record& dst) {
    const auto data = fo4::forms::decode_transform_record(ref);
    dst.form = to_c_key(*env, data.form);
    dst.position_x = data.position_x;
    dst.position_y = data.position_y;
    dst.position_z = data.position_z;
    dst.rotation_x = data.rotation_x;
    dst.rotation_y = data.rotation_y;
    dst.rotation_z = data.rotation_z;
    dst.scale = data.scale;
    dst.has_zoom_min = static_cast<uint8_t>(data.zoom_min ? 1 : 0);
    dst.zoom_min = data.zoom_min.value_or(0.0f);
    dst.has_zoom_max = static_cast<uint8_t>(data.zoom_max ? 1 : 0);
    dst.zoom_max = data.zoom_max.value_or(0.0f);
  });
}

radicle_status radicle_npc_ai_behavior_decode(const radicle_env* env,
                                              const radicle_record* npc,
                                              radicle_npc_ai_behavior* out_behavior) {
  return decode_gameplay(env, npc, "NPC_", out_behavior, "unknown exception while decoding NPC_ AI behavior",
                         [&](const fo4::env::RecordRef& ref, radicle_npc_ai_behavior& dst) {
    const auto data = fo4::forms::decode_npc_ai_behavior(env->value, ref);
    dst.npc = to_c_key(*env, data.npc);
    dst.configuration_flags = data.configuration_flags;
    dst.disposition_base = data.disposition_base;
    dst.bleedout_override = data.bleedout_override;
    dst.affects_stealth_meter = static_cast<uint8_t>(data.affects_stealth_meter ? 1 : 0);
    dst.essential = static_cast<uint8_t>(data.essential ? 1 : 0);
    dst.unique = static_cast<uint8_t>(data.unique ? 1 : 0);
    dst.protected_actor = static_cast<uint8_t>(data.protected_actor ? 1 : 0);
    dst.player_protected = static_cast<uint8_t>(data.player_protected ? 1 : 0);
    dst.invulnerable = static_cast<uint8_t>(data.invulnerable ? 1 : 0);
    dst.disable_non_combat_regen = static_cast<uint8_t>(data.disable_non_combat_regen ? 1 : 0);
    dst.doesnt_bleed = static_cast<uint8_t>(data.doesnt_bleed ? 1 : 0);
    dst.no_bleedout_recovery = static_cast<uint8_t>(data.no_bleedout_recovery ? 1 : 0);
    dst.disable_combat = static_cast<uint8_t>(data.disable_combat ? 1 : 0);
    dst.has_ai_data = static_cast<uint8_t>(data.ai ? 1 : 0);
    if (data.ai) {
      dst.aggression = data.ai->aggression;
      dst.confidence = data.ai->confidence;
      dst.energy_level = data.ai->energy_level;
      dst.morality = data.ai->morality;
      dst.mood = data.ai->mood;
      dst.assistance = data.ai->assistance;
      dst.aggro_radius_behavior = data.ai->aggro_radius_behavior;
      dst.aggro_unknown = data.ai->aggro_unknown;
      dst.warn_radius = data.ai->warn_radius;
      dst.warn_attack_radius = data.ai->warn_attack_radius;
      dst.attack_radius = data.ai->attack_radius;
      dst.has_no_slow_approach = static_cast<uint8_t>(data.ai->has_no_slow_approach ? 1 : 0);
      dst.no_slow_approach = data.ai->no_slow_approach;
    }
    dst.has_preview_transform = static_cast<uint8_t>(data.preview_transform ? 1 : 0);
    dst.preview_transform = to_c_key(*env, data.preview_transform);
  });
}

}  // extern "C"
