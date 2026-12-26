#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_plugin_forms.h"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/form_links.hpp"
#include "plugin_bytes.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <stdexcept>
#include <system_error>

namespace part_test_c_api_plugin_references {
namespace {

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using nlohmann::json;
using Bytes = std::vector<std::byte>;

struct Rec {
  std::string_view signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<std::pair<std::string_view, Bytes>> subrecords{};
};

Bytes plugin_bytes(std::initializer_list<std::string_view> masters, const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name(master);
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::write_subrecord(out, "DATA", Bytes(8));
  }
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, 0, rec.form_id);
    const auto edid = rec.editor_id + std::string(1, '\0');
    fo4::test::write_subrecord(out, "EDID", std::string_view{edid});
    for (const auto& [signature, data] : rec.subrecords) fo4::test::write_subrecord(out, signature, data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

Bytes u32_bytes(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}

Rec list_of(std::uint32_t item) { return {"FLST", 0x810, "List", {{"LNAM", u32_bytes(item)}}}; }

std::vector<Rec> base_records(std::uint32_t leveled_item = 0x803) {
  fo4::test::ByteWriter lvlo;
  lvlo.u16(1);
  lvlo.u16(0);
  lvlo.u32(leveled_item);
  lvlo.u16(1);
  lvlo.u16(0);
  return {{"MISC", 0x801, "Old"},
          {"MISC", 0x802, "New"},
          {"MISC", 0x803, "Newest"},
          list_of(0x801),
          {"LVLI", 0x820, "Leveled", {{"LLCT", Bytes{std::byte{1}}}, {"LVLO", lvlo.bytes}}}};
}

Bytes owner_bytes(std::uint32_t owner) {
  fo4::test::ByteWriter out;
  out.u32(owner);
  out.u32(0);
  out.u32(0);
  return out.bytes;
}

struct Cell {
  std::uint32_t form_id;
  std::string editor_id;
  std::uint32_t owner{0};
  std::uint32_t reference{0};
};

// Interior CELLs in one block; a non-zero reference adds a REFR owned by 0x801.
Bytes cell_plugin_bytes(std::initializer_list<std::string_view> masters, const std::vector<Rec>& records,
                        const std::vector<Cell>& cells) {
  fo4::test::ByteWriter out;
  out.raw(plugin_bytes(masters, records));
  const auto label = [](std::uint32_t value) {
    const auto bytes = u32_bytes(value);
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  };
  const auto record = [&](std::string_view signature, std::uint32_t form_id, const std::string& editor_id,
                          std::uint32_t owner) {
    const auto start = fo4::test::begin_record(out, signature, 0, form_id);
    const auto edid = editor_id + std::string(1, '\0');
    fo4::test::write_subrecord(out, "EDID", std::string_view{edid});
    if (owner != 0) fo4::test::write_subrecord(out, "XOWN", owner_bytes(owner));
    fo4::test::end_record(out, start);
  };
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label(0), 2);
  const auto subblock = fo4::test::begin_group(out, label(0), 3);
  for (const auto& cell : cells) {
    record("CELL", cell.form_id, cell.editor_id, cell.owner);
    if (cell.reference == 0) continue;
    const auto children = fo4::test::begin_group(out, label(cell.form_id), 6);
    const auto temporary = fo4::test::begin_group(out, label(cell.form_id), 9);
    record("REFR", cell.reference, "Ref" + cell.editor_id, 0x801);
    fo4::test::end_group(out, temporary);
    fo4::test::end_group(out, children);
  }
  fo4::test::end_group(out, subblock);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}

std::string editor_id_in(const fo4::Plugin& plugin, const char* key) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) return {};
  return std::string(fo4::editor_id_of(*record).value_or(""));
}

