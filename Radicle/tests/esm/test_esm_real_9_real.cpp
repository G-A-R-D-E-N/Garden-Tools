#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/gameplay_rules.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/spawn_rules.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "official_masters.hpp"
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <variant>

namespace sec_test_npc_visual_real {
namespace {
std::optional<fo4::env::Environment> load_fallout4() {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  const auto master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) return std::nullopt;
  const std::vector<std::filesystem::path> paths{master};
  return fo4::env::Environment::load(paths);
}
fo4::FormKey vanilla(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{local}};
}
fo4::forms::NpcVisual decode(const fo4::env::Environment& env, std::uint32_t local, std::uint16_t level = 1, std::uint64_t seed = 0) {
  const auto* ref = env.winner(vanilla(local));
  EXPECT_NE(ref, nullptr);
  return fo4::forms::decode_npc_visual(env, *ref, fo4::forms::NpcVisualOptions{level, seed});
}
}  // namespace
TEST(NpcVisualReal, CaitIsAFemaleHumanWithAFaceGenHeadAndTheHumanSkeleton) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto visual = decode(*env, 0x79249);
  EXPECT_TRUE(visual.female);
  EXPECT_EQ(visual.race_editor_id, std::optional<std::string>("HumanRace"));
  EXPECT_EQ(visual.skeleton_hkx_entry, std::optional<std::string>("meshes/actors/character/characterassets/skeleton.hkx"));
  EXPECT_EQ(visual.idle_clip_entry, std::optional<std::string>("meshes/actors/character/animations/h2h/idle.hkx"));
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().source, fo4::forms::NpcVisualSource::facegen);
  EXPECT_EQ(visual.parts.front().mesh_entry, "meshes/actors/character/facegendata/facegeom/fallout4.esm/00079249.nif");
  EXPECT_TRUE(visual.skin_tint.has_value());
  const auto outfit = std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto& part) {
    return part.source == fo4::forms::NpcVisualSource::outfit && part.mesh_entry == "meshes/clothes/cait/outfitf.nif";
  });
  EXPECT_TRUE(outfit);
}
TEST(NpcVisualReal, TemplatedSuperMutantUsesTheTemplateFaceAndItsOwnSkeleton) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto visual = decode(*env, 0x2483E8);
  EXPECT_EQ(visual.skeleton_hkx_entry, std::optional<std::string>("meshes/actors/supermutant/characterassets/skeleton.hkx"));
  EXPECT_FALSE(visual.idle_clip_entry.has_value());
  ASSERT_FALSE(visual.parts.empty());
  EXPECT_EQ(visual.parts.front().mesh_entry, "meshes/actors/character/facegendata/facegeom/fallout4.esm/0001A00C.nif");
}
TEST(NpcVisualReal, LeveledTemplateGunnersResolveToAPlacedNpc) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::pair<std::uint32_t, bool> gunners[] = {{0xDE969, true}, {0xDE965, true}, {0x3467F, false}, {0x34680, false}};
  for (const auto& [local, face_from_template] : gunners) {
    SCOPED_TRACE(local);
    const auto visual = decode(*env, local, 20, 0x5EED);
    ASSERT_FALSE(visual.parts.empty());
    ASSERT_EQ(visual.parts.front().source, fo4::forms::NpcVisualSource::facegen);
    char own[16] = {};
    std::snprintf(own, sizeof(own), "%08X.nif", static_cast<unsigned>(local));
    EXPECT_EQ(visual.parts.front().mesh_entry.ends_with(own), !face_from_template)
        << "a leveled traits template gives the picked NPC's FaceGen, and a gunner without the traits flag keeps its own";
    for (const auto& stub : visual.stubs) {
      if (stub.starts_with("note:")) continue;
      EXPECT_EQ(stub.find("leveled"), std::string::npos) << stub;
      EXPECT_EQ(stub.find("not found"), std::string::npos) << stub;
    }
  }
}
TEST(NpcVisualReal, WhitechapelCharlieGetsHisObjectTemplateParts) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto visual = decode(*env, 0x22687);
  EXPECT_EQ(visual.race_editor_id, std::optional<std::string>("HandyRace"));
  EXPECT_EQ(visual.skeleton_hkx_entry, std::optional<std::string>("meshes/actors/robot/characterassets/skeleton.hkx"));
  EXPECT_EQ(visual.idle_clip_entry, std::optional<std::string>("meshes/actors/robot/animations/idle.hkx"));
  ASSERT_FALSE(visual.parts.empty()) << "a robot with an OBTS template must not decode to no parts";
  const auto torso = std::any_of(visual.parts.begin(), visual.parts.end(), [](const auto& part) {
    return part.source == fo4::forms::NpcVisualSource::object_template && part.mesh_entry == "meshes/actors/robot/parts/torsohandy.nif";
  });
  EXPECT_TRUE(torso);
  for (const auto& part : visual.parts) {
    EXPECT_TRUE(part.mesh_entry.starts_with("meshes/")) << part.mesh_entry;
    EXPECT_EQ(part.mesh_entry.find('\\'), std::string::npos) << part.mesh_entry;
  }
}
TEST(NpcVisualReal, EveryVanillaObjectTemplateCombinationReads) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto obts = fo4::Signature::from_string("OBTS");
  std::size_t records = 0;
  std::size_t combinations = 0;
  std::size_t unreadable = 0;
  for (const auto* ref : env->winners_of(fo4::Signature::from_string("NPC_"))) {
    const auto carried = static_cast<std::size_t>( std::count_if(ref->record->subrecords.begin(), ref->record->subrecords.end(),
                      [obts](const auto& subrecord) { return subrecord.signature == obts; }));
    if (carried == 0) continue;
    ++records;
    const auto& plugin = env->plugin(ref->plugin);
    const auto word = [&](const char* leaf, std::size_t index) {
      const auto field = fo4::schema::scalar_field_descriptor(std::string("NPC_\\ObjectTemplate") + leaf);
      return field ? fo4::record_scalar_text(plugin, *ref->record, *field, index) : std::nullopt;
    };
    std::size_t include_words = 0;
    for (std::size_t index = 0; index < carried; ++index) {
      ++combinations;
      try {
        const auto includes = word("IncludeCount", index);
        if (!includes || !word("ParentCombinationIndex", index)) { throw std::runtime_error("object template header rows are missing"); }
        include_words += static_cast<std::size_t>(std::stoull(*includes));
        if (index + 1 == carried && fo4::record_field_count(plugin, ref->record->form_key, "NPC_\\ObjectTemplateIncludeMod") !=
                std::optional<std::size_t>{include_words}) { throw std::runtime_error("include rows do not add up to the stored include counts"); }
      } catch (const std::exception& error) {
        ++unreadable;
        ADD_FAILURE() << ref->record->form_key.to_string() << " OBTS " << index << ": " << error.what();
      }
    }
  }
  EXPECT_GE(records, 150u) << "only " << records << " NPC_ records carry an OBTS";
  EXPECT_GE(combinations, records);
  EXPECT_EQ(unreadable, 0u) << unreadable << " of " << combinations << " object templates did not read";
}
TEST(NpcVisualReal, VanillaObjectTemplateVisualsHaveNoObjectTemplateStubs) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto obts = fo4::Signature::from_string("OBTS");
  std::size_t templates = 0;
  std::size_t unreadable = 0;
  for (const auto* ref : env->winners_of(fo4::Signature::from_string("NPC_"))) {
    SCOPED_TRACE(ref->record->form_key.to_string());
    const auto carried = std::any_of(ref->record->subrecords.begin(), ref->record->subrecords.end(), [obts](const auto& subrecord) {
                                       return subrecord.signature == obts;
                                     });
    if (!carried) continue;
    ++templates;
    try {
      const auto visual = fo4::forms::decode_npc_visual(*env, *ref);
      for (const auto& stub : visual.stubs) {
        const auto broken = stub.starts_with("object template ");
        if (broken) ++unreadable;
        EXPECT_FALSE(broken) << stub;
      }
      const auto robot = visual.skeleton_hkx_entry == "meshes/actors/robot/characterassets/skeleton.hkx";
      if (robot) {
        const auto parts = std::count_if(visual.parts.begin(), visual.parts.end(), [](const auto& item) {
                                           return item.source == fo4::forms::NpcVisualSource::object_template;
                                         });
        EXPECT_GT(parts, 0) << "a robot with an OBTS drew no object-template part";
      }
    } catch (const std::exception& error) { ADD_FAILURE() << error.what(); }
  }
  EXPECT_GE(templates, 150u) << "only " << templates << " NPC_ records carry an OBTS";
  EXPECT_EQ(unreadable, 0u) << unreadable << " of " << templates << " templates did not decode";
}
TEST(NpcVisualReal, EveryVanillaNpcDecodesToWellFormedEntries) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto npcs = env->winners_of(fo4::Signature::from_string("NPC_"));
  EXPECT_GT(npcs.size(), 3000u);
  for (const auto* ref : npcs) {
    SCOPED_TRACE(ref->record->form_key.to_string());
    try {
      const auto visual = fo4::forms::decode_npc_visual(*env, *ref);
      std::set<std::string> seen;
      for (const auto& part : visual.parts) {
        EXPECT_TRUE(part.mesh_entry.starts_with("meshes/")) << part.mesh_entry;
        EXPECT_EQ(part.mesh_entry.find('\\'), std::string::npos) << part.mesh_entry;
        EXPECT_TRUE(seen.insert(part.mesh_entry).second) << part.mesh_entry;
        if (part.source == fo4::forms::NpcVisualSource::facegen) {
          EXPECT_EQ(part.biped_slots, 0u);
        } else if (!visual.parts.empty() && visual.parts.front().source == fo4::forms::NpcVisualSource::facegen) {
          EXPECT_EQ(part.biped_slots & 0x7u, 0u) << part.mesh_entry;
        }
      }
      const auto human_idle_skeleton = visual.skeleton_hkx_entry == "meshes/actors/character/characterassets/skeleton.hkx";
      const auto robot_idle_skeleton = visual.skeleton_hkx_entry == "meshes/actors/robot/characterassets/skeleton.hkx";
      EXPECT_EQ(visual.idle_clip_entry.has_value(), human_idle_skeleton || robot_idle_skeleton);
    } catch (const std::exception& error) { ADD_FAILURE() << ref->record->form_key.to_string() << ": " << error.what(); }
  }
}
// Constraint: lists are found by scanning the winners, so no vanilla form ID is hard-coded.
TEST(NpcVisualReal, VanillaLeveledNpcListsResolveDeterministicallyToNpcs) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto lists = env->winners_of(fo4::Signature::from_string("LVLN"));
  ASSERT_FALSE(lists.empty());
  for (const auto* ref : lists) {
    SCOPED_TRACE(ref->record->form_key.to_string());
    for (const std::uint16_t level : {std::uint16_t{1}, std::uint16_t{50}}) {
      for (std::uint64_t seed = 0; seed < 8; ++seed) {
        const auto first = fo4::forms::pick_leveled(*env, ref->record->form_key, level, seed);
        const auto again = fo4::forms::pick_leveled(*env, ref->record->form_key, level, seed);
        EXPECT_EQ(first.entries, again.entries);
        EXPECT_EQ(first.reason, again.reason);
        for (const auto& entry : first.entries) { EXPECT_EQ(fo4::forms::spawn_base_kind_of(*env, entry), fo4::forms::SpawnBaseKind::npc) << entry.to_string(); }
      }
    }
  }
}
// Constraint: vanilla places no LVLN base directly, so the placed-actor path is pinned on NPC_ bases.
TEST(NpcVisualReal, VanillaPlacedActorBaseResolvesToItself) {
  const auto env = load_fallout4();
  if (!env) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  std::size_t resolved = 0;
  for (const auto* ref : env->winners_of(fo4::Signature::from_string("ACHR"))) {
    if (resolved >= 5) break;
    const auto spawn = fo4::forms::decode_placed_actor_spawn(*env, *ref, 20, 0);
    if (spawn.base_kind != fo4::forms::SpawnBaseKind::npc) continue;
    SCOPED_TRACE(ref->record->form_key.to_string());
    EXPECT_EQ(spawn.resolved_base, spawn.base);
    ++resolved;
  }
  EXPECT_GE(resolved, 1u);
}
}  // namespace sec_test_npc_visual_real

