#pragma once

#include "fo4/patchers/patcher_ini.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::patchers::detail {

inline constexpr std::array<Signature, 10> k_placed{sig("REFR"), sig("ACHR"), sig("PGRE"), sig("PHZD"), sig("PMIS"),
                                                    sig("PARW"), sig("PBAR"), sig("PBEA"), sig("PCON"), sig("PFLA")};

inline constexpr std::array<Signature, 14> k_spid_filterable{sig("KYWD"), sig("CSTY"), sig("CLAS"), sig("FACT"), sig("RACE"),
                                                              sig("OTFT"), sig("PERK"), sig("NPC_"), sig("ACHR"), sig("VTYP"),
                                                              sig("SPEL"), sig("ARMO"), sig("LCTN"), sig("FLST")};

bool iequals(std::string_view a, std::string_view b) noexcept;
std::string_view trim(std::string_view text) noexcept;
Span trimmed_span(std::string_view line, Span range) noexcept;
std::string_view slice(std::string_view line, Span span) noexcept;
std::vector<Span> split_spans(std::string_view line, Span range, char separator, bool parens);

std::optional<std::int64_t> parse_integer(std::string_view text) noexcept;
std::optional<double> parse_number(std::string_view text) noexcept;
bool is_none_token(std::string_view text) noexcept;

std::string number_text(double value);

FormRef parse_form_ref(std::string_view line, Span span);
FormRef parse_spid_filter_ref(std::string_view text, Span span, bool plugins = true);
FormRef parse_robco_form(std::string_view line, Span span, std::string& tail);

void add_diagnostic(std::vector<Diagnostic>& out, std::size_t line_number, Span span, Severity severity,
                    std::string code, std::string message);

struct Resolution {
  enum class Status { none, ok, plugin_missing, unresolved, wrong_type, light_range, index_range, malformed, overflow };
  Status status{Status::none};
  const env::RecordRef* winner{nullptr};
  FormKey key;
  Signature signature{};
  std::string detail;
};

class Resolver {
public:
  explicit Resolver(const env::Environment& environment);
  // Invariant: an empty `expected` accepts any record type.
  Resolution resolve(const FormRef& ref, std::span<const Signature> expected) const;
  TargetRecord describe(std::string_view role, const Resolution& resolution) const;

private:
  const env::Environment& env_;
  RuntimeFormIdContext runtime_;
};

struct ParseContext {
  std::vector<Diagnostic>* diagnostics{nullptr};
  std::size_t line_number{0};
  BosSection bos_section{BosSection::unknown};
  std::vector<std::string> bos_filters;
  std::vector<FormRef> bos_conditions;
  bool bos_has_header{false};
};

// Invariant: nullopt names an unknown key or type; an empty span means its value is not a form list.
std::optional<std::span<const Signature>> robco_key_forms(std::string_view key) noexcept;
std::optional<std::span<const Signature>> spid_type_forms(std::string_view type) noexcept;

void parse_robco_line(std::string_view text, Line& line, ParseContext& context);
void parse_spid_line(std::string_view text, Line& line, ParseContext& context);
void parse_bos_line(std::string_view text, Line& line, ParseContext& context);

}  // namespace fo4::patchers::detail
