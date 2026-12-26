#include "fo4/environment/placed.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/scalar.hpp"
#include "record_reader.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

constexpr std::int32_t k_minutes_per_day = 1440;
constexpr std::uint8_t k_compare_shift = 5;
constexpr std::uint8_t k_compare_mask = 0x7u;
constexpr std::int8_t k_min_clock_month = 1;
constexpr std::int8_t k_max_month = 12;
constexpr std::int8_t k_max_weekday = 6;
constexpr std::int8_t k_max_date = 31;
constexpr std::int8_t k_weekdays = 7;
constexpr std::int8_t k_weekend = 8;
constexpr std::int8_t k_monday_wednesday_friday = 9;
constexpr std::int8_t k_tuesday_thursday = 10;

bool clock_in_domain(std::int8_t value, std::int8_t lowest, std::int8_t highest) {
  return value >= lowest && value <= highest;
}

bool clock_valid(const ScheduleClock& clock) {
  return clock.minute_of_day >= 0 && clock.minute_of_day < k_minutes_per_day &&
         clock_in_domain(clock.month, k_min_clock_month, k_max_month) &&
         clock_in_domain(clock.weekday, 0, k_max_weekday) && clock_in_domain(clock.date, 0, k_max_date) &&
         clock_in_domain(clock.previous_month, k_min_clock_month, k_max_month) &&
         clock_in_domain(clock.previous_weekday, 0, k_max_weekday) &&
         clock_in_domain(clock.previous_date, 0, k_max_date);
}

bool field_matches(std::int8_t field, std::int8_t value) {
  return field == -1 || field == value;
}

bool zero_or_field_matches(std::int8_t field, std::int8_t value) {
  return field == 0 || field_matches(field, value);
}

bool weekday_matches(std::int8_t field, std::int8_t day) {
  switch (field) {
    case k_weekdays: return day >= 1 && day <= 5;
    case k_weekend: return day == 0 || day == 6;
    case k_monday_wednesday_friday: return day == 1 || day == 3 || day == 5;
    case k_tuesday_thursday: return day == 2 || day == 4;
    default: return field_matches(field, day);
  }
}

bool is_any(std::int8_t field) {
  return field == 0 || field == -1;
}

bool calendar_matches(const PackageScheduleFields& schedule, const ScheduleClock& clock, bool crosses_midnight) {
  const std::int8_t prior_month =
      clock.month == k_min_clock_month ? k_max_month : static_cast<std::int8_t>(clock.month - 1);
  const bool month_ok = zero_or_field_matches(schedule.month, clock.month) ||
                        (crosses_midnight && schedule.month == prior_month);
  const bool weekday_ok = weekday_matches(schedule.weekday, clock.weekday) ||
                          (crosses_midnight && weekday_matches(schedule.weekday, clock.previous_weekday));
  const bool date_ok = zero_or_field_matches(schedule.date, clock.date) ||
                       (crosses_midnight && schedule.date == clock.previous_date);
  return month_ok && weekday_ok && date_ok;
}

bool calendar_is_wildcard(const PackageScheduleFields& schedule) {
  return is_any(schedule.month) && schedule.weekday == -1 && is_any(schedule.date);
}

double stored_float(std::uint32_t raw) {
  float value = 0.0f;
  static_assert(sizeof(value) == sizeof(raw));
  std::memcpy(&value, &raw, sizeof(value));
  return static_cast<double>(value);
}

ConditionVerdict verdict_of(bool value) {
  return value ? ConditionVerdict::true_value : ConditionVerdict::false_value;
}

ConditionVerdict compare_row(const ConditionRow& row, const ConditionValue& value) {
  if (!value.known) return ConditionVerdict::unevaluable;
  if (value.resolved_run_on != row.run_on || value.resolved_reference != row.reference) {
    return ConditionVerdict::unevaluable;
  }
  double rhs = stored_float(row.comparison_raw);
  if ((row.flags_byte & fo4::k_ctda_flag_use_global) != 0) {
    if (!value.global_known) return ConditionVerdict::unevaluable;
    rhs = value.global_value;
  }
  const double lhs = value.value;
  switch ((row.flags_byte >> k_compare_shift) & k_compare_mask) {
    case 0: return verdict_of(lhs == rhs);
    case 1: return verdict_of(lhs != rhs);
    case 2: return verdict_of(lhs > rhs);
    case 3: return verdict_of(lhs >= rhs);
    case 4: return verdict_of(lhs < rhs);
    case 5: return verdict_of(lhs <= rhs);
    default: return ConditionVerdict::unevaluable;
  }
}

}

