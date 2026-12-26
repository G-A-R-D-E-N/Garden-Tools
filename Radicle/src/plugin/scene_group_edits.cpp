#include "fo4/plugin/vmad_writer.hpp"

#include "fo4/plugin_core/scene_layout.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "scene_writer_internal.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace fo4 {
namespace {

using detail::i32_payload;
using detail::locate_mutable_record;
using detail::mark_record_modified;
using detail::u32_payload;

std::vector<std::byte> u16_payload(std::uint16_t value) {
  return {std::byte{static_cast<std::uint8_t>(value & 0xFFu)},
          std::byte{static_cast<std::uint8_t>((value >> 8) & 0xFFu)}};
}

std::vector<Subrecord> new_phase_subrecords(std::string_view name) {
  return {
      Subrecord{sig("HNAM"), {}, false},
      Subrecord{sig("NAM0"), encode_zstring(name), false},
      Subrecord{sig("NEXT"), {}, false},
      Subrecord{sig("NEXT"), {}, false},
      Subrecord{sig("WNAM"), u32_payload(350), false},
      Subrecord{sig("HNAM"), {}, false},
  };
}

std::vector<Subrecord> new_actor_subrecords() {
  return {
      Subrecord{sig("ALID"), i32_payload(-1), false},
      Subrecord{sig("LNAM"), u32_payload(0), false},
      Subrecord{sig("DNAM"), u32_payload(26), false},
  };
}

std::vector<Subrecord> new_action_subrecords(std::uint16_t type, std::uint32_t index) {
  return {
      Subrecord{sig("ANAM"), u16_payload(type), false},
      Subrecord{sig("ALID"), i32_payload(-1), false},
      Subrecord{sig("INAM"), u32_payload(index), false},
      Subrecord{sig("ANAM"), {}, false},
  };
}

SubrecordGroupMutationStatus insert_at(Plugin& plugin,
                                       Record& record,
                                       std::size_t anchor,
                                       std::vector<Subrecord> added) {
  record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(anchor),
                           std::make_move_iterator(added.begin()),
                           std::make_move_iterator(added.end()));
  mark_record_modified(plugin, record);
  return SubrecordGroupMutationStatus::updated;
}

std::optional<std::int32_t> alias_of(const Subrecord& subrecord) {
  if (subrecord.data.size() != sizeof(std::int32_t)) return std::nullopt;
  std::int32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}

}  // namespace

std::optional<std::size_t> scene_group_count(const Plugin& plugin, const FormKey& scene, ScenePart part) {
  const auto* record = find_record(plugin, scene);
  if (record == nullptr) return std::nullopt;
  const auto layout = detail::checked_scene_layout(*record);
  switch (part) {
    case ScenePart::phase: return layout.phases.size();
    case ScenePart::actor: return layout.actors.size();
    case ScenePart::action: return layout.actions.size();
  }
  return std::nullopt;
}

SubrecordGroupMutationStatus insert_scene_phase(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index,
                                                std::string_view name) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (index > layout.phases.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  const auto count = layout.phases.size();
  const auto references = detail::action_phase_references(*record, layout, count);
  std::vector<std::uint32_t> mapping(count);
  for (std::size_t old = 0; old < count; ++old) {
    mapping[old] = static_cast<std::uint32_t>(old < index ? old : old + 1);
  }
  detail::check_phase_mapping(references, mapping);
  detail::remap_scene_phase_vmad(plugin, *record, mapping);
  detail::remap_phase_references(*record, references, mapping);
  return insert_at(plugin, *record, detail::phase_anchor(layout, *record, index), new_phase_subrecords(name));
}

