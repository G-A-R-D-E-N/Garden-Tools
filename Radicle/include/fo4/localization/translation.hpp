#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fo4::translation {

enum class TextState { ok, empty, unresolved_id, raw_payload, unreadable };

std::string_view text_state_name(TextState state) noexcept;

struct TextEntry {
  std::string key;
  FormKey form_key;
  Signature record;
  Signature subrecord;
  std::uint32_t index{0};
  std::string editor_id;
  localization::StringTableKind kind{localization::StringTableKind::strings};
  std::optional<std::uint32_t> string_id;
  TextState state{TextState::ok};
  std::string text;
};

std::string make_key(const FormKey& form_key, Signature record, Signature subrecord,
                     std::uint32_t index);

// Requires: tables is the decoded set for one language when localized; collect must never open a sidecar.
std::vector<TextEntry> collect_translatable(const Plugin& plugin,
                                            const localization::LocalizationTables* tables = nullptr);

struct TranslationRow {
  std::string key;
  std::string source;
  std::string target;
  std::string status;
};

class Dictionary;

struct PageQuery {
  std::string plugin{};
  std::string source_language{};
  std::string target_language{};
  std::string filter{};
  std::string state{};   // empty, all, translated or untranslated
  std::string format{};  // empty, csv or json: also export every matched row
  std::size_t offset{0};
  std::size_t limit{200};  // clamped to 1..2000
  const Dictionary* dictionary{nullptr};
};

// Requires: target is empty or collected from the same plugin as source; throws std::invalid_argument for an unknown state or format.
std::string page_to_json(std::span<const TextEntry> source, std::span<const TextEntry> target, bool localized,
                         const PageQuery& query);

enum class RowStatus {
  applied,
  unchanged,
  stale,
  unknown_key,
  not_translatable,
  empty_target,
  not_encodable,
  conflict,
};

std::string_view row_status_name(RowStatus status) noexcept;

struct InlineApplyResult {
  std::vector<RowStatus> outcomes;
  std::size_t applied{0};
};

// Requires: the TES4 localized flag clear; throws std::invalid_argument otherwise.
InlineApplyResult apply_inline(Plugin& plugin, std::span<const TranslationRow> rows,
                               std::string_view language);

struct TableApplyResult {
  std::vector<RowStatus> outcomes;
  localization::LocalizationTables tables;
  std::array<bool, 3> changed{};
  std::size_t applied{0};
  std::size_t filled{0};
};

// Requires: the TES4 localized flag set; throws std::invalid_argument otherwise.
TableApplyResult apply_to_tables(const Plugin& plugin, const localization::LocalizationTables& source,
                                 const localization::LocalizationTables& target,
                                 std::span<const TranslationRow> rows, std::string_view language,
                                 bool fill_untranslated);

struct DictionaryEntry {
  std::string source;
  std::string target;
  std::uint32_t count{0};
  std::uint32_t variants{1};
};

class Dictionary {
public:
  Dictionary() = default;
  explicit Dictionary(std::vector<DictionaryEntry> pairs);

  const std::vector<DictionaryEntry>& entries() const noexcept { return entries_; }
  const DictionaryEntry* find(std::string_view source) const;

private:
  std::vector<DictionaryEntry> entries_;
  std::unordered_map<std::string, std::size_t> exact_;
  std::unordered_map<std::string, std::size_t> folded_;
};

std::vector<DictionaryEntry> dictionary_pairs(std::span<const TextEntry> source,
                                              std::span<const TextEntry> target);
Dictionary build_dictionary(std::span<const TextEntry> source, std::span<const TextEntry> target);

struct Document {
  std::string plugin;
  std::string source_language;
  std::string target_language;
  std::vector<TranslationRow> rows;
};

std::string document_to_json(const Document& document);
Document document_from_json(std::string_view text);
std::string rows_to_csv(std::span<const TranslationRow> rows);
std::vector<TranslationRow> rows_from_csv(std::string_view text);
std::vector<TranslationRow> rows_from_text(std::string_view text);

struct McmText {
  std::string pointer;
  std::string text;
};

std::vector<McmText> collect_mcm_texts(std::string_view json_text);

struct McmApplyResult {
  std::string json;
  std::vector<RowStatus> outcomes;
  std::size_t applied{0};
};

McmApplyResult apply_mcm_translations(std::string_view json_text,
                                      std::span<const TranslationRow> rows);

}  // namespace fo4::translation
