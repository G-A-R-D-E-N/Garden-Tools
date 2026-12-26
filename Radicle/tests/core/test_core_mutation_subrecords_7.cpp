#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_duplicate_formid.h"
#include "fo4/checks/plugin_validation.hpp"
namespace sec_test_edit_history {
namespace {
std::vector<std::byte> plugin_with_worldspace() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
fo4::Plugin marked_plugin(std::uint8_t marker, std::size_t payload_size) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "History.esp");
  plugin.tes4.subrecords.push_back(fo4::Subrecord{
      .signature = fo4::Signature::from_string("TST1"),
      .data = std::vector<std::byte>(payload_size, std::byte{marker}),
  });
  return plugin;
}
std::uint8_t marker_of(const fo4::Plugin& plugin) {
  return std::to_integer<std::uint8_t>(plugin.tes4.subrecords.back().data.front());
}
}  // namespace
TEST(EditHistory, RefusesASnapshotFromADifferentPlugin) {
  fo4::PluginEditHistory history;
  history.record(marked_plugin(1, 1));
  auto other = fo4::read_plugin(plugin_with_worldspace(), "Other.esp");
  other.tes4.subrecords.push_back(fo4::Subrecord{
      .signature = fo4::Signature::from_string("TST1"),
      .data = std::vector<std::byte>(1, std::byte{2}),
  });
  EXPECT_THROW((void)history.undo(other), std::invalid_argument);
  EXPECT_THROW(history.record(other), std::invalid_argument);
  EXPECT_EQ(history.undo_count(), 1u);
}
TEST(EditHistory, ByteBudgetCountsSnapshotStructureNotOnlyPayloads) {
  fo4::PluginEditHistory history(8 * 1024);
  const auto crowded = [] {
    auto plugin = fo4::read_plugin(plugin_with_worldspace(), "History.esp");
    const fo4::Subrecord empty{
        .signature = fo4::Signature::from_string("TST1"),
        .data = {},
    };
    plugin.tes4.subrecords.reserve(2000);
    for (int index = 0; index < 2000; ++index) plugin.tes4.subrecords.push_back(empty);
    return plugin;
  };
  history.record(crowded());
  history.record(crowded());
  EXPECT_EQ(history.undo_count(), 1u);
}
TEST(EditHistory, UndoRestoresTheSnapshotAndRedoReapplies) {
  fo4::PluginEditHistory history;
  history.record(marked_plugin(1, 1));
  const auto restored = history.undo(marked_plugin(2, 1));
  ASSERT_TRUE(restored.has_value());
  EXPECT_EQ(marker_of(*restored), 1);
  EXPECT_EQ(history.undo_count(), 0u);
  EXPECT_EQ(history.redo_count(), 1u);
  const auto reapplied = history.redo(*restored);
  ASSERT_TRUE(reapplied.has_value());
  EXPECT_EQ(marker_of(*reapplied), 2);
  EXPECT_EQ(history.undo_count(), 1u);
  EXPECT_EQ(history.redo_count(), 0u);
}
TEST(EditHistory, RecordClearsRedoSoAStaleRedoCannotReplaceANewEdit) {
  fo4::PluginEditHistory history;
  history.record(marked_plugin(1, 1));
  const auto undone = history.undo(marked_plugin(2, 1));
  ASSERT_TRUE(undone.has_value());
  EXPECT_EQ(history.redo_count(), 1u);
  history.record(marked_plugin(3, 1));
  EXPECT_EQ(history.redo_count(), 0u);
  EXPECT_FALSE(history.redo(marked_plugin(4, 1)).has_value());
}
TEST(EditHistory, CapDropsTheOldestEntry) {
  fo4::PluginEditHistory history;
  for (std::uint8_t marker = 1; marker <= 51; ++marker) {
    history.record(marked_plugin(marker, 1));
  }
  EXPECT_EQ(history.undo_count(), 50u);
  fo4::Plugin current = marked_plugin(52, 1);
  for (std::size_t step = 0; step < 50; ++step) {
    auto previous = history.undo(current);
    ASSERT_TRUE(previous.has_value());
    current = std::move(*previous);
  }
  EXPECT_EQ(marker_of(current), 2);
  EXPECT_FALSE(history.undo(current).has_value());
}
TEST(EditHistory, ByteBudgetDropsOldestFirst) {
  fo4::PluginEditHistory probe;
  probe.record(marked_plugin(1, 1000));
  const auto per_snapshot = probe.undo_bytes();
  ASSERT_GT(per_snapshot, 1000u);
  fo4::PluginEditHistory history{per_snapshot * 2 + per_snapshot / 2};
  history.record(marked_plugin(1, 1000));
  history.record(marked_plugin(2, 1000));
  EXPECT_EQ(history.undo_count(), 2u);
  history.record(marked_plugin(3, 1000));
  EXPECT_EQ(history.undo_count(), 2u);
  const auto newest = history.undo(marked_plugin(4, 1000));
  ASSERT_TRUE(newest.has_value());
  EXPECT_EQ(marker_of(*newest), 3);
  const auto older = history.undo(*newest);
  ASSERT_TRUE(older.has_value());
  EXPECT_EQ(marker_of(*older), 2);
  EXPECT_FALSE(history.undo(*older).has_value());
}
TEST(EditHistory, ByteBudgetKeepsTheNewestEntryWhenOneSnapshotExceedsTheBudget) {
  fo4::PluginEditHistory history{10};
  history.record(marked_plugin(1, 1000));
  history.record(marked_plugin(2, 1000));
  EXPECT_EQ(history.undo_count(), 1u);
  const auto undone = history.undo(marked_plugin(3, 1000));
  ASSERT_TRUE(undone.has_value());
  EXPECT_EQ(marker_of(*undone), 2);
}
TEST(EditHistory, RedoEnforcesTheByteBudgetForAGrownCurrent) {
  fo4::PluginEditHistory history{2500};
  history.record(marked_plugin(1, 1000));
  history.record(marked_plugin(2, 1000));
  const auto undone = history.undo(marked_plugin(3, 1000));
  ASSERT_TRUE(undone.has_value());
  EXPECT_EQ(marker_of(*undone), 2);
  const auto redone = history.redo(marked_plugin(4, 2000));
  ASSERT_TRUE(redone.has_value());
  EXPECT_EQ(marker_of(*redone), 3);
  EXPECT_EQ(history.undo_count(), 1u);
  const auto older = history.undo(*redone);
  ASSERT_TRUE(older.has_value());
  EXPECT_EQ(marker_of(*older), 4);
  EXPECT_FALSE(history.undo(*older).has_value());
}
TEST(EditHistory, UndoOnEmptyReturnsNullopt) {
  fo4::PluginEditHistory history;
  const auto revision = history.revision();
  EXPECT_FALSE(history.undo(marked_plugin(1, 1)).has_value());
  EXPECT_FALSE(history.redo(marked_plugin(1, 1)).has_value());
  EXPECT_EQ(history.revision(), revision);
  EXPECT_EQ(history.undo_count(), 0u);
  EXPECT_EQ(history.redo_count(), 0u);
}
TEST(EditHistory, EditThenUndoRoundTripsAPlacedReferenceMove) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto cell = fo4::forms::create_exterior_cell(
      plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world,
          .x = 0,
          .y = 0,
          .editor_id = std::nullopt,
      });
  const auto ref = fo4::forms::create_placed_reference(
      plugin,
      fo4::forms::PlacedReferenceCreation{
          .cell = cell,
          .base = base,
          .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f},
          .persistent = false,
      });
  fo4::PluginEditHistory history;
  history.record(plugin);
  ASSERT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4000.0f, .y = 4095.0f, .z = 30.0f}),
            fo4::forms::PlacedReferenceMoveStatus::moved);
  const auto undone = history.undo(plugin);
  ASSERT_TRUE(undone.has_value());
  plugin = *undone;
  const auto restored_refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(restored_refs.size(), 1u);
  EXPECT_FLOAT_EQ(restored_refs[0].transform.x, 10.0f);
  EXPECT_FLOAT_EQ(restored_refs[0].transform.y, 20.0f);
  const auto redone = history.redo(plugin);
  ASSERT_TRUE(redone.has_value());
  plugin = *redone;
  const auto moved_refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(moved_refs.size(), 1u);
  EXPECT_FLOAT_EQ(moved_refs[0].transform.x, 4000.0f);
  EXPECT_FLOAT_EQ(moved_refs[0].transform.y, 4095.0f);
}
namespace {
using namespace fo4::test::envnode;
using PluginHandle = std::unique_ptr<radicle_plugin, void (*)(radicle_plugin*)>;
using HistoryHandle = std::unique_ptr<radicle_edit_history, void (*)(radicle_edit_history*)>;
std::vector<std::byte> history_base() {
  const auto merged = rec("CELL", 0x804, {{"EDID", zstring("Merged")}, {"DATA", {std::byte{0x01}, std::byte{0}}}});
  const auto refs = grp(0x804, 6,
                        {grp(0x804, 9,
                             {rec("REFR", 0x2001,
                                  {{"NAME", bytes_of({0x2100})},
                                   {"DATA", floats({10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f})}})})});
  const auto stat = rec("STAT", 0x2100, {{"EDID", zstring("TableStat")}});
  return make_plugin({}, {top("CELL", {grp(0, 2, {grp(0, 3, {merged, refs})})}), top("STAT", {stat})});
}
std::vector<std::byte> history_patch() {
  const auto merged = rec("CELL", 0x804, {{"EDID", zstring("Merged")}, {"DATA", {std::byte{0x01}, std::byte{0}}}});
  return make_plugin({"Base.esp"}, {top("CELL", {grp(0, 2, {grp(0, 3, {merged})})})});
}
void write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
std::string utf8_text(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}
std::vector<std::uint8_t> patch_bytes(const radicle_plugin* patch) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(patch, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::uint8_t> copy(bytes, bytes + size);
  radicle_free_bytes(bytes);
  return copy;
}
class CellEditAbi : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_cell_edit_abi_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    write_file(root_ / "Base.esp", history_base());
    write_file(root_ / "Patch.esp", history_patch());
    const auto base = utf8_text(root_ / "Base.esp");
    const auto patch = utf8_text(root_ / "Patch.esp");
    const char* raw[] = {base.c_str(), patch.c_str()};
    ASSERT_EQ(radicle_env_load(raw, 2, &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }
  void TearDown() override {
    if (env_ != nullptr) radicle_env_destroy(env_);
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  void open_patch(PluginHandle& handle) {
    radicle_plugin* patch = nullptr;
    ASSERT_EQ(radicle_plugin_read_file(utf8_text(root_ / "Patch.esp").c_str(), &patch), RADICLE_STATUS_OK)
        << radicle_last_error();
    handle.reset(patch);
  }
  void open_history(HistoryHandle& handle) {
    radicle_edit_history* history = nullptr;
    ASSERT_EQ(radicle_plugin_history_create(&history), RADICLE_STATUS_OK) << radicle_last_error();
    handle.reset(history);
  }
  void edit_reference(radicle_plugin* patch) {
    radicle_placed_edit edit{};
    edit.has_transform = 1;
    edit.position[0] = 11.0f;
    edit.position[1] = 21.0f;
    edit.position[2] = 31.0f;
    radicle_placed_edit_result result{};
    ASSERT_EQ(radicle_plugin_edit_placed_reference(patch, env_, {"Base.esp", 0x2001}, &edit, &result),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    ASSERT_EQ(result.status, RADICLE_PLACED_EDIT_EDITED);
  }
  std::uint64_t revision_of(const radicle_edit_history* history) {
    std::uint64_t value = 0;
    EXPECT_EQ(radicle_plugin_history_revision(history, &value), RADICLE_STATUS_OK) << radicle_last_error();
    return value;
  }
  std::size_t undo_count_of(const radicle_edit_history* history) {
    std::size_t value = 0;
    EXPECT_EQ(radicle_plugin_history_undo_count(history, &value), RADICLE_STATUS_OK) << radicle_last_error();
    return value;
  }
  std::size_t redo_count_of(const radicle_edit_history* history) {
    std::size_t value = 0;
    EXPECT_EQ(radicle_plugin_history_redo_count(history, &value), RADICLE_STATUS_OK) << radicle_last_error();
    return value;
  }
  std::filesystem::path root_;
  radicle_env* env_{nullptr};
};
}  // namespace
TEST_F(CellEditAbi, HistoryUndoRestoresPatchBytesExactly) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  const auto before = patch_bytes(patch.get());
  ASSERT_EQ(radicle_plugin_history_record(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  edit_reference(patch.get());
  ASSERT_NE(patch_bytes(patch.get()), before);
  ASSERT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(patch_bytes(patch.get()), before);
}
TEST_F(CellEditAbi, HistoryRedoReappliesTheEditedBytes) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  const auto before = patch_bytes(patch.get());
  ASSERT_EQ(radicle_plugin_history_record(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  edit_reference(patch.get());
  const auto edited = patch_bytes(patch.get());
  ASSERT_NE(edited, before);
  ASSERT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(patch_bytes(patch.get()), before);
  ASSERT_EQ(radicle_plugin_history_redo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(patch_bytes(patch.get()), edited);
}
TEST_F(CellEditAbi, HistoryCountsAndRevisionFollowEachStep) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  const auto start = revision_of(history.get());
  EXPECT_EQ(undo_count_of(history.get()), 0u);
  EXPECT_EQ(redo_count_of(history.get()), 0u);
  ASSERT_EQ(radicle_plugin_history_record(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto recorded = revision_of(history.get());
  EXPECT_GT(recorded, start);
  EXPECT_EQ(undo_count_of(history.get()), 1u);
  edit_reference(patch.get());
  ASSERT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto undone = revision_of(history.get());
  EXPECT_GT(undone, recorded);
  EXPECT_EQ(undo_count_of(history.get()), 0u);
  EXPECT_EQ(redo_count_of(history.get()), 1u);
  ASSERT_EQ(radicle_plugin_history_redo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_GT(revision_of(history.get()), undone);
  EXPECT_EQ(undo_count_of(history.get()), 1u);
  EXPECT_EQ(redo_count_of(history.get()), 0u);
  ASSERT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_history_record(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(undo_count_of(history.get()), 1u);
  EXPECT_EQ(redo_count_of(history.get()), 0u);
}
TEST_F(CellEditAbi, HistoryRefusesUndoAndRedoOnEmptyStackAndLeavesPatchUntouched) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  const auto before = patch_bytes(patch.get());
  const auto start = revision_of(history.get());
  EXPECT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_STRNE(radicle_last_error(), "");
  EXPECT_EQ(radicle_plugin_history_redo(history.get(), patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(patch_bytes(patch.get()), before);
  EXPECT_EQ(revision_of(history.get()), start);
  EXPECT_EQ(undo_count_of(history.get()), 0u);
  EXPECT_EQ(redo_count_of(history.get()), 0u);
}
TEST_F(CellEditAbi, HistoryCapsUndoAtFiftyEntries) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  for (int step = 0; step < 51; ++step) {
    ASSERT_EQ(radicle_plugin_history_record(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  }
  EXPECT_EQ(undo_count_of(history.get()), 50u);
  for (int step = 0; step < 50; ++step) {
    ASSERT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_OK) << radicle_last_error();
  }
  EXPECT_EQ(radicle_plugin_history_undo(history.get(), patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(CellEditAbi, HistoryNullArgumentsAreInvalidArgument) {
  PluginHandle patch(nullptr, &radicle_plugin_destroy);
  open_patch(patch);
  HistoryHandle history(nullptr, &radicle_plugin_history_destroy);
  open_history(history);
  EXPECT_EQ(radicle_plugin_history_create(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_record(nullptr, patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_record(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_undo(nullptr, patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_undo(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_redo(nullptr, patch.get()), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_redo(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  std::size_t count = 0;
  EXPECT_EQ(radicle_plugin_history_undo_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_undo_count(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_redo_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_redo_count(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  std::uint64_t revision = 0;
  EXPECT_EQ(radicle_plugin_history_revision(nullptr, &revision), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_history_revision(history.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace sec_test_edit_history
namespace sec_test_duplicate_formid {
namespace {
void append_u32_le(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
}
void append_sig(std::vector<std::byte>& out, const char (&sig)[5]) {
  for (std::size_t i = 0; i < 4; ++i) {
    out.push_back(static_cast<std::byte>(sig[i]));
  }
}
void append_record(std::vector<std::byte>& out,
                   const char (&sig)[5],
                   std::uint32_t form_id,
                   std::size_t payload_size = 0) {
  append_sig(out, sig);
  append_u32_le(out, static_cast<std::uint32_t>(payload_size));
  append_u32_le(out, 0u);
  append_u32_le(out, form_id);
  append_u32_le(out, 0u);
  append_u32_le(out, 0u);
  for (std::size_t i = 0; i < payload_size; ++i) {
    out.push_back(std::byte{0});
  }
}
std::vector<std::byte> wrap_grup(const std::vector<std::byte>& inner, const char (&label)[5] = "KYWD") {
  std::vector<std::byte> out;
  out.reserve(24 + inner.size());
  append_sig(out, "GRUP");
  append_u32_le(out, static_cast<std::uint32_t>(24 + inner.size()));
  append_sig(out, label);
  append_u32_le(out, 0u);
  append_u32_le(out, 0u);
  append_u32_le(out, 0u);
  out.insert(out.end(), inner.begin(), inner.end());
  return out;
}
std::vector<std::byte> build_plugin(const std::vector<std::byte>& body) {
  std::vector<std::byte> out;
  append_record(out, "TES4", 0u, 0u);
  out.insert(out.end(), body.begin(), body.end());
  return out;
}
struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const char* name) {
    path = std::filesystem::temp_directory_path() /
           ("radicle_dup_test_" + std::string(name) + "_" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(path);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};
void write_bytes(const std::filesystem::path& file, const std::vector<std::byte>& data) {
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(out.is_open());
  if (!data.empty()) {
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  ASSERT_TRUE(out.good());
}
TEST(DuplicateFormIdTests, DetectsDuplicateFormIdsInPluginBytesAndFile) {
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000800u);
  append_record(body, "KYWD", 0x00000800u);
  const auto bytes = build_plugin(wrap_grup(body));
  const auto mem_result = fo4::scan_duplicate_form_ids(bytes);
  EXPECT_FALSE(mem_result.error.has_value());
  ASSERT_EQ(mem_result.duplicates.size(), 1u);
  EXPECT_EQ(mem_result.duplicates[0].raw_form_id, 0x00000800u);
  EXPECT_EQ(mem_result.duplicates[0].count, 2u);
  EXPECT_EQ(mem_result.duplicates[0].record_types, (std::vector<std::string>{"KYWD", "KYWD"}));
  TempDir dir("detect");
  const auto file = dir.path / "dup.esp";
  write_bytes(file, bytes);
  const auto file_result = fo4::scan_duplicate_form_ids_file(file);
  EXPECT_FALSE(file_result.error.has_value());
  ASSERT_EQ(file_result.duplicates.size(), 1u);
  EXPECT_EQ(file_result.duplicates[0].raw_form_id, 0x00000800u);
}
TEST(DuplicateFormIdTests, SkipsTes4HeaderAndDetectsDuplicateZeroFormIdsOutsideTes4) {
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000000u);
  append_record(body, "BOOK", 0x00000000u);
  const auto bytes = build_plugin(body);
  const auto result = fo4::scan_duplicate_form_ids(bytes);
  EXPECT_FALSE(result.error.has_value());
  ASSERT_EQ(result.duplicates.size(), 1u);
  EXPECT_EQ(result.duplicates[0].raw_form_id, 0x00000000u);
  EXPECT_EQ(result.duplicates[0].count, 2u);
  EXPECT_EQ(result.duplicates[0].record_types, (std::vector<std::string>{"KYWD", "BOOK"}));
}
TEST(DuplicateFormIdTests, RejectsExcessiveGrupNesting) {
  std::vector<std::byte> nested;
  for (int i = 0; i < 130; ++i) {
    nested = wrap_grup(nested);
  }
  const auto bytes = build_plugin(nested);
  const auto result = fo4::scan_duplicate_form_ids(bytes);
  ASSERT_TRUE(result.error.has_value());
  EXPECT_NE(result.error->find("nesting"), std::string::npos);
  EXPECT_FALSE(result.is_io_error);
  EXPECT_TRUE(result.duplicates.empty());
}
TEST(DuplicateFormIdTests, CachesParseErrorForBrokenPlugin) {
  TempDir dir("broken");
  const auto file = dir.path / "broken.esp";
  const std::vector<std::byte> broken{
      std::byte{'b'}, std::byte{'r'}, std::byte{'o'}, std::byte{'k'}, std::byte{'e'}, std::byte{'n'}};
  write_bytes(file, broken);
  fo4::DuplicateFormIdCache cache;
  const auto result = cache.scan(file);
  ASSERT_TRUE(result.error.has_value());
  EXPECT_FALSE(result.is_io_error);
  EXPECT_TRUE(result.duplicates.empty());
  const auto cached = cache.try_get_cached(file);
  ASSERT_TRUE(cached.has_value());
  EXPECT_TRUE(cached->error.has_value());
}
TEST(DuplicateFormIdTests, DoesNotCacheTransientIoErrorForMissingFile) {
  TempDir dir("missing");
  const auto file = dir.path / "missing.esp";
  fo4::DuplicateFormIdCache cache;
  const auto missing_result = cache.scan(file);
  ASSERT_TRUE(missing_result.error.has_value());
  EXPECT_TRUE(missing_result.is_io_error);
  EXPECT_FALSE(cache.try_get_cached(file).has_value());
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000801u);
  write_bytes(file, build_plugin(body));
  const auto valid_result = cache.scan(file);
  EXPECT_FALSE(valid_result.error.has_value());
  EXPECT_TRUE(valid_result.duplicates.empty());
  EXPECT_TRUE(cache.try_get_cached(file).has_value());
}
TEST(DuplicateFormIdTests, InvalidateAndRewriteWithIdenticalSizeAndTimestampRescans) {
  TempDir dir("invalidate");
  const auto file = dir.path / "rewrite.esp";
  std::vector<std::byte> dup_body;
  append_record(dup_body, "KYWD", 0x00000800u, 4);
  append_record(dup_body, "KYWD", 0x00000800u, 4);
  const auto dup_bytes = build_plugin(dup_body);
  std::vector<std::byte> clean_body;
  append_record(clean_body, "KYWD", 0x00000800u, 4);
  append_record(clean_body, "KYWD", 0x00000801u, 4);
  const auto clean_bytes = build_plugin(clean_body);
  ASSERT_EQ(dup_bytes.size(), clean_bytes.size());
  write_bytes(file, dup_bytes);
  const auto fixed_time = std::filesystem::last_write_time(file);
  fo4::DuplicateFormIdCache cache;
  const auto first = cache.scan(file);
  ASSERT_EQ(first.duplicates.size(), 1u);
  write_bytes(file, clean_bytes);
  std::filesystem::last_write_time(file, fixed_time);
  const auto stale = cache.scan(file);
  ASSERT_EQ(stale.duplicates.size(), 1u);
  cache.invalidate(file);
  EXPECT_FALSE(cache.try_get_cached(file).has_value());
  const auto rescanned = cache.scan(file);
  EXPECT_FALSE(rescanned.error.has_value());
  EXPECT_TRUE(rescanned.duplicates.empty());
}
#ifdef FO4_TEST_HOOKS
TEST(DuplicateFormIdTests, InvalidationDuringInFlightScanPreventsPublishingStaleResult) {
  TempDir dir("inflight");
  const auto file = dir.path / "inflight.esp";
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000800u);
  append_record(body, "KYWD", 0x00000800u);
  write_bytes(file, build_plugin(body));
  fo4::DuplicateFormIdCache cache;
  cache.set_before_publish_hook_for_test([&]() { cache.invalidate(file); });
  const auto result = cache.scan(file);
  ASSERT_TRUE(result.error.has_value());
  EXPECT_NE(result.error->find("invalidated"), std::string::npos);
  EXPECT_FALSE(cache.try_get_cached(file).has_value());
}
#endif
TEST(DuplicateFormIdTests, CacheKeysRespectPlatformCaseSensitivity) {
  TempDir dir("case");
  const auto upper = dir.path / "Mods" / "Same.esp";
  const auto lower = dir.path / "mods" / "Same.esp";
  std::filesystem::create_directories(upper.parent_path());
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000800u);
  append_record(body, "KYWD", 0x00000800u);
  write_bytes(upper, build_plugin(body));
  fo4::DuplicateFormIdCache cache;
  const auto res_upper = cache.scan(upper);
  ASSERT_EQ(res_upper.duplicates.size(), 1u);
#if defined(_WIN32)
  EXPECT_TRUE(cache.try_get_cached(lower).has_value());
#else
  EXPECT_FALSE(cache.try_get_cached(lower).has_value());
#endif
}
TEST(DuplicateFormIdTests, CAbiScannerRoundTripAndRevertProof) {
  std::vector<std::byte> body;
  append_record(body, "BOOK", 0x00000900u);
  append_record(body, "KYWD", 0x00000800u);
  append_record(body, "BOOK", 0x00000900u);
  append_record(body, "ALCH", 0x00000800u);
  const auto bytes = build_plugin(wrap_grup(body));
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_duplicate_formid_scan_bytes(
                reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &rows, &count),
            RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  EXPECT_STREQ(rows[0], "00000800\t2\tKYWD,ALCH");
  EXPECT_STREQ(rows[1], "00000900\t2\tBOOK,BOOK");
  radicle_free_string_array(rows, count);
  TempDir dir("cabi");
  const auto file = dir.path / "cabi.esp";
  write_bytes(file, bytes);
  radicle_duplicate_formid_scanner* scanner = nullptr;
  ASSERT_EQ(radicle_duplicate_formid_scanner_create(&scanner), RADICLE_STATUS_OK);
  ASSERT_NE(scanner, nullptr);
  rows = nullptr;
  count = 0;
  ASSERT_EQ(radicle_duplicate_formid_scanner_scan(scanner, file.string().c_str(), &rows, &count),
            RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  radicle_free_string_array(rows, count);
  ASSERT_EQ(radicle_duplicate_formid_scanner_invalidate(scanner, file.string().c_str()),
            RADICLE_STATUS_OK);
  radicle_duplicate_formid_scanner_destroy(scanner);
  const std::vector<std::byte> broken{std::byte{'b'}, std::byte{'a'}, std::byte{'d'}};
  EXPECT_EQ(radicle_duplicate_formid_scan_bytes(
                reinterpret_cast<const uint8_t*>(broken.data()), broken.size(), &rows, &count),
            RADICLE_STATUS_PARSE_ERROR);
}
std::vector<std::byte> raw_header(const char (&sig)[5], std::uint32_t size) {
  std::vector<std::byte> out;
  append_sig(out, sig);
  append_u32_le(out, size);
  for (int i = 0; i < 4; ++i) {
    append_u32_le(out, 0u);
  }
  return out;
}
std::vector<std::byte> plugin_with_tail(const std::vector<std::byte>& tail) {
  auto bytes = build_plugin({});
  bytes.insert(bytes.end(), tail.begin(), tail.end());
  return bytes;
}
std::string error_of(const std::vector<std::byte>& bytes) {
  const auto result = fo4::scan_duplicate_form_ids(bytes);
  EXPECT_TRUE(result.error.has_value());
  EXPECT_FALSE(result.is_io_error);
  EXPECT_TRUE(result.duplicates.empty());
  return result.error.value_or(std::string());
}
TEST(DuplicateFormIdTests, ThreeWayDuplicateCountsThreeWithAllTypes) {
  std::vector<std::byte> body;
  append_record(body, "KYWD", 0x00000800u);
  append_record(body, "BOOK", 0x00000800u);
  append_record(body, "ALCH", 0x00000800u);
  append_record(body, "KYWD", 0x00000801u);
  const auto result = fo4::scan_duplicate_form_ids(build_plugin(wrap_grup(body)));
  EXPECT_FALSE(result.error.has_value());
  ASSERT_EQ(result.duplicates.size(), 1u);
  EXPECT_EQ(result.duplicates[0].count, 3u);
  EXPECT_EQ(result.duplicates[0].record_types, (std::vector<std::string>{"KYWD", "BOOK", "ALCH"}));
}
TEST(DuplicateFormIdTests, MalformedGrupAndRecordSizesReportErrors) {
  EXPECT_NE(error_of(plugin_with_tail(raw_header("GRUP", 23u))).find("Invalid GRUP size"), std::string::npos);
  EXPECT_NE(error_of(plugin_with_tail(raw_header("GRUP", 0xFFFFFFFFu))).find("GRUP extends"), std::string::npos);
  EXPECT_NE(error_of(plugin_with_tail(raw_header("GRUP", 48u))).find("GRUP extends"), std::string::npos);
  EXPECT_NE(error_of(plugin_with_tail(raw_header("KYWD", 0xFFFFFFFFu))).find("Record extends"), std::string::npos);
  EXPECT_NE(error_of(plugin_with_tail(raw_header("KYWD", 8u))).find("Record extends"), std::string::npos);
  auto truncated_header = plugin_with_tail(raw_header("KYWD", 0u));
  truncated_header.resize(truncated_header.size() - 10);
  EXPECT_NE(error_of(truncated_header).find("Truncated"), std::string::npos);
  const auto grup_with_partial_header = wrap_grup({std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}});
  EXPECT_NE(error_of(plugin_with_tail(grup_with_partial_header)).find("Truncated"), std::string::npos);
}
TEST(DuplicateFormIdTests, TrailingByteIsRejectedAndEmptyInputIsClean) {
  auto bytes = build_plugin({});
  EXPECT_FALSE(fo4::scan_duplicate_form_ids(bytes).error.has_value());
  bytes.push_back(std::byte{0});
  EXPECT_NE(error_of(bytes).find("Truncated"), std::string::npos);
  const auto empty = fo4::scan_duplicate_form_ids(std::span<const std::byte>{});
  EXPECT_FALSE(empty.error.has_value());
  EXPECT_TRUE(empty.duplicates.empty());
  TempDir dir("emptyfile");
  const auto empty_file = dir.path / "empty.esp";
  write_bytes(empty_file, {});
  const auto file_result = fo4::scan_duplicate_form_ids_file(empty_file);
  EXPECT_FALSE(file_result.error.has_value());
  EXPECT_TRUE(file_result.duplicates.empty());
  const auto trailing_file = dir.path / "trailing.esp";
  write_bytes(trailing_file, bytes);
  const auto trailing = fo4::scan_duplicate_form_ids_file(trailing_file);
  ASSERT_TRUE(trailing.error.has_value());
  EXPECT_FALSE(trailing.is_io_error);
  const auto huge_file = dir.path / "huge.esp";
  write_bytes(huge_file, plugin_with_tail(raw_header("GRUP", 0xFFFFFFFFu)));
  const auto huge = fo4::scan_duplicate_form_ids_file(huge_file);
  ASSERT_TRUE(huge.error.has_value());
  EXPECT_FALSE(huge.is_io_error);
}
TEST(DuplicateFormIdTests, UnsafeSignatureBytesBecomeQuestionMarks) {
  const char tab_sig[5] = {'K', '\t', 'W', 'D', '\0'};
  const char high_sig[5] = {static_cast<char>(0xE9), '\n', '\r', '\0', '\0'};
  const char comma_sig[5] = {'A', ',', 'B', static_cast<char>(0x7F), '\0'};
  std::vector<std::byte> body;
  append_record(body, tab_sig, 0x00000800u);
  append_record(body, high_sig, 0x00000800u);
  append_record(body, comma_sig, 0x00000800u);
  const auto bytes = build_plugin(body);
  const auto result = fo4::scan_duplicate_form_ids(bytes);
  EXPECT_FALSE(result.error.has_value());
  ASSERT_EQ(result.duplicates.size(), 1u);
  EXPECT_EQ(result.duplicates[0].record_types, (std::vector<std::string>{"K?WD", "????", "A?B?"}));
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_duplicate_formid_scan_bytes(
                reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &rows, &count),
            RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  EXPECT_STREQ(rows[0], "00000800\t3\tK?WD,????,A?B?");
  radicle_free_string_array(rows, count);
}
TEST(DuplicateFormIdTests, CAbiRejectsNullArgumentsAndReportsIoErrors) {
  char** rows = nullptr;
  size_t count = 0;
  const std::uint8_t byte = 0;
  EXPECT_EQ(radicle_duplicate_formid_scan_bytes(nullptr, 1, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scan_bytes(&byte, 1, nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scan_bytes(&byte, 1, &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scan_bytes(nullptr, 0, &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  radicle_free_string_array(rows, count);
  EXPECT_EQ(radicle_duplicate_formid_scan_file(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scan_file("x.esp", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scan_file("x.esp", &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_create(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_duplicate_formid_scanner_destroy(nullptr);
  radicle_duplicate_formid_scanner* scanner = nullptr;
  ASSERT_EQ(radicle_duplicate_formid_scanner_create(&scanner), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_duplicate_formid_scanner_scan(scanner, nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_scan(nullptr, "x.esp", &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_scan(scanner, "x.esp", nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_scan(scanner, "x.esp", &rows, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_invalidate(scanner, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_duplicate_formid_scanner_invalidate(nullptr, "x.esp"), RADICLE_STATUS_INVALID_ARGUMENT);
  TempDir dir("cabierr");
  const auto missing = (dir.path / "missing.esp").string();
  EXPECT_EQ(radicle_duplicate_formid_scan_file(missing.c_str(), &rows, &count), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_duplicate_formid_scanner_scan(scanner, missing.c_str(), &rows, &count), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);
  const auto trailing = dir.path / "trailing.esp";
  auto bytes = build_plugin({});
  bytes.push_back(std::byte{0});
  write_bytes(trailing, bytes);
  EXPECT_EQ(radicle_duplicate_formid_scan_file(trailing.string().c_str(), &rows, &count), RADICLE_STATUS_PARSE_ERROR);
  radicle_duplicate_formid_scanner_destroy(scanner);
}
}  // namespace
}  // namespace sec_test_duplicate_formid