ScheduleWindow schedule_window(const PackageScheduleFields& schedule, const ScheduleClock& clock) {
  ScheduleWindow out;
  if (schedule.hour == -1) {
    if (calendar_is_wildcard(schedule)) {
      out.evaluable = true;
      out.in_window = true;
      return out;
    }
    if (!clock_valid(clock)) return out;
    out.evaluable = true;
    out.in_window = calendar_matches(schedule, clock, false);
    return out;
  }
  const bool hour_ok = schedule.hour >= 0 && schedule.hour <= 23;
  const bool minute_ok = schedule.minute >= 0 && schedule.minute <= 59;
  const bool duration_ok =
      schedule.duration_minutes <= static_cast<std::uint32_t>(k_minutes_per_day);
  if (!hour_ok || !minute_ok || !duration_ok || !clock_valid(clock)) return out;
  out.evaluable = true;

  const std::int32_t start = schedule.hour * 60 + schedule.minute;
  const auto duration = static_cast<std::int32_t>(schedule.duration_minutes);
  out.start_minute = start;
  out.end_minute = (start + duration) % k_minutes_per_day;

  std::int32_t elapsed = clock.minute_of_day - start;
  if (elapsed < 0) elapsed += k_minutes_per_day;
  const bool crosses_midnight = start + duration > k_minutes_per_day;
  if (calendar_matches(schedule, clock, crosses_midnight) && (elapsed < duration || elapsed == 0)) {
    out.in_window = true;
    out.minutes_remaining = duration - elapsed;
  }
  return out;
}

ConditionEvaluation evaluate_conditions(std::span<const ConditionRow> rows, std::span<const ConditionValue> values) {
  ConditionEvaluation out;
  out.rows_evaluated = rows.size();
  const ConditionValue missing{};

  bool any_false_group = false;
  bool any_unknown_group = false;
  bool group_true = false;
  bool group_unknown = false;
  std::size_t group_first_unknown = 0;
  std::uint16_t group_function = 0;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const ConditionValue& value = i < values.size() ? values[i] : missing;
    const ConditionVerdict verdict = compare_row(rows[i], value);
    if (verdict == ConditionVerdict::true_value) {
      group_true = true;
    } else if (verdict == ConditionVerdict::unevaluable && !group_unknown) {
      group_unknown = true;
      group_first_unknown = i;
      group_function = rows[i].function;
    }
    const bool closes_group = (rows[i].flags_byte & fo4::k_ctda_flag_or) == 0 || i + 1 == rows.size();
    if (closes_group) {
      if (!group_true) {
        if (group_unknown) {
          if (!any_unknown_group) {
            any_unknown_group = true;
            out.first_unevaluable_row = group_first_unknown;
            out.first_unevaluable_function = group_function;
          }
        } else {
          any_false_group = true;
        }
      }
      group_true = false;
      group_unknown = false;
    }
  }

  if (any_false_group) {
    out.verdict = ConditionVerdict::false_value;
  } else if (any_unknown_group) {
    out.verdict = ConditionVerdict::unevaluable;
  } else {
    out.verdict = ConditionVerdict::true_value;
  }
  if (out.verdict != ConditionVerdict::unevaluable) {
    out.first_unevaluable_row = 0;
    out.first_unevaluable_function = 0;
  }
  return out;
}

