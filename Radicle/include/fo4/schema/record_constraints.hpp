#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/schema/scalar.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace fo4::schema {

enum class RecordPlacement {
  top_level,
  quest_children,
  topic_children,
  cell_children,
  // Constraint: a CELL is a direct child of its matching top-level GRUP, a world children GRUP, or an interior/exterior cell block GRUP.
  cell_block,
  cell_reference_children,
};

struct SubrecordAuthoringConstraint {
  Signature signature{};
  std::uint16_t minimum{0};
  std::uint16_t maximum{0};
  const std::uint8_t* default_data{nullptr};
  std::uint16_t default_size{0};
  bool uncounted{false};
  bool coupled{false};
  // Constraint: add_only lifts the add refusal of a coupled rule and keeps remove refused.
  bool add_only{false};

  constexpr bool has_default() const noexcept { return default_data != nullptr; }
  std::span<const std::uint8_t> default_bytes() const noexcept {
    return {default_data, static_cast<std::size_t>(default_size)};
  }
};

struct RecordAuthoringConstraint {
  Signature record{};
  RecordPlacement placement{RecordPlacement::top_level};
  std::size_t first_subrecord{0};
  std::size_t subrecord_count{0};
};

// Constraint: both subrecords must occur the same number of times.
struct SubrecordPairConstraint {
  Signature record{};
  Signature subrecord{};
  Signature partner{};
};

// Constraint: first_subrecord indexes the subrecord span.
std::span<const SubrecordAuthoringConstraint> generated_subrecord_authoring_constraints() noexcept;
std::span<const RecordAuthoringConstraint> generated_record_authoring_constraints() noexcept;
std::span<const SubrecordPairConstraint> generated_subrecord_pairs() noexcept;

inline std::optional<RecordAuthoringConstraint> record_authoring_constraint(
    Signature record) noexcept {
  for (const auto& constraint : generated_record_authoring_constraints()) {
    if (constraint.record == record) return constraint;
  }
  return std::nullopt;
}

inline std::span<const SubrecordAuthoringConstraint> authoring_subrecords(
    const RecordAuthoringConstraint& constraint) noexcept {
  return {generated_subrecord_authoring_constraints().data() + constraint.first_subrecord,
          constraint.subrecord_count};
}

inline bool optional_authoring_member(Signature record, Signature subrecord) noexcept {
  const auto constraint = record_authoring_constraint(record);
  if (!constraint) return false;
  for (const auto& rule : authoring_subrecords(*constraint)) {
    if (rule.signature == subrecord) return rule.maximum != 0 && rule.minimum == 0;
  }
  return false;
}

// Constraint: counts must be indexed like rules; returns the rule indices of a pair.
inline std::optional<std::array<std::size_t, 2>> subrecord_pair_rule_indices(
    const SubrecordPairConstraint& pair,
    std::span<const SubrecordAuthoringConstraint> rules) noexcept {
  std::optional<std::size_t> first;
  std::optional<std::size_t> second;
  for (std::size_t index = 0; index < rules.size(); ++index) {
    if (rules[index].signature == pair.subrecord) first = index;
    if (rules[index].signature == pair.partner) second = index;
  }
  if (!first.has_value() || !second.has_value()) return std::nullopt;
  return std::array{*first, *second};
}

// Constraint: counts must be indexed like rules; returns the first pair whose counts differ.
inline std::optional<SubrecordPairConstraint> mismatched_subrecord_pair(
    Signature record,
    std::span<const SubrecordAuthoringConstraint> rules,
    std::span<const std::size_t> counts) noexcept {
  for (const auto& pair : generated_subrecord_pairs()) {
    if (pair.record != record) continue;
    const auto indices = subrecord_pair_rule_indices(pair, rules);
    if (!indices.has_value() || (*indices)[0] >= counts.size() ||
        (*indices)[1] >= counts.size()) {
      continue;
    }
    if (counts[(*indices)[0]] != counts[(*indices)[1]]) return pair;
  }
  return std::nullopt;
}

// Constraint: before and after must be indexed like rules.
inline std::optional<SubrecordPairConstraint> worsened_subrecord_pair(
    Signature record,
    std::span<const SubrecordAuthoringConstraint> rules,
    std::span<const std::size_t> before,
    std::span<const std::size_t> after) noexcept {
  for (const auto& pair : generated_subrecord_pairs()) {
    if (pair.record != record) continue;
    const auto indices = subrecord_pair_rule_indices(pair, rules);
    if (!indices.has_value() || (*indices)[0] >= after.size() ||
        (*indices)[1] >= after.size() || (*indices)[0] >= before.size() ||
        (*indices)[1] >= before.size()) {
      continue;
    }
    const auto distance = [](std::size_t lhs, std::size_t rhs) noexcept {
      return lhs > rhs ? lhs - rhs : rhs - lhs;
    };
    const auto before_distance = distance(before[(*indices)[0]], before[(*indices)[1]]);
    const auto after_distance = distance(after[(*indices)[0]], after[(*indices)[1]]);
    if (after_distance > before_distance) return pair;
  }
  return std::nullopt;
}

inline bool authoring_run_restart(Signature record,
                                  std::span<const SubrecordAuthoringConstraint> rules,
                                  std::size_t index,
                                  std::size_t last,
                                  std::optional<std::size_t> before_last) noexcept {
  if (index >= rules.size() || last >= rules.size() || index >= last) return false;
  const auto current = rules[index].signature;
  const auto previous = rules[last].signature;
  if (record == Signature::from_string("ARMO")) {
    return current == Signature::from_string("INDX") && previous == Signature::from_string("MODL");
  }
  if (record == Signature::from_string("ARMA")) {
    return current == Signature::from_string("BSMP") &&
           (previous == Signature::from_string("BSMB") || previous == Signature::from_string("BSMS"));
  }
  if (record == Signature::from_string("HDPT")) {
    return current == Signature::from_string("NAM0") && previous == Signature::from_string("NAM1");
  }
  if (record == Signature::from_string("FURN")) {
    return current == Signature::from_string("ENAM") && previous == Signature::from_string("NAM0") &&
           before_last && *before_last < rules.size() && rules[*before_last].signature == current;
  }
  return false;
}

inline bool authoring_block_member_restart(Signature record,
                                           std::span<const SubrecordAuthoringConstraint> rules,
                                           std::size_t index,
                                           std::size_t last) noexcept {
  if (index >= rules.size() || last >= rules.size() || index >= last) return false;
  const auto group = subrecord_group_for_member(record, rules[index].signature);
  if (!group || group->block.closer == Signature{} || group->count_subrecord == Signature{}) {
    return false;
  }
  for (std::size_t at = 0; at < rules.size(); ++at) {
    if (rules[at].signature == group->count_subrecord) return index < at && at <= last;
  }
  return false;
}

}  // namespace fo4::schema