struct Scratch {
  std::filesystem::path dir;
  explicit Scratch(std::string_view name)
      : dir(std::filesystem::temp_directory_path() /
            ("radicle_refs_" + std::string(name) + "_" +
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

PluginPtr read_handle(const std::string& path) {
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

struct Loaded {
  Scratch scratch;
  std::string base;
  std::string patch;
  EnvPtr env{nullptr, &radicle_env_destroy};
  explicit Loaded(std::string_view name) : scratch(name) {
    base = put(scratch, "Base.esm", plugin_bytes({}, base_records()));
    patch = put(scratch, "Patch.esp", plugin_bytes({}, {}));
    env = load_env({base, patch});
  }
  fo4::Plugin saved(const radicle_plugin* plugin) const {
    const auto path = scratch.dir / "Saved.esp";
    if (radicle_plugin_write_file(plugin, utf8(path).c_str()) != RADICLE_STATUS_OK) {
      throw std::runtime_error(radicle_last_error());
    }
    return fo4::read_plugin_file(path);
  }
};

std::vector<std::string> links_from(const fo4::Plugin& plugin, std::string_view signature) {
  std::vector<std::string> out;
  for (const auto& link : fo4::collect_form_links(plugin)) {
    if (link.subrecord == fo4::Signature::from_string(signature)) out.push_back(link.key.to_string());
  }
  return out;
}

json repoint(radicle_plugin* patch, const radicle_env* env, const char* from, const char* to) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_repoint_referencing_records(patch, env, "Patch.esp", from, to, 0, bytes, size);
  });
}

json repoint_list(radicle_plugin* patch, const radicle_env* env, const char* list) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_repoint_referencing_list(patch, env, "Patch.esp", list, 0, bytes, size);
  });
}

json wrap(radicle_plugin* destination, const radicle_plugin* source, const char* key, const char* editor_id) {
  return reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_copy_record_as_wrapper(destination, source, key, editor_id, bytes, size);
  });
}

}  // namespace

TEST(CApiPluginReferences, DryRunListsReferencersByEditorIdAndKeepsThePatch) {
  const Loaded loaded("preview");
  const auto reply = repoint(nullptr, loaded.env.get(), "Old", "New");
  EXPECT_EQ(reply["changed"], false);
  const auto text = reply["reply"].get<std::string>();
  EXPECT_TRUE(text.starts_with("DRY RUN: 1 record(s) reference 000801:Base.esm")) << text;
  EXPECT_NE(text.find("FLST 000810:Base.esm 'List' in Base.esm"), std::string::npos) << text;
}

TEST(CApiPluginReferences, ApplyCopiesTheReferencerAndRekeysItsLink) {
  const Loaded loaded("apply");
  auto patch = read_handle(loaded.patch);
  const auto reply = repoint(patch.get(), loaded.env.get(), "000801:Base.esm", "000802:Base.esm");
  ASSERT_EQ(reply["changed"], true) << reply.dump();
  EXPECT_TRUE(reply["reply"].get<std::string>().starts_with("Repointed 1 of 1 referencing record(s)"));
  const auto saved = loaded.saved(patch.get());
  EXPECT_EQ(links_from(saved, "LNAM"), std::vector<std::string>{"000802:Base.esm"});
  ASSERT_EQ(saved.header.masters.size(), 1u);
  EXPECT_EQ(saved.header.masters[0].key.filename(), "Base.esm");
}

TEST(CApiPluginReferences, ACappedApplyStillCountsEveryReferencer) {
  const Scratch scratch("cap");
  const auto base = put(scratch, "Base.esm", plugin_bytes({}, base_records(0x801)));
  const auto target = put(scratch, "Patch.esp", plugin_bytes({}, {}));
  const auto env = load_env({base, target});
  auto patch = read_handle(target);
  const auto reply = reply_of([&](auto** bytes, auto* size) {
    return radicle_plugin_repoint_referencing_records(patch.get(), env.get(), "Patch.esp", "000801:Base.esm",
                                                      "000802:Base.esm", 1, bytes, size);
  });
  ASSERT_EQ(reply["changed"], true) << reply.dump();
  EXPECT_TRUE(reply["reply"].get<std::string>().starts_with("Repointed 1 of 2 referencing record(s)"));
}

