#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/core/signature.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace {

std::vector<std::byte> empty_plugin(std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  return out.bytes;
}

fo4::Record* mutable_record(std::vector<fo4::GroupChild>& children, const fo4::FormKey& key) {
  for (auto& child : children) {
    if (auto* group = std::get_if<fo4::Group>(&child)) {
      if (auto* found = mutable_record(group->children, key)) return found;
      continue;
    }
    auto& record = std::get<fo4::Record>(child);
    if (record.form_key == key) return &record;
  }
  return nullptr;
}

fo4::Record* mutable_record(fo4::Plugin& plugin, const fo4::FormKey& key) {
  for (auto& group : plugin.groups) {
    if (auto* found = mutable_record(group.children, key)) return found;
  }
  return nullptr;
}

std::vector<std::byte> link_payload(std::uint32_t reference) {
  std::vector<std::byte> bytes(8);
  std::memcpy(bytes.data() + 4, &reference, 4);
  return bytes;
}

std::uint32_t linked_reference_id(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_xlkr || subrecord.data.size() != 8) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, subrecord.data.data() + 4, 4);
    return value;
  }
  return 0;
}

struct Rooms {
  fo4::Plugin plugin;
  fo4::FormKey kitchen;
  fo4::FormKey pantry;
  fo4::FormKey base;
  fo4::FormKey anchor;
  fo4::FormKey linked;
};

Rooms rooms_master() {
  Rooms rooms{fo4::read_plugin(empty_plugin(0x800), "Base.esm"), {}, {}, {}, {}, {}};
  rooms.kitchen = fo4::forms::create_interior_cell(rooms.plugin, "Kitchen");
  rooms.pantry = fo4::forms::create_interior_cell(rooms.plugin, "Pantry");
  rooms.base = fo4::create_local_record(rooms.plugin, fo4::sig_misc);
  rooms.anchor = fo4::forms::create_placed_reference(
      rooms.plugin, {.cell = rooms.kitchen, .base = rooms.base, .persistent = true});
  rooms.linked = fo4::forms::create_placed_reference(
      rooms.plugin, {.cell = rooms.kitchen,
                     .base = rooms.base,
                     .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f},
                     .persistent = false});
  auto* linked = mutable_record(rooms.plugin, rooms.linked);
  linked->subrecords.push_back(fo4::Subrecord{fo4::sig_xlkr, link_payload(rooms.anchor.local().value()), false});
  fo4::forms::set_placed_reference_editor_id(rooms.plugin, rooms.linked, "KitchenCup");
  rooms.plugin = fo4::read_plugin(fo4::write_plugin(rooms.plugin), "Base.esm");
  return rooms;
}

std::optional<fo4::FormKey> cell_holding(const fo4::env::Environment& env, const fo4::FormKey& reference) {
  const auto* ref = env.winner(reference);
  if (ref == nullptr) return std::nullopt;
  return env.cell_of(*ref);
}

TEST(PlacedReferencePaste, CopiesAReferenceIntoAnotherInteriorCellOfAPatch) {
  const auto master = rooms_master();
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({master.plugin, patch});

  const fo4::PositionRotation placed{.x = 1.0f, .y = 2.0f, .z = 3.0f, .rz = 0.5f};
  const auto pasted = fo4::forms::paste_placed_reference(
      patch, env, master.linked, {.target_cell = master.pantry, .transform = placed});
  ASSERT_EQ(pasted.status, fo4::forms::PasteStatus::pasted);
  EXPECT_EQ(pasted.new_reference.owner(), patch.key);

  patch = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto after = fo4::env::Environment::from_plugins({master.plugin, patch});
  EXPECT_EQ(cell_holding(after, pasted.new_reference), master.pantry);
  EXPECT_EQ(cell_holding(after, master.linked), master.kitchen);
  const auto* copy = after.winner(pasted.new_reference);
  ASSERT_NE(copy, nullptr);
  const auto view = fo4::placed_decode::decode_placed_reference(after.plugin(copy->plugin), *copy->record);
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->base, master.base);
  EXPECT_TRUE(view->editor_id.empty());
  EXPECT_FLOAT_EQ(view->transform.x, 1.0f);
  EXPECT_FLOAT_EQ(view->transform.rz, 0.5f);
  EXPECT_FALSE(view->persistent);
  EXPECT_EQ(linked_reference_id(*copy->record), master.anchor.local().value());
}

