#include "fo4/forms/terminal_entries.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "condition_scope_fixture.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using fo4::test::scope::Body;
using fo4::test::scope::ctda_bytes;
using fo4::test::scope::zstring;

fo4::FormKey term_key() { return fo4::FormKey::parse("000800:Cond.esp"); }

Bytes u32_bytes(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}

Bytes u16_bytes(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}

fo4::Plugin reparse(const fo4::Plugin& plugin) {
  return fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
}

std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, term_key())->subrecords) {
    out.push_back(subrecord.signature.to_string());
  }
  return out;
}

std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view signature) {
  std::vector<Bytes> out;
  for (const auto& subrecord : fo4::find_record(plugin, term_key())->subrecords) {
    if (subrecord.signature.to_string() == signature) out.push_back(subrecord.data);
  }
  return out;
}

fo4::schema::LocalizedString text(std::string value) {
  fo4::schema::LocalizedString out;
  out.text = std::move(value);
  return out;
}

Body old_terminal() {
  return {{"OBND", Bytes(12)},
          {"NAM0", zstring("Old header")},
          {"FULL", zstring("Desk")},
          {"FNAM", u16_bytes(0)},
          {"BSIZ", u32_bytes(2)},
          {"BTXT", zstring("First")},
          {"CTDA", ctda_bytes(1)},
          {"BTXT", zstring("Second")},
          {"CTDA", ctda_bytes(2)},
          {"CIS1", zstring("p")},
          {"ISIZ", u32_bytes(1)},
          {"ITXT", zstring("Read log")},
          {"RNAM", zstring("Reading")},
          {"ANAM", Bytes{std::byte{8}}},
          {"ITID", u16_bytes(1)},
          {"UNAM", zstring("Log text")},
          {"CTDA", ctda_bytes(3)}};
}

}  // namespace

// Invariant: this test must fail when an entry's conditions do not move with it, when NAM0 or WNAM land out of order, or when a menu item loses a member.
TEST(TerminalEntries, RewritesTextsAndMenuItemsAndMovesConditionsWithTheirEntries) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  fo4::forms::TerminalEntries entries;
  entries.header = text("New header");
  entries.welcome = text("Welcome");
  entries.body = {{text("Second, now first"), 1}, {text("Brand new"), std::nullopt}};
  fo4::forms::TerminalMenuEntry kept;
  kept.text = text("Read log");
  kept.response = text("Reading");
  kept.display = text("Log text");
  kept.type = 8;
  kept.id = 1;
  kept.from = 0;
  fo4::forms::TerminalMenuEntry submenu;
  submenu.text = text("More");
  submenu.type = 4;
  submenu.id = 2;
  submenu.image = "Terminals\\Logo.dds";
  submenu.submenu = fo4::FormKey::parse("000801:Cond.esp");
  entries.items = {submenu, kept};

  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{
                                   "EDID", "OBND", "NAM0", "WNAM", "FULL", "FNAM", "BSIZ", "BTXT", "CTDA", "CIS1", "BTXT",
                                   "ISIZ", "ITXT", "ANAM", "ITID", "VNAM", "TNAM", "ITXT", "RNAM", "ANAM", "ITID", "UNAM",
                                   "CTDA"}));
  EXPECT_EQ(payloads(after, "CTDA"), (std::vector<Bytes>{ctda_bytes(2), ctda_bytes(3)}));
  EXPECT_EQ(payloads(after, "BSIZ").at(0), u32_bytes(2));
  EXPECT_EQ(payloads(after, "ISIZ").at(0), u32_bytes(2));
  EXPECT_EQ(payloads(after, "TNAM").at(0), u32_bytes(0x801));
  EXPECT_EQ(payloads(after, "ITID"), (std::vector<Bytes>{u16_bytes(2), u16_bytes(1)}));

  const auto info = fo4::forms::decode_terminal_info(after, *fo4::find_record(after, term_key()));
  ASSERT_EQ(info.body_texts.size(), 2u);
  EXPECT_EQ(info.body_texts[0].condition_count, 1u);
  EXPECT_EQ(info.body_texts[1].condition_count, 0u);
  ASSERT_EQ(info.menu_items.size(), 2u);
  EXPECT_EQ(info.menu_items[0].submenu, fo4::FormKey::parse("000801:Cond.esp"));
  EXPECT_EQ(info.menu_items[1].condition_count, 1u);
}

