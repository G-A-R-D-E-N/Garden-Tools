#include "fo4/core/signature.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"

#include "../placed_reference_copy_internal.hpp"

#include <cmath>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// --- merged from cell/cell_cleanup.cpp ---
namespace fo4::forms {
namespace {

// Constraint: DATA rotation is radians, so a whole-unit step would merge references about 28 degrees apart.
constexpr float k_rotation_steps_per_radian = 100.0f;

struct DedupeToken {
  std::string base;
  float scale;
  float x;
  float y;
  float z;
  float rx;
  float ry;
  float rz;
  auto operator<=>(const DedupeToken&) const = default;
};

std::string base_key(const fo4::env::Environment& env, const std::optional<FormKey>& base, bool by_model) {
  const auto* record = base ? env.winner(*base) : nullptr;
  if (record == nullptr) return {};
  if (by_model) {
    if (const auto model = fo4::env::primary_model_path(*record)) return std::string(*model);
  }
  const auto editor_id = env.metadata(*record).editor_id;
  return editor_id ? std::string(*editor_id) : base->to_string();
}

DedupeToken dedupe_token(const fo4::env::Environment& env,
                         const fo4::env::PlacedReferenceData& data,
                         bool by_model) {
  const auto position = data.position.value_or(fo4::env::Vec3{});
  const auto rotation = data.rotation.value_or(fo4::env::Vec3{});
  return {base_key(env, data.base, by_model), data.scale.value_or(1.0f),
          std::nearbyint(position[0]), std::nearbyint(position[1]), std::nearbyint(position[2]),
          std::nearbyint(rotation[0] * k_rotation_steps_per_radian),
          std::nearbyint(rotation[1] * k_rotation_steps_per_radian),
          std::nearbyint(rotation[2] * k_rotation_steps_per_radian)};
}

bool is_special(const fo4::env::Environment& env,
                const fo4::env::RecordRef& ref,
                const fo4::env::PlacedReferenceData& data) {
  const auto editor_id = env.metadata(ref).editor_id;
  return (editor_id && !editor_id->empty()) || data.scripts.has_value() ||
         data.enable_parent.has_value() || data.teleport.has_value() ||
         !data.linked_references.empty() || !data.patrols.empty() || !data.activate_parents.empty() ||
         data.activate_parent_flags.has_value();
}

bool accepted_delete(DeleteStatus status) {
  return status == DeleteStatus::deleted || status == DeleteStatus::marked_deleted ||
         status == DeleteStatus::already_deleted;
}

}

CleanupPlan plan_cell_cleanup(const fo4::env::Environment& env,
                              const FormKey& cell,
                              CleanupMode mode,
                              std::size_t max_count,
                              bool by_model) {
  CleanupPlan plan;
  plan.cell = cell;
  const auto* winner = env.winner(cell);
  if (winner == nullptr) {
    plan.status = CleanupPlanStatus::cell_missing;
    return plan;
  }
  if (winner->record->header.signature != sig_cell) {
    plan.status = CleanupPlanStatus::not_a_cell;
    return plan;
  }
  if (winner->record->header.flags.is_deleted()) {
    plan.status = CleanupPlanStatus::cell_deleted;
    return plan;
  }
  plan.status = CleanupPlanStatus::planned;

  const auto children = env.cell_children(cell);
  if (mode == CleanupMode::excess) {
    std::size_t kept = 0;
    for (const auto& child : children) {
      const auto& record = *child.ref->record;
      if (record.header.signature != sig_refr) continue;
      if (record.header.flags.is_persistent()) continue;
      if (kept++ < max_count) continue;
      plan.entries.push_back({record.form_key, {}, CleanupReason::excess});
    }
    return plan;
  }

  struct Kept {
    FormKey reference;
    bool special;
  };
  std::map<DedupeToken, Kept> seen;
  for (const auto& child : children) {
    const auto& ref = *child.ref;
    if (ref.record->header.signature != sig_refr) continue;
    const auto& key = ref.record->form_key;
    const auto data = fo4::env::decode_placed_reference(env, ref);
    const bool special = is_special(env, ref, data);
    const auto [slot, inserted] =
        seen.try_emplace(dedupe_token(env, data, by_model), Kept{key, special});
    if (inserted) continue;
    auto& existing = slot->second;
    if (existing.special && special) continue;
    if (existing.special) {
      plan.entries.push_back({key, existing.reference, CleanupReason::duplicate_of_special});
      continue;
    }
    if (special) {
      plan.entries.push_back({existing.reference, key, CleanupReason::duplicate_of_special});
      existing = Kept{key, true};
      continue;
    }
    plan.entries.push_back({key, existing.reference, CleanupReason::duplicate});
  }
  return plan;
}

CleanupApplyResult apply_cell_cleanup(Plugin& patch,
                                      const fo4::env::Environment& env,
                                      const CleanupPlan& plan) {
  CleanupApplyResult result;
  if (plan.status != CleanupPlanStatus::planned) return result;

  auto next = patch;
  bool accepted = true;
  for (const auto& entry : plan.entries) {
    const auto status = delete_placed_reference(next, env, entry.reference).status;
    result.entry_status.push_back(status);
    accepted = accepted && accepted_delete(status);
  }
  if (!accepted) return result;

  if (!plan.entries.empty()) {
    next.original_range.clear();
    patch = std::move(next);
  }
  result.status = CleanupApplyStatus::applied;
  return result;
}

}


