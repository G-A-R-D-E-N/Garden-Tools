#include "c_api_typed_write.hpp"

#include "../core/c_api_json_reply.hpp"
#include "fo4/c_api_plugin_ops.h"

namespace radicle_c_typed {
namespace {

struct WriteMethod {
  std::string_view name;
  const char* failure;
  Edit (*write)(EditContext&, const json&);
};

// Constraint: args is [master]; the host calls this before retrying a link write.
Edit add_link_master(EditContext& context, const json& args) {
  ensure_owner_master(context, fo4::PluginKey::from_filename(string_arg(args, 0)));
  return {nullptr, true};
}

constexpr WriteMethod k_writes[] = {
    {"AddMaster", "AddMasterFailed", add_link_master},
    {"EditNpcEntries", "NpcWriteFailed", edit_npc},
    {"EditFactionEntries", "FactionWriteFailed", edit_faction},
    {"SetLeveledListSettings", "LeveledListWriteFailed", set_leveled_settings},
    {"EditLeveledListEntry", "LeveledListWriteFailed", edit_leveled_entry},
    {"AddMagicEffect", "MagicEffectWriteFailed", add_magic},
    {"SetMagicEffect", "MagicEffectWriteFailed", set_magic},
    {"RemoveMagicEffect", "MagicEffectWriteFailed", remove_magic},
    {"SetMessageButtons", "MessageButtonsWriteFailed", set_message_buttons},
    {"SetTerminalEntries", "TerminalWriteFailed", set_terminal},
    {"MoveIdle", "IdleMoveFailed", move_idle},
    {"SetMaterialSwap", "MaterialSwapWriteFailed", set_swap},
    {"MergeInnr", "MergeInnrFailed", merge_innr},
    {"ImportInnr", "ImportInnrFailed", import_innr},
};

json refusal_reply(const std::string& code, const std::string& message) {
  return {{"error", {{"code", code}, {"message", message}}}};
}

// Constraint: the plugin takes the edited copy only when the writer succeeds and reports a change.
json run_write(const WriteMethod& method, fo4::Plugin& target, const fo4::env::Environment& env, const json& args) {
  try {
    auto mutated = target;
    EditContext context{env, mutated, std::string(target.key.filename())};
    const auto edit = method.write(context, args);
    if (edit.changed) target = std::move(mutated);
    return {{"result", edit.result}, {"changed", edit.changed}};
  } catch (const Refusal& refusal) {
    return refusal_reply(refusal.code, refusal.what());
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& error) {
    return refusal_reply(method.failure, error.what());
  }
}

}  // namespace

void ensure_owner_master(EditContext& context, const fo4::PluginKey& owner) {
  auto& plugin = context.plugin;
  if (owner.empty() || owner == plugin.key) return;
  for (const auto& master : plugin.header.masters) {
    if (master.key == owner) return;
  }
  const auto& env = context.env;
  const auto owner_index = env.find_plugin(owner.filename());
  if (!owner_index) return;
  const auto target_index = env.find_plugin(plugin.key.filename());
  if (target_index && *target_index <= *owner_index) {
    throw Refusal("MasterOrder", "Master " + std::string(owner.filename()) + " does not load before " +
                                     context.name + "; a master must precede the plugin that declares it");
  }
  const auto kind = fo4::classify_plugin_kind(env.plugin(*owner_index).header.tes4_flags, owner);
  std::vector<fo4::MasterDescriptor> masters;
  masters.reserve(plugin.header.masters.size() + 1);
  for (const auto& master : plugin.header.masters) masters.push_back({master.key, master.kind});
  place_master(masters, env, {owner, kind});
  remap_masters(context, std::move(masters));
}

void place_master(std::vector<fo4::MasterDescriptor>& masters, const fo4::env::Environment& env,
                  const fo4::MasterDescriptor& added) {
  const auto index = env.find_plugin(added.key.filename());
  const auto later = std::find_if(masters.begin(), masters.end(), [&](const fo4::MasterDescriptor& master) {
    const auto declared = env.find_plugin(master.key.filename());
    return index && declared && *declared > *index;
  });
  masters.insert(later, added);
}

}  // namespace radicle_c_typed

radicle_status radicle_plugin_typed_edit_json(radicle_plugin* plugin, const radicle_env* env,
                                              const char* request_json, uint8_t** out_text, size_t* out_size) {
  using radicle_c_typed::json;
  radicle_c_detail::clear_error();
  if (plugin == nullptr || env == nullptr || request_json == nullptr || out_text == nullptr || out_size == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "plugin, env, request_json and outputs are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  return radicle_c_detail::guard_exceptions("unknown exception while editing a typed record", [&]() -> radicle_status {
    const auto request = json::parse(request_json, nullptr, false);
    const auto method = request.is_object() ? request.value("method", std::string()) : std::string();
    const auto& args = request.is_object() && request.contains("args") ? request.at("args") : json();
    for (const auto& entry : radicle_c_typed::k_writes) {
      if (entry.name != method) continue;
      const auto reply = radicle_c_typed::run_write(entry, plugin->value, env->value, args);
      return radicle_c_detail::copy_json(reply, out_text, out_size);
    }
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown typed edit method");
  });
}
