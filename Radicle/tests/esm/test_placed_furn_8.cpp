#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell.h"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/furniture_markers.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include <bit>

namespace sec_test_placed_ref_flags {
namespace {
using Rows = std::vector<std::pair<std::uint32_t, std::string>>;
Rows table(const char* placed, const char* base) {
  const radicle_placed_ref_flag_row* rows = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_placed_ref_flag_table(placed, base, &rows, &count), RADICLE_STATUS_OK);
  Rows out;
  for (std::size_t i = 0; i < count; ++i) out.emplace_back(rows[i].bit, rows[i].name);
  return out;
}
// Constraint: masks and names are copied from xEdit Core/wbDefinitionsFO4.pas @93cc0bc5 (REFR 11347-11446, ACHR 4483-4491, projectile types 3200-3210 and 5944-5951); the bit must equal the mask's single set bit.
Rows from_masks(const std::vector<std::pair<std::uint32_t, std::string>>& masks) {
  Rows out;
  for (const auto& [mask, name] : masks) {
    EXPECT_EQ(std::popcount(mask), 1) << name;
    out.emplace_back(static_cast<std::uint32_t>(std::countr_zero(mask)), name);
  }
  return out;
}
const Rows& xedit_default() {
  static const Rows rows = from_masks({
      {0x00000010, "Ground Piece"}, {0x00000100, "LOD Respects Enable State"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"},
      {0x00010000, "Is Full LOD"}, {0x04000000, "Filter (Collision Geometry)"}, {0x08000000, "Bounding Box (Collision Geometry)"},
      {0x10000000, "Reflected By Auto Water"}, {0x40000000, "Ground"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_static_like() {
  static const Rows rows = from_masks({
      {0x00000010, "Ground Piece"}, {0x00000100, "LOD Respects Enable State"}, {0x00000200, "Hidden From Local Map"}, {0x00000400, "Persistent"},
      {0x00000800, "Initially Disabled"}, {0x00008000, "Visible when distant"}, {0x00010000, "Is Full LOD"}, {0x04000000, "Filter (Collision Geometry)"},
      {0x08000000, "Bounding Box (Collision Geometry)"}, {0x10000000, "Reflected By Auto Water"}, {0x20000000, "Don't Havok Settle"},
      {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_container_like() {
  static const Rows rows = from_masks({
      {0x00000010, "Ground Piece"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"}, {0x00010000, "Is Full LOD"}, {0x02000000, "No AI Acquire"},
      {0x04000000, "Filter (Collision Geometry)"}, {0x08000000, "Bounding Box (Collision Geometry)"}, {0x20000000, "Don't Havok Settle"},
      {0x40000000, "Ground"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_door() {
  static const Rows rows = from_masks({
      {0x00000004, "Minimal Use Door"}, {0x00000040, "Hidden From Local Map"}, {0x00000100, "Inaccessible"}, {0x00000400, "Persistent"},
      {0x00000800, "Initially Disabled"}, {0x00010000, "Is Full LOD"}, {0x04000000, "Filter (Collision Geometry)"},
      {0x08000000, "Bounding Box (Collision Geometry)"}, {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_light() {
  static const Rows rows = from_masks({
      {0x00000100, "Doesn't Light Water"}, {0x00000200, "Casts Shadows"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"},
      {0x00010000, "Never Fades"}, {0x00020000, "Doesn't Light Landscape"}, {0x02000000, "No AI Acquire"}, {0x10000000, "Reflected By Auto Water"},
      {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_movable_static() {
  static const Rows rows = from_masks({
      {0x00000010, "Ground Piece"}, {0x00000200, "Motion Blur"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"}, {0x00010000, "Is Full LOD"},
      {0x04000000, "Filter (Collision Geometry)"}, {0x08000000, "Bounding Box (Collision Geometry)"}, {0x10000000, "Reflected By Auto Water"},
      {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_addon_node() {
  static const Rows rows = from_masks({
      {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"}, {0x00010000, "Is Full LOD"}, {0x10000000, "Reflected By Auto Water"},
      {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_item_like() {
  static const Rows rows = from_masks({
      {0x00000010, "Ground Piece"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"}, {0x00010000, "Is Full LOD"}, {0x02000000, "No AI Acquire"},
      {0x10000000, "Reflected By Auto Water"}, {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, {0x80000000, "Multibound"}, });
  return rows;
}
const Rows& xedit_placed_npc() {
  static const Rows rows = from_masks({
      {1u << 9, "Starts Dead"}, {1u << 10, "Persistent"}, {1u << 11, "Initially Disabled"}, {1u << 13, "Starts Unconscious"}, {1u << 25, "No AI Acquire"},
      {1u << 29, "Don't Havok Settle"}, });
  return rows;
}
const Rows& xedit_placed_projectile() {
  static const Rows rows = from_masks({
      {0x00000080, "Turn Off Fire"}, {0x00000400, "Persistent"}, {0x00000800, "Initially Disabled"}, {0x10000000, "Reflected By Auto Water"},
      {0x20000000, "Don't Havok Settle"}, {0x40000000, "No Respawn"}, });
  return rows;
}
TEST(PlacedRefFlagTable, EveryBaseGroupMatchesTheXeditTable) {
  for (const char* base : {"ACTI", "STAT", "SCOL", "TREE"}) EXPECT_EQ(table("REFR", base), xedit_static_like()) << base;
  for (const char* base : {"CONT", "TERM"}) EXPECT_EQ(table("REFR", base), xedit_container_like()) << base;
  EXPECT_EQ(table("REFR", "DOOR"), xedit_door());
  EXPECT_EQ(table("REFR", "LIGH"), xedit_light());
  EXPECT_EQ(table("REFR", "MSTT"), xedit_movable_static());
  EXPECT_EQ(table("REFR", "ADDN"), xedit_addon_node());
  for (const char* base : {"ALCH", "BOOK", "SCRL", "AMMO", "ARMO", "INGR", "KEYM", "MISC", "FURN", "WEAP"}) {
    EXPECT_EQ(table("REFR", base), xedit_item_like()) << base;
  }
}
TEST(PlacedRefFlagTable, UnmatchedOrMissingBaseSelectsTheDefaultTable) {
  for (const char* base : {"NOTE", "NPC_", "ZZZZ", "", "stat", "STATIC"}) { EXPECT_EQ(table("REFR", base), xedit_default()) << base; }
  EXPECT_EQ(table("REFR", nullptr), xedit_default());
}
TEST(PlacedRefFlagTable, PlacedNpcIgnoresTheBase) {
  for (const char* base : {"NPC_", "STAT", "DOOR", "ZZZZ"}) EXPECT_EQ(table("ACHR", base), xedit_placed_npc()) << base;
  EXPECT_EQ(table("ACHR", nullptr), xedit_placed_npc());
}
TEST(PlacedRefFlagTable, PlacedProjectileTypesShareOneTableAndIgnoreTheBase) {
  for (const char* placed : {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"}) {
    EXPECT_EQ(table(placed, "STAT"), xedit_placed_projectile()) << placed;
    EXPECT_EQ(table(placed, nullptr), xedit_placed_projectile()) << placed;
  }
}
TEST(PlacedRefFlagTable, AnUnknownPlacedSignatureFollowsTheBase) {
  EXPECT_EQ(table("ZZZZ", "STAT"), xedit_static_like());
  EXPECT_EQ(table("ZZZZ", nullptr), xedit_default());
}
TEST(PlacedRefFlagTable, TheSameBitNamesDifferentFlagsPerBase) {
  const auto bit9 = [](const Rows& rows) {
    for (const auto& [bit, name] : rows) { if (bit == 9) return name; }
    return std::string{};
  };
  EXPECT_EQ(bit9(table("REFR", "STAT")), "Hidden From Local Map");
  EXPECT_EQ(bit9(table("REFR", "MSTT")), "Motion Blur");
  EXPECT_EQ(bit9(table("REFR", "LIGH")), "Casts Shadows");
  EXPECT_EQ(bit9(table("REFR", "ZZZZ")), "");
}
TEST(PlacedRefFlagTable, RowsAreAscendingAndStable) {
  const radicle_placed_ref_flag_row* first = nullptr;
  const radicle_placed_ref_flag_row* second = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_placed_ref_flag_table("REFR", "DOOR", &first, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_placed_ref_flag_table("REFR", "DOOR", &second, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(first, second);
  for (std::size_t i = 1; i < count; ++i) EXPECT_LT(first[i - 1].bit, first[i].bit);
}
TEST(PlacedRefFlagTable, NullArgumentsAreInvalid) {
  const radicle_placed_ref_flag_row* rows = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_placed_ref_flag_table(nullptr, "STAT", &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_placed_ref_flag_table("REFR", "STAT", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_placed_ref_flag_table("REFR", "STAT", &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace
}  // namespace sec_test_placed_ref_flags

namespace sec_test_placed_reference_paste {
namespace {
std::vector<std::byte> empty_plugin(std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, next_form_id, 1.0f, 0, 131);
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
  for (auto& group : plugin.groups) { if (auto* found = mutable_record(group.children, key)) return found; }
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
  rooms.anchor = fo4::forms::create_placed_reference( rooms.plugin, {.cell = rooms.kitchen, .base = rooms.base, .persistent = true});
  rooms.linked = fo4::forms::create_placed_reference( rooms.plugin, {.cell = rooms.kitchen, .base = rooms.base,
                     .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false});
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
  const auto pasted = fo4::forms::paste_placed_reference( patch, env, master.linked, {.target_cell = master.pantry, .transform = placed});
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
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, master.linked, {.target_cell = master.base}).status, fo4::forms::PasteStatus::target_cell_missing);
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, master.base, {.target_cell = master.pantry}).status, fo4::forms::PasteStatus::unsupported_signature);
  const fo4::FormKey unknown{master.plugin.key, fo4::LocalFormId{0xABCD}};
  EXPECT_EQ(fo4::forms::paste_placed_reference(patch, env, unknown, {.target_cell = master.pantry}).status, fo4::forms::PasteStatus::reference_missing);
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
  const auto rock = fo4::forms::create_placed_reference( plugin, {.cell = home, .base = base, .transform = {.x = 100.0f, .y = 100.0f}, .persistent = false});
  const auto statue = fo4::forms::create_placed_reference( plugin, {.cell = home, .base = base, .transform = {.x = 200.0f, .y = 200.0f}, .persistent = false});
  plugin = fo4::read_plugin(fo4::write_plugin(plugin), "World.esm");
  const auto own = fo4::env::Environment::from_plugins({plugin});
  ASSERT_EQ(fo4::forms::set_placed_reference_persistent(plugin, own, statue, true).status, fo4::forms::PersistenceStatus::changed);
  plugin = fo4::read_plugin(fo4::write_plugin(plugin), "World.esm");
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({plugin, patch});
  const auto across = fo4::forms::paste_placed_reference( patch, env, rock, {.target_cell = home, .transform = {.x = 5000.0f, .y = 100.0f}});
  ASSERT_EQ(across.status, fo4::forms::PasteStatus::pasted);
  const auto kept = fo4::forms::paste_placed_reference( patch, env, statue, {.target_cell = home, .transform = {.x = 300.0f, .y = 300.0f}});
  ASSERT_EQ(kept.status, fo4::forms::PasteStatus::pasted);
  const auto before = fo4::write_plugin(patch);
  EXPECT_EQ(fo4::forms::paste_placed_reference( patch, env, rock, {.target_cell = home, .transform = {.x = 1.0e9f, .y = 0.0f}}) .status,
            fo4::forms::PasteStatus::outside_worldspace);
  EXPECT_EQ(fo4::write_plugin(patch), before);
  patch = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto after = fo4::env::Environment::from_plugins({plugin, patch});
  EXPECT_EQ(cell_holding(after, across.new_reference), east);
  EXPECT_EQ(cell_holding(after, kept.new_reference), persistent_cell);
  EXPECT_EQ(cell_holding(after, rock), home);
}
}  // namespace
}  // namespace sec_test_placed_reference_paste

namespace sec_test_furniture_markers {
using fo4::test::esm::u32_bytes; using fo4::test::esm::reparse; using fo4::test::esm::Bytes;
namespace {
struct Piece {
  std::string_view signature;
  Bytes data;
};
fo4::FormKey furn_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
fo4::FormKey misc_key() { return fo4::FormKey::parse("000910:Patch.esp"); }
std::vector<std::byte> make_plugin(const std::vector<Piece>& pieces, std::uint16_t form_version = 131) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "FURN", 0);
  const auto record = fo4::test::begin_record(out, "FURN", 0, 0x00000800, form_version);
  for (const auto& piece : pieces) fo4::test::write_subrecord(out, piece.signature, piece.data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000910);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  return out.bytes;
}
std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, furn_key())->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}
Bytes payload(const fo4::Plugin& plugin, std::string_view signature) {
  for (const auto& subrecord : fo4::find_record(plugin, furn_key())->subrecords) { if (subrecord.signature.to_string() == signature) return subrecord.data; }
  return {};
}
std::uint32_t word(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
constexpr std::uint32_t k_upper = 0xFFC00000u;
fo4::forms::FurnitureMarkerEdit marker(bool enabled, float x, float y, float z, float rotation, std::uint8_t types) {
  return {enabled, x, y, z, rotation, types};
}
}  // namespace
TEST(FurnitureMarkers, InsertsAMissingSnamBetweenXmrkAndAppr) {
  auto plugin = fo4::read_plugin( make_plugin({{"MNAM", u32_bytes(k_upper | 0x3Fu)}, {"WBDT", Bytes(1)}, {"XMRK", Bytes(1)}, {"APPR", Bytes(4)}}), "Patch.esp");
  const std::vector<fo4::forms::FurnitureMarkerEdit> markers{marker(true, 1.0f, 2.0f, 3.0f, -90.0f, 11), marker(false, 0.0f, 0.0f, 0.0f, 0.0f, 255)};
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), markers), fo4::forms::FurnitureMarkersWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"MNAM", "WBDT", "XMRK", "SNAM", "APPR"}));
  const auto snam = payload(after, "SNAM");
  ASSERT_EQ(snam.size(), 48u);
  EXPECT_EQ(word(snam, 0), 0x3F800000u);
  EXPECT_EQ(word(snam, 4), 0x40000000u);
  EXPECT_EQ(word(snam, 8), 0x40400000u);
  EXPECT_EQ(word(snam, 12), 0xC2B40000u);
  EXPECT_EQ(word(snam, 16), 0u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(snam[20]), 11);
  EXPECT_EQ(std::to_integer<std::uint8_t>(snam[44]), 255);
  EXPECT_EQ(word(payload(after, "MNAM"), 0), k_upper | 0x1u);
}
TEST(FurnitureMarkers, ReplacesAnExistingSnamAndKeepsTheUpperMnamBits) {
  auto plugin = fo4::read_plugin( make_plugin({{"MNAM", u32_bytes(k_upper | 0x7u)}, {"SNAM", Bytes(72)}, {"APPR", Bytes(4)}}), "Patch.esp");
  const std::vector<fo4::forms::FurnitureMarkerEdit> markers{marker(true, 0, 0, 0, 0, 1)};
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), markers), fo4::forms::FurnitureMarkersWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"MNAM", "SNAM", "APPR"}));
  EXPECT_EQ(payload(after, "SNAM").size(), 24u);
  EXPECT_EQ(word(payload(after, "MNAM"), 0), k_upper | 0x1u);
}
TEST(FurnitureMarkers, AnEmptyListRemovesTheSnamAndClearsTheInteractionBits) {
  auto plugin = fo4::read_plugin(make_plugin({{"MNAM", u32_bytes(k_upper | 0x3u)}, {"SNAM", Bytes(48)}}), "Patch.esp");
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), {}), fo4::forms::FurnitureMarkersWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"MNAM"}));
  EXPECT_EQ(word(payload(after, "MNAM"), 0), k_upper);
}
TEST(FurnitureMarkers, AddsAnMnamWhenTheRecordHasNoneAndAMarkerIsEnabled) {
  auto plugin = fo4::read_plugin(make_plugin({{"WBDT", Bytes(1)}, {"XMRK", Bytes(1)}}), "Patch.esp");
  const std::vector<fo4::forms::FurnitureMarkerEdit> markers{marker(true, 0, 0, 0, 0, 255)};
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), markers), fo4::forms::FurnitureMarkersWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"MNAM", "WBDT", "XMRK", "SNAM"}));
  EXPECT_EQ(word(payload(after, "MNAM"), 0), 1u);
}
TEST(FurnitureMarkers, FormVersionBelow125WritesTwentyByteElements) {
  auto plugin = fo4::read_plugin(make_plugin({{"MNAM", u32_bytes(0)}, {"XMRK", Bytes(1)}}, 124), "Patch.esp");
  const std::vector<fo4::forms::FurnitureMarkerEdit> markers{marker(true, 4.0f, 0, 0, 0, 255), marker(true, 0, 0, 0, 0, 255)};
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), markers), fo4::forms::FurnitureMarkersWrite::written);
  const auto after = reparse(plugin);
  const auto snam = payload(after, "SNAM");
  ASSERT_EQ(snam.size(), 40u);
  EXPECT_EQ(word(snam, 0), 0x40800000u);
  EXPECT_EQ(word(payload(after, "MNAM"), 0), 3u);
}
TEST(FurnitureMarkers, RefusalsChangeNothing) {
  auto plugin = fo4::read_plugin(make_plugin({{"MNAM", u32_bytes(0)}, {"SNAM", Bytes(24)}, {"ZZZZ", Bytes(1)}}), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  const std::vector<fo4::forms::FurnitureMarkerEdit> many(23, marker(true, 0, 0, 0, 0, 255));
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, furn_key(), many), fo4::forms::FurnitureMarkersWrite::too_many_markers);
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, misc_key(), many), fo4::forms::FurnitureMarkersWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_furniture_markers(plugin, fo4::FormKey::parse("000999:Patch.esp"), {}), fo4::forms::FurnitureMarkersWrite::record_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  auto bare = fo4::read_plugin(make_plugin({{"ZZZZ", Bytes(1)}}), "Patch.esp");
  const auto bare_before = fo4::write_plugin(bare);
  const std::vector<fo4::forms::FurnitureMarkerEdit> one{marker(true, 0, 0, 0, 0, 255)};
  EXPECT_EQ(fo4::forms::set_furniture_markers(bare, furn_key(), one), fo4::forms::FurnitureMarkersWrite::no_insertion_point);
  EXPECT_EQ(fo4::write_plugin(bare), bare_before);
}
}  // namespace sec_test_furniture_markers
