#include "fo4/forms/cell_edit.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <utility>

namespace fo4::forms {
namespace {

using fo4::detail::find_mutable_location;
using fo4::detail::is_interior_cell;

bool ensure_target_cell(Plugin& next, const fo4::env::Environment& env, const FormKey& cell) {
  if (const auto* local = find_record(next, cell)) {
    return local->header.signature == sig_cell && !local->header.flags.is_deleted();
  }
  const auto* winner = env.winner(cell);
  if (winner == nullptr || winner->record->header.signature != sig_cell ||
      winner->record->header.flags.is_deleted()) {
    return false;
  }
  return copy_cell_as_override(next, env.plugin(winner->plugin), cell) == CellOverrideStatus::inserted;
}

std::optional<FormKey> worldspace_of(const Plugin& plugin, const FormKey& cell) {
  const auto located = detail::locate_record(plugin, cell);
  for (const auto* group : located.path) {
    if (group->header.group_type != static_cast<std::int32_t>(GroupType::world_children)) continue;
    return resolve_plugin_form_id(RawFormId{group->header.label_as_u32()}, plugin_form_id_context(plugin));
  }
  return std::nullopt;
}

std::optional<FormKey> persistent_world_cell(Plugin& next, const fo4::env::Environment& env, const FormKey& world) {
  if (const auto* local = find_persistent_exterior_cell(next, world)) return local->form_key;
  if (const auto* top = env.worldspace_top_cell(world)) {
    const auto metadata = env.metadata(*top);
    if (metadata.deleted) return std::nullopt;
    copy_cell_as_override(next, env.plugin(top->plugin), metadata.form_key);
    return metadata.form_key;
  }
  return create_worldspace_persistent_cell(next, world, 0);
}

std::optional<FormKey> resolve_paste_target_cell(Plugin& next,
                                                 const fo4::env::Environment& env,
                                                 const FormKey& requested_cell,
                                                 bool persistent,
                                                 bool& out_interior) {
  if (!ensure_target_cell(next, env, requested_cell)) return std::nullopt;
  const auto* target_record = find_record(next, requested_cell);
  out_interior = target_record != nullptr && is_interior_cell(*target_record);
  if (out_interior || !persistent) return requested_cell;
  const auto world = worldspace_of(next, requested_cell);
  if (!world) return std::nullopt;
  return persistent_world_cell(next, env, *world);
}

std::optional<FormKey> insert_pasted_record(Plugin& next,
                                            const Plugin& source,
                                            const Record& record,
                                            const FormKey& cell,
                                            bool persistent) {
  std::set<PluginKey> owners;
  detail::collect_record_link_owners(source, record, owners);
  owners.erase(next.key);
  detail::add_missing_masters(next, source, owners);

  const auto context = plugin_form_id_context(next);
  auto target = find_mutable_location(next, cell);
  if (!target) return std::nullopt;
  const auto label = encode_plugin_record_id(cell, context).value();
  auto* children = detail::ensure_cell_children_group(
      *target->path.back(), detail::group_header(GroupType::cell_children, label), cell, context, context);
  const auto bucket_type = persistent ? GroupType::cell_persistent_children : GroupType::cell_temporary_children;
  auto* bucket = detail::ensure_reference_bucket(
      *children, detail::group_header(bucket_type, label), context, context);

  const auto key = reserve_local_form_key(next);
  auto copied = detail::copy_record_for_destination(record, key, source, next);
  copied.form_key = key;
  bucket->children.emplace_back(std::move(copied));
  next.original_structure_fingerprint = 0;
  return key;
}

}

PasteResult paste_placed_reference(Plugin& patch,
                                   const fo4::env::Environment& env,
                                   const FormKey& reference,
                                   const PasteOptions& options) {
  const auto* local = find_record(patch, reference);
  const auto* winner = env.winner(reference);
  if (local == nullptr && winner == nullptr) return {PasteStatus::reference_missing, {}};
  const auto& source_record = local != nullptr ? *local : *winner->record;
  if (source_record.header.flags.is_deleted()) return {PasteStatus::reference_deleted, {}};
  if (!is_placed_reference_signature(source_record.header.signature)) {
    return {PasteStatus::unsupported_signature, {}};
  }

  const auto patch_copy = local != nullptr ? std::optional<Plugin>{patch} : std::nullopt;
  const auto& source = patch_copy ? *patch_copy : env.plugin(winner->plugin);
  const auto* record = find_record(source, reference);
  if (record == nullptr) return {PasteStatus::reference_missing, {}};
  require_decodable(*record);

  auto next = patch;
  assign_record_form_keys(next);
  const bool persistent = record->header.flags.is_persistent();
  bool interior = false;
  const auto cell = resolve_paste_target_cell(next, env, options.target_cell, persistent, interior);
  if (!cell) return {PasteStatus::target_cell_missing, {}};
  const auto key = insert_pasted_record(next, source, *record, *cell, persistent);
  if (!key) return {PasteStatus::target_cell_missing, {}};

  if (!set_placed_reference_editor_id(next, *key, "") ||
      !set_placed_reference_transform(next, *key, options.transform)) {
    return {PasteStatus::reference_missing, {}};
  }
  if (!interior && !persistent && !detail::ensure_persistence_target_cell(next, env, *key, false)) {
    return {PasteStatus::outside_worldspace, {}};
  }
  const auto moved = move_placed_reference(next, *key, options.transform);
  if (moved == PlacedReferenceMoveStatus::target_cell_missing) return {PasteStatus::outside_worldspace, {}};
  if (moved == PlacedReferenceMoveStatus::reference_missing) return {PasteStatus::reference_missing, {}};

  next.original_range.clear();
  patch = std::move(next);
  return {PasteStatus::pasted, *key};
}

}
