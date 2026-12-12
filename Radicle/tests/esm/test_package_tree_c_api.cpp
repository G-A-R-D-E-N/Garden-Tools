#include "fo4/environment/package_procedure.hpp"
#include "fo4/c_api_behavior.h"
#include "fo4/plugin_core/reader.hpp"
#include "package_tree_fixture.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>

namespace {

namespace fixture = fo4::test::packtree;

struct File {
  std::filesystem::path root;
  std::filesystem::path path;
  radicle_plugin* plugin{nullptr};
  File() {
    root = std::filesystem::temp_directory_path() /
           ("radicle_pack_tree_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Pack.esp";
    const auto bytes = fixture::plugin();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
  }
  ~File() {
    radicle_plugin_destroy(plugin);
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  bool open() { return radicle_plugin_read_file(path.string().c_str(), &plugin) == RADICLE_STATUS_OK; }
};

}  // namespace

TEST(CApiPackageTree, AddsAndRemovesNodesWithOutIndexResetAndNamedRefusals) {
  File file;
  ASSERT_TRUE(file.open());
  const radicle_form_key key{"Pack.esp", 0x800};
  auto* plugin = file.plugin;
  size_t added = 99;
  EXPECT_EQ(radicle_package_procedure_add(plugin, key, 1, "Activate", &added), RADICLE_STATUS_OK);
  EXPECT_NE(added, 0u);
  added = 99;
  EXPECT_EQ(radicle_package_procedure_add(plugin, key, 1, "Travel", &added), RADICLE_STATUS_OK);
  EXPECT_NE(added, 0u);
  added = 99;
  EXPECT_EQ(radicle_package_procedure_add(plugin, key, 2, "Activate", &added), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(added, 0u);
  EXPECT_EQ(radicle_package_procedure_add(plugin, key, 0, nullptr, &added), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_package_procedure_remove(plugin, key, 99), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_package_procedure_remove(plugin, radicle_form_key{"Pack.esp", 0x801}, 2),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_package_procedure_remove(plugin, key, added), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_write_file(plugin, (file.root / "Saved.esp").string().c_str()), RADICLE_STATUS_OK);
  const auto saved = fo4::read_plugin_file(file.root / "Saved.esp");
  const auto* record = fo4::find_record(saved, fo4::FormKey{fo4::PluginKey::from_filename("Saved.esp"),
                                                             fo4::LocalFormId{0x800}});
  ASSERT_NE(record, nullptr);
  const auto decoded = fo4::env::decode_package_procedure(*record);
  EXPECT_TRUE(decoded.decoded);
  EXPECT_EQ(decoded.nodes.size(), 6u);
  EXPECT_EQ(decoded.inputs.size(), 8u);
}

TEST(CApiPackageTree, DecodesAndResolvesProcedureTreeThroughCAbi) {
  using namespace fo4::test;
  ByteWriter out;
  fixture::header(out);
  const auto pack_group = begin_group(out, "PACK", 0);

  const auto tmpl = begin_record(out, "PACK", 0, 0x810);
  {
    ByteWriter pkdt;
    pkdt.u32(0);
    pkdt.u8(0x13);
    pkdt.u8(0);
    pkdt.u8(1);
    pkdt.u8(0);
    pkdt.u16(0);
    pkdt.u16(0);
    write_subrecord(out, "PKDT", pkdt.bytes);
  }
  {
    ByteWriter pkcu;
    pkcu.u32(2);
    pkcu.u32(0);
    pkcu.u32(3);
    write_subrecord(out, "PKCU", pkcu.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Location"));
  {
    ByteWriter pldt;
    pldt.u32(0);
    pldt.u32(0x820);
    pldt.u32(128);
    pldt.u32(0);
    write_subrecord(out, "PLDT", pldt.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Bool"));
  write_subrecord(out, "CNAM", fixture::u8(1));
  fixture::unam(out, 1);
  fixture::unam(out, 3);
  write_subrecord(out, "ANAM", fixture::z("Sequence"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 2);
  fixture::leaf(out, "Travel", {1, 3});
  fixture::leaf(out, "UseItemAt", {1});
  write_subrecord(out, "UNAM", fixture::u8(1));
  write_subrecord(out, "BNAM", fixture::z("Destination"));
  write_subrecord(out, "PNAM", fixture::d(1));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, tmpl);

  const auto inst = begin_record(out, "PACK", 0, 0x811);
  {
    ByteWriter pkdt;
    pkdt.u32(0);
    pkdt.u8(0x12);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u16(0);
    pkdt.u16(0);
    write_subrecord(out, "PKDT", pkdt.bytes);
  }
  {
    ByteWriter pkcu;
    pkcu.u32(1);
    pkcu.u32(0x810);
    pkcu.u32(3);
    write_subrecord(out, "PKCU", pkcu.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Location"));
  {
    ByteWriter pldt;
    pldt.u32(0);
    pldt.u32(0x825);
    pldt.u32(64);
    pldt.u32(0);
    write_subrecord(out, "PLDT", pldt.bytes);
  }
  fixture::unam(out, 1);
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, inst);
  end_group(out, pack_group);

  File file;
  const auto tmpl_path = file.root / "PackTemplate.esp";
  {
    std::ofstream stream(tmpl_path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  const auto path_str = tmpl_path.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);

  const radicle_record* inst_rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{"PackTemplate.esp", 0x811}, &inst_rec), RADICLE_STATUS_OK);

  const radicle_package_procedure_tree* raw_tree = nullptr;
  ASSERT_EQ(radicle_package_procedure_decode(env, inst_rec, &raw_tree), RADICLE_STATUS_OK);
  ASSERT_NE(raw_tree, nullptr);
  EXPECT_EQ(raw_tree->decoded, 1);
  EXPECT_EQ(raw_tree->node_count, 0u);
  radicle_package_procedure_tree_meta raw_meta{};
  ASSERT_EQ(radicle_package_procedure_tree_get_meta(raw_tree, &raw_meta), RADICLE_STATUS_OK);
  EXPECT_EQ(raw_meta.resolved_from_template, 0);
  EXPECT_EQ(raw_meta.version, 3u);
  EXPECT_EQ(raw_meta.template_package.local_id, 0x810u);
  radicle_package_procedure_free(raw_tree);

  const radicle_package_procedure_tree* resolved = nullptr;
  ASSERT_EQ(radicle_package_procedure_resolve(env, inst_rec, &resolved), RADICLE_STATUS_OK);
  ASSERT_NE(resolved, nullptr);
  EXPECT_EQ(resolved->decoded, 1);
  ASSERT_EQ(resolved->input_count, 2u);
  ASSERT_EQ(resolved->node_count, 3u);

  radicle_package_procedure_tree_meta meta{};
  ASSERT_EQ(radicle_package_procedure_tree_get_meta(resolved, &meta), RADICLE_STATUS_OK);
  EXPECT_EQ(meta.resolved_from_template, 1);
  EXPECT_EQ(meta.template_package.local_id, 0x810u);

  radicle_package_procedure_input_detail input0{};
  ASSERT_EQ(radicle_package_procedure_input_get_detail(resolved, 0, &input0), RADICLE_STATUS_OK);
  EXPECT_STREQ(input0.display_name, "Destination");
  EXPECT_EQ(input0.from_template, 0);
  EXPECT_EQ(input0.has_location, 1);
  EXPECT_EQ(input0.location.form.local_id, 0x825u);
  EXPECT_EQ(input0.location.radius, 64);

  radicle_package_procedure_input_detail input1{};
  ASSERT_EQ(radicle_package_procedure_input_get_detail(resolved, 1, &input1), RADICLE_STATUS_OK);
  EXPECT_EQ(input1.from_template, 1);
  EXPECT_EQ(resolved->inputs[1].subrecord_begin, 0u);
  EXPECT_EQ(resolved->inputs[1].subrecord_end, 0u);

  radicle_package_procedure_node_detail root_detail{};
  ASSERT_EQ(radicle_package_procedure_node_get_detail(resolved, 0, &root_detail), RADICLE_STATUS_OK);
  EXPECT_EQ(root_detail.branch_type, RADICLE_PACKAGE_BRANCH_SEQUENCE);

  radicle_package_procedure_node_detail leaf0{};
  ASSERT_EQ(radicle_package_procedure_node_get_detail(resolved, 1, &leaf0), RADICLE_STATUS_OK);
  EXPECT_EQ(leaf0.branch_type, RADICLE_PACKAGE_BRANCH_PROCEDURE);
  ASSERT_EQ(leaf0.input_binding_count, 2u);
  EXPECT_EQ(leaf0.input_bindings[0], 1u);
  EXPECT_EQ(leaf0.input_bindings[1], 3u);

  radicle_package_procedure_node_detail leaf1{};
  ASSERT_EQ(radicle_package_procedure_node_get_detail(resolved, 2, &leaf1), RADICLE_STATUS_OK);
  EXPECT_STREQ(resolved->nodes[2].name, "UseItemAt");
  ASSERT_EQ(leaf1.input_binding_count, 1u);
  EXPECT_EQ(leaf1.input_bindings[0], 1u);

  EXPECT_EQ(radicle_package_procedure_input_get_detail(resolved, 9, &input0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_package_procedure_node_get_detail(resolved, 9, &leaf0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_package_procedure_tree_get_meta(nullptr, &meta), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_package_procedure_free(resolved);
  radicle_env_destroy(env);
}