PackageSelection select_package(std::span<const PackageCandidate> candidates,
                                const ScheduleClock& clock,
                                std::int32_t forced_index) {
  if (forced_index < -1 || (forced_index >= 0 && static_cast<std::size_t>(forced_index) >= candidates.size())) {
    throw std::out_of_range("forced index is out of range");
  }
  PackageSelection out;
  out.reasons.assign(candidates.size(), CandidateReason::not_reached);
  if (forced_index >= 0) {
    for (std::size_t i = 0; i < candidates.size(); ++i) {
      out.reasons[i] = static_cast<std::int32_t>(i) == forced_index ? CandidateReason::forced : CandidateReason::overridden;
    }
    out.status = SelectionStatus::selected;
    out.selected_index = forced_index;
    return out;
  }

  for (std::size_t i = 0; i < candidates.size(); ++i) {
    const PackageCandidate& candidate = candidates[i];
    const ScheduleWindow window = schedule_window(candidate.schedule, clock);
    if (!window.evaluable) {
      out.reasons[i] = CandidateReason::schedule_unevaluable;
      out.status = SelectionStatus::undecided;
      out.blocking_index = static_cast<std::int32_t>(i);
      return out;
    }
    if (!window.in_window) {
      out.reasons[i] = CandidateReason::schedule_outside_window;
      continue;
    }
    const ConditionEvaluation evaluation = evaluate_conditions(candidate.conditions, candidate.values);
    if (evaluation.verdict == ConditionVerdict::unevaluable) {
      out.reasons[i] = CandidateReason::condition_unevaluable;
      out.status = SelectionStatus::undecided;
      out.blocking_index = static_cast<std::int32_t>(i);
      return out;
    }
    if (evaluation.verdict == ConditionVerdict::false_value) {
      out.reasons[i] = CandidateReason::condition_false;
      continue;
    }
    out.reasons[i] = CandidateReason::selected;
    out.status = SelectionStatus::selected;
    out.selected_index = static_cast<std::int32_t>(i);
    return out;
  }
  out.status = SelectionStatus::none_eligible;
  return out;
}

}

namespace fo4::env {
namespace {

void put32(std::vector<std::byte>& out, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<std::byte>((value >> shift) & 0xFFu));
}

std::vector<std::byte> bytes(std::initializer_list<std::uint8_t> list) {
  std::vector<std::byte> out;
  for (const auto value : list) out.push_back(static_cast<std::byte>(value));
  return out;
}

struct BoolInput {
  std::uint8_t id;
  bool value;
  const char* label;
};

}

const char* travel_package_status_message(TravelPackageStatus status) {
  switch (status) {
    case TravelPackageStatus::created: return "created";
    case TravelPackageStatus::invalid_editor_id: return "Editor ID is not valid for this record";
    case TravelPackageStatus::location_unsupported:
      return "location type must be reference, cell, near package start, near editor location or near self";
    case TravelPackageStatus::location_form_missing: return "this location type needs a form";
    case TravelPackageStatus::location_form_unexpected: return "this location type takes no form";
    case TravelPackageStatus::speed_invalid: return "speed must be walk, jog, run or fast_walk";
    case TravelPackageStatus::form_unresolvable: return "location form cannot be encoded in this plugin";
  }
  return "unknown status";
}

