#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_ui_records.h"
#include "fo4/forms/ui_records.hpp"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>

namespace test_ui_records_shared {
using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::build;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;
constexpr std::uint32_t k_workbench = 0x800;
constexpr std::uint32_t k_created = 0x801;
constexpr std::uint32_t k_cat_a = 0x802;
constexpr std::uint32_t k_cat_b = 0x803;
constexpr std::uint32_t k_misc_item = 0x810;
constexpr std::uint32_t k_cmpo_item = 0x811;
constexpr std::uint32_t k_cobj = 0x820;
constexpr std::uint32_t k_perk_one = 0x830;
constexpr std::uint32_t k_perk_two = 0x831;
constexpr std::uint32_t k_note = 0x840;
constexpr std::uint32_t k_note_bare = 0x841;
constexpr std::uint32_t k_term = 0x850;
constexpr std::uint32_t k_term_orphan = 0x851;
constexpr std::uint32_t k_term_sub = 0x852;
constexpr std::uint32_t k_holotape = 0x860;
constexpr std::uint32_t k_perk_effects = 0x870;
constexpr std::uint32_t k_perk_short_data = 0x871;
constexpr std::uint32_t k_perk_nul_icon = 0x872;
constexpr std::uint32_t k_note_short_data = 0x873;
constexpr std::uint32_t k_note_open_string = 0x874;
constexpr std::uint32_t k_cobj_bad_fnam = 0x875;
constexpr std::uint32_t k_cobj_null_component = 0x876;
constexpr std::uint32_t k_cobj_short_intv = 0x877;
constexpr std::uint32_t k_misc_short_data = 0x878;
constexpr std::uint32_t k_cmpo_short_data = 0x879;
constexpr std::uint32_t k_term_bad_cnto = 0x87A;
constexpr std::uint32_t k_term_short_body_ctda = 0x8B0;
constexpr std::uint32_t k_term_short_item_ctda = 0x8B1;
constexpr std::uint32_t k_term_split_item_lists = 0x8B2;
constexpr std::uint32_t k_term_ctda_after_cnto = 0x8B3;
constexpr std::uint32_t k_term_strings = 0x8B4;
constexpr std::uint32_t k_perk_data3 = 0x87B;
constexpr std::uint32_t k_perk_data4 = 0x87C;
constexpr std::uint32_t k_refr_locked = 0x880;
constexpr std::uint32_t k_refr_unlocked = 0x881;
constexpr std::uint32_t k_refr_short_lock = 0x882;
constexpr std::uint32_t k_acti = 0x890;
constexpr std::uint32_t k_cont = 0x891;
constexpr std::uint32_t k_door = 0x892;
constexpr std::uint32_t k_furn = 0x893;
constexpr std::uint32_t k_furn_old = 0x894;
constexpr std::uint32_t k_furn_bad_snam = 0x895;
constexpr std::uint32_t k_cont_bad_cnto = 0x896;
constexpr std::uint32_t k_furn_orphan_nam0 = 0x897;
constexpr std::uint32_t k_bare_acti = 0x898;
constexpr std::uint32_t k_cmpo_two = 0x812;
constexpr std::uint32_t k_cmpo_three = 0x813;
constexpr std::uint32_t k_cobj_gated = 0x8A0;
constexpr std::uint32_t k_misc_scrap = 0x8A1;
constexpr std::uint32_t k_bptd = 0x8C0;
constexpr std::uint32_t k_bptd_short_node = 0x8C1;
constexpr std::uint32_t k_bptd_orphan_node = 0x8C2;
constexpr std::uint32_t k_bptd_duplicate_target = 0x8C3;
constexpr std::uint32_t k_bptd_bare = 0x8C4;
constexpr std::uint32_t k_perk_barter = 0x8D0;
constexpr std::uint32_t k_perk_barter_short_ctda = 0x8D1;
constexpr std::uint32_t k_perk_typed = 0x8D2;
constexpr std::uint32_t k_perk_unresolved = 0x8D3;
constexpr std::uint32_t k_omod_props = 0x8E0;
constexpr std::uint32_t k_omod_empty = 0x8E1;
constexpr std::uint32_t k_omod_no_data = 0x8E2;
constexpr std::uint32_t k_omod_short_data = 0x8E3;
constexpr std::uint8_t k_entry_mod_buy_prices = 0x08;
constexpr std::uint8_t k_entry_mod_sell_prices = 0x3C;
constexpr std::uint16_t k_has_perk = 448;
constexpr std::uint8_t k_ctda_use_global = 0x04;
inline Bytes u8s(std::initializer_list<std::uint8_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u8(value);
  return out.bytes;
}
inline Bytes u16le(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}
inline Bytes cobj_intv(std::uint16_t count, std::uint16_t priority) {
  fo4::test::ByteWriter out;
  out.u16(count);
  out.u16(priority);
  return out.bytes;
}
inline Bytes value_weight(std::uint32_t value, float weight) {
  fo4::test::ByteWriter out;
  out.u32(value);
  out.f32(weight);
  return out.bytes;
}
inline Bytes pair(std::uint32_t form, std::uint32_t count) {
  fo4::test::ByteWriter out;
  out.u32(form);
  out.u32(count);
  return out.bytes;
}
inline Bytes quest_stage(std::uint32_t form, std::uint16_t stage) {
  fo4::test::ByteWriter out;
  out.u32(form);
  out.u16(stage);
  return out.bytes;
}
inline Bytes ctda_row(std::uint8_t flags, float compare_or_zero, std::uint32_t compare_form, std::uint16_t function, std::uint32_t param1) {
  fo4::test::ByteWriter out;
  out.u8(flags);
  out.u8(std::uint8_t{0});
  out.u8(std::uint8_t{0});
  out.u8(std::uint8_t{0});
  if (compare_form != 0) out.u32(compare_form); else out.f32(compare_or_zero);
  out.u16(function);
  out.u16(std::uint16_t{0});
  out.u32(param1);
  out.u32(std::uint32_t{0});
  out.u32(std::uint32_t{0});
  out.u32(std::uint32_t{0});
  out.u32(0xFFFFFFFFu);
  return out.bytes;
}
inline Bytes four_pairs(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d, std::uint32_t e, std::uint32_t f, std::uint32_t g, std::uint32_t h) {
  fo4::test::ByteWriter out;
  for (const auto value : {a, b, c, d, e, f, g, h}) out.u32(value);
  return out.bytes;
}
inline Bytes xloc(std::uint8_t level, std::uint32_t key_form, std::uint8_t flags) {
  fo4::test::ByteWriter out;
  out.u8(level);
  out.u8(std::uint8_t{0});
  out.u8(std::uint8_t{0});
  out.u8(std::uint8_t{0});
  out.u32(key_form);
  out.u8(flags);
  for (int i = 0; i < 7; ++i) out.u8(std::uint8_t{0});
  return out.bytes;
}
inline Bytes container_data(std::uint8_t flags, float weight) {
  fo4::test::ByteWriter out;
  out.u8(flags);
  out.f32(weight);
  return out.bytes;
}
inline Bytes marker_row(float x, float y, float z, float rotation, std::uint32_t keyword, std::uint8_t entry_types, bool with_entry_types) {
  fo4::test::ByteWriter out;
  out.f32(x);
  out.f32(y);
  out.f32(z);
  out.f32(rotation);
  out.u32(keyword);
  if (with_entry_types) {
    out.u8(entry_types);
    out.u8(std::uint8_t{0});
    out.u8(std::uint8_t{0});
    out.u8(std::uint8_t{0});
  }
  return out.bytes;
}
inline Bytes omod_row(std::uint8_t type, std::uint8_t function, std::uint16_t property, std::uint32_t value1, std::uint32_t value2, float step) {
  fo4::test::ByteWriter out;
  out.u8(type);
  for (int i = 0; i < 3; ++i) out.u8(std::uint8_t{0});
  out.u8(function);
  for (int i = 0; i < 3; ++i) out.u8(std::uint8_t{0});
  out.u16(property);
  out.u16(std::uint16_t{0});
  out.u32(value1);
  out.u32(value2);
  out.f32(step);
  return out.bytes;
}
inline Bytes omod_data(const std::vector<Bytes>& rows) {
  fo4::test::ByteWriter out;
  out.u32(std::uint32_t{0});
  out.u32(static_cast<std::uint32_t>(rows.size()));
  out.u16(std::uint16_t{0});
  out.u32(std::uint32_t{0});
  out.u16(std::uint16_t{0});
  out.u32(std::uint32_t{0});
  out.u32(std::uint32_t{0});
  out.u32(std::uint32_t{0});
  for (const auto& row : rows) out.bytes.insert(out.bytes.end(), row.begin(), row.end());
  return out.bytes;
}
inline Bytes join(Bytes first, const Bytes& second) {
  first.insert(first.end(), second.begin(), second.end());
  return first;
}
inline Bytes u16_pair(std::uint16_t first, std::uint16_t second) {
  fo4::test::ByteWriter out;
  out.u16(first);
  out.u16(second);
  return out.bytes;
}
struct BodyPartNodeSpec {
  float damage_mult{0.0f};
  std::uint8_t flags{0};
  std::uint8_t part_type{0};
  std::uint8_t health_percent{0};
  std::uint32_t actor_value{0};
  std::uint8_t to_hit_chance{0};
  std::uint8_t explosion_chance{0};
  std::uint8_t non_lethal_chance{0};
  std::uint8_t segment_index{0};
};
inline Bytes bptd_node(const BodyPartNodeSpec& spec, std::size_t size = 101) {
  Bytes out(size, std::byte{0});
  const auto put = [&](std::size_t offset, const void* value, std::size_t length) {
    if (offset + length <= size) std::memcpy(out.data() + offset, value, length);
  };
  put(0, &spec.damage_mult, sizeof(spec.damage_mult));
  put(64, &spec.flags, 1);
  put(65, &spec.part_type, 1);
  put(66, &spec.health_percent, 1);
  put(67, &spec.actor_value, sizeof(spec.actor_value));
  put(71, &spec.to_hit_chance, 1);
  put(72, &spec.explosion_chance, 1);
  put(73, &spec.non_lethal_chance, 1);
  put(78, &spec.segment_index, 1);
  return out;
}
inline std::vector<Rec> records() {
  return {
      Rec{"KYWD", k_workbench, {{"EDID", zstr("WorkbenchWeapons")}}}, Rec{"ARMO", k_created, {{"EDID", zstr("Created")}}},
      Rec{"KYWD", k_cat_a, {{"EDID", zstr("CatA")}}}, Rec{"KYWD", k_cat_b, {{"EDID", zstr("CatB")}}},
      Rec{"MISC", k_misc_item, {{"EDID", zstr("Screw")}, {"FULL", zstr("Screw")}, {"DATA", value_weight(0xFFFFFFFEu, 1.5f)}}},
      Rec{"CMPO", k_cmpo_item, {{"EDID", zstr("Steel")}, {"FULL", zstr("Steel")}, {"DATA", words({3})}, {"MNAM", words({k_misc_item})}}},
      Rec{"COBJ", k_cobj, {{"EDID", zstr("Recipe")}, {"DESC", zstr("Make it")}, {"BNAM", words({k_workbench})},
                          {"CNAM", words({k_created})}, {"FNAM", words({k_cat_a, 0, k_cat_b})}, {"INTV", cobj_intv(3, 7)}, {"FVPA", pair(k_cmpo_item, 4)}}},
      Rec{"PERK", k_perk_one, {{"EDID", zstr("PerkOne")}, {"FULL", zstr("Rank One")}, {"DESC", zstr("Does a thing")},
                              {"DATA", u8s({0, 2, 3, 1, 0})}, {"NNAM", words({k_perk_two})}}},
      Rec{"PERK", k_perk_two, {{"EDID", zstr("PerkTwo")}, {"FULL", zstr("Rank Two")}, {"NNAM", words({0})}}},
      Rec{"NOTE", k_note, {{"EDID", zstr("Tape")}, {"FULL", zstr("A Tape")}, {"DNAM", u8s({2})},
                          {"PNAM", zstr("game.swf")}, {"SNAM", words({k_term})}, {"DATA", value_weight(5, 0.5f)}}},
      Rec{"NOTE", k_note_bare, {{"EDID", zstr("Bare")}}}, Rec{"TERM", k_term,
          {{"EDID", zstr("Term")}, {"FULL", zstr("Terminal")}, {"NAM0", zstr("Header")}, {"WNAM", zstr("Welcome")},
           {"BTXT", zstr("Body one")}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)}, {"BTXT", zstr("Body two")},
           {"ITXT", zstr("Open")}, {"RNAM", zstr("Opening")}, {"ANAM", u8s({4})}, {"ITID", u16le(9)},
           {"TNAM", words({k_term_sub})}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_two)},
           {"CTDA", ctda_row(k_ctda_use_global, 0.0f, k_cat_a, k_has_perk, k_perk_one)},
           {"ITXT", zstr("Show")}, {"ANAM", u8s({8})}, {"UNAM", zstr("Shown text")}, {"VNAM", zstr("pic.dds")}, {"CNTO", pair(k_holotape, 2)}}},
      Rec{"TERM", k_term_orphan, {{"EDID", zstr("Orphan")}, {"RNAM", zstr("No item")}}}, Rec{"TERM", k_term_sub, {{"EDID", zstr("Sub")}}},
      Rec{"NOTE", k_holotape, {{"EDID", zstr("Holo")}}},
      Rec{"PERK", k_perk_effects, {{"EDID", zstr("PerkFx")}, {"FULL", zstr("Effects")}, {"DATA", u8s({0, 2, 3, 1, 0})}, {"NNAM", words({k_perk_two})},
                                  {"PRKE", u8s({2, 0, 0})}, {"DATA", u8s({1, 2, 3})}, {"EPFT", u8s({1})}, {"EPFD", words({0x3F800000})}, {"PRKF", Bytes{}},
                                  {"PRKE", u8s({0, 1, 0})}, {"DATA", quest_stage(k_term, 10)}, {"PRKF", Bytes{}}}},
      Rec{"PERK", k_perk_barter, {{"EDID", zstr("PerkBarter")}, {"DATA", u8s({0, 2, 3, 1, 0})},
                                 {"PRKE", u8s({2, 1, 5})}, {"DATA", u8s({k_entry_mod_buy_prices, 3, 1})},
                                 {"PRKC", u8s({0})}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)},
                                 {"EPFT", u8s({1})}, {"EPFD", words({0x3F000000})}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({2, 0, 2})}, {"DATA", u8s({k_entry_mod_sell_prices, 2, 0})},
                                 {"EPFT", u8s({1})}, {"EPFD", words({0x3FC00000})}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({0, 0, 0})}, {"DATA", quest_stage(k_term, 10)}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({2, 0, 1})}, {"DATA", u8s({k_entry_mod_buy_prices, 4, 0})},
                                 {"EPFT", u8s({2})}, {"EPFD", words({0x3F800000, 0x40000000})}, {"PRKF", Bytes{}}}},
      Rec{"PERK", k_perk_typed, {{"EDID", zstr("PerkTyped")}, {"DATA", u8s({0, 2, 3, 1, 0})}, {"PRKE", u8s({2, 0, 0})}, {"DATA", u8s({0x10, 10, 0})},
                                 {"EPFT", u8s({5})}, {"EPFD", words({k_workbench})}, {"PRKF", Bytes{}}, {"PRKE", u8s({2, 0, 1})}, {"DATA", u8s({0x11, 13, 0})},
                                 {"EPFT", u8s({8})}, {"EPFD", words({k_cat_a, 0x3F800000})}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({2, 0, 2})}, {"DATA", u8s({0x12, 5, 0})},
                                 {"EPFT", u8s({2})}, {"EPFD", words({0x41F00000, 0x40000000})}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({2, 0, 3})}, {"DATA", u8s({0x13, 1, 0})}, {"EPFT", u8s({6})}, {"EPFD", zstr("Hello")}, {"PRKF", Bytes{}},
                                 {"PRKE", u8s({2, 0, 4})}, {"DATA", u8s({0x14, 1, 0})}, {"PRKF", Bytes{}}}},
      Rec{"PERK", k_perk_unresolved, {{"EDID", zstr("PerkUnresolved")}, {"DATA", u8s({0, 2, 3, 1, 0})}, {"PRKE", u8s({2, 0, 0})}, {"DATA", u8s({0x10, 10, 0})},
                                      {"EPFT", u8s({5})}, {"EPFD", words({0x05000800})}, {"PRKF", Bytes{}},
                                      {"PRKE", u8s({2, 0, 1})}, {"DATA", u8s({0x11, 13, 0})},
                                      {"EPFT", u8s({8})}, {"EPFD", words({0x05000802, 0x3F800000})}, {"PRKF", Bytes{}},
                                      {"PRKE", u8s({2, 0, 2})}, {"DATA", u8s({0x12, 1, 0})},
                                      {"EPFT", u8s({9})}, {"EPFD", words({k_workbench})}, {"PRKF", Bytes{}},
                                      {"PRKE", u8s({2, 0, 3})}, {"DATA", u8s({0x13, 3, 0})},
                                      {"EPFT", u8s({1})}, {"EPFD", words({0x3F000000})}, {"PRKF", Bytes{}}}},
      Rec{"OMOD", k_omod_props, {{"EDID", zstr("OmodProps")}, {"DATA", omod_data({omod_row(1, 0, 3, 0x3FC00000, 0, 0.25f),
                                                     omod_row(4, 2, 9, k_workbench, 7, 0.0f), omod_row(0, 1, 0x0102, 5, 0, 0.0f)})}}},
      Rec{"OMOD", k_omod_empty, {{"EDID", zstr("OmodEmpty")}, {"DATA", omod_data({})}}}, Rec{"OMOD", k_omod_no_data, {{"EDID", zstr("OmodNoData")}}},
      Rec{"OMOD", k_omod_short_data, {{"EDID", zstr("OmodShort")}, {"DATA", u8s({1, 2, 3})}}}, Rec{"PERK", k_perk_barter_short_ctda,
          {{"EDID", zstr("PerkBarterShort")}, {"DATA", u8s({0, 2, 3, 1, 0})}, {"PRKE", u8s({2, 0, 0})},
           {"DATA", u8s({k_entry_mod_buy_prices, 3, 1})}, {"PRKC", u8s({0})}, {"CTDA", Bytes(31, std::byte{0})},
           {"EPFT", u8s({1})}, {"EPFD", words({0x3F000000})}, {"PRKF", Bytes{}}}},
      Rec{"PERK", k_perk_short_data, {{"EDID", zstr("PerkShort")}, {"DATA", u8s({0, 2})}}},
      Rec{"PERK", k_perk_data3, {{"EDID", zstr("PerkData3")}, {"DATA", u8s({1, 4, 6})}}},
      Rec{"PERK", k_perk_data4, {{"EDID", zstr("PerkData4")}, {"DATA", u8s({0, 5, 7, 1})}}},
      Rec{"PERK", k_perk_nul_icon, {{"EDID", zstr("PerkNul")}, {"ICON", u8s({'a', 0, 'b', 0})}}},
      Rec{"NOTE", k_note_short_data, {{"EDID", zstr("NoteShort")}, {"DATA", words({5})}}},
      Rec{"NOTE", k_note_open_string, {{"EDID", zstr("NoteOpen")}, {"PNAM", u8s({'g', 'a', 'm', 'e'})}}},
      Rec{"COBJ", k_cobj_bad_fnam, {{"EDID", zstr("BadFnam")}, {"FNAM", u8s({1, 2, 3, 4, 5, 6})}}},
      Rec{"COBJ", k_cobj_null_component, {{"EDID", zstr("NullComp")}, {"FVPA", pair(0, 2)}}},
      Rec{"COBJ", k_cobj_short_intv, {{"EDID", zstr("ShortIntv")}, {"INTV", u8s({1})}}},
      Rec{"MISC", k_misc_short_data, {{"EDID", zstr("MiscShort")}, {"DATA", words({1})}}},
      Rec{"CMPO", k_cmpo_short_data, {{"EDID", zstr("CmpoShort")}, {"DATA", u8s({1, 0})}}},
      Rec{"TERM", k_term_bad_cnto, {{"EDID", zstr("BadCnto")}, {"CNTO", words({k_holotape})}}}, Rec{"TERM", k_term_short_body_ctda,
          {{"EDID", zstr("ShortBodyCtda")}, {"BTXT", zstr("Body")}, {"CTDA", Bytes(31, std::byte{0})}}}, Rec{"TERM", k_term_short_item_ctda,
          {{"EDID", zstr("ShortItemCtda")}, {"ITXT", zstr("Item")}, {"CTDA", Bytes(31, std::byte{0})}}}, Rec{"TERM", k_term_split_item_lists,
          {{"EDID", zstr("SplitItem")}, {"ITXT", zstr("Item")}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)},
           {"RNAM", zstr("Response")}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_two)}}}, Rec{"TERM", k_term_ctda_after_cnto,
          {{"EDID", zstr("AfterCnto")}, {"BTXT", zstr("Body")}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)},
           {"CNTO", pair(k_holotape, 1)}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_two)}}}, Rec{"TERM", k_term_strings,
          {{"EDID", zstr("Strings")}, {"ITXT", zstr("Item")}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)},
           {"CIS1", zstr("first text")}, {"CIS2", zstr("second text")}}},
      Rec{"CMPO", k_cmpo_two, {{"EDID", zstr("Plastic")}, {"FULL", zstr("Plastic")}, {"DATA", words({1})}}},
      Rec{"CMPO", k_cmpo_three, {{"EDID", zstr("Adhesive")}, {"FULL", zstr("Adhesive")}, {"DATA", words({1})}}},
      Rec{"COBJ", k_cobj_gated, {{"EDID", zstr("Gated")}, {"BNAM", words({k_workbench})}, {"CNAM", words({k_created})}, {"FVPA", pair(k_cmpo_item, 4)},
                                {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_one)}, {"CTDA", ctda_row(0, 1.0f, 0, k_has_perk, k_perk_two)},
                                {"CTDA", ctda_row(k_ctda_use_global, 0.0f, k_cat_a, k_has_perk, k_perk_one)}}}, Rec{"BPTD", k_bptd,
          {{"EDID", zstr("Body")}, {"BPTN", zstr("Torso")}, {"BPNN", zstr("Torso_Node")}, {"BPNT", zstr("TorsoVATS")},
           {"BPND", bptd_node({1.5f, 0x09, 0, 100, k_perk_one, 35, 10, 20, 3})}, {"NAM1", zstr("limb.nif")},
           {"BPNN", zstr("LookAt_Node")}, {"BPNT", zstr("LookAtVATS")}, {"BPND", bptd_node({0.25f, 0x00, 3, 0, 0, 0, 0, 0, 0})},
           {"BPTN", zstr("Head")}, {"BPNN", zstr("Head_Node")}}},
      Rec{"BPTD", k_bptd_short_node, {{"EDID", zstr("ShortNode")}, {"BPTN", zstr("Head")}, {"BPND", bptd_node({}, 100)}}},
      Rec{"BPTD", k_bptd_orphan_node, {{"EDID", zstr("OrphanNode")}, {"BPND", bptd_node({})}}}, Rec{"BPTD", k_bptd_duplicate_target,
          {{"EDID", zstr("DupTarget")}, {"BPTN", zstr("Head")}, {"BPNT", zstr("A")}, {"BPNT", zstr("B")}}}, Rec{"BPTD", k_bptd_bare, {{"EDID", zstr("Bare")}}},
      Rec{"MISC", k_misc_scrap, {{"EDID", zstr("DeskFan")}, {"FULL", zstr("Desk fan")}, {"DATA", value_weight(4, 3.0f)},
                                {"CVPA", four_pairs(k_cmpo_item, 2, k_cmpo_three, 2, 0, 1, k_cmpo_two, 2)}}},
      Rec{"REFR", k_refr_locked, {{"NAME", words({k_misc_item})}, {"XLOC", xloc(75, k_misc_item, 0x04)}}},
      Rec{"REFR", k_refr_unlocked, {{"NAME", words({k_misc_item})}}},
      Rec{"REFR", k_refr_short_lock, {{"NAME", words({k_misc_item})}, {"XLOC", u8s({75, 0, 0, 0})}}}, Rec{"ACTI", k_acti,
          {{"EDID", zstr("Lever")}, {"FULL", zstr("Lever")}, {"SNAM", words({k_created})}, {"VNAM", words({k_cat_a})},
           {"WNAM", words({k_cat_b})}, {"ATTX", zstr("Pull")}, {"FNAM", u16le(0x0002)}, {"KNAM", words({k_workbench})}}},
      Rec{"ACTI", k_bare_acti, {{"EDID", zstr("Bare")}, {"KNAM", words({0})}}}, Rec{"CONT", k_cont,
          {{"EDID", zstr("Footlocker")}, {"FULL", zstr("Footlocker")}, {"COCT", words({3})},
           {"CNTO", pair(k_misc_item, 3)}, {"CNTO", pair(0, 9)}, {"COED", Bytes(12, std::byte{0})},
           {"CNTO", pair(k_cmpo_item, 0xFFFFFFFFu)}, {"DATA", container_data(0x02, 12.5f)},
           {"SNAM", words({k_created})}, {"QNAM", words({k_cat_a})}, {"TNAM", words({k_cat_b})}, {"ONAM", words({k_perk_one})}}},
      Rec{"CONT", k_cont_bad_cnto, {{"EDID", zstr("BadCnto")}, {"CNTO", words({k_misc_item})}}}, Rec{"DOOR", k_door,
          {{"EDID", zstr("Door")}, {"FULL", zstr("Door")}, {"SNAM", words({k_created})}, {"ANAM", words({k_cat_a})},
           {"BNAM", words({k_cat_b})}, {"FNAM", u8s({0x0A})}, {"ONAM", zstr("Unlock")}, {"CNAM", zstr("Lock")},
           {"TNAM", words({k_misc_item})}, {"TNAM", words({0})}, {"TNAM", words({k_cmpo_item})}}}, Rec{"FURN", k_furn,
          {{"EDID", zstr("Chair")}, {"FULL", zstr("Chair")}, {"WNAM", words({k_cat_a})}, {"ATTX", zstr("Sit")},
           {"FNAM", u16le(0x0002)}, {"COCT", words({1})}, {"CNTO", pair(k_misc_item, 1)},
           {"MNAM", words({0x80400003u})}, {"WBDT", u8s({7, 0})}, {"NAM1", words({k_perk_one})},
           {"ENAM", words({0})}, {"NAM0", u16_pair(0, 0x0003)}, {"ENAM", words({1})},
           {"FNPR", u16_pair(1, 0x0009)}, {"FNPR", u16_pair(4, 0x0010)}, {"XMRK", zstr("Chair.nif")}, {"OBTE", words({1})}, {"FULL", zstr("Template")},
           {"SNAM", join(marker_row(1.0f, 2.0f, 3.0f, 1.5f, k_workbench, 0x05, true), marker_row(-1.0f, 0.0f, 0.5f, 0.0f, 0, 0x01, true))}}},
      Rec{"FURN", k_furn_old, {{"EDID", zstr("OldChair")}, {"SNAM", join(marker_row(4.0f, 5.0f, 6.0f, 2.0f, k_workbench, 0, false),
                         marker_row(0.0f, 0.0f, 0.0f, 0.0f, 0, 0, false))}}, 0, 120},
      Rec{"FURN", k_furn_bad_snam, {{"EDID", zstr("BadSnam")}, {"SNAM", Bytes(30, std::byte{0})}}},
      Rec{"FURN", k_furn_orphan_nam0, {{"EDID", zstr("Orphan")}, {"NAM0", u16_pair(0, 1)}}}, };
}
class UiRecordDecode : public ::testing::Test {
protected:
  UiRecordDecode() : env_(make_env({{"Base.esm", build({}, 0x1, records())}})) {}
  const fo4::env::RecordRef& ref(std::uint32_t local) const {
    const auto* found = env_.winner(key(local));
    if (found == nullptr) throw std::runtime_error("fixture record missing");
    return *found;
  }
  const fo4::Plugin& plugin(std::uint32_t local) const { return env_.plugin(ref(local).plugin); }
  const fo4::Record& record(std::uint32_t local) const { return *ref(local).record; }
  fo4::env::Environment env_;
};
class UiRecordsCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_ui_records_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = (root_ / "Base.esm").string();
    const auto bytes = build({}, 0x1, records());
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_), RADICLE_STATUS_OK);
  }
  void TearDown() override {
    radicle_env_destroy(env_);
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_, radicle_form_key{"Base.esm", local}, &record), RADICLE_STATUS_OK);
    return record;
  }
  radicle_status read_field(std::uint32_t local, const char* path, std::size_t index, std::string& out) {
    char* text = nullptr;
    const auto status = radicle_record_get_field(env_, winner(local), path, index, &text);
    out = text == nullptr ? std::string{} : std::string(text);
    radicle_record_scalar_free(text);
    return status;
  }
  std::string field(std::uint32_t local, const char* path, std::size_t index = 0) {
    std::string text;
    EXPECT_EQ(read_field(local, path, index, text), RADICLE_STATUS_OK) << path << ' ' << index;
    return text;
  }
  std::size_t list_size(std::uint32_t local, const char* path) {
    std::size_t size = 0;
    EXPECT_EQ(radicle_record_list_size(env_, winner(local), path, &size), RADICLE_STATUS_OK) << path;
    return size;
  }
  static std::string link(std::uint32_t local) {
    char text[32]{};
    std::snprintf(text, sizeof(text), "%06X:Base.esm", static_cast<unsigned>(local));
    return text;
  }
  std::filesystem::path root_;
  radicle_env* env_{nullptr};
};
// Constraint: detects the MISC component rows dropping an entry or reading a link or count from the wrong CVPA pair; the null slot at index 2 stays counted, which the decoder dropped.
// Constraint: detects MISC Value reading as unsigned, so -2 would come back as 4294967294, or Weight reading the wrong DATA word.
// Constraint: detects the PERK header rows reading the DATA inside a PRKE effect run instead of the header DATA, or the next-perk link or inline FULL name going missing on a perk with effects.
// Constraint: detects the generic PERK effect rows drifting from the typed entry-point decode, such as flat DATA rows counting the header DATA, or EPFT, EPFD and PRKC reads shifting when an effect omits its optional subrecords.
// Constraint: detects the NOTE type, program file, value and weight rows reading the wrong subrecord, and a NOTE row answering for a COBJ record.
// Constraint: detects the CMPO auto calc value or scrap item row reading the wrong subrecord, or an absent mod scrap scalar reading as present.
}  // namespace test_ui_records_shared
