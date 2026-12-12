#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/core/signature.hpp"
#include "byte_helpers.hpp"
#include "cell_edit_fixture.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace fo4::test::cell_edit;

}  // namespace

TEST_F(CellEditTest, CopyCellAsOverrideCreatesCellAndWorldspaceChain) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto cell = fo4::FormKey::parse("000803:Base.esm");
  auto patch = empty_edit();

  EXPECT_EQ(fo4::forms::copy_cell_as_override(patch, plugin_named(env, "Base.esm"), cell),
            fo4::forms::CellOverrideStatus::inserted);

  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Edit.esp");
  const auto* reread_cell = fo4::find_record(reread, cell);
  ASSERT_NE(reread_cell, nullptr);
  EXPECT_NE(fo4::find_record(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  const auto grid = fo4::forms::cell_grid(*reread_cell);
  ASSERT_TRUE(grid.has_value());
  EXPECT_EQ(grid->first, 2);
  EXPECT_EQ(grid->second, 2);
}

TEST_F(CellEditTest, CopyCellAsOverrideIsIdempotent) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto cell = fo4::FormKey::parse("000803:Base.esm");
  auto patch = empty_edit();

  ASSERT_EQ(fo4::forms::copy_cell_as_override(patch, plugin_named(env, "Base.esm"), cell),
            fo4::forms::CellOverrideStatus::inserted);
  const auto first = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::copy_cell_as_override(patch, plugin_named(env, "Base.esm"), cell),
            fo4::forms::CellOverrideStatus::already_exists);
  EXPECT_TRUE(fo4::write_plugin(patch) == first);
}

TEST_F(CellEditTest, CopyCellAsOverrideRejectsMissingAndNonCellSources) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::copy_cell_as_override(patch, plugin_named(env, "Base.esm"), fo4::FormKey::parse("000999:Base.esm")),
            fo4::forms::CellOverrideStatus::source_missing);
  EXPECT_EQ(fo4::forms::copy_cell_as_override(patch, plugin_named(env, "Base.esm"), fo4::FormKey::parse("000812:Base.esm")),
            fo4::forms::CellOverrideStatus::not_a_cell);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, EnsureOverrideCopiesFromWinningPlugin) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000812:Base.esm");
  auto patch = empty_edit();

  const auto result = fo4::forms::ensure_reference_override(patch, env, reference);
  EXPECT_EQ(result.status, fo4::forms::EnsureOverrideStatus::copied);
  EXPECT_EQ(result.copied_from, "Patch.esp");

  const auto* copied = fo4::find_record(patch, reference);
  ASSERT_NE(copied, nullptr);
  const auto view = fo4::forms::decode_placed_reference(patch, *copied);
  ASSERT_TRUE(view.has_value());
  EXPECT_FLOAT_EQ(view->transform.x, 99.0f);

  EXPECT_EQ(fo4::forms::ensure_reference_override(patch, env, reference).status,
            fo4::forms::EnsureOverrideStatus::present);
}

TEST_F(CellEditTest, EnsureOverrideRefusesDeletedWinner) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000813:Base.esm");
  auto patch = empty_edit();

  const auto result = fo4::forms::ensure_reference_override(patch, env, reference);
  EXPECT_EQ(result.status, fo4::forms::EnsureOverrideStatus::reference_deleted);
  EXPECT_NE(result.message.find("Patch.esp"), std::string::npos);
  EXPECT_EQ(fo4::find_record(patch, reference), nullptr);
}

TEST_F(CellEditTest, EnsureOverrideReportsMissingReference) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000999:Base.esm");
  auto patch = empty_edit();

  const auto result = fo4::forms::ensure_reference_override(patch, env, reference);
  EXPECT_EQ(result.status, fo4::forms::EnsureOverrideStatus::reference_missing);
  EXPECT_FALSE(result.message.empty());
  EXPECT_EQ(fo4::find_record(patch, reference), nullptr);
}

