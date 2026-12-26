#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

enum class DestructibleHeaderStatus {
  updated,
  record_missing,
  record_mismatch,
  header_present,
  header_missing,
  unknown_order,
  too_many_stages,
};

DestructibleHeaderStatus insert_destructible_header(Plugin& plugin, const FormKey& record_key);

DestructibleHeaderStatus remove_destructible_header(Plugin& plugin, const FormKey& record_key);

enum class DestructibleStageMutationStatus {
  updated,
  record_missing,
  record_mismatch,
  header_missing,
  index_out_of_range,
  too_many_stages,
  // Invariant: a stage member after the stage's DSTF belongs to no stage, so the run cannot be
// Constraint: re-cut without guessing where the reader meant it to sit.
  interleaved_stages,
  // Invariant: the DEST stage count is the only owner of the run length; a count that disagrees
// Constraint: with the DSTD runs means the record already reads differently from how it was written.
  malformed_stages,
};

DestructibleStageMutationStatus insert_destructible_stage(Plugin& plugin,
                                                         const FormKey& record_key,
                                                         std::size_t index);

DestructibleStageMutationStatus remove_destructible_stage(Plugin& plugin,
                                                         const FormKey& record_key,
                                                         std::size_t index);

enum class DestructibleStageMemberStatus {
  updated,
  record_missing,
  record_mismatch,
  header_missing,
  stage_index_out_of_range,
  not_optional_member,
  no_default,
  member_present,
  member_absent,
  model_required,
  interleaved_stages,
  malformed_stages,
};

DestructibleStageMemberStatus insert_destructible_stage_member(Plugin& plugin,
                                                               const FormKey& record_key,
                                                               std::size_t stage_index,
                                                               Signature member);

DestructibleStageMemberStatus remove_destructible_stage_member(Plugin& plugin,
                                                               const FormKey& record_key,
                                                               std::size_t stage_index,
                                                               Signature member);

// Invariant: one borrowed view of the whole DEST group. Member payloads point into the plugin's
// Constraint: record storage, so the view stays readable until that plugin is edited; the C ABI hands the same borrowed pointers to its caller.
struct DestructibleGroupMember {
  Signature signature{};
  std::span<const std::byte> data{};
};

struct DestructibleGroupStage {
  std::vector<DestructibleGroupMember> members{};
};

struct DestructibleGroupResistance {
  FormKey damage_type{};
  std::uint32_t value{0};
};

struct DestructibleGroupView {
  std::int32_t health{0};
  std::uint8_t stage_count{0};
  std::uint8_t flags{0};
  std::vector<DestructibleGroupResistance> resistances{};
  std::vector<DestructibleGroupStage> stages{};
};

enum class DestructibleGroupReadStatus {
  present,
  record_missing,
  record_mismatch,
  header_missing,
  interleaved_stages,
  malformed_stages,
};

// Constraint: a refusal leaves out_group untouched, so a caller never sees half a group.
DestructibleGroupReadStatus read_destructible_group(const Plugin& plugin,
                                                    const FormKey& record_key,
                                                    DestructibleGroupView& out_group);

enum class DestructibleEditStatus {
  updated,
  record_missing,
  record_mismatch,
  header_missing,
  index_out_of_range,
  value_out_of_range,
  invalid_link,
  interleaved_stages,
  malformed_stages,
};

enum class DestructibleStageField {
  health_percent,
  index,
  model_damage_stage,
  flags,
  self_damage,
  debris_count,
};

std::optional<std::string> destructible_stage_value(const Plugin& plugin,
                                                    const FormKey& record_key,
                                                    std::size_t stage_index,
                                                    DestructibleStageField field);

// Constraint: a value outside the schema row's range is refused before any byte changes; set_destructible_header writes health and flags together or not at all.
DestructibleEditStatus set_destructible_header(Plugin& plugin,
                                               const FormKey& record_key,
                                               std::int64_t health,
                                               std::int64_t flags);

DestructibleEditStatus set_destructible_stage_value(Plugin& plugin,
                                                    const FormKey& record_key,
                                                    std::size_t stage_index,
                                                    DestructibleStageField field,
                                                    std::int64_t value);

DestructibleEditStatus set_destructible_resistance_value(Plugin& plugin,
                                                         const FormKey& record_key,
                                                         std::size_t index,
                                                         std::int64_t value);

using ForeignSignature = std::function<std::optional<Signature>(const FormKey&)>;

// Constraint: link is LLLLLL:plugin.esp, or a bare hex FormID read against this plugin's master list; an empty or unresolvable link is invalid_link.
// Constraint: when foreign is set, a target owned by another plugin must be answered by it with an allowed damage type.
DestructibleEditStatus set_destructible_resistance_damage_type(Plugin& plugin,
                                                               const FormKey& record_key,
                                                               std::size_t index,
                                                               std::string_view link,
                                                               const ForeignSignature& foreign = {});

}  // namespace fo4

namespace fo4 {

class PlacedReferenceError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class PlacedReferenceKind {
  object,
  npc,
  variant,
};

struct PositionRotation {
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
  float rx{0.0f};
  float ry{0.0f};
  float rz{0.0f};
};

struct PlacedReferenceView {
  const Record* record{nullptr};
  PlacedReferenceKind kind{PlacedReferenceKind::object};
  std::optional<FormKey> base;
  std::string editor_id;
  PositionRotation transform{};
  float scale{1.0f};
  bool persistent{false};
  bool deleted{false};
};

class StaticCollectionError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline constexpr std::size_t k_static_placement_size = 28;

struct StaticPlacementView {
  float x{0.0f};
  float y{0.0f};
  float z{0.0f};
  float rx{0.0f};
  float ry{0.0f};
  float rz{0.0f};
  float scale{0.0f};
};

struct StaticCollectionPartView {
  FormKey static_record;
  std::vector<StaticPlacementView> placements;
};

namespace placed_decode {

std::optional<PlacedReferenceView> decode_placed_reference(
    const Plugin& plugin,
    const Record& record,
    bool persistent = false);

std::vector<StaticCollectionPartView> decode_static_collection_parts(
    const Plugin& plugin,
    const Record& record);

}  // namespace placed_decode
}  // namespace fo4

namespace fo4 {

struct RecordPlacement {
  FormKey parent;
  std::int32_t group_type{0};

  friend bool operator==(const RecordPlacement&, const RecordPlacement&) = default;
};

std::map<FormKey, RecordPlacement> record_placements(const Plugin& plugin);

}  // namespace fo4