TravelPackageResult create_travel_package(Plugin& plugin,
                                          std::string_view editor_id,
                                          const TravelPackageOptions& options) {
  using Type = PackageLocationType;
  if (editor_id.empty() || editor_id.find('\0') != std::string_view::npos) {
    return {TravelPackageStatus::invalid_editor_id, {}};
  }
  const bool needs_form = options.location_type == Type::near_reference || options.location_type == Type::in_cell;
  const bool no_form = options.location_type == Type::near_package_start ||
                       options.location_type == Type::near_editor_location || options.location_type == Type::near_self;
  if (!needs_form && !no_form) return {TravelPackageStatus::location_unsupported, {}};
  if (needs_form && !options.location_form.has_value()) return {TravelPackageStatus::location_form_missing, {}};
  if (no_form && options.location_form.has_value()) return {TravelPackageStatus::location_form_unexpected, {}};
  if (options.preferred_speed > 3) return {TravelPackageStatus::speed_invalid, {}};

  std::uint32_t location_value = 0;
  if (needs_form) {
    try {
      location_value = encode_plugin_form_id(*options.location_form, plugin_form_id_context(plugin)).value();
    } catch (const FormIdError&) {
      return {TravelPackageStatus::form_unresolvable, {}};
    }
  }

  std::array<BoolInput, 3> flags{{{3, options.prefer_preferred_path, "Prefer Preferred Path?"},
                                  {5, options.use_soft_radius, "Use \"soft radius\"?"},
                                  {7, options.ignore_marker_orientation, "Ignore marker orientation?"}}};

  std::vector<Subrecord> subs;
  const auto add = [&subs](const char (&tag)[5], std::vector<std::byte> data) {
    subs.push_back(Subrecord{sig(tag), std::move(data), false});
  };

  add("EDID", encode_zstring(editor_id));
  add("PKDT", bytes({0, 0, 0, 0, 0x12, 0, options.preferred_speed, 0, 0, 0, 0, 0}));
  add("PSDT", bytes({0, 0xFF, 0, 0xFF, 0xFF, 0, 0, 0, 0, 0, 0, 0}));
  std::vector<std::byte> counter;
  put32(counter, 4);
  put32(counter, 0);
  put32(counter, 1);
  add("PKCU", std::move(counter));

  add("ANAM", encode_zstring("Location"));
  std::vector<std::byte> location;
  put32(location, static_cast<std::uint32_t>(options.location_type));
  put32(location, location_value);
  put32(location, static_cast<std::uint32_t>(options.radius));
  put32(location, 0);
  add("PLDT", std::move(location));
  for (const auto& flag : flags) {
    add("ANAM", encode_zstring("Bool"));
    add("CNAM", bytes({static_cast<std::uint8_t>(flag.value ? 1 : 0)}));
  }
  add("UNAM", bytes({1}));
  for (const auto& flag : flags) add("UNAM", bytes({flag.id}));
  add("XNAM", bytes({8}));

  add("ANAM", encode_zstring("Sequence"));
  add("CITC", bytes({0, 0, 0, 0}));
  add("PRCB", bytes({1, 0, 0, 0, 0, 0, 0, 0}));
  add("ANAM", encode_zstring("Procedure"));
  add("CITC", bytes({0, 0, 0, 0}));
  add("PNAM", encode_zstring("Travel"));
  add("FNAM", bytes({1, 0, 0, 0}));
  for (const std::uint8_t id : std::initializer_list<std::uint8_t>{1, 0xFF, 3, 5, 7, 0xFF, 0xFF, 0xFF}) add("PKC2", bytes({id}));

  const auto name = [&add](std::uint8_t id, std::string_view label) {
    add("UNAM", bytes({id}));
    add("BNAM", encode_zstring(label));
    add("PNAM", bytes({1, 0, 0, 0}));
  };
  name(1, "Place to Travel");
  for (const auto& flag : flags) name(flag.id, flag.label);

  for (const char* marker : {"POBA", "POEA", "POCA"}) {
    subs.push_back(Subrecord{Signature{marker[0], marker[1], marker[2], marker[3]}, {}, false});
    add("INAM", bytes({0, 0, 0, 0}));
    add("PDTO", bytes({0, 0, 0, 0, 0, 0, 0, 0}));
  }

  const auto key = create_local_record(plugin, sig("PACK"), std::move(subs));
  return {TravelPackageStatus::created, key};
}

}

namespace fo4::env {
namespace {

using detail::Reader;
constexpr std::uint8_t max_input_id = 0xFE;
constexpr std::size_t input_id_count = 0xFF;

std::vector<std::byte> tree_dword(std::uint32_t value) {
  std::vector<std::byte> out(4, std::byte{0});
  std::memcpy(out.data(), &value, 4);
  return out;
}

void write_dword(std::vector<std::byte>& data, std::size_t offset, std::uint32_t value) {
  if (offset + 4 > data.size()) return;
  for (std::size_t i = 0; i < 4; ++i) {
    data[offset + i] = std::byte{static_cast<std::uint8_t>(value >> (8 * i))};
  }
}

using fo4::binary::checked::read_u32;

std::optional<std::size_t> pkcu_index(const Record& record) {
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    if (record.subrecords[index].signature == sig("PKCU") && record.subrecords[index].data.size() == 12) {
      return index;
    }
  }
  return std::nullopt;
}

std::optional<std::size_t> parent_of(const PackageProcedureTree& tree, std::size_t node) {
  for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
    for (const auto child : tree.nodes[index].children) {
      if (child == node) return index;
    }
  }
  return std::nullopt;
}

std::size_t node_depth(const PackageProcedureTree& tree, std::size_t node) {
  std::size_t depth = 0;
  auto current = parent_of(tree, node);
  while (current) {
    ++depth;
    current = parent_of(tree, *current);
  }
  return depth;
}

bool read_leaf_input_ids(const Record& record, const PackageProcedureNode& node, std::vector<std::uint8_t>& ids) {
  ids.clear();
  if (node.opaque_begin > node.opaque_end || node.opaque_end > record.subrecords.size()) return false;
  for (std::size_t at = node.opaque_begin; at < node.opaque_end; ++at) {
    const auto& sub = record.subrecords[at];
    if (sub.signature == sig("FNAM") && sub.data.size() == 4) continue;
    if (sub.signature == sig("PKC2") && sub.data.size() == 1) {
      ids.push_back(std::to_integer<std::uint8_t>(sub.data[0]));
      continue;
    }
    return false;
  }
  return true;
}

