#include "fo4/c_api_previs.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/previs/detect.hpp"
#include "fo4/previs/patch.hpp"
#include "fo4/previs/patch_assets.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using fo4::previs::PatchError;
using fo4::previs::PatchFailure;
using Json = nlohmann::json;

radicle_status status_of(PatchFailure kind) {
  switch (kind) {
    case PatchFailure::invalid_argument:
      return RADICLE_STATUS_INVALID_ARGUMENT;
    case PatchFailure::not_found:
      return RADICLE_STATUS_NOT_FOUND;
    case PatchFailure::io:
      return RADICLE_STATUS_IO_ERROR;
    case PatchFailure::parse:
      return RADICLE_STATUS_PARSE_ERROR;
    case PatchFailure::internal:
      break;
  }
  return RADICLE_STATUS_INTERNAL_ERROR;
}

radicle_status fail_patch(const PatchError& error) {
  const auto text = error.code + ": " + error.message;
  return fail(status_of(error.kind), text.c_str());
}

bool parse_options(const char* text, Json& out) {
  if (text == nullptr || *text == '\0') {
    out = Json::object();
    return true;
  }
  out = Json::parse(text, nullptr, false);
  return out.is_object();
}

std::string text_of(const Json& options, const char* key) {
  const auto found = options.find(key);
  return found != options.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

bool flag_of(const Json& options, const char* key, bool fallback) {
  const auto found = options.find(key);
  return found != options.end() && found->is_boolean() ? found->get<bool>() : fallback;
}

std::size_t count_of(const Json& options, const char* key, std::size_t fallback) {
  const auto found = options.find(key);
  return found != options.end() && found->is_number_unsigned() ? found->get<std::size_t>() : fallback;
}

std::filesystem::path path_of(const Json& options, const char* key) {
  const auto text = text_of(options, key);
  return text.empty() ? std::filesystem::path{} : utf8_path(text);
}

std::vector<std::filesystem::path> paths_of(const Json& options, const char* key) {
  std::vector<std::filesystem::path> out;
  const auto found = options.find(key);
  if (found == options.end() || !found->is_array()) return out;
  for (const auto& item : *found) {
    if (item.is_string()) out.push_back(utf8_path(item.get<std::string>()));
  }
  return out;
}

Json member_of(const Json& options, const char* key) {
  const auto found = options.find(key);
  return found == options.end() ? Json{} : *found;
}

radicle_status emit(const Json& document, uint8_t** out_json, size_t* out_size) {
  return copy_out_bytes(std::string_view(document.dump()), out_json, out_size);
}

radicle_status emit_message(const std::string& message, uint8_t** out_json, size_t* out_size) {
  return emit(Json{{"message", message}}, out_json, out_size);
}

radicle_status emit_result(const Json& result, std::uint8_t** out_json, std::size_t* out_size) {
  return emit(result, out_json, out_size);
}

radicle_status emit_result(const std::string& result, std::uint8_t** out_json, std::size_t* out_size) {
  return emit_message(result, out_json, out_size);
}

// Invariant: the reply buffer exists before the change it acknowledges, so handing it over cannot fail.
struct Reply {
  std::unique_ptr<std::uint8_t, void (*)(void*)> bytes{nullptr, &std::free};
  std::size_t size{0};
  radicle_status status{RADICLE_STATUS_OK};

  fo4::previs::PatchAcknowledge acknowledge() {
    return [this](const Json& document) {
      std::uint8_t* out = nullptr;
      status = emit(document, &out, &size);
      bytes.reset(out);
      return status == RADICLE_STATUS_OK;
    };
  }

  template <class Result>
  radicle_status finish(const Result& result, std::uint8_t** out_json, std::size_t* out_size) {
    if (status != RADICLE_STATUS_OK) return status;
    if (!result) return fail_patch(result.error());
    if (!bytes) return emit_result(*result, out_json, out_size);
    *out_json = bytes.release();
    *out_size = size;
    return RADICLE_STATUS_OK;
  }
};

struct Parsed {
  Json options;
  fo4::FormKey cell;
};

radicle_status begin(radicle_form_key cell, const char* options_json, uint8_t** out_json, size_t* out_size,
                     Parsed& parsed, bool needs_cell = true) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (!all_present(out_json, out_size)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  if (!parse_options(options_json, parsed.options)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "options_json is not a JSON object");
  if (needs_cell) {
    const auto key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
    parsed.cell = *key;
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_previs_generate(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                       const char* options_json, const radicle_previs_progress* progress,
                                       uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while generating previs", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin(cell, options_json, out_json, out_size, parsed); status != RADICLE_STATUS_OK) return status;
    if (!all_present(patch, env)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch and env are required");
    const auto& options = parsed.options;
    fo4::previs::GenerateOptions native;
    native.data_dir = path_of(options, "dataDir");
    native.output_root = path_of(options, "outputRoot");
    native.patch_dir = path_of(options, "patchDir");
    native.asset_roots = paths_of(options, "assetRoots");
    native.source_plugin = text_of(options, "sourcePlugin");
    native.shell = text_of(options, "shell");
    native.lod_targets = member_of(options, "lodTargets");
    native.apply = flag_of(options, "apply", true);
    native.copy_vanilla_tome = flag_of(options, "copyVanillaTome", false);
    native.patch_into_data = flag_of(options, "patchIntoData", native.output_root.empty());
    fo4::previs::PatchProgress control;
    if (progress != nullptr) {
      control.report = progress->report;
      control.user = progress->user;
      control.cancel = progress->cancel;
    }
    Reply reply;
    native.acknowledge = reply.acknowledge();
    const auto result = fo4::previs::generate_cell_previs(patch->value, env->value, parsed.cell, native, control);
    return reply.finish(result, out_json, out_size);
  });
}

radicle_status radicle_previs_stamp(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                    const char* options_json, uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while stamping previs", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin(cell, options_json, out_json, out_size, parsed); status != RADICLE_STATUS_OK) return status;
    if (!all_present(patch, env)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch and env are required");
    const auto& options = parsed.options;
    const auto pcmb = count_of(options, "pcmb", 0x10000);
    const auto visi = count_of(options, "visi", 0x10000);
    if (pcmb > 0xFFFF || visi > 0xFFFF) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "pcmb and visi are required, 0..65535");
    fo4::previs::StampOptions native;
    native.pcmb = static_cast<std::uint16_t>(pcmb);
    native.visi = static_cast<std::uint16_t>(visi);
    if (const auto xcri = member_of(options, "xcri"); xcri.is_object()) native.xcri = xcri;
    native.source_plugin = text_of(options, "sourcePlugin");
    native.apply = flag_of(options, "apply", true);
    Reply reply;
    native.acknowledge = reply.acknowledge();
    const auto result = fo4::previs::stamp_cell_previs_patch(patch->value, env->value, parsed.cell, native);
    return reply.finish(result, out_json, out_size);
  });
}

