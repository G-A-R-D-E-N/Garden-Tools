#include "esm_test_helpers.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/forms/quest.hpp"
#include "fo4/schema/vmad.hpp"
#include "test_quest_structure_fixture.hpp"
#include <cstdio>
#include <nlohmann/json.hpp>

namespace sec_test_quest_structure_p3 {
using namespace test_quest_structure_shared;
TEST(QuestStructure, LogEntrySetPreservesMembersAndOptionalFields) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    const auto cnam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("CNAM");
    });
    record.subrecords.insert(cnam, quest_member("ZZZZ", {std::byte{0x5a}}));
  });
  const auto original_layout = quest_layout(native);
  EditablePlugin plugin(native);
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), key, 10, 0, 2, RADICLE_NAME_INLINE, "Updated", 0, "New note"),
            RADICLE_STATUS_OK) << radicle_last_error();
  auto saved = plugin.readback();
  EXPECT_EQ(quest_layout(saved), original_layout);
  const auto* record = fo4::find_record(saved, structure_quest_key());
  ASSERT_NE(record, nullptr);
  const auto unknown = std::find_if(record->subrecords.begin(), record->subrecords.end(), [](const auto& member) {
    return member.signature == fo4::Signature::from_string("ZZZZ");
  });
  ASSERT_NE(unknown, record->subrecords.end());
  EXPECT_EQ(unknown->data, (std::vector<std::byte>{std::byte{0x5a}}));
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.stage_count, 2u);
    ASSERT_EQ(read.view.logs[0].flags, 2u);
    EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Updated");
    EXPECT_EQ(bytes_of(read.view.logs[0].note, read.view.logs[0].note_size), "New note");
    ASSERT_EQ(read.view.condition_lists[2].scope, RADICLE_QUEST_SCOPE_LOG_ENTRY);
    ASSERT_EQ(read.view.condition_lists[2].condition_count, 1u);
    EXPECT_EQ(read.view.conditions[read.view.condition_lists[2].first_condition].function, 72u);
  }
  ASSERT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), key, 10, 0, 1, RADICLE_NAME_ABSENT, nullptr, 0, nullptr),
            RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.logs[0].flags, 1u);
    EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Updated");
    EXPECT_EQ(bytes_of(read.view.logs[0].note, read.view.logs[0].note_size), "New note");
    EXPECT_EQ(read.view.condition_lists[2].condition_count, 1u);
  }
  EXPECT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), key, 77, 0, 0, RADICLE_NAME_ABSENT, nullptr, 0, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), key, 10, 1, 0, RADICLE_NAME_ABSENT, nullptr, 0, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), key, 10, 0, 0, RADICLE_NAME_ABSENT, nullptr, 0, "\xE6\xBC\xA2"), RADICLE_STATUS_INVALID_ARGUMENT);
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.logs[0].flags, 1u);
    EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Updated");
    EXPECT_EQ(bytes_of(read.view.logs[0].note, read.view.logs[0].note_size), "New note");
  }
}
TEST(QuestStructure, NewLogNoteIsInsertedBeforeExistingText) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    std::erase_if(static_cast<std::vector<fo4::Subrecord>&>(record.subrecords), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("NAM2");
    });
    const auto cnam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("CNAM");
    });
    record.subrecords.insert(cnam, quest_member("ZZZZ", {std::byte{0x5a}}));
  });
  auto expected_layout = quest_layout(native);
  const auto cnam_position = expected_layout.find(" CNAM");
  ASSERT_NE(cnam_position, std::string::npos);
  expected_layout.insert(cnam_position, " NAM2");
  EditablePlugin plugin(native);
  ASSERT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, 1, RADICLE_NAME_ABSENT, nullptr, 0, "New note"),
            RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = plugin.readback();
  EXPECT_EQ(quest_layout(saved), expected_layout);
  const auto* record = fo4::find_record(saved, structure_quest_key());
  ASSERT_NE(record, nullptr);
  const auto unknown = std::find_if(record->subrecords.begin(), record->subrecords.end(), [](const auto& member) {
    return member.signature == fo4::Signature::from_string("ZZZZ");
  });
  ASSERT_NE(unknown, record->subrecords.end());
  EXPECT_EQ(unknown->data, (std::vector<std::byte>{std::byte{0x5a}}));
  ReadBack read(plugin);
  EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Log");
  EXPECT_EQ(bytes_of(read.view.logs[0].note, read.view.logs[0].note_size), "New note");
  EXPECT_EQ(read.view.condition_lists[2].condition_count, 1u);
}
TEST(QuestStructure, NewLogTextAndNoteAreInsertedBeforeNextQuest) {
  auto native = quest_structure_plugin();
  auto expected_layout = quest_layout(native);
  change_quest(native, [](fo4::Record& record) {
    std::erase_if(static_cast<std::vector<fo4::Subrecord>&>(record.subrecords), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("NAM2");
    });
    const auto cnam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("CNAM");
    });
    *cnam = quest_member("NAM0", {std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}});
  });
  const auto cnam_position = expected_layout.find(" CNAM");
  ASSERT_NE(cnam_position, std::string::npos);
  expected_layout.insert(cnam_position + 5, " NAM0");
  EditablePlugin plugin(native);
  ASSERT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, 1, RADICLE_NAME_INLINE, "Fresh", 0, "New note"),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(quest_layout(plugin.readback()), expected_layout);
}
nlohmann::json log_tokens(const EditablePlugin& plugin) {
  uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_plugin_quest_log_tokens(plugin.get(), quest_form_key(), &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto tokens = nlohmann::json::parse(bytes, bytes + size);
  radicle_free_bytes(bytes);
  return tokens;
}
radicle_status set_stage_log(const EditablePlugin& plugin, const nlohmann::json& entries) {
  return radicle_plugin_set_quest_stage_log(plugin.get(), quest_form_key(), 10, entries.dump().c_str());
}
TEST(QuestStructure, RemovedLogEntriesComeBackFromTheirTokensByteForByte) {
  const auto native = quest_structure_plugin();
  const auto original = quest_layout(native);
  EditablePlugin plugin(native);
  const auto key = quest_form_key();
  const auto tokens = log_tokens(plugin);
  auto entries = nlohmann::json::array();
  {
    ReadBack read(plugin);
    for (std::size_t i = 0; i < read.view.stages[0].log_count; ++i) {
      const auto& log = read.view.logs[read.view.stages[0].first_log + i];
      entries.push_back({{"flags", log.flags},
                         {"logText", bytes_of(log.text.bytes, log.text.size)},
                         {"note", bytes_of(log.note, log.note_size)},
                         {"native", tokens["stages"][0]["logs"][i]}});
    }
  }
  ASSERT_EQ(radicle_plugin_set_quest_stage_log(plugin.get(), key, 10, "[]"), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(quest_layout(plugin.readback()), original);
  ASSERT_EQ(radicle_plugin_set_quest_stage_log(plugin.get(), key, 10, entries.dump().c_str()), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(quest_layout(plugin.readback()), original);
  EXPECT_EQ(log_tokens(plugin), tokens);

  auto scripted = native;
  const auto vmad = quest_stage_vmad_fragment();
  change_quest(scripted, [&](fo4::Record& record) {
    record.subrecords.insert(record.subrecords.begin() + 1, quest_member("VMAD", vmad));
  });
  EditablePlugin bound(scripted);
  EXPECT_EQ(radicle_plugin_set_quest_stage_log(bound.get(), key, 10, "[]"), RADICLE_STATUS_INVALID_ARGUMENT);
}
void replace_first_log_entry(fo4::Record& record, const std::vector<fo4::Subrecord>& entry) {
  auto& members = static_cast<std::vector<fo4::Subrecord>&>(record.subrecords);
  const auto first = std::find_if(members.begin(), members.end(), [](const auto& member) {
    return member.signature == fo4::Signature::from_string("QSDT");
  }) + 1;
  const auto last = std::find_if(first, members.end(), [](const auto& member) {
    return member.signature == fo4::Signature::from_string("INDX");
  });
  members.insert(members.erase(first, last), entry.begin(), entry.end());
}
void leave_only_nam0_in_the_first_log_entry(fo4::Record& record) {
  replace_first_log_entry(record, {quest_member("NAM0", std::vector<std::byte>(4))});
}
std::int32_t first_fragment_index(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  for (const auto& member : record->subrecords) {
    if (member.signature == fo4::sig_vmad) return fo4::inspect_quest_vmad(member.data).fragments.at(0).stage_index;
  }
  return -1;
}
TEST(QuestStructure, ARemovedLogEntryDoesNotLeaveItsHiddenMembersToABlankOne) {
  auto native = quest_structure_plugin();
  change_quest(native, leave_only_nam0_in_the_first_log_entry);
  const nlohmann::json blank{{"flags", 0}, {"conditions", nlohmann::json::array()}};
  for (const bool with_text : {false, true}) {
    EditablePlugin plugin(native);
    auto hidden = blank;
    hidden["flags"] = 1;
    hidden["native"] = log_tokens(plugin)["stages"][0]["logs"][0];
    auto added = blank;
    if (with_text) added["logText"] = "Later";
    ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({hidden, added})), RADICLE_STATUS_OK) << radicle_last_error();
    const auto both = fo4::write_plugin(plugin.readback());
    const auto status = set_stage_log(plugin, nlohmann::json::array({blank}));
    if (with_text) {
      EXPECT_EQ(status, RADICLE_STATUS_INVALID_ARGUMENT);
      EXPECT_NE(std::string(radicle_last_error()).find("cannot tell which log entries were kept"), std::string::npos);
      EXPECT_EQ(fo4::write_plugin(plugin.readback()), both);
    } else {
      ASSERT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
      const auto layout = quest_layout(plugin.readback());
      EXPECT_EQ(layout.find("NAM0"), std::string::npos) << layout;
      EXPECT_NE(layout.find("QSDT"), std::string::npos) << layout;
    }
  }
}
TEST(QuestStructure, AClearedLogTextDoesNotLetAnAddedEntryCopyHiddenMembers) {
  auto native = quest_structure_plugin();
  change_quest(native, leave_only_nam0_in_the_first_log_entry);
  EditablePlugin plugin(native);
  const nlohmann::json blank{{"flags", 0}, {"conditions", nlohmann::json::array()}};
  const nlohmann::json loaded{{"flags", 1}, {"native", log_tokens(plugin)["stages"][0]["logs"][0]}};
  {
    EditablePlugin unedited(native);
    ASSERT_EQ(set_stage_log(unedited, nlohmann::json::array({loaded, blank})), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(log_tokens(unedited)["stages"][0]["logs"].size(), 2u);
    const auto layout = quest_layout(unedited.readback());
    EXPECT_NE(layout.find("NAM0"), std::string::npos) << layout;
    EXPECT_EQ(layout.find("NAM0"), layout.rfind("NAM0")) << layout;
  }
  auto typed = loaded;
  typed["logText"] = "Later";
  ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({typed})), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({loaded})), RADICLE_STATUS_OK) << radicle_last_error();
  const auto cleared = log_tokens(plugin)["stages"][0]["logs"];
  for (int pass = 0; pass < 2; ++pass) {
    ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({loaded, blank})), RADICLE_STATUS_OK) << radicle_last_error();
    const auto layout = quest_layout(plugin.readback());
    EXPECT_NE(layout.find("NAM0"), std::string::npos) << layout;
    EXPECT_EQ(layout.find("NAM0"), layout.rfind("NAM0")) << layout;
    EXPECT_EQ(log_tokens(plugin)["stages"][0]["logs"].size(), 2u);
    ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({loaded})), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(log_tokens(plugin)["stages"][0]["logs"], cleared);
  }
}
TEST(QuestStructure, ABoundEntryThatDiffersOnlyByEmptyTextFromAnotherIsNotRemovedFromUnderItsFragment) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    replace_first_log_entry(record, {quest_member("QSDT", {std::byte{0}}), quest_member("CNAM", {std::byte{0}})});
    record.subrecords.insert(record.subrecords.begin() + 1, quest_member("VMAD", quest_stage_vmad_fragment()));
  });
  EditablePlugin plugin(native);
  const auto original = fo4::write_plugin(plugin.readback());
  const nlohmann::json bound{{"flags", 1}, {"native", log_tokens(plugin)["stages"][0]["logs"][0]}};
  EXPECT_EQ(set_stage_log(plugin, nlohmann::json::array({bound})), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("a script fragment is bound"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), original);
}
TEST(QuestStructure, ARestoredEntryDoesNotTakeTheFragmentOfOneThatDiffersOnlyByEmptyText) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    replace_first_log_entry(record, {});
    record.subrecords.insert(record.subrecords.begin() + 1, quest_member("VMAD", quest_stage_vmad_fragment()));
  });
  auto other = quest_structure_plugin();
  change_quest(other, [](fo4::Record& record) {
    replace_first_log_entry(record, {quest_member("CNAM", {std::byte{0}})});
  });
  EditablePlugin plugin(native);
  EditablePlugin source(other);
  const nlohmann::json restored{{"flags", 2}, {"native", log_tokens(source)["stages"][0]["logs"][0]}};
  const nlohmann::json bound{{"flags", 1}, {"native", log_tokens(plugin)["stages"][0]["logs"][0]}};
  ASSERT_EQ(set_stage_log(plugin, nlohmann::json::array({restored, bound})), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(first_fragment_index(plugin.readback()), 1);
}
TEST(QuestStructure, ARestoredEntryIsRefusedWhenEitherRowCouldBeTheBoundClearedOne) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    replace_first_log_entry(record, {quest_member("CNAM", {std::byte{0}})});
    record.subrecords.insert(record.subrecords.begin() + 1, quest_member("VMAD", quest_stage_vmad_fragment()));
  });
  auto other = quest_structure_plugin();
  change_quest(other, [](fo4::Record& record) { replace_first_log_entry(record, {}); });
  EditablePlugin source(other);
  const auto token = log_tokens(source)["stages"][0]["logs"][0];
  const nlohmann::json bound{{"flags", 1}, {"native", token}};
  EditablePlugin appended(native);
  const nlohmann::json blank{{"flags", 0}, {"conditions", nlohmann::json::array()}};
  ASSERT_EQ(set_stage_log(appended, nlohmann::json::array({bound, blank})), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(first_fragment_index(appended.readback()), 0);
  EditablePlugin plugin(native);
  const auto original = fo4::write_plugin(plugin.readback());
  const nlohmann::json restored{{"flags", 2}, {"native", token}};
  EXPECT_EQ(set_stage_log(plugin, nlohmann::json::array({restored, bound})), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("a script fragment is bound"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), original);
}
TEST(QuestStructure, ALogTokenWithASubrecordFromOutsideAnEntryIsRefused) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto original = fo4::write_plugin(plugin.readback());
  const auto token = nlohmann::json::parse(log_tokens(plugin)["stages"][0]["logs"][0].get<std::string>());
  for (const char* name : {"XXXX", "EDID", "VMAD", "ALST", "ALLS", "ALCS", "CTD", "CTDAX"}) {
    auto forged = token;
    forged["members"][0][0] = name;
    auto entries = nlohmann::json::array();
    entries.push_back({{"flags", 1}, {"native", forged.dump()}});
    EXPECT_EQ(set_stage_log(plugin, entries), RADICLE_STATUS_INVALID_ARGUMENT) << name;
    EXPECT_NE(std::string(radicle_last_error()).find("saved log entry is not valid"), std::string::npos) << name;
  }
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), original);
}
TEST(QuestStructure, ATextEditSurvivesAMasterListChangeButAReorderOrRemovalDoesNot) {
  EditablePlugin plugin(quest_structure_plugin());
  ASSERT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, RADICLE_NAME_INLINE, "Second", 0, nullptr),
            RADICLE_STATUS_OK) << radicle_last_error();
  const auto tokens = log_tokens(plugin)["stages"][0]["logs"];
  auto entries = nlohmann::json::array({{{"flags", 1}, {"logText", "Changed"}}, {{"flags", 0}, {"logText", "Second"}}});
  for (std::size_t i = 0; i < 2; ++i) {
    auto stale = nlohmann::json::parse(tokens[i].get<std::string>());
    stale["masters"].push_back("Other.esm");
    entries[i]["native"] = stale.dump();
  }
  ASSERT_EQ(set_stage_log(plugin, entries), RADICLE_STATUS_OK) << radicle_last_error();
  const auto edited = fo4::write_plugin(plugin.readback());
  {
    ReadBack read(plugin);
    EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Changed");
  }
  auto swapped = entries;
  swapped[0]["logText"] = "Second";
  swapped[1]["logText"] = "Changed";
  EXPECT_EQ(set_stage_log(plugin, swapped), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(set_stage_log(plugin, nlohmann::json::array({entries[0]})), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), edited);
}
TEST(QuestStructure, LocalizedLogEntrySetUsesStringId) {
  EditablePlugin plugin(quest_structure_plugin(true));
  EXPECT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, 2, RADICLE_NAME_INLINE, "inline", 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, 2, RADICLE_NAME_STRING_ID, nullptr, 0x7788, nullptr),
            RADICLE_STATUS_OK) << radicle_last_error();
  ReadBack read(plugin);
  EXPECT_EQ(read.view.logs[0].flags, 2u);
  EXPECT_EQ(read.view.logs[0].text.kind, RADICLE_NAME_STRING_ID);
  EXPECT_EQ(read.view.logs[0].text.string_id, 0x7788u);
  EXPECT_EQ(bytes_of(read.view.logs[0].note, read.view.logs[0].note_size), "");
}
TEST(QuestStructure, LogEntryAppendPreservesExistingConditionsAndVmad) {
  auto native = quest_structure_plugin();
  const auto vmad = quest_stage_vmad_fragment();
  change_quest(native, [&](fo4::Record& record) {
    record.subrecords.insert(record.subrecords.begin() + 1, quest_member("VMAD", vmad));
  });
  EditablePlugin plugin(native);
  ASSERT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 10, 2, RADICLE_NAME_INLINE, "New text", 0, "New note"),
            RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = plugin.readback();
  const auto* record = fo4::find_record(saved, structure_quest_key());
  ASSERT_NE(record, nullptr);
  const auto saved_vmad = std::find_if(record->subrecords.begin(), record->subrecords.end(), [](const auto& member) {
    return member.signature == fo4::sig_vmad;
  });
  ASSERT_NE(saved_vmad, record->subrecords.end());
  EXPECT_EQ(saved_vmad->data, vmad);
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.stage_count, 2u);
    ASSERT_EQ(read.view.stages[0].log_count, 2u);
    EXPECT_EQ(read.view.stages[1].log_count, 0u);
    EXPECT_EQ(read.view.logs[0].flags, 1u);
    EXPECT_EQ(bytes_of(read.view.logs[0].text.bytes, read.view.logs[0].text.size), "Log");
    EXPECT_EQ(read.view.logs[0].note_size, 0u);
    EXPECT_EQ(read.view.logs[1].flags, 2u);
    EXPECT_EQ(bytes_of(read.view.logs[1].text.bytes, read.view.logs[1].text.size), "New text");
    EXPECT_EQ(bytes_of(read.view.logs[1].note, read.view.logs[1].note_size), "New note");
    size_t existing_conditions = 0;
    size_t appended_conditions = 0;
    uint16_t existing_function = 0;
    for (size_t i = 0; i < read.view.condition_list_count; ++i) {
      const auto& list = read.view.condition_lists[i];
      if (list.scope != RADICLE_QUEST_SCOPE_LOG_ENTRY || list.primary != 0) continue;
      if (list.secondary == 0) {
        existing_conditions = list.condition_count;
        if (list.condition_count != 0) existing_function = read.view.conditions[list.first_condition].function;
      }
      if (list.secondary == 1) appended_conditions = list.condition_count;
    }
    EXPECT_EQ(existing_conditions, 1u);
    EXPECT_EQ(existing_function, 72u);
    EXPECT_EQ(appended_conditions, 0u);
  }
  const auto before_invalid = fo4::write_plugin(saved);
  EXPECT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 10, 0, RADICLE_NAME_INLINE, "Valid text", 0, "\xE6\xBC\xA2"),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), before_invalid);
  EXPECT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 99, 0, RADICLE_NAME_ABSENT, nullptr, 0, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(fo4::write_plugin(plugin.readback()), before_invalid);
}
TEST(QuestStructure, LocalizedLogEntryAppendUsesStringId) {
  EditablePlugin plugin(quest_structure_plugin(true));
  EXPECT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 10, 2, RADICLE_NAME_INLINE, "inline", 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_add_quest_log_entry(plugin.get(), quest_form_key(), 10, 2, RADICLE_NAME_STRING_ID, nullptr, 0x7788, nullptr),
            RADICLE_STATUS_OK) << radicle_last_error();
  ReadBack read(plugin);
  ASSERT_EQ(read.view.stages[0].log_count, 2u);
  EXPECT_EQ(read.view.logs[1].flags, 2u);
  EXPECT_EQ(read.view.logs[1].text.kind, RADICLE_NAME_STRING_ID);
  EXPECT_EQ(read.view.logs[1].text.string_id, 0x7788u);
  EXPECT_EQ(read.view.logs[1].note, nullptr);
  EXPECT_EQ(read.view.logs[1].note_size, 0u);
}
TEST(QuestStructure, ObjectiveWritesKeepStagesAndAliasesAndCheckTextKind) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 1, RADICLE_NAME_INLINE, "Find it", 0), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 0, RADICLE_NAME_ABSENT, nullptr, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 41, 0, RADICLE_NAME_STRING_ID, nullptr, 5), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 41, 0, RADICLE_NAME_MALFORMED, "x", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.objective_count, 2u);
    EXPECT_EQ(read.view.objectives[1].index, 40u);
    EXPECT_EQ(read.view.objectives[1].flags, 1u);
    ASSERT_EQ(read.view.objectives[1].text.kind, RADICLE_NAME_INLINE);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(read.view.objectives[1].text.bytes), read.view.objectives[1].text.size), "Find it");
    EXPECT_EQ(read.view.stage_count, 2u);
    EXPECT_EQ(read.view.alias_count, 4u);
  }
  ASSERT_EQ(radicle_plugin_set_quest_objective(plugin.get(), key, 30, 3, RADICLE_NAME_ABSENT, nullptr, 0), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_add_quest_objective_target(plugin.get(), key, 30, 4, 9, radicle_form_key{}), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_add_quest_objective_target(plugin.get(), key, 30, 5, 1, quest_form_key()), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_add_quest_objective_target(plugin.get(), key, 99, 1, 0, radicle_form_key{}), RADICLE_STATUS_NOT_FOUND);
  {
    ReadBack read(plugin);
    const auto& objective = read.view.objectives[0];
    EXPECT_EQ(objective.index, 30u);
    EXPECT_EQ(objective.flags, 3u);
    EXPECT_EQ(objective.text.kind, RADICLE_NAME_INLINE);
    ASSERT_EQ(objective.target_count, 3u);
    EXPECT_EQ(read.view.targets[objective.first_target].alias, -1);
    EXPECT_EQ(read.view.targets[objective.first_target + 1].alias, 4);
    EXPECT_EQ(read.view.targets[objective.first_target + 1].flags, 9u);
    EXPECT_EQ(read.view.targets[objective.first_target + 1].keyword.plugin, nullptr);
    EXPECT_EQ(read.view.targets[objective.first_target + 2].keyword.local_id, 0x800u);
  }
  ASSERT_EQ(radicle_plugin_remove_quest_objective_target(plugin.get(), key, 30, 1), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_remove_quest_objective_target(plugin.get(), key, 30, 5), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_plugin_remove_quest_objective(plugin.get(), key, 40), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_remove_quest_objective(plugin.get(), key, 40), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_quest_objective(plugin.get(), key, 40, 0, RADICLE_NAME_ABSENT, nullptr, 0), RADICLE_STATUS_NOT_FOUND);
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.objective_count, 1u);
    EXPECT_EQ(read.view.objectives[0].target_count, 2u);
    EXPECT_EQ(read.view.stage_count, 2u);
    EXPECT_EQ(read.view.alias_count, 4u);
  }
}
TEST(QuestStructure, ObjectiveReorderPreservesTargetsAndMapsErrors) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 1, RADICLE_NAME_INLINE, "Find it", 0), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_reorder_quest_objective(plugin.get(), key, 40, 0), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.objective_count, 2u);
    EXPECT_EQ(read.view.objectives[0].index, 40u);
    EXPECT_EQ(read.view.objectives[1].index, 30u);
    ASSERT_EQ(read.view.objectives[1].target_count, 1u);
    EXPECT_EQ(read.view.targets[read.view.objectives[1].first_target].alias, -1);
    EXPECT_EQ(read.view.targets[read.view.objectives[1].first_target].keyword.local_id, 0x800u);
  }
  EXPECT_EQ(radicle_plugin_reorder_quest_objective(plugin.get(), key, 99, 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_reorder_quest_objective(plugin.get(), key, 40, 2), RADICLE_STATUS_INVALID_ARGUMENT);
  ReadBack read(plugin);
  EXPECT_EQ(read.view.objectives[0].index, 40u);
  EXPECT_EQ(read.view.objectives[1].index, 30u);
  EXPECT_EQ(read.view.objectives[1].target_count, 1u);
}
TEST(QuestStructure, ObjectiveTargetSetReplacesFieldsAndKeepsConditions) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), key, 30, 0, 4, 9, key), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.objective_count, 1u);
    ASSERT_EQ(read.view.targets[0].alias, 4);
    EXPECT_EQ(read.view.targets[0].flags, 9u);
    EXPECT_EQ(read.view.targets[0].keyword.local_id, 0x800u);
    ASSERT_EQ(read.view.condition_list_count, 8u);
    const auto& target_conditions = read.view.condition_lists[3];
    EXPECT_EQ(target_conditions.scope, RADICLE_QUEST_SCOPE_OBJECTIVE_TARGET);
    EXPECT_EQ(target_conditions.condition_count, 1u);
    EXPECT_EQ(read.view.conditions[target_conditions.first_condition].function, 73u);
  }
  ASSERT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), key, 30, 0, -2, 1, radicle_form_key{}), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.targets[0].alias, -2);
    EXPECT_EQ(read.view.targets[0].flags, 1u);
    EXPECT_EQ(read.view.targets[0].keyword.plugin, nullptr);
    EXPECT_EQ(read.view.condition_lists[3].condition_count, 1u);
  }
  EXPECT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), key, 99, 0, 1, 0, key), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), key, 30, 1, 1, 0, key), RADICLE_STATUS_NOT_FOUND);
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.targets[0].alias, -2);
    EXPECT_EQ(read.view.targets[0].flags, 1u);
    EXPECT_EQ(read.view.targets[0].keyword.plugin, nullptr);
  }
}
TEST(QuestStructure, ObjectiveTargetSetRejectsKeywordBeforeFormVersion82Atomically) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    record.header.form_version = 81;
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(8); }
  });
  EditablePlugin plugin(native);
  EXPECT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), quest_form_key(), 30, 0, 7, 8, quest_form_key()), RADICLE_STATUS_INVALID_ARGUMENT);
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.targets[0].alias, -1);
    EXPECT_EQ(read.view.targets[0].flags, 6u);
    EXPECT_EQ(read.view.targets[0].keyword.plugin, nullptr);
  }
}
TEST(QuestStructure, ObjectiveTargetSetCanReplaceAnUnresolvedKeyword) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    const auto target = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QSTA");
    });
    target->data[11] = std::byte{0x07};
  });
  EditablePlugin plugin(native);
  ASSERT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), quest_form_key(), 30, 0, 2, 3, quest_form_key()),
            RADICLE_STATUS_OK) << radicle_last_error();
  ReadBack read(plugin);
  EXPECT_EQ(read.view.targets[0].alias, 2);
  EXPECT_EQ(read.view.targets[0].flags, 3u);
  EXPECT_EQ(read.view.targets[0].keyword.local_id, 0x800u);
  EXPECT_EQ(read.view.unsupported_count, 0u);
}
TEST(QuestStructure, AQuestCreatedHereTakesItsFirstAlias) {
  EditablePlugin plugin(quest_structure_plugin());
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_create_record(plugin.get(), "QUST", "FreshQuest", &created), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Quests.esp", created.local_id};
  ASSERT_EQ(radicle_plugin_add_quest_stage(plugin.get(), key, 10, 0), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_alias_input alias{};
  alias.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  alias.name = "Courier";
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &alias), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 10, 0, RADICLE_NAME_INLINE, "Find it", 0), RADICLE_STATUS_OK) << radicle_last_error();
  char text[32];
  std::snprintf(text, sizeof(text), "%06X:Quests.esp", key.local_id);
  const auto saved = plugin.readback();
  const auto aliases = fo4::forms::decode_quest_aliases(saved, fo4::FormKey::parse(text));
  EXPECT_EQ(aliases.aliases.size(), 1u);
  EXPECT_EQ(aliases.next_alias_id, 1u);
  EXPECT_EQ(fo4::forms::decode_quest_objectives(saved, fo4::FormKey::parse(text)).objectives.size(), 1u);
}
TEST(QuestStructure, AnUnresolvedTargetKeywordIsNotClearedByARetarget) {
  auto native = quest_structure_plugin();
  change_quest(native, [](fo4::Record& record) {
    for (auto& member : record.subrecords) {
      if (member.signature == fo4::Signature::from_string("QSTA")) member.data[11] = std::byte{0x07};
    }
  });
  EditablePlugin plugin(native);
  EXPECT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), quest_form_key(), 30, 0, 2, 3, radicle_form_key{}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_quest_objective_target(plugin.get(), quest_form_key(), 30, 0, 2, 3, quest_form_key()), RADICLE_STATUS_OK) << radicle_last_error();
}
TEST(QuestStructure, LocalizedObjectiveTextTakesAStringId) {
  EditablePlugin plugin(quest_structure_plugin(true));
  const auto key = quest_form_key();
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 0, RADICLE_NAME_INLINE, "Find it", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 0, RADICLE_NAME_STRING_ID, nullptr, 0x777), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_set_quest_objective(plugin.get(), key, 30, 2, RADICLE_NAME_STRING_ID, nullptr, 0x888), RADICLE_STATUS_OK) << radicle_last_error();
  ReadBack read(plugin);
  ASSERT_EQ(read.view.objective_count, 2u);
  EXPECT_EQ(read.view.objectives[0].text.kind, RADICLE_NAME_STRING_ID);
  EXPECT_EQ(read.view.objectives[0].text.string_id, 0x888u);
  EXPECT_EQ(read.view.objectives[1].text.string_id, 0x777u);
}
TEST(QuestStructure, ObjectiveWithoutTextStillWritesNnam) {
  for (const bool localized : {false, true}) {
    auto plugin = quest_structure_plugin(localized);
    fo4::forms::QuestObjective objective;
    objective.index = 40;
    fo4::forms::add_quest_objective(plugin, structure_quest_key(), objective);
    const auto* record = fo4::find_record(plugin, structure_quest_key());
    ASSERT_NE(record, nullptr);
    const auto& subs = record->subrecords;
    const auto added = std::find_if(subs.begin(), subs.end(), [](const fo4::Subrecord& sub) {
      return sub.signature == fo4::Signature::from_string("QOBJ") && !sub.data.empty() && sub.data[0] == std::byte{40};
    });
    ASSERT_NE(added, subs.end());
    ASSERT_GT(subs.end() - added, 2);
    EXPECT_EQ(added[2].signature.to_string(), "NNAM");
    EXPECT_EQ(added[2].data, std::vector<std::byte>(localized ? 4u : 1u));
  }
}
TEST(QuestStructure, AliasWritesAddReplaceAndRemoveById) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  radicle_quest_alias_input missing_entries{};
  missing_entries.kind = RADICLE_QUEST_ALIAS_COLLECTION;
  missing_entries.collection_entry_count = 1;
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &missing_entries), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_quest_alias_input added{};
  added.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  added.id = 5;
  added.name = "Added";
  added.flags = 3;
  added.fill_type = RADICLE_QUEST_FILL_SPECIFIC_REFERENCE;
  added.target = quest_form_key();
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &added), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &added), RADICLE_STATUS_INVALID_ARGUMENT);
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.alias_count, 5u);
    const auto& alias = read.view.aliases[4];
    EXPECT_EQ(alias.id, 5u);
    EXPECT_EQ(text_of(alias), "Added");
    EXPECT_EQ(alias.flags, 3u);
    EXPECT_EQ(alias.fill_type, RADICLE_QUEST_FILL_SPECIFIC_REFERENCE);
    EXPECT_EQ(alias.target.local_id, 0x800u);
    EXPECT_EQ(read.view.stage_count, 2u);
    EXPECT_EQ(read.view.objective_count, 1u);
  }
  radicle_quest_alias_input replacement{};
  replacement.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  replacement.id = 1;
  replacement.name = "renamed";
  replacement.flags = 7;
  replacement.fill_type = RADICLE_QUEST_FILL_UNIQUE_ACTOR;
  replacement.target = quest_form_key();
  ASSERT_EQ(radicle_plugin_replace_quest_alias(plugin.get(), key, 1, &replacement), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_replace_quest_alias(plugin.get(), key, 9, &replacement), RADICLE_STATUS_NOT_FOUND);
  replacement.id = 2;
  EXPECT_EQ(radicle_plugin_replace_quest_alias(plugin.get(), key, 1, &replacement), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_quest_alias_input create_without_alias{};
  create_without_alias.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  create_without_alias.id = 6;
  create_without_alias.fill_type = RADICLE_QUEST_FILL_CREATE_REFERENCE;
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &create_without_alias), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.aliases[0].fill_type, RADICLE_QUEST_FILL_UNIQUE_ACTOR);
    EXPECT_EQ(text_of(read.view.aliases[0]), "renamed");
    EXPECT_EQ(read.view.aliases[0].flags, 7u);
    size_t alias_conditions = 0;
    for (size_t i = 0; i < read.view.condition_list_count; ++i) {
      const auto& list = read.view.condition_lists[i];
      if (list.scope == RADICLE_QUEST_SCOPE_ALIAS && list.primary == 0) alias_conditions = list.condition_count;
    }
    EXPECT_EQ(alias_conditions, 1u);
  }
  ASSERT_EQ(radicle_plugin_remove_quest_alias(plugin.get(), key, 5), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_remove_quest_alias(plugin.get(), key, 5), RADICLE_STATUS_NOT_FOUND);
  ReadBack read(plugin);
  ASSERT_EQ(read.view.alias_count, 4u);
  EXPECT_EQ(read.view.aliases[1].id, 2u);
  EXPECT_EQ(read.view.stage_count, 2u);
}
TEST(QuestStructure, AliasWritesRoundTripAliasReferenceFillTypes) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  const auto target = quest_form_key();
  const auto secondary = quest_form_key();
  const radicle_quest_fill_type fill_types[] = {
      RADICLE_QUEST_FILL_LOCATION_ALIAS_REFERENCE, RADICLE_QUEST_FILL_EXTERNAL_ALIAS_REFERENCE, RADICLE_QUEST_FILL_REFERENCE_ALIAS_LOCATION};
  for (std::size_t i = 0; i < 3; ++i) {
    radicle_quest_alias_input alias{};
    alias.kind = i == 2 ? RADICLE_QUEST_ALIAS_LOCATION : RADICLE_QUEST_ALIAS_REFERENCE;
    alias.id = static_cast<std::uint32_t>(10 + i);
    alias.name = "Fill";
    alias.fill_type = fill_types[i];
    alias.target = target;
    alias.secondary_target = secondary;
    alias.has_fill_alias = 1;
    alias.fill_alias = static_cast<std::int32_t>(20 + i);
    ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &alias), RADICLE_STATUS_OK) << radicle_last_error();
  }
  radicle_quest_alias_input missing_alias{};
  missing_alias.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  missing_alias.id = 13;
  missing_alias.fill_type = RADICLE_QUEST_FILL_LOCATION_ALIAS_REFERENCE;
  missing_alias.secondary_target = secondary;
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &missing_alias), RADICLE_STATUS_INVALID_ARGUMENT);
  ReadBack read(plugin);
  ASSERT_EQ(read.view.alias_count, 7u);
  for (std::size_t i = 0; i < 3; ++i) {
    const auto& alias = read.view.aliases[i + 4];
    EXPECT_EQ(alias.id, 10u + i);
    EXPECT_EQ(alias.fill_type, fill_types[i]);
    EXPECT_EQ(alias.has_fill_alias, 1u);
    EXPECT_EQ(alias.fill_alias, 20 + static_cast<std::int32_t>(i));
    if (i == 1) {
      EXPECT_EQ(alias.target.local_id, 0x800u);
      EXPECT_EQ(alias.secondary_target.plugin, nullptr);
    } else {
      EXPECT_EQ(alias.target.plugin, nullptr);
      EXPECT_EQ(alias.secondary_target.local_id, 0x800u);
    }
  }
}
TEST(QuestStructure, AliasReorderPreservesRunsAndMapsErrors) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_reorder_quest_alias(plugin.get(), key, 2, 0), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.alias_count, 4u);
    EXPECT_EQ(read.view.aliases[0].id, 2u);
    EXPECT_EQ(text_of(read.view.aliases[0]), "loc");
    EXPECT_EQ(read.view.aliases[0].flags, 9u);
    EXPECT_EQ(read.view.aliases[1].id, 1u);
    size_t first_alias_conditions = 0;
    for (size_t i = 0; i < read.view.condition_list_count; ++i) {
      const auto& list = read.view.condition_lists[i];
      if (list.scope == RADICLE_QUEST_SCOPE_ALIAS && list.primary == 0) { first_alias_conditions = list.condition_count; }
    }
    EXPECT_EQ(first_alias_conditions, 1u);
  }
  EXPECT_EQ(radicle_plugin_reorder_quest_alias(plugin.get(), key, 99, 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_reorder_quest_alias(plugin.get(), key, 2, 4), RADICLE_STATUS_INVALID_ARGUMENT);
  ReadBack read(plugin);
  EXPECT_EQ(read.view.aliases[0].id, 2u);
  EXPECT_EQ(text_of(read.view.aliases[0]), "loc");
  EXPECT_EQ(read.view.aliases[1].id, 1u);
}
TEST(QuestStructure, InlineTextIsStoredAsWindows1252) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  const std::string cafe = "Caf\xC3\xA9";
  const std::string stored = "Caf\xE9";
  ASSERT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 40, 0, RADICLE_NAME_INLINE, cafe.c_str(), 0), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 41, 0, RADICLE_NAME_INLINE, "\xE6\xBC\xA2", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_quest_objective(plugin.get(), key, 41, 0, RADICLE_NAME_INLINE, "\xE9", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_quest_objective(plugin.get(), key, 30, 0, RADICLE_NAME_INLINE, cafe.c_str(), 0), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_alias_input alias{};
  alias.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  alias.id = 5;
  alias.name = cafe.c_str();
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &alias), RADICLE_STATUS_OK) << radicle_last_error();
  alias.id = 6;
  alias.name = "\xE6\xBC\xA2";
  EXPECT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &alias), RADICLE_STATUS_INVALID_ARGUMENT);
  ReadBack read(plugin);
  ASSERT_EQ(read.view.objective_count, 2u);
  EXPECT_EQ(bytes_of(read.view.objectives[0].text.bytes, read.view.objectives[0].text.size), stored);
  EXPECT_EQ(bytes_of(read.view.objectives[1].text.bytes, read.view.objectives[1].text.size), stored);
  ASSERT_EQ(read.view.alias_count, 5u);
  EXPECT_EQ(text_of(read.view.aliases[4]), stored);
  ASSERT_EQ(stored.size(), 4u);
  EXPECT_EQ(static_cast<unsigned char>(stored[3]), 0xE9u);
}
TEST(QuestStructure, AliasFlagsAreWrittenForEveryKind) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  radicle_quest_alias_input reference{};
  reference.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  reference.id = 5;
  reference.name = "Five";
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &reference), RADICLE_STATUS_OK) << radicle_last_error();
  reference.kind = RADICLE_QUEST_ALIAS_LOCATION;
  reference.id = 6;
  reference.flags = 0x21;
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &reference), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_alias_input collection{};
  collection.kind = RADICLE_QUEST_ALIAS_COLLECTION;
  collection.flags = 0x99;
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &collection), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.alias_count, 7u);
    EXPECT_EQ(read.view.aliases[4].id, 5u);
    EXPECT_EQ(read.view.aliases[4].has_flags, 1u);
    EXPECT_EQ(read.view.aliases[4].flags, 0u);
    EXPECT_EQ(read.view.aliases[5].id, 6u);
    EXPECT_EQ(read.view.aliases[5].flags, 0x21u);
    EXPECT_EQ(read.view.aliases[6].kind, RADICLE_QUEST_ALIAS_COLLECTION);
    EXPECT_EQ(read.view.aliases[6].has_flags, 1u);
    EXPECT_EQ(read.view.aliases[6].flags, 0x99u);
  }
  EXPECT_EQ(radicle_plugin_add_quest_stage(plugin.get(), radicle_form_key{nullptr, 0x800u}, 1, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_quest_stage(plugin.get(), radicle_form_key{"nosuch", 0x800u}, 1, 0), RADICLE_STATUS_NOT_FOUND);
}
TEST(QuestStructure, CollectionAliasUnitIsReplacedByItsEntryId) {
  const auto native = quest_structure_plugin();
  const auto original = quest_layout(native);
  EditablePlugin plugin(native);
  const radicle_quest_collection_entry entry{3, 1, 2};
  radicle_quest_alias_input renamed{};
  renamed.kind = RADICLE_QUEST_ALIAS_COLLECTION;
  renamed.id = 3;
  renamed.name = "renamed";
  renamed.collection_entries = &entry;
  renamed.collection_entry_count = 1;
  ASSERT_EQ(radicle_plugin_replace_quest_alias(plugin.get(), quest_form_key(), 3, &renamed), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(quest_layout(plugin.readback()), original);
  ReadBack read(plugin);
  EXPECT_EQ(read.view.aliases[2].kind, RADICLE_QUEST_ALIAS_COLLECTION);
  EXPECT_EQ(text_of(read.view.aliases[2]), "renamed");
}
TEST(QuestStructure, ReplaceWithNoFillKeepsTheExistingFill) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  radicle_quest_alias_input replacement{};
  replacement.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  replacement.id = 1;
  replacement.name = "renamed";
  replacement.flags = 7;
  replacement.fill_type = RADICLE_QUEST_FILL_NONE;
  ASSERT_EQ(radicle_plugin_replace_quest_alias(plugin.get(), key, 1, &replacement), RADICLE_STATUS_OK) << radicle_last_error();
  ReadBack read(plugin);
  EXPECT_EQ(text_of(read.view.aliases[0]), "renamed");
  EXPECT_EQ(read.view.aliases[0].flags, 7u);
  EXPECT_EQ(read.view.aliases[0].fill_type, RADICLE_QUEST_FILL_SPECIFIC_REFERENCE);
  EXPECT_EQ(read.view.aliases[0].target.local_id, 0x800u);
}
TEST(QuestStructure, LocalizedLogEntryTextWriteEditsTheDlstringsTableAndRoundTrips) {
  constexpr auto path = "QUST\\LogEntryText";
  const std::string utf8_text = "Caf\xC3\xA9";
  const std::string stored = "Caf\xE9";
  auto plugin = quest_structure_plugin(true);
  EXPECT_THROW(fo4::write_record_field(plugin, structure_quest_key(), path, 0, "x"), fo4::schema::ScalarError);
  EXPECT_EQ(log_text_id(plugin), 0x1234u);
  fo4::localization::LocalizationTables own;
  fo4::localization::insert_string(own.dlstrings, 0x1234, "Log");
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), path, 0, utf8_text, &own), fo4::FieldStatus::ok);
  EXPECT_EQ(log_text_id(plugin), 0x1234u);
  EXPECT_EQ(table_text(own.dlstrings, 0x1234), stored);
  EXPECT_TRUE(own.strings.entries.empty());
  EXPECT_TRUE(own.ilstrings.entries.empty());
  fo4::localization::LocalizationTables master_id;
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), path, 0, "New", &master_id), fo4::FieldStatus::ok);
  EXPECT_EQ(log_text_id(plugin), 1u);
  EXPECT_EQ(table_text(master_id.dlstrings, 1), "New");
  EXPECT_TRUE(master_id.strings.entries.empty());
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Quests.esp");
  EXPECT_EQ(log_text_id(reloaded), 1u);
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), path, 0, "", &master_id), fo4::FieldStatus::ok);
  EXPECT_EQ(log_text_id(plugin), 0u);
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  std::string out = "stale";
  EXPECT_EQ(fo4::read_record_field(plugin, *record, path, 0, out, nullptr, 0), fo4::FieldStatus::ok);
  EXPECT_EQ(out, "");
  EXPECT_EQ(fo4::write_record_field(plugin, structure_quest_key(), path, 5, "x", &master_id), fo4::FieldStatus::occurrence_missing);
}
TEST(QuestStructure, LocalizedWriteDoesNotRewriteAnIdAnotherSubrecordShares) {
  auto plugin = quest_structure_plugin(true);
  change_quest(plugin, [](fo4::Record& record) {
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      if (record.subrecords[i].signature != fo4::Signature::from_string("CNAM")) continue;
      record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(i + 1), quest_member("QSDT", {std::byte{1}}));
      record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(i + 2), quest_u32("CNAM", 0x1234));
      return;
    }
  });
  fo4::localization::LocalizationTables tables;
  fo4::localization::insert_string(tables.dlstrings, 0x1234, "Shared");
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\LogEntryText", 0, "Mine", &tables), fo4::FieldStatus::ok);
  EXPECT_EQ(table_text(tables.dlstrings, 0x1234), "Shared");
  EXPECT_NE(log_text_id(plugin), 0x1234u);
  EXPECT_NE(log_text_id(plugin), 0u);
  EXPECT_EQ(table_text(tables.dlstrings, log_text_id(plugin)), "Mine");
}
TEST(QuestStructure, InlineLogEntryTextWriteIgnoresTheTables) {
  auto plugin = quest_structure_plugin(false);
  fo4::localization::LocalizationTables tables;
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\LogEntryText", 0, "Inline", &tables), fo4::FieldStatus::ok);
  EXPECT_TRUE(tables.dlstrings.entries.empty());
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  std::string out;
  ASSERT_EQ(fo4::read_record_field(plugin, *record, "QUST\\LogEntryText", 0, out, nullptr, 0), fo4::FieldStatus::ok);
  EXPECT_EQ(out, "Inline");
}
TEST(QuestStructure, CApiSetQuestAliasPackagesRoundTripsZeroOneAndMultiplePackages) {
  auto plugin = quest_structure_plugin();
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_alias_packages_capi_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const auto path = dir / "Quests.esp";
  fo4::write_plugin_file(plugin, path);
  radicle_plugin* raw = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key quest_key{"Quests.esp", 0x800u};
  const radicle_form_key pkg_a{"Quests.esp", 0x811u};
  const radicle_form_key pkg_b{"Quests.esp", 0x822u};
  auto read_alias0_packages = [&]() {
    radicle_quest_structure* handle = nullptr;
    EXPECT_EQ(radicle_quest_structure_read(raw, "000800:Quests.esp", &handle), RADICLE_STATUS_OK);
    radicle_quest_structure_view view{};
    EXPECT_EQ(radicle_quest_structure_get_view(handle, &view), RADICLE_STATUS_OK);
    std::vector<std::uint32_t> ids;
    if (view.alias_count > 0) {
      const auto& alias = view.aliases[0];
      for (size_t i = 0; i < alias.package_count; ++i) { ids.push_back(view.packages[alias.first_package + i].local_id); }
    }
    radicle_quest_structure_destroy(handle);
    return ids;
  };
  EXPECT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 1u, nullptr, 1u), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 99u, &pkg_a, 1u), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 2u, &pkg_a, 1u), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 1u, &pkg_a, 1u), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(read_alias0_packages(), (std::vector<std::uint32_t>{0x811u}));
  const radicle_form_key both[] = {pkg_b, pkg_a};
  ASSERT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 1u, both, 2u), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(read_alias0_packages(), (std::vector<std::uint32_t>{0x822u, 0x811u}));
  ASSERT_EQ(radicle_plugin_set_quest_alias_packages(raw, quest_key, 1u, nullptr, 0u), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_TRUE(read_alias0_packages().empty());
  radicle_plugin_destroy(raw);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
}  // namespace sec_test_quest_structure_p3

