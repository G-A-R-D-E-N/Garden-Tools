#include "fo4/c_api_nif.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/nif/nif.hpp"

#include <memory>
#include <vector>

namespace {

using namespace radicle_c_detail;

struct NifStringExtraDataHolder {
  radicle_nif_string_extra_data_list view{};
  std::vector<fo4::nif::StringExtraData> source;
  std::vector<radicle_nif_string_extra_data> entries;
};

}  // namespace

extern "C" {

radicle_status radicle_nif_string_extra_data_decode(
    const radicle_nif* nif,
    const radicle_nif_string_extra_data_list** out_list) {
  clear_error();
  if (out_list != nullptr) *out_list = nullptr;
  if (nif == nullptr || out_list == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_list are required");
  }
  return guard_exceptions("unknown exception while decoding NIF string extra data", [&] {
    auto holder = std::make_unique<NifStringExtraDataHolder>();
    holder->source = fo4::nif::read_string_extra_data(nif->file);
    for (const auto& entry : holder->source) {
      if (entry.name.find('\0') != std::string::npos || entry.value.find('\0') != std::string::npos) {
        return fail(RADICLE_STATUS_PARSE_ERROR, "NiStringExtraData text holds a zero byte, which the C result cannot carry");
      }
      holder->entries.push_back({entry.block, entry.owner_block, entry.name.c_str(), entry.value.c_str()});
    }
    holder->view.entries = holder->entries.data();
    holder->view.entry_count = holder->entries.size();
    holder->view.internal = holder.get();
    *out_list = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

void radicle_nif_string_extra_data_free(const radicle_nif_string_extra_data_list* list) {
  if (list == nullptr) return;
  delete static_cast<NifStringExtraDataHolder*>(list->internal);
}

radicle_status radicle_nif_read_bsx_flags(const radicle_nif* nif, uint32_t block, uint32_t* out_flags) {
  clear_error();
  if (out_flags != nullptr) *out_flags = 0;
  if (nif == nullptr || out_flags == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_flags are required");
  }
  if (block >= nif->file.blocks().size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block index is out of range");
  }
  if (nif->file.blocks()[block].type != "BSXFlags") {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block is not a BSXFlags");
  }
  return guard_exceptions("unknown exception while reading BSXFlags", [&] {
    *out_flags = fo4::nif::read_bsx_flags(nif->file, block);
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"