TEST_F(CellEditTest, EditTransformCreatesOverrideAndMovesAcrossExteriorBorder) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  const auto source_cell = fo4::FormKey::parse("000802:Base.esm");
  const auto target_cell = fo4::FormKey::parse("000803:Base.esm");
  auto patch = empty_edit();

  fo4::forms::PlacedReferenceEdit edit;
  edit.transform = fo4::forms::PositionRotation{.x = 8292.0f, .y = 8292.0f};
  const auto result = fo4::forms::edit_placed_reference(patch, env, reference, edit);

  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceEditStatus::edited);
  EXPECT_TRUE(result.relocated);
  EXPECT_EQ(result.copied_from, "Base.esm");
  EXPECT_TRUE(has_reference(patch, target_cell, reference));
  EXPECT_FALSE(has_reference(patch, source_cell, reference));

  const auto* moved = fo4::find_record(patch, reference);
  ASSERT_NE(moved, nullptr);
  const auto view = fo4::forms::decode_placed_reference(patch, *moved);
  ASSERT_TRUE(view.has_value());
  EXPECT_FLOAT_EQ(view->transform.x, 8292.0f);
}

TEST_F(CellEditTest, EditAppliesEveryFieldInOneCall) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  auto patch = empty_edit();

  fo4::forms::PlacedReferenceEdit edit;
  edit.scale = std::optional<float>{2.0f};
  edit.editor_id = std::string{"CrateMoved"};
  edit.record_flags = 0x00000C00u;
  edit.comments = std::optional<std::string>{"moved by test"};
  edit.location_reference = std::optional<fo4::FormKey>{fo4::FormKey::parse("000820:Base.esm")};
  edit.ownership = fo4::forms::OwnershipEdit{
      .owner = fo4::FormKey::parse("000830:Base.esm"), .no_crime = true, .faction_rank = 2};
  edit.enable_parent = fo4::forms::EnableParentEdit{.parent = fo4::FormKey::parse("000840:Base.esm"), .flags = 1};
  edit.linked_references = std::vector<fo4::forms::LinkedReferenceEdit>{
      fo4::forms::LinkedReferenceEdit{.keyword = fo4::FormKey::parse("000850:Base.esm"),
                                      .reference = fo4::FormKey::parse("000812:Base.esm")}};
  edit.teleport = fo4::forms::TeleportEdit{.door = fo4::FormKey::parse("000860:Base.esm"),
                                           .destination = {.x = 1.0f, .y = 2.0f, .z = 3.0f}};
  edit.primitive = fo4::forms::PrimitiveEdit{.bounds = {1.0f, 2.0f, 3.0f}, .type = 2};

  const auto result = fo4::forms::edit_placed_reference(patch, env, reference, edit);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceEditStatus::edited);
  EXPECT_FALSE(result.relocated);
  EXPECT_EQ(result.copied_from, "Base.esm");

  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Edit.esp");
  const auto* record = fo4::find_record(reread, reference);
  ASSERT_NE(record, nullptr);
  const auto view = fo4::forms::decode_placed_reference(reread, *record);
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->editor_id, "CrateMoved");
  EXPECT_FLOAT_EQ(view->scale, 2.0f);
  EXPECT_TRUE(record->header.flags.test(fo4::RecordFlags::initially_disabled));
  EXPECT_FALSE(record->header.flags.is_persistent());
  for (const auto* signature :
       {"XSCL", "EDID", "MNAM", "XLRL", "XOWN", "XRNK", "XESP", "XLKR", "XTEL", "XPRM"}) {
    EXPECT_TRUE(has_subrecord(*record, signature)) << signature;
  }
}

TEST_F(CellEditTest, EditTransformOfPersistentReferenceCopiesWorldspaceTopCell) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000814:Base.esm");
  const auto top_cell = fo4::FormKey::parse("000801:Base.esm");
  const auto source_cell = fo4::FormKey::parse("000802:Base.esm");
  auto patch = empty_edit();

  fo4::forms::PlacedReferenceEdit edit;
  edit.transform = fo4::forms::PositionRotation{.x = 4200.0f, .y = 8300.0f};
  const auto result = fo4::forms::edit_placed_reference(patch, env, reference, edit);

  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceEditStatus::edited);
  EXPECT_TRUE(result.relocated);
  EXPECT_TRUE(has_reference(patch, top_cell, reference));
  EXPECT_FALSE(has_reference(patch, source_cell, reference));
}

