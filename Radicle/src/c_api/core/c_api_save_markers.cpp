#include "fo4/c_api_save.h"

#include "c_api_env_internal.hpp"
#include "fo4/save/map_markers.hpp"
#include "fo4/save/save_file.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

struct radicle_save_markers {
  std::vector<fo4::save::SavedMapMarker> value;
};

namespace {

using namespace radicle_c_detail;
using radicle_c_env_detail::guarded;

radicle_save_map_marker to_c(const fo4::save::SavedMapMarker& marker) {
  radicle_save_map_marker out{};
  out.form_id = marker.form_id;
  out.flags = marker.flags;
  out.visible = marker.visible() ? 1 : 0;
  out.can_travel_to = marker.can_travel_to() ? 1 : 0;
  out.discovered = marker.discovered() ? 1 : 0;
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_save_markers_open(const uint8_t* fos_bytes, size_t fos_size, radicle_save_markers** out) {
  clear_error();
  if (out != nullptr) *out = nullptr;
  if ((fos_bytes == nullptr && fos_size != 0) || out == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "fos_bytes (unless fos_size is 0) and out are required");
  }
  return guarded("unknown exception while reading the save map markers", [&] {
    const auto bytes = std::span<const std::byte>(reinterpret_cast<const std::byte*>(fos_bytes), fos_size);
    fo4::save::SaveFile save;
    std::string error;
    if (!fo4::save::parse_save_file_structure(bytes, save, error)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.c_str());
    }
    auto handle = std::make_unique<radicle_save_markers>();
    handle->value = fo4::save::read_saved_map_markers(bytes, save);
    *out = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_markers_count(const radicle_save_markers* markers, size_t* out_count) {
  clear_error();
  if (out_count != nullptr) *out_count = 0;
  if (markers == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers and out_count are required");
  }
  *out_count = markers->value.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_save_markers_at(const radicle_save_markers* markers, size_t index,
                                       radicle_save_map_marker* out_marker) {
  clear_error();
  if (out_marker != nullptr) *out_marker = {};
  if (markers == nullptr || out_marker == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers and out_marker are required");
  }
  return guarded("unknown exception while reading a save map marker", [&] {
    if (index >= markers->value.size()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "marker index is out of range");
    }
    *out_marker = to_c(markers->value[index]);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_save_markers_lookup(const radicle_save_markers* markers, uint32_t form_id,
                                           radicle_save_map_marker* out_marker, int32_t* out_found) {
  clear_error();
  if (out_marker != nullptr) *out_marker = {};
  if (out_found != nullptr) *out_found = 0;
  if (markers == nullptr || out_marker == nullptr || out_found == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "markers, out_marker and out_found are required");
  }
  return guarded("unknown exception while looking up a save map marker", [&] {
    for (const auto& marker : markers->value) {
      if (marker.form_id != form_id) continue;
      *out_marker = to_c(marker);
      *out_found = 1;
      break;
    }
    return RADICLE_STATUS_OK;
  });
}

void radicle_save_markers_free(radicle_save_markers* markers) {
  clear_error();
  delete markers;
}

}  // namespace
