#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_forms.h"
#include "plugin_bytes.hpp"
#include <nlohmann/json.hpp>
#include <iterator>
#include <stdexcept>
#include <system_error>

namespace part_test_c_api_plugin_forms {
namespace {

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using nlohmann::json;
using Bytes = std::vector<std::byte>;

Bytes plugin_bytes(std::initializer_list<std::string_view> masters, std::string_view signature,
                   std::uint32_t form_id, const Bytes& dnam = {}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name(master);
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::write_subrecord(out, "DATA", Bytes(8));
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  const auto edid = std::string("Edid") + std::string(1, '\0');
  fo4::test::write_subrecord(out, "EDID", std::string_view{edid});
  if (!dnam.empty()) fo4::test::write_subrecord(out, "DNAM", dnam);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

struct Scratch {
  std::filesystem::path dir;
  explicit Scratch(std::string_view name)
      : dir(std::filesystem::temp_directory_path() /
            ("radicle_forms_" + std::string(name) + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
    std::filesystem::create_directories(dir);
  }
  ~Scratch() {
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
  }
};

std::string utf8(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return {text.begin(), text.end()};
}

std::string put(const Scratch& scratch, const char* name, const Bytes& bytes) {
  const auto path = scratch.dir / name;
  fo4::capi_test::write_bytes_file(path, bytes);
  return utf8(path);
}

EnvPtr load_env(const std::vector<std::string>& paths) {
  std::vector<const char*> pointers;
  for (const auto& path : paths) pointers.push_back(path.c_str());
  radicle_env* raw = nullptr;
  if (radicle_env_load(pointers.data(), pointers.size(), &raw) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  return EnvPtr(raw, &radicle_env_destroy);
}

PluginPtr read_plugin(const std::string& path) {
  radicle_plugin* raw = nullptr;
  if (radicle_plugin_read_file(path.c_str(), &raw) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  return PluginPtr(raw, &radicle_plugin_destroy);
}

template <typename Call>
json reply_of(Call call) {
  std::uint8_t* bytes = nullptr;
  size_t size = 0;
  if (call(&bytes, &size) != RADICLE_STATUS_OK) throw std::runtime_error(radicle_last_error());
  return json::parse(fo4::capi_test::take_text(bytes, size));
}

std::vector<std::string> masters_of(const radicle_plugin* plugin) {
  char** strings = nullptr;
  size_t count = 0;
  if (radicle_plugin_masters(plugin, &strings, &count) != RADICLE_STATUS_OK) {
    throw std::runtime_error(radicle_last_error());
  }
  std::vector<std::string> out(strings, strings + count);
  radicle_free_string_array(strings, count);
  return out;
}

json add_masters(radicle_plugin* plugin, const radicle_env* env, const char* csv) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_add_masters_in_load_order(plugin, env, csv, bytes, size);
  });
}

json renumber(radicle_plugin* plugin, const char* start, int apply) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_renumber_native(plugin, start, apply, bytes, size);
  });
}

json inject(radicle_plugin* plugin, const radicle_env* env, const char* master, int apply) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_inject_native(plugin, env, master, "A00", apply, bytes, size);
  });
}

struct Loaded {
  Scratch scratch;
  std::vector<std::string> paths;
  explicit Loaded(std::string_view name) : scratch(name) {
    paths = {put(scratch, "A.esm", plugin_bytes({}, "MISC", 0x801)),
             put(scratch, "B.esm", plugin_bytes({}, "MISC", 0x802)),
             put(scratch, "Mod.esp", plugin_bytes({"A.esm"}, "MISC", 0x01000905))};
  }
};

}  // namespace

TEST(CApiPluginForms, AddMastersAppendsInLoadOrderAndRefusesSelfAndUnloaded) {
  const Loaded loaded("masters");
  const auto env = load_env(loaded.paths);
  auto plugin = read_plugin(loaded.paths[2]);

  EXPECT_EQ(add_masters(plugin.get(), env.get(), " , ").at("refused").at("code"), "MastersMissing");
  EXPECT_EQ(add_masters(plugin.get(), env.get(), "Mod.esp").at("refused").at("code"), "SelfMaster");
  EXPECT_EQ(add_masters(plugin.get(), env.get(), "Gone.esm").at("refused").at("code"), "MasterNotLoaded");
  EXPECT_FALSE(add_masters(plugin.get(), env.get(), "a.esm").at("changed").get<bool>());
  EXPECT_EQ(masters_of(plugin.get()), std::vector<std::string>{"A.esm"});

  EXPECT_TRUE(add_masters(plugin.get(), env.get(), "B.esm").at("changed").get<bool>());
  EXPECT_EQ(masters_of(plugin.get()), (std::vector<std::string>{"A.esm", "B.esm"}));
}