TEST_F(CellEditTest, FailedEditLeavesPatchUnchanged) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000812:Base.esm");
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  fo4::forms::PlacedReferenceEdit edit;
  edit.scale = std::optional<float>{3.0f};
  edit.remove_teleport = true;
  const auto result = fo4::forms::edit_placed_reference(patch, env, reference, edit);

  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceEditStatus::field_absent);
  EXPECT_EQ(result.copied_from, "Patch.esp");
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
  EXPECT_EQ(fo4::find_record(patch, reference), nullptr);
}

TEST_F(CellEditTest, TeleportIsCreatedOnAReferenceWithoutOneAndRemovedAgain) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000812:Base.esm");
  auto patch = empty_edit();

  fo4::forms::PlacedReferenceEdit add;
  add.teleport = fo4::forms::TeleportEdit{.door = fo4::FormKey::parse("000860:Base.esm"), .flags = 2u};
  ASSERT_EQ(fo4::forms::edit_placed_reference(patch, env, reference, add).status,
            fo4::forms::PlacedReferenceEditStatus::edited);
  const auto* record = fo4::find_record(patch, reference);
  ASSERT_NE(record, nullptr);
  const auto xtel = std::ranges::count_if(record->subrecords, [](const auto& sub) { return sub.signature == fo4::sig("XTEL"); });
  EXPECT_EQ(xtel, 1);
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::sig("XTEL")) {
      EXPECT_EQ(sub.data.size(), 32u);
    }
  }

  fo4::forms::PlacedReferenceEdit both;
  both.teleport = add.teleport;
  both.remove_teleport = true;
  EXPECT_THROW(fo4::forms::edit_placed_reference(patch, env, reference, both), fo4::forms::PlacedReferenceError);

  fo4::forms::PlacedReferenceEdit remove;
  remove.remove_teleport = true;
  ASSERT_EQ(fo4::forms::edit_placed_reference(patch, env, reference, remove).status,
            fo4::forms::PlacedReferenceEditStatus::edited);
  record = fo4::find_record(patch, reference);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(std::ranges::count_if(record->subrecords, [](const auto& sub) { return sub.signature == fo4::sig("XTEL"); }), 0);
}

TEST_F(CellEditTest, EditReportsMissingAndDeletedReferencesWithoutChangingPatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  fo4::forms::PlacedReferenceEdit edit;
  edit.scale = std::optional<float>{3.0f};
  const auto missing = fo4::forms::edit_placed_reference(patch, env, fo4::FormKey::parse("000999:Base.esm"), edit);
  EXPECT_EQ(missing.status, fo4::forms::PlacedReferenceEditStatus::reference_missing);
  EXPECT_FALSE(missing.message.empty());

  const auto deleted = fo4::forms::edit_placed_reference(patch, env, fo4::FormKey::parse("000813:Base.esm"), edit);
  EXPECT_EQ(deleted.status, fo4::forms::PlacedReferenceEditStatus::reference_deleted);
  EXPECT_NE(deleted.message.find("Patch.esp"), std::string::npos);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, DuplicateMasterReferenceCreatesCellOverrideAndNewKey) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  const auto cell = fo4::FormKey::parse("000802:Base.esm");
  auto patch = empty_edit();

  const auto result = fo4::forms::duplicate_placed_reference(patch, env, reference, {});

  EXPECT_EQ(result.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_TRUE(result.new_reference.owner() == patch.key);
  EXPECT_NE(fo4::find_record(patch, cell), nullptr);
  EXPECT_TRUE(has_reference(patch, cell, result.new_reference));
  EXPECT_EQ(fo4::find_record(patch, reference), nullptr);
  const auto* copy = fo4::find_record(patch, result.new_reference);
  ASSERT_NE(copy, nullptr);
  EXPECT_FALSE(has_subrecord(*copy, "EDID"));
}