namespace sec_test_exterior_cell_grid_real {
namespace {
constexpr auto k_cell = fo4::Signature::from_string("CELL");
constexpr auto k_wrld = fo4::Signature::from_string("WRLD");
constexpr auto k_xclc = fo4::Signature::from_string("XCLC");
constexpr auto k_xcri = fo4::Signature::from_string("XCRI");
constexpr auto k_data = fo4::Signature::from_string("DATA");
constexpr auto k_name = fo4::Signature::from_string("NAME");
constexpr auto k_xscl = fo4::Signature::from_string("XSCL");
struct GridCounts {
  std::size_t checked{0};
  std::size_t negative{0};
};
std::optional<std::pair<std::int32_t, std::int32_t>> cell_grid(const fo4::Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_xclc || sub.data.size() < 8) continue;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::memcpy(&x, sub.data.data(), 4);
    std::memcpy(&y, sub.data.data() + 4, 4);
    return std::pair{x, y};
  }
  return std::nullopt;
}
void check_group(const fo4::Group& group, std::optional<std::uint32_t> block, std::optional<std::uint32_t> subblock, GridCounts& counts) {
  if (group.header.group_type == fo4::forms::k_exterior_cell_block_group_type) {
    block = group.header.label_as_u32();
  } else if (group.header.group_type == fo4::forms::k_exterior_cell_subblock_group_type) { subblock = group.header.label_as_u32(); }
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<fo4::Group>(&child)) {
      check_group(*nested, block, subblock, counts);
      continue;
    }
    const auto& record = std::get<fo4::Record>(child);
    if (record.header.signature != k_cell || !block || !subblock) continue;
    const auto grid = cell_grid(record);
    if (!grid) continue;
    const auto [x, y] = *grid;
    const auto layout = fo4::forms::exterior_cell_grid_layout(x, y);
    EXPECT_EQ(fo4::forms::exterior_grid_group_label_u32(layout.block_x, layout.block_y), *block) << "block label mismatch at cell " << x << "," << y;
    EXPECT_EQ(fo4::forms::exterior_grid_group_label_u32(layout.subblock_x, layout.subblock_y), *subblock)
        << "sub-block label mismatch at cell " << x << "," << y;
    ++counts.checked;
    if (x < 0 || y < 0) ++counts.negative;
  }
}
struct CellPick {
  fo4::FormKey key;
  std::string editor_id;
};
struct CellSample {
  fo4::env::Environment env;
  CellPick interior;
  CellPick exterior;
};
std::optional<CellPick> pick_named_cell(const fo4::env::Environment& env, const std::vector<const fo4::env::RecordRef*>& candidates) {
  std::vector<std::pair<std::size_t, fo4::FormKey>> ranked;
  ranked.reserve(candidates.size());
  for (const auto* ref : candidates) { ranked.emplace_back(env.cell_children(ref->record->form_key).size(), ref->record->form_key); }
  std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  for (const auto& entry : ranked) {
    const auto& key = entry.second;
    const auto summary = fo4::env::describe_cell(env, key);
    if (!summary || summary->editor_id.empty()) continue;
    if (fo4::env::resolve_cell_id(env, summary->editor_id) != key) continue;
    return CellPick{key, summary->editor_id};
  }
  return std::nullopt;
}
std::optional<CellSample> load_cell_sample(const std::filesystem::path& master) {
  const std::vector<std::filesystem::path> paths{master};
  auto env = fo4::env::Environment::load(paths);
  const auto* world = env.find_by_editor_id("Commonwealth", k_wrld);
  if (world == nullptr) return std::nullopt;
  auto interior = pick_named_cell(env, env.interior_cells());
  auto exterior = pick_named_cell(env, env.worldspace_cells(world->record->form_key));
  if (!interior || !exterior) return std::nullopt;
  return CellSample{std::move(env), std::move(*interior), std::move(*exterior)};
}
const CellSample* cell_sample(const std::filesystem::path& master) {
  static const std::optional<CellSample> sample = load_cell_sample(master);
  return sample ? &*sample : nullptr;
}
std::array<float, 6> raw_pose(const fo4::Record& record) {
  std::array<float, 6> pose{};
  const auto* data = find_subrecord(record, k_data);
  if (data != nullptr && data->data.size() == pose.size() * sizeof(float)) { std::memcpy(pose.data(), data->data.data(), data->data.size()); }
  return pose;
}
float raw_scale(const fo4::Record& record) {
  float value = 1.0f;
  const auto* scale = find_subrecord(record, k_xscl);
  if (scale != nullptr && scale->data.size() == sizeof(float)) { std::memcpy(&value, scale->data.data(), sizeof(float)); }
  return value;
}
std::optional<fo4::FormKey> raw_base(const fo4::Record& record, const fo4::PluginKey& master) {
  const auto* name = find_subrecord(record, k_name);
  if (name == nullptr || name->data.size() != sizeof(std::uint32_t)) return std::nullopt;
  std::uint32_t raw = 0;
  std::memcpy(&raw, name->data.data(), sizeof(raw));
  if (raw == 0 || (raw >> 24) != 0) return std::nullopt;
  return fo4::FormKey{master, fo4::LocalFormId{raw & 0x00FFFFFFu}};
}
}  // namespace
TEST(ExteriorCellGridRealData, ReproducesShippedWorldspaceLabels) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  GridCounts counts;
  int files = 0;
  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    auto plugin = fo4::read_plugin_file(path);
    for (const auto& group : plugin.groups) {
      if (group.header.group_type != static_cast<std::int32_t>(fo4::GroupType::top) || group.header.top_label() != k_wrld) { continue; }
      check_group(group, std::nullopt, std::nullopt, counts);
    }
    ++files;
  }
  if (files == 0) { GTEST_SKIP() << "no official masters found under " << dir; }
  EXPECT_GT(counts.checked, 10000u);
  EXPECT_GT(counts.negative, 1000u);
}
namespace {
std::uint32_t xcri_u32(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
std::optional<fo4::schema::SegmentSpan> xcri_span(std::span<const std::byte> payload, std::size_t count_word, std::size_t index, std::size_t stride) {
  fo4::schema::FieldAddress address{};
  address.stride = stride;
  address.segment = fo4::schema::SegmentAddress{count_word, index, 2};
  return fo4::schema::header_segment(payload, k_cell, k_xcri, address);
}
struct XcriCounts {
  std::size_t payloads{0};
  std::size_t meshes{0};
  std::size_t references{0};
};
void check_xcri(const fo4::Record& record, XcriCounts& counts) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_xcri) continue;
    ASSERT_GE(sub.data.size(), 8u);
    const auto meshes = static_cast<std::size_t>(xcri_u32(sub.data, 0));
    const auto words = static_cast<std::size_t>(xcri_u32(sub.data, 4));
    EXPECT_EQ(words % 2, 0u) << "reference words must pair up";
    EXPECT_EQ(sub.data.size(), 8 + 4 * meshes + 4 * words);
    const auto mesh_span = xcri_span(sub.data, 0, 0, 4);
    ASSERT_TRUE(mesh_span.has_value()) << "mesh ids must split off the header";
    EXPECT_EQ(mesh_span->base, 8u);
    EXPECT_EQ(mesh_span->count, meshes);
    const auto pair_span = xcri_span(sub.data, 1, 1, 8);
    ASSERT_TRUE(pair_span.has_value()) << "pairs must start after the mesh ids";
    EXPECT_EQ(pair_span->base, 8 + 4 * meshes);
    EXPECT_EQ(pair_span->count, words / 2);
    ++counts.payloads;
    counts.meshes += meshes;
    counts.references += words / 2;
  }
}
void walk_cells(const fo4::Group& group, XcriCounts& counts) {
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<fo4::Group>(&child)) {
      walk_cells(*nested, counts);
      continue;
    }
    const auto& record = std::get<fo4::Record>(child);
    if (record.header.signature == k_cell) check_xcri(record, counts);
  }
}
}  // namespace
TEST(CellCombinedReferenceRealData, EveryShippedXcriSplitsIntoMeshIdsAndPairs) {
  const char* dir = std::getenv("FO4_DATA_DIR");
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  XcriCounts counts;
  int files = 0;
  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    auto plugin = fo4::read_plugin_file(path);
    for (const auto& group : plugin.groups) walk_cells(group, counts);
    ++files;
  }
  if (files == 0) { GTEST_SKIP() << "no official masters found under " << dir; }
  // Constraint: the measured totals go into the test report XML, and a walk that finds nothing must not pass (the notes measured 4,599 payloads).
  RecordProperty("xcri_payloads", std::to_string(counts.payloads));
  RecordProperty("xcri_meshes", std::to_string(counts.meshes));
  RecordProperty("xcri_references", std::to_string(counts.references));
  EXPECT_GT(counts.payloads, 4000u);
  EXPECT_GT(counts.meshes, 0u);
  EXPECT_GT(counts.references, 0u);
}
// Invariant: list_cell_references must keep every reference with its base, pose and scale.
TEST(CellViewReal, ListCellReferencesMatchesRawGroupWalkOnVanillaCells) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  record_game_build(detect_game_build(dir));
  const auto* sample = cell_sample(master);
  ASSERT_NE(sample, nullptr) << "Commonwealth with a named interior and exterior cell is missing from Fallout4.esm";
  const auto master_key = fo4::PluginKey::from_filename("Fallout4.esm");
  for (const auto* pick : {&sample->interior, &sample->exterior}) {
    SCOPED_TRACE(pick->editor_id);
    const auto listing = fo4::env::list_cell_references(sample->env, pick->key);
    const auto* cell_ref = sample->env.winner(pick->key);
    ASSERT_NE(cell_ref, nullptr);
    const auto raw = fo4::forms::placed_references_for_cell(sample->env.plugin(cell_ref->plugin), pick->key);
    std::map<fo4::FormKey, const fo4::forms::PlacedReferenceView*> raw_by_key;
    std::size_t live = 0;
    for (const auto& view : raw) {
      if (view.deleted) continue;
      ++live;
      raw_by_key.emplace(view.record->form_key, &view);
    }
    ASSERT_GT(live, 0u);
    ASSERT_EQ(raw_by_key.size(), live);
    ASSERT_EQ(listing.references.size(), live);
    for (const auto& ref : listing.references) {
      SCOPED_TRACE(ref.key.to_string());
      const auto found = raw_by_key.find(ref.key);
      ASSERT_NE(found, raw_by_key.end());
      const auto& view = *found->second;
      const auto& record = *view.record;
      EXPECT_EQ(ref.persistent, view.persistent);
      EXPECT_EQ(ref.base, raw_base(record, master_key));
      EXPECT_EQ(ref.scale, raw_scale(record));
      EXPECT_EQ((std::array<float, 6>{ref.transform.x, ref.transform.y, ref.transform.z, ref.transform.rx, ref.transform.ry, ref.transform.rz}),
                raw_pose(record));
    }
  }
}
// Invariant: a cell read must stay under 2000 ms per cell.
TEST(CellViewReal, ListCellReferencesStaysWithinCeilingOnVanillaCells) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  const std::filesystem::path master = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;
  record_game_build(detect_game_build(dir));
  const auto* sample = cell_sample(master);
  ASSERT_NE(sample, nullptr) << "Commonwealth with a named interior and exterior cell is missing from Fallout4.esm";
  constexpr double k_ceiling_ms = 2000.0;
  for (const auto* pick : {&sample->interior, &sample->exterior}) {
    const auto start = std::chrono::steady_clock::now();
    const auto listing = fo4::env::list_cell_references(sample->env, pick->key);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "CELL_PERF cell=" << pick->editor_id << " refs=" << listing.references.size() << " ms="
              << std::fixed << std::setprecision(3) << ms << std::defaultfloat << "\n";
    EXPECT_GT(listing.references.size(), 0u) << pick->editor_id;
    EXPECT_LT(ms, k_ceiling_ms) << pick->editor_id;
  }
}
}  // namespace sec_test_exterior_cell_grid_real

