#include "fo4/c_api_conflict.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/environment/asset_catalog.hpp"

#include <string>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::string text_or_empty(const char* text) { return text == nullptr ? std::string{} : std::string(text); }

template <class Fn>
radicle_status asset_call(const radicle_env* env, const radicle_strings* strings, uint8_t** out_bytes,
                          size_t* out_size, Fn&& fn) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(env, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_bytes and out_size are required");
  if (strings != nullptr && !strings_belong_to(strings, env))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "strings do not belong to this environment");
  return guarded("unknown exception while browsing assets", [&]() -> radicle_status {
    fo4::LocalizedNameResolver resolve_name;
    if (strings != nullptr) {
      resolve_name = [strings](std::size_t plugin_index, std::uint32_t string_id) {
        return strings_display_name(strings, plugin_index, string_id);
      };
    }
    std::string json;
    try {
      json = fn(fo4::env::build_asset_catalog(env->value, resolve_name));
    } catch (const fo4::env::EnvironmentError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    }
    return copy_out_bytes(json, out_bytes, out_size);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_env_browse_asset_categories(const radicle_env* env, const char* plugin, uint8_t** out_bytes,
                                                   size_t* out_size) {
  return asset_call(env, nullptr, out_bytes, out_size, [&](const fo4::env::AssetCatalog& catalog) {
    return fo4::env::asset_categories_json(catalog, text_or_empty(plugin));
  });
}

radicle_status radicle_env_browse_asset_folder(const radicle_env* env, const char* path, const char* group,
                                               size_t depth, uint8_t** out_bytes, size_t* out_size) {
  return asset_call(env, nullptr, out_bytes, out_size, [&](const fo4::env::AssetCatalog& catalog) {
    return fo4::env::asset_folder_json(catalog, text_or_empty(path), text_or_empty(group), depth);
  });
}

radicle_status radicle_env_search_assets(const radicle_env* env, const radicle_strings* strings, const char* text,
                                         const char* group, const char* folder, const char* plugin, const char* match,
                                         const char* field, int32_t has_model, const char* sort, size_t limit,
                                         size_t offset, uint8_t** out_bytes, size_t* out_size) {
  return asset_call(env, strings, out_bytes, out_size, [&](const fo4::env::AssetCatalog& catalog) {
    fo4::env::AssetSearchOptions options;
    options.text = text_or_empty(text);
    options.group = text_or_empty(group);
    options.folder = text_or_empty(folder);
    options.plugin = text_or_empty(plugin);
    options.match = text_or_empty(match);
    options.field = text_or_empty(field);
    if (has_model >= 0) options.has_model = has_model != 0;
    options.sort = text_or_empty(sort);
    options.limit = limit;
    options.offset = offset;
    return fo4::env::asset_search_json(catalog, options);
  });
}

}  // extern "C"
