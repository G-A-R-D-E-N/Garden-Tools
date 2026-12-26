#include "fo4/graph/record_search.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace fo4 {
namespace {

constexpr std::size_t k_excerpt_lead = 40;
constexpr std::size_t k_excerpt_max = 160;

char ascii_lower(char ch) noexcept {
  return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

std::size_t find_insensitive(std::string_view value, std::string_view needle) {
  const auto it = std::search(value.begin(), value.end(), needle.begin(), needle.end(),
                              [](char a, char b) { return ascii_lower(a) == ascii_lower(b); });
  return it == value.end() ? std::string_view::npos : static_cast<std::size_t>(it - value.begin());
}

bool is_continuation(char ch) noexcept {
  return (static_cast<unsigned char>(ch) & 0xC0u) == 0x80u;
}

std::string excerpt_around(std::string_view value, std::size_t at) {
  std::size_t begin = at > k_excerpt_lead ? at - k_excerpt_lead : 0;
  while (begin < value.size() && is_continuation(value[begin])) ++begin;
  std::size_t end = std::min(value.size(), begin + k_excerpt_max);
  while (end > begin && end < value.size() && is_continuation(value[end])) --end;
  return std::string(value.substr(begin, end - begin));
}

std::string editor_id_utf8(const Record& record) {
  return text::windows1252_to_utf8(editor_id_of(record).value_or(std::string{}));
}

struct Match {
  std::string field;
  std::string excerpt;
};

class RecordScan {
public:
  RecordScan(const Plugin& plugin, std::size_t plugin_index, const Record& record, std::string_view needle,
             const LocalizedNameResolver& resolve_name)
      : plugin_(plugin), index_(plugin_index), record_(record), needle_(needle), resolve_(resolve_name) {}

  std::optional<Match> run() {
    if (auto found = editor_id()) return found;
    if (auto found = localized_subrecords()) return found;
    if (record_.undecodable) return std::nullopt;
    return scalar_strings();
  }

private:
  std::optional<Match> test(std::string_view field, std::string_view value) const {
    if (value.empty()) return std::nullopt;
    const auto at = find_insensitive(value, needle_);
    if (at == std::string_view::npos) return std::nullopt;
    return Match{std::string(field), excerpt_around(value, at)};
  }

  std::optional<Match> editor_id() const { return test("EditorID", editor_id_utf8(record_)); }

  std::optional<Match> localized_subrecords() const {
    for (const auto& sub : record_.subrecords) {
      if (!schema::is_localized_field(record_.header.signature, sub.signature)) continue;
      try {
        const auto value = schema::read_localized_string(plugin_, record_.header.signature, sub.signature, sub);
        std::string text;
        if (!value.localized()) {
          text = text::bytes_to_utf8(value.inline_text());
        } else if (resolve_) {
          text = resolve_(index_, *value.id).value_or(std::string{});
        }
        if (auto found = test(sub.signature.to_string(), text)) return found;
      } catch (const std::exception&) {
        continue;
      }
    }
    return std::nullopt;
  }

  std::optional<Match> scalar_strings() const {
    for (const auto& field : schema::scalar_fields(record_.header.signature)) {
      const auto storage = field.scalar.storage;
      if (storage != schema::ScalarStorage::zstring && storage != schema::ScalarStorage::fixed_string) continue;
      if (field.scalar.localized || schema::is_localized_field(field.record, field.scalar.subrecord)) continue;
      const auto resolved = schema::resolve_field_slots(record_, schema::scalar_field_shape(field.scalar),
                                                        field.scalar.address);
      if (resolved.duplicate || resolved.malformed) continue;
      for (const auto& slot : resolved.slots) {
        if (!slot.valid) continue;
        const auto& payload = record_.subrecords[slot.subrecord].data;
        try {
          const auto decoded =
              schema::decode_scalar(schema::scalar_slot_bytes(payload, slot, field.scalar), field.scalar);
          if (auto found = test(field.path, text::windows1252_to_utf8(decoded))) return found;
        } catch (const schema::ScalarError&) {
          continue;
        }
      }
    }
    return std::nullopt;
  }

  const Plugin& plugin_;
  std::size_t index_;
  const Record& record_;
  std::string_view needle_;
  const LocalizedNameResolver& resolve_;
};

}  // namespace

TextSearchResult find_text(std::span<const Plugin* const> load_order,
                           const TextSearchQuery& query,
                           const LocalizedNameResolver& resolve_name,
                           const CancelCheck& cancelled) {
  if (query.limit == 0) throw std::invalid_argument("text search limit must be positive");
  if (query.text.empty()) throw std::invalid_argument("text search needs text to look for");

  TextSearchResult result;
  for (std::size_t index = 0; index < load_order.size(); ++index) {
    if (load_order[index] == nullptr) continue;
    const auto& plugin = *load_order[index];
    for (const auto* record : collect_records(plugin)) {
      if (record->header.signature == sig_tes4 || record->form_key.owner().empty()) continue;
      if (cancelled && cancelled()) {
        result.cancelled = true;
        return result;
      }
      ++result.records_scanned;
      auto found = RecordScan(plugin, index, *record, query.text, resolve_name).run();
      if (!found) continue;
      if (result.hits.size() == query.limit) {
        result.truncated = true;
        return result;
      }
      auto editor = editor_id_utf8(*record);
      result.hits.push_back(TextSearchHit{.key = record->form_key,
                                          .signature = record->header.signature,
                                          .editor_id = std::move(editor),
                                          .plugin_index = index,
                                          .field = std::move(found->field),
                                          .excerpt = std::move(found->excerpt)});
    }
  }
  return result;
}

}  // namespace fo4
