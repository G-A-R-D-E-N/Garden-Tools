#pragma once
#include "esm_test_helpers.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include "fo4/forms/scene.hpp"
#include <tuple>

namespace test_scene_writer_shared {
using namespace fo4::test::dialogue;
using Scalar = fo4::ScalarMutationStatus;
using Link = fo4::FormLinkFieldMutationStatus;
inline Scalar set(fo4::Plugin& plugin, const char* path, std::size_t group, const char* value, std::uint32_t id = k_scene) {
  return fo4::set_scene_scalar(plugin, key(id), path, group, value);
}
inline constexpr std::uint32_t k_subtype = 0x830;
inline Bytes payload_scene(bool malformed_package = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  record(out, "QUST", k_quest, {{"EDID", zstr("Quest")}});
  record(out, "DIAL", k_topic, {{"EDID", zstr("Topic")}});
  record(out, "DIAL", k_bare, {{"EDID", zstr("Bare")}});
  record(out, "SCEN", k_scene, {
             {"EDID", zstr("Payload scene")}, {"ANAM", halves({0})}, {"NAM0", zstr("")}, {"ALID", words({0})},
             {"DATA", words({k_topic})}, {"DMIN", f32s({1.0f})}, {"DMAX", f32s({3.5f})},
             {"CRIS", f32s({40.0f, 0.5f})}, {"DEMO", words({2})}, {"DEVA", words({60})},
             {"VENC", words({k_kywd})}, {"ONAM", words({k_sopm})}, {"PNAM", words({k_kywd})}, {"ANAM", {}},
             {"ANAM", halves({2})}, {"NAM0", zstr("")}, {"ALID", words({0xFFFFFFFF})}, {"SNAM", words({0})}, {"SNAM", f32s({5.0f})}, {"TNAM", f32s({1.0f})},
             {"ANAM", {}}, {"ANAM", halves({3})}, {"NAM0", zstr("")}, {"ALID", words({0})},
             {"PTOP", words({k_topic})}, {"PLVD", words({k_kywd})}, {"DTGT", words({0xFFFFFFFF})}, {"NPOS", words({k_kywd})}, {"ANAM", {}},
             {"ANAM", halves({6})}, {"NAM0", zstr("")}, {"ALID", words({0})}, {"DATA", words({k_topic})}, {"HTID", words({k_sndr})}, {"DMAX", f32s({2.0f})},
             {"VENC", words({k_kywd})}, {"ANAM", {}}, {"ANAM", halves({4})}, {"NAM0", zstr("")}, {"ALID", words({0})}, {"STSC", words({k_scene})}, {"ANAM", {}},
             {"ANAM", halves({1})}, {"NAM0", zstr("")}, {"ALID", words({0})}, {"PNAM", malformed_package ? halves({1}) : words({k_pack})}, {"ANAM", {}},
             {"PNAM", words({k_quest})}, {"INAM", words({5})}, {"VNAM", words({0, 0, 0, 0})}, });
  record(out, "SCEN", k_template, {{"EDID", zstr("Other scene")}});
  fo4::test::end_group(out, quests);
  struct Target {
    const char* signature;
    std::uint32_t id;
    const char* editor_id;
  };
  const Target targets[] = {{"KYWD", k_kywd, "Keyword"}, {"KYWD", k_subtype, "Subtype"}, {"SOPM", k_sopm, "Output"},
                            {"SNDR", k_sndr, "Sound"},   {"PACK", k_pack, "Package"}};
  for (const auto& target : targets) {
    const auto group = fo4::test::begin_group(out, target.signature, 0);
    record(out, target.signature, target.id, {{"EDID", zstr(target.editor_id)}});
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
// Detects: a payload row whose exposed signature must be the subrecord the writer stores, so a reader keyed on it cannot miss the member.
// Regression guard: create_scene must append the SCEN inside the quest children group with its flags, parent quest, index and tail members.
// Regression guard: create_scene must refuse a non-QUST, master-owned or embedded-NUL request without changing any byte.
// Detects: package-list edits must stay within the selected action and preserve unrelated PNAM fields.
// Detects: malformed package references must not be replaced or partially written.
// Detects: separated package entries must not be silently merged across unknown payloads.
// Regression guard: ensure_scene_member must place an absent action end phase after the start phase and before the timer payload, so both stay readable in their scopes.
// Regression guard: a timer max written before its start phase is read as the start phase, so ensure_scene_member must write the header start phase first.
// Regression guard: ensure_scene_member must refuse a member outside its action type, an out-of-range group, a phase reference with no scene phase, or an unknown path and change no byte.
inline std::size_t index_of(const Order& names, const char* signature) {
  const auto found = std::find(names.begin(), names.end(), signature);
  return found == names.end() ? names.size() : static_cast<std::size_t>(std::distance(names.begin(), found));
}
inline std::size_t count_of(const Order& names, const char* signature) { return static_cast<std::size_t>(std::count(names.begin(), names.end(), signature)); }
inline fo4::forms::SceneStartSceneEntry start_scene(std::uint32_t scene, std::uint16_t phase, const char* name) {
  fo4::forms::SceneStartSceneEntry entry;
  entry.scene = key(scene);
  entry.phase_index = phase;
  if (name != nullptr) entry.phase_name = std::string(name);
  return entry;
}
inline fo4::CtdaCondition start_scene_condition(std::uint16_t function) {
  fo4::CtdaCondition condition;
  condition.function = function;
  return condition;
}
// Regression guard: SceneStartSceneEntry was declared with no reader or writer, so a type-4 Start Scene payload must be authorable through it, not only as raw bytes with every LCEP/INTT/SSPN/CITC/CTDA run invisible.
// Regression guard: the type-4 payload ends with an HTID marker, so a Start Scene entry must land ahead of it or the marker moves into the last entry's scope.
// Regression guard: an update must rewrite every member of one entry (name, phase and conditions) and re-count CITC instead of leaving the old count behind.
// Regression guard: removing one Start Scene entry must erase just its LCEP run and leave the neighbouring entry and the HTID marker readable.
// Regression guard: a Start Scene write must refuse a foreign action type, a missing action, a DIAL scene target and an unresolvable key without changing a byte.
// Regression guard: the scene index scalar must address the tail XNAM that create_scene writes.
// Detects: scene headtracking edits must retain signed actor aliases without changing radio sound links.
// Detects: malformed or duplicated headtracking arrays must not be replaced or partially written.
// Detects: editing Start Scene links must preserve each neighboring entry's phase and condition bytes.
// Detects: ambiguous Start Scene entries must be refused without changing any plugin bytes.
// Detects: Start Scene links must refuse an encoded null master reference without changing plugin bytes.
// Detects: Start Scene phase edits must round-trip only the selected entry and preserve its conditions and neighbors.
// Detects: malformed stored Start Scene names and embedded input NULs must not be truncated during a phase edit.
// Detects: Start Scene condition edits must update only one entry and keep CITC, phase data and sibling bytes.
// Detects: unknown bytes inside a Start Scene entry must not be discarded by a condition update.
// Detects: nested Start Scene condition paths must not alias another entry or accept malformed indices.
// Detects: typed package action reads must expose ordered links and reject malformed stored references.
// Detects: a package link that encodes as raw null must be refused without changing the list.
// Detects: malformed stored package FormIDs must not be silently discarded by package list replacement.
}  // namespace test_scene_writer_shared
