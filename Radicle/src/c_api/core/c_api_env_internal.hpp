#pragma once

#include "c_api_internal.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_cell.h"
#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <unordered_map>

struct radicle_assets {
  fo4::archive::AssetResolver value;
};

namespace fo4::env {
class StringTables;
}

namespace fo4::core {
class ExeSettings;
}

struct radicle_env {
  fo4::env::Environment value;
  std::vector<std::string> paths;
  std::vector<std::filesystem::path> data_dirs;
  mutable std::mutex text_mutex;
  mutable std::unordered_map<const char*, std::string> text;
  mutable std::once_flag graph_once;
  mutable std::optional<fo4::ConflictGraph> graph;
  mutable std::once_flag exe_settings_once;
  mutable std::shared_ptr<const fo4::core::ExeSettings> exe_settings;
  mutable std::mutex record_index_mutex;
  mutable std::unordered_map<std::size_t, std::unique_ptr<const fo4::RecordIndex>> record_indexes;

  mutable std::mutex copy_strings_mutex;
  mutable std::shared_ptr<const fo4::CopyStringTables> copy_strings;

  std::shared_ptr<const fo4::CopyStringTables> provided_copy_strings() const {
    const std::lock_guard lock(copy_strings_mutex);
    return copy_strings;
  }

  // Constraint: call right after value is loaded, so relative plugin paths resolve against the load-time directory.
  void record_paths() {
    for (const auto& info : value.plugins()) {
      const auto utf8 = info.path.u8string();
      paths.emplace_back(utf8.begin(), utf8.end());
      std::error_code ec;
      data_dirs.push_back(std::filesystem::absolute(info.path, ec).parent_path());
    }
  }

  // Constraint: by-key decoders must go through this; searching the plugin walks every record per lookup.
  const fo4::RecordIndex& record_index(std::size_t plugin) const {
    const std::lock_guard lock(record_index_mutex);
    auto& slot = record_indexes[plugin];
    if (!slot)
      slot = std::make_unique<fo4::RecordIndex>(value.plugin(plugin));
    return *slot;
  }
};

namespace radicle_c_env_detail {

using namespace radicle_c_detail;

template <class Read, class Release = decltype(&std::free)>
radicle_status with_archive_bytes(const radicle_ba2* archive, std::size_t index, Read read,
                                  Release release = std::free) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  const auto status = radicle_ba2_extract(archive, index, &bytes, &size);
  const std::unique_ptr<std::uint8_t, Release> buffer(bytes, release);
  return read(status, buffer.get(), size);
}

bool strings_belong_to(const radicle_strings* strings, const radicle_env* env) noexcept;
std::optional<std::string> strings_display_name(const radicle_strings* strings, std::size_t plugin_index, std::uint32_t string_id);

inline const char* stored_text(const radicle_env& env, std::string_view stored) {
  if (std::all_of(stored.begin(), stored.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x80; })) {
    return stored.data();
  }
  const std::lock_guard lock(env.text_mutex);
  auto [it, inserted] = env.text.try_emplace(stored.data());
  if (inserted) it->second = fo4::text::windows1252_to_utf8(stored);
  return it->second.c_str();
}

inline const char* stored_text(const radicle_env& env, const std::optional<std::string_view>& stored) {
  return stored ? stored_text(env, *stored) : nullptr;
}

inline const fo4::env::RecordRef* to_ref(const radicle_record* record) {
  return reinterpret_cast<const fo4::env::RecordRef*>(record);
}

inline const radicle_record* to_handle(const fo4::env::RecordRef* ref) {
  return reinterpret_cast<const radicle_record*>(ref);
}

inline bool belongs_to_env(const radicle_env* env, const fo4::env::RecordRef* ref) {
  const auto versions = env->value.versions(ref->record->form_key);
  return std::any_of(versions.begin(), versions.end(),
                     [&](const auto& candidate) { return &candidate == ref; });
}

inline std::optional<fo4::FormKey> to_form_key(radicle_form_key key) {
  if (key.plugin == nullptr || *key.plugin == '\0' || key.local_id > fo4::k_full_local_mask) {
    return std::nullopt;
  }
  auto owner = fo4::PluginKey::from_filename(key.plugin);
  if (owner.empty()) return std::nullopt;
  return fo4::FormKey{std::move(owner), fo4::LocalFormId{key.local_id}};
}

inline std::optional<fo4::Signature> to_signature(const char* text) {
  if (text == nullptr || std::strlen(text) != 4) return std::nullopt;
  return fo4::Signature::from_string(text);
}