namespace sec_test_condition_scopes_real {
namespace {
using fo4::Signature;
using fo4::schema::ConditionScopeDescriptor;
using fo4::schema::ScopedConditionStatus;
struct Span {
  std::size_t begin{0};
  std::size_t end{0};
};
struct Tally {
  std::size_t packs{0};
  std::size_t quests{0};
  std::size_t branches{0};
  std::size_t targets{0};
  std::size_t conditions{0};
  std::size_t read_failures{0};
  std::size_t citc_mismatches{0};
  std::size_t writeback_changes{0};
  std::size_t coverage_offenders{0};
  std::size_t sampled{0};
  std::string samples;
  void sample(const fo4::FormKey& key, std::size_t subrecord, const std::string& what) {
    if (sampled++ >= 8) return;
    samples += "  " + key.to_string() + " subrecord " + std::to_string(subrecord) + ": " + what + "\n";
  }
};
bool is_one_of(Signature signature, std::initializer_list<std::string_view> names) {
  return std::any_of(names.begin(), names.end(), [&](std::string_view name) {
    return signature == Signature::from_string(name);
  });
}
bool is_branch_member(Signature signature) {
  return is_one_of(signature, {"CITC", "CTDA", "CIS1", "CIS2", "PRCB", "PNAM", "FNAM", "PKC2", "PFO2", "PFOR"});
}
bool is_target_member(Signature signature) {
  return is_one_of(signature, {"CITC", "CTDA", "CIS1", "CIS2"});
}
std::size_t first_index(const fo4::Record& record, std::string_view name) {
  const auto signature = Signature::from_string(name);
  const auto& subs = record.subrecords;
  for (std::size_t i = 0; i < subs.size(); ++i) { if (subs[i].signature == signature) return i; }
  return subs.size();
}
std::vector<Span> scope_spans(const fo4::Record& record, bool pack) {
  const auto& subs = record.subrecords;
  const auto start = Signature::from_string(pack ? "ANAM" : "QSTA");
  const auto citc = Signature::from_string("CITC");
  const auto member = pack ? is_branch_member : is_target_member;
  std::vector<Span> spans;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    if (subs[i].signature != start) continue;
    if (pack && (i + 1 >= subs.size() || subs[i + 1].signature != citc)) continue;
    std::size_t end = i + 1;
    while (end < subs.size() && member(subs[end].signature)) ++end;
    spans.push_back(Span{i, end});
  }
  return spans;
}
std::size_t count_ctda(const std::vector<fo4::Subrecord>& subs, Span span) {
  const auto ctda = Signature::from_string("CTDA");
  std::size_t count = 0;
  for (std::size_t i = span.begin; i < span.end; ++i) { if (subs[i].signature == ctda) ++count; }
  return count;
}
bool same_subrecords(const std::vector<fo4::Subrecord>& a, const std::vector<fo4::Subrecord>& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i].signature != b[i].signature || a[i].extended_size != b[i].extended_size || a[i].data != b[i].data) { return false; }
  }
  return true;
}
fo4::Plugin single_record_plugin(const fo4::Record& record) {
  fo4::Plugin plugin;
  plugin.groups.emplace_back();
  plugin.groups.back().children.emplace_back(record);
  return plugin;
}
void check_record(const fo4::Record& record, const ConditionScopeDescriptor& descriptor, bool pack, Tally& tally) {
  const auto& key = record.form_key;
  const auto& subs = record.subrecords;
  const auto spans = scope_spans(record, pack);
  const std::size_t tree_start = spans.empty() ? subs.size() : spans.front().begin;
  const std::size_t objectives_begin = first_index(record, "QOBJ");
  const std::size_t objectives_end = first_index(record, "ANAM");
  if (pack) {
    ++tally.packs;
  } else { ++tally.quests; }
  const auto snapshot = subs;
  const auto ctda = Signature::from_string("CTDA");
  for (std::size_t c = 0; c < subs.size(); ++c) {
    if (subs[c].signature != ctda) continue;
    const auto owners = std::count_if(spans.begin(), spans.end(), [&](const Span& span) {
      return span.begin <= c && c < span.end;
    });
    const bool exempt = pack ? (owners == 0 && c < tree_start) : (c < objectives_begin || c >= objectives_end);
    if (owners == 1 || exempt) continue;
    ++tally.coverage_offenders;
    tally.sample(key, c, "CTDA lies in no single scope");
  }
  std::size_t index = 0;
  for (const auto& span : spans) {
    if (pack) {
      ++tally.branches;
    } else { ++tally.targets; }
    const auto ctdas = count_ctda(subs, span);
    if (span.begin + 1 < span.end && subs[span.begin + 1].signature == Signature::from_string("CITC")) {
      const auto& citc = subs[span.begin + 1].data;
      std::uint32_t declared = 0;
      if (citc.size() == sizeof(declared)) std::memcpy(&declared, citc.data(), sizeof(declared));
      if (citc.size() != sizeof(declared) || declared != ctdas) {
        ++tally.citc_mismatches;
        tally.sample(key, span.begin + 1, "CITC differs from CTDA count " + std::to_string(ctdas));
      }
    }
    const auto read = fo4::schema::read_scoped_conditions(record, descriptor, index);
    if (!read.ok || read.conditions.size() != ctdas) {
      ++tally.read_failures;
      tally.sample(key, span.begin, "scope " + std::to_string(index) + " read status " + std::to_string(static_cast<int>(read.error)) + ", " +
                                        std::to_string(read.conditions.size()) + " of " + std::to_string(ctdas) + " CTDA");
    }
    tally.conditions += read.conditions.size();
    ++index;
  }
  const auto past = fo4::schema::read_scoped_conditions(record, descriptor, spans.size());
  if (past.ok || past.error != ScopedConditionStatus::container_index_out_of_range) {
    ++tally.read_failures;
    tally.sample(key, 0, "index past the last scope was not rejected");
  }
  auto writable = single_record_plugin(record);
  const auto* live = fo4::find_record(writable, key);
  ASSERT_NE(live, nullptr);
  for (std::size_t k = 0; k < spans.size(); ++k) {
    const auto read = fo4::schema::read_scoped_conditions(*live, descriptor, k);
    if (!read.ok) continue;
    const auto status = fo4::schema::set_record_scoped_conditions(writable, key, descriptor, k, read.conditions);
    if (status != ScopedConditionStatus::updated && status != ScopedConditionStatus::unchanged) {
      ++tally.writeback_changes;
      tally.sample(key, spans[k].begin, "write-back of scope " + std::to_string(k) + " returned status " + std::to_string(static_cast<int>(status)));
    }
  }
  const auto* after = fo4::find_record(writable, key);
  ASSERT_NE(after, nullptr);
  if (!same_subrecords(snapshot, after->subrecords)) {
    ++tally.writeback_changes;
    tally.sample(key, 0, "subrecords changed after write-back");
  }
}
class ConditionScopesReal : public testing::TestWithParam<const char*> {};
TEST_P(ConditionScopesReal, BranchAndTargetScopesMatchOfficialLayoutAndWriteBackIsIdentity) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto branch = fo4::schema::scoped_condition_path(Signature::from_string("PACK"), "Branches[0].Conditions");
  const auto target = fo4::schema::scoped_condition_path(Signature::from_string("QUST"), "Targets[0].Conditions");
  ASSERT_TRUE(branch.has_value());
  ASSERT_TRUE(target.has_value());
  std::vector<const fo4::Record*> packs;
  std::vector<const fo4::Record*> quests;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == Signature::from_string("PACK")) packs.push_back(record);
    if (record->header.signature == Signature::from_string("QUST")) quests.push_back(record);
  }
  Tally tally;
  for (const auto* record : packs) check_record(*record, branch->descriptor, true, tally);
  for (const auto* record : quests) check_record(*record, target->descriptor, false, tally);
  std::cout << GetParam() << " PACK=" << tally.packs << " branches=" << tally.branches << " QUST=" << tally.quests << " targets=" << tally.targets
            << " conditions=" << tally.conditions << " read_failures=" << tally.read_failures << " citc_mismatches=" << tally.citc_mismatches
            << " writeback_changes=" << tally.writeback_changes << " coverage_offenders=" << tally.coverage_offenders << '\n';
  RecordProperty("PackCount", tally.packs);
  RecordProperty("BranchCount", tally.branches);
  RecordProperty("QuestCount", tally.quests);
  RecordProperty("TargetCount", tally.targets);
  RecordProperty("ConditionCount", tally.conditions);
  RecordProperty("ReadFailures", tally.read_failures);
  RecordProperty("CitcMismatches", tally.citc_mismatches);
  RecordProperty("WritebackChanges", tally.writeback_changes);
  RecordProperty("CoverageOffenders", tally.coverage_offenders);
  EXPECT_EQ(tally.read_failures, 0u) << tally.samples;
  EXPECT_EQ(tally.citc_mismatches, 0u) << tally.samples;
  EXPECT_EQ(tally.writeback_changes, 0u) << tally.samples;
  EXPECT_EQ(tally.coverage_offenders, 0u) << tally.samples;
  if (std::string_view(GetParam()) == "Fallout4.esm") {
    EXPECT_GT(tally.branches, 0u);
    EXPECT_GT(tally.targets, 0u);
  }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, ConditionScopesReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace
}  // namespace sec_test_condition_scopes_real