TEST_F(CellEditTest, DuplicateOfPatchLocalReferenceDoesNotAlias) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000812:Base.esm");
  auto patch = empty_edit();
  ASSERT_EQ(fo4::forms::ensure_reference_override(patch, env, reference).status,
            fo4::forms::EnsureOverrideStatus::copied);
  ASSERT_TRUE(fo4::forms::set_placed_reference_transform(
      patch, reference, fo4::forms::PositionRotation{.x = 123.0f, .y = 8300.0f}));

  const auto result = fo4::forms::duplicate_placed_reference(patch, env, reference, {});

  ASSERT_EQ(result.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_FALSE(result.new_reference == reference);
  const auto* original = fo4::find_record(patch, reference);
  const auto* copy = fo4::find_record(patch, result.new_reference);
  ASSERT_NE(original, nullptr);
  ASSERT_NE(copy, nullptr);
  const auto original_view = fo4::forms::decode_placed_reference(patch, *original);
  const auto copy_view = fo4::forms::decode_placed_reference(patch, *copy);
  ASSERT_TRUE(original_view.has_value());
  ASSERT_TRUE(copy_view.has_value());
  EXPECT_FLOAT_EQ(original_view->transform.x, 123.0f);
  EXPECT_FLOAT_EQ(copy_view->transform.x, 123.0f);

  const auto* winner = env.winner(reference);
  ASSERT_NE(winner, nullptr);
  const auto winner_view = fo4::forms::decode_placed_reference(env.plugin(winner->plugin), *winner->record);
  ASSERT_TRUE(winner_view.has_value());
  EXPECT_FLOAT_EQ(winner_view->transform.x, 99.0f);
}

TEST_F(CellEditTest, DuplicateOfDuplicateCreatedLocalReferenceUsesPatchRecord) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto cell = fo4::FormKey::parse("000802:Base.esm");
  auto patch = empty_edit();

  const auto first = fo4::forms::duplicate_placed_reference(
      patch, env, fo4::FormKey::parse("000811:Base.esm"), {});
  ASSERT_EQ(first.status, fo4::forms::DuplicateStatus::duplicated);
  const auto second = fo4::forms::duplicate_placed_reference(patch, env, first.new_reference, {});

  EXPECT_EQ(second.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_FALSE(second.new_reference == first.new_reference);
  EXPECT_TRUE(has_reference(patch, cell, second.new_reference));
}

TEST_F(CellEditTest, DuplicateOfRelocatedOverrideStaysInPatchCell) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  const auto target_cell = fo4::FormKey::parse("000803:Base.esm");
  auto patch = empty_edit();

  fo4::forms::PlacedReferenceEdit edit;
  edit.transform = fo4::forms::PositionRotation{.x = 8292.0f, .y = 8292.0f};
  ASSERT_EQ(fo4::forms::edit_placed_reference(patch, env, reference, edit).status,
            fo4::forms::PlacedReferenceEditStatus::edited);

  const auto result = fo4::forms::duplicate_placed_reference(patch, env, reference, {});

  ASSERT_EQ(result.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_TRUE(has_reference(patch, target_cell, result.new_reference));
}

TEST_F(CellEditTest, DuplicateAppliesOffset) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  const auto cell = fo4::FormKey::parse("000802:Base.esm");
  auto patch = empty_edit();

  fo4::forms::DuplicateOptions options;
  options.offset.x = 4000.0f;
  options.offset.z = 5.0f;
  options.offset.rz = 90.0f;
  const auto result = fo4::forms::duplicate_placed_reference(patch, env, reference, options);

  ASSERT_EQ(result.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_TRUE(has_reference(patch, cell, result.new_reference));
  const auto* copy = fo4::find_record(patch, result.new_reference);
  ASSERT_NE(copy, nullptr);
  const auto view = fo4::forms::decode_placed_reference(patch, *copy);
  ASSERT_TRUE(view.has_value());
  EXPECT_FLOAT_EQ(view->transform.x, 8196.0f);
  EXPECT_FLOAT_EQ(view->transform.y, 8292.0f);
  EXPECT_FLOAT_EQ(view->transform.z, 5.0f);
  EXPECT_FLOAT_EQ(view->transform.rz, 90.0f);
}