std::optional<std::uint32_t> location_input_target(const Record& record, const PackageDataInput& input) {
  if (input.value_tag != sig("PLDT") || input.value_index >= record.subrecords.size()) return std::nullopt;
  const auto& data = record.subrecords[input.value_index].data;
  if (data.size() < 8) return std::nullopt;
  if (static_cast<std::int32_t>(read_u32(data, 0)) != 11) return std::nullopt;
  return read_u32(data, 4);
}

struct Rebuild {
  const Record& record;
  const PackageProcedureTree& tree;
  std::size_t synthetic;
  std::optional<std::size_t> skip;
  std::string_view procedure;
  std::vector<Subrecord> out;
  std::vector<std::uint8_t> synthetic_inputs;
};

std::size_t emit_node(Rebuild& rebuild, std::size_t index) {
  const auto& node = rebuild.tree.nodes[index];
  std::size_t emitted = 0;
  if (index == rebuild.synthetic && is_known_branch(rebuild.procedure)) {
    rebuild.out.push_back(Subrecord{sig("ANAM"), encode_zstring(rebuild.procedure), false});
    rebuild.out.push_back(Subrecord{sig("CITC"), tree_dword(0), false});
    rebuild.out.push_back(Subrecord{sig("PRCB"), std::vector<std::byte>(8, std::byte{0}), false});
    return 1;
  }
  if (index == rebuild.synthetic) {
    rebuild.out.push_back(Subrecord{sig("ANAM"), encode_zstring("Procedure"), false});
    rebuild.out.push_back(Subrecord{sig("CITC"), tree_dword(0), false});
    rebuild.out.push_back(Subrecord{sig("PNAM"), encode_zstring(rebuild.procedure), false});
    for (const auto id : rebuild.synthetic_inputs) {
      rebuild.out.push_back(Subrecord{sig("PKC2"), std::vector<std::byte>{std::byte{id}}, false});
    }
    return 1;
  }
  rebuild.out.push_back(rebuild.record.subrecords[node.begin]);
  for (std::size_t at = node.condition_begin; at < node.condition_end; ++at) {
    rebuild.out.push_back(rebuild.record.subrecords[at]);
  }
  std::size_t flags_begin = node.end;
  if (node.kind == PackageProcedureKind::leaf) {
    rebuild.out.push_back(rebuild.record.subrecords[node.condition_end]);
    for (std::size_t at = node.opaque_begin; at < node.opaque_end; ++at) {
      rebuild.out.push_back(rebuild.record.subrecords[at]);
    }
    flags_begin = node.opaque_end;
  } else {
    Subrecord prcb = rebuild.record.subrecords[node.prcb_index];
    std::size_t children = 0;
    for (const auto child : node.children) {
      if (rebuild.skip && *rebuild.skip == child) continue;
      ++children;
    }
    write_dword(prcb.data, 0, static_cast<std::uint32_t>(children));
    rebuild.out.push_back(std::move(prcb));
    flags_begin = node.children_anchor;
    for (const auto child : node.children) {

      if (child != rebuild.synthetic) flags_begin = rebuild.tree.nodes[child].end;
      if (rebuild.skip && *rebuild.skip == child) continue;
      emitted += emit_node(rebuild, child);
    }
  }
  for (std::size_t at = flags_begin; at < node.end; ++at) {
    rebuild.out.push_back(rebuild.record.subrecords[at]);
  }
  return emitted + 1;
}

void rebuild_into(Record& target, const PackageProcedureTree& tree, Rebuild& rebuild) {
  const auto tree_begin = tree.nodes.front().begin;
  const auto tree_end = tree.nodes.front().end;
  if (tree_begin >= tree_end || tree_end > target.subrecords.size()) {
    throw schema::ScalarError("package procedure tree region is malformed");
  }
  rebuild.out.clear();
  emit_node(rebuild, 0);
  target.subrecords.erase(target.subrecords.begin() + static_cast<std::ptrdiff_t>(tree_begin),
                          target.subrecords.begin() + static_cast<std::ptrdiff_t>(tree_end));
  target.subrecords.insert(target.subrecords.begin() + static_cast<std::ptrdiff_t>(tree_begin),
                           std::make_move_iterator(rebuild.out.begin()),
                           std::make_move_iterator(rebuild.out.end()));
}

