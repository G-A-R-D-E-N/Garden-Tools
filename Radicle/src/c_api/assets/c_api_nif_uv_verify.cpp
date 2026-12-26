#include "fo4/c_api_nif.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shader.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;
namespace nif = fo4::nif;

constexpr CopyMessages k_copy{"the NIF, the output pointers and the UVs are required", "failed to allocate the NIF output"};

}

extern "C" {

radicle_status radicle_nif_shape_uv_write(const radicle_nif* nif_handle,
                                          uint32_t block,
                                          int32_t channel,
                                          const float* uvs,
                                          size_t vertex_count,
                                          uint8_t** out_bytes,
                                          size_t* out_size) {
  clear_error();
  if (out_bytes) *out_bytes = nullptr;
  if (out_size) *out_size = 0;
  if (!nif_handle || !uvs || !out_bytes || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, k_copy.args);
  if (channel != 0 && channel != 2) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "channel must be 0 or 2");
  return guard_exceptions("unknown exception while writing NIF UVs", [&] {
    nif::Edit edit;
    edit.id = block;
    edit.key = channel == 0 ? "uvs" : "uvs2";
    edit.value = std::vector<float>(uvs, uvs + vertex_count * 2);
    return copy_out_bytes(nif::apply_edits(nif_handle->file, std::span<const nif::Edit>(&edit, 1)), out_bytes, out_size,
                          k_copy);
  });
}

radicle_status radicle_nif_verify_file_checks(const char* path,
                                              char*** out_names,
                                              char*** out_failures,
                                              uint8_t** out_fixable,
                                              size_t* out_count) {
  clear_error();
  if (out_names) *out_names = nullptr;
  if (out_failures) *out_failures = nullptr;
  if (out_fixable) *out_fixable = nullptr;
  if (out_count) *out_count = 0;
  if (!path || !*path || !out_names || !out_failures || !out_fixable || !out_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and every output are required");
  }
  return guard_io_exceptions("radicle_nif_verify_file_checks failed", [&]() -> radicle_status {
    const auto file = utf8_path(path);
    const auto report = nif::verify_nif_bytes(fo4::io::read_binary_file(file), file.parent_path());
    std::vector<std::string> names;
    std::vector<std::string> failures;
    std::vector<std::uint8_t> fixable;
    for (const auto& check : report.checks) {
      names.push_back(check.name);
      failures.push_back(check.failure);
      fixable.push_back(check.fixable ? 1 : 0);
    }
    std::size_t count = 0;
    auto status = copy_strings(names, out_names, &count);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_strings(failures, out_failures, &count);
    if (status != RADICLE_STATUS_OK) {
      free_string_array_keep_error(*out_names, names.size());
      *out_names = nullptr;
      return status;
    }
    status = copy_out(fixable, out_fixable, &count, k_copy);
    if (status != RADICLE_STATUS_OK) {
      free_string_array_keep_error(*out_names, names.size());
      free_string_array_keep_error(*out_failures, failures.size());
      *out_names = nullptr;
      *out_failures = nullptr;
      return status;
    }
    *out_count = report.checks.size();
    return RADICLE_STATUS_OK;
  });
}

}