TEST_F(CellEditTest, DuplicateKeepsCellContainmentPersistentVsTemporary) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto cell = fo4::FormKey::parse("000802:Base.esm");
  auto patch = empty_edit();

  const auto temporary = fo4::forms::duplicate_placed_reference(
      patch, env, fo4::FormKey::parse("000811:Base.esm"), {});
  const auto persistent = fo4::forms::duplicate_placed_reference(
      patch, env, fo4::FormKey::parse("000815:Base.esm"), {});

  ASSERT_EQ(temporary.status, fo4::forms::DuplicateStatus::duplicated);
  ASSERT_EQ(persistent.status, fo4::forms::DuplicateStatus::duplicated);
  EXPECT_TRUE(has_reference(patch, cell, temporary.new_reference));
  EXPECT_TRUE(has_reference(patch, cell, persistent.new_reference));
  const auto* temporary_copy = fo4::find_record(patch, temporary.new_reference);
  const auto* persistent_copy = fo4::find_record(patch, persistent.new_reference);
  ASSERT_NE(temporary_copy, nullptr);
  ASSERT_NE(persistent_copy, nullptr);
  EXPECT_FALSE(temporary_copy->header.flags.is_persistent());
  EXPECT_TRUE(persistent_copy->header.flags.is_persistent());
  EXPECT_EQ(bucket_type_of(patch, temporary.new_reference),
            static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
  EXPECT_EQ(bucket_type_of(patch, persistent.new_reference),
            static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
}

TEST_F(CellEditTest, DeleteLocalReferenceRemovesRecord) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto copy = fo4::forms::duplicate_placed_reference(
      patch, env, fo4::FormKey::parse("000811:Base.esm"), {});
  ASSERT_EQ(copy.status, fo4::forms::DuplicateStatus::duplicated);

  const auto result = fo4::forms::delete_placed_reference(patch, env, copy.new_reference);

  EXPECT_EQ(result.status, fo4::forms::DeleteStatus::deleted);
  EXPECT_EQ(fo4::find_record(patch, copy.new_reference), nullptr);
}

TEST_F(CellEditTest, DeleteReferencedLocalReferenceReportsReferenced) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto copy = fo4::forms::duplicate_placed_reference(
      patch, env, fo4::FormKey::parse("000811:Base.esm"), {});
  ASSERT_EQ(copy.status, fo4::forms::DuplicateStatus::duplicated);
  fo4::forms::PlacedReferenceEdit edit;
  edit.location_reference = std::optional<fo4::FormKey>{copy.new_reference};
  ASSERT_EQ(fo4::forms::edit_placed_reference(patch, env, fo4::FormKey::parse("000811:Base.esm"), edit).status,
            fo4::forms::PlacedReferenceEditStatus::edited);

  const auto result = fo4::forms::delete_placed_reference(patch, env, copy.new_reference);

  EXPECT_EQ(result.status, fo4::forms::DeleteStatus::referenced);
  EXPECT_NE(fo4::find_record(patch, copy.new_reference), nullptr);
}

TEST_F(CellEditTest, DeleteMasterReferenceWritesDeletedOverrideKeepingNameOnly) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  auto patch = empty_edit();

  EXPECT_EQ(fo4::forms::delete_placed_reference(patch, env, reference).status,
            fo4::forms::DeleteStatus::marked_deleted);

  const auto* record = fo4::find_record(patch, reference);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_deleted());
  EXPECT_TRUE(has_subrecord(*record, "NAME"));
  EXPECT_FALSE(has_subrecord(*record, "DATA"));
  EXPECT_FALSE(has_subrecord(*record, "EDID"));
  EXPECT_EQ(fo4::forms::delete_placed_reference(patch, env, reference).status,
            fo4::forms::DeleteStatus::already_deleted);
}