void commit_rebuilt(Plugin& plugin, Record& record, Record candidate) {
  if (!decode_package_procedure(candidate).decoded) {
    throw schema::ScalarError("the rebuilt package procedure tree does not decode");
  }
  record = std::move(candidate);
  fo4::detail::mark_record_modified(plugin, record);
}

std::optional<std::size_t> input_block_counter(const Record& record, std::size_t pkcu) {
  for (std::size_t index = pkcu + 1; index < record.subrecords.size(); ++index) {
    if (record.subrecords[index].signature == sig("XNAM") && record.subrecords[index].data.size() == 1) {
      return index;
    }
  }
  return std::nullopt;
}

void erase_dropped_inputs(Record& record, const PackageProcedureTree& tree,
                          const std::array<bool, input_id_count>& drop) {
  std::vector<std::pair<std::size_t, std::size_t>> ranges;
  for (const auto& input : tree.inputs) {
    if (input.index > max_input_id || !drop[input.index]) continue;
    ranges.emplace_back(input.subrecord_begin, input.subrecord_end);
    ranges.emplace_back(input.id_index, input.id_end);
  }
  std::sort(ranges.begin(), ranges.end(),
            [](const std::pair<std::size_t, std::size_t>& left,
               const std::pair<std::size_t, std::size_t>& right) { return left.first > right.first; });
  for (const auto& range : ranges) {
    record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(range.first),
                            record.subrecords.begin() + static_cast<std::ptrdiff_t>(range.second));
  }
}

void reindex_kept_references(Record& record, const PackageProcedureTree& tree, const std::vector<bool>& removed,
                             const std::array<bool, input_id_count>& present,
                             const std::array<bool, input_id_count>& drop,
                             const std::array<std::uint8_t, input_id_count>& mapping) {
  for (const auto& input : tree.inputs) {
    if (input.index > max_input_id || drop[input.index]) continue;
    record.subrecords[input.id_index].data[0] = std::byte{mapping[input.index]};
    const auto target = location_input_target(record, input);
    if (target && *target <= max_input_id && present[*target]) {
      write_dword(record.subrecords[input.value_index].data, 4, mapping[*target]);
    }
  }
  for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
    if (removed[index] || tree.nodes[index].kind != PackageProcedureKind::leaf) continue;
    const auto& node = tree.nodes[index];
    for (std::size_t at = node.opaque_begin; at < node.opaque_end; ++at) {
      auto& sub = record.subrecords[at];
      if (sub.signature != sig("PKC2") || sub.data.size() != 1) continue;
      const auto old = std::to_integer<std::uint8_t>(sub.data[0]);
      if (old <= max_input_id && present[old]) sub.data[0] = std::byte{mapping[old]};
    }
  }
}

bool ensure_default_inputs(Plugin& plugin, Record*& record, const FormKey& record_key,
                           PackageProcedureTree& tree, std::size_t needed,
                           PackageTreeMutationStatus& status) {
  const auto pkcu = pkcu_index(*record);
  if (!pkcu) {
    status = PackageTreeMutationStatus::undecodable;
    return false;
  }
  if (needed <= tree.inputs.size()) return true;
  if (Reader::u32(record->subrecords[*pkcu], 4) != 0) {
    status = PackageTreeMutationStatus::templated_package;
    return false;
  }
  const Record saved = *record;
  const auto saved_range = plugin.original_range;
  const auto missing = needed - tree.inputs.size();
  for (std::size_t slot = 0; slot < missing; ++slot) {
    PackageInputValue value;
    value.kind = PackageInputValueKind::boolean;
    value.boolean = false;
    const auto added = add_package_data_input(plugin, record_key, "Bool", value);
    if (added != PackageInputMutationStatus::updated) {
      *record = saved;
      plugin.original_range = saved_range;
      status = PackageTreeMutationStatus::input_creation_failed;
      return false;
    }
  }
  auto* refreshed = fo4::detail::locate_mutable_record(plugin, record_key);
  if (refreshed == nullptr) {
    *record = saved;
    plugin.original_range = saved_range;
    status = PackageTreeMutationStatus::input_creation_failed;
    return false;
  }
  record = refreshed;
  tree = decode_package_procedure(*record);
  if (!tree.decoded || tree.inputs.size() != needed) {
    *record = saved;
    plugin.original_range = saved_range;
    status = PackageTreeMutationStatus::input_creation_failed;
    return false;
  }
  return true;
}

}