TEST(PlacedReferencePaste, RefusesMissingDeletedAndNonCellTargetsWithoutChangingThePatch) {
  auto master = rooms_master();
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({master.plugin, patch});
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, master.linked, {.target_cell = master.base}).status,
            fo4::forms::PasteStatus::target_cell_missing);
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, master.base, {.target_cell = master.pantry}).status,
            fo4::forms::PasteStatus::unsupported_signature);
  const fo4::FormKey unknown{master.plugin.key, fo4::LocalFormId{0xABCD}};
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, unknown, {.target_cell = master.pantry}).status,
            fo4::forms::PasteStatus::reference_missing);

  auto* gone = mutable_record(master.plugin, master.linked);
  gone->header.flags = fo4::RecordFlags{gone->header.flags.value() | fo4::RecordFlags::deleted};
  const auto deleted_env = fo4::env::Environment::from_plugins({master.plugin, patch});
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, deleted_env, master.linked, {.target_cell = master.pantry}).status,
            fo4::forms::PasteStatus::reference_deleted);
  EXPECT_EQ(fo4::write_plugin(patch), before);
}

TEST(PlacedReferencePaste, PlacesExteriorCopiesByPositionAndPersistence) {
  auto plugin = fo4::read_plugin(empty_plugin(0x800), "World.esm");
  const auto world = fo4::create_record(plugin, fo4::sig_wrld, "Outside");
  ASSERT_EQ(world.status, fo4::RecordCreateStatus::created);
  const auto persistent_cell = fo4::forms::create_worldspace_persistent_cell(plugin, world.key, 0);
  const auto home = fo4::forms::create_exterior_cell(plugin, {.worldspace = world.key, .x = 0, .y = 0});
  const auto east = fo4::forms::create_exterior_cell(plugin, {.worldspace = world.key, .x = 1, .y = 0});
  const auto base = fo4::create_local_record(plugin, fo4::sig_misc);
  const auto rock = fo4::forms::create_placed_reference(
      plugin, {.cell = home, .base = base, .transform = {.x = 100.0f, .y = 100.0f}, .persistent = false});
  const auto statue = fo4::forms::create_placed_reference(
      plugin, {.cell = home, .base = base, .transform = {.x = 200.0f, .y = 200.0f}, .persistent = false});
  plugin = fo4::read_plugin(fo4::write_plugin(plugin), "World.esm");
  const auto own = fo4::env::Environment::from_plugins({plugin});
  ASSERT_EQ(fo4::forms::set_placed_reference_persistent(plugin, own, statue, true).status,
            fo4::forms::PersistenceStatus::changed);
  plugin = fo4::read_plugin(fo4::write_plugin(plugin), "World.esm");

  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({plugin, patch});
  const auto across = fo4::forms::paste_placed_reference(
      patch, env, rock, {.target_cell = home, .transform = {.x = 5000.0f, .y = 100.0f}});
  ASSERT_EQ(across.status, fo4::forms::PasteStatus::pasted);
  const auto kept = fo4::forms::paste_placed_reference(
      patch, env, statue, {.target_cell = home, .transform = {.x = 300.0f, .y = 300.0f}});
  ASSERT_EQ(kept.status, fo4::forms::PasteStatus::pasted);

  const auto before = fo4::write_plugin(patch);
  EXPECT_EQ(fo4::forms::paste_placed_reference(
                patch, env, rock, {.target_cell = home, .transform = {.x = 1.0e9f, .y = 0.0f}})
                .status,
            fo4::forms::PasteStatus::outside_worldspace);
  EXPECT_EQ(fo4::write_plugin(patch), before);

  patch = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto after = fo4::env::Environment::from_plugins({plugin, patch});
  EXPECT_EQ(cell_holding(after, across.new_reference), east);
  EXPECT_EQ(cell_holding(after, kept.new_reference), persistent_cell);
  EXPECT_EQ(cell_holding(after, rock), home);
}

}  // namespace
