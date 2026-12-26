#pragma once

#include "fo4/plugin_core/container.hpp"

#include "fo4/plugin_core/scene_layout.hpp"
#include "../schema/scene_start_entries.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace fo4::detail {

std::optional<std::uint32_t> read_u32(const Record& record, std::size_t at);

inline std::vector<std::byte> u32_payload(std::uint32_t value) {
  return {std::byte{static_cast<std::uint8_t>(value & 0xFFu)},
          std::byte{static_cast<std::uint8_t>((value >> 8) & 0xFFu)},
          std::byte{static_cast<std::uint8_t>((value >> 16) & 0xFFu)},
          std::byte{static_cast<std::uint8_t>((value >> 24) & 0xFFu)}};
}

inline std::vector<std::byte> i32_payload(std::int32_t value) {
  return u32_payload(static_cast<std::uint32_t>(value));
}

std::size_t tail_anchor(const Record& record);

std::size_t groups_end(const env::detail::SceneLayout& layout, const Record& record);

std::size_t phase_anchor(const env::detail::SceneLayout& layout,
                         const Record& record,
                         std::size_t index);

std::size_t actor_anchor(const env::detail::SceneLayout& layout,
                         const Record& record,
                         std::size_t index);

std::size_t action_anchor(const env::detail::SceneLayout& layout,
                          const Record& record,
                          std::size_t index);

// Constraint: one stored phase reference of an action header, captured before the phase list moves.
struct PhaseReference {
  std::size_t subrecord{0};
  std::uint32_t value{0};
  std::size_t action{0};
};

std::vector<PhaseReference> action_phase_references(const Record& record,
                                                    const env::detail::SceneLayout& layout,
                                                    std::size_t phase_count);

void check_phase_mapping(const std::vector<PhaseReference>& references,
                         const std::vector<std::uint32_t>& old_to_new);

void remap_phase_references(Record& record,
                            const std::vector<PhaseReference>& references,
                            const std::vector<std::uint32_t>& old_to_new);

// Constraint: Start Scene entries naming the edited scene store a phase index of it; collect them before any write, apply before the phase span moves.
struct StartScenePhaseEdit {
  Record* record{nullptr};
  std::size_t subrecord{0};
  std::uint16_t value{0};
};

std::vector<StartScenePhaseEdit> start_scene_phase_edits(Plugin& plugin,
                                                         const FormKey& scene,
                                                         const std::vector<std::uint32_t>& old_to_new);

void apply_start_scene_phase_edits(Plugin& plugin, const std::vector<StartScenePhaseEdit>& edits);

void remap_scene_phase_vmad(Plugin& plugin, const Record& record,
                            const std::vector<std::uint32_t>& old_to_new);

// Constraint: the action index convention is read from the record; a scene that mixes 0- and 1-based indices is refused.
std::uint32_t action_index_base(const Record& record, const env::detail::SceneLayout& layout);

void renumber_actions(Record& record, const env::detail::SceneLayout& layout, std::uint32_t base);

void move_span(Record& record, std::size_t open, std::size_t close, std::size_t anchor);

}  // namespace fo4::detail