PackageTreeMutationStatus add_package_procedure_node(Plugin& plugin,
                                                     const FormKey& record_key,
                                                     std::size_t parent_index,
                                                     std::string_view procedure,
                                                     std::size_t* out_node_index) {
  if (out_node_index != nullptr) *out_node_index = 0;
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return PackageTreeMutationStatus::record_missing;
  if (record->header.signature != sig("PACK")) return PackageTreeMutationStatus::not_a_package;
  auto tree = decode_package_procedure(*record);
  if (!tree.decoded) return PackageTreeMutationStatus::undecodable;
  if (parent_index >= tree.nodes.size()) return PackageTreeMutationStatus::index_out_of_range;
  if (tree.nodes[parent_index].kind != PackageProcedureKind::container) {
    return PackageTreeMutationStatus::not_a_container;
  }
  const bool branch = is_known_branch(procedure);
  if (!branch && !is_known_procedure(procedure)) return PackageTreeMutationStatus::unknown_procedure;
  if (node_depth(tree, parent_index) + 1 >= package_tree_max_depth) {
    return PackageTreeMutationStatus::tree_full;
  }
  const auto defaults = expected_input_count(procedure);
  const std::size_t needed = defaults.value_or(0);
  const Record before_inputs = *record;
  const auto before_range = plugin.original_range;
  auto status = PackageTreeMutationStatus::updated;
  if (!ensure_default_inputs(plugin, record, record_key, tree, needed, status)) return status;
  std::vector<std::uint8_t> slot_ids;
  slot_ids.reserve(needed);
  for (std::size_t slot = 0; slot < needed; ++slot) slot_ids.push_back(tree.inputs[slot].index);

  auto model = tree;
  const auto added = model.nodes.size();
  PackageProcedureNode node;
  node.kind = branch ? PackageProcedureKind::container : PackageProcedureKind::leaf;
  node.name = std::string{procedure};
  model.nodes.push_back(std::move(node));
  model.nodes[parent_index].children.push_back(added);

  try {
    Record candidate = *record;
    Rebuild rebuild{*record, model, added, std::nullopt, procedure, {}, std::move(slot_ids)};
    rebuild_into(candidate, model, rebuild);
    commit_rebuilt(plugin, *record, std::move(candidate));
  } catch (...) {
    *record = before_inputs;
    plugin.original_range = before_range;
    throw;
  }
  if (out_node_index != nullptr) {
    const auto rebuilt = decode_package_procedure(*record);
    if (rebuilt.decoded && parent_index < rebuilt.nodes.size() && !rebuilt.nodes[parent_index].children.empty()) {
      *out_node_index = rebuilt.nodes[parent_index].children.back();
    }
  }
  return PackageTreeMutationStatus::updated;
}