TEST_F(CellEditTest, DuplicateOfMissingReferenceIsRefusedWithoutChangingPatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::duplicate_placed_reference(patch, env, fo4::FormKey::parse("000999:Base.esm"), {}).status,
            fo4::forms::DuplicateStatus::reference_missing);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, DuplicateOfDeletedWinnerIsRefusedWithoutChangingPatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::duplicate_placed_reference(patch, env, fo4::FormKey::parse("000813:Base.esm"), {}).status,
            fo4::forms::DuplicateStatus::reference_deleted);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, DuplicateOfDeletedOverrideStubIsRefusedInsteadOfMalformed) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  auto patch = empty_edit();
  ASSERT_EQ(fo4::forms::delete_placed_reference(patch, env, reference).status,
            fo4::forms::DeleteStatus::marked_deleted);
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::duplicate_placed_reference(patch, env, reference, {}).status,
            fo4::forms::DuplicateStatus::reference_deleted);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, DeleteOfMissingReferenceIsRefusedWithoutChangingPatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::delete_placed_reference(patch, env, fo4::FormKey::parse("000999:Base.esm")).status,
            fo4::forms::DeleteStatus::reference_missing);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, DeleteOfMasterDeletedReferenceReportsAlreadyDeletedWithoutChangingPatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);

  EXPECT_EQ(fo4::forms::delete_placed_reference(patch, env, fo4::FormKey::parse("000813:Base.esm")).status,
            fo4::forms::DeleteStatus::already_deleted);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, EditPlacedReferenceAssignsAndClearsLayerAndListsIt) {
  const auto env = base_and_targets(dir_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  const auto layer = fo4::FormKey::parse("000908:Targets.esm");
  auto patch = props_patch();

  fo4::forms::PlacedReferenceEdit assign;
  assign.layer = std::optional<fo4::FormKey>{layer};
  EXPECT_EQ(fo4::forms::edit_placed_reference(patch, env, reference, assign).status,
            fo4::forms::PlacedReferenceEditStatus::edited);
  const auto* record = fo4::find_record(patch, reference);
  ASSERT_NE(record, nullptr);
  const auto* xlyr = subrecord_of(*record, "XLYR");
  ASSERT_NE(xlyr, nullptr);
  EXPECT_EQ(xlyr->data.size(), 4u);

  const auto reread = reread_patched(dir_, patch);
  const auto listing = fo4::env::list_cell_references(reread, fo4::FormKey::parse("000802:Base.esm"));
  const auto found = std::find_if(listing.references.begin(), listing.references.end(),
                                  [&](const auto& item) { return item.key == reference; });
  ASSERT_NE(found, listing.references.end());
  ASSERT_TRUE(found->layer.has_value());
  EXPECT_EQ(*found->layer, layer);

  fo4::forms::PlacedReferenceEdit clear;
  clear.layer = std::optional<fo4::FormKey>{};
  EXPECT_EQ(fo4::forms::edit_placed_reference(patch, env, reference, clear).status,
            fo4::forms::PlacedReferenceEditStatus::edited);
  EXPECT_FALSE(has_subrecord(*fo4::find_record(patch, reference), "XLYR"));
}

TEST_F(CellEditTest, EditPlacedReferenceRefusesLayerThatIsNotALayerRecord) {
  const auto env = base_and_targets(dir_);
  const auto reference = fo4::FormKey::parse("000811:Base.esm");
  auto patch = props_patch();
  const auto before = fo4::write_plugin(patch);
  fo4::forms::PlacedReferenceEdit edit;
  edit.layer = std::optional<fo4::FormKey>{fo4::FormKey::parse("000905:Targets.esm")};
  EXPECT_THROW(fo4::forms::edit_placed_reference(patch, env, reference, edit), fo4::forms::PlacedReferenceError);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, SplineFollowsTheEndsItIsConnectedTo) {
  namespace f = fo4::forms;
  auto xbsd = floats({0.25f, 3.0f, 10.0f, 0.0f, 0.0f});
  xbsd.push_back(std::byte{1});
  const auto refs = grp(0x830, 6, {grp(0x830, 9,
      {rec("REFR", 0x831, {{"NAME", bytes_of({0x820})}, {"DATA", floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}),
       rec("REFR", 0x832, {{"NAME", bytes_of({0x820})}, {"DATA", floats({200.0f, 0.0f, 100.0f, 0.0f, 0.0f, 0.0f})}}),
       rec("REFR", 0x833, {{"NAME", bytes_of({0x821})}, {"DATA", floats({50.0f, 50.0f, 50.0f, 0.0f, 0.0f, 0.5f})},
                           {"XBSD", xbsd}}),
       rec("REFR", 0x834, {{"NAME", bytes_of({0x820})}}, 0x20)})});
  const auto cell = rec("CELL", 0x830, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"XCLL", lighting_bytes(72)}});
  dir_.write("Wires.esm", make_plugin({}, {top("CELL", {cell, refs})}), 2);
  const auto env = load_plugins(dir_, {"Wires.esm"});
  auto patch = fo4::read_plugin(make_plugin({"Wires.esm"}, {}), "Edit.esp");
  const auto start = fo4::FormKey::parse("000831:Wires.esm");
  const auto end = fo4::FormKey::parse("000832:Wires.esm");
  const auto spline = fo4::FormKey::parse("000833:Wires.esm");

  const auto where = [&](const fo4::FormKey& key) { return f::decode_placed_reference(patch, *fo4::find_record(patch, key))->transform; };
  const auto spline_data = [&] {
    const auto& data = subrecord_of(*fo4::find_record(patch, spline), "XBSD")->data;
    std::array<float, 5> out{};
    std::memcpy(out.data(), data.data(), sizeof(out));
    return std::pair{out, std::to_integer<int>(data[20])};
  };
  const auto back_links = [&](const fo4::FormKey& key) {
    std::vector<std::uint32_t> out;
    for (const auto& sub : fo4::find_record(patch, key)->subrecords) {
      if (sub.signature != fo4::Signature::from_string("XPLK")) continue;
      EXPECT_EQ(sub.data.size(), 8u);
      std::uint32_t raw = 0;
      std::memcpy(&raw, sub.data.data(), 4);
      out.push_back(raw);
    }
    return out;
  };

  f::PlacedReferenceEdit link;
  link.fields.push_back({"splineConnections", {{"XPLK", {start.to_string(), 0.0}}, {"XPLK", {end.to_string(), 0.0}}}});
  ASSERT_EQ(f::edit_placed_reference(patch, env, spline, link).status, f::PlacedReferenceEditStatus::edited);
  auto placed = where(spline);
  EXPECT_FLOAT_EQ(placed.x, 100.0f);
  EXPECT_FLOAT_EQ(placed.y, 0.0f);
  EXPECT_FLOAT_EQ(placed.z, 50.0f);
  EXPECT_FLOAT_EQ(placed.rz, 0.0f);
  auto [values, wind] = spline_data();
  EXPECT_EQ(values, (std::array<float, 5>{0.25f, 3.0f, 100.0f, 0.0f, 50.0f}));
  EXPECT_EQ(wind, 1);
  EXPECT_EQ(back_links(start), std::vector<std::uint32_t>{0x833u});
  EXPECT_EQ(back_links(end), std::vector<std::uint32_t>{0x833u});
  EXPECT_EQ(back_links(spline), (std::vector<std::uint32_t>{0x831u, 0x832u}));
  dir_.write("Readback.esp", fo4::write_plugin(patch), 3);
  const auto reread = load_plugins(dir_, {"Wires.esm", "Readback.esp"});
  const auto listed = fo4::env::list_cell_references(reread, fo4::FormKey::parse("000830:Wires.esm"));
  ASSERT_EQ(listed.references.size(), 3u);
  EXPECT_EQ(listed.references[0].spline_connections, std::vector<fo4::FormKey>{spline});
  EXPECT_EQ(listed.references[2].spline_connections, (std::vector<fo4::FormKey>{start, end}));
  EXPECT_EQ(listed.references[1].spline_connections, std::vector<fo4::FormKey>{spline});

  f::PlacedReferenceEdit move_end;
  move_end.transform = f::PositionRotation{.x = 200.0f, .y = 100.0f, .z = 100.0f};
  const auto moved_end = f::edit_placed_reference(patch, env, end, move_end);
  ASSERT_EQ(moved_end.status, f::PlacedReferenceEditStatus::edited);
  EXPECT_TRUE(moved_end.message.empty());
  placed = where(spline);
  EXPECT_FLOAT_EQ(placed.y, 50.0f);
  EXPECT_EQ(spline_data().first, (std::array<float, 5>{0.25f, 3.0f, 100.0f, 50.0f, 50.0f}));

  ASSERT_EQ(f::edit_placed_reference(patch, env, spline, link).status, f::PlacedReferenceEditStatus::edited);
  EXPECT_EQ(back_links(start), std::vector<std::uint32_t>{0x833u});

  f::PlacedReferenceEdit move_spline;
  move_spline.transform = f::PositionRotation{.z = 500.0f};
  ASSERT_EQ(f::edit_placed_reference(patch, env, spline, move_spline).status, f::PlacedReferenceEditStatus::edited);
  EXPECT_FLOAT_EQ(where(spline).z, 500.0f);
  EXPECT_FLOAT_EQ(where(end).y, 100.0f);

  const auto before = fo4::write_plugin(patch);
  f::PlacedReferenceEdit self;
  self.fields.push_back({"splineConnections", {{"XPLK", {spline.to_string(), 0.0}}}});
  EXPECT_THROW(f::edit_placed_reference(patch, env, spline, self), f::PlacedReferenceError);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);

  f::PlacedReferenceEdit deleted_end;
  deleted_end.fields.push_back({"splineConnections", {{"XPLK", {start.to_string(), 0.0}}, {"XPLK", {"000834:Wires.esm", 0.0}}}});
  EXPECT_THROW(f::edit_placed_reference(patch, env, spline, deleted_end), f::PlacedReferenceError);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}

