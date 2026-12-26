#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/environment/environment.hpp"
#include "test_environment_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_environment_world_p2 {
using namespace test_environment_world_shared;
TEST(WorldEdit, MapDataEditsOnlyTheNamedMembersAndKeepsTrailingBytes) {
  const auto base = fo4::read_plugin(world_map_base(), "Base.esm");
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  fo4::forms::WorldEdit edit;
  edit.map_nw = std::array<std::int16_t, 2>{-10, 11};
  edit.map_offset = std::array<float, 4>{9.0f, 8.0f, 7.0f, 6.0f};
  edit.lod_multiplier = 3.5f;
  edit.fixed_center = std::array<std::int16_t, 2>{-2, 7};
  edit.music = std::optional<fo4::FormKey>(fo4::FormKey::parse("000910:Base.esm"));
  edit.encounter_zone = std::optional<fo4::FormKey>(fo4::FormKey::parse("000911:Base.esm"));
  edit.location = std::optional<fo4::FormKey>(fo4::FormKey::parse("000912:Base.esm"));
  edit.map_image = std::string("Textures\\Other.dds");
  ASSERT_EQ(fo4::forms::edit_world(patch, env, world, edit).status, fo4::forms::WorldEditStatus::edited);
  const auto* record = fo4::find_record(patch, world);
  ASSERT_NE(record, nullptr);
  const auto* mnam = world_subrecord(*record, "MNAM");
  ASSERT_NE(mnam, nullptr);
  ASSERT_EQ(mnam->data.size(), 20u);
  std::int32_t usable[2];
  std::int16_t cells[4];
  std::memcpy(usable, mnam->data.data(), sizeof(usable));
  std::memcpy(cells, mnam->data.data() + 8, sizeof(cells));
  EXPECT_EQ(usable[0], 5);
  EXPECT_EQ(usable[1], 6);
  EXPECT_EQ(cells[0], -10);
  EXPECT_EQ(cells[1], 11);
  EXPECT_EQ(cells[2], 5);
  EXPECT_EQ(cells[3], -6);
  EXPECT_EQ(std::to_integer<int>(mnam->data[16]), 0xAB);
  EXPECT_EQ(std::to_integer<int>(mnam->data[19]), 0xCD);
  const auto* onam = world_subrecord(*record, "ONAM");
  ASSERT_NE(onam, nullptr);
  ASSERT_EQ(onam->data.size(), 16u);
  float scale = 0.0f;
  std::memcpy(&scale, onam->data.data(), sizeof(scale));
  EXPECT_FLOAT_EQ(scale, 9.0f);
  ASSERT_NE(world_subrecord(*record, "WCTR"), nullptr);
  ASSERT_NE(world_subrecord(*record, "ZNAM"), nullptr);
  ASSERT_NE(world_subrecord(*record, "XEZN"), nullptr);
  ASSERT_NE(world_subrecord(*record, "XLCN"), nullptr);
  const auto* icon = world_subrecord(*record, "ICON");
  ASSERT_NE(icon, nullptr);
  EXPECT_EQ(icon->data.size(), std::string("Textures\\Other.dds").size() + 1);
  const fo4::Plugin* edited_order[] = {&base, &patch};
  const auto edited = fo4::env::Environment::borrow(edited_order);
  const auto decoded = fo4::env::decode_worldspace(edited, *edited.winner(world));
  ASSERT_TRUE(decoded.map_cells.has_value());
  EXPECT_EQ((*decoded.map_cells)[0], -10);
  EXPECT_EQ((*decoded.fixed_center)[1], 7);
  EXPECT_FLOAT_EQ(*decoded.lod_multiplier, 3.5f);
  EXPECT_EQ(std::string(*decoded.map_image), "Textures\\Other.dds");
  ASSERT_TRUE(decoded.music.has_value());
}
TEST(WorldEdit, NullLinksAndEmptyMapImageEraseTheirSubrecords) {
  const auto base = fo4::read_plugin(world_map_base(), "Base.esm");
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  fo4::forms::WorldEdit edit;
  edit.map_image = std::string();
  edit.music = std::optional<fo4::FormKey>();
  ASSERT_EQ(fo4::forms::edit_world(patch, env, world, edit).status, fo4::forms::WorldEditStatus::edited);
  const auto* record = fo4::find_record(patch, world);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(world_subrecord(*record, "ICON"), nullptr);
  EXPECT_EQ(world_subrecord(*record, "ZNAM"), nullptr);
}
TEST(WorldEdit, MapEditsRefuseWrongLinkTypesAndNonFiniteOffsets) {
  const auto base = fo4::read_plugin(world_map_base(), "Base.esm");
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  fo4::forms::WorldEdit wrong_type;
  wrong_type.music = std::optional<fo4::FormKey>(fo4::FormKey::parse("000911:Base.esm"));
  EXPECT_EQ(fo4::forms::edit_world(patch, env, world, wrong_type).status, fo4::forms::WorldEditStatus::target_type_not_allowed);
  fo4::forms::WorldEdit not_finite;
  not_finite.map_offset = std::array<float, 4>{1.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f};
  EXPECT_EQ(fo4::forms::edit_world(patch, env, world, not_finite).status, fo4::forms::WorldEditStatus::invalid_value);
  EXPECT_EQ(fo4::find_record(patch, world), nullptr);
}
TEST(WorldEdit, ParentFlagsAloneKeepTheParentLink) {
  const auto child = rec("WRLD", 0x800, {{"EDID", zstring("Child")}, {"WNAM", world_edit_id(0x902)}, {"PNAM", {std::byte{0x01}, std::byte{0}}}});
  const auto base_bytes = make_plugin({}, {top("WRLD", {child, rec("WRLD", 0x902, {{"EDID", zstring("Parent")}})})});
  const auto base = fo4::read_plugin(base_bytes, "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  fo4::forms::WorldEdit edit;
  edit.parent_flags = 0x0F;
  ASSERT_EQ(fo4::forms::edit_world(patch, env, fo4::FormKey::parse("000800:Base.esm"), edit).status, fo4::forms::WorldEditStatus::edited);
  const auto* record = fo4::find_record(patch, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_NE(record, nullptr);
  const auto* parent = world_subrecord(*record, "WNAM");
  ASSERT_NE(parent, nullptr);
  EXPECT_EQ(parent->data, world_edit_id(0x902));
  const auto* flags = world_subrecord(*record, "PNAM");
  ASSERT_NE(flags, nullptr);
  ASSERT_EQ(flags->data.size(), 2u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(flags->data[0]), 0x0F);
  auto without_parent = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  const auto before = fo4::write_plugin(without_parent);
  EXPECT_EQ(fo4::forms::edit_world(without_parent, env, fo4::FormKey::parse("000902:Base.esm"), edit).status, fo4::forms::WorldEditStatus::invalid_value);
  EXPECT_EQ(fo4::write_plugin(without_parent), before);
}
TEST(WorldEdit, NonFiniteBoundsAreRefused) {
  const auto base = fo4::read_plugin(world_edit_base(), "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  const auto inf = std::numeric_limits<float>::infinity();
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  const auto before = fo4::write_plugin(patch);
  fo4::forms::WorldEdit min_edit;
  min_edit.bounds_min = std::array<float, 2>{-4096.0f, nan};
  EXPECT_EQ(fo4::forms::edit_world(patch, env, world, min_edit).status, fo4::forms::WorldEditStatus::invalid_value);
  fo4::forms::WorldEdit max_edit;
  max_edit.bounds_max = std::array<float, 2>{inf, 4096.0f};
  EXPECT_EQ(fo4::forms::edit_world(patch, env, world, max_edit).status, fo4::forms::WorldEditStatus::invalid_value);
  EXPECT_EQ(fo4::write_plugin(patch), before);
  fo4::forms::WorldEdit finite;
  finite.bounds_min = std::array<float, 2>{-4096.0f, -8192.0f};
  EXPECT_EQ(fo4::forms::edit_world(patch, env, world, finite).status, fo4::forms::WorldEditStatus::edited);
}
TEST(WorldEdit, AWorldAlreadyInThePatchIsCheckedLikeACopiedOne) {
  const auto base = fo4::read_plugin(world_edit_base(), "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  fo4::forms::WorldEdit edit;
  edit.flags = 0x02;
  const auto deleted_bytes = make_plugin({"Base.esm"}, {top("WRLD", {rec("WRLD", 0x800, {}, 0x20)})});
  auto deleted = fo4::read_plugin(deleted_bytes, "Patch.esp");
  const auto deleted_before = fo4::write_plugin(deleted);
  EXPECT_EQ(fo4::forms::edit_world(deleted, env, world, edit).status, fo4::forms::WorldEditStatus::world_deleted);
  EXPECT_EQ(fo4::write_plugin(deleted), deleted_before);
  const auto live_bytes = make_plugin({"Base.esm"}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}})})});
  auto undecodable = fo4::read_plugin(live_bytes, "Patch.esp");
  std::get<fo4::Record>(undecodable.groups.front().children.front()).undecodable = true;
  EXPECT_EQ(fo4::forms::edit_world(undecodable, env, world, edit).status, fo4::forms::WorldEditStatus::malformed);
}
TEST(WorldEdit, EveryEditablePropertyLandsInTheVanillaWorldspaceOrder) {
  const auto base = fo4::read_plugin(world_order_base(false), "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  ASSERT_EQ(fo4::forms::edit_world(patch, env, world, every_world_property()).status, fo4::forms::WorldEditStatus::edited);
  const std::vector<std::string> expected{
      "EDID", "RNAM", "RNAM", "MHDT", "FULL", "WCTR", "LTMP", "XLCN", "WNAM", "PNAM", "CNAM",
      "NAM2", "NAM3", "NAM4", "DNAM", "MNAM", "ONAM", "NAMA", "DATA", "NAM0", "NAM9", "ZNAM", "XWEM", "WLEV", "WLEV", "OFST", "CLSZ"};
  EXPECT_EQ(world_signatures(patch), expected);
}
TEST(WorldEdit, ASinglePropertyAddedToAVanillaWorldspaceLandsAfterItsLowerRankFields) {
  const auto base = fo4::read_plugin(world_order_base(false), "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  const auto full = every_world_property();
  struct Case {
    const char* name;
    fo4::forms::WorldEdit edit;
    std::vector<std::string> added;
  };
  std::vector<Case> cases(11);
  cases[0] = {"DATA", {}, {"DATA"}};
  cases[0].edit.flags = full.flags;
  cases[1] = {"CNAM", {}, {"CNAM"}};
  cases[1].edit.climate = full.climate;
  cases[2] = {"NAM2", {}, {"NAM2"}};
  cases[2].edit.water = full.water;
  cases[3] = {"LTMP", {}, {"LTMP"}};
  cases[3].edit.lighting_template = full.lighting_template;
  cases[4] = {"DNAM", {}, {"DNAM"}};
  cases[4].edit.default_land_height = full.default_land_height;
  cases[5] = {"NAM0", {}, {"NAM0"}};
  cases[5].edit.bounds_min = full.bounds_min;
  cases[6] = {"NAM9", {}, {"NAM9"}};
  cases[6].edit.bounds_max = full.bounds_max;
  cases[7] = {"NAM3", {}, {"NAM3"}};
  cases[7].edit.lod_water = full.lod_water;
  cases[8] = {"NAM4", {}, {"NAM4"}};
  cases[8].edit.lod_water_height = full.lod_water_height;
  cases[9] = {"WNAM", {}, {"WNAM"}};
  cases[9].edit.parent = full.parent;
  cases[10] = {"WNAM+PNAM", {}, {"WNAM", "PNAM"}};
  cases[10].edit.parent = full.parent;
  cases[10].edit.parent_flags = full.parent_flags;
  const std::vector<std::string> vanilla{"EDID", "RNAM", "RNAM", "MHDT", "FULL", "WCTR", "XLCN", "MNAM",
                                         "ONAM", "NAMA", "ZNAM", "XWEM", "WLEV", "WLEV", "OFST", "CLSZ"};
  const std::vector<std::string> ranked{
      "EDID", "RNAM", "MHDT", "FULL", "WCTR", "LTMP", "XEZN", "XLCN", "WNAM", "PNAM", "CNAM",
      "NAM2", "NAM3", "NAM4", "DNAM", "ICON", "MNAM", "ONAM", "NAMA", "DATA", "NAM0", "NAM9", "ZNAM", "XWEM", "WLEV", "OFST", "CLSZ"};
  const auto rank = [&](const std::string& signature) {
    return std::find(ranked.begin(), ranked.end(), signature) - ranked.begin();
  };
  for (const auto& item : cases) {
    auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
    ASSERT_EQ(fo4::forms::edit_world(patch, env, world, item.edit).status, fo4::forms::WorldEditStatus::edited) << item.name;
    auto expected = vanilla;
    expected.insert(expected.end(), item.added.begin(), item.added.end());
    std::stable_sort(expected.begin(), expected.end(), [&](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
    EXPECT_EQ(world_signatures(patch), expected) << item.name;
  }
}
TEST(WorldEdit, AnUnrankedSubrecordDoesNotMoveANewProperty) {
  const auto base = fo4::read_plugin(world_order_base(true), "Base.esm");
  const fo4::Plugin* order[] = {&base};
  const auto env = fo4::env::Environment::borrow(order);
  auto patch = fo4::read_plugin(world_edit_patch(), "Patch.esp");
  fo4::forms::WorldEdit edit;
  edit.default_land_height = 1.0f;
  ASSERT_EQ(fo4::forms::edit_world(patch, env, fo4::FormKey::parse("000800:Base.esm"), edit).status, fo4::forms::WorldEditStatus::edited);
  const std::vector<std::string> expected{"EDID", "RNAM", "RNAM", "MHDT", "FULL", "WCTR", "XLCN", "DNAM",
                                          "QQQQ", "MNAM", "ONAM", "NAMA", "ZNAM", "XWEM", "WLEV", "WLEV", "OFST", "CLSZ"};
  EXPECT_EQ(world_signatures(patch), expected);
}
TEST_F(WorldEnvironmentTest, ResolvesClimateThroughUseClimateDataAndWinningRecords) {
  const auto wrld = [](std::uint32_t id, std::uint32_t parent, std::uint8_t flags, std::uint32_t climate) {
    std::vector<Sub> subs;
    if (parent != 0) {
      subs.push_back({"WNAM", bytes_of({parent})});
      subs.push_back({"PNAM", {std::byte{flags}, std::byte{0}}});
    }
    if (climate != 0) subs.push_back({"CNAM", bytes_of({climate})});
    return rec("WRLD", id, std::move(subs));
  };
  paths_ = {write("Fallout4.esm", make_plugin({}, {
    top("CLMT", {rec("CLMT", 0x840), rec("CLMT", 0x841), rec("CLMT", 0x842), rec("CLMT", 0x843)}), top("WTHR", {rec("WTHR", 0x850)}),
    top("WRLD", {wrld(0x800, 0, 0, 0x840), wrld(0x801, 0x800, 0x10, 0x841), wrld(0x802, 0x800, 0x08, 0x841),
      wrld(0x803, 0x801, 0x10, 0), wrld(0x804, 0, 0, 0), wrld(0x805, 0, 0, 0x850), wrld(0x806, 0, 0, 0x999),
      wrld(0x807, 0x999, 0x10, 0x841), wrld(0x808, 0x80B, 0x10, 0x841), wrld(0x809, 0, 0, 0x843), rec("WRLD", 0x80B, {}, 0x20)})})),
    write("Override.esp", make_plugin({"Fallout4.esm"}, {
      top("CLMT", {rec("CLMT", 0x840), rec("CLMT", 0x843, {}, 0x20)}), top("WRLD", {wrld(0x804, 0, 0, 0x842)})}))};
  const auto env = fo4::env::Environment::load(paths_);
  const auto climate_of = [&](std::uint32_t id) {
    return fo4::env::resolve_climate( env, env.versions(fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}})[0]);
  };
  const auto* own = climate_of(0x800);
  ASSERT_NE(own, nullptr);
  EXPECT_EQ(own->record->form_key, key("000840:Fallout4.esm"));
  EXPECT_EQ(own->plugin, 1u);
  EXPECT_EQ(climate_of(0x801)->record->form_key, key("000840:Fallout4.esm"));
  EXPECT_EQ(climate_of(0x802)->record->form_key, key("000841:Fallout4.esm"));
  EXPECT_EQ(climate_of(0x803)->record->form_key, key("000840:Fallout4.esm"));
  ASSERT_NE(climate_of(0x804), nullptr);
  EXPECT_EQ(climate_of(0x804)->record->form_key, key("000842:Fallout4.esm"));
  EXPECT_EQ(climate_of(0x805), nullptr);
  EXPECT_EQ(climate_of(0x806), nullptr);
  EXPECT_EQ(climate_of(0x807)->record->form_key, key("000841:Fallout4.esm"));
  EXPECT_EQ(climate_of(0x808)->record->form_key, key("000841:Fallout4.esm"));
  EXPECT_EQ(climate_of(0x809), nullptr);
  EXPECT_EQ(climate_of(0x80B), nullptr);
  EXPECT_THROW(fo4::env::resolve_climate(env, *env.winner(key("000840:Fallout4.esm"))), fo4::env::WorldDecodeError);
  radicle_env* handle = nullptr;
  const auto first = paths_[0].string(), second = paths_[1].string();
  const char* inputs[] = {first.c_str(), second.c_str()};
  ASSERT_EQ(radicle_env_load(inputs, 2, &handle), RADICLE_STATUS_OK);
  const auto winner = [&](std::uint32_t id) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(handle, {"Fallout4.esm", id}, &record), RADICLE_STATUS_OK);
    return record;
  };
  const radicle_record* resolved = nullptr;
  ASSERT_EQ(radicle_worldspace_resolve_climate(handle, winner(0x803), &resolved), RADICLE_STATUS_OK);
  ASSERT_NE(resolved, nullptr);
  radicle_record_info info{};
  ASSERT_EQ(radicle_record_get_info(handle, resolved, &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.signature, "CLMT");
  EXPECT_EQ(info.local_id, 0x840u);
  EXPECT_EQ(info.plugin_index, 1u);
  resolved = winner(0x800);
  ASSERT_EQ(radicle_worldspace_resolve_climate(handle, winner(0x805), &resolved), RADICLE_STATUS_OK);
  EXPECT_EQ(resolved, nullptr);
  EXPECT_EQ(radicle_worldspace_resolve_climate(handle, winner(0x840), &resolved), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_worldspace_resolve_climate(handle, nullptr, &resolved), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_worldspace_resolve_climate(handle, winner(0x800), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(handle);
}
TEST_F(WorldEnvironmentTest, ClimateCycleThrowsWhenBothWorldsUseClimateData) {
  paths_ = {write("Fallout4.esm", make_plugin({}, {top("WRLD", {parented_world(0x800, 0x801, 0x10), parented_world(0x801, 0x800, 0x10)})}))};
  const auto env = fo4::env::Environment::load(paths_);
  EXPECT_THROW(fo4::env::resolve_climate(env, *env.winner(key("000800:Fallout4.esm"))), fo4::env::WorldDecodeError);
}
TEST_F(WorldEnvironmentTest, WorldspaceMapMarkersCoverPersistentAndTemporaryCellsAndOverrides) {
  const auto cell_children = [](std::vector<fo4::test::envnode::Node> persistent) {
    return grp(0x801, 6, {grp(0x801, 8, std::move(persistent))});
  };
  const auto base = write( "Map.esm", make_plugin( {}, {top("WRLD", {rec("WRLD", 0x800), grp(0x800, 1,
                    {rec("CELL", 0x801, {{"DATA", {std::byte{0x02}, std::byte{0}}}}, 0x400),
                     cell_children({map_marker(0x810, "Persistent"), rec("REFR", 0x815, {{"NAME", bytes_of({0x820})}})}), grp(0, 4, {grp(0, 5,
                              {rec("CELL", 0x802, {{"DATA", {std::byte{0x02}}}, {"XCLC", bytes_of({1, 2})}}), grp(0x802, 6, {grp(0x802, 9,
                                        {map_marker(0x811, "Deleted"), map_marker(0x812, "Dropped"), map_marker(0x814, "Temporary"),
                                         rec("REFR", 0x813, {{"NAME", bytes_of({0x820})}})})})})})}), rec("WRLD", 0x850), grp(0x850, 1,
                    {rec("CELL", 0x851, {{"DATA", {std::byte{0x02}, std::byte{0}}}}, 0x400),
                     grp(0x851, 6, {grp(0x851, 8, {map_marker(0x852, "Other")})})})})}));
  const auto patch = write( "MapPatch.esp", make_plugin({"Map.esm"}, {top("WRLD", {rec("WRLD", 0x800), grp(0x800, 1, {grp(0, 4, {grp(0, 5,
                                      {rec("CELL", 0x802, {{"DATA", {std::byte{0x02}}}, {"XCLC", bytes_of({1, 2})}}), grp(0x802, 6, {grp(0x802, 9,
                                                {rec("REFR", 0x811, {}, 0x20), rec("REFR", 0x812, {{"NAME", bytes_of({0x820})}})})})})})})})}));
  const std::vector<std::string> utf8{base.string(), patch.string()};
  const char* raw[] = {utf8[0].c_str(), utf8[1].c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(marker_keys(env, {"Map.esm", 0x800}), (std::vector<std::string>{"Map.esm:" + std::to_string(0x810), "Map.esm:" + std::to_string(0x814)}));
  EXPECT_EQ(marker_keys(env, {"Map.esm", 0x850}), (std::vector<std::string>{"Map.esm:" + std::to_string(0x852)}));
  EXPECT_TRUE(marker_keys(env, {"Map.esm", 0x999}).empty());
  const radicle_record** records = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_env_worldspace_map_markers(nullptr, {"Map.esm", 0x800}, &records, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_worldspace_map_markers(env, {"Map.esm", 0x800}, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_worldspace_map_markers(env, {"Map.esm", 0x800}, &records, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_worldspace_map_markers(env, {nullptr, 0}, &records, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
TEST_F(WorldEnvironmentTest, WorldMapDataReadsThroughTheGenericFieldApi) {
  fo4::test::ByteWriter mnam;
  mnam.i32(393216);
  mnam.i32(327680);
  for (const std::int16_t cell : {std::int16_t{-30}, std::int16_t{25}, std::int16_t{30}, std::int16_t{-25}}) mnam.u16(static_cast<std::uint16_t>(cell));
  const auto plugin = write( "World.esm", make_plugin({}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("MapWorld")},
                                                                      {"ICON", zstring("Textures\\Maps\\World.dds")}, {"MNAM", mnam.bytes},
                                                                      {"ONAM", floats({0.5f, 1.25f, -2.5f, 3.0f})}}), rec("WRLD", 0x801)})}));
  const std::string utf8 = plugin.string();
  const char* raw[] = {utf8.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const auto read = [&](std::uint32_t id, const char* path, std::string& text) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env, {"World.esm", id}, &record), RADICLE_STATUS_OK);
    char* out = nullptr;
    const auto status = radicle_record_get_field(env, record, path, 0, &out);
    text = out == nullptr ? std::string{} : std::string(out);
    radicle_record_scalar_free(out);
    return status;
  };
  std::string text;
  const std::pair<const char*, double> numbers[] = {
      {"WRLD\\MapUsableX", 393216}, {"WRLD\\MapUsableY", 327680}, {"WRLD\\MapNwCellX", -30},
      {"WRLD\\MapNwCellY", 25},     {"WRLD\\MapSeCellX", 30},     {"WRLD\\MapSeCellY", -25},
      {"WRLD\\MapScale", 0.5},      {"WRLD\\MapCellOffsetX", 1.25}, {"WRLD\\MapCellOffsetY", -2.5}, {"WRLD\\MapCellOffsetZ", 3.0}};
  for (const auto& [path, expected] : numbers) {
    ASSERT_EQ(read(0x800, path, text), RADICLE_STATUS_OK) << path;
    EXPECT_DOUBLE_EQ(std::stod(text), expected) << path;
  }
  ASSERT_EQ(read(0x800, "WRLD\\MapImage", text), RADICLE_STATUS_OK);
  EXPECT_EQ(text, "Textures\\Maps\\World.dds");
  EXPECT_EQ(read(0x801, "WRLD\\MapUsableX", text), RADICLE_STATUS_NOT_FOUND);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment_world_p2

namespace sec_test_environment {
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::uint32_t flags{0};
  std::vector<Sub> subrecords;
};
Sub edid(std::string_view text) { return {"EDID", zstr(text)}; }
std::vector<std::byte> make_plugin(std::uint32_t tes4_flags, const std::vector<std::string>& masters, const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", zstr(master));
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  std::vector<std::string> order;
  for (const auto& record : records) {
    if (std::find(order.begin(), order.end(), record.signature) == order.end()) { order.push_back(record.signature); }
  }
  for (const auto& signature : order) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    for (const auto& record : records) {
      if (record.signature != signature) continue;
      const auto header = fo4::test::begin_record(out, record.signature, record.flags, record.form_id);
      for (const auto& sub : record.subrecords) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
      fo4::test::end_record(out, header);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
class EnvironmentTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_env_" + std::to_string(id));
    std::filesystem::create_directories(root_);
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }
  std::vector<std::filesystem::path> write_base_and_patch() {
    const auto base = write( "Base.esm", make_plugin(0x1, {}, {{"STAT", 0x00000800, 0, {edid("RockBase"), {"MODL", zstr("Rocks\\Rock01.nif")}}},
                     {"MISC", 0x00000801, 0, {edid("Wrench"), {"FULL", zstr("Wrench")}}}}));
    const auto patch = write( "Patch.esp", make_plugin(0, {"Base.esm"}, {{"STAT", 0x00000800, 0, {edid("RockPatched"), {"MODL", zstr("Rocks\\Rock02.nif")}}},
                     {"STAT", 0x01000900, 0, {edid("PatchRock")}}}));
    return {base, patch};
  }
  std::filesystem::path root_;
};
fo4::FormKey key(std::string_view text) { return fo4::FormKey::parse(text); }
}  // namespace
TEST_F(EnvironmentTest, WinnerAndVersionsFollowLoadOrder) {
  const auto paths = write_base_and_patch();
  const auto env = fo4::env::Environment::load(paths);
  const auto versions = env.versions(key("000800:Base.esm"));
  ASSERT_EQ(versions.size(), 2u);
  EXPECT_EQ(versions[0].plugin, 0u);
  EXPECT_EQ(versions[1].plugin, 1u);
  const auto* winner = env.winner(key("000800:Base.esm"));
  ASSERT_NE(winner, nullptr);
  EXPECT_EQ(winner, &versions[1]);
  const auto meta = env.metadata(*winner);
  EXPECT_EQ(meta.editor_id, "RockPatched");
  EXPECT_EQ(meta.model, "Rocks\\Rock02.nif");
  EXPECT_EQ(meta.signature, fo4::Signature::from_string("STAT"));
  EXPECT_EQ(env.winner(key("000900:Patch.esp"))->plugin, 1u);
  EXPECT_EQ(env.winner(key("000FFF:Base.esm")), nullptr);
  EXPECT_TRUE(env.versions(key("000FFF:Base.esm")).empty());
}
TEST_F(EnvironmentTest, EditorIdLookupMatchesAnyVersionByPriorityCaseInsensitively) {
  const auto env = fo4::env::Environment::load(write_base_and_patch());
  const auto* patched = env.find_by_editor_id("rockpatched");
  ASSERT_NE(patched, nullptr);
  EXPECT_EQ(patched->record->form_key, key("000800:Base.esm"));
  EXPECT_EQ(patched->plugin, 1u);
  const auto* renamed = env.find_by_editor_id("RockBase");
  ASSERT_NE(renamed, nullptr);
  EXPECT_EQ(renamed->plugin, 0u);
  EXPECT_EQ(env.find_by_editor_id("   "), nullptr);
  EXPECT_NE(env.find_by_editor_id("Wrench", fo4::Signature::from_string("MISC")), nullptr);
  EXPECT_EQ(env.find_by_editor_id("Wrench", fo4::Signature::from_string("STAT")), nullptr);
  EXPECT_EQ(env.find_by_editor_id(""), nullptr);
}
TEST_F(EnvironmentTest, WinnersOfGroupsByHighestPriorityPlugin) {
  const auto env = fo4::env::Environment::load(write_base_and_patch());
  const auto stats = env.winners_of(fo4::Signature::from_string("STAT"));
  ASSERT_EQ(stats.size(), 2u);
  EXPECT_EQ(stats[0]->record->form_key, key("000800:Base.esm"));
  EXPECT_EQ(stats[0]->plugin, 1u);
  EXPECT_EQ(stats[1]->record->form_key, key("000900:Patch.esp"));
  const auto misc = env.winners_of(fo4::Signature::from_string("MISC"));
  ASSERT_EQ(misc.size(), 1u);
  EXPECT_EQ(misc[0]->plugin, 0u);
}
// Regression: winners_of reads a per-signature index; it must keep on-disk order inside a plugin when types
// interleave, skip a key whose winner is another plugin's copy, and return nothing for an absent type.
TEST_F(EnvironmentTest, WinnersOfKeepsOnDiskOrderWhenSignaturesInterleave) {
  const auto base = write( "Base.esm", make_plugin(0x1, {}, {{"STAT", 0x00000803, 0, {edid("C")}}, {"MISC", 0x00000801, 0, {edid("Wrench")}},
                   {"STAT", 0x00000802, 0, {edid("A")}}, {"STAT", 0x00000804, 0, {edid("B")}}}));
  const auto patch = write( "Patch.esp", make_plugin(0, {"Base.esm"}, {{"STAT", 0x00000802, 0, {edid("APatched")}}}));
  const std::vector<std::filesystem::path> ordered{base, patch};
  const auto env = fo4::env::Environment::load(ordered);
  const auto stats = env.winners_of(fo4::Signature::from_string("STAT"));
  ASSERT_EQ(stats.size(), 3u);
  EXPECT_EQ(stats[0]->record->form_key, key("000802:Base.esm"));
  EXPECT_EQ(stats[0]->plugin, 1u);
  EXPECT_EQ(stats[1]->record->form_key, key("000803:Base.esm"));
  EXPECT_EQ(stats[2]->record->form_key, key("000804:Base.esm"));
  EXPECT_TRUE(env.winners_of(fo4::Signature::from_string("WEAP")).empty());
}
TEST_F(EnvironmentTest, WinnerSkipsPartialFormOverrideOfPartialCapableRecord) {
  const auto base = write( "Base.esm", make_plugin(0x1, {}, {{"QUST", 0x00000800, 0, {edid("QuestBase")}}}));
  const auto mid = write( "Mid.esp", make_plugin(0, {"Base.esm"}, {{"QUST", 0x00000800, 0, {edid("QuestMid")}}}));
  const auto partial = write( "Partial.esp", make_plugin(0, {"Base.esm"}, {{"QUST", 0x00000800, 0x4000, {edid("QuestPartial")}}}));
  const std::vector<std::filesystem::path> ordered{base, mid, partial};
  const auto env = fo4::env::Environment::load(ordered);
  const auto versions = env.versions(key("000800:Base.esm"));
  ASSERT_EQ(versions.size(), 3u);
  const auto* winner = env.winner(key("000800:Base.esm"));
  ASSERT_NE(winner, nullptr);
  EXPECT_EQ(winner, &versions[1]);
  EXPECT_EQ(env.metadata(*winner).editor_id, "QuestMid");
}
TEST_F(EnvironmentTest, WinnerFallsBackToMasterWhenEveryOverrideIsPartialForm) {
  const auto base = write( "Base.esm", make_plugin(0x1, {}, {{"QUST", 0x00000800, 0, {edid("QuestBase")}}}));
  const auto mid = write( "Mid.esp", make_plugin(0, {"Base.esm"}, {{"QUST", 0x00000800, 0x4000, {edid("QuestMid")}}}));
  const auto partial = write( "Partial.esp", make_plugin(0, {"Base.esm"}, {{"QUST", 0x00000800, 0x4000, {edid("QuestPartial")}}}));
  const std::vector<std::filesystem::path> ordered{base, mid, partial};
  const auto env = fo4::env::Environment::load(ordered);
  const auto versions = env.versions(key("000800:Base.esm"));
  ASSERT_EQ(versions.size(), 3u);
  EXPECT_EQ(env.winner(key("000800:Base.esm")), &versions[0]);
}
TEST_F(EnvironmentTest, WinnerKeepsLastVersionOfRecordTypeWithoutPartialForm) {
  const auto base = write( "Base.esm", make_plugin(0x1, {}, {{"LCTN", 0x00000800, 0, {edid("LocBase")}}}));
  const auto patch = write( "Patch.esp", make_plugin(0, {"Base.esm"}, {{"LCTN", 0x00000800, 0x4000, {edid("LocLast")}}}));
  const std::vector<std::filesystem::path> ordered{base, patch};
  const auto env = fo4::env::Environment::load(ordered);
  const auto versions = env.versions(key("000800:Base.esm"));
  ASSERT_EQ(versions.size(), 2u);
  EXPECT_EQ(env.winner(key("000800:Base.esm")), &versions[1]);
}
TEST_F(EnvironmentTest, PluginInfoReportsKindsFlagsAndUnresolvedMasters) {
  const auto light = write("Light.esp", make_plugin(0x200, {"Missing.esm"}, {}));
  const auto paths = write_base_and_patch();
  const std::vector<std::filesystem::path> ordered{paths[0], paths[1], light};
  const auto env = fo4::env::Environment::load(ordered);
  const auto& plugins = env.plugins();
  ASSERT_EQ(plugins.size(), 3u);
  EXPECT_TRUE(plugins[0].master_flag);
  EXPECT_EQ(plugins[0].kind, fo4::PluginKind::full);
  EXPECT_TRUE(plugins[1].unresolved_masters.empty());
  EXPECT_EQ(plugins[2].kind, fo4::PluginKind::light);
  ASSERT_EQ(plugins[2].unresolved_masters.size(), 1u);
  EXPECT_EQ(plugins[2].unresolved_masters[0].filename(), "Missing.esm");
  EXPECT_EQ(env.find_plugin("patch.ESP"), std::optional<std::size_t>{1});
  EXPECT_FALSE(env.find_plugin("Other.esp").has_value());
}
TEST_F(EnvironmentTest, EslExtensionWithoutLightFlagIsLightInPluginInfo) {
  const auto extension = write("Extension.esl", make_plugin(0, {}, {}));
  const auto paths = write_base_and_patch();
  const std::vector<std::filesystem::path> ordered{paths[0], paths[1], extension};
  const auto env = fo4::env::Environment::load(ordered);
  ASSERT_EQ(env.plugins().size(), 3u);
  EXPECT_TRUE(env.plugins()[2].master_flag);
  EXPECT_EQ(env.plugins()[2].kind, fo4::PluginKind::light);
}
TEST_F(EnvironmentTest, MasterLoadedLaterIsUnresolved) {
  const auto paths = write_base_and_patch();
  const std::vector<std::filesystem::path> reversed{paths[1], paths[0]};
  const auto env = fo4::env::Environment::load(reversed);
  ASSERT_EQ(env.plugins()[0].unresolved_masters.size(), 1u);
}
TEST_F(EnvironmentTest, LoadFailsClosed) {
  const auto paths = write_base_and_patch();
  const std::vector<std::filesystem::path> duplicate{paths[0], paths[0]};
  EXPECT_THROW(fo4::env::Environment::load(duplicate), fo4::env::EnvironmentError);
  const std::vector<std::filesystem::path> missing{paths[0], root_ / "Absent.esp"};
  EXPECT_THROW(fo4::env::Environment::load(missing), fo4::env::EnvironmentError);
}
TEST_F(EnvironmentTest, DuplicateFormIdInSamePluginKeepsLastRecord) {
  const auto repeated = write(
      "Repeated.esp",
      make_plugin(0, {},
                  {{"MISC", 0x00000800, 0, {edid("FirstItem"), {"FULL", zstr("First")}}},
                   {"MISC", 0x00000800, 0, {edid("LastItem"), {"FULL", zstr("Last")}}}}));
  const std::vector<std::filesystem::path> order{repeated};
  const auto env = fo4::env::Environment::load(order);

  const auto versions = env.versions(key("000800:Repeated.esp"));
  ASSERT_EQ(versions.size(), 1u);

  const auto* winner = env.winner(key("000800:Repeated.esp"));
  ASSERT_NE(winner, nullptr);
  EXPECT_EQ(winner, &versions[0]);
  const auto meta = env.metadata(*winner);
  EXPECT_EQ(meta.editor_id, "LastItem");
  EXPECT_EQ(meta.name.kind, fo4::env::NameKind::inline_text);
  EXPECT_EQ(meta.name.text, "Last");

  EXPECT_EQ(env.find_by_editor_id("FirstItem"), nullptr);
  EXPECT_EQ(env.find_by_editor_id("LastItem"), winner);
  EXPECT_EQ(env.winners_of(fo4::Signature::from_string("MISC")).size(), 1u);
  EXPECT_EQ(env.plugin_records(0).size(), 1u);
}
TEST_F(EnvironmentTest, RejectsRecordWhoseMasterIndexIsPastTheMasterTable) {
  const auto paths = write_base_and_patch();
  const auto broken = write("Broken.esp", make_plugin(0, {"Base.esm"}, {{"MISC", 0x02000801, 0, {}}}));
  const std::vector<std::filesystem::path> order{paths[0], broken};
  try {
    (void)fo4::env::Environment::load(order);
    FAIL() << "expected EnvironmentError";
  } catch (const fo4::env::EnvironmentError& error) {
    const std::string message = error.what();
    EXPECT_NE(message.find("Broken.esp"), std::string::npos) << message;
    EXPECT_NE(message.find("02000801"), std::string::npos) << message;
  }
}
TEST_F(EnvironmentTest, LoadErrorsNameNonAnsiPathsInUtf8) {
  const auto folder = root_ / std::filesystem::path(std::u16string{0x041C, 0x043E, 0x0434, 0x044B});
  std::filesystem::create_directories(folder);
  const auto broken = folder / "Broken.esp";
  std::ofstream(broken, std::ios::binary) << "not a plugin";
  const std::vector<std::filesystem::path> order{broken};
  try {
    (void)fo4::env::Environment::load(order);
    FAIL() << "expected EnvironmentError";
  } catch (const fo4::env::EnvironmentError& error) {
    const auto utf8 = broken.u8string();
    EXPECT_NE(std::string(error.what()).find(std::string(utf8.begin(), utf8.end())), std::string::npos);
  }
}
TEST_F(EnvironmentTest, MetadataDecodesNamesBoundsAndFlags) {
  fo4::test::ByteWriter obnd;
  for (const int value : {-10, -20, -30, 10, 20, 30}) { obnd.u16(static_cast<std::uint16_t>(value)); }
  const auto inline_plugin = write( "Inline.esp", make_plugin(0, {}, {{"MISC", 0x00000800, 0x20, {{"FULL", zstr("Tin Can")}, {"OBND", obnd.bytes}}},
                   {"MISC", 0x00000801, 0, {{"FULL", u32_bytes(7)}}}}));
  const auto localized_plugin = write( "Localized.esp", make_plugin(0x80, {}, {{"MISC", 0x00000800, 0, {{"FULL", u32_bytes(0x1234)}}},
                   {"MISC", 0x00000801, 0, {{"FULL", zstr("x")}}}}));
  const std::vector<std::filesystem::path> ordered{inline_plugin, localized_plugin};
  const auto env = fo4::env::Environment::load(ordered);
  const auto can = env.metadata(*env.winner(key("000800:Inline.esp")));
  EXPECT_TRUE(can.deleted);
  EXPECT_EQ(can.flags.value(), 0x20u);
  EXPECT_EQ(can.name.kind, fo4::env::NameKind::inline_text);
  EXPECT_EQ(can.name.text, "Tin Can");
  ASSERT_TRUE(can.bounds.has_value());
  EXPECT_EQ(can.bounds->min[0], -10);
  EXPECT_EQ(can.bounds->max[2], 30);
  EXPECT_FALSE(can.editor_id.has_value());
  EXPECT_FALSE(can.model.has_value());
  EXPECT_EQ(env.metadata(*env.winner(key("000801:Inline.esp"))).name.kind, fo4::env::NameKind::malformed);
  const auto localized = env.metadata(*env.winner(key("000800:Localized.esp")));
  EXPECT_EQ(localized.name.kind, fo4::env::NameKind::string_id);
  EXPECT_EQ(localized.name.string_id, 0x1234u);
  EXPECT_EQ(env.metadata(*env.winner(key("000801:Localized.esp"))).name.kind, fo4::env::NameKind::malformed);
}
TEST_F(EnvironmentTest, NameIgnoresObjectTemplateCombinationFull) {
  auto plugin = write( "Templates.esp", make_plugin(0, {}, {{"ARMO", 0x00000800, 0,
                    {{"OBTE", u32_bytes(1)}, {"OBTF", {}}, {"FULL", zstr("Rusty")}, {"OBTS", u32_bytes(0)}, {"STOP", {}}}}, {"NPC_", 0x00000801, 0,
                    {{"OBTE", u32_bytes(1)}, {"OBTF", {}}, {"FULL", zstr("Rusty")}, {"OBTS", u32_bytes(0)}, {"STOP", {}}, {"FULL", zstr("Protectron")}}}}));
  const std::vector<std::filesystem::path> ordered{plugin};
  const auto env = fo4::env::Environment::load(ordered);
  EXPECT_EQ(env.metadata(*env.winner(key("000800:Templates.esp"))).name.kind, fo4::env::NameKind::absent);
  const auto npc = env.metadata(*env.winner(key("000801:Templates.esp")));
  EXPECT_EQ(npc.name.kind, fo4::env::NameKind::inline_text);
  EXPECT_EQ(npc.name.text, "Protectron");
}
TEST_F(EnvironmentTest, CApiQueriesMatchTheEnvironment) {
  const auto paths = write_base_and_patch();
  std::vector<std::string> utf8;
  for (const auto& path : paths) {
    const auto text = path.u8string();
    utf8.emplace_back(text.begin(), text.end());
  }
  const char* raw[] = {utf8[0].c_str(), utf8[1].c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_NE(env, nullptr);
  EXPECT_EQ(radicle_env_plugin_count(env), 2u);
  radicle_env_plugin_info info{};
  ASSERT_EQ(radicle_env_get_plugin_info(env, 1, &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.filename, "Patch.esp");
  EXPECT_EQ(std::string(info.path), utf8[1]);
  EXPECT_EQ(info.kind, RADICLE_PLUGIN_FULL);
  EXPECT_EQ(info.master_count, 1u);
  EXPECT_EQ(info.unresolved_master_count, 0u);
  const char* master = nullptr;
  int32_t resolved = 0;
  ASSERT_EQ(radicle_env_plugin_master(env, 1, 0, &master, &resolved), RADICLE_STATUS_OK);
  EXPECT_STREQ(master, "Base.esm");
  EXPECT_EQ(resolved, 1);
  EXPECT_EQ(radicle_env_get_plugin_info(env, 2, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  size_t index = 99;
  EXPECT_EQ(radicle_env_find_plugin(env, "BASE.ESM", &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 0u);
  EXPECT_EQ(radicle_env_find_plugin(env, "Nope.esp", &index), RADICLE_STATUS_NOT_FOUND);
  const radicle_record* winner = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Base.esm", 0x800}, &winner), RADICLE_STATUS_OK);
  radicle_record_info record{};
  ASSERT_EQ(radicle_record_get_info(env, winner, &record), RADICLE_STATUS_OK);
  EXPECT_STREQ(record.owner_plugin, "Base.esm");
  EXPECT_EQ(record.local_id, 0x800u);
  EXPECT_STREQ(record.signature, "STAT");
  EXPECT_EQ(record.plugin_index, 1u);
  EXPECT_STREQ(record.editor_id, "RockPatched");
  EXPECT_STREQ(record.model_path, "Rocks\\Rock02.nif");
  EXPECT_EQ(record.name_kind, RADICLE_NAME_ABSENT);
  EXPECT_EQ(record.has_bounds, 0);
  EXPECT_EQ(radicle_env_winner(env, {"Base.esm", 0xFFF}, &winner), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(winner, nullptr);
  EXPECT_EQ(radicle_env_winner(env, {nullptr, 0x800}, &winner), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_record** records = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_versions(env, {"Base.esm", 0x800}, &records, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  ASSERT_EQ(radicle_record_get_info(env, records[0], &record), RADICLE_STATUS_OK);
  EXPECT_EQ(record.plugin_index, 0u);
  EXPECT_STREQ(record.editor_id, "RockBase");
  radicle_free_record_array(records);
  ASSERT_EQ(radicle_env_versions(env, {"Base.esm", 0xFFF}, &records, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(records, nullptr);
  EXPECT_EQ(count, 0u);
  const radicle_record* found = nullptr;
  ASSERT_EQ(radicle_env_find_editor_id(env, "WRENCH", "MISC", &found), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_get_info(env, found, &record), RADICLE_STATUS_OK);
  EXPECT_EQ(record.name_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(record.name_text, "Wrench");
  EXPECT_EQ(radicle_env_find_editor_id(env, "Wrench", "STAT", &found), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_find_editor_id(env, "Wrench", "MIS", &found), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_env_winners_of(env, "STAT", &records, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  radicle_free_record_array(records);
  EXPECT_EQ(radicle_env_winners_of(env, "ST", &records, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
TEST_F(EnvironmentTest, CApiLoadReportsFailures) {
  radicle_env* env = reinterpret_cast<radicle_env*>(0x1);
  const auto missing = (root_ / "Absent.esp").string();
  const char* raw[] = {missing.c_str()};
  EXPECT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(env, nullptr);
  EXPECT_NE(std::strlen(radicle_last_error()), 0u);
  const char* null_entry[] = {nullptr};
  EXPECT_EQ(radicle_env_load(null_entry, 1, &env), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_load(nullptr, 0, &env), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_env_plugin_count(env), 0u);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment
