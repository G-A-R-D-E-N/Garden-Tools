#pragma once

#include "fo4/c_api.h"
#include "fo4/core/error.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct radicle_plugin {
  std::shared_ptr<fo4::Plugin> owner;
  fo4::Plugin& value;
  fo4::localization::LocalizationTables tables{};
  bool tables_loaded{false};
  std::array<std::filesystem::path, 3> table_files{};
  std::string tables_language{};
  // Constraint: resolved at construction, so a later working-directory change cannot redirect a relative path.
  std::filesystem::path data_dir = folder_of(value.path);

  static std::filesystem::path folder_of(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::absolute(path, ec).parent_path();
  }

  explicit radicle_plugin(fo4::Plugin plugin)
      : owner(std::make_shared<fo4::Plugin>(std::move(plugin))), value(*owner) {}
  explicit radicle_plugin(std::shared_ptr<fo4::Plugin> plugin)
      : owner(std::move(plugin)), value(*owner) {}
  radicle_plugin(radicle_plugin&& other) noexcept
      : owner(std::move(other.owner)),
        value(*owner),
        tables(std::move(other.tables)),
        tables_loaded(other.tables_loaded),
        table_files(std::move(other.table_files)),
        tables_language(std::move(other.tables_language)),
        data_dir(std::move(other.data_dir)) {}
  radicle_plugin(const radicle_plugin&) = delete;
  radicle_plugin& operator=(const radicle_plugin&) = delete;
};

namespace radicle_c_detail {

// Invariant: a C caller's enum is read as int bytes until it is known to be listed; loading an unlisted value is
// undefined.
template <typename Enum> int enum_bits(const Enum& value) {
  static_assert(sizeof(Enum) == sizeof(int));
  int bits = 0;
  std::memcpy(&bits, &value, sizeof bits);
  return bits;
}

extern thread_local std::string g_last_error;

void clear_error();
radicle_status fail(radicle_status status, const char* message);
radicle_status fail_exception(radicle_status status, const std::exception& error);
inline radicle_status fail_exception(radicle_status status, const std::filesystem::filesystem_error& error) {
  try {
    const std::string_view what = error.what();
    const auto reason = error.code().message();
    const auto at = what.find(reason);
    std::string message(what.substr(0, at == std::string_view::npos ? 0 : at));
    message += reason;
    for (const auto* path : {&error.path1(), &error.path2()}) {
      if (!path->empty()) message += " [" + fo4::io::utf8(*path) + "]";
    }
    return fail(status, message.c_str());
  } catch (...) {
    return fail(status, "filesystem error");
  }
}
std::filesystem::path utf8_path(std::string_view value);
radicle_status copy_strings(const std::vector<std::string>& values, char*** out_strings, size_t* out_count);
// Constraint: frees without clearing the last error, so a cleanup after a failed call keeps its diagnostic.
inline void free_string_array_keep_error(char** strings, size_t count) noexcept {
  if (!strings) return;
  for (size_t i = 0; i < count; ++i) std::free(strings[i]);
  std::free(strings);
}

struct CopyMessages {
  const char* args;
  const char* alloc;
};

template <typename Body>
radicle_status guard_exceptions(const char* what, Body body) {
  try {
    return body();
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::parse_error& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::format_parse_error& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const fo4::CopyLocalizationTablesMissing& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::CopyLocalizationError& error) {
    return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, what);
  }
}

template <typename Body>
radicle_status guard_io_exceptions(const char* what, Body body) {
  return guard_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const fo4::io_error& error) {
      return fail_exception(RADICLE_STATUS_IO_ERROR, error);
    } catch (const std::filesystem::filesystem_error& error) {
      return fail_exception(RADICLE_STATUS_IO_ERROR, error);
    }
  });
}