// Invariant: this test must fail when emptied lists leave rows behind, or drop a count that was there.
TEST(TerminalEntries, EmptyListsClearTheRowsAndKeepAZeroCount) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), {}), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "OBND", "FULL", "FNAM", "BSIZ", "ISIZ"}));
  EXPECT_EQ(payloads(after, "BSIZ").at(0), u32_bytes(0));

  auto bare = fo4::test::scope::make_plugin("TERM", {{"OBND", Bytes(12)}});
  ASSERT_EQ(fo4::forms::set_terminal_entries(bare, term_key(), {}), fo4::forms::TerminalEntriesWrite::written);
  EXPECT_EQ(signatures(reparse(bare)), (std::vector<std::string>{"EDID", "OBND"}));
}

// Invariant: this test must fail when a refused write changes the record.
TEST(TerminalEntries, RefusalsChangeNothing) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  const auto before = fo4::write_plugin(plugin);
  const auto refuse = [&](const fo4::forms::TerminalEntries& entries, fo4::forms::TerminalEntriesWrite expected) {
    EXPECT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), expected);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  };
  fo4::forms::TerminalEntries empty_body;
  empty_body.body = {{text(""), std::nullopt}};
  refuse(empty_body, fo4::forms::TerminalEntriesWrite::invalid_text);
  fo4::forms::TerminalEntries far_source;
  far_source.body = {{text("x"), 2}};
  refuse(far_source, fo4::forms::TerminalEntriesWrite::unknown_source);
  fo4::forms::TerminalEntries id_text;
  fo4::schema::LocalizedString id;
  id.id = 7;
  id_text.header = id;
  refuse(id_text, fo4::forms::TerminalEntriesWrite::localization_mismatch);
  fo4::forms::TerminalEntries bad_submenu;
  fo4::forms::TerminalMenuEntry item;
  item.text = text("Go");
  item.submenu = fo4::FormKey::parse("000801:Missing.esm");
  bad_submenu.items = {item};
  refuse(bad_submenu, fo4::forms::TerminalEntriesWrite::unknown_submenu);
  EXPECT_EQ(fo4::forms::set_terminal_entries(plugin, fo4::FormKey::parse("000999:Cond.esp"), {}),
            fo4::forms::TerminalEntriesWrite::record_missing);

  auto foreign = fo4::test::scope::make_plugin("TERM", {{"BTXT", zstring("a")}, {"ZZZZ", Bytes(1)}, {"ISIZ", u32_bytes(0)}});
  const auto foreign_before = fo4::write_plugin(foreign);
  EXPECT_EQ(fo4::forms::set_terminal_entries(foreign, term_key(), {}), fo4::forms::TerminalEntriesWrite::unexpected_layout);
  EXPECT_EQ(fo4::write_plugin(foreign), foreign_before);
  auto message = fo4::test::scope::make_plugin("MESG", {});
  EXPECT_EQ(fo4::forms::set_terminal_entries(message, term_key(), {}), fo4::forms::TerminalEntriesWrite::unsupported_record);
}

// Invariant: this test must fail when a subrecord after the menu items makes the write refuse, or when that subrecord is dropped or moved in front of the rows.
TEST(TerminalEntries, KeepsSubrecordsThatFollowTheMenuItems) {
  auto body = old_terminal();
  body.push_back({"SNAM", u32_bytes(0x123)});
  auto plugin = fo4::test::scope::make_plugin("TERM", body);
  fo4::forms::TerminalEntries entries;
  entries.body = {{text("Only"), 0}};
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after),
            (std::vector<std::string>{"EDID", "OBND", "FULL", "FNAM", "BSIZ", "BTXT", "CTDA", "ISIZ", "SNAM"}));
  EXPECT_EQ(payloads(after, "SNAM").at(0), u32_bytes(0x123));
}