TEST(CApiPluginReferences, RefusesAPatchThatLoadsBeforeAWinner) {
  const Loaded loaded("early");
  const auto later = put(loaded.scratch, "Mod.esp", plugin_bytes({"Base.esm"}, {list_of(0x801)}));
  const auto env = load_env({loaded.base, loaded.patch, later});
  auto patch = read_handle(loaded.patch);
  const auto reply = repoint(patch.get(), env.get(), "000801:Base.esm", "000802:Base.esm");
  EXPECT_EQ(reply["refused"]["code"], "PatchLoadOrderTooEarly") << reply.dump();
  EXPECT_TRUE(links_from(loaded.saved(patch.get()), "LNAM").empty());

  const auto preview = repoint_list(nullptr, env.get(), "000801:Base.esm,000802:Base.esm\n");
  EXPECT_EQ(preview["reply"]["entries"][0]["ok"], false) << preview.dump();
}

TEST(CApiPluginReferences, ListSeesEarlierLinesAndSkipsBadOnes) {
  const Loaded loaded("chain");
  constexpr const char* list =
      "000801:Base.esm,000802:Base.esm\n"
      "000802:Base.esm,000803:Base.esm\n"
      "000801:Base.esm,000899:Base.esm\n";
  const auto preview = repoint_list(nullptr, loaded.env.get(), list);
  EXPECT_EQ(preview["changed"], false);
  EXPECT_EQ(preview["reply"]["dryRun"], true);
  EXPECT_EQ(preview["reply"]["failed"], 1);
  EXPECT_EQ(preview["reply"]["entries"][0]["from"], "000801:Base.esm");

  auto patch = read_handle(loaded.patch);
  const auto reply = repoint_list(patch.get(), loaded.env.get(), list);
  ASSERT_EQ(reply["changed"], true) << reply.dump();
  EXPECT_EQ(reply["reply"]["failed"], 1);
  EXPECT_EQ(reply["reply"]["entries"][2]["ok"], false);
  EXPECT_EQ(links_from(loaded.saved(patch.get()), "LNAM"), std::vector<std::string>{"000803:Base.esm"});

  EXPECT_EQ(repoint_list(patch.get(), loaded.env.get(), "")["refused"]["code"],
            "BatchReferenceRemapArgumentsMissing");
}

