#include "patcher_internal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::patchers {
namespace {

using detail::Resolution;
using detail::Resolver;
using Status = Resolution::Status;

constexpr std::array<Signature, 1> k_actor_values{sig("AVIF")};
constexpr std::array<Signature, 4> k_section_filters{sig("LCTN"), sig("CELL"), sig("KYWD"), sig("REGN")};

struct Policy {
  Severity missing{Severity::error};
  Severity wrong_type{Severity::error};
  bool lenient{false};
  std::string_view missing_code{};
  std::string_view missing_suffix{};
};

std::string lowered(std::string_view text) {
  std::string out;
  for (const char ch : text) {
    if (std::isspace(static_cast<unsigned char>(ch)) == 0) out += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

std::string join_signatures(std::span<const Signature> signatures) {
  std::string out;
  for (const auto signature : signatures) {
    if (!out.empty()) out += ", ";
    out += signature.to_string();
  }
  return out;
}

bool is_placed(Signature signature) {
  return std::find(detail::k_placed.begin(), detail::k_placed.end(), signature) != detail::k_placed.end();
}

class Checker {
public:
  Checker(std::vector<Diagnostic>& out, const Resolver* resolver) : out_(out), resolver_(resolver) {}

  void add(std::size_t line, Span span, Severity severity, std::string code, std::string message) {
    detail::add_diagnostic(out_, line, span, severity, std::move(code), std::move(message));
  }

  Resolution check(std::size_t line, const FormRef& ref, std::span<const Signature> expected, std::string_view role,
                   Policy policy) {
    Resolution none;
    if (resolver_ == nullptr || ref.kind == FormRefKind::none) return none;
    if (ref.kind == FormRefKind::malformed) {
      if (policy.lenient) {
        add(line, ref.span, Severity::info, "not_validated", "'" + ref.text + "' uses syntax that is not validated");
      }
      return none;
    }
    auto resolution = resolver_->resolve(ref, expected);
    report(line, ref, resolution, expected, role, policy);
    return resolution;
  }

private:
  void report(std::size_t line, const FormRef& ref, const Resolution& resolution, std::span<const Signature> expected,
              std::string_view role, Policy policy) {
    const auto subject = std::string(role) + " '" + ref.text + "'";
    switch (resolution.status) {
      case Status::overflow:
        add(line, ref.span, Severity::error, "bad_hex", subject + " is wider than 32 bits");
        break;
      case Status::plugin_missing:
        add(line, ref.span, policy.missing, "plugin_not_loaded",
            subject + ": plugin '" + ref.plugin + "' is not in the load order");
        break;
      case Status::light_range:
        add(line, ref.span, Severity::error, "light_index_out_of_range",
            subject + ": the id does not fit the light plugin's 0x000-0xFFF range" +
                (resolution.detail.empty() ? std::string{} : " (" + resolution.detail + ")"));
        break;
      case Status::index_range:
        add(line, ref.span, policy.missing, "load_index_out_of_range",
            subject + ": the load-order index is outside the loaded plugins (" + resolution.detail + ")");
        break;
      case Status::unresolved:
        add(line, ref.span, policy.missing, policy.missing_code.empty() ? "unresolved_form" : std::string(policy.missing_code),
            subject + " matches no record in the load order" + std::string(policy.missing_suffix));
        break;
      case Status::wrong_type:
        add(line, ref.span, policy.wrong_type, "wrong_record_type",
            subject + " is a " + resolution.detail + " record; expected " + join_signatures(expected));
        break;
      default:
        break;
    }
  }

  std::vector<Diagnostic>& out_;
  const Resolver* resolver_;
};

void check_robco(Checker& checker, std::size_t line, const RobcoEntry& entry) {
  for (const auto& segment : entry.segments) {
    const auto expected = detail::robco_key_forms(segment.key);
    if (!expected || expected->empty()) continue;
    const bool assigns = detail::iequals(segment.key, "changeAVIFS");
    for (const auto& item : segment.items) {
      checker.check(line, item.form, *expected, segment.key, Policy{});
      if (assigns && item.form.kind == FormRefKind::plugin_form && !item.assigned) {
        checker.add(line, item.span, Severity::error, "missing_value",
                    "changeAVIFS entries are Plugin.esp|ID=value");
      }
    }
  }
}

void check_spid(Checker& checker, std::size_t line, const SpidEntry& entry) {
  const auto expected = detail::spid_type_forms(entry.type);
  if (!expected) return;
  Policy primary;
  if (detail::iequals(entry.type, "Item") || detail::iequals(entry.type, "DeathItem")) primary.wrong_type = Severity::warning;
  if (detail::iequals(entry.type, "Keyword") && entry.form.kind == FormRefKind::editor_id) {
    primary.missing = Severity::info;
    primary.missing_code = "creates_keyword";
    primary.missing_suffix = "; SPID creates a keyword with this EditorID";
  }
  checker.check(line, entry.form, *expected, entry.type, primary);
  Policy filter;
  filter.missing = Severity::warning;
  filter.wrong_type = Severity::warning;
  filter.lenient = true;
  for (const auto& form : entry.forms) checker.check(line, form, detail::k_spid_filterable, "filter", filter);
  Policy skill;
  skill.missing = Severity::warning;
  skill.wrong_type = Severity::warning;
  for (const auto& level : entry.skill_levels) checker.check(line, level.actor_value, k_actor_values, "skill", skill);
}

void check_bos_swap(Checker& checker, std::size_t line, const BosEntry& entry) {
  const bool references = entry.section == BosSection::references;
  const auto base_check = [&](const FormRef& ref, std::string_view role) {
    const auto resolution = checker.check(line, ref, {}, role, Policy{});
    if (resolution.status != Status::ok) return;
    if (is_placed(resolution.signature)) {
      checker.add(line, ref.span, Severity::error, "wrong_record_type",
                  std::string(role) + " '" + ref.text + "' is a placed reference; a base object is required");
    } else if (resolution.signature == sig("STAT") || resolution.signature == sig("SCOL")) {
      checker.add(line, ref.span, Severity::warning, "precombine_swap",
                  std::string(role) + " '" + ref.text + "' is a " + resolution.signature.to_string() +
                      "; swapping statics and static collections is not recommended");
    }
  };

  if (entry.section == BosSection::transforms) {
    checker.check(line, entry.original, {}, "original", Policy{});
    return;
  }
  if (references) {
    checker.check(line, entry.original, detail::k_placed, "original reference", Policy{});
  } else {
    base_check(entry.original, "original");
  }
  for (const auto& swap : entry.swaps) {
    if (swap.kind == FormRefKind::none) {
      checker.add(line, swap.span, Severity::error, "missing_swap", "the swap object is NONE");
      continue;
    }
    base_check(swap, "swap object");
    if (!references && entry.transforms_none && swap.kind != FormRefKind::malformed &&
        lowered(swap.text) == lowered(entry.original.text)) {
      checker.add(line, swap.span, Severity::error, "no_op_swap",
                  "the swap object is the original object and no properties are set, so the line changes nothing");
    }
  }
}

void check_duplicates(const Document& document, Checker& checker) {
  std::map<std::string, std::size_t> seen;
  std::string section_key;
  for (std::size_t i = 0; i < document.lines().size(); ++i) {
    const auto& line = document.lines()[i];
    if (line.kind == LineKind::section) section_key = lowered(line.text);
    if (line.kind != LineKind::entry) continue;
    const auto key = section_key + "\n" + std::string(detail::trim(line.text));
    const auto [slot, inserted] = seen.try_emplace(key, i + 1);
    if (!inserted) {
      checker.add(i + 1, detail::trimmed_span(line.text, {0, line.text.size()}), Severity::warning, "duplicate_line",
                  "duplicate of line " + std::to_string(slot->second));
    }
  }
}

void check_conflicts(const Document& document, Checker& checker) {
  std::map<std::string, std::pair<std::size_t, std::string>> setters;
  std::map<std::string, std::pair<std::size_t, double>> chance_sums;
  std::string section_key;
  for (std::size_t i = 0; i < document.lines().size(); ++i) {
    const auto& line = document.lines()[i];
    const auto number = i + 1;
    const auto whole = detail::trimmed_span(line.text, {0, line.text.size()});
    if (line.kind == LineKind::section) section_key = lowered(line.text);
    if (const auto* robco = std::get_if<RobcoEntry>(&line.parsed)) {
      std::vector<std::string> filters;
      for (const auto& segment : robco->segments) {
        if (lowered(segment.key).starts_with("filterby")) filters.push_back(lowered(segment.key) + "=" + lowered(segment.value));
      }
      if (filters.empty()) continue;
      std::sort(filters.begin(), filters.end());
      std::string filter_key;
      for (const auto& filter : filters) filter_key += filter + ";";
      const auto record = [&](const std::string& setter, const std::string& value) {
        const auto [slot, inserted] = setters.try_emplace(filter_key + setter, number, value);
        if (!inserted && slot->second.second != value) {
          checker.add(number, whole, Severity::warning, "conflicting_line",
                      "line " + std::to_string(slot->second.first) + " sets the same value differently");
        }
      };
      for (const auto& segment : robco->segments) {
        if (detail::iequals(segment.key, "setNewAmmo")) record("setNewAmmo", lowered(segment.value));
        if (detail::iequals(segment.key, "changeAVIFS")) {
          for (const auto& item : segment.items) {
            if (item.assigned) record("changeAVIFS:" + lowered(item.form.plugin) + "|" + std::to_string(item.form.id), std::to_string(*item.assigned));
          }
        }
      }
    } else if (const auto* spid = std::get_if<SpidEntry>(&line.parsed)) {
      std::string key = lowered(spid->type) + "|" + lowered(spid->form.text);
      for (std::size_t field = 1; field <= 4 && field < spid->fields.size(); ++field) key += "|" + lowered(spid->fields[field]);
      auto value = std::to_string(spid->count.value_or(-1));
      if (spid->count_max) value += "-" + std::to_string(*spid->count_max);
      value += "/" + detail::number_text(spid->chance.value_or(100));
      const auto [slot, inserted] = setters.try_emplace(key, number, value);
      if (!inserted && slot->second.second != value) {
        checker.add(number, whole, Severity::warning, "conflicting_line",
                    "line " + std::to_string(slot->second.first) + " distributes the same form to the same filters with a different count or chance");
      }
    } else if (const auto* bos = std::get_if<BosEntry>(&line.parsed)) {
      if (bos->section == BosSection::unknown || bos->original.kind == FormRefKind::none) continue;
      const auto key = section_key + "|" + lowered(bos->original.text);
      const double percent = bos->chance && bos->chance->valid ? bos->chance->percent : 100;
      auto [slot, inserted] = chance_sums.try_emplace(key, number, 0.0);
      slot->second.second += percent;
      if (!inserted && slot->second.second > 100.0001) {
        checker.add(number, whole, Severity::warning, "chance_over_100",
                    "chances for this original in this section add up to " + detail::number_text(slot->second.second) +
                        " from line " + std::to_string(slot->second.first));
      }
    }
  }
}

}  // namespace

std::vector<Diagnostic> validate(const Document& document, const env::Environment* env) {
  std::vector<Diagnostic> out = document.syntax_diagnostics();
  std::optional<Resolver> resolver;
  if (env != nullptr) resolver.emplace(*env);
  Checker checker(out, resolver ? &*resolver : nullptr);

  for (std::size_t i = 0; i < document.lines().size(); ++i) {
    const auto& line = document.lines()[i];
    const auto number = i + 1;
    if (const auto* robco = std::get_if<RobcoEntry>(&line.parsed)) check_robco(checker, number, *robco);
    else if (const auto* spid = std::get_if<SpidEntry>(&line.parsed)) check_spid(checker, number, *spid);
    else if (const auto* header = std::get_if<BosHeader>(&line.parsed)) {
      if (header->section == BosSection::references && !header->filters.empty()) {
        checker.add(number, header->name_span, Severity::warning, "conditional_references",
                    "BOS reads every conditional section except [Forms|...] as property overrides, so swap lines under [References|...] do not swap");
      }
      for (const auto& filter : header->filters) {
        Policy condition;
        condition.missing = Severity::warning;
        condition.missing_suffix = "; BOS also accepts a keyword or cell EditorID string here";
        checker.check(number, filter, k_section_filters, "section filter", condition);
      }
    } else if (const auto* bos = std::get_if<BosEntry>(&line.parsed)) {
      if (bos->section != BosSection::unknown) check_bos_swap(checker, number, *bos);
    }
  }
  check_duplicates(document, checker);
  check_conflicts(document, checker);
  std::stable_sort(out.begin(), out.end(), [](const Diagnostic& a, const Diagnostic& b) {
    return a.line != b.line ? a.line < b.line : a.span.begin < b.span.begin;
  });
  return out;
}

}  // namespace fo4::patchers