inline radicle_status copy_records(const std::vector<const fo4::env::RecordRef*>& refs,
                            const radicle_record*** out_records,
                            size_t* out_count) {
  *out_records = nullptr;
  *out_count = 0;
  if (refs.empty()) return RADICLE_STATUS_OK;
  auto** array = static_cast<const radicle_record**>(
      std::malloc(refs.size() * sizeof(const radicle_record*)));
  if (array == nullptr) {
    return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate record array");
  }
  for (size_t i = 0; i < refs.size(); ++i) array[i] = to_handle(refs[i]);
  *out_records = array;
  *out_count = refs.size();
  return RADICLE_STATUS_OK;
}

template <class Fn>
radicle_status guarded(const char* what, Fn&& fn) {
  try {
    return fn();
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::env::EnvironmentError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::archive::Ba2Error& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::archive::AssetPathError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::CopyLocalizationTablesMissing& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::CopyLocalizationError& error) {
    return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, what);
  }
}

template <class Fn>
struct FirstArg;

template <class Ret, class Class, class Arg, class... Rest>
struct FirstArg<Ret (Class::*)(Arg, Rest...) const> {
  using type = std::decay_t<Arg>;
};

template <class Ret, class Class, class Arg, class... Rest>
struct FirstArg<Ret (Class::*)(Arg, Rest...)> {
  using type = std::decay_t<Arg>;
};

template <class Fn>
using FirstArgT = typename FirstArg<decltype(&std::decay_t<Fn>::operator())>::type;

inline radicle_status check_env_record(const radicle_env* env,
                                       const radicle_record* record,
                                       const void* out,
                                       const char* missing_msg = "env, record and an output are required") {
  if (env == nullptr || record == nullptr || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, missing_msg);
  }
  if (!belongs_to_env(env, to_ref(record))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  }
  return RADICLE_STATUS_OK;
}

// Invariant: preserves *out on check_env_record / decode failure (sentinel-tested across C API suites);
// exports whose contract zeroes *out up front clear it before calling guarded.
template <class Out, class Fn>
radicle_status guarded(const radicle_env* env,
                       const radicle_record* record,
                       Out* out,
                       const char* what,
                       Fn&& fn,
                       const char* missing_msg = "env, record and an output are required") {
  clear_error();
  const auto status = check_env_record(env, record, out, missing_msg);
  if (status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded(what, [&]() -> radicle_status {
    Out local{};
    if constexpr (std::is_void_v<std::invoke_result_t<Fn, Out&>>) {
      fn(local);
      *out = local;
      return RADICLE_STATUS_OK;
    } else {
      const auto rc = fn(local);
      if (rc == RADICLE_STATUS_OK) {
        *out = local;
      }
      return rc;
    }
  });
}

template <class Out, class Fn>
  requires (!std::is_same_v<FirstArgT<Fn>, Out*>)
radicle_status guarded(const radicle_env* env,
                       const radicle_record* record,
                       Out** out,
                       const char* what,
                       Fn&& fn,
                       const char* missing_msg = "env, record and an output are required") {
  clear_error();
  if (out != nullptr && (env == nullptr || record == nullptr)) {
    *out = nullptr;
  }
  const auto status = check_env_record(env, record, out, missing_msg);
  if (status != RADICLE_STATUS_OK) {
    return status;
  }
  *out = nullptr;
  using Holder = FirstArgT<Fn>;
  return guarded(what, [&]() -> radicle_status {
    auto holder = std::make_unique<Holder>();
    if constexpr (std::is_void_v<std::invoke_result_t<Fn, Holder&>>) {
      fn(*holder);
    } else {
      const auto rc = fn(*holder);
      if (rc != RADICLE_STATUS_OK) {
        return rc;
      }
    }
    return finish_holder(std::move(holder), out);
  });
}

template <class Out, class Fn>
radicle_status guarded(const radicle_env* env,
                       Out* out,
                       const char* what,
                       Fn&& fn,
                       const char* missing_msg = "env and output are required") {
  clear_error();
  if (out != nullptr) {
    *out = {};
  }
  if (!all_present(env, out)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, missing_msg);
  }
  return guarded(what, [&]() -> radicle_status {
    if constexpr (std::is_void_v<std::invoke_result_t<Fn, Out&>>) {
      fn(*out);
      return RADICLE_STATUS_OK;
    } else {
      return fn(*out);
    }
  });
}

inline const fo4::ConflictGraph& reference_graph(const radicle_env& env) {
  std::call_once(env.graph_once, [&] {
    std::vector<const fo4::Plugin*> plugins;
    for (size_t i = 0; i < env.value.plugins().size(); ++i) plugins.push_back(&env.value.plugin(i));
    env.graph = fo4::ConflictGraph::build(plugins);
  });
  return *env.graph;
}