TEST(CApiPluginForms, AddMastersRefusesAMasterThatLoadsBeforeADeclaredOne) {
  const Loaded loaded("order");
  const auto env = load_env(loaded.paths);
  const auto path = put(loaded.scratch, "Late.esp", plugin_bytes({"B.esm"}, "MISC", 0x01000800));
  auto plugin = read_plugin(path);

  EXPECT_EQ(add_masters(plugin.get(), env.get(), "A.esm").at("refused").at("code"), "MasterOrder");
  EXPECT_EQ(masters_of(plugin.get()), std::vector<std::string>{"B.esm"});
}

TEST(CApiPluginForms, RenumberDryRunLeavesThePluginAndApplyChangesIt) {
  const Loaded loaded("renumber");
  auto plugin = read_plugin(loaded.paths[2]);

  EXPECT_EQ(renumber(plugin.get(), "0", 1).at("refused").at("code"), "InvalidFormId");
  EXPECT_EQ(renumber(plugin.get(), "9z", 1).at("refused").at("code"), "InvalidFormId");
  EXPECT_FALSE(renumber(plugin.get(), "900", 0).at("changed").get<bool>());
  EXPECT_TRUE(renumber(plugin.get(), "900", 1).at("changed").get<bool>());
  EXPECT_FALSE(renumber(plugin.get(), "900", 1).at("changed").get<bool>());
}

TEST(CApiPluginForms, InjectNeedsADeclaredMasterAndOnlyApplyChanges) {
  const Loaded loaded("inject");
  const auto env = load_env(loaded.paths);
  auto plugin = read_plugin(loaded.paths[2]);

  EXPECT_EQ(inject(plugin.get(), env.get(), "B.esm", 1).at("refused").at("code"), "InjectMasterNotListed");
  EXPECT_FALSE(inject(plugin.get(), env.get(), "A.esm", 0).at("changed").get<bool>());
  EXPECT_TRUE(inject(plugin.get(), env.get(), "A.esm", 1).at("changed").get<bool>());
  EXPECT_EQ(inject(plugin.get(), env.get(), "A.esm", 1).at("reply"), "'Mod.esp' has no records of its own to inject.");
}

TEST(CApiPluginForms, OnamIsRebuiltOnlyOnAMasterFlaggedPlugin) {
  const Loaded loaded("onam");
  const auto overriding = plugin_bytes({"A.esm"}, "DIAL", 0x801);
  auto plugin = read_plugin(put(loaded.scratch, "Over.esp", overriding));
  auto master = read_plugin(put(loaded.scratch, "Over.esm", overriding));
  const auto refresh = [](radicle_plugin* target) {
    return reply_of([&](auto** bytes, auto* size) { return radicle_plugin_refresh_onam(target, bytes, size); });
  };

  EXPECT_FALSE(refresh(plugin.get()).at("changed").get<bool>());
  EXPECT_TRUE(refresh(master.get()).at("changed").get<bool>());
  EXPECT_FALSE(refresh(master.get()).at("changed").get<bool>());
}

TEST(CApiPluginForms, SeqFileHoldsTheStartEnabledQuestIds) {
  const Scratch scratch("seq");
  Bytes dnam(12);
  dnam[0] = std::byte{1};
  const auto path = put(scratch, "Quests.esp", plugin_bytes({}, "QUST", 0x800, dnam));
  const auto env = load_env({path});
  const auto plugin = read_plugin(path);
  const auto out = scratch.dir / "Seq";

  reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_write_seq(plugin.get(), env.get(), utf8(out).c_str(), bytes, size);
  });

  std::ifstream in(out / "Quests.seq", std::ios::binary);
  const std::string written{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  EXPECT_EQ(written, (std::string{'\x00', '\x08', '\x00', '\x00'}));
}

TEST(CApiPluginForms, ExportInnrRefusesNoSourcesAndUnloadedPlugins) {
  const Loaded loaded("innr");
  const auto env = load_env(loaded.paths);
  const auto code = [&](const char* csv) {
    return reply_of([&](auto** bytes, auto* size) { return radicle_env_export_innr(env.get(), csv, bytes, size); })
        .at("refused")
        .at("code");
  };

  EXPECT_EQ(code(""), "InnrNeedsSources");
  EXPECT_EQ(code("Gone.esp"), "SourcePluginNotLoaded");
}

}  // namespace part_test_c_api_plugin_forms