radicle_status radicle_previs_disable(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                      const char* options_json, uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while disabling previs", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin(cell, options_json, out_json, out_size, parsed); status != RADICLE_STATUS_OK) return status;
    if (!all_present(patch, env)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "patch and env are required");
    const auto& options = parsed.options;
    Reply reply;
    const auto result = fo4::previs::disable_cell_previs_patch(patch->value, env->value, parsed.cell,
                                                               text_of(options, "sourcePlugin"),
                                                               flag_of(options, "apply", true), reply.acknowledge());
    return reply.finish(result, out_json, out_size);
  });
}

radicle_status radicle_previs_build_cdx(const radicle_env* env, const char* plugin_name, const radicle_form_key* cells,
                                        size_t cell_count, const char* options_json, uint8_t** out_cdx,
                                        size_t* out_cdx_size, uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while building a CDX", [&]() -> radicle_status {
    if (out_cdx != nullptr)
      *out_cdx = nullptr;
    if (out_cdx_size != nullptr)
      *out_cdx_size = 0;
    Parsed parsed;
    if (auto status = begin({}, options_json, out_json, out_size, parsed, false); status != RADICLE_STATUS_OK)
      return status;
    if (!all_present(env, plugin_name, out_cdx, out_cdx_size) || (cell_count != 0 && cells == nullptr)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin_name, cells, out_cdx and out_cdx_size are required");
    }
    std::vector<fo4::FormKey> keys;
    for (std::size_t index = 0; index < cell_count; ++index) {
      const auto key = to_form_key(cells[index]);
      if (!key)
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
      keys.push_back(*key);
    }
    const auto& options = parsed.options;
    const fo4::previs::BuildCdxOptions native{path_of(options, "dataDir"), path_of(options, "patchDir"),
                                              flag_of(options, "apply", true)};
    const auto built = fo4::previs::build_patch_cdx(env->value, plugin_name, keys, native);
    if (!built)
      return fail_patch(built.error());
    if (auto status = copy_out_bytes(std::span<const std::byte>(built->bytes), out_cdx, out_cdx_size);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    const auto status = emit(built->report, out_json, out_size);
    if (status != RADICLE_STATUS_OK) {
      std::free(*out_cdx);
      *out_cdx = nullptr;
      *out_cdx_size = 0;
    }
    return status;
  });
}