inline radicle_form_key to_c_key(const radicle_env& env, const std::optional<fo4::FormKey>& key) {
  if (!key || key->owner().empty()) return {nullptr, 0};
  const auto* owner = env.value.stable_owner(*key);
  // Plugin names are interned for the process, so an unloaded owner's name outlives the reply too.
  const auto name = owner != nullptr ? owner->filename() : key->owner().filename();
  return {name.data(), key->local().value()};
}

inline bool convert_text(const char* utf8, std::optional<std::string>& out) {
  if (utf8 == nullptr) return true;
  auto converted = fo4::text::utf8_to_windows1252(utf8);
  if (!converted) return false;
  out = std::move(*converted);
  return true;
}

template <class Row>
bool to_ctda(const Row& row, fo4::CtdaCondition& out) {
  out.flags_byte = row.flags_byte;
  out.comparison_raw = row.comparison_raw;
  out.function = row.function;
  out.unknown2 = row.unknown2;
  out.param1 = row.param1;
  out.param2 = row.param2;
  out.run_on = row.run_on;
  out.reference = row.reference;
  out.unknown3 = row.unknown3;
  return convert_text(row.parameter1_string, out.parameter1_string) &&
         convert_text(row.parameter2_string, out.parameter2_string);
}

radicle_status load_strings(const radicle_env* env,
                            const char* strings_dir,
                            const char* language,
                            const fo4::archive::AssetResolver* assets,
                            radicle_strings** out_strings);

inline radicle_byte_color to_c_color(const fo4::env::ByteColor& color) {
  return {color.red, color.green, color.blue};
}

template <class Flag, class T>
void set_optional(const std::optional<T>& value, Flag& has, T& out) {
  has = value ? static_cast<Flag>(1) : static_cast<Flag>(0);
  if (value) out = *value;
}

inline radicle_cell_lighting to_c_lighting(const fo4::env::CellLighting& in) {
  radicle_cell_lighting out{};
  out.ambient = to_c_color(in.ambient);
  out.directional = to_c_color(in.directional);
  out.fog_near_color = to_c_color(in.fog_near_color);
  out.fog_near = in.fog_near;
  out.fog_far = in.fog_far;
  out.directional_rotation_xy = in.directional_rotation_xy;
  out.directional_rotation_z = in.directional_rotation_z;
  out.directional_fade = in.directional_fade;
  out.fog_clip_distance = in.fog_clip_distance;
  out.fog_power = in.fog_power;
  if (in.fog_far_color) {
    out.has_fog_far_color = 1;
    out.fog_far_color = to_c_color(*in.fog_far_color);
  }
  set_optional(in.fog_max, out.has_fog_max, out.fog_max);
  if (in.light_fade_begin && in.light_fade_end) {
    out.has_light_fade = 1;
    out.light_fade_begin = *in.light_fade_begin;
    out.light_fade_end = *in.light_fade_end;
  }
  set_optional(in.inherits, out.has_inherits, out.inherits);
  return out;
}

inline radicle_cell_lighting_tail to_c_lighting_tail(const fo4::env::CellLighting& in) {
  radicle_cell_lighting_tail out{};
  if (in.near_height_mid && in.near_height_range) {
    out.has_near_height = 1;
    out.near_height_mid = *in.near_height_mid;
    out.near_height_range = *in.near_height_range;
  }
  if (in.fog_color_high_near && in.fog_color_high_far) {
    out.has_high_fog_colors = 1;
    out.fog_color_high_near = to_c_color(*in.fog_color_high_near);
    out.fog_color_high_far = to_c_color(*in.fog_color_high_far);
  }
  set_optional(in.high_density_scale, out.has_high_density_scale, out.high_density_scale);
  if (in.fog_near_scale) {
    out.has_fog_scales = 1;
    out.fog_near_scale = *in.fog_near_scale;
    if (in.fog_far_scale) out.fog_far_scale = *in.fog_far_scale;
    if (in.fog_high_near_scale) out.fog_high_near_scale = *in.fog_high_near_scale;
    if (in.fog_high_far_scale) out.fog_high_far_scale = *in.fog_high_far_scale;
  }
  if (in.far_height_mid && in.far_height_range) {
    out.has_far_height = 1;
    out.far_height_mid = *in.far_height_mid;
    out.far_height_range = *in.far_height_range;
  }
  return out;
}

// Constraint: a null strings pointer must not count as a mismatch.
const fo4::env::StringTables* bound_string_tables(const radicle_strings* strings,
                                                  const radicle_env* env,
                                                  bool& mismatch);

}  // namespace radicle_c_env_detail