template <typename Source, typename T>
radicle_status copy_out(const Source& values, T** out, size_t* out_count, const CopyMessages& messages) {
  static_assert(sizeof(T) == sizeof(typename Source::value_type));
  if (!out || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, messages.args);
  *out = nullptr;
  *out_count = 0;
  if (values.empty()) return RADICLE_STATUS_OK;
  auto* buffer = static_cast<T*>(std::malloc(values.size() * sizeof(T)));
  if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, messages.alloc);
  std::memcpy(buffer, values.data(), values.size() * sizeof(T));
  *out = buffer;
  *out_count = values.size();
  return RADICLE_STATUS_OK;
}

inline std::span<const std::byte> as_bytes(const uint8_t* data, size_t size) noexcept {
  if (!data || size == 0) return {};
  return std::as_bytes(std::span<const uint8_t>(data, size));
}

template <typename... Ptrs>
inline void zero_outs(Ptrs*... ptrs) noexcept {
  ((ptrs ? (*ptrs = {}, 0) : 0), ...);
}

template <typename... Args>
inline bool all_present(const Args*... args) noexcept {
  return ((args != nullptr) && ...);
}

inline radicle_status copy_out_bytes(
    std::span<const std::byte> bytes,
    uint8_t** out_bytes,
    size_t* out_size,
    const CopyMessages& messages = {"out_bytes and out_size are required",
                                    "failed to allocate bytes"}) {
  return copy_out(bytes, out_bytes, out_size, messages);
}

inline radicle_status copy_out_bytes(
    std::span<const uint8_t> bytes,
    uint8_t** out_bytes,
    size_t* out_size,
    const CopyMessages& messages = {"out_bytes and out_size are required",
                                    "failed to allocate bytes"}) {
  return copy_out(bytes, out_bytes, out_size, messages);
}

inline radicle_status copy_out_bytes(
    std::string_view bytes,
    uint8_t** out_bytes,
    size_t* out_size,
    const CopyMessages& messages = {"out_bytes and out_size are required",
                                    "failed to allocate bytes"}) {
  return copy_out(bytes, out_bytes, out_size, messages);
}

inline radicle_status copy_out_string(std::string_view value,
                                      char** out_text,
                                      const char* alloc_error = "failed to allocate string") {
  if (!out_text) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text is required");
  *out_text = nullptr;
  auto* buffer = static_cast<char*>(std::malloc(value.size() + 1));
  if (!buffer) return fail(RADICLE_STATUS_OUT_OF_MEMORY, alloc_error);
  if (!value.empty()) std::memcpy(buffer, value.data(), value.size());
  buffer[value.size()] = '\0';
  *out_text = buffer;
  return RADICLE_STATUS_OK;
}

template <typename T>
inline const T* data_or_null(const std::vector<T>& values) noexcept {
  return values.empty() ? nullptr : values.data();
}

template <typename T>
inline T* data_or_null(std::vector<T>& values) noexcept {
  return values.empty() ? nullptr : values.data();
}

template <typename Holder, typename View>
inline radicle_status finish_holder(std::unique_ptr<Holder> holder, View** out) noexcept {
  holder->view.internal = holder.get();
  *out = &holder.release()->view;
  return RADICLE_STATUS_OK;
}

template <typename Holder, typename View>
inline void free_holder(View* view) noexcept {
  if (view != nullptr) {
    delete static_cast<Holder*>(view->internal);
  }
}

template <typename Row>
inline const Row* checked_at(const std::vector<Row>& rows,
                             size_t index,
                             const char* what,
                             radicle_status& status) noexcept {
  if (index >= rows.size()) {
    constexpr const char k_suffix[] = " index is out of range";
    char buf[128];
    const size_t wlen = what ? std::strlen(what) : 0;
    constexpr size_t slen = sizeof(k_suffix) - 1;
    if (wlen + slen < sizeof(buf)) {
      if (wlen != 0) std::memcpy(buf, what, wlen);
      std::memcpy(buf + wlen, k_suffix, slen + 1);
      status = fail(RADICLE_STATUS_INVALID_ARGUMENT, buf);
    } else {
      status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "index is out of range");
    }
    return nullptr;
  }
  status = RADICLE_STATUS_OK;
  return &rows[index];
}

}  // namespace radicle_c_detail
