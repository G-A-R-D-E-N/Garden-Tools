#pragma once
#include "esm_test_helpers.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_dialogue_ext.h"
#include "fo4/c_api_env.h"
#include <fstream>
#include <iterator>
#include <limits>
#include <variant>

namespace test_dialogue_writer_c_api_shared {
using namespace fo4::test::dialogue;
inline radicle_form_key rkey(std::uint32_t id) { return radicle_form_key{k_plugin, id}; }
class DialogueWriterCApi : public testing::Test {
protected:
  void SetUp() override {
    std::filesystem::create_directories(root.path / "out");
    path = root.path / k_plugin;
    const auto bytes = build();
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  TempRoot root;
  std::filesystem::path path;
};
struct Authored {
  std::uint32_t branch = 0, topic = 0, first = 0, second = 0;
};
inline std::string num(std::uint32_t value) { return std::to_string(value); }
inline std::string render(const fo4::Group& group) {
  std::string out = "G" + std::to_string(group.header.group_type) + "(" + num(group.header.label_as_u32()) + ")[";
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) {
      out += record->header.signature.to_string() + num(record->form_key.local().value()) + " ";
    } else { out += render(std::get<fo4::Group>(child)) + " "; }
  }
  return out + "]";
}
inline const fo4::Group* quest_children(const fo4::Plugin& plugin, std::uint32_t quest) {
  for (const auto& top : plugin.groups) {
    for (const auto& child : top.children) {
      const auto* group = std::get_if<fo4::Group>(&child);
      if (group != nullptr && group->header.group_type == static_cast<std::int32_t>(fo4::GroupType::quest_children) && group->header.label_as_u32() == quest) {
        return group;
      }
    }
  }
  return nullptr;
}
inline std::vector<std::uint8_t> bytes_of(radicle_plugin* plugin) {
  std::uint8_t* bytes = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &count), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::uint8_t> out(bytes, bytes + count);
  radicle_free_bytes(bytes);
  return out;
}
inline Authored author_topic_with_two_infos(radicle_plugin* plugin) {
  const radicle_form_key quest = rkey(k_quest);
  radicle_form_key branch{}, topic{}, first{}, second{};
  radicle_dialogue_branch_spec branch_spec{};
  branch_spec.editor_id = "GreetBranch";
  EXPECT_EQ(radicle_plugin_create_dialogue_branch(plugin, quest, &branch_spec, &branch), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_dialogue_topic_spec topic_spec{};
  topic_spec.editor_id = "Greeting";
  topic_spec.name = "Hello there";
  topic_spec.priority = 50.0f;
  topic_spec.has_branch = 1;
  topic_spec.branch = branch;
  EXPECT_EQ(radicle_plugin_create_dialogue_topic(plugin, quest, &topic_spec, &topic), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_set_dialogue_branch_start(plugin, branch, topic), RADICLE_STATUS_OK);
  radicle_dialogue_condition condition{};
  condition.flags_byte = 0x20;
  condition.function = 14;
  condition.param1 = 7;
  condition.unknown3 = -1;
  radicle_dialogue_response_spec first_response{};
  first_response.text = "Hello, friend";
  first_response.number = 1;
  first_response.camera_target_alias = -1;
  first_response.camera_location_alias = -1;
  radicle_dialogue_info_spec first_spec{};
  first_spec.flags = 0x0200;
  first_spec.reset_time_encoded = 24;
  first_spec.responses = &first_response;
  first_spec.response_count = 1;
  first_spec.conditions = &condition;
  first_spec.condition_count = 1;
  EXPECT_EQ(radicle_plugin_create_dialogue_info(plugin, topic, &first_spec, &first), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_dialogue_response_spec second_response{};
  second_response.text = "Caf\xC3\xA9 second";
  second_response.script_notes = "note";
  second_response.number = 2;
  second_response.interrupt_percent = 20;
  second_response.has_emotion = 1;
  second_response.emotion = rkey(k_kywd);
  second_response.has_sound = 1;
  second_response.sound = rkey(k_sndr);
  second_response.camera_target_alias = -1;
  second_response.camera_location_alias = -1;
  radicle_dialogue_info_spec second_spec{};
  second_spec.responses = &second_response;
  second_spec.response_count = 1;
  EXPECT_EQ(radicle_plugin_create_dialogue_info(plugin, topic, &second_spec, &second), RADICLE_STATUS_OK) << radicle_last_error();
  return {branch.local_id, topic.local_id, first.local_id, second.local_id};
}
// Detects: C callers must be able to author a newly inserted timer without confusing its payload with the phase header.
// Detects: scoped phase condition writes through the C ABI must not change the scene root or another phase.
// Detects: malformed phase condition strings must be refused without changing plugin bytes through the C ABI.
// Detects: C ABI edits must not zero nonzero CTDA padding that its condition structure cannot represent.
// Regression guard: radicle_plugin_create_scene must map each status to its C code and append a SCEN that survives a save and reload.
// Regression guard: the type-4 Start Scene payload had no C ABI surface, so a consumer must reach its LCEP/INTT/SSPN/CITC/CTDA run through these exports, not the opaque action payload.
}  // namespace test_dialogue_writer_c_api_shared