PackageTreeMutationStatus remove_package_procedure_node(Plugin& plugin,
                                                        const FormKey& record_key,
                                                        std::size_t node_index) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return PackageTreeMutationStatus::record_missing;
  if (record->header.signature != sig("PACK")) return PackageTreeMutationStatus::not_a_package;
  const auto tree = decode_package_procedure(*record);
  if (!tree.decoded) return PackageTreeMutationStatus::undecodable;
  if (node_index >= tree.nodes.size()) return PackageTreeMutationStatus::index_out_of_range;
  const auto parent = parent_of(tree, node_index);
  if (!parent) return PackageTreeMutationStatus::root_node;
  const auto pkcu = pkcu_index(*record);
  if (!pkcu) return PackageTreeMutationStatus::undecodable;

  std::vector<bool> removed(tree.nodes.size(), false);
  std::vector<std::size_t> pending{node_index};
  while (!pending.empty()) {
    const auto current = pending.back();
    pending.pop_back();
    if (removed[current]) continue;
    removed[current] = true;
    pending.insert(pending.end(), tree.nodes[current].children.begin(), tree.nodes[current].children.end());
  }
  std::vector<std::uint8_t> removed_ids;
  for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
    if (!removed[index] || tree.nodes[index].kind != PackageProcedureKind::leaf) continue;
    std::vector<std::uint8_t> ids;
    if (!read_leaf_input_ids(*record, tree.nodes[index], ids)) {
      return PackageTreeMutationStatus::leaf_payload_undetermined;
    }
    removed_ids.insert(removed_ids.end(), ids.begin(), ids.end());
  }
  std::vector<std::uint8_t> remaining_ids;
  for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
    if (removed[index] || tree.nodes[index].kind != PackageProcedureKind::leaf) continue;
    std::vector<std::uint8_t> ids;
    if (!read_leaf_input_ids(*record, tree.nodes[index], ids)) {
      return PackageTreeMutationStatus::leaf_payload_undetermined;
    }
    remaining_ids.insert(remaining_ids.end(), ids.begin(), ids.end());
  }

  std::array<bool, input_id_count> present{};
  for (const auto& input : tree.inputs) {
    if (input.index > max_input_id) return PackageTreeMutationStatus::undecodable;
    if (present[input.index]) return PackageTreeMutationStatus::input_id_conflict;
    present[input.index] = true;
  }
  std::array<bool, input_id_count> drop{};
  for (const auto id : removed_ids) {
    if (id <= max_input_id && present[id]) drop[id] = true;
  }
  for (const auto id : remaining_ids) {
    if (id <= max_input_id) drop[id] = false;
  }
  for (const auto& input : tree.inputs) {
    if (input.index > max_input_id || drop[input.index]) continue;
    const auto target = location_input_target(*record, input);
    if (target && *target <= max_input_id && drop[*target]) {
      return PackageTreeMutationStatus::reference_orphaned;
    }
  }
  bool any_drop = false;
  for (const bool value : drop) any_drop = any_drop || value;

  std::array<std::uint8_t, input_id_count> mapping{};
  std::uint8_t next_id = 0;
  std::size_t kept = 0;
  for (const auto& input : tree.inputs) {
    if (input.index > max_input_id || drop[input.index]) continue;
    mapping[input.index] = next_id++;
    ++kept;
  }

  Record working = *record;
  if (any_drop) reindex_kept_references(working, tree, removed, present, drop, mapping);

  Record candidate = working;
  Rebuild rebuild{working, tree, static_cast<std::size_t>(-1), node_index, {}, {}, {}};
  rebuild_into(candidate, tree, rebuild);
  if (any_drop) {
    erase_dropped_inputs(candidate, tree, drop);
    write_dword(candidate.subrecords[*pkcu].data, 0, static_cast<std::uint32_t>(kept));
    if (const auto counter = input_block_counter(candidate, *pkcu)) {
      candidate.subrecords[*counter].data[0] = std::byte{static_cast<std::uint8_t>(kept <= max_input_id ? kept : 0)};
    }
  }
  commit_rebuilt(plugin, *record, std::move(candidate));
  return PackageTreeMutationStatus::updated;
}

const char* package_tree_mutation_status_message(PackageTreeMutationStatus status) {
  switch (status) {
    case PackageTreeMutationStatus::updated:
      return "package procedure tree updated";
    case PackageTreeMutationStatus::unchanged:
      return "package procedure tree unchanged";
    case PackageTreeMutationStatus::record_missing:
      return "plugin has no such record";
    case PackageTreeMutationStatus::not_a_package:
      return "expected a PACK record";
    case PackageTreeMutationStatus::undecodable:
      return "the procedure tree does not decode";
    case PackageTreeMutationStatus::index_out_of_range:
      return "procedure node index is out of range";
    case PackageTreeMutationStatus::not_a_container:
      return "a procedure can only be added under a branch node";
    case PackageTreeMutationStatus::not_a_leaf:
      return "only leaf procedure nodes can be removed";
    case PackageTreeMutationStatus::root_node:
      return "the root procedure node cannot be removed";
    case PackageTreeMutationStatus::unknown_procedure:
      return "procedure type is not one of the stored names";
    case PackageTreeMutationStatus::leaf_payload_undetermined:
      return "leaf payload has a subrecord that is not a flag or a data input index";
    case PackageTreeMutationStatus::input_id_conflict:
      return "package stores duplicate data input ids";
    case PackageTreeMutationStatus::reference_orphaned:
      return "removal would orphan a data input referenced outside the removed leaf";
    case PackageTreeMutationStatus::templated_package:
      return "a templated package cannot have data inputs created for it";
    case PackageTreeMutationStatus::input_creation_failed:
      return "the default data inputs could not be created";
    case PackageTreeMutationStatus::tree_full:
      return "procedure tree depth limit reached";
  }
  return "unknown package tree status";
}

}
