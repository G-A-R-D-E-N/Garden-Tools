#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_maintenance.h"
#include "fo4/c_api_patch.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_plugin_ops.h"
#include "fo4/environment/environment.hpp"
#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include <nlohmann/json.hpp>
#include <initializer_list>
#include <stdexcept>
#include <system_error>

namespace part_test_c_api_plugin_patching {
namespace {

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using nlohmann::json;
using Bytes = std::vector<std::byte>;

constexpr radicle_revert_filter misc_only{"MISC", nullptr};
constexpr radicle_revert_filter lists_only{"FLST", nullptr};

struct Sub {
  std::string signature;
  Bytes data;
};

struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<Sub> subs;
};

Bytes u32s(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

Sub link(std::uint32_t form_id) { return {"LNAM", u32s({form_id})}; }

Bytes plugin_with(std::initializer_list<std::string_view> masters, std::initializer_list<Rec> records,
                  std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name(master);
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::write_subrecord(out, "DATA", u32s({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  std::vector<std::string> done;
  for (const auto& group_rec : records) {
    if (std::ranges::find(done, group_rec.signature) != done.end()) continue;
    done.push_back(group_rec.signature);
    const auto group = fo4::test::begin_group(out, group_rec.signature, 0);
    for (const auto& rec : records) {
      if (rec.signature != group_rec.signature) continue;
      const auto record = fo4::test::begin_record(out, rec.signature, 0, rec.form_id);
      const auto edid = rec.editor_id + std::string(1, '\0');
      fo4::test::write_subrecord(out, "EDID", std::string_view{edid});
      for (const auto& sub : rec.subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::filesystem::path scratch_dir(std::string_view name) {
  struct Cleanup {
    std::vector<std::filesystem::path> paths;
    ~Cleanup() {
      for (const auto& path : paths) {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
      }
    }
  };
  static Cleanup created;
  const auto dir = std::filesystem::temp_directory_path() /
                   (std::string("radicle_patching_") + std::string(name) + "_" +
                    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(dir);
  created.paths.push_back(dir);
  return dir;
}

std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

std::filesystem::path put(const std::filesystem::path& dir, const char* name, const Bytes& bytes) {
  const auto path = dir / name;
  fo4::capi_test::write_bytes_file(path, bytes);
  return path;
}

EnvPtr load_env(const std::vector<std::filesystem::path>& paths) {
  std::vector<std::string> names;
  for (const auto& path : paths) names.push_back(utf8(path));
  std::vector<const char*> pointers;
  for (const auto& name : names) pointers.push_back(name.c_str());
  radicle_env* raw = nullptr;
  if (radicle_env_load(pointers.data(), pointers.size(), &raw) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  return EnvPtr(raw, &radicle_env_destroy);
}

PluginPtr read_plugin(const std::filesystem::path& path) {
  radicle_plugin* raw = nullptr;
  if (radicle_plugin_read_file(utf8(path).c_str(), &raw) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  return PluginPtr(raw, &radicle_plugin_destroy);
}

PluginPtr empty_plugin(const char* name) {
  radicle_plugin* raw = nullptr;
  if (radicle_plugin_make_empty(name, &raw) != RADICLE_STATUS_OK) throw std::runtime_error(radicle_last_error());
  return PluginPtr(raw, &radicle_plugin_destroy);
}

Bytes saved_bytes(const radicle_plugin* plugin) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  if (radicle_plugin_write_bytes(plugin, &bytes, &size) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  Bytes out(size);
  if (size != 0) std::memcpy(out.data(), bytes, size);
  radicle_free_bytes(bytes);
  return out;
}

EnvPtr reloaded(const radicle_plugin* plugin, const std::filesystem::path& dir, const char* name) {
  return load_env({put(dir, name, saved_bytes(plugin))});
}

json take_json(std::uint8_t* bytes, size_t size) {
  return json::parse(fo4::capi_test::take_text(bytes, size));
}

radicle_form_key key(const char* plugin, std::uint32_t id) { return radicle_form_key{plugin, id}; }

std::string field_text(const radicle_env* env, const radicle_form_key record, const char* path, size_t index,
                       radicle_status expect = RADICLE_STATUS_OK) {
  const radicle_record* winner = nullptr;
  if (radicle_env_winner(env, record, &winner) != RADICLE_STATUS_OK) return "<no record>";
  char* text = nullptr;
  if (radicle_record_get_field(env, winner, path, index, &text) != expect) return "<unexpected status>";
  std::string out = text != nullptr ? text : "";
  radicle_record_scalar_free(text);
  return out;
}

struct ThreeWay {
  std::filesystem::path dir;
  std::vector<std::filesystem::path> paths;
  EnvPtr env{nullptr, &radicle_env_destroy};

  explicit ThreeWay(std::string_view name) : dir(scratch_dir(name)) {
    const Rec misc[] = {{"MISC", 0x801, "MiscOne", {}}, {"MISC", 0x802, "MiscTwo", {}}, {"MISC", 0x803, "MiscThree", {}}};
    paths.push_back(put(dir, "A.esp", plugin_with({}, {misc[0], misc[1], misc[2],
                                                      {"FLST", 0x800, "List", {link(0x801)}}})));
    paths.push_back(put(dir, "B.esp", plugin_with({"A.esp"}, {{"FLST", 0x800, "List", {link(0x801), link(0x802)}}})));
    paths.push_back(put(dir, "C.esp", plugin_with({"A.esp"}, {{"FLST", 0x800, "List", {link(0x801), link(0x803)}}})));
    env = load_env(paths);
  }
};

Rec owned_box() { return {"CONT", 0x800, "Box", {{"COED", u32s({0x00000801, 0x01000801, 0})}}}; }

struct MasterOwnedCoed {
  std::filesystem::path dir;
  std::vector<std::filesystem::path> paths;
  EnvPtr env{nullptr, &radicle_env_destroy};

  explicit MasterOwnedCoed(std::string_view name) : dir(scratch_dir(name)) {
    paths.push_back(put(dir, "Base.esp", plugin_with({}, {{"NPC_", 0x801, "Owner", {}}, {"CONT", 0x800, "Box", {}}})));
    paths.push_back(put(dir, "G.esp", plugin_with({}, {{"GLOB", 0x801, "Glob", {}}})));
    paths.push_back(put(dir, "A.esp", plugin_with({"Base.esp", "G.esp"}, {owned_box()})));
    paths.push_back(put(dir, "B.esp", plugin_with({"Base.esp", "G.esp"}, {owned_box()})));
    env = load_env(paths);
  }

  std::filesystem::path stale_patch() const {
    return put(dir, "Patch.esp", plugin_with({"Base.esp", "G.esp", "Spare.esp"}, {owned_box()}));
  }
};

std::vector<std::string> taken(char** strings, size_t count) {
  std::vector<std::string> out(strings, strings + count);
  radicle_free_string_array(strings, count);
  return out;
}

std::vector<std::string> masters_of(const radicle_plugin* plugin) {
  char** strings = nullptr;
  size_t count = 0;
  if (radicle_plugin_masters(plugin, &strings, &count) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  return taken(strings, count);
}

}  // namespace

TEST(CApiPluginPatching, MergedPatchDryRunLeavesThePatchAndApplyForwardsTheWinner) {
  ThreeWay world("merged");
  auto patch = empty_plugin("Patch.esp");
  const auto before = saved_bytes(patch.get());
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_merged_patch(world.env.get(), patch.get(), nullptr, 0, 0, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], false);
  EXPECT_EQ(report["contested"], 1);
  EXPECT_EQ(report["wins"][0]["plugin"], "C.esp");
  EXPECT_EQ(saved_bytes(patch.get()), before);

  ASSERT_EQ(radicle_env_merged_patch(world.env.get(), patch.get(), nullptr, 0, 1, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], true);
  EXPECT_EQ(report["forwarded"], 1);
  EXPECT_TRUE(report["failures"].empty());
  EXPECT_NE(saved_bytes(patch.get()), before);
}

TEST(CApiPluginPatching, MergedPatchNeedsTwoSourcesAndKnownNames) {
  ThreeWay world("merged_args");
  auto patch = empty_plugin("Patch.esp");
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  const char* one[] = {"A.esp"};
  EXPECT_EQ(radicle_env_merged_patch(world.env.get(), patch.get(), one, 1, 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  const char* unknown[] = {"A.esp", "Missing.esp"};
  EXPECT_EQ(radicle_env_merged_patch(world.env.get(), patch.get(), unknown, 2, 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_merged_patch(nullptr, patch.get(), nullptr, 0, 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, FullMergedPatchUnionsListsAndApplyCommits) {
  ThreeWay world("full_merged");
  auto patch = empty_plugin("Patch.esp");
  const auto before = saved_bytes(patch.get());
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_full_merged_patch(world.env.get(), patch.get(), nullptr, 0, 0, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], false);
  EXPECT_EQ(report["merged"], 1);
  EXPECT_EQ(saved_bytes(patch.get()), before);

  ASSERT_EQ(radicle_env_full_merged_patch(world.env.get(), patch.get(), nullptr, 0, 1, &bytes, &size),
            RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], true);
  EXPECT_NE(saved_bytes(patch.get()), before);
  auto env = reloaded(patch.get(), world.dir, "Patch.esp");
  size_t list_size = 0;
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), key("A.esp", 0x800), &record), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_record_list_size(env.get(), record, "FLST\\Items", &list_size), RADICLE_STATUS_OK);
  EXPECT_EQ(list_size, 3u);
}

TEST(CApiPluginPatching, FullMergedPatchRefusesASingleSource) {
  ThreeWay world("full_args");
  auto patch = empty_plugin("Patch.esp");
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  const char* one[] = {"C.esp"};
  EXPECT_EQ(radicle_env_full_merged_patch(world.env.get(), patch.get(), one, 1, 1, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, FullMergedPatchSkipsDependencyOnlyContests) {
  const auto dir = scratch_dir("full_dep_only");
  const Rec misc[] = {{"MISC", 0x801, "MiscOne", {}}, {"MISC", 0x802, "MiscTwo", {}}, {"MISC", 0x803, "MiscThree", {}}};
  const auto base = put(dir, "Base.esp",
                        plugin_with({}, {misc[0], misc[1], misc[2], {"FLST", 0x800, "List", {link(0x801)}}}));
  const auto m1 = put(dir, "M1.esp", plugin_with({"Base.esp"}, {{"FLST", 0x800, "List", {link(0x801), link(0x802)}}}));
  const auto m2 = put(dir, "M2.esp", plugin_with({"Base.esp"}, {{"FLST", 0x800, "List", {link(0x801), link(0x803)}}}));
  const auto s1 = put(dir, "S1.esp", plugin_with({"M1.esp", "M2.esp"}, {{"MISC", 0x901, "OnlyS1", {}}}));
  const auto s2 = put(dir, "S2.esp", plugin_with({"Base.esp"}, {{"MISC", 0x902, "OnlyS2", {}}}));
  auto env = load_env({base, m1, m2, s1, s2});
  auto patch = empty_plugin("Patch.esp");
  const auto before = saved_bytes(patch.get());
  const char* sources[] = {"S1.esp", "S2.esp"};
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_full_merged_patch(env.get(), patch.get(), sources, 2, 1, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto report = take_json(bytes, size);
  EXPECT_EQ(report["merged"], 0);
  EXPECT_EQ(report["applied"], false);
  EXPECT_EQ(saved_bytes(patch.get()), before);
}

TEST(CApiPluginPatching, RevertOverridesPlansThenForwardsThePriorVersion) {
  ThreeWay world("revert");
  auto patch = empty_plugin("Patch.esp");
  const auto before = saved_bytes(patch.get());
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_revert_overrides(world.env.get(), nullptr, "C.esp", nullptr, 0, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["overrides_found"], 1);
  ASSERT_EQ(report["candidates"].size(), 1u);
  EXPECT_EQ(report["candidates"][0]["prior"], "B.esp");

  ASSERT_EQ(radicle_env_revert_overrides(world.env.get(), patch.get(), "C.esp", &misc_only, 1, &bytes, &size),
            RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_EQ(report["candidates"].size(), 0u);
  EXPECT_EQ(saved_bytes(patch.get()), before);

  ASSERT_EQ(radicle_env_revert_overrides(world.env.get(), patch.get(), "C.esp", &lists_only, 1, &bytes, &size),
            RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_EQ(report["reverted"], 1);
  EXPECT_NE(saved_bytes(patch.get()), before);
  EXPECT_EQ(radicle_env_revert_overrides(world.env.get(), patch.get(), "Missing.esp", nullptr, 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, RevertOverridesReplacesARecordAlreadyInThePatch) {
  ThreeWay world("revert_replace");
  auto patch = empty_plugin("Patch.esp");
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_merged_patch(world.env.get(), patch.get(), nullptr, 0, 1, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  take_json(bytes, size);
  ASSERT_EQ(radicle_env_revert_overrides(world.env.get(), patch.get(), "C.esp", &lists_only, 1, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto report = take_json(bytes, size);
  EXPECT_EQ(report["reverted"], 1);
  EXPECT_TRUE(report["failures"].empty());
  auto env = load_env({world.paths[0], put(world.dir, "Patch.esp", saved_bytes(patch.get()))});
  EXPECT_NE(field_text(env.get(), key("A.esp", 0x800), "FLST\\Items", 1).find("000802"), std::string::npos);
}

TEST(CApiPluginPatching, MergedAndRevertApplyKeepTheGlobalOfAMasterOwnedNpc) {
  MasterOwnedCoed world("coed_apply");
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  auto merged = empty_plugin("Patch.esp");
  ASSERT_EQ(radicle_env_merged_patch(world.env.get(), merged.get(), nullptr, 0, 1, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["forwarded"], 1);
  EXPECT_TRUE(report["failures"].empty());
  EXPECT_EQ(masters_of(merged.get()), (std::vector<std::string>{"Base.esp", "G.esp"}));

  auto reverted = empty_plugin("Patch.esp");
  ASSERT_EQ(radicle_env_revert_overrides(world.env.get(), reverted.get(), "B.esp", nullptr, 1, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  report = take_json(bytes, size);
  EXPECT_EQ(report["reverted"], 1);
  EXPECT_EQ(masters_of(reverted.get()), (std::vector<std::string>{"Base.esp", "G.esp"}));
}

TEST(CApiPluginPatching, FullMergedCleanupKeepsTheGlobalMasterOfAMasterOwnedNpc) {
  MasterOwnedCoed world("coed_cleanup");
  auto patch = read_plugin(world.stale_patch());
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_full_merged_patch(world.env.get(), patch.get(), nullptr, 0, 1, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], true);
  EXPECT_EQ(report["masters_removed"], 1);
  EXPECT_EQ(masters_of(patch.get()), (std::vector<std::string>{"Base.esp", "G.esp"}));
}

TEST(CApiPluginPatching, UnusedMastersKeepsTheGlobalMasterOfAMasterOwnedNpc) {
  MasterOwnedCoed world("coed_unused");
  auto paths = world.paths;
  paths.push_back(put(world.dir, "Spare.esp", plugin_with({}, {{"MISC", 0x801, "Spare", {}}})));
  paths.push_back(world.stale_patch());
  auto env = load_env(paths);
  char** strings = nullptr;
  size_t count = 0;
  int32_t complete = 0;
  ASSERT_EQ(radicle_env_unused_masters(env.get(), "Patch.esp", &strings, &count, &complete), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(taken(strings, count), std::vector<std::string>{"Spare.esp"});
  EXPECT_EQ(complete, 1);
}

TEST(CApiPluginPatching, CopyRecordVersionAddsTheGlobalMasterOfAMasterOwnedNpc) {
  MasterOwnedCoed world("coed_version");
  const radicle_record* version = nullptr;
  ASSERT_EQ(radicle_env_winner(world.env.get(), key("Base.esp", 0x800), &version), RADICLE_STATUS_OK);
  auto patch = empty_plugin("Patch.esp");
  auto status = RADICLE_RECORD_COPY_ALREADY_EXISTS;
  ASSERT_EQ(radicle_plugin_copy_record_version(patch.get(), world.env.get(), version, 0, &status), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(status, RADICLE_RECORD_COPY_INSERTED);
  EXPECT_EQ(masters_of(patch.get()), (std::vector<std::string>{"Base.esp", "G.esp"}));
}

TEST(CApiPluginPatching, MergePluginsCopiesSourcesIntoTheTargetOnApply) {
  const auto dir = scratch_dir("merge_plugins");
  const auto a = put(dir, "A.esp", plugin_with({}, {{"MISC", 0x800, "MiscA", {}}}));
  const auto b = put(dir, "B.esp", plugin_with({}, {{"MISC", 0x800, "MiscB", {}}}));
  auto env = load_env({a, b});
  auto target = empty_plugin("Merged.esp");
  const auto before = saved_bytes(target.get());
  const char* sources[] = {"A.esp", "B.esp"};
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_plugin_merge_plugins(target.get(), env.get(), sources, 2, 0, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["status"], "merged");
  EXPECT_EQ(report["applied"], false);
  EXPECT_EQ(report["native_records_copied"], 2);
  EXPECT_EQ(report["renumbered"].size(), 1u);
  EXPECT_FALSE(report["form_id_map"].get<std::string>().empty());
  EXPECT_EQ(saved_bytes(target.get()), before);

  ASSERT_EQ(radicle_plugin_merge_plugins(target.get(), env.get(), sources, 2, 1, &bytes, &size), RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_EQ(report["applied"], true);
  auto merged = reloaded(target.get(), dir, "Merged.esp");
  const radicle_record* record = nullptr;
  EXPECT_EQ(radicle_env_winner(merged.get(), key("Merged.esp", 0x800), &record), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_env_winner(merged.get(), key("Merged.esp", 0x801), &record), RADICLE_STATUS_OK);
}

TEST(CApiPluginPatching, MergePluginsRefusesBadSources) {
  const auto dir = scratch_dir("merge_args");
  auto env = load_env({put(dir, "A.esp", plugin_with({}, {{"MISC", 0x800, "MiscA", {}}}))});
  auto target = empty_plugin("A.esp");
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  const char* self[] = {"A.esp"};
  EXPECT_EQ(radicle_plugin_merge_plugins(target.get(), env.get(), self, 1, 1, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const char* missing[] = {"Nope.esp"};
  EXPECT_EQ(radicle_plugin_merge_plugins(target.get(), env.get(), missing, 1, 1, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_merge_plugins(target.get(), env.get(), nullptr, 0, 1, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, ListMoveClearAndResetStructEditThePlugin) {
  const auto dir = scratch_dir("elements");
  auto plugin = read_plugin(put(dir, "Edit.esp",
                                plugin_with({}, {{"MISC", 0x801, "M1", {}},
                                                 {"FLST", 0x800, "List", {link(0x801), link(0x802), link(0x803)}},
                                                 {"COBJ", 0x810, "Recipe", {{"INTV", Bytes{std::byte{5}, std::byte{0}}}}}})));
  const auto list = key("Edit.esp", 0x800);
  EXPECT_EQ(radicle_plugin_list_move(plugin.get(), list, "FLST\\Items", 0, 2), RADICLE_STATUS_OK) << radicle_last_error();
  {
    auto env = reloaded(plugin.get(), dir, "Moved.esp");
    EXPECT_NE(field_text(env.get(), key("Moved.esp", 0x800), "FLST\\Items", 2).find("000801"), std::string::npos);
    EXPECT_NE(field_text(env.get(), key("Moved.esp", 0x800), "FLST\\Items", 0).find("000802"), std::string::npos);
  }
  const auto before = saved_bytes(plugin.get());
  EXPECT_EQ(radicle_plugin_list_move(plugin.get(), list, "FLST\\Items", 0, 9), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_list_move(plugin.get(), key("Edit.esp", 0x999), "FLST\\Items", 0, 1), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(saved_bytes(plugin.get()), before);

  int32_t changed = 7;
  EXPECT_EQ(radicle_plugin_reset_struct(plugin.get(), key("Edit.esp", 0x810), "INTV", 0, &changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 1);
  EXPECT_EQ(radicle_plugin_reset_struct(plugin.get(), key("Edit.esp", 0x810), "INTV", 0, &changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0);
  EXPECT_EQ(radicle_plugin_reset_struct(plugin.get(), key("Edit.esp", 0x999), "INTV", 0, &changed), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_reset_struct(plugin.get(), key("Edit.esp", 0x810), "INT", 0, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);

  size_t removed = 0;
  EXPECT_EQ(radicle_plugin_list_clear(plugin.get(), list, "FLST\\Items", &removed), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(removed, 3u);
  size_t size = 9;
  ASSERT_EQ(radicle_plugin_list_size(plugin.get(), list, "FLST\\Items", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(radicle_plugin_list_clear(plugin.get(), list, "FLST\\Nope", &removed), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, RepairHedrCountIsIdempotentAndOnamSkipsNonMasters) {
  const auto dir = scratch_dir("hedr");
  auto plugin = read_plugin(put(dir, "Hedr.esp", plugin_with({}, {{"MISC", 0x800, "M", {}}})));
  int32_t changed = -1;
  ASSERT_EQ(radicle_plugin_repair_hedr_count(plugin.get(), &changed), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(changed, 1);
  ASSERT_EQ(radicle_plugin_repair_hedr_count(plugin.get(), &changed), RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0);

  int32_t status = -1;
  ASSERT_EQ(radicle_plugin_update_onam(plugin.get(), &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, 2);
  auto master = read_plugin(put(dir, "Master.esm", plugin_with({}, {{"MISC", 0x800, "M", {}}}, 1)));
  ASSERT_EQ(radicle_plugin_update_onam(master.get(), &status), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, 0);
  EXPECT_EQ(radicle_plugin_repair_hedr_count(nullptr, &changed), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_update_onam(nullptr, &status), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, TextExportImportRoundTripsAPlugin) {
  const auto dir = scratch_dir("text");
  auto plugin = read_plugin(put(dir, "Text.esp",
                                plugin_with({}, {{"MISC", 0x801, "M1", {}},
                                                 {"FLST", 0x800, "List", {link(0x801)}}})));
  std::int32_t repaired = 0;
  ASSERT_EQ(radicle_plugin_repair_hedr_count(plugin.get(), &repaired), RADICLE_STATUS_OK) << radicle_last_error();
  std::filesystem::create_directories(dir / "out");
  fo4::capi_test::write_bytes_file(dir / "out" / ".Text.esp.fo4txt.tmp.0", Bytes{});
  char* written = nullptr;
  ASSERT_EQ(radicle_plugin_export_text(plugin.get(), utf8(dir / "out").c_str(), 0, &written), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(written, nullptr);
  const std::string text_dir = written;
  radicle_free_text(written);
  EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(text_dir)));

  radicle_plugin* raw = nullptr;
  ASSERT_EQ(radicle_plugin_import_text(text_dir.c_str(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  PluginPtr imported(raw, &radicle_plugin_destroy);
  EXPECT_EQ(saved_bytes(imported.get()), saved_bytes(plugin.get()));
  ASSERT_EQ(radicle_plugin_repair_hedr_count(imported.get(), &repaired), RADICLE_STATUS_OK);
  EXPECT_EQ(repaired, 0);

  EXPECT_EQ(radicle_plugin_import_text(utf8(dir / "missing.fo4txt").c_str(), &raw), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(raw, nullptr);
  EXPECT_EQ(radicle_plugin_export_text(nullptr, "x", 0, &written), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, ValidatePluginReportsFindingsAndHonoursTheSeverityFilter) {
  const auto dir = scratch_dir("validate");
  auto env = load_env({put(dir, "V.esp", plugin_with({}, {{"MISC", 0x800, "M", {}}}))});
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_validate_plugin(env.get(), "V.esp", nullptr, &bytes, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  auto report = take_json(bytes, size);
  EXPECT_EQ(report["plugin"], "V.esp");
  EXPECT_TRUE(report.contains("findings"));
  EXPECT_EQ(report["clean"], report["errors"] == 0);

  const char* contract =
      R"({"records":[{"editorId":"NotThere","type":"MISC"}]})";
  const radicle_validate_options errors_only{contract, "error", nullptr, 0};
  ASSERT_EQ(radicle_env_validate_plugin(env.get(), "V.esp", &errors_only, &bytes, &size),
            RADICLE_STATUS_OK);
  report = take_json(bytes, size);
  EXPECT_GE(report["errors"].get<int>(), 1);
  for (const auto& finding : report["findings"]) EXPECT_EQ(finding["severity"], "error");

  EXPECT_EQ(radicle_env_validate_plugin(env.get(), "Missing.esp", nullptr, &bytes, &size), RADICLE_STATUS_NOT_FOUND);
  const radicle_validate_options loud{nullptr, "loud", nullptr, 0};
  EXPECT_EQ(radicle_env_validate_plugin(env.get(), "V.esp", &loud, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  for (const char* rejected : {"[1]", R"({"records":{}})", R"({"globals":[1]})", R"({"vmad":[{"properties":1}]})",
                               R"({"requiredFields":[{"editorId":"M"}]})",
                               R"({"requiredFields":[{"editorId":"M","field":5}]})"}) {
    const radicle_validate_options options{rejected, nullptr, nullptr, 0};
    EXPECT_EQ(radicle_env_validate_plugin(env.get(), "V.esp", &options, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT)
        << rejected;
  }
}

TEST(CApiPluginPatching, LeveledListCyclesQuestAndUnreachableChecksReportJson) {
  const auto dir = scratch_dir("checks");
  const auto entry = [](std::uint32_t target) {
    fo4::test::ByteWriter out;
    out.u16(1);
    out.u16(0);
    out.u32(target);
    out.u16(1);
    out.u16(0);
    return Sub{"LVLO", out.bytes};
  };
  auto env = load_env({put(dir, "L.esp", plugin_with({}, {{"LVLI", 0x800, "ListA", {entry(0x801)}},
                                                          {"LVLI", 0x801, "ListB", {entry(0x800)}},
                                                          {"QUST", 0x802, "Quest", {}}}))});
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_env_leveled_list_cycles(env.get(), &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  auto report = take_json(bytes, size);
  ASSERT_EQ(report["cycles"].size(), 1u);
  EXPECT_EQ(report["cycles"][0].front(), report["cycles"][0].back());

  ASSERT_EQ(radicle_env_find_unreachable(env.get(), "L.esp", &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  report = take_json(bytes, size);
  EXPECT_TRUE(report["records"].is_array());
  EXPECT_EQ(radicle_env_find_unreachable(env.get(), "Missing.esp", &bytes, &size), RADICLE_STATUS_NOT_FOUND);

  ASSERT_EQ(radicle_env_check_quest(env.get(), "L.esp", key("L.esp", 0x802), 0, &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  report = take_json(bytes, size);
  EXPECT_EQ(report["truncated"], false);
  EXPECT_TRUE(report["findings"].is_array());
  for (const std::uint32_t not_a_quest : {0x800u, 0x8FFu}) {
    EXPECT_EQ(radicle_env_check_quest(env.get(), "L.esp", key("L.esp", not_a_quest), 0, &bytes, &size),
              RADICLE_STATUS_NOT_FOUND);
  }
  EXPECT_EQ(radicle_env_check_quest(env.get(), "Missing.esp", key("L.esp", 0x802), 0, &bytes, &size),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_check_quest(nullptr, "L.esp", key("L.esp", 0x800), 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPluginPatching, ListMoveAndClearKeepGroupMembersAndCountedArrayElements) {
  const auto dir = scratch_dir("move_groups");
  const auto item = [](std::uint32_t id) { return Sub{"CNTO", u32s({id, 1})}; };
  const std::vector<std::vector<Sub>> items = {
      {item(0x801), {"COED", u32s({0x810, 0x811, 0})}}, {item(0x802)}, {item(0x803)}};
  const std::vector<std::uint32_t> parts = {0x801, 0x802, 0x803};
  using Order = std::array<std::size_t, 3>;
  const auto build = [&](const Order& box_order, const Order& recipe_order) {
    std::vector<Sub> box{{"COCT", u32s({3})}};
    for (const auto index : box_order) {
      box.insert(box.end(), items[index].begin(), items[index].end());
    }
    fo4::test::ByteWriter recipe;
    for (const auto index : recipe_order) {
      recipe.u32(parts[index]);
      recipe.u32(static_cast<std::uint32_t>(index + 1));
    }
    auto plugin = read_plugin(put(dir, "M.esp", plugin_with({}, {{"MISC", 0x801, "One", {}},
                                                                 {"MISC", 0x802, "Two", {}},
                                                                 {"MISC", 0x803, "Three", {}},
                                                                 {"NPC_", 0x810, "Owner", {}},
                                                                 {"GLOB", 0x811, "Global", {}},
                                                                 {"CONT", 0x800, "Box", box},
                                                                 {"COBJ", 0x820, "Recipe", {{"FVPA", recipe.bytes}}}})));
    std::int32_t repaired = 0;
    if (radicle_plugin_repair_hedr_count(plugin.get(), &repaired) != RADICLE_STATUS_OK) {
      throw std::runtime_error(radicle_last_error());
    }
    return plugin;
  };
  const struct {
    std::size_t from;
    std::size_t to;
    std::array<std::size_t, 3> order;
  } moves[] = {{0, 1, {1, 0, 2}}, {0, 2, {1, 2, 0}}, {2, 0, {2, 0, 1}}};
  for (const auto& move : moves) {
    for (const auto& [record, path] : {std::pair{0x800u, "CONT\\Items"}, std::pair{0x820u, "COBJ\\Components"}}) {
      const Order same{0, 1, 2};
      auto plugin = build(same, same);
      ASSERT_EQ(radicle_plugin_list_move(plugin.get(), key("M.esp", record), path, move.from, move.to),
                RADICLE_STATUS_OK)
          << path << ' ' << move.from << "->" << move.to << ' ' << radicle_last_error();
      const bool box = record == 0x800u;
      const auto expected = build(box ? move.order : same, box ? same : move.order);
      EXPECT_EQ(saved_bytes(plugin.get()), saved_bytes(expected.get())) << path << ' ' << move.from << "->" << move.to;
    }
  }
  auto plugin = build({0, 1, 2}, {0, 1, 2});
  size_t removed = 0;
  ASSERT_EQ(radicle_plugin_list_clear(plugin.get(), key("M.esp", 0x800), "CONT\\Items", &removed), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(removed, 3u);
}

TEST(CApiPluginPatching, TypeLookupPrefersThePluginsOwnRecordOverTheEnvironment) {
  const auto base = fo4::read_plugin(plugin_with({}, {{"FACT", 0x800, "F", {}}, {"MISC", 0x801, "M", {}}}), "A.esp");
  const auto own = fo4::read_plugin(plugin_with({}, {{"NPC_", 0x800, "N", {}}}), "A.esp");
  const std::vector<const fo4::Plugin*> order{&base};
  const auto env = fo4::env::Environment::borrow(order);
  const auto lookup = fo4::patch::environment_type_lookup(env, own);
  EXPECT_EQ(lookup(fo4::FormKey::parse("000800:A.esp")), fo4::Signature::from_string("NPC_"));
  EXPECT_EQ(lookup(fo4::FormKey::parse("000801:A.esp")), fo4::Signature::from_string("MISC"));
  EXPECT_EQ(lookup(fo4::FormKey::parse("000802:A.esp")), std::nullopt);
}

}  // namespace part_test_c_api_plugin_patching
