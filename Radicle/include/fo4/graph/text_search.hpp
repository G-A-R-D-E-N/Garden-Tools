#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/graph/record_search.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace fo4 {

struct TextSearchQuery {
  std::string text;
  std::size_t limit{1000};
};

struct TextSearchHit {
  FormKey key;
  Signature signature{};
  std::string editor_id;
  std::size_t plugin_index{0};
  std::string field;
  std::string excerpt;
};

struct TextSearchResult {
  std::vector<TextSearchHit> hits;
  bool truncated{false};
  bool cancelled{false};
  std::size_t records_scanned{0};
};

// Constraint: `cancelled` must be cheap and thread-safe; it is polled once per record.
using CancelCheck = std::function<bool()>;

TextSearchResult find_text(std::span<const Plugin* const> load_order,
                           const TextSearchQuery& query,
                           const LocalizedNameResolver& resolve_name = {},
                           const CancelCheck& cancelled = {});

}  // namespace fo4