// --- merged from cell/cell_override.cpp ---
namespace fo4::forms {
namespace {

constexpr float k_no_water_height = 2147483648.0f;

void drop_no_water_height(Record& record) {
  for (auto it = record.subrecords.begin(); it != record.subrecords.end(); ++it) {
    if (it->signature != sig_xclw || it->data.size() != sizeof(float)) continue;
    float value = 0.0f;
    std::memcpy(&value, it->data.data(), sizeof(float));
    if (value < k_no_water_height) continue;
    record.subrecords.erase(it);
    return;
  }
}

}

CellOverrideStatus copy_cell_as_override(Plugin& patch, const Plugin& source, const FormKey& cell) {
  const auto located = detail::locate_record(source, cell);
  if (located.record == nullptr) return CellOverrideStatus::source_missing;
  if (located.record->header.signature != sig_cell) return CellOverrideStatus::not_a_cell;

  const auto source_context = plugin_form_id_context(source);
  auto next = patch;
  assign_record_form_keys(next);
  if (find_record(next, cell) != nullptr) return CellOverrideStatus::already_exists;

  std::optional<FormKey> world;
  detail::RecordLocation source_world;
  for (std::size_t index = 0; index < located.path.size(); ++index) {
    if (located.path[index]->header.group_type !=
        static_cast<std::int32_t>(GroupType::world_children)) {
      continue;
    }
    const RawFormId world_raw{located.path[index]->header.label_as_u32()};
    if (world_raw.is_null()) throw CellError("null worldspace label");
    world = resolve_plugin_form_id(world_raw, source_context);
    source_world = detail::locate_record(source, *world);
    if (source_world.record == nullptr || source_world.record->header.signature != sig_wrld) {
      throw CellError("source worldspace record missing");
    }
    if (source_world.path.size() != index || source_world.path.front() != located.path.front()) {
      throw CellError("source worldspace containment mismatch");
    }
    break;
  }

  std::set<PluginKey> required_owners;
  if (!cell.owner().empty()) required_owners.insert(cell.owner());
  if (world.has_value() && !world->owner().empty()) required_owners.insert(world->owner());
  for (const auto* group : located.path) {
    detail::collect_group_label_owner(*group, source_context, required_owners);
  }
  detail::collect_record_link_owners(source, *located.record, required_owners);
  if (world.has_value()) {
    detail::collect_record_link_owners(source, *source_world.record, required_owners);
  }
  detail::add_missing_masters(next, source, required_owners);

  const auto destination_context = plugin_form_id_context(next);
  if (world.has_value()) {
    detail::validate_destination_record_path(next, *world, sig_wrld, source_world.path,
                                             source_context, destination_context, "WRLD");
    auto* world_parent = detail::ensure_group_path(next, source_world.path, source_context,
                                                   destination_context);
    if (find_record(next, *world) == nullptr) {
      world_parent->children.emplace_back(detail::copy_record_for_destination(
          *source_world.record, *world, source, next));
    }
  }

  auto* cell_parent = detail::ensure_group_path(next, located.path, source_context,
                                                destination_context);
  auto copied = detail::copy_record_for_destination(*located.record, cell, source, next);
  drop_no_water_height(copied);
  cell_parent->children.emplace_back(std::move(copied));

  next.original_range.clear();
  next.original_structure_fingerprint = 0;
  patch = std::move(next);
  return CellOverrideStatus::inserted;
}

}