TEST(CApiPluginReferences, ParentCellsKeepTheirWinningOverrideWhenAChildIsCopiedFirst) {
  const Scratch scratch("parents");
  const auto base = put(scratch, "Base.esm",
                        cell_plugin_bytes({}, {{"FACT", 0x801, "Old"}, {"FACT", 0x802, "New"}},
                                          {{0x900, "CellA", 0, 0x850}, {0x901, "CellB", 0, 0x851}}));
  const auto mod = put(scratch, "Mod.esp",
                       cell_plugin_bytes({"Base.esm"}, {}, {{0x900, "ModCellA", 0x801}, {0x901, "ModCellB"}}));
  const auto target = put(scratch, "Patch.esp", plugin_bytes({}, {}));
  const auto env = load_env({base, mod, target});
  auto patch = read_handle(target);
  const auto reply = repoint(patch.get(), env.get(), "000801:Base.esm", "000802:Base.esm");
  ASSERT_EQ(reply["changed"], true) << reply.dump();

  const auto path = scratch.dir / "Saved.esp";
  ASSERT_EQ(radicle_plugin_write_file(patch.get(), utf8(path).c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  auto saved = fo4::read_plugin_file(path);
  fo4::assign_record_form_keys(saved);
  EXPECT_EQ(editor_id_in(saved, "000900:Base.esm"), "ModCellA");
  EXPECT_EQ(editor_id_in(saved, "000901:Base.esm"), "ModCellB");
  EXPECT_EQ(editor_id_in(saved, "000850:Base.esm"), "RefCellA");
  EXPECT_EQ(editor_id_in(saved, "000851:Base.esm"), "RefCellB");
  EXPECT_EQ(links_from(saved, "XOWN"), std::vector<std::string>(3, "000802:Base.esm"));
}

TEST(CApiPluginReferences, AddedMastersFollowTheLoadOrder) {
  const Scratch scratch("masters");
  const auto alpha = put(scratch, "Alpha.esm", plugin_bytes({}, {{"MISC", 0x802, "New"}}));
  const auto zed = put(scratch, "Zed.esm", plugin_bytes({}, {{"MISC", 0x801, "Old"}, list_of(0x801)}));
  const auto target = put(scratch, "Patch.esp", plugin_bytes({}, {}));
  const auto env = load_env({alpha, zed, target});
  auto patch = read_handle(target);
  const auto reply = repoint(patch.get(), env.get(), "000801:Zed.esm", "000802:Alpha.esm");
  ASSERT_EQ(reply["changed"], true) << reply.dump();

  const auto path = scratch.dir / "Saved.esp";
  ASSERT_EQ(radicle_plugin_write_file(patch.get(), utf8(path).c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = fo4::read_plugin_file(path);
  ASSERT_EQ(saved.header.masters.size(), 2u);
  EXPECT_EQ(saved.header.masters[0].key.filename(), "Alpha.esm");
  EXPECT_EQ(saved.header.masters[1].key.filename(), "Zed.esm");
  EXPECT_EQ(links_from(saved, "LNAM"), std::vector<std::string>{"000802:Alpha.esm"});
}

TEST(CApiPluginReferences, ListPreviewAppliesEarlierLinesLikeApply) {
  const Loaded loaded("preview_chain");
  constexpr const char* list =
      "000801:Base.esm,000802:Base.esm\n"
      "000802:Base.esm,000801:Base.esm\n";
  const auto preview = repoint_list(nullptr, loaded.env.get(), list);
  EXPECT_EQ(preview["changed"], false);
  EXPECT_EQ(preview["reply"]["failed"], 0) << preview.dump();
  const auto second = preview["reply"]["entries"][1]["result"].get<std::string>();
  EXPECT_TRUE(second.starts_with("DRY RUN: 1 record(s) reference 000802:Base.esm")) << second;
  EXPECT_NE(second.find("FLST 000810:Base.esm 'List' in Patch.esp"), std::string::npos) << second;
}

TEST(CApiPluginReferences, SinglePreviewRefusesWhatApplyRefuses) {
  const Loaded loaded("preview_refusal");
  const auto later = put(loaded.scratch, "Later.esm", plugin_bytes({}, {{"MISC", 0x802, "New"}}));
  const auto env = load_env({loaded.base, loaded.patch, later});
  const auto preview = repoint(nullptr, env.get(), "000801:Base.esm", "000802:Later.esm");
  EXPECT_EQ(preview["refused"]["code"], "MasterOrder") << preview.dump();
}

TEST(CApiPluginReferences, TheReplacementTargetIsNeverRepointedAtItself) {
  const Loaded loaded("self");
  auto patch = read_handle(loaded.patch);
  const auto reply = repoint(patch.get(), loaded.env.get(), "000801:Base.esm", "000810:Base.esm");
  EXPECT_EQ(reply["changed"], false) << reply.dump();
  EXPECT_NE(reply["reply"].get<std::string>().find("Skipped 000810:Base.esm"), std::string::npos) << reply.dump();
}

TEST(CApiPluginReferences, CopyAsWrapperWrapsAListAndRefusesOtherRecords) {
  const Loaded loaded("wrapper");
  const auto source = read_handle(loaded.base);
  auto patch = read_handle(loaded.patch);
  const auto refused = wrap(patch.get(), source.get(), "000801:Base.esm", "Moved");
  EXPECT_EQ(refused["refused"]["code"], "WrapperUnsupportedType") << refused.dump();
  EXPECT_EQ(wrap(patch.get(), source.get(), "000820:Base.esm", "leveled")["refused"]["code"],
            "WrapperEditorIdSameAsSource");

  const auto reply = wrap(patch.get(), source.get(), "000820:Base.esm", "Moved");
  ASSERT_EQ(reply["changed"], true) << reply.dump();
  EXPECT_TRUE(reply["reply"].get<std::string>().starts_with("Copied 000820:Base.esm as wrapper in Patch.esp"));
  EXPECT_EQ(links_from(loaded.saved(patch.get()), "LVLO").size(), 2u);
}

}  // namespace part_test_c_api_plugin_references