TEST_F(CellEditTest, MovingASplineEndLeavesTheSplineUnfittedWhenItsPartnerIsUnusable) {
  namespace f = fo4::forms;
  auto xbsd = floats({0.25f, 3.0f, 10.0f, 0.0f, 0.0f});
  xbsd.push_back(std::byte{1});
  const auto spline_record = [&](std::uint32_t partner) {
    return rec("REFR", 0x833, {{"NAME", bytes_of({0x821})}, {"DATA", floats({50.0f, 50.0f, 50.0f, 0.0f, 0.0f, 0.0f})},
                               {"XBSD", xbsd}, {"XPLK", bytes_of({0x831, 0})}, {"XPLK", bytes_of({partner, 0})}});
  };
  const auto refs = grp(0x830, 6, {grp(0x830, 9,
      {rec("REFR", 0x831, {{"NAME", bytes_of({0x820})}, {"DATA", floats({0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f})},
                           {"XPLK", bytes_of({0x833, 0})}, {"XPLK", bytes_of({0x836, 0})}}),
       spline_record(0x834),
       rec("REFR", 0x834, {{"NAME", bytes_of({0x820})}, {"XPLK", bytes_of({0x833, 0})}}, 0x20),
       rec("REFR", 0x835, {{"NAME", bytes_of({0x820})}, {"XPLK", bytes_of({0x833, 0})}}),
       rec("REFR", 0x836, {{"NAME", bytes_of({0x821})}, {"DATA", floats({50.0f, 50.0f, 50.0f, 0.0f, 0.0f, 0.0f})},
                           {"XBSD", xbsd}, {"XPLK", bytes_of({0x831, 0})}, {"XPLK", bytes_of({0x835, 0})}})})});
  const auto cell = rec("CELL", 0x830, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"XCLL", lighting_bytes(72)}});
  dir_.write("Wires.esm", make_plugin({}, {top("CELL", {cell, refs})}), 2);
  const auto env = load_plugins(dir_, {"Wires.esm"});
  auto patch = fo4::read_plugin(make_plugin({"Wires.esm"}, {}), "Edit.esp");
  const auto start = fo4::FormKey::parse("000831:Wires.esm");
  const auto deleted_spline = fo4::FormKey::parse("000833:Wires.esm");
  const auto unreadable_spline = fo4::FormKey::parse("000836:Wires.esm");

  f::PlacedReferenceEdit move_start;
  move_start.transform = f::PositionRotation{.x = 10.0f, .y = 20.0f, .z = 30.0f};
  f::PlacedReferenceEditResult moved;
  ASSERT_NO_THROW(moved = f::edit_placed_reference(patch, env, start, move_start));
  EXPECT_EQ(moved.status, f::PlacedReferenceEditStatus::edited);
  EXPECT_NE(moved.message.find("spline 000833:Wires.esm was left unfitted"), std::string::npos);
  EXPECT_NE(moved.message.find("000834:Wires.esm is deleted"), std::string::npos);
  EXPECT_NE(moved.message.find("spline 000836:Wires.esm was left unfitted"), std::string::npos);
  EXPECT_NE(moved.message.find("000835:Wires.esm has no readable position"), std::string::npos);
  const auto placed = f::decode_placed_reference(patch, *fo4::find_record(patch, start))->transform;
  EXPECT_FLOAT_EQ(placed.x, 10.0f);
  EXPECT_FLOAT_EQ(placed.y, 20.0f);
  EXPECT_FLOAT_EQ(placed.z, 30.0f);
  EXPECT_EQ(fo4::find_record(patch, deleted_spline), nullptr);
  EXPECT_EQ(fo4::find_record(patch, unreadable_spline), nullptr);
}
