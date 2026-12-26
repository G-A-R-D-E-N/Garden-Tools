#include "core_test_common.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/patch/location_refs.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include <atomic>
#include <thread>
#include <tuple>
namespace sec_test_location_refs {
namespace {
using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;
constexpr std::uint32_t kPersistent = 0x400u;
constexpr std::uint32_t kDisabled = 0x800u;
constexpr std::uint32_t kHome = 0x800;
constexpr std::uint32_t kAway = 0x801;
constexpr std::uint32_t kCell = 0x810;
constexpr std::uint32_t kBase = 0x820;
constexpr std::uint32_t kRefType = 0x830;
constexpr std::uint32_t kNpc = 0x840;
constexpr std::uint32_t kOldRef = 0x900;
constexpr std::uint32_t kNewRef = 0x01000800;
constexpr std::uint32_t kNewActor = 0x01000801;
struct Sub {
  std::string_view signature;
  Bytes data;
};
std::string label_of(std::uint32_t value) {
  std::string out;
  for (std::size_t shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>((value >> shift) & 0xFFu));
  return out;
}
Bytes u32s(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes persist_entry(std::uint32_t ref, std::uint32_t container) {
  ByteWriter out;
  out.u32(ref);
  out.u32(container);
  out.u16(0);
  out.u16(0);
  return out.bytes;
}
Bytes special_entry(std::uint32_t type, std::uint32_t ref, std::uint32_t container) {
  ByteWriter out;
  out.u32(type);
  out.u32(ref);
  out.u32(container);
  out.u16(0);
  out.u16(0);
  return out.bytes;
}
Bytes text(std::string_view value) {
  ByteWriter out;
  out.raw(value);
  out.u8(0);
  return out.bytes;
}
Bytes placement() {
  ByteWriter out;
  for (int index = 0; index < 6; ++index) out.f32(10.0f);
  return out.bytes;
}
void header(ByteWriter& out, std::initializer_list<std::string_view> masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    fo4::test::write_subrecord(out, "MAST", text(master));
    fo4::test::write_subrecord(out, "DATA", u32s({0, 0}));
  }
  fo4::test::end_record(out, tes4);
}
void record(ByteWriter& out, std::string_view signature, std::uint32_t flags, std::uint32_t id,
            const std::vector<Sub>& subs) {
  const auto at = fo4::test::begin_record(out, signature, flags, id);
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, at);
}
void top(ByteWriter& out, std::string_view signature, std::uint32_t flags, std::uint32_t id,
         const std::vector<Sub>& subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  record(out, signature, flags, id, subs);
  fo4::test::end_group(out, group);
}
struct Placed {
  std::string_view signature;
  std::uint32_t flags;
  std::uint32_t id;
  std::vector<Sub> subs;
};
void interior_cell(ByteWriter& out, const std::vector<Placed>& children) {
  const auto group = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(0), 2);
  const auto sub = fo4::test::begin_group(out, label_of(0), 3);
  record(out, "CELL", 0, kCell, {{"EDID", text("Cell")}, {"DATA", u32s({1})}, {"XLCN", u32s({kHome})}});
  const auto kids = fo4::test::begin_group(out, label_of(kCell), 6);
  const auto persistent = fo4::test::begin_group(out, label_of(kCell), 8);
  for (const auto& child : children) record(out, child.signature, child.flags, child.id, child.subs);
  fo4::test::end_group(out, persistent);
  fo4::test::end_group(out, kids);
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, group);
}
Bytes master_plugin() {
  ByteWriter out;
  header(out, {});
  top(out, "LCRT", 0, kRefType, {{"EDID", text("Boss")}});
  top(out, "STAT", 0, kBase, {{"EDID", text("Rock")}});
  top(out, "NPC_", 0, kNpc, {{"EDID", text("Hero")}, {"ACBS", u32s({0x20, 0, 0, 0, 0, 0})}});
  const auto group = fo4::test::begin_group(out, "LCTN", 0);
  record(out, "LCTN", 0, kHome, {{"EDID", text("Home")},
                                 {"LCPR", persist_entry(kOldRef, kCell)},
                                 {"LCSR", special_entry(kRefType, kOldRef, kCell)},
                                 {"FULL", text("Home")}});
  record(out, "LCTN", 0, kAway, {{"EDID", text("Away")}, {"FULL", text("Away")}});
  fo4::test::end_group(out, group);
  interior_cell(out, {{"REFR", kPersistent, kOldRef,
                       {{"NAME", u32s({kBase})}, {"XLRT", u32s({kRefType})}, {"DATA", placement()}}}});
  return out.bytes;
}
Bytes mod_plugin() {
  ByteWriter out;
  header(out, {"Master.esm"});
  interior_cell(out, {
      {"REFR", kPersistent, kOldRef,
       {{"NAME", u32s({kBase})}, {"XLCN", u32s({kAway})}, {"XLRT", u32s({kRefType})}, {"DATA", placement()}}},
      {"REFR", kPersistent | kDisabled, kNewRef,
       {{"NAME", u32s({kBase})}, {"XLRT", u32s({kRefType})}, {"DATA", placement()}}},
      {"ACHR", kPersistent, kNewActor, {{"NAME", u32s({kNpc})}, {"DATA", placement()}}},
  });
  return out.bytes;
}
constexpr std::uint32_t kWorld = 0x850;
constexpr std::uint32_t kCellA = 0x860;
constexpr std::uint32_t kCellB = 0x861;
Bytes grid(std::int32_t x, std::int32_t y) {
  ByteWriter out;
  out.u32(static_cast<std::uint32_t>(x));
  out.u32(static_cast<std::uint32_t>(y));
  out.u32(0);
  return out.bytes;
}
Bytes cell_list(std::uint32_t world, std::int16_t y, std::int16_t x) {
  ByteWriter out;
  out.u32(world);
  out.u16(static_cast<std::uint16_t>(y));
  out.u16(static_cast<std::uint16_t>(x));
  return out.bytes;
}
void world(ByteWriter& out, const std::vector<std::vector<Sub>>& cells, const std::vector<std::uint32_t>& ids) {
  const auto top_group = fo4::test::begin_group(out, "WRLD", 0);
  record(out, "WRLD", 0, kWorld, {{"EDID", text("World")}});
  const auto children = fo4::test::begin_group(out, label_of(kWorld), 1);
  const auto block = fo4::test::begin_group(out, label_of(0), 4);
  const auto sub = fo4::test::begin_group(out, label_of(0), 5);
  for (std::size_t index = 0; index < cells.size(); ++index) record(out, "CELL", 0, ids[index], cells[index]);
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top_group);
}
Bytes world_master() {
  ByteWriter out;
  header(out, {});
  const auto group = fo4::test::begin_group(out, "LCTN", 0);
  record(out, "LCTN", 0, kHome, {{"EDID", text("Home")}, {"LCEC", cell_list(kWorld, 1, 2)}, {"FULL", text("Home")}});
  record(out, "LCTN", 0, kAway, {{"EDID", text("Away")}, {"FULL", text("Away")}});
  fo4::test::end_group(out, group);
  world(out, {{{"EDID", text("A")}, {"XCLC", grid(2, 1)}, {"XLCN", u32s({kHome})}}, {{"EDID", text("B")}, {"XCLC", grid(5, 4)}}},
        {kCellA, kCellB});
  return out.bytes;
}
Bytes world_mod() {
  ByteWriter out;
  header(out, {"Master.esm"});
  world(out, {{{"EDID", text("A")}, {"XCLC", grid(2, 1)}, {"XLCN", u32s({kAway})}},
              {{"EDID", text("B")}, {"XCLC", grid(5, 4)}, {"XLCN", u32s({kHome})}}},
        {kCellA, kCellB});
  return out.bytes;
}
constexpr std::uint32_t kWorldRef = 0x870;
Bytes world_with_ref(bool marked) {
  ByteWriter out;
  header(out, marked ? std::initializer_list<std::string_view>{"Master.esm"} : std::initializer_list<std::string_view>{});
  if (!marked) top(out, "STAT", 0, kBase, {{"EDID", text("Rock")}});
  if (!marked) top(out, "LCTN", 0, kAway, {{"EDID", text("Away")}});
  const auto top_group = fo4::test::begin_group(out, "WRLD", 0);
  std::vector<Sub> subs{{"EDID", text("World")}};
  if (marked) subs.push_back({"XLCN", u32s({kAway})});
  record(out, "WRLD", 0, kWorld, subs);
  if (!marked) {
    const auto children = fo4::test::begin_group(out, label_of(kWorld), 1);
    const auto block = fo4::test::begin_group(out, label_of(0), 4);
    const auto sub = fo4::test::begin_group(out, label_of(0), 5);
    record(out, "CELL", 0, kCellB, {{"EDID", text("B")}, {"XCLC", grid(5, 4)}});
    const auto kids = fo4::test::begin_group(out, label_of(kCellB), 6);
    const auto persistent = fo4::test::begin_group(out, label_of(kCellB), 8);
    record(out, "REFR", kPersistent, kWorldRef, {{"NAME", u32s({kBase})}, {"DATA", placement()}});
    fo4::test::end_group(out, persistent);
    fo4::test::end_group(out, kids);
    fo4::test::end_group(out, sub);
    fo4::test::end_group(out, block);
    fo4::test::end_group(out, children);
  }
  fo4::test::end_group(out, top_group);
  return out.bytes;
}
constexpr std::uint32_t kTopCell = 0x880;
constexpr std::uint32_t kGoneRef = 0x890;
constexpr std::uint32_t kParent = 0x891;
constexpr std::uint32_t kGridRef = 0x01000810;
constexpr std::uint32_t kEnableRef = 0x01000811;
constexpr std::uint32_t kLinkedRef = 0x01000812;
constexpr std::uint32_t kStaticLinkRef = 0x01000813;
constexpr std::uint32_t kDeleted = 0x20u;
Bytes placed_at(float x, float y) {
  ByteWriter out;
  out.f32(x);
  out.f32(y);
  for (int index = 0; index < 4; ++index) out.f32(0.0f);
  return out.bytes;
}
Bytes grid_persist(std::uint32_t ref, std::uint32_t container, std::int16_t y, std::int16_t x) {
  ByteWriter out;
  out.u32(ref);
  out.u32(container);
  out.u16(static_cast<std::uint16_t>(y));
  out.u16(static_cast<std::uint16_t>(x));
  return out.bytes;
}
void top_cell_world(ByteWriter& out, std::uint32_t world_flags, const std::vector<Sub>& world_subs,
                    const std::vector<Placed>& persistent_refs, bool with_grid_cell) {
  const auto top_group = fo4::test::begin_group(out, "WRLD", 0);
  record(out, "WRLD", world_flags, kWorld, world_subs);
  const auto children = fo4::test::begin_group(out, label_of(kWorld), 1);
  record(out, "CELL", 0x400u, kTopCell, {{"DATA", u32s({2})}});
  const auto kids = fo4::test::begin_group(out, label_of(kTopCell), 6);
  const auto persistent = fo4::test::begin_group(out, label_of(kTopCell), 8);
  for (const auto& ref : persistent_refs) record(out, ref.signature, ref.flags, ref.id, ref.subs);
  fo4::test::end_group(out, persistent);
  fo4::test::end_group(out, kids);
  if (with_grid_cell) {
    const auto block = fo4::test::begin_group(out, label_of(0), 4);
    const auto sub = fo4::test::begin_group(out, label_of(0), 5);
    record(out, "CELL", 0, kCellA, {{"EDID", text("A")}, {"XCLC", grid(2, 1)}, {"XLCN", u32s({kHome})}});
    fo4::test::end_group(out, sub);
    fo4::test::end_group(out, block);
  }
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top_group);
}
Bytes top_cell_master() {
  ByteWriter out;
  header(out, {});
  top(out, "STAT", 0, kBase, {{"EDID", text("Rock")}});
  const auto group = fo4::test::begin_group(out, "LCTN", 0);
  record(out, "LCTN", 0, kHome, {{"EDID", text("Home")}, {"LCPR", grid_persist(kGoneRef, kWorld, 1, 2)}, {"FULL", text("Home")}});
  record(out, "LCTN", 0, kAway, {{"EDID", text("Away")}, {"FULL", text("Away")}});
  fo4::test::end_group(out, group);
  top_cell_world(out, 0, {{"EDID", text("World")}},
                 {{"REFR", kPersistent, kGoneRef, {{"NAME", u32s({kBase})}, {"DATA", placed_at(8200.0f, 4100.0f)}}},
                  {"REFR", 0, kParent, {{"NAME", u32s({kBase})}, {"DATA", placed_at(10.0f, 10.0f)}}}},
                 true);
  return out.bytes;
}
Bytes top_cell_mod() {
  ByteWriter out;
  header(out, {"Master.esm"});
  top_cell_world(out, 0, {{"EDID", text("World")}},
                 {{"REFR", kPersistent | kDeleted, kGoneRef, {{"NAME", u32s({kBase})}, {"DATA", placed_at(8200.0f, 4100.0f)}}},
                  {"REFR", kPersistent, kGridRef, {{"NAME", u32s({kBase})}, {"DATA", placed_at(8200.0f, 4100.0f)}}},
                  {"REFR", kPersistent, kEnableRef,
                   {{"NAME", u32s({kBase})}, {"DATA", placed_at(8300.0f, 4200.0f)}, {"XESP", u32s({kParent, 1})}}},
                  {"REFR", kPersistent, kLinkedRef,
                   {{"NAME", u32s({kBase})}, {"DATA", placed_at(10.0f, 10.0f)}, {"XLRL", u32s({kAway})}}},
                  {"REFR", kPersistent, kStaticLinkRef,
                   {{"NAME", u32s({kBase})}, {"DATA", placed_at(20.0f, 20.0f)}, {"XLRL", u32s({kBase})}}}},
                 false);
  return out.bytes;
}
fo4::FormKey master_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Master.esm"), fo4::LocalFormId{local}};
}
std::vector<std::uint32_t> words(const fo4::Plugin& plugin, std::uint32_t location, std::string_view signature) {
  std::vector<std::uint32_t> out;
  const auto* found = fo4::find_record(plugin, master_key(location));
  if (found == nullptr) return out;
  for (const auto& sub : found->subrecords) {
    if (sub.signature != fo4::Signature::from_string(signature)) continue;
    for (std::size_t at = 0; at + 4 <= sub.data.size(); at += 4) {
      out.push_back(fo4::binary::raw::read_u32(sub.data, at));
    }
  }
  return out;
}
std::pair<fo4::Plugin, fo4::Plugin> loaded() {
  return {fo4::read_plugin(master_plugin(), "Master.esm"), fo4::read_plugin(mod_plugin(), "Mod.esp")};
}
fo4::patch::LocationRefsResult run(fo4::Plugin& target) {
  auto [master, mod] = loaded();
  std::vector<fo4::Plugin> order;
  order.push_back(std::move(master));
  order.push_back(target);
  const auto env = fo4::env::Environment::from_plugins(std::move(order));
  return fo4::patch::rebuild_location_refs(env, target);
}
}  // namespace
// Detects: a reference moved to another location, a new persistent ref and a unique actor not reaching the location lists.
TEST(LocationRefs, RebuildsTheAddedAndRemovedListsFromThePluginsReferences) {
  auto target = loaded().second;
  const auto result = run(target);
  EXPECT_EQ(result.counts.locations_written, 2u);
  EXPECT_EQ(result.counts.overrides_created, 2u);
  EXPECT_EQ(words(target, kHome, "ACPR"), (std::vector<std::uint32_t>{kNewRef, kCell, 0, kNewActor, kCell, 0}));
  EXPECT_EQ(words(target, kHome, "RCPR"), (std::vector<std::uint32_t>{kOldRef}));
  EXPECT_EQ(words(target, kHome, "ACSR"), (std::vector<std::uint32_t>{kRefType, kNewRef, kCell, 0}));
  EXPECT_EQ(words(target, kHome, "RCSR"), (std::vector<std::uint32_t>{kOldRef}));
  EXPECT_EQ(words(target, kHome, "ACUN"), (std::vector<std::uint32_t>{kNpc, kNewActor, kHome}));
  EXPECT_EQ(words(target, kHome, "ACID"), (std::vector<std::uint32_t>{kNewRef}));
  EXPECT_EQ(words(target, kHome, "LCPR"), (std::vector<std::uint32_t>{kOldRef, kCell, 0}));
  EXPECT_EQ(words(target, kAway, "ACPR"), (std::vector<std::uint32_t>{kOldRef, kCell, 0}));
  EXPECT_EQ(words(target, kAway, "ACSR"), (std::vector<std::uint32_t>{kRefType, kOldRef, kCell, 0}));
}
// Detects: the location data block landing after FULL, or a second rebuild rewriting lists that already match.
TEST(LocationRefs, KeepsTheBlockAfterTheEditorIdAndASecondRebuildChangesNothing) {
  auto target = loaded().second;
  run(target);
  const auto* home = fo4::find_record(target, master_key(kHome));
  ASSERT_NE(home, nullptr);
  std::vector<std::string> order;
  for (const auto& sub : home->subrecords) order.push_back(sub.signature.to_string());
  EXPECT_EQ(order, (std::vector<std::string>{"EDID", "ACPR", "LCPR", "RCPR", "ACUN", "ACSR", "LCSR", "RCSR", "ACID", "FULL"}));
  const auto written = fo4::write_plugin(target);
  auto reloaded = fo4::read_plugin(written, "Mod.esp");
  const auto again = run(reloaded);
  EXPECT_EQ(again.counts.locations_written, 0u);
}
// Detects: an exterior cell moved to another location staying in the old location's cell list, or ACEC written in the wrong grid order.
TEST(LocationRefs, MovesExteriorCellsBetweenLocationCellLists) {
  std::vector<fo4::Plugin> order;
  order.push_back(fo4::read_plugin(world_master(), "Master.esm"));
  auto target = fo4::read_plugin(world_mod(), "Mod.esp");
  order.push_back(target);
  const auto env = fo4::env::Environment::from_plugins(std::move(order));
  const auto result = fo4::patch::rebuild_location_refs(env, target);
  EXPECT_EQ(result.counts.locations_written, 2u);
  EXPECT_EQ(result.counts.cells, 2u);
  EXPECT_EQ(words(target, kHome, "ACEC"), (std::vector<std::uint32_t>{kWorld, 0x00050004u}));
  EXPECT_EQ(words(target, kHome, "RCEC"), (std::vector<std::uint32_t>{kWorld, 0x00020001u}));
  EXPECT_EQ(words(target, kHome, "LCEC"), (std::vector<std::uint32_t>{kWorld, 0x00020001u}));
  EXPECT_EQ(words(target, kAway, "ACEC"), (std::vector<std::uint32_t>{kWorld, 0x00020001u}));
  const auto* home = fo4::find_record(target, master_key(kHome));
  ASSERT_NE(home, nullptr);
  std::vector<std::string> subs;
  for (const auto& sub : home->subrecords) subs.push_back(sub.signature.to_string());
  EXPECT_EQ(subs, (std::vector<std::string>{"EDID", "ACEC", "LCEC", "RCEC", "FULL"}));
}
// Detects: giving a worldspace a location leaving its persistent references out of that location's list.
TEST(LocationRefs, RescansAWorldspaceWhoseLocationChanges) {
  std::vector<fo4::Plugin> order;
  order.push_back(fo4::read_plugin(world_with_ref(false), "Master.esm"));
  auto target = fo4::read_plugin(world_with_ref(true), "Mod.esp");
  order.push_back(target);
  const auto env = fo4::env::Environment::from_plugins(std::move(order));
  const auto result = fo4::patch::rebuild_location_refs(env, target);
  EXPECT_EQ(result.counts.locations_written, 1u);
  EXPECT_EQ(words(target, kAway, "ACPR"), (std::vector<std::uint32_t>{kWorldRef, kWorld, 0}));
}
// Detects: a reference in a worldspace's persistent cell missing the location of the exterior cell at its grid, a location reference (XLRL) not used or used when it names something other than a location, a deleted reference staying listed, or an enable parent (XESP) not reaching ACEP.
TEST(LocationRefs, FindsTheLocationByGridAndLocationReferenceAndDropsDeletedReferences) {
  std::vector<fo4::Plugin> order;
  order.push_back(fo4::read_plugin(top_cell_master(), "Master.esm"));
  auto target = fo4::read_plugin(top_cell_mod(), "Mod.esp");
  order.push_back(target);
  const auto env = fo4::env::Environment::from_plugins(std::move(order));
  const auto result = fo4::patch::rebuild_location_refs(env, target);
  EXPECT_EQ(result.counts.locations_written, 2u);
  EXPECT_EQ(result.locations, (std::vector<fo4::FormKey>{master_key(kHome), master_key(kAway)}));
  EXPECT_EQ(words(target, kHome, "ACPR"),
            (std::vector<std::uint32_t>{kGridRef, kWorld, 0x00020001u, kEnableRef, kWorld, 0x00020001u}));
  EXPECT_EQ(words(target, kHome, "RCPR"), (std::vector<std::uint32_t>{kGoneRef}));
  EXPECT_EQ(words(target, kHome, "ACEP"), (std::vector<std::uint32_t>{kEnableRef, kParent, 1u}));
  EXPECT_EQ(words(target, kHome, "LCPR"), (std::vector<std::uint32_t>{kGoneRef, kWorld, 0x00020001u}));
  EXPECT_EQ(words(target, kAway, "ACPR"), (std::vector<std::uint32_t>{kLinkedRef, kWorld, 0u}));
}
// Detects: a rebuild running on an empty load order or writing into a plugin that is not the last one loaded.
TEST(LocationRefs, RefusesAnEmptyLoadOrderAndATargetThatIsNotLast) {
  auto target = loaded().second;
  const auto empty = fo4::env::Environment::from_plugins({});
  EXPECT_THROW(fo4::patch::rebuild_location_refs(empty, target), fo4::patch::LocationRefsError);
  auto [master, mod] = loaded();
  std::vector<fo4::Plugin> order;
  order.push_back(std::move(master));
  order.push_back(std::move(mod));
  const auto env = fo4::env::Environment::from_plugins(std::move(order));
  auto other = fo4::read_plugin(master_plugin(), "Other.esp");
  EXPECT_THROW(fo4::patch::rebuild_location_refs(env, other), fo4::patch::LocationRefsError);
}
}  // namespace sec_test_location_refs
namespace sec_test_conflict_graph {
namespace {
void write_tes4(fo4::test::ByteWriter& out, std::string_view master) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (!master.empty()) {
    std::vector<std::byte> master_name;
    master_name.reserve(master.size() + 1);
    for (const char ch : master) {
      master_name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    master_name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", master_name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
void write_name_link(fo4::test::ByteWriter& out, std::uint32_t link_id) {
  fo4::test::ByteWriter link;
  link.u32(link_id);
  fo4::test::write_subrecord(out, "NAME", link.bytes);
}
std::vector<std::byte> make_plugin(
    std::string_view master,
    std::string_view signature,
    std::uint32_t form_id,
    std::optional<std::uint32_t> name_link = std::nullopt,
    std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  write_tes4(out, master);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, flags, form_id);
  if (name_link.has_value()) {
    write_name_link(out, *name_link);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
struct LinkRecord {
  std::uint32_t form_id;
  std::vector<std::uint32_t> links;
};
std::vector<std::byte> make_link_plugin(std::string_view master, const std::vector<LinkRecord>& records) {
  fo4::test::ByteWriter out;
  write_tes4(out, master);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  for (const auto& entry : records) {
    const auto record = fo4::test::begin_record(out, "MISC", 0, entry.form_id);
    for (const auto link : entry.links) {
      write_name_link(out, link);
    }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return out.bytes;
}
using Row = std::tuple<std::string, std::string, std::size_t>;
template <class Hits, class Other>
std::vector<Row> rows_of(const Hits& hits, Other other_of) {
  std::vector<Row> rows;
  for (const auto& hit : hits) {
    EXPECT_EQ(hit.subrecord.to_string(), "NAME");
    EXPECT_EQ(hit.offset, 0u);
    rows.emplace_back(other_of(hit).to_string(), std::string(hit.plugin.filename()), hit.load_order);
  }
  return rows;
}
std::vector<Row> inbound_rows(const fo4::ConflictGraph& graph, std::string_view key) {
  return rows_of(graph.referenced_by(fo4::FormKey::parse(key)), [](const auto& hit) { return hit.source; });
}
std::vector<Row> outbound_rows(const fo4::ConflictGraph& graph, std::string_view key) {
  return rows_of(graph.references_from(fo4::FormKey::parse(key)), [](const auto& hit) { return hit.target; });
}
struct ThreePlugins {
  fo4::Plugin base = fo4::read_plugin(make_plugin({}, "WEAP", 0x00000800), "Base.esp");
  fo4::Plugin zeta = fo4::read_plugin(
      make_link_plugin("Base.esp", {{0x01000801, {0x00000800, 0x01000802, 0x00000800}}, {0x01000802, {0x00000800}}}),
      "Zeta.esp");
  fo4::Plugin mid = fo4::read_plugin(
      make_link_plugin("Base.esp", {{0x01000801, {0x00000800, 0x00000000, 0x00000801}}}), "Mid.esp");
  fo4::Plugin alpha = fo4::read_plugin(make_link_plugin("Base.esp", {{0x01000801, {0x00000800}}}), "Alpha.esp");
  std::array<const fo4::Plugin*, 6> load_order{&base, nullptr, &zeta, nullptr, &mid, &alpha};
};
const std::vector<Row> k_base_inbound{
    {"000801:Zeta.esp", "Zeta.esp", 2},
    {"000801:Zeta.esp", "Zeta.esp", 2},
    {"000802:Zeta.esp", "Zeta.esp", 2},
    {"000801:Mid.esp", "Mid.esp", 4},
    {"000801:Alpha.esp", "Alpha.esp", 5},
};
const std::vector<Row> k_zeta_outbound{
    {"000800:Base.esp", "Zeta.esp", 2},
    {"000802:Zeta.esp", "Zeta.esp", 2},
    {"000800:Base.esp", "Zeta.esp", 2},
};
}  // namespace
TEST(ConflictGraph, TracksOverrideWinnerByLoadOrder) {
  const auto base = fo4::read_plugin(
      make_plugin({}, "WEAP", 0x00000800),
      "Base.esp");
  const auto override_plugin = fo4::read_plugin(
      make_plugin("Base.esp", "WEAP", 0x00000800),
      "Override.esp");
  const auto ref_plugin = fo4::read_plugin(
      make_plugin("Base.esp", "MISC", 0x01000801, 0x00000800),
      "Reference.esp");
  const std::array<const fo4::Plugin*, 3> load_order{
      &base,
      &override_plugin,
      &ref_plugin,
  };
  const auto graph = fo4::ConflictGraph::build(load_order);
  const auto key = fo4::FormKey::parse("000800:Base.esp");
  const auto& versions = graph.versions(key);
  ASSERT_EQ(versions.size(), 2u);
  EXPECT_EQ(versions[0].plugin.filename(), "Base.esp");
  EXPECT_EQ(versions[1].plugin.filename(), "Override.esp");
  const auto* winner = graph.winner(key);
  ASSERT_NE(winner, nullptr);
  EXPECT_EQ(winner->plugin.filename(), "Override.esp");
  const auto conflicts = graph.conflicts();
  EXPECT_NE(std::find(conflicts.begin(), conflicts.end(), key), conflicts.end());
}
TEST(ConflictGraph, TracksInboundAndOutboundFormLinks) {
  const auto base = fo4::read_plugin(
      make_plugin({}, "WEAP", 0x00000800),
      "Base.esp");
  const auto ref_plugin = fo4::read_plugin(
      make_plugin("Base.esp", "MISC", 0x01000801, 0x00000800),
      "Reference.esp");
  const std::array<const fo4::Plugin*, 2> load_order{
      &base,
      &ref_plugin,
  };
  const auto graph = fo4::ConflictGraph::build(load_order);
  const auto target = fo4::FormKey::parse("000800:Base.esp");
  const auto source = fo4::FormKey::parse("000801:Reference.esp");
  const auto& inbound = graph.referenced_by(target);
  ASSERT_EQ(inbound.size(), 1u);
  EXPECT_EQ(inbound[0].source, source);
  EXPECT_EQ(inbound[0].plugin.filename(), "Reference.esp");
  EXPECT_EQ(inbound[0].subrecord.to_string(), "NAME");
  const auto& outbound = graph.references_from(source);
  ASSERT_EQ(outbound.size(), 1u);
  EXPECT_EQ(outbound[0].target, target);
  EXPECT_EQ(outbound[0].plugin.filename(), "Reference.esp");
  EXPECT_EQ(outbound[0].subrecord.to_string(), "NAME");
}
TEST(ConflictGraph, ReferenceScanLeavesUntouchedRecordsUnmaterialized) {
  const auto base = fo4::read_plugin(
      make_plugin({}, "WEAP", 0x00000800),
      "Base.esp");
  const auto ref_plugin = fo4::read_plugin(
      make_plugin("Base.esp", "MISC", 0x01000801, 0x00000800),
      "Reference.esp");
  const std::array<const fo4::Plugin*, 2> load_order{
      &base,
      &ref_plugin,
  };
  const auto graph = fo4::ConflictGraph::build(load_order);
  const auto target = fo4::FormKey::parse("000800:Base.esp");
  const auto* ref_record = fo4::find_record(ref_plugin, fo4::RawFormId{0x01000801});
  ASSERT_NE(ref_record, nullptr);
  ASSERT_FALSE(ref_record->subrecords.materialized());
  ASSERT_EQ(graph.referenced_by(target).size(), 1u);
  EXPECT_FALSE(ref_record->subrecords.materialized());
}
TEST(ConflictGraph, ReferenceIndexRebuildsWithoutDuplicatesAfterRelease) {
  const auto base = fo4::read_plugin(
      make_plugin({}, "WEAP", 0x00000800),
      "Base.esp");
  const auto ref_plugin = fo4::read_plugin(
      make_plugin("Base.esp", "MISC", 0x01000801, 0x00000800),
      "Reference.esp");
  const std::array<const fo4::Plugin*, 2> load_order{
      &base,
      &ref_plugin,
  };
  const auto graph = fo4::ConflictGraph::build(load_order);
  const auto target = fo4::FormKey::parse("000800:Base.esp");
  const auto built_size = graph.referenced_by(target).size();
  EXPECT_EQ(built_size, 1u);
  EXPECT_TRUE(graph.references_built());
  graph.release_references();
  EXPECT_FALSE(graph.references_built());
  EXPECT_EQ(graph.referenced_by(target).size(), built_size);
  EXPECT_TRUE(graph.references_built());
}
TEST(ConflictGraph, PartialFormOverridesKeepHistoryButDoNotWin) {
  constexpr std::uint32_t partial = 0x4000;
  const auto base = fo4::read_plugin(make_plugin({}, "QUST", 0x800), "Base.esp");
  const auto full = fo4::read_plugin(make_plugin("Base.esp", "QUST", 0x800), "Full.esp");
  const auto part = fo4::read_plugin(make_plugin("Base.esp", "QUST", 0x800, std::nullopt, partial), "Partial.esp");
  const auto key = fo4::FormKey::parse("000800:Base.esp");
  const std::array<const fo4::Plugin*, 3> order{&base, &full, &part};
  const auto graph = fo4::ConflictGraph::build(order);
  ASSERT_EQ(graph.versions(key).size(), 3u);
  EXPECT_EQ(graph.versions(key)[2].plugin.filename(), "Partial.esp");
  ASSERT_NE(graph.winner(key), nullptr);
  EXPECT_EQ(graph.winner(key)->plugin.filename(), "Full.esp");
  const auto conflicts = graph.conflicts();
  EXPECT_NE(std::find(conflicts.begin(), conflicts.end(), key), conflicts.end());
  const std::array<const fo4::Plugin*, 2> only_partial{&base, &part};
  EXPECT_EQ(fo4::ConflictGraph::build(only_partial).winner(key)->plugin.filename(), "Base.esp");
  const auto weap = fo4::read_plugin(make_plugin({}, "WEAP", 0x800), "Base.esp");
  const auto flagged = fo4::read_plugin(make_plugin("Base.esp", "WEAP", 0x800, std::nullopt, partial), "Partial.esp");
  const std::array<const fo4::Plugin*, 2> weapons{&weap, &flagged};
  EXPECT_EQ(fo4::ConflictGraph::build(weapons).winner(key)->plugin.filename(), "Partial.esp");
}
TEST(ConflictGraph, ReferenceHitsKeepLoadOrderThenEmissionOrder) {
  const ThreePlugins plugins;
  const auto graph = fo4::ConflictGraph::build(plugins.load_order);
  EXPECT_EQ(inbound_rows(graph, "000800:Base.esp"), k_base_inbound);
  EXPECT_EQ(inbound_rows(graph, "000802:Zeta.esp"), (std::vector<Row>{{"000801:Zeta.esp", "Zeta.esp", 2}}));
  EXPECT_EQ(inbound_rows(graph, "000801:Base.esp"), (std::vector<Row>{{"000801:Mid.esp", "Mid.esp", 4}}));
  EXPECT_EQ(outbound_rows(graph, "000801:Zeta.esp"), k_zeta_outbound);
  EXPECT_EQ(outbound_rows(graph, "000801:Mid.esp"),
            (std::vector<Row>{{"000800:Base.esp", "Mid.esp", 4}, {"000801:Base.esp", "Mid.esp", 4}}));
}
TEST(ConflictGraph, ReferenceHitFieldsMatchIndependentExpectation) {
  const ThreePlugins plugins;
  const auto graph = fo4::ConflictGraph::build(plugins.load_order);
  const auto inbound = graph.referenced_by(fo4::FormKey::parse("000800:Base.esp"));
  ASSERT_EQ(inbound.size(), 5u);
  EXPECT_EQ(inbound[3].source, fo4::FormKey::parse("000801:Mid.esp"));
  EXPECT_EQ(inbound[3].plugin, fo4::PluginKey::from_filename("Mid.esp"));
  EXPECT_EQ(inbound[3].subrecord, fo4::sig_name);
  EXPECT_EQ(inbound[3].offset, 0u);
  EXPECT_EQ(inbound[3].load_order, 4u);
  EXPECT_EQ(inbound[4].load_order, 5u);
  const auto outbound = graph.references_from(fo4::FormKey::parse("000801:Zeta.esp"));
  ASSERT_EQ(outbound.size(), 3u);
  EXPECT_EQ(outbound[1].target, fo4::FormKey::parse("000802:Zeta.esp"));
  EXPECT_EQ(outbound[1].plugin, fo4::PluginKey::from_filename("Zeta.esp"));
  EXPECT_EQ(outbound[1].subrecord, fo4::sig_name);
  EXPECT_EQ(outbound[1].offset, 0u);
  EXPECT_EQ(outbound[1].load_order, 2u);
}
TEST(ConflictGraph, ReferenceIndexSkipsLinksWithoutIdentity) {
  const auto base = fo4::read_plugin(make_plugin({}, "WEAP", 0x00000800), "Base.esp");
  const auto nulled = fo4::read_plugin(make_plugin("Base.esp", "MISC", 0x01000801, 0x00000000), "Null.esp");
  const std::array<const fo4::Plugin*, 2> load_order{&base, &nulled};
  const auto graph = fo4::ConflictGraph::build(load_order);
  EXPECT_TRUE(graph.referenced_by(fo4::FormKey{}).empty());
  EXPECT_TRUE(graph.references_from(fo4::FormKey::parse("000801:Null.esp")).empty());
  EXPECT_TRUE(graph.referenced_by(fo4::FormKey::parse("000800:Base.esp")).empty());
}
TEST(ConflictGraph, ReleasedReferenceIndexRebuildsIdenticalHits) {
  const ThreePlugins plugins;
  const auto graph = fo4::ConflictGraph::build(plugins.load_order);
  const auto inbound = inbound_rows(graph, "000800:Base.esp");
  const auto outbound = outbound_rows(graph, "000801:Zeta.esp");
  ASSERT_EQ(inbound, k_base_inbound);
  ASSERT_EQ(outbound, k_zeta_outbound);
  graph.release_references();
  EXPECT_FALSE(graph.references_built());
  graph.release_references();
  EXPECT_FALSE(graph.references_built());
  EXPECT_EQ(outbound_rows(graph, "000801:Zeta.esp"), outbound);
  EXPECT_TRUE(graph.references_built());
  EXPECT_EQ(inbound_rows(graph, "000800:Base.esp"), inbound);
}
TEST(ConflictGraph, UnreferencedKeyHasNoHitsInEitherDirection) {
  const ThreePlugins plugins;
  const auto graph = fo4::ConflictGraph::build(plugins.load_order);
  EXPECT_TRUE(graph.referenced_by(fo4::FormKey::parse("000801:Alpha.esp")).empty());
  EXPECT_TRUE(graph.references_from(fo4::FormKey::parse("000800:Base.esp")).empty());
  EXPECT_TRUE(graph.referenced_by(fo4::FormKey::parse("000FFF:Absent.esp")).empty());
  EXPECT_TRUE(graph.references_from(fo4::FormKey::parse("000FFF:Absent.esp")).empty());
  EXPECT_FALSE(graph.has_references(fo4::FormKey::parse("000801:Alpha.esp")));
  EXPECT_FALSE(graph.has_references(fo4::FormKey::parse("000FFF:Absent.esp")));
  EXPECT_TRUE(graph.has_references(fo4::FormKey::parse("000800:Base.esp")));
}
TEST(ConflictGraph, ConcurrentFirstReferenceQueryBuildsOnce) {
  const ThreePlugins plugins;
  const auto graph = fo4::ConflictGraph::build(plugins.load_order);
  ASSERT_FALSE(graph.references_built());
  constexpr std::size_t thread_count = 4;
  std::array<std::vector<Row>, thread_count> inbound;
  std::array<std::vector<Row>, thread_count> outbound;
  std::atomic<bool> go{false};
  std::vector<std::thread> threads;
  for (std::size_t i = 0; i < thread_count; ++i) {
    threads.emplace_back([&, i] {
      while (!go.load()) std::this_thread::yield();
      inbound[i] = inbound_rows(graph, "000800:Base.esp");
      outbound[i] = outbound_rows(graph, "000801:Zeta.esp");
    });
  }
  go.store(true);
  for (auto& thread : threads) thread.join();
  EXPECT_TRUE(graph.references_built());
  for (std::size_t i = 0; i < thread_count; ++i) {
    EXPECT_EQ(inbound[i], k_base_inbound);
    EXPECT_EQ(outbound[i], k_zeta_outbound);
  }
}
}  // namespace sec_test_conflict_graph
