#include "check_errors_internal.hpp"

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fo4 {
namespace {

constexpr std::size_t k_acbs_template_flags_offset = 14;
constexpr std::size_t k_acbs_template_flags_end = 16;
constexpr std::uint16_t k_template_traits = 0x1;

std::optional<std::uint32_t> first_raw_id(const Record& record, Signature signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != signature || sub.data.size() < 4) continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data(), sizeof raw);
    return raw;
  }
  return std::nullopt;
}

bool uses_template_traits(const Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_acbs || sub.data.size() < k_acbs_template_flags_end) continue;
    std::uint16_t flags = 0;
    std::memcpy(&flags, sub.data.data() + k_acbs_template_flags_offset, sizeof flags);
    return (flags & k_template_traits) != 0;
  }
  return false;
}

std::optional<FormKey> face_template(const Record& record, const PluginFormIdContext& context) {
  for (const auto signature : {sig_tpta, sig_tplt}) {
    const auto raw = first_raw_id(record, signature);
    if (!raw) continue;
    const auto key = resolved_or_empty(RawFormId{*raw}, context);
    if (key && !key->owner().empty()) return key;
  }
  return std::nullopt;
}

}  // namespace

void report_face_npc_cycles(const ScopeFilter& scope, const WinnerMap& winners, FindingSink& sink) {
  std::map<FormKey, FormKey> next;
  for (const auto& [key, winner] : winners) {
    if (winner.signature != sig_npc_ || winner.deleted || winner.record == nullptr ||
        winner.source == nullptr || winner.record->undecodable) {
      continue;
    }
    std::optional<Record> scratch;
    const Record& view = transient_view(*winner.record, scratch);
    if (!uses_template_traits(view)) continue;
    if (const auto target = face_template(view, plugin_form_id_context(*winner.source))) {
      next.emplace(key, *target);
    }
  }

  std::map<FormKey, int> state;
  for (const auto& entry : next) {
    if (state[entry.first] != 0) continue;
    std::vector<FormKey> path;
    auto node = entry.first;
    while (true) {
      if (state[node] == 2) break;
      if (state[node] == 1) {
        const auto start = std::find(path.begin(), path.end(), node);
        std::vector<FormKey> cycle(start, path.end());
        const auto member = std::find_if(cycle.begin(), cycle.end(), [&](const FormKey& key) {
          return scope.plugin_selected(winners.at(key).plugin) && scope.matches_key(key, winners);
        });
        if (member != cycle.end()) {
          std::string chain;
          for (const auto& key : cycle) chain += key.to_string() + " -> ";
          chain += node.to_string();
          CheckFinding finding;
          finding.code = CheckCode::face_npc_cycle;
          finding.severity = CheckSeverity::error;
          finding.plugin = winners.at(*member).plugin;
          finding.record = *member;
          finding.message = "NPC_ face template cycle: " + chain;
          sink.add(std::move(finding));
        }
        break;
      }
      state[node] = 1;
      path.push_back(node);
      const auto found = next.find(node);
      if (found == next.end()) break;
      node = found->second;
    }
    for (const auto& key : path) state[key] = 2;
  }
}

}  // namespace fo4