namespace sec_test_quest_objectives {
namespace {
std::vector<std::byte> u16_of(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}
std::vector<std::byte> u32_of(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
std::vector<std::byte> qsta(std::int32_t alias, std::uint32_t flags, std::uint32_t keyword) {
  fo4::test::ByteWriter out;
  out.i32(alias);
  out.u32(flags);
  out.u32(keyword);
  return out.bytes;
}
std::vector<std::byte> make_plugin(std::uint32_t keyword_form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Alpha.esm\0", 10});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Beta.esm\0", 9});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", 0, 0x02000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Q\0", 2});
  fo4::test::write_subrecord(out, "QOBJ", u16_of(1));
  fo4::test::write_subrecord(out, "FNAM", u32_of(3));
  fo4::test::write_subrecord(out, "NNAM", u32_of(0xABCD));
  fo4::test::write_subrecord(out, "QSTA", qsta(4, 0, 0));
  fo4::test::write_subrecord(out, "CTDA", std::string_view{"\0\0\0\0", 4});
  fo4::test::write_subrecord(out, "QSTA", qsta(5, 2, keyword_form_id));
  fo4::test::write_subrecord(out, "QOBJ", u16_of(2));
  fo4::test::write_subrecord(out, "FNAM", u32_of(0));
  fo4::test::write_subrecord(out, "NNAM", u32_of(0x1111));
  fo4::test::write_subrecord(out, "ANAM", u32_of(1));
  fo4::test::write_subrecord(out, "ALST", u32_of(0));
  fo4::test::write_subrecord(out, "QOBJ", u16_of(99));
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return out.bytes;
}
fo4::FormKey quest_key() { return fo4::FormKey::parse("000800:Quests.esp"); }
}  // namespace
TEST(QuestObjectives, DecodesObjectivesTargetsAndEdgeShapes) {
  auto plugin = fo4::read_plugin(make_plugin(0x01000123), "Quests.esp");
  const auto decoded = fo4::forms::decode_quest_objectives(plugin, quest_key());
  ASSERT_EQ(decoded.objectives.size(), 2u);
  const auto& first = decoded.objectives[0];
  EXPECT_EQ(first.index, 1u);
  EXPECT_EQ(first.flags, 3u);
  ASSERT_TRUE(first.display_text.has_value());
  EXPECT_TRUE(first.display_text->localized());
  EXPECT_EQ(*first.display_text->id, 0xABCDu);
  ASSERT_EQ(first.targets.size(), 2u);
  EXPECT_EQ(first.targets[0].alias, 4);
  EXPECT_EQ(first.targets[0].flags, 0u);
  EXPECT_FALSE(first.targets[0].keyword.has_value());
  ASSERT_EQ(first.targets[0].subrecords.size(), 1u);
  EXPECT_EQ(first.targets[0].subrecords[0].signature.to_string(), "CTDA");
  EXPECT_EQ(first.targets[1].alias, 5);
  EXPECT_EQ(first.targets[1].flags, 2u);
  ASSERT_TRUE(first.targets[1].keyword.has_value());
  EXPECT_EQ(first.targets[1].keyword->to_string(), "000123:Beta.esm");
  const auto& second = decoded.objectives[1];
  EXPECT_EQ(second.index, 2u);
  EXPECT_TRUE(second.targets.empty());
}
TEST(QuestObjectives, StopsAtTheAliasArray) {
  auto plugin = fo4::read_plugin(make_plugin(0), "Quests.esp");
  const auto decoded = fo4::forms::decode_quest_objectives(plugin, quest_key());
  for (const auto& objective : decoded.objectives) { EXPECT_NE(objective.index, 99u) << "read past ANAM into the alias array"; }
}
TEST(QuestObjectives, TargetKeywordIsRemappedWithTheMasterTable) {
  auto plugin = fo4::read_plugin(make_plugin(0x01000923), "Quests.esp");
  auto remapped = fo4::remap_plugin_masters( plugin, std::vector<fo4::PluginKey>{
                  fo4::PluginKey::from_filename("Beta.esm"), fo4::PluginKey::from_filename("Alpha.esm"), });
  const auto decoded = fo4::forms::decode_quest_objectives( remapped, fo4::FormKey::parse("000800:Quests.esp"));
  ASSERT_EQ(decoded.objectives.size(), 2u);
  ASSERT_EQ(decoded.objectives[0].targets.size(), 2u);
  const auto& keyword = decoded.objectives[0].targets[1].keyword;
  ASSERT_TRUE(keyword.has_value());
  // Beta.esm moved to index 0; the logical identity must be unchanged.
  EXPECT_EQ(keyword->to_string(), "000923:Beta.esm");
  const auto* record = fo4::find_record(remapped, fo4::FormKey::parse("000800:Quests.esp"));
  ASSERT_NE(record, nullptr);
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != "QSTA") continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data() + 8, 4);
    if (raw == 0) continue;
    // The on-disk index byte must have followed the master reorder.
    EXPECT_EQ(raw >> 24, 0u) << "QSTA keyword kept a stale master index";
  }
}
TEST(QuestObjectives, RejectsMalformedMarkers) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x900, 1.0f, 0);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "QOBJ", u16_of(1));
  fo4::test::write_subrecord(out, "FNAM", u32_of(0));
  fo4::test::write_subrecord(out, "QSTA", std::string_view{"\0\0\0\0", 4});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes, "Quests.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::decode_quest_objectives(plugin, quest_key())), fo4::forms::QuestError);
}
}  // namespace sec_test_quest_objectives
