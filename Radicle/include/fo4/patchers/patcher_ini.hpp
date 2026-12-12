#pragma once

#include "fo4/environment/environment.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::patchers {

enum class Format { robco, spid, bos };

std::string_view format_name(Format format) noexcept;
std::optional<Format> parse_format_name(std::string_view name) noexcept;
std::optional<Format> format_from_filename(std::string_view path) noexcept;

struct Span {
  std::size_t begin{0};
  std::size_t end{0};
};

enum class FormRefKind { none, editor_id, form_id, plugin_form, plugin_name, malformed };

struct FormRef {
  FormRefKind kind{FormRefKind::none};
  std::string text;
  std::string plugin;
  std::uint64_t id{0};
  bool id_overflow{false};
  bool negated{false};
  Span span;
};

enum class Severity { error, warning, info };

struct Diagnostic {
  std::size_t line{0};  // invariant: 1-based
  Span span;
  Severity severity{Severity::error};
  std::string code;
  std::string message;
};

struct RobcoItem {
  FormRef form;
  std::optional<double> assigned;
  std::string tail;
  Span span;
};

struct RobcoSegment {
  std::string key;
  std::string value;
  bool has_equals{false};
  std::vector<RobcoItem> items;
  Span key_span;
  Span value_span;
};

struct RobcoEntry {
  std::vector<RobcoSegment> segments;
};

struct LevelRange {
  std::int64_t min{0};
  std::optional<std::int64_t> max;
};

struct SpidSkillLevel {
  FormRef actor_value;
  double min{0};
  std::optional<double> max;
  Span span;
};

struct SpidTrait {
  char letter{'\0'};
  bool negated{false};
};

struct SpidEntry {
  std::string type;
  bool known_type{false};
  std::vector<std::string> fields;
  std::vector<Span> field_spans;
  FormRef form;
  std::vector<std::string> strings;
  std::vector<FormRef> forms;
  std::optional<LevelRange> level;
  std::vector<SpidSkillLevel> skill_levels;
  bool level_unsupported{false};
  std::string traits;
  std::vector<SpidTrait> trait_list;
  std::optional<std::int64_t> count;
  std::optional<std::int64_t> count_max;
  bool count_invalid{false};
  std::optional<double> chance;
  bool chance_invalid{false};
};

enum class BosSection { forms, references, transforms, unknown };

struct BosHeader {
  BosSection section{BosSection::unknown};
  std::string name;
  std::vector<FormRef> filters;
  Span name_span;
};

struct BosTransform {
  std::string name;
  std::string args;
  std::vector<double> values;
  bool well_formed{false};
  Span span;
};

struct BosChance {
  char mode{'S'};
  double percent{100};
  bool valid{true};
  Span span;
};

struct BosEntry {
  BosSection section{BosSection::forms};
  std::vector<std::string> filters;
  std::vector<FormRef> conditions;
  FormRef original;
  std::vector<FormRef> swaps;
  std::vector<BosTransform> transforms;
  bool transforms_none{true};
  std::optional<BosChance> chance;
  std::size_t field_count{0};
  std::vector<Span> field_spans;
};

enum class LineKind { blank, comment, section, entry, unrecognized };

using ParsedLine = std::variant<std::monostate, RobcoEntry, SpidEntry, BosHeader, BosEntry>;

struct Line {
  std::string text;
  std::string eol;
  LineKind kind{LineKind::blank};
  ParsedLine parsed;
};

// Invariant: serialize() returns exactly the bytes given to parse(), for any input.
class Document {
public:
  static Document parse(Format format, std::string_view bytes);

  Format format() const noexcept { return format_; }
  const std::vector<Line>& lines() const noexcept { return lines_; }
  const std::vector<Diagnostic>& syntax_diagnostics() const noexcept { return syntax_; }
  std::string serialize() const;

  // Edits must re-derive the entries; `index` is 0-based.
  void append_line(std::string_view text);
  void insert_line(std::size_t index, std::string_view text);
  void replace_line(std::size_t index, std::string_view text);
  void remove_line(std::size_t index);

private:
  void reparse();

  Format format_{Format::robco};
  std::string bom_;
  std::vector<Line> lines_;
  std::vector<Diagnostic> syntax_;
};

using FieldList = std::vector<std::pair<std::string, std::string>>;

struct FormatResult {
  std::string line;
  std::string error;
  bool ok() const noexcept { return error.empty(); }
};

FormatResult format_entry(Format format, const FieldList& fields);
FormatResult add_entry(Document& document, const FieldList& fields);

std::vector<Diagnostic> validate(const Document& document, const env::Environment* env);

struct TargetRecord {
  std::string role;
  std::string form_key;
  std::string plugin;
  std::string editor_id;
  std::string name;
  std::string signature;
};

struct EntryPreview {
  std::size_t line{0};  // invariant: 1-based
  std::string summary;
  std::vector<TargetRecord> targets;
  std::size_t total_targets{0};
  bool truncated{false};
  std::vector<std::string> notes;
};

struct PreviewLimits {
  std::size_t targets_per_entry{50};
  std::size_t max_entries{500};
};

struct PreviewResult {
  std::vector<EntryPreview> entries;
  std::size_t total_entries{0};
  bool truncated{false};
};

PreviewResult preview(const Document& document, const env::Environment& env, PreviewLimits limits = {});

}  // namespace fo4::patchers
