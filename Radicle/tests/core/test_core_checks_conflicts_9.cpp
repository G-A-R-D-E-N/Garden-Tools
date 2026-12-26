#include "core_test_common.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/checks/conflict_kind.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/plugin/merge.hpp"
namespace sec_test_check_errors_targets {
namespace {
constexpr std::uint32_t k_persistent = 0x400;
constexpr std::uint16_t k_get_distance = 1;
constexpr std::uint16_t k_get_event_data = 576;
constexpr std::uint16_t k_get_in_worldspace = 310;
constexpr std::uint16_t k_get_is_voice_type = 426;
constexpr std::uint16_t k_get_stage_done = 59;
constexpr std::uint32_t k_deleted = 0x20;
constexpr std::uint32_t k_partial_form = 0x4000;
struct Sub {
  std::string_view signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string_view signature;
  std::uint32_t flags{0};
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
};
Sub link_sub(std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  return {signature, data.bytes};
}
Sub xtel_sub(std::uint32_t door) {
  fo4::test::ByteWriter data;
  data.u32(door);
  for (int i = 0; i < 8; ++i) data.u32(0);
  return {"XTEL", data.bytes};
}
Sub ptda_sub(std::int32_t type, std::uint32_t target) {
  fo4::test::ByteWriter data;
  data.u32(static_cast<std::uint32_t>(type));
  data.u32(target);
  data.u32(0);
  return {"PTDA", data.bytes};
}
Sub u32s_sub(std::string_view signature, std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter data;
  for (const auto value : values) data.u32(value);
  return {signature, data.bytes};
}
Sub teti_sub(std::uint16_t type, std::uint16_t index) {
  fo4::test::ByteWriter data;
  data.u16(type);
  data.u16(index);
  return {"TETI", data.bytes};
}
Sub raw_sub(std::string_view signature, std::initializer_list<std::uint8_t> values) {
  fo4::test::ByteWriter data;
  for (const auto value : values) data.u8(value);
  return {signature, data.bytes};
}
Sub ctda_sub(std::uint16_t function, std::uint32_t param1, std::uint32_t param2 = 0) {
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  data.u16(function);
  data.u16(0);
  data.u32(param1);
  data.u32(param2);
  data.u32(0);
  data.u32(0);
  data.u32(0xFFFFFFFFu);
  return {"CTDA", data.bytes};
}
fo4::Plugin plugin_with(const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, rec.flags, rec.form_id);
    for (const auto& sub : rec.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return fo4::read_plugin(out.bytes, "Targets.esp");
}
std::vector<fo4::CheckFinding> of_code(const std::vector<Rec>& records, fo4::CheckCode code,
                                       const fo4::CheckOptions& options = {}) {
  const auto plugin = plugin_with(records);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order, options);
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  return out;
}
}  // namespace
TEST(CheckErrorsTargets, CodeNames) {
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::non_persistent_target), "non_persistent_target");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::flst_invalid_entry), "flst_invalid_entry");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::null_reference), "null_reference");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::none_reference), "none_reference");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::required_subrecord_missing),
            "required_subrecord_missing");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::condition_stage_invalid), "condition_stage_invalid");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::perk_rank_exceeds), "perk_rank_exceeds");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::morph_index_not_found), "morph_index_not_found");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::face_morph_index_not_found),
            "face_morph_index_not_found");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::tint_layer_index_not_found),
            "tint_layer_index_not_found");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::race_unresolved_for_index),
            "race_unresolved_for_index");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::event_enum_invalid), "event_enum_invalid");
}
TEST(CheckErrorsTargets, TeleportDoorThatIsNotPersistentIsAnError) {
  const auto findings = of_code({{"REFR", 0, 0x000801, {}},
                                 {"REFR", 0, 0x000802, {xtel_sub(0x000801)}}},
                                fo4::CheckCode::non_persistent_target);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:Targets.esp"));
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("XTEL"));
  EXPECT_EQ(findings[0].target, fo4::FormKey::parse("000801:Targets.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].message, "XTEL target 000801:Targets.esp is not persistent");
}
TEST(CheckErrorsTargets, PersistentTeleportDoorIsClean) {
  EXPECT_TRUE(of_code({{"REFR", k_persistent, 0x000801, {}},
                       {"REFR", 0, 0x000802, {xtel_sub(0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
}
TEST(CheckErrorsTargets, QuestAliasForcedReferenceMustBePersistent) {
  const std::vector<Rec> bad{{"REFR", 0, 0x000801, {}},
                             {"QUST", 0, 0x000802, {link_sub("ALFR", 0x000801)}}};
  const auto findings = of_code(bad, fo4::CheckCode::non_persistent_target);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("ALFR"));
  EXPECT_TRUE(of_code({{"REFR", k_persistent, 0x000801, {}},
                       {"QUST", 0, 0x000802, {link_sub("ALFR", 0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
}
TEST(CheckErrorsTargets, PackageTargetReferenceMustBePersistentOnlyForTypeZero) {
  const auto findings = of_code({{"REFR", 0, 0x000801, {}},
                                 {"PACK", 0, 0x000802, {ptda_sub(0, 0x000801)}}},
                                fo4::CheckCode::non_persistent_target);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("PTDA"));
  EXPECT_EQ(findings[0].offset, 4u);
  EXPECT_TRUE(of_code({{"REFR", k_persistent, 0x000801, {}},
                       {"PACK", 0, 0x000802, {ptda_sub(0, 0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
  EXPECT_TRUE(of_code({{"REFR", 0, 0x000801, {}},
                       {"PACK", 0, 0x000802, {ptda_sub(1, 0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
}
TEST(CheckErrorsTargets, ConditionReferenceParameterMustBePersistent) {
  const auto findings = of_code({{"REFR", 0, 0x000801, {}},
                                 {"PERK", 0, 0x000802, {ctda_sub(k_get_distance, 0x000801)}}},
                                fo4::CheckCode::non_persistent_target);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("CTDA"));
  EXPECT_EQ(findings[0].offset, 12u);
  EXPECT_TRUE(of_code({{"REFR", k_persistent, 0x000801, {}},
                       {"PERK", 0, 0x000802, {ctda_sub(k_get_distance, 0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
}
TEST(CheckErrorsTargets, UnrelatedSlotsAreNotPersistenceChecked) {
  EXPECT_TRUE(of_code({{"REFR", 0, 0x000801, {}},
                       {"REFR", 0, 0x000802, {link_sub("XLKR", 0x000801)}}},
                      fo4::CheckCode::non_persistent_target)
                  .empty());
}
TEST(CheckErrorsTargets, VoiceTypeFormListWithAnotherTypeIsReported) {
  const auto findings = of_code({{"VTYP", 0, 0x000801, {}},
                                 {"NPC_", 0, 0x000802, {}},
                                 {"FLST", 0, 0x000803, {link_sub("LNAM", 0x000801), link_sub("LNAM", 0x000802)}},
                                 {"PERK", 0, 0x000804, {ctda_sub(k_get_is_voice_type, 0x000803)}}},
                                fo4::CheckCode::flst_invalid_entry);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000804:Targets.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].message,
            "CTDA target 000803:Targets.esp holds NPC_ entry 000802:Targets.esp, expected VTYP");
}
TEST(CheckErrorsTargets, VoiceTypeFormListOfVoiceTypesIsClean) {
  EXPECT_TRUE(of_code({{"VTYP", 0, 0x000801, {}},
                       {"FLST", 0, 0x000803, {link_sub("LNAM", 0x000801), link_sub("LNAM", 0)}},
                       {"PERK", 0, 0x000804, {ctda_sub(k_get_is_voice_type, 0x000803)}}},
                      fo4::CheckCode::flst_invalid_entry)
                  .empty());
}
TEST(CheckErrorsTargets, WorldspaceFormListWithAnotherTypeIsReported) {
  const auto findings = of_code({{"WRLD", 0, 0x000801, {}},
                                 {"FACT", 0, 0x000802, {}},
                                 {"FLST", 0, 0x000803, {link_sub("LNAM", 0x000801), link_sub("LNAM", 0x000802)}},
                                 {"PERK", 0, 0x000804, {ctda_sub(k_get_in_worldspace, 0x000803)}}},
                                fo4::CheckCode::flst_invalid_entry);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_NE(findings[0].message.find("FACT entry"), std::string::npos);
}
TEST(CheckErrorsTargets, FormListInAnUnrestrictedSlotIsNotContentChecked) {
  EXPECT_TRUE(of_code({{"NPC_", 0, 0x000801, {}},
                       {"FLST", 0, 0x000803, {link_sub("LNAM", 0x000801)}},
                       {"PERK", 0, 0x000804, {ctda_sub(k_get_is_voice_type + 1, 0x000803)}}},
                      fo4::CheckCode::flst_invalid_entry)
                  .empty());
}
TEST(CheckErrorsTargets, CodeNamesOfTheSemanticChecks) {
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::quest_owned_package), "quest_owned_package");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::not_a_door_reference), "not_a_door_reference");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::alias_forced_none), "alias_forced_none");
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::quest_not_in_story_manager),
            "quest_not_in_story_manager");
}
TEST(CheckErrorsTargets, TeleportDoorWhoseBaseIsNotADoorIsReported) {
  const auto findings = of_code({{"STAT", 0, 0x000810, {}},
                                 {"REFR", k_persistent, 0x000801, {link_sub("NAME", 0x000810)}},
                                 {"REFR", 0, 0x000802, {xtel_sub(0x000801)}}},
                                fo4::CheckCode::not_a_door_reference);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("XTEL"));
  EXPECT_EQ(findings[0].message,
            "XTEL target 000801:Targets.esp is not a Door reference (base is STAT)");
}
TEST(CheckErrorsTargets, TeleportDoorWithADoorBaseIsClean) {
  EXPECT_TRUE(of_code({{"DOOR", 0, 0x000810, {}},
                       {"REFR", k_persistent, 0x000801, {link_sub("NAME", 0x000810)}},
                       {"REFR", 0, 0x000802, {xtel_sub(0x000801)}}},
                      fo4::CheckCode::not_a_door_reference)
                  .empty());
}
TEST(CheckErrorsTargets, QuestOwnedPackageOnAnNpcIsAnError) {
  const auto findings = of_code({{"QUST", 0, 0x000801, {}},
                                 {"PACK", 0, 0x000802, {link_sub("QNAM", 0x000801)}},
                                 {"NPC_", 0, 0x000803, {link_sub("PKID", 0x000802)}}},
                                fo4::CheckCode::quest_owned_package);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000803:Targets.esp"));
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("PKID"));
  EXPECT_EQ(findings[0].message,
            "PKID target 000802:Targets.esp is owned by a quest and cannot be assigned to an NPC record");
}
TEST(CheckErrorsTargets, PackageWithoutAQuestOnAnNpcIsClean) {
  EXPECT_TRUE(of_code({{"PACK", 0, 0x000802, {}},
                       {"NPC_", 0, 0x000803, {link_sub("PKID", 0x000802)}}},
                      fo4::CheckCode::quest_owned_package)
                  .empty());
}
TEST(CheckErrorsTargets, MissingRequiredSubrecordIsAnErrorByDefault) {
  const auto findings = of_code({{"GLOB", 0, 0x000800, {link_sub("EDID", 0)}}},
                                fo4::CheckCode::required_subrecord_missing);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("FLTV"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].message, "Missing required members: FLTV");
  EXPECT_TRUE(of_code({{"GLOB", 0, 0x000800, {link_sub("EDID", 0), link_sub("FLTV", 0)}}},
                      fo4::CheckCode::required_subrecord_missing)
                  .empty());
}
TEST(CheckErrorsTargets, EachMissingRequiredSubrecordReportsOnce) {
  const auto findings = of_code({{"KEYM", 0, 0x000800, {link_sub("EDID", 0), link_sub("DATA", 0)}}},
                                fo4::CheckCode::required_subrecord_missing);
  ASSERT_EQ(findings.size(), 2u);
  EXPECT_NE(findings[0].subrecord, findings[1].subrecord);
}
TEST(CheckErrorsTargets, DeletedPartialAndPlaceholderRecordsAreNotRequiredChecked) {
  const auto code = fo4::CheckCode::required_subrecord_missing;
  EXPECT_TRUE(of_code({{"GLOB", k_deleted, 0x000800, {}}}, code).empty());
  EXPECT_TRUE(of_code({{"QUST", k_partial_form, 0x000800, {link_sub("EDID", 0)}}}, code).empty());
  EXPECT_EQ(of_code({{"QUST", 0, 0x000800, {link_sub("EDID", 0)}}}, code).size(), 1u);
  EXPECT_TRUE(of_code({{"SCOL", 0, 0x000800, {link_sub("EDID", 0), link_sub("OBND", 0)}}}, code)
                  .empty());
}
TEST(CheckErrorsTargets, StageConditionNamesAMissingStageOfTheQuest) {
  const std::vector<Rec> records{
      {"QUST", 0, 0x000801, {raw_sub("INDX", {10, 0, 0, 0})}},
      {"PERK", 0, 0x000802, {ctda_sub(k_get_stage_done, 0x000801, 20)}}};
  const auto findings = of_code(records, fo4::CheckCode::condition_stage_invalid);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000802:Targets.esp"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].message, "Quest Stage [20] not found in 000801:Targets.esp");
  EXPECT_TRUE(of_code({records[0], {"PERK", 0, 0x000802, {ctda_sub(k_get_stage_done, 0x000801, 10)}}},
                      fo4::CheckCode::condition_stage_invalid)
                  .empty());
}
TEST(CheckErrorsTargets, StageConditionRejectsANonQuestAndAnEmptyQuest) {
  const auto not_quest = of_code({{"GLOB", 0, 0x000801, {}},
                                  {"PERK", 0, 0x000802, {ctda_sub(k_get_stage_done, 0x000801, 10)}}},
                                 fo4::CheckCode::condition_stage_invalid);
  ASSERT_EQ(not_quest.size(), 1u);
  EXPECT_EQ(not_quest[0].message, "000801:Targets.esp is not a Quest record");
  const auto empty = of_code({{"PERK", 0, 0x000802, {ctda_sub(k_get_stage_done, 0, 10)}}},
                             fo4::CheckCode::condition_stage_invalid);
  ASSERT_EQ(empty.size(), 1u);
  EXPECT_EQ(empty[0].message, "Could not resolve Parameter 1");
  EXPECT_TRUE(of_code({{"QUST", k_partial_form, 0x000801, {}},
                       {"PERK", 0, 0x000802, {ctda_sub(k_get_stage_done, 0x000801, 10)}}},
                      fo4::CheckCode::condition_stage_invalid)
                  .empty());
}
TEST(CheckErrorsTargets, PerkEffectRankAboveNumRanksIsAWarning) {
  const auto perk = [](std::uint8_t rank) {
    return std::vector<Rec>{{"PERK", 0, 0x000801,
                             {raw_sub("DATA", {0, 1, 2, 1, 0}), raw_sub("PRKE", {0, rank, 0})}}};
  };
  const auto findings = of_code(perk(3), fo4::CheckCode::perk_rank_exceeds);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].message, "Rank 3 is greater than Num Ranks [2]");
  EXPECT_TRUE(of_code(perk(2), fo4::CheckCode::perk_rank_exceeds).empty());
}
TEST(CheckErrorsTargets, ScopeKeepsOnlyTheSelectedRecordOrGroup) {
  const std::vector<Rec> records{{"REFR", 0, 0x000801, {}},
                                 {"REFR", 0, 0x000802, {xtel_sub(0x000801)}},
                                 {"REFR", 0, 0x000803, {xtel_sub(0x000801)}}};
  const auto code = fo4::CheckCode::non_persistent_target;
  EXPECT_EQ(of_code(records, code).size(), 2u);
  fo4::CheckOptions one;
  one.records.push_back(fo4::FormKey::parse("000803:Targets.esp"));
  const auto picked = of_code(records, code, one);
  ASSERT_EQ(picked.size(), 1u);
  EXPECT_EQ(picked[0].record, fo4::FormKey::parse("000803:Targets.esp"));
  fo4::CheckOptions group;
  group.signatures.push_back(fo4::Signature::from_string("REFR"));
  EXPECT_EQ(of_code(records, code, group).size(), 2u);
  fo4::CheckOptions other;
  other.signatures.push_back(fo4::Signature::from_string("QUST"));
  EXPECT_TRUE(of_code(records, code, other).empty());
}
TEST(CheckErrorsTargets, NullInASlotThatForbidsItIsAnError) {
  const std::vector<Rec> records{{"ARMA", 0, 0x000800, {link_sub("RNAM", 0)}}};
  const auto findings = of_code(records, fo4::CheckCode::null_reference);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Targets.esp"));
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("RNAM"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].message, "RNAM holds a NULL reference, expected: RACE");
  EXPECT_TRUE(of_code(records, fo4::CheckCode::none_reference).empty());
}
TEST(CheckErrorsTargets, NoneInASlotThatForbidsItIsAnError) {
  const std::vector<Rec> records{{"ARMA", 0, 0x000800, {link_sub("RNAM", 0xFFFFFFFFu)}}};
  const auto findings = of_code(records, fo4::CheckCode::none_reference);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].message, "RNAM holds a None (FFFFFFFF) reference, expected: RACE");
  EXPECT_TRUE(of_code(records, fo4::CheckCode::null_reference).empty());
  EXPECT_TRUE(of_code(records, fo4::CheckCode::invalid_master_index).empty());
}
TEST(CheckErrorsTargets, NullInOptionalAndUnknownSlotsIsClean) {
  const std::vector<Rec> optional{
      {"ARMA", 0, 0x000800, {link_sub("NAM0", 0), link_sub("NAM1", 0xFFFFFFFFu), link_sub("ZZZZ", 0)}}};
  EXPECT_TRUE(of_code(optional, fo4::CheckCode::null_reference).empty());
  EXPECT_TRUE(of_code(optional, fo4::CheckCode::none_reference).empty());
}
TEST(CheckErrorsTargets, NullFormListEntryIsAnErrorButShippedEmptySlotsAreExempt) {
  const auto findings = of_code({{"FLST", 0, 0x000800, {link_sub("LNAM", 0)}}},
                                fo4::CheckCode::null_reference);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("LNAM"));
  EXPECT_TRUE(of_code({{"PACK", 0, 0x000800, {link_sub("CNAM", 0)}}}, fo4::CheckCode::null_reference)
                  .empty());
  EXPECT_TRUE(of_code({{"PACK", 0, 0x000800, {link_sub("CNAM", 0xFFFFFFFFu)}}},
                      fo4::CheckCode::none_reference)
                  .empty());
}
TEST(CheckErrorsTargets, DlbrNullSnamIsLeftToTheDialogueCheck) {
  const std::vector<Rec> records{{"DLBR", 0, 0x000800, {link_sub("SNAM", 0)}}};
  EXPECT_TRUE(of_code(records, fo4::CheckCode::null_reference).empty());
  EXPECT_EQ(of_code(records, fo4::CheckCode::branch_starting_topic_not_dial).size(), 1u);
}
namespace {
Rec test_race() {
  return {"RACE", 0, 0x000801,
          {raw_sub("NAM0", {}), raw_sub("MNAM", {}), u32s_sub("MPPI", {0x10}), u32s_sub("FMRI", {0x20}),
           teti_sub(1, 5), raw_sub("NAM0", {}), raw_sub("FNAM", {}), u32s_sub("MPPI", {0x11}),
           u32s_sub("FMRI", {0x21}), teti_sub(1, 6), u32s_sub("MSID", {0x30})}};
}
std::vector<fo4::CheckFinding> race_findings(const Rec& npc) {
  const auto plugin = plugin_with({test_race(), npc});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  std::vector<fo4::CheckFinding> out;
  for (auto& finding : fo4::check_load_order(load_order)) {
    if (finding.code == fo4::CheckCode::morph_index_not_found ||
        finding.code == fo4::CheckCode::face_morph_index_not_found ||
        finding.code == fo4::CheckCode::tint_layer_index_not_found ||
        finding.code == fo4::CheckCode::race_unresolved_for_index) {
      out.push_back(std::move(finding));
    }
  }
  return out;
}
}  // namespace
TEST(CheckErrorsTargets, NpcIndexesMustExistInTheRaceTableOfTheirSex) {
  const auto male = race_findings({"NPC_", 0, 0x000802,
                                   {link_sub("RNAM", 0x000801), link_sub("ACBS", 0),
                                    u32s_sub("MSDK", {0x10, 0x30, 0x99}), u32s_sub("FMRI", {0x21}),
                                    teti_sub(1, 6)}});
  ASSERT_EQ(male.size(), 3u);
  EXPECT_EQ(male[0].code, fo4::CheckCode::morph_index_not_found);
  EXPECT_EQ(male[0].subrecord, fo4::Signature::from_string("MSDK"));
  EXPECT_EQ(male[0].offset, 8u);
  EXPECT_EQ(male[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(male[0].target, fo4::FormKey::parse("000801:Targets.esp"));
  EXPECT_EQ(male[0].message, "Morph index [00000099] not found in 000801:Targets.esp");
  EXPECT_EQ(male[1].code, fo4::CheckCode::face_morph_index_not_found);
  EXPECT_EQ(male[1].message, "Face morph index [00000021] not found in 000801:Targets.esp");
  EXPECT_EQ(male[2].code, fo4::CheckCode::tint_layer_index_not_found);
  EXPECT_EQ(male[2].message, "Tint Layer Index [6] not found in 000801:Targets.esp");
  const auto female = race_findings({"NPC_", 0, 0x000802,
                                     {link_sub("RNAM", 0x000801), link_sub("ACBS", 1),
                                      u32s_sub("MSDK", {0x11, 0x30, 0x10}), u32s_sub("FMRI", {0x21}),
                                      teti_sub(1, 6)}});
  ASSERT_EQ(female.size(), 1u);
  EXPECT_EQ(female[0].message, "Morph index [00000010] not found in 000801:Targets.esp");
}
TEST(CheckErrorsTargets, NpcIndexesWithoutAResolvableRaceCannotBeResolved) {
  const auto missing = race_findings({"NPC_", 0, 0x000802, {u32s_sub("MSDK", {0x10})}});
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0].code, fo4::CheckCode::race_unresolved_for_index);
  EXPECT_EQ(missing[0].message, "Could not resolve morph index 00000010");
  const auto unloaded = race_findings({"NPC_", 0, 0x000802,
                                       {link_sub("RNAM", 0x000899), teti_sub(1, 5)}});
  ASSERT_EQ(unloaded.size(), 1u);
  EXPECT_EQ(unloaded[0].message, "Could not resolve tint layer index 5");
  const auto not_a_race = race_findings({"NPC_", 0, 0x000802,
                                         {link_sub("RNAM", 0x000802), teti_sub(1, 5)}});
  ASSERT_EQ(not_a_race.size(), 1u);
  EXPECT_EQ(not_a_race[0].code, fo4::CheckCode::tint_layer_index_not_found);
  EXPECT_TRUE(race_findings({"NPC_", 0, 0x000802, {}}).empty());
}
TEST(CheckErrorsTargets, ConditionEventFunctionAndMemberMustBeInTheirEnums) {
  const auto of_event = [&](std::uint32_t value) {
    return of_code({{"PERK", 0, 0x000802, {ctda_sub(k_get_event_data, value)}}},
                   fo4::CheckCode::event_enum_invalid);
  };
  EXPECT_TRUE(of_event(0x314F0002u).empty());
  EXPECT_TRUE(of_event(0x00000004u).empty());
  const auto bad = of_event(0x12340007u);
  ASSERT_EQ(bad.size(), 1u);
  EXPECT_EQ(bad[0].subrecord, fo4::Signature::from_string("CTDA"));
  EXPECT_EQ(bad[0].offset, 12u);
  EXPECT_EQ(bad[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(bad[0].message, "EventFunction<Unknown: 7>:EventMember<Unknown: 4660>");
  const auto member_only = of_event(0x31470001u);
  EXPECT_TRUE(member_only.empty());
  const auto function_only = of_event(0x31470005u);
  ASSERT_EQ(function_only.size(), 1u);
  EXPECT_EQ(function_only[0].message, "EventFunction<Unknown: 5>:");
  EXPECT_TRUE(of_code({{"PERK", 0, 0x000802, {ctda_sub(k_get_distance, 0x12340007u)}}},
                      fo4::CheckCode::event_enum_invalid)
                  .empty());
}
TEST(CheckErrorsTargets, QuestAliasEventDataMustBeAnEventMember) {
  const auto of_alfd = [&](std::uint32_t value) {
    return of_code({{"QUST", 0, 0x000802, {link_sub("ALFD", value)}}},
                   fo4::CheckCode::event_enum_invalid);
  };
  EXPECT_TRUE(of_alfd(0x3146).empty());
  EXPECT_TRUE(of_alfd(0x7FFFFFFF).empty());
  EXPECT_TRUE(of_alfd(0).empty());
  const auto bad = of_alfd(0x1234);
  ASSERT_EQ(bad.size(), 1u);
  EXPECT_EQ(bad[0].subrecord, fo4::Signature::from_string("ALFD"));
  EXPECT_EQ(bad[0].message, "ALFD Data <Unknown: 4660>");
}
}  // namespace sec_test_check_errors_targets
namespace sec_test_modgroups {
namespace {
using fo4::ModGroupModule;
using fo4::PluginKey;
ModGroupModule module(std::string_view name, std::size_t order, std::uint32_t crc = 0) {
  return ModGroupModule{PluginKey::from_filename(name), order, crc};
}
fo4::ModGroup group_of(std::string_view text) {
  const auto groups = fo4::parse_mod_groups(text);
  EXPECT_EQ(groups.size(), 1u);
  return groups.empty() ? fo4::ModGroup{} : groups.front();
}
std::vector<std::byte> make_override(std::string_view value) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::write_subrecord(out, "DATA", value);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::Plugin make_base() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01\0\0\0", 4});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Master.esm");
}
}  // namespace
TEST(ModGroups, ParsesFlagsAndCrcLists) {
  const auto group = group_of(
      "\xEF\xBB\xBF; note\r\n[Group One]\r\n}+@A.esp:0A0B0C0D,$00000010\r\n!B.esp\r\n-C.esp:zz\r\n#D.esp\r\n");
  EXPECT_EQ(group.name, "Group One");
  ASSERT_EQ(group.items.size(), 4u);
  const auto& a = group.items[0];
  EXPECT_EQ(a.filename, "A.esp");
  EXPECT_TRUE(a.ignore_order);
  EXPECT_TRUE(a.optional);
  EXPECT_TRUE(a.target);
  EXPECT_FALSE(a.source);
  ASSERT_EQ(a.crc32s.size(), 2u);
  EXPECT_EQ(a.crc32s[0], 0x0A0B0C0Du);
  EXPECT_EQ(a.crc32s[1], 0x10u);
  EXPECT_TRUE(group.items[1].forbidden);
  EXPECT_FALSE(group.items[1].target);
  EXPECT_FALSE(group.items[1].source);
  EXPECT_EQ(group.items[2].crc32s, std::vector<std::uint32_t>{0xFFFFFFFFu});
  EXPECT_FALSE(group.items[2].target);
  EXPECT_TRUE(group.items[3].source);
  EXPECT_FALSE(group.items[3].target);
}
TEST(ModGroups, RejectsItemsWithTwoColons) {
  const auto group = group_of("[G]\nA.esp:1:2\nB.esp\n");
  ASSERT_EQ(group.items.size(), 1u);
  EXPECT_EQ(group.items[0].filename, "B.esp");
}
TEST(ModGroups, FormatRoundTrips) {
  const std::string text = "[G]\n}+@A.esp:0000000A,0000000B\n!B.esp\n#C.esp\n";
  const auto groups = fo4::parse_mod_groups(text);
  EXPECT_EQ(fo4::format_mod_groups(groups), text);
}
TEST(ModGroups, ValidGroupNeedsASourceWithATargetAbove) {
  const auto group = group_of("[G]\nA.esp\nB.esp\n");
  const std::array modules{module("a.esp", 1), module("b.esp", 2)};
  const auto status = fo4::check_mod_group(group, modules);
  EXPECT_TRUE(status.valid);
  EXPECT_EQ(status.present, 2u);
  const std::array only_a{module("a.esp", 1)};
  EXPECT_FALSE(fo4::check_mod_group(group, only_a).valid);
}
TEST(ModGroups, WrongLoadOrderIsInvalidUnlessIgnored) {
  const std::array modules{module("A.esp", 5), module("B.esp", 2)};
  EXPECT_FALSE(fo4::check_mod_group(group_of("[G]\nA.esp\nB.esp\n"), modules).valid);
  EXPECT_TRUE(fo4::check_mod_group(group_of("[G]\nA.esp\n}B.esp\n"), modules).valid);
}
TEST(ModGroups, CrcMismatchTreatsTheFileAsAbsent) {
  const auto group = group_of("[G]\nA.esp:00000001\nB.esp\n");
  const std::array modules{module("A.esp", 1, 2), module("B.esp", 2, 0)};
  EXPECT_FALSE(fo4::check_mod_group(group, modules).valid);
  const std::array matching{module("A.esp", 1, 1), module("B.esp", 2, 0)};
  EXPECT_TRUE(fo4::check_mod_group(group, matching).valid);
}
TEST(ModGroups, FailedCrcReadNeverMatchesAListedZero) {
  const auto group = group_of("[G]\nA.esp:00000000\nB.esp\n");
  const std::array failed{ModGroupModule{PluginKey::from_filename("A.esp"), 1, std::nullopt},
                          module("B.esp", 2)};
  EXPECT_FALSE(fo4::check_mod_group(group, failed).valid);
  auto update = group_of("[G]\nA.esp\n");
  EXPECT_FALSE(fo4::update_mod_group_crcs(update, failed, true, true));
  EXPECT_TRUE(update.items[0].crc32s.empty());
  const std::array zero{module("A.esp", 1, 0), module("B.esp", 2)};
  EXPECT_TRUE(fo4::check_mod_group(group, zero).valid);
}
TEST(ModGroups, ForbiddenPresentItemInvalidatesAbsentOneDoesNot) {
  const auto group = group_of("[G]\nA.esp\nB.esp\n!X.esp\n");
  const std::array without{module("A.esp", 1), module("B.esp", 2)};
  EXPECT_TRUE(fo4::check_mod_group(group, without).valid);
  const std::array with{module("A.esp", 1), module("B.esp", 2), module("X.esp", 3)};
  EXPECT_FALSE(fo4::check_mod_group(group, with).valid);
}
TEST(ModGroups, ActiveHidesPairEarlierTargetsWithLaterSources) {
  auto group = group_of("[G]\nA.esp\nB.esp\n@C.esp\n");
  const std::array modules{module("A.esp", 1), module("B.esp", 2), module("C.esp", 3)};
  const auto hides = fo4::active_mod_group_hides(std::array{group}, modules);
  ASSERT_EQ(hides.size(), 1u);
  EXPECT_EQ(hides[0].source.filename(), "B.esp");
  EXPECT_EQ(hides[0].target.filename(), "A.esp");
  group.enabled = false;
  EXPECT_TRUE(fo4::active_mod_group_hides(std::array{group}, modules).empty());
}
TEST(ModGroups, UpdateCrcsAddsMissingAndAppendsChanged) {
  auto group = group_of("[G]\nA.esp\nB.esp:00000001\n!X.esp\n");
  const std::array modules{module("A.esp", 1, 7), module("B.esp", 2, 9), module("X.esp", 3, 5)};
  EXPECT_TRUE(fo4::update_mod_group_crcs(group, modules, true, true));
  EXPECT_EQ(group.items[0].crc32s, std::vector<std::uint32_t>{7u});
  EXPECT_EQ(group.items[1].crc32s, (std::vector<std::uint32_t>{1u, 9u}));
  EXPECT_TRUE(group.items[2].crc32s.empty());
  EXPECT_FALSE(fo4::update_mod_group_crcs(group, modules, true, true));
}
TEST(ModGroups, Crc32MatchesTheStandardCheckValue) {
  const std::string_view text = "123456789";
  const auto bytes = std::as_bytes(std::span<const char>(text.data(), text.size()));
  EXPECT_EQ(fo4::crc32_of(bytes), 0xCBF43926u);
}
TEST(ModGroups, ClassifierMarksHiddenMiddleVersions) {
  const auto base = make_base();
  const auto a = fo4::read_plugin(make_override("\x02\0\0\0"), "A.esp");
  const auto b = fo4::read_plugin(make_override("\x03\0\0\0"), "B.esp");
  const auto c = fo4::read_plugin(make_override("\x04\0\0\0"), "C.esp");
  const std::vector<const fo4::Plugin*> order{&base, &a, &b, &c};
  const auto graph = fo4::ConflictGraph::build(order);
  const auto key = fo4::FormKey::parse("000800:Master.esm");
  const std::vector<fo4::ModGroupHide> hides{
      {PluginKey::from_filename("B.esp"), PluginKey::from_filename("A.esp")}};
  const auto hidden = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal, {}, hides});
  ASSERT_EQ(hidden.roles.size(), 4u);
  EXPECT_EQ(hidden.roles[1], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(hidden.roles[0], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(hidden.roles[2], fo4::ConflictRole::hidden_by_modgroup);
  for (const auto& sub : hidden.subrecords) EXPECT_EQ(sub.roles.size(), 4u);
  const auto plain = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal});
  EXPECT_NE(plain.roles[1], fo4::ConflictRole::hidden_by_modgroup);
  const std::vector<fo4::ModGroupHide> edge{
      {PluginKey::from_filename("C.esp"), PluginKey::from_filename("A.esp")},
      {PluginKey::from_filename("B.esp"), PluginKey::from_filename("Master.esm")}};
  const auto kept = fo4::classify_record_conflict(
      graph, fo4::ConflictQuery{order, key, fo4::ConflictPriority::normal, {}, edge});
  EXPECT_EQ(kept.roles[1], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(kept.roles[0], fo4::ConflictRole::hidden_by_modgroup);
  EXPECT_NE(kept.roles[3], fo4::ConflictRole::hidden_by_modgroup);
}
namespace delta_patch_tests {
namespace {
struct Rec {
  std::uint32_t form_id;
  std::string_view value;
};
fo4::Plugin make(std::string_view name, const std::vector<Rec>& records, bool with_master = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  for (const auto& rec : records) {
    const auto record = fo4::test::begin_record(out, "MISC", 0, rec.form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
    fo4::test::write_subrecord(out, "DATA", rec.value);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, name);
}
std::vector<const fo4::Record*> records_of(const fo4::Plugin& plugin) {
  std::vector<const fo4::Record*> out;
  for (const auto& group : plugin.groups) {
    fo4::visit_group_records(group, [&](const fo4::Record& record) { out.push_back(&record); });
  }
  return out;
}
}  // namespace
TEST(PluginDelta, KeepsChangedAndNewRecordsAndDeletesRemovedOnes) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}, {0x801, "bbbb"}, {0x803, "dddd"}});
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}, {0x801, "BBBB"}, {0x802, "cccc"}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 0u);
  EXPECT_EQ(result.kept, 3u);
  const auto records = records_of(result.plugin);
  ASSERT_EQ(records.size(), 3u);
  EXPECT_EQ(records[0]->header.form_id.value(), 0x801u);
  EXPECT_EQ(records[1]->header.form_id.value(), 0x802u);
  EXPECT_EQ(records[2]->header.form_id.value(), 0x803u);
  EXPECT_FALSE(records[0]->header.flags.is_deleted());
  EXPECT_TRUE(records[2]->header.flags.is_deleted());
  EXPECT_TRUE(records[2]->subrecords.empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(result.plugin), "Patch.esp");
  EXPECT_EQ(records_of(reread).size(), 3u);
}
TEST(PluginDelta, IdenticalVersionsLeaveAnEmptyPatch) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}});
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.kept, 0u);
  EXPECT_TRUE(records_of(result.plugin).empty());
}
TEST(PluginDelta, RenamedVersionsStillMatchLocalRecords) {
  const auto older = make("Mod_v1.esp", {{0x800, "aaaa"}, {0x801, "bbbb"}});
  const auto newer = make("Mod_v2.esp", {{0x800, "aaaa"}, {0x801, "BBBB"}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 1u);
  EXPECT_EQ(result.deleted_added, 0u);
  ASSERT_EQ(records_of(result.plugin).size(), 1u);
}
TEST(PluginDelta, DifferentMastersAreRefused) {
  const auto older = make("Mod.esp", {{0x800, "aaaa"}}, false);
  const auto newer = make("Mod.esp", {{0x800, "aaaa"}}, true);
  EXPECT_THROW(fo4::create_plugin_delta(older, newer), std::invalid_argument);
}
TEST(ReferenceRemapList, ReadsTheXeditCsvAndSkipsBadLines) {
  const std::string text =
      "Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID\r\n"
      "MISC,Old.esm,2048,OldThing,NewThing,New.esp,$801\r\n"
      "MISC,Old.esm,99999999,A,B,New.esp,1\r\n"
      "MISC,Old.esm,1\r\n"
      "MISC,Same.esp,1,A,A,same.esp,$1\r\n";
  const auto list = fo4::parse_reference_remap_list(text);
  ASSERT_EQ(list.entries.size(), 1u);
  EXPECT_EQ(list.entries[0].line, 2u);
  EXPECT_EQ(list.entries[0].from, "000800:Old.esm");
  EXPECT_EQ(list.entries[0].to, "000801:New.esp");
  EXPECT_EQ(list.entries[0].signature, "MISC");
  EXPECT_EQ(list.entries[0].new_editor_id, "NewThing");
  ASSERT_EQ(list.messages.size(), 3u);
  EXPECT_NE(list.messages[0].find("line 3"), std::string::npos);
  EXPECT_NE(list.messages[1].find("line 4"), std::string::npos);
  EXPECT_NE(list.messages[2].find("identical"), std::string::npos);
}
TEST(ReferenceRemapList, ReadsPlainPairLists) {
  const auto list = fo4::parse_reference_remap_list(
      "from,to\n# note\n000800:A.esp, 000801:B.esp\nOldEdid,NewEdid\nlonely\n");
  ASSERT_EQ(list.entries.size(), 2u);
  EXPECT_EQ(list.entries[0].from, "000800:A.esp");
  EXPECT_EQ(list.entries[0].to, "000801:B.esp");
  EXPECT_EQ(list.entries[1].from, "OldEdid");
  EXPECT_EQ(list.messages.size(), 1u);
}
}  // namespace delta_patch_tests
TEST(ModGroups, LoadsGroupsFromAModgroupsFileBesideALoadedPlugin) {
  const auto dir = std::filesystem::temp_directory_path() / "fo4_modgroups_beside";
  std::filesystem::create_directories(dir);
  std::ofstream(dir / "A.modgroups") << "[Pack]\nA.esp\nB.esp\n";
  std::ofstream(dir / "B.modgroups") << "[pack]\nC.esp\n[Other]\nC.esp\nD.esp\n";
  const std::vector<std::filesystem::path> paths{dir / "A.esp", dir / "A.esl", dir / "B.esp", dir / "None.esp"};
  const auto groups = fo4::load_mod_groups_beside(paths);
  std::filesystem::remove_all(dir);
  ASSERT_EQ(groups.size(), 2u);
  EXPECT_EQ(groups[0].name, "Pack");
  EXPECT_EQ(groups[0].items.size(), 2u);
  EXPECT_EQ(groups[1].name, "Other");
}
}  // namespace sec_test_modgroups