SubrecordGroupMutationStatus remove_scene_phase(Plugin& plugin, const FormKey& scene, std::size_t index) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (index >= layout.phases.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  const auto count = layout.phases.size();
  const auto references = detail::action_phase_references(*record, layout, count);
  std::vector<std::uint32_t> mapping(count);
  for (std::size_t old = 0; old < count; ++old) {
    if (old < index) {
      mapping[old] = static_cast<std::uint32_t>(old);
    } else if (old == index) {
      mapping[old] = k_scene_phase_removed;
    } else {
      mapping[old] = static_cast<std::uint32_t>(old - 1);
    }
  }
  detail::check_phase_mapping(references, mapping);
  detail::remap_scene_phase_vmad(plugin, *record, mapping);
  detail::remap_phase_references(*record, references, mapping);
  const auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(layout.phases[index].open);
  const auto end = record->subrecords.begin() + static_cast<std::ptrdiff_t>(layout.phases[index].close) + 1;
  record->subrecords.erase(begin, end);
  mark_record_modified(plugin, *record);
  return SubrecordGroupMutationStatus::updated;
}

SubrecordGroupMutationStatus insert_scene_actor(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (index > layout.actors.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  return insert_at(plugin, *record, detail::actor_anchor(layout, *record, index), new_actor_subrecords());
}

SubrecordGroupMutationStatus remove_scene_actor(Plugin& plugin,
                                                const FormKey& scene,
                                                std::size_t index) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (index >= layout.actors.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  const auto alias = alias_of(record->subrecords[layout.actors[index]]);
  const bool shared = std::any_of(layout.actors.begin(), layout.actors.end(), [&](std::size_t other) {
    return other != layout.actors[index] && alias_of(record->subrecords[other]) == alias;
  });
  if (alias && *alias >= 0 && !shared) {
    for (std::size_t action = 0; action < layout.actions.size(); ++action) {
      const auto& span = layout.actions[action];
      for (std::size_t at = span.open + 1; at < span.header_end; ++at) {
        if (record->subrecords[at].signature == sig("ALID") && alias_of(record->subrecords[at]) == alias) {
          throw schema::ScalarError("scene action " + std::to_string(action) +
                                    " references the actor alias this edit removes");
        }
      }
    }
  }
  const auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(layout.actors[index]);
  record->subrecords.erase(begin, begin + 3);
  mark_record_modified(plugin, *record);
  return SubrecordGroupMutationStatus::updated;
}

SubrecordGroupMutationStatus insert_scene_action(Plugin& plugin,
                                                 const FormKey& scene,
                                                 std::size_t index,
                                                 std::uint16_t type) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  if (type >= 7) throw schema::ScalarError("scene action type is not in the stored enum");
  const auto layout = detail::checked_scene_layout(*record);
  if (index > layout.actions.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  const auto base = detail::action_index_base(*record, layout);
  const auto status = insert_at(plugin, *record, detail::action_anchor(layout, *record, index),
                                new_action_subrecords(type, base + static_cast<std::uint32_t>(index)));
  const auto moved = detail::checked_scene_layout(*record);
  detail::renumber_actions(*record, moved, base);
  mark_record_modified(plugin, *record);
  return status;
}

SubrecordGroupMutationStatus remove_scene_action(Plugin& plugin,
                                                 const FormKey& scene,
                                                 std::size_t index) {
  auto* record = locate_mutable_record(plugin, scene);
  if (record == nullptr) return SubrecordGroupMutationStatus::record_missing;
  const auto layout = detail::checked_scene_layout(*record);
  if (index >= layout.actions.size()) return SubrecordGroupMutationStatus::index_out_of_range;
  const auto base = detail::action_index_base(*record, layout);
  const auto begin = record->subrecords.begin() + static_cast<std::ptrdiff_t>(layout.actions[index].open);
  const auto end = record->subrecords.begin() + static_cast<std::ptrdiff_t>(layout.actions[index].close) + 1;
  record->subrecords.erase(begin, end);
  const auto moved = detail::checked_scene_layout(*record);
  detail::renumber_actions(*record, moved, base);
  mark_record_modified(plugin, *record);
  return SubrecordGroupMutationStatus::updated;
}

}  // namespace fo4
