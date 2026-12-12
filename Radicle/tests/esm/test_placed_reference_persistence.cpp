#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_batch.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "cell_edit_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::cell_edit;

constexpr std::int32_t k_persistent_bucket = 8;
constexpr std::int32_t k_temporary_bucket = 9;

const std::vector<std::byte> k_exterior_data{std::byte{0x02}, std::byte{0}};
const std::vector<std::byte> k_interior_data{std::byte{0x01}, std::byte{0}};

Node placed(const char* signature, std::uint32_t id, float x, float y, std::uint32_t flags = 0) {
  return rec(signature, id,
             {{"NAME", bytes_of({0x820})}, {"DATA", floats({x, y, 0.0f, 0.0f, 0.0f, 0.0f})}}, flags);
}

std::vector<std::byte> persistence_base() {
  const auto world_persistent = grp(
      0x801, 6,
      {grp(0x801, 8,
           {placed("REFR", 0x816, 4200.0f, 8300.0f, 0x400), placed("REFR", 0x817, 20500.0f, 20500.0f, 0x400),
            placed("REFR", 0x818, 10000000.0f, 8300.0f, 0x400)})});
  const auto grid_cell = rec("CELL", 0x802, {{"DATA", k_exterior_data}, {"XCLC", bytes_of({1, 2, 0})}});
  const auto grid_refs = grp(
      0x802, 6,
      {grp(0x802, 9,
           {placed("REFR", 0x812, 4200.0f, 8300.0f), placed("ACHR", 0x813, 4300.0f, 8300.0f),
            placed("PGRE", 0x814, 4400.0f, 8300.0f), placed("REFR", 0x819, 4500.0f, 8300.0f, 0x20)})});
  const auto interior = rec("CELL", 0x804, {{"DATA", k_interior_data}});
  const auto interior_refs =
      grp(0x804, 6, {grp(0x804, 9, {placed("REFR", 0x821, 1.0f, 2.0f), placed("ACHR", 0x822, 3.0f, 4.0f)})});
  return make_plugin(
      {},
      {top("WRLD",
           {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}}),
            grp(0x800, 1,
                {rec("CELL", 0x801, {{"DATA", k_exterior_data}}), world_persistent,
                 grp(0, 4, {grp(0, 5, {grid_cell, grid_refs})})})}),
       top("CELL", {grp(0, 2, {grp(0, 3, {interior, interior_refs})})})});
}

class PersistenceTest : public ::testing::Test {
protected:
  void SetUp() override {
    dir_.write("Base.esm", persistence_base(), 0);
    const std::vector<std::filesystem::path> paths{dir_.path() / "Base.esm"};
    env_.emplace(fo4::env::Environment::load(paths));
  }

  fo4::forms::PersistenceResult set(fo4::Plugin& patch, const char* reference, bool persistent) {
    return fo4::forms::set_placed_reference_persistent(patch, *env_, fo4::FormKey::parse(reference), persistent);
  }

  fo4::forms::BatchResult batch(fo4::Plugin& patch, const char* reference, bool persistent) {
    const std::vector<fo4::FormKey> references{fo4::FormKey::parse(reference)};
    fo4::forms::BatchAction action;
    action.persistent = persistent;
    return fo4::forms::apply_placed_batch(patch, *env_, references, action);
  }

  static std::string holder_of(const fo4::Plugin& plugin, const char* reference) {
    const auto ref = fo4::FormKey::parse(reference);
    std::vector<fo4::FormKey> cells{fo4::FormKey::parse("000801:Base.esm"), fo4::FormKey::parse("000802:Base.esm")};
    if (const auto* created = fo4::forms::find_exterior_cell(plugin, fo4::FormKey::parse("000800:Base.esm"), 5, 5)) {
      cells.push_back(created->form_key);
    }
    for (const auto& cell : cells) {
      if (has_reference(plugin, cell, ref)) return cell.to_string();
    }
    return {};
  }

  static fo4::Plugin round_trip(const fo4::Plugin& patch) {
    return fo4::read_plugin(fo4::write_plugin(patch), "Edit.esp");
  }

  fo4::test::TempDataDir dir_;
  std::optional<fo4::env::Environment> env_;
};

}  // namespace

TEST_F(PersistenceTest, InteriorReferenceMovesBetweenBucketsAndRoundTrips) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000821:Base.esm");
  const auto cell = fo4::FormKey::parse("000804:Base.esm");

  const auto marked = set(patch, "000821:Base.esm", true);
  EXPECT_EQ(marked.status, fo4::forms::PersistenceStatus::changed);
  EXPECT_EQ(marked.copied_from, "Base.esm");
  EXPECT_EQ(bucket_type_of(patch, ref), k_persistent_bucket);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_persistent_bucket);
  ASSERT_NE(fo4::find_record(reread, ref), nullptr);
  EXPECT_TRUE(fo4::find_record(reread, ref)->header.flags.is_persistent());
  EXPECT_TRUE(has_reference(reread, cell, ref));
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, cell).size(), 1u);

  const auto cleared = set(patch, "000821:Base.esm", false);
  EXPECT_EQ(cleared.status, fo4::forms::PersistenceStatus::changed);
  EXPECT_TRUE(cleared.copied_from.empty());
  const auto back = round_trip(patch);
  EXPECT_EQ(bucket_type_of(back, ref), k_temporary_bucket);
  ASSERT_NE(fo4::find_record(back, ref), nullptr);
  EXPECT_FALSE(fo4::find_record(back, ref)->header.flags.is_persistent());
  EXPECT_EQ(fo4::forms::placed_references_for_cell(back, cell).size(), 1u);
}

