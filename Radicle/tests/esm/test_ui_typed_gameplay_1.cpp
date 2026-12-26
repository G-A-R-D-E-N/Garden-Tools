#include "esm_test_helpers.hpp"
#include "test_ui_records_fixture.hpp"

namespace sec_test_ui_records_p1 {
using namespace test_ui_records_shared;
TEST_F(UiRecordDecode, ConstructibleObjectReadsBenchCreatedObjectCategoriesAndComponents) {
  const auto cobj = fo4::forms::decode_constructible_object(plugin(k_cobj), record(k_cobj));
  EXPECT_EQ(cobj.workbench_keyword, key(k_workbench));
  EXPECT_EQ(cobj.created_object, key(k_created));
  ASSERT_EQ(cobj.category_keywords.size(), 2u);
  EXPECT_EQ(cobj.category_keywords[1], key(k_cat_b));
  EXPECT_EQ(cobj.created_count, 3);
  EXPECT_EQ(cobj.priority, 7);
  ASSERT_EQ(cobj.components.size(), 1u);
  EXPECT_EQ(cobj.components[0].component, key(k_cmpo_item));
  EXPECT_EQ(cobj.components[0].count, 4u);
  ASSERT_TRUE(cobj.description.has_value());
  EXPECT_EQ(cobj.description->text, "Make it");
}
TEST_F(UiRecordDecode, PerkReadsNextRankNamesAndData) {
  const auto perk = fo4::forms::decode_perk_info(plugin(k_perk_one), record(k_perk_one));
  EXPECT_EQ(perk.next_perk, key(k_perk_two));
  ASSERT_TRUE(perk.data.has_value());
  EXPECT_EQ(perk.data->level, 2);
  EXPECT_EQ(perk.data->num_ranks, 3);
  EXPECT_EQ(perk.data->playable, 1);
  EXPECT_EQ(perk.full_name->text, "Rank One");
  const auto last = fo4::forms::decode_perk_info(plugin(k_perk_two), record(k_perk_two));
  EXPECT_FALSE(last.next_perk.has_value());
  EXPECT_FALSE(last.data.has_value());
}
TEST_F(UiRecordDecode, PerkWithEffectsKeepsItsFiveByteHeaderDataAndIgnoresEffectData) {
  const auto perk = fo4::forms::decode_perk_info(plugin(k_perk_effects), record(k_perk_effects));
  ASSERT_TRUE(perk.data.has_value());
  EXPECT_EQ(perk.data->level, 2);
  EXPECT_EQ(perk.data->num_ranks, 3);
  EXPECT_EQ(perk.data->playable, 1);
  EXPECT_EQ(perk.next_perk, key(k_perk_two));
  EXPECT_EQ(perk.full_name->text, "Effects");
}
TEST_F(UiRecordDecode, PerkEntryPointsListsOnlyEntryPointEffectsWithRawBytesFloatValueAndTabConditions) {
  const auto perk = fo4::forms::decode_perk_entry_points(plugin(k_perk_barter), record(k_perk_barter));
  EXPECT_EQ(perk.key, key(k_perk_barter));
  ASSERT_EQ(perk.effects.size(), 3u);
  const auto& buy = perk.effects[0];
  EXPECT_EQ(buy.entry_point, k_entry_mod_buy_prices);
  EXPECT_EQ(buy.function, 3);
  EXPECT_EQ(buy.rank, 1);
  EXPECT_EQ(buy.priority, 5);
  EXPECT_EQ(buy.parameter_type, std::optional<std::uint8_t>(1));
  EXPECT_EQ(buy.value, std::optional<float>(0.5f));
  ASSERT_EQ(buy.tabs.size(), 1u);
  EXPECT_EQ(buy.tabs[0].run_on, 0);
  ASSERT_EQ(buy.tabs[0].conditions.size(), 1u);
  EXPECT_EQ(buy.tabs[0].conditions[0].function, k_has_perk);
  ASSERT_EQ(buy.tabs[0].condition_links.size(), 1u);
  EXPECT_EQ(buy.tabs[0].condition_links[0].param1, key(k_perk_one));
  const auto& sell = perk.effects[1];
  EXPECT_EQ(sell.entry_point, k_entry_mod_sell_prices);
  EXPECT_EQ(sell.function, 2);
  EXPECT_EQ(sell.value, std::optional<float>(1.5f));
  EXPECT_TRUE(sell.tabs.empty());
  const auto& range = perk.effects[2];
  EXPECT_EQ(range.function, 4);
  EXPECT_EQ(range.parameter_type, std::optional<std::uint8_t>(2));
  EXPECT_FALSE(range.value.has_value());
}
TEST_F(UiRecordDecode, PerkEntryPointsExposeEveryTypedParameterShape) {
  const auto barter = fo4::forms::decode_perk_entry_points(plugin(k_perk_barter), record(k_perk_barter));
  ASSERT_EQ(barter.effects.size(), 3u);
  EXPECT_EQ(barter.effects[0].function_type, 1);
  EXPECT_FALSE(barter.effects[0].value_pair.has_value());
  EXPECT_EQ(barter.effects[2].function_type, 2);
  ASSERT_TRUE(barter.effects[2].value_pair.has_value());
  EXPECT_FLOAT_EQ(barter.effects[2].value_pair->first, 1.0f);
  EXPECT_FLOAT_EQ(barter.effects[2].value_pair->second, 2.0f);
  EXPECT_FALSE(barter.effects[2].value.has_value());
  const auto typed = fo4::forms::decode_perk_entry_points(plugin(k_perk_typed), record(k_perk_typed));
  ASSERT_EQ(typed.effects.size(), 5u);
  EXPECT_EQ(typed.effects[0].function_type, 5);
  ASSERT_TRUE(typed.effects[0].form.has_value());
  EXPECT_EQ(*typed.effects[0].form, key(k_workbench));
  EXPECT_FALSE(typed.effects[0].value.has_value());
  EXPECT_EQ(typed.effects[1].function_type, 8);
  ASSERT_TRUE(typed.effects[1].actor_value.has_value());
  EXPECT_EQ(typed.effects[1].actor_value->first, key(k_cat_a));
  EXPECT_FLOAT_EQ(typed.effects[1].actor_value->second, 1.0f);
  EXPECT_EQ(typed.effects[2].function_type, 2);
  ASSERT_TRUE(typed.effects[2].value_pair.has_value());
  EXPECT_FLOAT_EQ(typed.effects[2].value_pair->first, 30.0f);
  EXPECT_FLOAT_EQ(typed.effects[2].value_pair->second, 2.0f);
  EXPECT_FALSE(typed.effects[2].actor_value.has_value());
  EXPECT_EQ(typed.effects[3].function_type, 6);
  ASSERT_TRUE(typed.effects[3].text.has_value());
  EXPECT_EQ(*typed.effects[3].text, "Hello");
  EXPECT_EQ(typed.effects[4].function_type, 0);
  EXPECT_FALSE(typed.effects[4].form.has_value());
  EXPECT_FALSE(typed.effects[4].actor_value.has_value());
  EXPECT_FALSE(typed.effects[4].text.has_value());
}
TEST_F(UiRecordDecode, PerkEntryPointsLeaveTypedFieldsEmptyForAnUnresolvableLinkOrUnknownShape) {
  const auto info = fo4::forms::decode_perk_entry_points(plugin(k_perk_unresolved), record(k_perk_unresolved));
  ASSERT_EQ(info.effects.size(), 4u);
  EXPECT_EQ(info.effects[0].function_type, 5);
  EXPECT_FALSE(info.effects[0].form.has_value());
  EXPECT_EQ(info.effects[1].function_type, 8);
  EXPECT_FALSE(info.effects[1].actor_value.has_value());
  EXPECT_EQ(info.effects[2].function_type, 9);
  EXPECT_FALSE(info.effects[2].value.has_value());
  EXPECT_FALSE(info.effects[2].value_pair.has_value());
  EXPECT_FALSE(info.effects[2].form.has_value());
  EXPECT_FALSE(info.effects[2].actor_value.has_value());
  EXPECT_FALSE(info.effects[2].text.has_value());
  EXPECT_EQ(info.effects[3].function_type, 1);
  ASSERT_TRUE(info.effects[3].value.has_value());
  EXPECT_FLOAT_EQ(*info.effects[3].value, 0.5f);
}
TEST_F(UiRecordDecode, PerkEntryPointsIsEmptyWithoutEffectsAndRejectsANonPerk) {
  EXPECT_TRUE(fo4::forms::decode_perk_entry_points(plugin(k_perk_two), record(k_perk_two)).effects.empty());
  EXPECT_EQ(fo4::forms::decode_perk_entry_points(plugin(k_perk_effects), record(k_perk_effects)).effects.size(), 1u);
  EXPECT_THROW(fo4::forms::decode_perk_entry_points(plugin(k_cobj), record(k_cobj)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_perk_entry_points(plugin(k_perk_barter_short_ctda), record(k_perk_barter_short_ctda)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, PerkAcceptsThreeAndFourByteDataAndDefaultsTheMissingFlagsToZero) {
  const auto three = fo4::forms::decode_perk_info(plugin(k_perk_data3), record(k_perk_data3));
  ASSERT_TRUE(three.data.has_value());
  EXPECT_EQ(three.data->trait, 1);
  EXPECT_EQ(three.data->level, 4);
  EXPECT_EQ(three.data->num_ranks, 6);
  EXPECT_EQ(three.data->playable, 0);
  EXPECT_EQ(three.data->hidden, 0);
  const auto four = fo4::forms::decode_perk_info(plugin(k_perk_data4), record(k_perk_data4));
  ASSERT_TRUE(four.data.has_value());
  EXPECT_EQ(four.data->level, 5);
  EXPECT_EQ(four.data->num_ranks, 7);
  EXPECT_EQ(four.data->playable, 1);
  EXPECT_EQ(four.data->hidden, 0);
}
TEST_F(UiRecordDecode, PerkRejectsTwoByteDataAndAnIconWithAnEmbeddedNul) {
  EXPECT_THROW(fo4::forms::decode_perk_info(plugin(k_perk_short_data), record(k_perk_short_data)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_perk_info(plugin(k_perk_nul_icon), record(k_perk_nul_icon)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, NoteRejectsShortDataAndAProgramFileWithoutATerminator) {
  EXPECT_THROW(fo4::forms::decode_note_info(plugin(k_note_short_data), record(k_note_short_data)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_note_info(plugin(k_note_open_string), record(k_note_open_string)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, ConstructibleObjectRejectsBadFnamLengthAndShortIntv) {
  EXPECT_THROW(fo4::forms::decode_constructible_object(plugin(k_cobj_bad_fnam), record(k_cobj_bad_fnam)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_constructible_object(plugin(k_cobj_short_intv), record(k_cobj_short_intv)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, ConstructibleObjectSkipsNullComponentFormIds) {
  const auto cobj = fo4::forms::decode_constructible_object(plugin(k_cobj_null_component), record(k_cobj_null_component));
  EXPECT_TRUE(cobj.components.empty());
}
TEST_F(UiRecordDecode, MiscComponentAndTerminalRejectTruncatedSubrecords) {
  EXPECT_THROW(fo4::forms::decode_misc_info(plugin(k_misc_short_data), record(k_misc_short_data)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_component_info(plugin(k_cmpo_short_data), record(k_cmpo_short_data)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_terminal_info(plugin(k_term_bad_cnto), record(k_term_bad_cnto)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, NoteReadsTypeProgramTargetAndValue) {
  const auto note = fo4::forms::decode_note_info(plugin(k_note), record(k_note));
  EXPECT_EQ(note.type, 2);
  EXPECT_EQ(note.program_file, "game.swf");
  EXPECT_EQ(note.target, key(k_term));
  EXPECT_EQ(note.value, 5u);
  EXPECT_FLOAT_EQ(*note.weight, 0.5f);
  const auto bare = fo4::forms::decode_note_info(plugin(k_note_bare), record(k_note_bare));
  EXPECT_FALSE(bare.type.has_value());
  EXPECT_FALSE(bare.target.has_value());
}
TEST_F(UiRecordDecode, BodyPartDataGroupsPartsByNameAndNodeAndReadsNodeData) {
  const auto data = fo4::forms::decode_body_part_data(plugin(k_bptd), record(k_bptd));
  ASSERT_EQ(data.parts.size(), 3u);
  const auto& torso = data.parts[0];
  EXPECT_EQ(torso.name->text, "Torso");
  EXPECT_EQ(torso.part_node, "Torso_Node");
  EXPECT_EQ(torso.vats_target, "TorsoVATS");
  ASSERT_TRUE(torso.data.has_value());
  EXPECT_FLOAT_EQ(torso.data->damage_mult, 1.5f);
  EXPECT_EQ(torso.data->flags, 0x09);
  EXPECT_EQ(torso.data->part_type, 0);
  EXPECT_EQ(torso.data->health_percent, 100);
  EXPECT_EQ(torso.data->actor_value, key(k_perk_one));
  EXPECT_EQ(torso.data->to_hit_chance, 35);
  EXPECT_EQ(torso.data->explodable_explosion_chance, 10);
  EXPECT_EQ(torso.data->non_lethal_dismemberment_chance, 20);
  EXPECT_EQ(torso.data->geometry_segment_index, 3);
  const auto& look_at = data.parts[1];
  EXPECT_FALSE(look_at.name.has_value());
  EXPECT_EQ(look_at.part_node, "LookAt_Node");
  EXPECT_EQ(look_at.vats_target, "LookAtVATS");
  EXPECT_EQ(look_at.data->part_type, 3);
  EXPECT_FALSE(look_at.data->actor_value.has_value());
  const auto& head = data.parts[2];
  EXPECT_EQ(head.name->text, "Head");
  EXPECT_EQ(head.part_node, "Head_Node");
  EXPECT_FALSE(head.vats_target.has_value());
  EXPECT_FALSE(head.data.has_value());
  EXPECT_TRUE(fo4::forms::decode_body_part_data(plugin(k_bptd_bare), record(k_bptd_bare)).parts.empty());
}
TEST_F(UiRecordDecode, BodyPartDataRejectsAShortNodeAnOrphanNodeAndADuplicateTarget) {
  for (const auto local : {k_bptd_short_node, k_bptd_orphan_node, k_bptd_duplicate_target}) {
    EXPECT_THROW(fo4::forms::decode_body_part_data(plugin(local), record(local)), fo4::forms::UiRecordError) << local;
  }
}
TEST_F(UiRecordsCApi, BodyPartDataDecodeExposesPartsAndFreeReleasesThem) {
  radicle_body_part_data_info* info = nullptr;
  ASSERT_EQ(radicle_body_part_data_decode(env_, winner(k_bptd), &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->record.local_id, k_bptd);
  ASSERT_EQ(info->part_count, 3u);
  EXPECT_STREQ(info->parts[0].name.text, "Torso");
  EXPECT_STREQ(info->parts[0].part_node, "Torso_Node");
  EXPECT_STREQ(info->parts[0].vats_target, "TorsoVATS");
  EXPECT_EQ(info->parts[0].has_data, 1);
  EXPECT_FLOAT_EQ(info->parts[0].damage_mult, 1.5f);
  EXPECT_EQ(info->parts[0].flags, 0x09);
  EXPECT_EQ(info->parts[0].part_type, RADICLE_BODY_PART_TORSO);
  EXPECT_EQ(info->parts[0].health_percent, 100);
  EXPECT_EQ(info->parts[0].actor_value.local_id, k_perk_one);
  EXPECT_EQ(info->parts[0].to_hit_chance, 35);
  EXPECT_EQ(info->parts[0].explodable_explosion_chance, 10);
  EXPECT_EQ(info->parts[0].non_lethal_dismemberment_chance, 20);
  EXPECT_EQ(info->parts[0].geometry_segment_index, 3);
  EXPECT_EQ(info->parts[1].name.kind, RADICLE_NAME_ABSENT);
  EXPECT_EQ(info->parts[1].part_type, RADICLE_BODY_PART_LOOK_AT);
  EXPECT_EQ(info->parts[1].actor_value.plugin, nullptr);
  EXPECT_EQ(info->parts[2].has_data, 0);
  EXPECT_EQ(info->parts[2].vats_target, nullptr);
  radicle_body_part_data_free(info);
  EXPECT_EQ(radicle_body_part_data_decode(env_, winner(k_bptd_bare), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->part_count, 0u);
  EXPECT_EQ(info->parts, nullptr);
  radicle_body_part_data_free(info);
}
TEST_F(UiRecordsCApi, BodyPartDataDecodeRejectsTheWrongSignatureAndMalformedRecords) {
  radicle_body_part_data_info* info = nullptr;
  EXPECT_EQ(radicle_body_part_data_decode(env_, winner(k_cobj), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_body_part_data_decode(env_, winner(k_bptd_short_node), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  radicle_body_part_data_free(nullptr);
}
TEST_F(UiRecordDecode, TerminalGroupsBodyTextsMenuItemsAndHolotapes) {
  const auto term = fo4::forms::decode_terminal_info(plugin(k_term), record(k_term));
  EXPECT_EQ(term.header_text->text, "Header");
  EXPECT_EQ(term.welcome_text->text, "Welcome");
  ASSERT_EQ(term.body_texts.size(), 2u);
  EXPECT_EQ(term.body_texts[0].condition_count, 1u);
  EXPECT_EQ(term.body_texts[1].condition_count, 0u);
  ASSERT_EQ(term.body_texts[0].conditions.size(), 1u);
  EXPECT_EQ(term.body_texts[0].conditions[0].function, k_has_perk);
  EXPECT_FLOAT_EQ(term.body_texts[0].conditions[0].comparison_float(), 1.0f);
  ASSERT_EQ(term.body_texts[0].condition_links.size(), 1u);
  EXPECT_EQ(term.body_texts[0].condition_links[0].param1, key(k_perk_one));
  EXPECT_TRUE(term.body_texts[1].conditions.empty());
  EXPECT_TRUE(term.body_texts[1].condition_links.empty());
  ASSERT_EQ(term.menu_items.size(), 2u);
  EXPECT_EQ(term.menu_items[0].item_text->text, "Open");
  EXPECT_EQ(term.menu_items[0].response_text->text, "Opening");
  EXPECT_EQ(term.menu_items[0].type, 4);
  EXPECT_EQ(term.menu_items[0].item_id, 9);
  EXPECT_EQ(term.menu_items[0].submenu, key(k_term_sub));
  EXPECT_EQ(term.menu_items[0].condition_count, 2u);
  ASSERT_EQ(term.menu_items[0].conditions.size(), 2u);
  ASSERT_EQ(term.menu_items[0].condition_links.size(), 2u);
  EXPECT_EQ(term.menu_items[0].condition_links[0].param1, key(k_perk_two));
  EXPECT_FALSE(term.menu_items[0].condition_links[0].global.has_value());
  EXPECT_TRUE(term.menu_items[0].conditions[1].use_global());
  EXPECT_EQ(term.menu_items[0].condition_links[1].global, key(k_cat_a));
  EXPECT_EQ(term.menu_items[0].condition_links[1].param1, key(k_perk_one));
  EXPECT_TRUE(term.menu_items[1].conditions.empty());
  EXPECT_EQ(term.menu_items[1].type, 8);
  EXPECT_EQ(term.menu_items[1].display_text->text, "Shown text");
  EXPECT_EQ(term.menu_items[1].image, "pic.dds");
  EXPECT_FALSE(term.menu_items[1].submenu.has_value());
  ASSERT_EQ(term.holotapes.size(), 1u);
  EXPECT_EQ(term.holotapes[0].holotape, key(k_holotape));
  EXPECT_EQ(term.holotapes[0].count, 2);
}
TEST_F(UiRecordDecode, TerminalRejectsAConditionThatDoesNotRoundTrip) {
  EXPECT_THROW(fo4::forms::decode_terminal_info(plugin(k_term_short_body_ctda), record(k_term_short_body_ctda)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_terminal_info(plugin(k_term_short_item_ctda), record(k_term_short_item_ctda)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, TerminalRejectsAMenuItemWithTwoSeparatedConditionLists) {
  EXPECT_THROW(fo4::forms::decode_terminal_info(plugin(k_term_split_item_lists), record(k_term_split_item_lists)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, TerminalIgnoresAConditionAfterASubrecordOutsideTheBodyScope) {
  const auto term = fo4::forms::decode_terminal_info(plugin(k_term_ctda_after_cnto), record(k_term_ctda_after_cnto));
  ASSERT_EQ(term.body_texts.size(), 1u);
  EXPECT_EQ(term.body_texts[0].condition_count, 1u);
  ASSERT_EQ(term.body_texts[0].condition_links.size(), 1u);
  EXPECT_EQ(term.body_texts[0].condition_links[0].param1, key(k_perk_one));
  ASSERT_EQ(term.holotapes.size(), 1u);
}
TEST_F(UiRecordDecode, TerminalMenuItemKeepsConditionParameterStrings) {
  const auto term = fo4::forms::decode_terminal_info(plugin(k_term_strings), record(k_term_strings));
  ASSERT_EQ(term.menu_items.size(), 1u);
  ASSERT_EQ(term.menu_items[0].conditions.size(), 1u);
  EXPECT_EQ(term.menu_items[0].conditions[0].parameter1_string, "first text");
  EXPECT_EQ(term.menu_items[0].conditions[0].parameter2_string, "second text");
}
TEST_F(UiRecordDecode, TerminalRejectsAnItemSubrecordOutsideAMenuItem) {
  EXPECT_THROW(fo4::forms::decode_terminal_info(plugin(k_term_orphan), record(k_term_orphan)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, MiscReadsSignedValueAndWeightAndComponentReadsItsLinks) {
  const auto misc = fo4::forms::decode_misc_info(plugin(k_misc_item), record(k_misc_item));
  EXPECT_EQ(misc.value, -2);
  EXPECT_FLOAT_EQ(*misc.weight, 1.5f);
  const auto cmpo = fo4::forms::decode_component_info(plugin(k_cmpo_item), record(k_cmpo_item));
  EXPECT_EQ(cmpo.auto_calc_value, 3u);
  EXPECT_EQ(cmpo.scrap_item, key(k_misc_item));
}
TEST_F(UiRecordDecode, ActivatorReadsActivateTextFlagsKeywordSoundsAndWater) {
  const auto acti = fo4::forms::decode_activator_info(plugin(k_acti), record(k_acti));
  EXPECT_EQ(acti.full_name->text, "Lever");
  EXPECT_EQ(acti.activate_text->text, "Pull");
  EXPECT_EQ(acti.flags, 2);
  EXPECT_EQ(acti.interaction_keyword, key(k_workbench));
  EXPECT_EQ(acti.looping_sound, key(k_created));
  EXPECT_EQ(acti.activation_sound, key(k_cat_a));
  EXPECT_EQ(acti.water_type, key(k_cat_b));
  const auto bare = fo4::forms::decode_activator_info(plugin(k_bare_acti), record(k_bare_acti));
  EXPECT_FALSE(bare.activate_text.has_value());
  EXPECT_FALSE(bare.flags.has_value());
  EXPECT_FALSE(bare.interaction_keyword.has_value());
}
TEST_F(UiRecordDecode, ContainerReadsItemsInOrderDropsNullItemsAndReadsDataAndSounds) {
  const auto cont = fo4::forms::decode_container_info(plugin(k_cont), record(k_cont));
  ASSERT_EQ(cont.items.size(), 2u);
  EXPECT_EQ(cont.items[0].item, key(k_misc_item));
  EXPECT_EQ(cont.items[0].count, 3);
  EXPECT_EQ(cont.items[1].item, key(k_cmpo_item));
  EXPECT_EQ(cont.items[1].count, -1);
  EXPECT_EQ(cont.flags, 0x02);
  EXPECT_FLOAT_EQ(*cont.weight, 12.5f);
  EXPECT_EQ(cont.open_sound, key(k_created));
  EXPECT_EQ(cont.close_sound, key(k_cat_a));
  EXPECT_EQ(cont.take_all_sound, key(k_cat_b));
  EXPECT_EQ(cont.filter_list, key(k_perk_one));
  EXPECT_THROW(fo4::forms::decode_container_info(plugin(k_cont_bad_cnto), record(k_cont_bad_cnto)), fo4::forms::UiRecordError);
}
TEST_F(UiRecordDecode, DoorReadsSoundsFlagsAlternateTextAndRandomDestinations) {
  const auto door = fo4::forms::decode_door_info(plugin(k_door), record(k_door));
  EXPECT_EQ(door.open_sound, key(k_created));
  EXPECT_EQ(door.close_sound, key(k_cat_a));
  EXPECT_EQ(door.loop_sound, key(k_cat_b));
  EXPECT_EQ(door.flags, 0x0A);
  EXPECT_EQ(door.open_text->text, "Unlock");
  EXPECT_EQ(door.close_text->text, "Lock");
  ASSERT_EQ(door.random_destinations.size(), 2u);
  EXPECT_EQ(door.random_destinations[0], key(k_misc_item));
  EXPECT_EQ(door.random_destinations[1], key(k_cmpo_item));
}
TEST_F(UiRecordDecode, FurnitureReadsBenchMarkersEntryPointsAndMarkerParametersByFormVersion) {
  const auto furn = fo4::forms::decode_furniture_info(plugin(k_furn), record(k_furn));
  EXPECT_EQ(furn.activate_text->text, "Sit");
  EXPECT_EQ(furn.full_name->text, "Chair");
  EXPECT_EQ(furn.flags, 2);
  EXPECT_EQ(furn.marker_flags, 0x80400003u);
  EXPECT_EQ(furn.bench_type, 7);
  EXPECT_EQ(furn.drinking_water_type, key(k_cat_a));
  EXPECT_EQ(furn.associated_form, key(k_perk_one));
  ASSERT_EQ(furn.items.size(), 1u);
  ASSERT_EQ(furn.markers.size(), 2u);
  EXPECT_EQ(furn.markers[0].index, 0);
  EXPECT_EQ(furn.markers[0].disabled_entry_points, 3);
  EXPECT_EQ(furn.markers[1].index, 1);
  EXPECT_FALSE(furn.markers[1].disabled_entry_points.has_value());
  ASSERT_EQ(furn.entry_points.size(), 2u);
  EXPECT_EQ(furn.entry_points[0].anim_type, 1);
  EXPECT_EQ(furn.entry_points[0].entry_points, 0x0009);
  EXPECT_EQ(furn.entry_points[1].anim_type, 4);
  EXPECT_EQ(furn.marker_model, "Chair.nif");
  ASSERT_EQ(furn.marker_params.size(), 2u);
  EXPECT_FLOAT_EQ(furn.marker_params[0].offset[2], 3.0f);
  EXPECT_FLOAT_EQ(furn.marker_params[0].rotation_z, 1.5f);
  EXPECT_EQ(furn.marker_params[0].keyword, key(k_workbench));
  EXPECT_EQ(furn.marker_params[0].entry_types, 0x05);
  EXPECT_FALSE(furn.marker_params[1].keyword.has_value());
  const auto old = fo4::forms::decode_furniture_info(plugin(k_furn_old), record(k_furn_old));
  ASSERT_EQ(old.marker_params.size(), 2u);
  EXPECT_FLOAT_EQ(old.marker_params[0].offset[0], 4.0f);
  EXPECT_EQ(old.marker_params[0].keyword, key(k_workbench));
  EXPECT_EQ(old.marker_params[0].entry_types, 0);
  EXPECT_THROW(fo4::forms::decode_furniture_info(plugin(k_furn_bad_snam), record(k_furn_bad_snam)), fo4::forms::UiRecordError);
  EXPECT_THROW(fo4::forms::decode_furniture_info(plugin(k_furn_orphan_nam0), record(k_furn_orphan_nam0)), fo4::forms::UiRecordError);
}
TEST(UiRecordLock, ClassifiesLevelBandsAndSpecialValues) {
  using fo4::forms::LockKind;
  using fo4::forms::classify_lock_level;
  EXPECT_EQ(classify_lock_level(0), LockKind::none);
  EXPECT_EQ(classify_lock_level(1), LockKind::novice);
  EXPECT_EQ(classify_lock_level(49), LockKind::novice);
  EXPECT_EQ(classify_lock_level(50), LockKind::advanced);
  EXPECT_EQ(classify_lock_level(75), LockKind::expert);
  EXPECT_EQ(classify_lock_level(100), LockKind::master);
  EXPECT_EQ(classify_lock_level(250), LockKind::master);
  EXPECT_EQ(classify_lock_level(251), LockKind::barred);
  EXPECT_EQ(classify_lock_level(254), LockKind::inaccessible);
  EXPECT_EQ(classify_lock_level(255), LockKind::requires_key);
}
TEST_F(UiRecordsCApi, TerminalConditionStringsAreExposedForMenuItemRows) {
  radicle_terminal_info* info = nullptr;
  ASSERT_EQ(radicle_terminal_decode(env_, winner(k_term_strings), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info->menu_item_count, 1u);
  ASSERT_EQ(info->menu_items[0].condition_count, 1u);
  EXPECT_STREQ(info->menu_items[0].conditions[0].parameter1_string, "first text");
  EXPECT_STREQ(info->menu_items[0].conditions[0].parameter2_string, "second text");
  radicle_terminal_free(info);
}
TEST_F(UiRecordsCApi, TerminalDecodeExposesItemsAndFreeReleasesThem) {
  radicle_terminal_info* info = nullptr;
  ASSERT_EQ(radicle_terminal_decode(env_, winner(k_term), &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->full_name.kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(info->full_name.text, "Terminal");
  ASSERT_EQ(info->menu_item_count, 2u);
  EXPECT_EQ(info->menu_items[0].type, RADICLE_TERMINAL_ITEM_SUBMENU);
  EXPECT_EQ(info->menu_items[0].submenu.local_id, k_term_sub);
  EXPECT_EQ(info->menu_items[0].condition_count, 2u);
  ASSERT_NE(info->menu_items[0].conditions, nullptr);
  EXPECT_EQ(info->menu_items[0].conditions[0].function, k_has_perk);
  EXPECT_EQ(info->menu_items[0].condition_links[0].param1.local_id, k_perk_two);
  EXPECT_STREQ(info->menu_items[0].condition_links[0].param1.plugin, "Base.esm");
  EXPECT_EQ(info->menu_items[0].condition_links[1].global.local_id, k_cat_a);
  EXPECT_EQ(info->menu_items[1].conditions, nullptr);
  EXPECT_EQ(info->menu_items[1].condition_links, nullptr);
  ASSERT_NE(info->body_texts[0].conditions, nullptr);
  EXPECT_EQ(info->body_texts[0].condition_links[0].param1.local_id, k_perk_one);
  EXPECT_EQ(info->body_texts[1].conditions, nullptr);
  EXPECT_EQ(info->menu_items[1].submenu.plugin, nullptr);
  ASSERT_EQ(info->holotape_count, 1u);
  EXPECT_EQ(info->holotapes[0].count, 2);
  radicle_terminal_free(info);
}
TEST_F(UiRecordDecode, ConstructibleObjectReadsPerkConditionsWithMasterResolvedKeys) {
  const auto cobj = fo4::forms::decode_constructible_object(plugin(k_cobj_gated), record(k_cobj_gated));
  ASSERT_EQ(cobj.conditions.size(), 3u);
  ASSERT_EQ(cobj.condition_links.size(), 3u);
  EXPECT_EQ(cobj.conditions[0].function, k_has_perk);
  EXPECT_EQ(cobj.conditions[0].flags_byte, 0);
  EXPECT_FLOAT_EQ(cobj.conditions[0].comparison_float(), 1.0f);
  EXPECT_EQ(cobj.conditions[0].param1, static_cast<std::int32_t>(k_perk_one));
  EXPECT_EQ(cobj.condition_links[0].param1, key(k_perk_one));
  EXPECT_FALSE(cobj.condition_links[0].global.has_value());
  EXPECT_EQ(cobj.condition_links[1].param1, key(k_perk_two));
  EXPECT_TRUE(cobj.conditions[2].use_global());
  EXPECT_EQ(cobj.condition_links[2].global, key(k_cat_a));
  EXPECT_TRUE(fo4::forms::decode_constructible_object(plugin(k_cobj), record(k_cobj)).conditions.empty());
}
TEST_F(UiRecordDecode, MiscReadsScrapComponentsInOrderAndDropsNullLinks) {
  const auto misc = fo4::forms::decode_misc_info(plugin(k_misc_scrap), record(k_misc_scrap));
  EXPECT_EQ(misc.value, 4);
  EXPECT_FLOAT_EQ(*misc.weight, 3.0f);
  const std::vector<fo4::forms::ComponentEntry> expected{
      {key(k_cmpo_item), 2}, {key(k_cmpo_three), 2}, {key(k_cmpo_two), 2}};
  EXPECT_EQ(misc.components, expected);
  EXPECT_TRUE(fo4::forms::decode_misc_info(plugin(k_misc_item), record(k_misc_item)).components.empty());
}
TEST_F(UiRecordsCApi, ConstructibleObjectDecodeExposesConditionRowsAndResolvedLinks) {
  radicle_constructible_object* object = nullptr;
  ASSERT_EQ(radicle_constructible_object_decode(env_, winner(k_cobj_gated), &object), RADICLE_STATUS_OK);
  ASSERT_EQ(object->condition_count, 3u);
  EXPECT_EQ(object->conditions[0].function, k_has_perk);
  EXPECT_EQ(static_cast<std::uint32_t>(object->conditions[1].param1), k_perk_two);
  EXPECT_EQ(object->condition_links[1].param1.local_id, k_perk_two);
  EXPECT_STREQ(object->condition_links[1].param1.plugin, "Base.esm");
  EXPECT_EQ(object->condition_links[2].global.local_id, k_cat_a);
  EXPECT_EQ(object->condition_links[0].reference.plugin, nullptr);
  radicle_constructible_object_free(object);
  ASSERT_EQ(radicle_constructible_object_decode(env_, winner(k_cobj), &object), RADICLE_STATUS_OK);
  EXPECT_EQ(object->condition_count, 0u);
  EXPECT_EQ(object->conditions, nullptr);
  radicle_constructible_object_free(object);
}
TEST_F(UiRecordsCApi, MiscRowsExposeScrapComponents) {
  ASSERT_EQ(list_size(k_misc_scrap, "MISC\\Components"), 4u);
  EXPECT_EQ(field(k_misc_scrap, "MISC\\ComponentObject", 0), link(k_cmpo_item));
  EXPECT_EQ(field(k_misc_scrap, "MISC\\ComponentObject", 1), link(k_cmpo_three));
  EXPECT_EQ(field(k_misc_scrap, "MISC\\ComponentObject", 3), link(k_cmpo_two));
  EXPECT_EQ(field(k_misc_scrap, "MISC\\ComponentCount", 3), "2");
}
TEST_F(UiRecordsCApi, ConstructibleObjectDecodeExposesLinksAndComponents) {
  radicle_constructible_object* object = nullptr;
  ASSERT_EQ(radicle_constructible_object_decode(env_, winner(k_cobj), &object), RADICLE_STATUS_OK);
  EXPECT_EQ(object->workbench_keyword.local_id, k_workbench);
  EXPECT_EQ(object->category_keyword_count, 2u);
  ASSERT_EQ(object->component_count, 1u);
  EXPECT_EQ(object->components[0].count, 4u);
  EXPECT_EQ(object->created_count, 3);
  radicle_constructible_object_free(object);
}
TEST_F(UiRecordsCApi, FormLinksReportEachLinkWithItsPerSignatureOrdinal) {
  radicle_form_links* links = nullptr;
  ASSERT_EQ(radicle_record_form_links(env_, winner(k_cobj), &links), RADICLE_STATUS_OK);
  size_t fnam = 0;
  size_t last_fnam = 0;
  for (size_t i = 0; i < links->link_count; ++i) {
    if (std::string(links->links[i].subrecord) != "FNAM") continue;
    ++fnam;
    if (links->links[i].offset == 8) last_fnam = links->links[i].key.local_id;
  }
  EXPECT_GE(fnam, 2u);
  EXPECT_EQ(last_fnam, k_cat_b);
  radicle_form_links_free(links);
}
TEST_F(UiRecordsCApi, MiscRowsReportSignedValueAndWeight) {
  EXPECT_EQ(field(k_misc_item, "MISC\\Value"), "-2");
  EXPECT_EQ(field(k_misc_item, "MISC\\Weight"), "1.5");
}
TEST_F(UiRecordsCApi, PerkRowsExposeRankLinkAndDataEvenWithEffects) {
  EXPECT_EQ(field(k_perk_effects, "PERK\\Level"), "2");
  EXPECT_EQ(field(k_perk_effects, "PERK\\NumRanks"), "3");
  EXPECT_EQ(field(k_perk_effects, "PERK\\Playable"), "1");
  EXPECT_EQ(field(k_perk_effects, "PERK\\NextPerk"), link(k_perk_two));
  radicle_record_info info{};
  ASSERT_EQ(radicle_record_get_info(env_, winner(k_perk_effects), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.name_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(info.name_text, "Effects");
}
TEST_F(UiRecordsCApi, PerkEntryPointsDecodeExposesEffectsTabsAndFreeReleasesThem) {
  radicle_perk_entry_points_info* info = nullptr;
  ASSERT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_barter), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->record.local_id, k_perk_barter);
  ASSERT_EQ(info->effect_count, 3u);
  const auto& buy = info->effects[0];
  EXPECT_EQ(buy.entry_point, k_entry_mod_buy_prices);
  EXPECT_EQ(buy.function, 3);
  EXPECT_EQ(buy.rank, 1);
  EXPECT_EQ(buy.priority, 5);
  EXPECT_EQ(buy.has_parameter_type, 1);
  EXPECT_EQ(buy.parameter_type, 1);
  EXPECT_EQ(buy.has_value, 1);
  EXPECT_FLOAT_EQ(buy.value, 0.5f);
  ASSERT_EQ(buy.tab_count, 1u);
  EXPECT_EQ(buy.tabs[0].run_on, 0);
  ASSERT_EQ(buy.tabs[0].condition_count, 1u);
  EXPECT_EQ(buy.tabs[0].conditions[0].function, k_has_perk);
  EXPECT_EQ(buy.tabs[0].condition_links[0].param1.local_id, k_perk_one);
  EXPECT_STREQ(buy.tabs[0].condition_links[0].param1.plugin, "Base.esm");
  EXPECT_EQ(info->effects[1].entry_point, k_entry_mod_sell_prices);
  EXPECT_EQ(info->effects[1].tab_count, 0u);
  EXPECT_EQ(info->effects[1].tabs, nullptr);
  EXPECT_FLOAT_EQ(info->effects[1].value, 1.5f);
  EXPECT_EQ(info->effects[2].has_value, 0);
  radicle_perk_entry_points_free(info);
  ASSERT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_two), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->effect_count, 0u);
  EXPECT_EQ(info->effects, nullptr);
  radicle_perk_entry_points_free(info);
}
TEST_F(UiRecordsCApi, PerkEffectRowsReadEachEntryPointEffectLikeTheTypedDecode) {
  radicle_perk_entry_points_info* info = nullptr;
  ASSERT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_barter), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info->effect_count, 3u);
  ASSERT_EQ(list_size(k_perk_barter, "PERK\\Effects"), 4u);
  std::size_t tabs_before = 0;
  std::size_t typed = 0;
  for (std::size_t effect = 0; effect < 4; ++effect) {
    const auto scope = "PERK\\Effects[" + std::to_string(effect) + "]\\";
    const auto tabs = list_size(k_perk_barter, (scope + "Tabs").c_str());
    if (field(k_perk_barter, "PERK\\EffectType", effect) != "2") {
      tabs_before += tabs;
      continue;
    }
    ASSERT_LT(typed, 3u);
    const auto& expected = info->effects[typed++];
    EXPECT_EQ(field(k_perk_barter, "PERK\\EffectRank", effect), std::to_string(expected.rank));
    EXPECT_EQ(field(k_perk_barter, "PERK\\EffectPriority", effect), std::to_string(expected.priority));
    EXPECT_EQ(field(k_perk_barter, "PERK\\EffectEntryPoint", effect), std::to_string(expected.entry_point));
    EXPECT_EQ(field(k_perk_barter, "PERK\\EffectFunction", effect), std::to_string(expected.function));
    EXPECT_EQ(field(k_perk_barter, "PERK\\EffectTabCount", effect), std::to_string(expected.tab_count));
    ASSERT_EQ(list_size(k_perk_barter, (scope + "ParameterTypes").c_str()), expected.has_parameter_type ? 1u : 0u);
    if (expected.has_parameter_type) {
      EXPECT_EQ(field(k_perk_barter, (scope + "ParameterTypes").c_str()), expected.parameter_type == 1 ? "01" : "02");
      const auto data = field(k_perk_barter, (scope + "ParameterData").c_str());
      if (expected.has_value) {
        std::uint32_t bits = 0;
        for (int byte = 3; byte >= 0; --byte) { bits = (bits << 8) | static_cast<std::uint32_t>(std::stoul(data.substr(byte * 2, 2), nullptr, 16)); }
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        EXPECT_FLOAT_EQ(value, expected.value);
      } else { EXPECT_EQ(data.size(), 16u); }
    }
    ASSERT_EQ(tabs, expected.tab_count);
    for (std::size_t tab = 0; tab < tabs; ++tab) {
      EXPECT_EQ(field(k_perk_barter, "PERK\\TabRunOn", tabs_before + tab), std::to_string(expected.tabs[tab].run_on));
      const auto condition_scope = "Tabs[" + std::to_string(tabs_before + tab) + "].Conditions";
      const radicle_condition_list* list = nullptr;
      ASSERT_EQ(radicle_record_conditions(env_, winner(k_perk_barter), condition_scope.c_str(), &list), RADICLE_STATUS_OK);
      ASSERT_EQ(list->count, expected.tabs[tab].condition_count);
      EXPECT_EQ(list->rows[0].function, expected.tabs[tab].conditions[0].function);
      radicle_condition_list_free(list);
    }
    tabs_before += tabs;
  }
  EXPECT_EQ(typed, 3u);
  radicle_perk_entry_points_free(info);
}
TEST_F(UiRecordsCApi, PerkEntryPointsTypedDecodeExposesTypedParameterShapesParallelToTheEffects) {
  radicle_perk_entry_points_info* base = nullptr;
  radicle_perk_entry_points_typed_info* info = nullptr;
  ASSERT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_barter), &base), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_perk_entry_points_typed_decode(env_, winner(k_perk_barter), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->record.local_id, k_perk_barter);
  ASSERT_EQ(info->effect_count, base->effect_count);
  ASSERT_EQ(info->effect_count, 3u);
  EXPECT_EQ(info->effects[0].function_type, 1);
  EXPECT_EQ(info->effects[0].has_value_pair, 0);
  EXPECT_EQ(info->effects[2].function_type, 2);
  EXPECT_EQ(info->effects[2].has_value_pair, 1);
  EXPECT_FLOAT_EQ(info->effects[2].value_pair_first, 1.0f);
  EXPECT_FLOAT_EQ(info->effects[2].value_pair_second, 2.0f);
  radicle_perk_entry_points_free(base);
  radicle_perk_entry_points_typed_free(info);
  ASSERT_EQ(radicle_perk_entry_points_typed_decode(env_, winner(k_perk_typed), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info->effect_count, 5u);
  const auto* effects = info->effects;
  EXPECT_EQ(effects[0].function_type, 5);
  EXPECT_STREQ(effects[0].form.plugin, "Base.esm");
  EXPECT_EQ(effects[0].form.local_id, k_workbench);
  EXPECT_EQ(effects[0].has_actor_value, 0);
  EXPECT_EQ(effects[0].text, nullptr);
  EXPECT_EQ(effects[1].function_type, 8);
  EXPECT_EQ(effects[1].has_actor_value, 1);
  EXPECT_EQ(effects[1].actor_value.local_id, k_cat_a);
  EXPECT_FLOAT_EQ(effects[1].actor_value_amount, 1.0f);
  EXPECT_EQ(effects[1].form.plugin, nullptr);
  EXPECT_EQ(effects[2].function_type, 2);
  EXPECT_EQ(effects[2].has_actor_value, 0);
  EXPECT_FLOAT_EQ(effects[2].value_pair_first, 30.0f);
  EXPECT_FLOAT_EQ(effects[2].value_pair_second, 2.0f);
  EXPECT_EQ(effects[3].function_type, 6);
  EXPECT_STREQ(effects[3].text, "Hello");
  EXPECT_EQ(effects[4].function_type, 0);
  EXPECT_EQ(effects[4].has_value_pair, 0);
  EXPECT_EQ(effects[4].has_actor_value, 0);
  radicle_perk_entry_points_typed_free(info);
  ASSERT_EQ(radicle_perk_entry_points_typed_decode(env_, winner(k_perk_unresolved), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info->effect_count, 4u);
  EXPECT_EQ(info->effects[0].function_type, 5);
  EXPECT_EQ(info->effects[0].form.plugin, nullptr);
  EXPECT_EQ(info->effects[1].has_actor_value, 0);
  EXPECT_EQ(info->effects[2].function_type, 9);
  radicle_perk_entry_points_typed_free(info);
  ASSERT_EQ(radicle_perk_entry_points_typed_decode(env_, winner(k_perk_two), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->effect_count, 0u);
  EXPECT_EQ(info->effects, nullptr);
  radicle_perk_entry_points_typed_free(info);
}
TEST_F(UiRecordsCApi, PerkEntryPointsTypedDecodeRejectsTheWrongSignatureAndNullArguments) {
  radicle_perk_entry_points_typed_info* info = nullptr;
  EXPECT_EQ(radicle_perk_entry_points_typed_decode(env_, winner(k_cobj), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_perk_entry_points_typed_decode(env_, nullptr, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_perk_entry_points_typed_decode(nullptr, winner(k_perk_typed), &info), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_perk_entry_points_typed_free(nullptr);
}
TEST_F(UiRecordsCApi, PerkEntryPointsDecodeRejectsTheWrongSignatureAndNullArguments) {
  radicle_perk_entry_points_info* info = nullptr;
  EXPECT_EQ(radicle_perk_entry_points_decode(env_, winner(k_cobj), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_barter_short_ctda), &info), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(info, nullptr);
  EXPECT_EQ(radicle_perk_entry_points_decode(env_, winner(k_perk_barter), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_perk_entry_points_decode(nullptr, winner(k_perk_barter), &info), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_perk_entry_points_free(nullptr);
}
TEST_F(UiRecordsCApi, OmodPropertiesDecodeExposesRawRowsFormValuesAndFreeReleasesThem) {
  radicle_omod_properties_info* info = nullptr;
  ASSERT_EQ(radicle_omod_properties_decode(env_, winner(k_omod_props), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->record.local_id, k_omod_props);
  ASSERT_EQ(info->property_count, 3u);
  const auto& scalar = info->properties[0];
  EXPECT_EQ(scalar.value_type, 1);
  EXPECT_EQ(scalar.function_type, 0);
  EXPECT_EQ(scalar.property, 3);
  float value1 = 0.0f;
  std::memcpy(&value1, scalar.value1, sizeof(value1));
  EXPECT_FLOAT_EQ(value1, 1.5f);
  EXPECT_FLOAT_EQ(scalar.step, 0.25f);
  EXPECT_EQ(scalar.value1_form.plugin, nullptr);
  const auto& form = info->properties[1];
  EXPECT_EQ(form.function_type, 2);
  std::uint32_t value2 = 0;
  std::memcpy(&value2, form.value2, sizeof(value2));
  EXPECT_EQ(value2, 7u);
  EXPECT_EQ(form.value1_form.local_id, k_workbench);
  EXPECT_STREQ(form.value1_form.plugin, "Base.esm");
  const auto& integer = info->properties[2];
  EXPECT_EQ(integer.property, 0x0102);
  EXPECT_EQ(integer.value1_form.plugin, nullptr);
  radicle_omod_properties_free(info);
  ASSERT_EQ(radicle_omod_properties_decode(env_, winner(k_omod_empty), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info->property_count, 0u);
  EXPECT_EQ(info->properties, nullptr);
  radicle_omod_properties_free(info);
}
}  // namespace sec_test_ui_records_p1
