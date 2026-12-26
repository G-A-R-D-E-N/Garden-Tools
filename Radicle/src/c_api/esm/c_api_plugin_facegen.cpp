#include "fo4/c_api_plugin_forms.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_refusal.hpp"

#include <fo4/archive/assets.hpp>
#include <fo4/forms/facegen_export.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/plugin/batch_patch.hpp>
#include <fo4/text/encoding.hpp>

using namespace radicle_c_detail;

namespace {

const char* state_name(fo4::forms::FaceGenState state) {
  switch (state) {
    case fo4::forms::FaceGenState::missing: return "missing";
    case fo4::forms::FaceGenState::stale: return "stale";
    case fo4::forms::FaceGenState::current: return "current";
  }
  return "missing";
}

std::vector<std::string> form_keys_from(const char* text) {
  if (trimmed(text != nullptr ? text : "").empty()) return {};
  const auto parsed = nlohmann::json::parse(text, nullptr, false);
  if (!parsed.is_array()) throw Refusal{"InvalidFormKeys", "form keys must be a JSON array of strings"};
  std::vector<std::string> keys;
  for (const auto& item : parsed) {
    if (!item.is_string()) throw Refusal{"InvalidFormKeys", "every form key must be a string"};
    keys.push_back(item.get<std::string>());
  }
  return keys;
}

struct Targets {
  std::vector<const fo4::env::RecordRef*> refs;
  nlohmann::json rejected = nlohmann::json::array();
};

Targets facegen_targets(const fo4::env::Environment& env, const std::string& plugin,
                        const std::vector<std::string>& keys) {
  const auto npc = fo4::Signature::from_string("NPC_");
  Targets out;
  if (keys.empty()) {
    const auto wanted = fo4::text::fold(plugin);
    for (const auto* ref : env.winners_of(npc)) {
      if (fo4::text::fold(ref->record->form_key.owner().filename()) == wanted) out.refs.push_back(ref);
    }
    return out;
  }
  for (const auto& text : keys) {
    fo4::FormKey key;
    try {
      key = fo4::FormKey::parse(text);
    } catch (const std::exception& error) {
      throw Refusal{"InvalidFormKey", error.what()};
    }
    const auto* ref = env.winner(key);
    if (ref == nullptr || ref->record->header.signature != npc) {
      out.rejected.push_back({{"formKey", text}, {"state", "error"}, {"error", "not an NPC_ record"}});
      continue;
    }
    out.refs.push_back(ref);
  }
  return out;
}

nlohmann::json facegen_item(const fo4::env::Environment& env, const fo4::env::RecordRef& ref,
                            const fo4::archive::AssetResolver& resolver, const std::filesystem::path& output_dir,
                            bool write, std::size_t& written) {
  nlohmann::json item{{"formKey", ref.record->form_key.to_string()},
                      {"editorId", fo4::record_editor_id(*ref.record)}};
  auto files = nlohmann::json::array();
  try {
    item["state"] = state_name(fo4::forms::npc_facegen_state(env, ref, resolver));
    if (!write) return item;
    const auto exported = fo4::forms::export_npc_facegen(env, ref, resolver);
    for (const auto& file : exported.files) {
      const auto path = output_dir / utf8_path(file.path);
      std::filesystem::create_directories(path.parent_path());
      fo4::io::write_file_atomic(path, file.bytes);
      files.push_back(file.path);
      ++written;
    }
    item["written"] = files;
    item["notes"] = exported.notes;
  } catch (const std::exception& error) {
    item["state"] = "error";
    item["error"] = error.what();
    if (!files.empty()) item["written"] = files;
  }
  return item;
}

nlohmann::json facegen_run(const fo4::env::Environment& env, const radicle_facegen_request& request, bool write) {
  const std::string plugin = request.plugin_name != nullptr ? request.plugin_name : "";
  const auto keys = form_keys_from(request.form_keys_json);
  if (!env.find_plugin(plugin)) throw Refusal{"PluginNotLoaded", "Plugin is not loaded: " + plugin};
  if (request.data_dir == nullptr || *request.data_dir == '\0') {
    throw Refusal{"DataDirectoryMissing", "The game Data directory is not set"};
  }
  if (write && (request.output_dir == nullptr || *request.output_dir == '\0')) {
    throw Refusal{"FaceGenOutputInvalid", "Could not resolve the FaceGen output directory"};
  }
  const auto root = utf8_path(request.data_dir);
  const auto output_dir = write ? utf8_path(request.output_dir) : std::filesystem::path{};
  try {
    auto targets = facegen_targets(env, plugin, keys);
    std::vector<std::string> names{"Fallout4.esm"};
    for (const auto& info : env.plugins()) {
      if (fo4::text::fold(info.key.filename()) != "fallout4.esm") names.emplace_back(info.key.filename());
    }
    const std::vector<std::filesystem::path> roots{root};
    const auto opened = fo4::archive::AssetResolver::open_roots(
        roots, fo4::archive::archive_load_order(root, {}, names), fo4::archive::ArchiveFailurePolicy::skip);
    std::size_t written = 0;
    auto rows = std::move(targets.rejected);
    for (const auto* ref : targets.refs) {
      rows.push_back(facegen_item(env, *ref, opened.resolver, output_dir, write, written));
    }
    const nlohmann::json reply{{"outputDir", write ? request.output_dir : ""},
                               {"filesWritten", written},
                               {"npcs", std::move(rows)}};
    return edit_reply(reply.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
  } catch (const Refusal&) {
    throw;
  } catch (const std::exception& error) {
    throw Refusal{write ? "FaceGenExportFailed" : "FaceGenStatusFailed", error.what()};
  }
}

}  // namespace

extern "C" radicle_status radicle_env_facegen_run(const radicle_env* env, const radicle_facegen_request* request,
                                                  int32_t write, uint8_t** out_bytes, size_t* out_size) {
  return reply_json("FaceGen failed", out_bytes, out_size, [&] {
    if (!env || !request) throw std::invalid_argument("env and request are required");
    return facegen_run(env->value, *request, write != 0);
  });
}
