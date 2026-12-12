#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/core/signature.hpp"

#include <cstddef>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::patch {

class ListMergeError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct ListMergeCounts {
  std::size_t merged{0};
  std::size_t unchanged{0};
  std::size_t faulty{0};
  std::size_t failed{0};
};

struct ListMergeReport {
  ListMergeCounts counts;
  std::map<std::string, std::size_t> merged_by_signature;
  std::vector<std::string> problems;
};

struct ListMergeResult : ListMergeReport {
  Plugin patch;
};

std::span<const Signature> list_merge_signatures();

// Invariant: the plugins of `env` are the merge input; `patch` must not be one of them.
ListMergeReport merge_lists_into(const env::Environment& env,
                                 std::span<const Signature> signatures,
                                 Plugin& patch);

ListMergeResult build_list_merge_patch(const env::Environment& env,
                                       Signature signature,
                                       std::string_view patch_name);

}  // namespace fo4::patch
