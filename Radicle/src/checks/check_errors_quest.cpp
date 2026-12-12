#include "check_errors_internal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>

namespace fo4 {
namespace {

constexpr std::uint32_t k_alias_optional = 0x2;
constexpr std::uint32_t k_alias_forced_by_aliases = 0x800;

constexpr std::array<Signature, 10> k_reference_fills{
    Signature::from_string("ALFR"), Signature::from_string("ALUA"), Signature::from_string("ALFA"),
    Signature::from_string("ALEQ"), Signature::from_string("ALEA"), Signature::from_string("ALCO"),
    Signature::from_string("ALNA"), Signature::from_string("ALFE"), Signature::from_string("ALCC"),
    Signature::from_string("CTDA")};
constexpr std::array<Signature, 6> k_location_fills{
    Signature::from_string("ALFL"), Signature::from_string("ALFA"), Signature::from_string("ALEQ"),
    Signature::from_string("ALEA"), Signature::from_string("ALFE"), Signature::from_string("CTDA")};

constexpr std::size_t k_ctda_param1 = 12;
constexpr std::uint32_t k_event_function_count = 5;
constexpr std::uint32_t k_event_member_all = 0x7FFFFFFF;
constexpr std::array<std::uint32_t, 18> k_event_members{
    0x0000, 0x314F, 0x3146, 0x3147, 0x3149, 0x314B, 0x324B, 0x334B, 0x314C,
    0x324C, 0x3150, 0x3250, 0x3251, 0x3152, 0x3252, 0x3352, 0x3156, 0x3256};

bool event_member_known(std::uint32_t member) {
  return member == k_event_member_all ||
         std::find(k_event_members.begin(), k_event_members.end(), member) != k_event_members.end();
}

std::string unknown_int(const char* prefix, std::uint32_t value) {
  return std::string(prefix) + "<Unknown: " + std::to_string(value) + ">";
}

void report_event(const Plugin& plugin, const Record& record, Signature subrecord, std::size_t offset,
                  std::string message, FindingSink& sink) {
  CheckFinding finding;
  finding.code = CheckCode::event_enum_invalid;
  finding.severity = CheckSeverity::warning;
  finding.plugin = plugin.key;
  finding.record = record.form_key;
  finding.subrecord = subrecord;
  finding.offset = offset;
  finding.message = std::move(message);
  sink.add(std::move(finding));
}

template <std::size_t N>
bool listed(const std::array<Signature, N>& fills, Signature signature) {
  return std::find(fills.begin(), fills.end(), signature) != fills.end();
}

struct Alias {
  Signature start;
  std::optional<std::uint32_t> flags;
  bool filled{false};
  std::string name;
};

void report_alias(const Plugin& plugin, const Record& record, const Alias& alias, FindingSink& sink) {
  if (!alias.flags || (*alias.flags & (k_alias_optional | k_alias_forced_by_aliases)) != 0 ||
      alias.filled) {
    return;
  }
  CheckFinding finding;
  finding.code = CheckCode::alias_forced_none;
  finding.severity = CheckSeverity::warning;
  finding.plugin = plugin.key;
  finding.record = record.form_key;
  finding.subrecord = alias.start;
  finding.message = "Alias " + alias.name + " is non-optional and Forced to NONE";
  sink.add(std::move(finding));
}

}  // namespace

void check_condition_event(const Plugin& plugin, const Record& record, const Subrecord& sub,
                           const schema::ConditionFunction& function, FindingSink& sink) {
  const auto* type = function.parameters[0];
  if (type == nullptr || type->name != "event" || sub.data.size() < k_ctda_param1 + 4) return;
  std::uint32_t value = 0;
  std::memcpy(&value, sub.data.data() + k_ctda_param1, sizeof value);
  const auto event_function = value & 0xFFFFu;
  const auto member = value >> 16;
  const bool bad_function = event_function >= k_event_function_count;
  const bool bad_member = !event_member_known(member);
  if (!bad_function && !bad_member) return;
  report_event(plugin, record, sig_ctda, k_ctda_param1,
               (bad_function ? unknown_int("EventFunction", event_function) : std::string{}) + ":" +
                   (bad_member ? unknown_int("EventMember", member) : std::string{}),
               sink);
}

void check_quest_semantics(const Plugin& plugin, std::span<const Record* const> records,
                           const std::set<FormKey>& story_quests, FindingSink& sink) {
  std::optional<Record> scratch;
  for (const auto* original : records) {
    if (original->header.signature != sig_qust || original->header.flags.is_deleted() ||
        is_partial_form(*original)) {
      continue;
    }
    scratch.reset();
    const Record& record = transient_view(*original, scratch);
    if (record.undecodable) continue;
    std::optional<Alias> alias;
    bool has_event = false;
    for (const auto& sub : record.subrecords) {
      if (sub.signature == sig_alst || sub.signature == sig_alls) {
        alias = Alias{sub.signature, std::nullopt, false, {}};
      } else if (alias) {
        if (sub.signature == sig_aled) {
          report_alias(plugin, record, *alias, sink);
          alias.reset();
        } else if (sub.signature == sig_fnam && sub.data.size() == 4) {
          std::uint32_t flags = 0;
          std::memcpy(&flags, sub.data.data(), sizeof flags);
          alias->flags = flags;
        } else if (sub.signature == sig_alid) {
          alias->name.clear();
          for (const auto byte : sub.data) {
            if (byte == std::byte{0}) break;
            alias->name.push_back(static_cast<char>(byte));
          }
        } else if (alias->start == sig_alst ? listed(k_reference_fills, sub.signature)
                                            : listed(k_location_fills, sub.signature)) {
          alias->filled = true;
        }
      }
      if (sub.signature == sig_enam) has_event = true;
      if (sub.signature == sig_alfd && sub.data.size() == 4) {
        std::uint32_t member = 0;
        std::memcpy(&member, sub.data.data(), sizeof member);
        if (!event_member_known(member)) {
          report_event(plugin, record, sig_alfd, 0, unknown_int("ALFD Data ", member), sink);
        }
      }
    }
    if (has_event && !story_quests.empty() && !story_quests.contains(record.form_key)) {
      CheckFinding finding;
      finding.code = CheckCode::quest_not_in_story_manager;
      finding.severity = CheckSeverity::warning;
      finding.plugin = plugin.key;
      finding.record = record.form_key;
      finding.subrecord = sig_enam;
      finding.message = "ENAM quest has not been added to the story manager";
      sink.add(std::move(finding));
    }
  }
}

}  // namespace fo4
