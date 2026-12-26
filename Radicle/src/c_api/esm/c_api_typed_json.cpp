#include "c_api_typed_json.hpp"

#include "../core/c_api_json_reply.hpp"
#include "fo4/c_api_plugin_ops.h"

namespace radicle_c_typed {
namespace {

struct ReadMethod {
  std::string_view name;
  const char* failure;
  json (*read)(const ReadContext&, const json&);
};

constexpr ReadMethod k_reads[] = {
    {"GetNpc", "NpcReadFailed", read_npc},
    {"GetFaction", "FactionReadFailed", read_faction},
    {"GetLeveledList", "LeveledListReadFailed", read_leveled_list},
    {"GetWeaponDamageTypes", "WeaponReadFailed", read_weapon_damage},
    {"GetMagicEffects", "MagicEffectReadFailed", read_magic},
    {"GetPerkEffects", "PerkReadFailed", read_perk},
    {"GetTerminalEntries", "TerminalReadFailed", read_terminal},
    {"GetRaceSkeletons", "RaceSkeletonReadFailed", read_race_skeletons},
    {"GetActorBodies", "ActorBodyReadFailed", read_actor_bodies},
    {"GetIdleTree", "IdleTreeReadFailed", read_idle_tree},
    {"GetFormVisual", "FormVisualFailed", read_form_visual},
    {"GetMaterialSwap", "MaterialSwapReadFailed", read_swap},
};

json error_reply(const std::string& code, const std::string& message) {
  return {{"error", {{"code", code}, {"message", message}}}};
}

template <class Run>
json checked_reply(const char* failure, Run run) {
  try {
    return run();
  } catch (const Refusal& refusal) {
    return error_reply(refusal.code, refusal.what());
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& error) {
    return error_reply(failure, error.what());
  }
}

}  // namespace
}  // namespace radicle_c_typed

radicle_status radicle_env_typed_read_json(const radicle_env* env, const radicle_env* base_env,
                                           const char* request_json, uint8_t** out_text, size_t* out_size) {
  using radicle_c_typed::json;
  radicle_c_detail::clear_error();
  if (env == nullptr || request_json == nullptr || out_text == nullptr || out_size == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, request_json and outputs are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  return radicle_c_detail::guard_exceptions("unknown exception while reading a typed record", [&]() -> radicle_status {
    const auto request = json::parse(request_json, nullptr, false);
    const auto method = request.is_object() ? request.value("method", std::string()) : std::string();
    const auto& args = request.is_object() && request.contains("args") ? request.at("args") : json();
    const auto folder = request.is_object() ? request.value("pluginDir", std::string()) : std::string();
    for (const auto& entry : radicle_c_typed::k_reads) {
      if (entry.name != method) continue;
      const radicle_c_typed::ReadContext context{env->value, base_env != nullptr ? *base_env : *env,
                                                 radicle_c_detail::utf8_path(folder)};
      const auto reply = radicle_c_typed::checked_reply(entry.failure, [&] {
        return json{{"result", entry.read(context, args)}};
      });
      return radicle_c_detail::copy_json(reply, out_text, out_size);
    }
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown typed read method");
  });
}
