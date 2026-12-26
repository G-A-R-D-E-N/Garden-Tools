#include "fo4/c_api_papyrus_source.h"

#include "../core/c_api_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/papyrus/papyrus_log.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace {

using namespace radicle_c_detail;

constexpr std::size_t k_max_hits = 2000;
constexpr std::size_t k_max_text = 256;

}  // namespace

extern "C" {

radicle_status radicle_papyrus_find_text(const char* const* roots, size_t root_count, const char* text, size_t limit,
                                         const int32_t* cancel, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (text == nullptr || out_bytes == nullptr || out_size == nullptr || (roots == nullptr && root_count != 0))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text, out_bytes and out_size are required");
  return guard_exceptions("unknown exception while searching Papyrus sources", [&]() -> radicle_status {
    const std::string needle(text);
    const auto characters = std::count_if(needle.begin(), needle.end(),
                                          [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0u) != 0x80u; });
    if (needle.empty() || characters > static_cast<std::ptrdiff_t>(k_max_text))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text to find must be 1 to 256 characters");
    std::vector<std::filesystem::path> directories;
    for (size_t index = 0; index < root_count; ++index) {
      if (roots[index] == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "roots must not contain NULL");
      std::error_code error;
      const auto root = utf8_path(roots[index]);
      if (!root.empty() && std::filesystem::is_directory(root, error)) directories.push_back(root);
    }
    const auto count = limit == 0 ? k_max_hits : std::min(limit, k_max_hits);
    const auto found = fo4::papyrus::search_papyrus_sources(directories, needle, count, [cancel] {
      return cancel != nullptr && std::atomic_ref<const std::int32_t>(*cancel).load(std::memory_order_relaxed) != 0;
    });
    nlohmann::json hits = nlohmann::json::array();
    for (const auto& hit : found.hits) {
      hits.push_back({{"Path", fo4::io::utf8(hit.path)}, {"Script", hit.script}, {"Line", hit.line}, {"Text", hit.text}});
    }
    const nlohmann::json document = {{"Hits", std::move(hits)},
                                     {"Truncated", found.truncated},
                                     {"Cancelled", found.cancelled},
                                     {"Scanned", found.files_scanned}};
    return copy_out_bytes(document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), out_bytes,
                          out_size);
  });
}

}  // extern "C"