radicle_status radicle_previs_plan_json(const radicle_env* env, radicle_form_key cell, const char* options_json,
                                        uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while planning previs", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin(cell, options_json, out_json, out_size, parsed); status != RADICLE_STATUS_OK) return status;
    if (env == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env is required");
    const auto& options = parsed.options;
    fo4::previs::PlanOptions native;
    native.plugin = text_of(options, "plugin");
    native.min_instances = count_of(options, "minInstances", 2);
    native.lod_targets = member_of(options, "lodTargets");
    native.group_limit = count_of(options, "groupLimit", 0);
    native.include_instances = flag_of(options, "includeInstances", true);
    const auto result = fo4::previs::precombine_plan_json(env->value, parsed.cell, native);
    if (!result) return fail_patch(result.error());
    return emit(*result, out_json, out_size);
  });
}

radicle_status radicle_previs_bake_oc(const char* options_json, uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while baking an _OC.NIF", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin({}, options_json, out_json, out_size, parsed, false); status != RADICLE_STATUS_OK) return status;
    const auto& options = parsed.options;
    fo4::previs::BakeOptions native;
    native.source = path_of(options, "source");
    native.output = path_of(options, "output");
    native.placements = member_of(options, "placements");
    native.group_index = count_of(options, "groupIndex", 0);
    native.shell = path_of(options, "shell");
    Reply reply;
    native.acknowledge = reply.acknowledge();
    const auto result = fo4::previs::bake_oc_patch(native);
    return reply.finish(result, out_json, out_size);
  });
}

radicle_status radicle_previs_write_container(const char* options_json, uint8_t** out_json, size_t* out_size) {
  return guard_io_exceptions("unknown exception while writing a previs container", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin({}, options_json, out_json, out_size, parsed, false); status != RADICLE_STATUS_OK) return status;
    const auto& options = parsed.options;
    Reply reply;
    const auto result = fo4::previs::write_previs_container(text_of(options, "kind"), path_of(options, "source"),
                                                            path_of(options, "output"), reply.acknowledge());
    return reply.finish(result, out_json, out_size);
  });
}

radicle_status radicle_previs_resolve_oc_template(radicle_form_key cell, const char* options_json, uint8_t** out_json,
                                                  size_t* out_size) {
  return guard_io_exceptions("unknown exception while resolving an _OC template", [&]() -> radicle_status {
    Parsed parsed;
    if (auto status = begin(cell, options_json, out_json, out_size, parsed); status != RADICLE_STATUS_OK) return status;
    const auto& options = parsed.options;
    const auto data_dir = path_of(options, "dataDir");
    if (data_dir.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "dataDir is required");
    auto roots = paths_of(options, "roots");
    if (roots.empty()) roots.push_back(data_dir);
    const auto result = fo4::previs::resolve_oc_template(roots, data_dir, parsed.cell, text_of(options, "sourcePlugin"),
                                                         text_of(options, "patchPlugin"));
    return emit(result, out_json, out_size);
  });
}

radicle_status radicle_previs_impact_json(const radicle_env* env, const char* plugin_name, int32_t has_cell,
                                          radicle_form_key cell, size_t row_limit, uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (!all_present(env, plugin_name, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin_name, out_json and out_size are required");
  }
  return guard_io_exceptions("unknown exception while checking previs impact", [&]() -> radicle_status {
    std::optional<fo4::FormKey> only;
    if (has_cell != 0) {
      only = to_form_key(cell);
      if (!only) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid CELL key is required");
    }
    const auto index = env->value.find_plugin(plugin_name);
    if (!index) {
      const auto text = std::string("PluginNotLoaded: Plugin is not in the load order: ") + plugin_name;
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    const auto limit = row_limit == 0 ? std::size_t{500} : std::min<std::size_t>(row_limit, 5000);
    const auto impact = fo4::previs::previs_impact(env->value, *index, only);
    Json rows = Json::array();
    std::size_t loses = 0;
    std::size_t neighbours = 0;
    for (const auto& entry : impact) {
      const bool neighbour = entry.edited == 0;
      if (neighbour) ++neighbours;
      if (entry.certainty == fo4::previs::ImpactCertainty::loses) ++loses;
      if (rows.size() >= limit) continue;
      rows.push_back({{"cell", entry.cell.to_string()},
                      {"certainty", std::string(fo4::previs::to_string(entry.certainty))},
                      {"edited", entry.edited},
                      {"neighbour", neighbour},
                      {"reasons", entry.reasons}});
    }
    return emit(Json{{"cell", only ? Json(only->to_string()) : Json(nullptr)},
                     {"summary",
                      {{"cells", impact.size()}, {"loses", loses}, {"may", impact.size() - loses}, {"neighbours", neighbours}}},
                     {"cells", std::move(rows)},
                     {"truncated", impact.size() > limit}},
                out_json, out_size);
  });
}

}  // extern "C"
