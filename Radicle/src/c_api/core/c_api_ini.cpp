#include "fo4/c_api_loadorder.h"

#include "c_api_internal.hpp"
#include "fo4/core/ini.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

struct radicle_ini {
  fo4::core::IniDocument value;
};

namespace {

using namespace radicle_c_detail;

}  // namespace

extern "C" {

radicle_status radicle_ini_create(radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out is required");
  }
  return guard_exceptions("unknown exception while creating an INI document", [&] {
    auto handle = std::make_unique<radicle_ini>();
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_parse_text(const char* text, size_t size, radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((text == nullptr && size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text (unless size is 0) and out are required");
  }
  return guard_exceptions("unknown exception while parsing INI text", [&] {
    auto handle = std::make_unique<radicle_ini>();
    if (size > 0) {
      handle->value.parse_and_merge(std::string_view(text, size));
    }
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_merge_text(radicle_ini* ini, const char* text, size_t size) {
  clear_error();
  if (ini == nullptr || (text == nullptr && size != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and text (unless size is 0) are required");
  }
  return guard_exceptions("unknown exception while merging INI text", [&] {
    if (size > 0) {
      ini->value.parse_and_merge(std::string_view(text, size));
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_load_file(radicle_ini* ini, const char* path) {
  clear_error();
  if (ini == nullptr || path == nullptr || *path == '\0') {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and non-empty path are required");
  }
  return guard_io_exceptions("unknown exception while loading an INI file", [&] {
    std::string error;
    if (!ini->value.load_file(utf8_path(path), error)) {
      return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_load_fo4_cascade(const char* config_dir, radicle_ini** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if (config_dir == nullptr || *config_dir == '\0' || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-empty config_dir and out are required");
  }
  return guard_io_exceptions("unknown exception while loading Fallout 4 INI cascade", [&] {
    auto handle = std::make_unique<radicle_ini>();
    std::string error;
    if (!handle->value.load_fo4_cascade(utf8_path(config_dir), error)) {
      return fail(RADICLE_STATUS_IO_ERROR, error.c_str());
    }
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_string(const radicle_ini* ini,
                                      const char* section,
                                      const char* key,
                                      const char** out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = nullptr;
  if (ini == nullptr || section == nullptr || key == nullptr || out_value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  }
  return guard_exceptions("unknown exception while reading INI string", [&] {
    const auto found = ini->value.get_string(section, key);
    if (!found.has_value()) {
      return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    }
    *out_value = found->data();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_int(const radicle_ini* ini,
                                   const char* section,
                                   const char* key,
                                   int64_t* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0;
  if (ini == nullptr || section == nullptr || key == nullptr || out_value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  }
  return guard_exceptions("unknown exception while reading INI integer", [&] {
    if (!ini->value.has(section, key)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    }
    const auto parsed = ini->value.get_int(section, key);
    if (!parsed.has_value()) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid integer");
    }
    *out_value = *parsed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_float(const radicle_ini* ini,
                                     const char* section,
                                     const char* key,
                                     double* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0.0;
  if (ini == nullptr || section == nullptr || key == nullptr || out_value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  }
  return guard_exceptions("unknown exception while reading INI float", [&] {
    if (!ini->value.has(section, key)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    }
    const auto parsed = ini->value.get_float(section, key);
    if (!parsed.has_value()) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid floating-point number");
    }
    *out_value = *parsed;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_get_bool(const radicle_ini* ini,
                                    const char* section,
                                    const char* key,
                                    int32_t* out_value) {
  clear_error();
  if (out_value != nullptr) *out_value = 0;
  if (ini == nullptr || section == nullptr || key == nullptr || out_value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini, section, key, and out_value are required");
  }
  return guard_exceptions("unknown exception while reading INI boolean", [&] {
    if (!ini->value.has(section, key)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "INI key not found");
    }
    const auto parsed = ini->value.get_bool(section, key);
    if (!parsed.has_value()) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "INI value is not a valid boolean");
    }
    *out_value = *parsed ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ini_section_count(const radicle_ini* ini, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (ini == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and out_count are required");
  }
  *out_count = ini->value.section_count();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_ini_entry_count(const radicle_ini* ini, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (ini == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ini and out_count are required");
  }
  *out_count = ini->value.entry_count();
  return RADICLE_STATUS_OK;
}

void radicle_ini_free(radicle_ini* ini) {
  clear_error();
  delete ini;
}

}
