#include "fo4/previs/impact.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/xcri.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <exception>
#include <map>
#include <set>
#include <utility>

namespace fo4::previs {

std::string_view to_string(ImpactCertainty certainty) noexcept {
  return certainty == ImpactCertainty::loses ? "loses" : "may";
}

namespace {

bool is_cell_rule(PrevisIssue code) {
  return code == PrevisIssue::pcmb_stale || code == PrevisIssue::visi_stale ||
         code == PrevisIssue::previs_disabled_by_override ||
         code == PrevisIssue::pcmb_dropped_by_override;
}

struct CellState {
  const env::RecordRef* winner{nullptr};
  bool has_previs{false};
  std::set<FormKey> combined;
  std::vector<std::string> detected;
  std::vector<OverrideRuleHit> reference_hits;
};

CellState read_cell(const env::Environment& env, const FormKey& cell) {
  CellState state;
  state.winner = env.winner(cell);
  if (state.winner == nullptr || state.winner->record == nullptr) return state;
  const auto diagnosis = diagnose_winning_cell(env, *state.winner, LoadOrderIndexes{});
  state.has_previs = diagnosis.input.has_pcmb || diagnosis.input.has_visi;
  std::set<PrevisIssue> reported;
  for (const auto& issue : diagnosis.status.outdated_issues) {
    if (is_cell_rule(issue.code)) state.detected.emplace_back(to_string(issue.code));
    reported.insert(issue.code);
  }
  for (const auto& hit : diagnosis.input.override_rule_hits) {
    if (reported.contains(hit.code)) state.reference_hits.push_back(hit);
  }
  try {
    if (const auto index = decode_combined_index(env, *state.winner)) {
      for (const auto& entry : index->refs) state.combined.insert(entry.ref);
    }
  } catch (const std::exception&) {
    state.combined.clear();
  }
  return state;
}

void add_reason(PrevisImpactCell& entry, std::string reason) {
  if (std::find(entry.reasons.begin(), entry.reasons.end(), reason) == entry.reasons.end()) {
    entry.reasons.push_back(std::move(reason));
  }
}

}  // namespace

std::vector<PrevisImpactCell> previs_impact(const env::Environment& env, std::size_t plugin,
                                            const std::optional<FormKey>& only_cell) {
  std::map<FormKey, PrevisImpactCell> hits;
  std::map<FormKey, CellState> states;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    const auto signature = ref->record->header.signature;
    const bool is_cell = signature == sig_cell;
    const bool is_land = signature == sig_land;
    if (!is_cell && !is_land && !is_placed_reference_signature(signature)) continue;
    const auto home = is_cell ? std::optional<FormKey>(ref->record->form_key) : env.cell_of(*ref);
    if (!home || (only_cell && *home != *only_cell)) continue;
    auto state = states.find(*home);
    if (state == states.end()) state = states.emplace(*home, read_cell(env, *home)).first;
    if (state->second.winner == nullptr) continue;

    std::vector<std::pair<std::string, ImpactCertainty>> found;
    if (state->second.winner->plugin == plugin) {
      for (const auto& code : state->second.detected) found.emplace_back(code, ImpactCertainty::loses);
    }
    const bool precombined = !is_cell && state->second.combined.contains(ref->record->form_key);
    if (precombined || is_land) {
      for (const auto& hit : state->second.reference_hits) {
        if (hit.plugin != plugin || hit.record != ref->record->form_key) continue;
        found.emplace_back(std::string(to_string(hit.code)), ImpactCertainty::loses);
      }
    }
    if (state->second.has_previs && !is_cell) {
      if (is_land) {
        found.emplace_back("land_edited", ImpactCertainty::may);
      } else if (precombined) {
        found.emplace_back("precombined_reference_edited", ImpactCertainty::may);
      } else {
        found.emplace_back("child_record_changed", ImpactCertainty::may);
      }
    }
    if (found.empty()) continue;
    auto [slot, inserted] = hits.try_emplace(*home);
    if (inserted) slot->second.cell = *home;
    ++slot->second.edited;
    for (auto& [reason, certainty] : found) {
      add_reason(slot->second, std::move(reason));
      if (certainty == ImpactCertainty::loses) slot->second.certainty = ImpactCertainty::loses;
    }
  }

  std::set<FormKey> roots;
  for (const auto& [cell, entry] : hits) {
    const auto& state = states.at(cell);
    if (!state.has_previs) continue;
    try {
      roots.insert(env::decode_previs_root(env, *state.winner).root.value_or(cell));
    } catch (const std::exception&) {
      roots.insert(cell);
    }
  }
  if (!roots.empty()) {
    for (const auto* winner : env.winners_of(sig_cell)) {
      if (winner == nullptr || winner->record == nullptr) continue;
      const auto& key = winner->record->form_key;
      if (hits.contains(key) || (only_cell && *only_cell == key)) continue;
      FormKey root = key;
      try {
        root = env::decode_previs_root(env, *winner).root.value_or(key);
      } catch (const std::exception&) {
        continue;
      }
      if (!roots.contains(root)) continue;
      PrevisImpactCell neighbour;
      neighbour.cell = key;
      neighbour.reasons.push_back("shares_cluster_tome:" + root.to_string());
      hits.emplace(key, std::move(neighbour));
    }
  }

  std::vector<PrevisImpactCell> out;
  out.reserve(hits.size());
  for (auto& [cell, entry] : hits) out.push_back(std::move(entry));
  return out;
}

}  // namespace fo4::previs