namespace sec_test_npc_gameplay_real {
namespace {
using fo4::forms::PlayerBaseStats;
std::optional<std::filesystem::path> master_path() {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  record_game_build(detect_game_build(dir));
  auto path = std::filesystem::path(dir) / "Fallout4.esm";
  if (!std::filesystem::exists(path)) return std::nullopt;
  return path;
}
std::optional<float> raw_subrecord_float(const fo4::env::Environment& env, std::string_view editor_id, fo4::Signature signature, fo4::Signature subrecord) {
  const auto* ref = env.find_by_editor_id(editor_id, signature);
  if (ref == nullptr || ref->record == nullptr) return std::nullopt;
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature != subrecord || sub.data.size() != 4U) continue;
    float value = 0.0F;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    return value;
  }
  return std::nullopt;
}
struct SettingCase {
  const char* editor_id;
  std::optional<float> PlayerBaseStats::* slot;
  float expected;
};
}  // namespace
TEST(PlayerBaseStatsReal, ReadsTheShippedFallout4HealthAndActionPointSettings) {
  const auto path = master_path();
  if (!path) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  const std::filesystem::path paths[] = {*path};
  const auto env = fo4::env::Environment::load(paths);
  const auto stats = fo4::forms::player_base_stats(env);
  const auto gmst = fo4::Signature::from_string("GMST");
  const auto data = fo4::Signature::from_string("DATA");
  const SettingCase cases[] = {
      {"fHealthDataValue1", &PlayerBaseStats::health_data_value, 1.1F}, {"fHealthEnduranceOffset", &PlayerBaseStats::health_endurance_offset, 2.5F},
      {"fPCHealthLevelBonus", &PlayerBaseStats::pc_health_level_bonus, 0.0F}, {"fAVDHealthStartEndMult", &PlayerBaseStats::health_start_end_mult, 5.0F},
      {"fAVDActionPointsBase", &PlayerBaseStats::action_points_setting_base, 60.0F},
      {"fAVDActionPointsMult", &PlayerBaseStats::action_points_setting_mult, 10.0F}, };
  for (const auto& entry : cases) {
    SCOPED_TRACE(entry.editor_id);
    const auto& slot = stats.*(entry.slot);
    ASSERT_TRUE(slot.has_value());
    EXPECT_FLOAT_EQ(*slot, entry.expected);
    const auto raw = raw_subrecord_float(env, entry.editor_id, gmst, data);
    ASSERT_TRUE(raw.has_value());
    EXPECT_EQ(*raw, *slot);
  }
  EXPECT_EQ(stats.settings_found, 6U);
  const auto avif = fo4::Signature::from_string("AVIF");
  const auto nam0 = fo4::Signature::from_string("NAM0");
  ASSERT_TRUE(stats.health_default_value.has_value());
  ASSERT_TRUE(stats.action_points_default_value.has_value());
  EXPECT_FLOAT_EQ(*stats.health_default_value, 0.0F);
  EXPECT_FLOAT_EQ(*stats.action_points_default_value, 0.0F);
  const auto health_raw = raw_subrecord_float(env, "Health", avif, nam0);
  const auto action_points_raw = raw_subrecord_float(env, "ActionPoints", avif, nam0);
  ASSERT_TRUE(health_raw.has_value());
  ASSERT_TRUE(action_points_raw.has_value());
  EXPECT_EQ(*health_raw, *stats.health_default_value);
  EXPECT_EQ(*action_points_raw, *stats.action_points_default_value);
  EXPECT_TRUE(env.find_by_editor_id("fPlayerHealthBase", gmst) == nullptr);
  EXPECT_TRUE(env.find_by_editor_id("fPlayerHealthPerLevelBase", gmst) == nullptr);
  EXPECT_TRUE(env.find_by_editor_id("fPlayerActionPointsBase", gmst) == nullptr);
}
}  // namespace sec_test_npc_gameplay_real
