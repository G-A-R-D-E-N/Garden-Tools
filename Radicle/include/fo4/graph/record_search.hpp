#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fo4/checks/conflict_kind.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

struct RecordJsonOptions {
  bool include_raw{true};
  bool local_slots{false};
};

std::string record_to_json(const Plugin& plugin, const FormKey& key, const RecordJsonOptions& options = {});

}

namespace fo4 {

struct RecordSearchQuery {
  std::string text;
  bool text_is_regex{false};
  std::string form_id;
  std::vector<Signature> signatures;
  std::string editor_id;
  std::string editor_id_pattern;
  std::string display_name;
  std::string field_value;
  std::vector<ConflictCategory> conflict_categories;
  std::vector<ConflictRole> conflict_roles;
  std::vector<std::string> plugins;
  bool deleted{false};
  bool itm{false};
  bool persistent{false};
  bool initially_disabled{false};
  bool visible_when_distant{false};
  bool injected{false};
  std::vector<Signature> base_signatures;
  std::size_t offset{0};
  std::size_t limit{500};
};

struct RecordSearchHit {
  FormKey key;
  Signature signature{};
  std::string editor_id;
  std::size_t plugin_index{0};
  std::string display_name;
};

struct RecordSearchResult {
  std::vector<RecordSearchHit> hits;
  bool truncated{false};
};

RecordSearchResult search_records(std::span<const Plugin* const> load_order,
                                  const RecordSearchQuery& query,
                                  const ConflictGraph* graph = nullptr,
                                  std::span<const ConflictPriorityRule> priorities = {},
                                  const LocalizedNameResolver& resolve_name = {});

}  // namespace fo4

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