TEST_F(PersistenceTest, AlreadyMatchingFlagLeavesPatchUntouched) {
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(set(patch, "000821:Base.esm", false).status, fo4::forms::PersistenceStatus::unchanged);
  EXPECT_EQ(set(patch, "000816:Base.esm", true).status, fo4::forms::PersistenceStatus::unchanged);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000821:Base.esm")), nullptr);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(PersistenceTest, ExteriorReferenceMovesToWorldPersistentCellAndKeepsItsRecord) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000812:Base.esm");
  const auto grid = fo4::FormKey::parse("000802:Base.esm");
  const auto persistent_cell = fo4::FormKey::parse("000801:Base.esm");
  const auto* original = fo4::find_record(plugin_named(*env_, "Base.esm"), ref);
  ASSERT_NE(original, nullptr);

  EXPECT_EQ(set(patch, "000812:Base.esm", true).status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_persistent_bucket);
  EXPECT_TRUE(has_reference(reread, persistent_cell, ref));
  EXPECT_FALSE(has_reference(reread, grid, ref));
  EXPECT_NE(fo4::forms::find_persistent_exterior_cell(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  EXPECT_EQ(reread.header.masters.size(), 1u);

  const auto* moved = fo4::find_record(reread, ref);
  ASSERT_NE(moved, nullptr);
  EXPECT_TRUE(moved->header.flags.is_persistent());
  ASSERT_EQ(moved->subrecords.size(), original->subrecords.size());
  for (std::size_t index = 0; index < moved->subrecords.size(); ++index) {
    EXPECT_EQ(moved->subrecords[index].signature, original->subrecords[index].signature);
    EXPECT_TRUE(moved->subrecords[index].data == original->subrecords[index].data);
  }
}

TEST_F(PersistenceTest, VariantReferencesMoveTogetherInOneCopy) {
  auto patch = empty_edit();
  for (const char* reference : {"000812:Base.esm", "000813:Base.esm", "000814:Base.esm"}) {
    EXPECT_EQ(set(patch, reference, true).status, fo4::forms::PersistenceStatus::changed) << reference;
  }
  const auto reread = round_trip(patch);
  const auto persistent_cell = fo4::FormKey::parse("000801:Base.esm");
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, persistent_cell).size(), 3u);
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000802:Base.esm")).size(), 0u);
}

TEST_F(PersistenceTest, ClearingPersistentMovesReferenceIntoItsGridCell) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000816:Base.esm");
  const auto grid = fo4::FormKey::parse("000802:Base.esm");

  const auto cleared = set(patch, "000816:Base.esm", false);
  EXPECT_EQ(cleared.status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_temporary_bucket);
  EXPECT_TRUE(has_reference(reread, grid, ref));
  ASSERT_NE(fo4::find_record(reread, ref), nullptr);
  EXPECT_FALSE(fo4::find_record(reread, ref)->header.flags.is_persistent());
}

TEST_F(PersistenceTest, ClearingPersistentCreatesTheGridCellWhenNoPluginHasIt) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000817:Base.esm");
  const auto world = fo4::FormKey::parse("000800:Base.esm");

  EXPECT_EQ(set(patch, "000817:Base.esm", false).status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  const auto* created = fo4::forms::find_exterior_cell(reread, world, 5, 5);
  ASSERT_NE(created, nullptr);
  EXPECT_TRUE(has_reference(reread, created->form_key, ref));
  EXPECT_EQ(bucket_type_of(reread, ref), k_temporary_bucket);

  EXPECT_EQ(set(patch, "000817:Base.esm", true).status, fo4::forms::PersistenceStatus::changed);
  const auto again = round_trip(patch);
  EXPECT_EQ(bucket_type_of(again, ref), k_persistent_bucket);
  EXPECT_FALSE(has_reference(again, created->form_key, ref));
}

TEST_F(PersistenceTest, RefusalsLeavePatchBytesUnchanged) {
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(set(patch, "000999:Base.esm", true).status, fo4::forms::PersistenceStatus::reference_missing);
  EXPECT_EQ(set(patch, "000802:Base.esm", true).status, fo4::forms::PersistenceStatus::not_a_placed_reference);
  EXPECT_EQ(set(patch, "000819:Base.esm", true).status, fo4::forms::PersistenceStatus::reference_deleted);
  const auto far_away = set(patch, "000818:Base.esm", false);
  EXPECT_EQ(far_away.status, fo4::forms::PersistenceStatus::target_cell_missing);
  EXPECT_FALSE(far_away.message.empty());
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000818:Base.esm")), nullptr);
}

TEST_F(PersistenceTest, SingleAndBatchFileAReferenceIntoTheSameCell) {
  struct Case {
    const char* reference;
    bool persistent;
  };
  for (const auto& item : {Case{"000812:Base.esm", true}, Case{"000816:Base.esm", false},
                           Case{"000817:Base.esm", false}}) {
    auto single = empty_edit();
    auto batched = empty_edit();
    ASSERT_EQ(set(single, item.reference, item.persistent).status, fo4::forms::PersistenceStatus::changed)
        << item.reference;
    const auto result = batch(batched, item.reference, item.persistent);
    ASSERT_EQ(result.changed, 1u) << item.reference;
    EXPECT_TRUE(result.skipped.empty()) << item.reference;

    const auto from_single = round_trip(single);
    const auto from_batch = round_trip(batched);
    EXPECT_FALSE(holder_of(from_single, item.reference).empty()) << item.reference;
    EXPECT_EQ(holder_of(from_single, item.reference), holder_of(from_batch, item.reference)) << item.reference;
    EXPECT_EQ(bucket_type_of(from_single, fo4::FormKey::parse(item.reference)),
              bucket_type_of(from_batch, fo4::FormKey::parse(item.reference)))
        << item.reference;
  }
}
