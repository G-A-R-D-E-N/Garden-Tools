#pragma once

#include "fo4/localization/strings.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fo4 {

class CopyLocalizationError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

class CopyLocalizationTablesMissing : public CopyLocalizationError {
public:
  using CopyLocalizationError::CopyLocalizationError;
};

// Constraint: converts only for a localized source into a non-localized destination, and only with tables or under CopiedTextRequired; otherwise a copy keeps raw string IDs. Under CopiedTextRequired a different localized destination refuses text. `source` and `destination` must outlive the scope.
class CopyLocalizationScope {
public:
  CopyLocalizationScope(const Plugin& source,
                        const Plugin& destination,
                        const localization::LocalizationTables* tables);
  CopyLocalizationScope();
  ~CopyLocalizationScope();
  CopyLocalizationScope(const CopyLocalizationScope&) = delete;
  CopyLocalizationScope& operator=(const CopyLocalizationScope&) = delete;

private:
  bool previous_active_;
  bool previous_required_;
  const localization::LocalizationTables* previous_tables_;
  const std::string* previous_unreadable_;
  const Plugin* previous_source_;
  const Plugin* previous_destination_;
};

// Constraint: construct before the copy call; while alive, a copy that needs text from unloaded tables throws CopyLocalizationTablesMissing.
class CopiedTextRequired {
public:
  CopiedTextRequired();
  ~CopiedTextRequired();
  CopiedTextRequired(const CopiedTextRequired&) = delete;
  CopiedTextRequired& operator=(const CopiedTextRequired&) = delete;

private:
  bool previous_;
};

struct CopyStringTables {
  std::unordered_map<PluginKey, localization::LocalizationTables> tables;
  std::unordered_map<PluginKey, std::string> unreadable;
};

// Constraint: while alive, a CopyLocalizationScope given no tables reads the source plugin's from `tables`; null provides none.
class ProvidedCopyStrings {
public:
  explicit ProvidedCopyStrings(std::shared_ptr<const CopyStringTables> tables);
  ~ProvidedCopyStrings();
  ProvidedCopyStrings(const ProvidedCopyStrings&) = delete;
  ProvidedCopyStrings& operator=(const ProvidedCopyStrings&) = delete;

private:
  std::shared_ptr<const CopyStringTables> previous_;
};

// Constraint: wraps a caller lookup so conversion is suspended while it runs; an empty lookup stays empty.
FormLinkTypeLookup without_copy_conversion(FormLinkTypeLookup lookup);

// Constraint: a discriminator-guarded field is judged against `record`, which must hold the discriminator subrecord.
bool is_localized_text(const Record& record, const Subrecord& subrecord);

// Constraint: `tables` may be null; a non-zero ID then reports unresolved_string_id.
PluginLocalizationStatus resolve_string_payload(const Record& record,
                                                const Subrecord& subrecord,
                                                const localization::LocalizationTables* tables,
                                                std::vector<std::byte>& payload,
                                                bool& empty);

// Constraint: throws CopyLocalizationTablesMissing for a non-zero ID with no tables and CopyLocalizationError for an ID without text; no-op outside an active scope. True when a field was rewritten.
bool resolve_copied_localized_text(Record& record);

// Constraint: for every copied record. Between different string-table spaces, IDs become text (from the open scope's or provided tables, else load_copy_source_tables) and a copy into another localized plugin throws; `record` is untouched on a throw.
void carry_copied_text(const Plugin& source, const Plugin& destination, Record& record);

// Constraint: English tables from Strings\ beside `source` or its own archives; nullopt when not localized or none are found; CopyLocalizationError when they cannot be read.
std::optional<localization::LocalizationTables> load_copy_source_tables(const Plugin& source);

// Rewrites one subrecord of a localized record as inline text; `context` is the whole source record.
void resolve_localized_text(const Record& context,
                            Subrecord& subrecord,
                            const localization::LocalizationTables& tables);

}  // namespace fo4
