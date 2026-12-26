#include "fo4/previs/filtered_oc_bake.hpp"
#include "fo4/nif/nif.hpp"
#include "nif_fixture.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using fo4::FormKey;
using fo4::LocalFormId;
using fo4::PluginKey;
using fo4::previs::BakeOcStatus;
using fo4::previs::OcBakeFilterRules;
using fo4::previs::OcFilterCandidate;
using fo4::previs::OcFilterObject;
using fo4::previs::OcObjectMesh;
using fo4::previs::PrecombineModelGroup;
using fo4::previs::PrecombinePlan;
using fo4::previs::PrecombinePlanInstance;

FormKey make_key(std::uint32_t local_id) {
  return FormKey(PluginKey::from_filename("TestPlugin.esp"), LocalFormId{local_id});
}

void put_u32(std::vector<std::byte>& out, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    out[at + i] = static_cast<std::byte>((value >> (8u * i)) & 0xFFu);
  }
}

void put_f32(std::vector<std::byte>& out, std::size_t at, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, at, bits);
}

std::vector<std::byte> make_donor_shared_extra() {
  constexpr std::size_t prefix = 4;
  constexpr std::size_t body = 28 + (8 + 32 + 4 + 72 + 8);
  std::vector<std::byte> out(prefix + body, std::byte{0});
  put_u32(out, 0, 0u);  // NiExtraData name string index 0
  put_u32(out, prefix + 8, 1u);
  put_u32(out, prefix + 12, 1u);
  put_u32(out, prefix + 24, 1u);  // 1 donor object
  put_u32(out, prefix + 28, 0xA1A1A1A1u);
  put_u32(out, prefix + 32, 0x1000u);
  std::size_t pos = prefix + 36;
  put_u32(out, pos, 300u);
  put_u32(out, pos + 4, 3u);
  put_u32(out, pos + 8, 200u);
  put_u32(out, pos + 12, 0u);
  put_u32(out, pos + 16, 100u);
  put_u32(out, pos + 20, 600u);
  put_u32(out, pos + 24, 50u);
  put_u32(out, pos + 28, 900u);
  pos += 32;
  put_u32(out, pos, 1u);  // combined_count = 1
  pos += 4;
  put_f32(out, pos + 4, 1.0f);
  put_f32(out, pos + 20, 1.0f);
  put_f32(out, pos + 36, 1.0f);
  put_f32(out, pos + 52, 1.0f);
  pos += 72;
  put_u32(out, pos, 5u);
  put_u32(out, pos + 4, 0u);
  return out;
}

std::vector<std::byte> make_triangle_vertices() {
  std::vector<std::byte> bytes;
  for (int i = 0; i < 3; ++i) {
    nif_fixture::Vertex v{};
    v.position[0] = static_cast<float>(i);
    v.position[1] = static_cast<float>(i == 2 ? 1 : 0);
    v.position[2] = 0.0f;
    const auto encoded = nif_fixture::encode_vertex(v);
    bytes.insert(bytes.end(), encoded.begin(), encoded.end());
  }
  return bytes;
}

std::vector<std::byte> make_stat_nif() {
  const auto verts = make_triangle_vertices();
  const auto root = nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1});
  const auto shape = nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 44, -1, -1,
                                              -1, verts, {0, 1, 2});
  return nif_fixture::build_nif({"Root", "StatShape"}, {root, shape}, {0});
}

std::vector<std::byte> make_oc_shell_nif() {
  const auto verts = make_triangle_vertices();
  const auto root = nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1});
  const auto shape = nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 44, -1, -1,
                                              -1, verts, {0, 1, 2});
  const nif_fixture::Block extra{"BSPackedCombinedSharedGeomDataExtra", make_donor_shared_extra()};
  return nif_fixture::build_nif({"Root", "ShellShape"}, {root, shape, extra}, {0});
}

OcObjectMesh make_mesh(std::uint32_t offset, std::uint32_t vertices, std::uint32_t tris, float radius = 12.0f) {
  OcObjectMesh mesh;
  mesh.vertex_desc = 5u;
  mesh.vertex_count = vertices;
  mesh.triangle_count = {tris, tris / 2u, 0u};
  mesh.data_offset = offset;
  mesh.local_center[0] = 1.0f;
  mesh.local_center[1] = 2.0f;
  mesh.local_center[2] = 3.0f;
  mesh.local_radius = radius;
  return mesh;
}

OcFilterCandidate make_candidate(std::uint32_t id, float x, std::string edid = {}, float scale = 1.0f) {
  OcFilterCandidate c;
  c.reference = make_key(id);
  c.editor_id = std::move(edid);
  c.placement.xform = fo4::previs::placement_transform_from_euler(x, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, scale);
  return c;
}

TEST(PrevisFilteredOcBake, AppliesEligibilityAndExclusionRulesWithExactCounts) {
  OcFilterObject kept_obj;
  kept_obj.model_path = "Architecture\\House\\Wall01.nif";
  kept_obj.mesh = make_mesh(0x200u, 120u, 80u);

  auto good_a = make_candidate(0x100u, 10.0f, "KeepMeA");
  auto good_b = make_candidate(0x101u, 20.0f, "KeepMeB");
  auto excluded_ref = make_candidate(0x102u, 30.0f, "ExcludedByRef");
  auto excluded_edid = make_candidate(0x103u, 40.0f, "DoNotCombine_01");
  auto disabled = make_candidate(0x104u, 50.0f);
  disabled.initially_disabled = true;
  auto scripted = make_candidate(0x105u, 60.0f);
  scripted.scripted = true;
  auto enable_parent = make_candidate(0x106u, 70.0f);
  enable_parent.has_enable_parent = true;
  auto linked = make_candidate(0x107u, 80.0f);
  linked.has_linked_ref = true;
  auto workshop = make_candidate(0x108u, 90.0f);
  workshop.workshop_item = true;
  auto non_occluder = make_candidate(0x109u, 100.0f);
  non_occluder.occludes = false;
  auto bad_scale = make_candidate(0x10Au, 110.0f, "", 0.0f);
  auto pred_rejected = make_candidate(0x10Bu, 120.0f, "SkipByPredicate");

  kept_obj.candidates = {good_b, disabled, excluded_ref, scripted, enable_parent, linked,
                         workshop, non_occluder, bad_scale, pred_rejected, excluded_edid, good_a};

  OcFilterObject excluded_model_obj;
  excluded_model_obj.model_path = "Props/Clutter/TrashCan.nif";
  excluded_model_obj.mesh = make_mesh(0x400u, 40u, 20u);
  excluded_model_obj.candidates = {make_candidate(0x200u, 1.0f)};

  OcFilterObject bad_bounds_obj;
  bad_bounds_obj.model_path = "Props\\ZeroBounds.nif";
  bad_bounds_obj.mesh = make_mesh(0x600u, 40u, 20u, 0.0f);
  bad_bounds_obj.candidates = {make_candidate(0x300u, 2.0f)};

  OcFilterObject below_min_obj;
  below_min_obj.model_path = "Architecture\\House\\SinglePost.nif";
  below_min_obj.mesh = make_mesh(0x800u, 32u, 16u);
  below_min_obj.candidates = {make_candidate(0x400u, 3.0f)};

  OcBakeFilterRules rules;
  rules.exclude_references.insert(make_key(0x102u));
  rules.exclude_editor_ids.insert("donotcombine_01");
  rules.exclude_model_paths.insert("props\\clutter\\trashcan.nif");
  rules.skip_linked_ref = true;
  rules.skip_workshop_items = true;
  rules.occluders_only = true;
  rules.min_instances_per_object = 2;
  rules.predicate = [](std::string_view, const OcFilterCandidate& c) { return c.editor_id != "SkipByPredicate"; };

  const std::vector<OcFilterObject> input{excluded_model_obj, bad_bounds_obj, below_min_obj, kept_obj};
  const auto res = fo4::previs::filter_oc_objects(input, rules);

  ASSERT_EQ(res.status, BakeOcStatus::ok);
  EXPECT_EQ(res.counts.candidates_considered, 15u);
  EXPECT_EQ(res.counts.candidates_kept, 2u);
  EXPECT_EQ(res.counts.excluded_by_reference, 1u);
  EXPECT_EQ(res.counts.excluded_by_editor_id, 1u);
  EXPECT_EQ(res.counts.excluded_by_model_path, 1u);
  EXPECT_EQ(res.counts.excluded_disabled, 1u);
  EXPECT_EQ(res.counts.excluded_scripted, 1u);
  EXPECT_EQ(res.counts.excluded_enable_parent, 1u);
  EXPECT_EQ(res.counts.excluded_linked_ref, 1u);
  EXPECT_EQ(res.counts.excluded_workshop, 1u);
  EXPECT_EQ(res.counts.excluded_non_occluder, 1u);
  EXPECT_EQ(res.counts.excluded_scale, 1u);
  EXPECT_EQ(res.counts.excluded_invalid_bounds, 1u);
  EXPECT_EQ(res.counts.excluded_by_predicate, 1u);
  EXPECT_EQ(res.counts.excluded_below_min_instances, 1u);

  ASSERT_EQ(res.baked_objects.size(), 1u);
  ASSERT_EQ(res.kept_references.size(), 2u);
  EXPECT_EQ(res.kept_references[0], make_key(0x100u));
  EXPECT_EQ(res.kept_references[1], make_key(0x101u));
}

TEST(PrevisFilteredOcBake, BakesDeterministicOcNifBytesRegardlessOfInputOrder) {
  const auto stat_bytes = make_stat_nif();
  const auto shell_bytes = make_oc_shell_nif();
  constexpr std::uint32_t k_csg_hash = 0x12345678u;

  OcFilterObject obj_a;
  obj_a.model_path = "Meshes\\Architecture\\Alpha.nif";
  obj_a.mesh = make_mesh(0x1000u, 200u, 100u, 5.0f);
  obj_a.candidates = {make_candidate(0x20u, 25.0f, "", 2.0f), make_candidate(0x10u, 5.0f, "", 1.0f)};

  OcFilterObject obj_b;
  obj_b.model_path = "Meshes/Architecture/Beta.nif";
  obj_b.mesh = make_mesh(0x2000u, 150u, 60u, 8.0f);
  obj_b.candidates = {make_candidate(0x30u, 40.0f, "", 1.5f)};

  const std::vector<OcFilterObject> order_ab{obj_a, obj_b};
  OcFilterObject obj_a_rev = obj_a;
  std::swap(obj_a_rev.candidates[0], obj_a_rev.candidates[1]);
  const std::vector<OcFilterObject> order_ba{obj_b, obj_a_rev};

  const auto bake_ab = fo4::previs::bake_oc_filtered_image(stat_bytes, shell_bytes, k_csg_hash, order_ab);
  const auto bake_ba = fo4::previs::bake_oc_filtered_image(stat_bytes, shell_bytes, k_csg_hash, order_ba);

  ASSERT_EQ(bake_ab.status, BakeOcStatus::ok);
  ASSERT_EQ(bake_ba.status, BakeOcStatus::ok);
  EXPECT_EQ(bake_ab.oc_nif_bytes, bake_ba.oc_nif_bytes);
  EXPECT_EQ(bake_ab.kept_references, (std::vector<FormKey>{make_key(0x10u), make_key(0x20u), make_key(0x30u)}));

  const auto nif = fo4::nif::read_nif(bake_ab.oc_nif_bytes);
  bool found_extra = false;
  for (const auto& block : nif.blocks()) {
    if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
    found_extra = true;
    const auto extra = std::span<const std::byte>(bake_ab.oc_nif_bytes).subspan(block.offset, block.size);
    const auto header = fo4::previs::read_shared_geom_header(extra);
    ASSERT_TRUE(header.has_value());
    ASSERT_EQ(header->objects.size(), 2u);
    EXPECT_EQ(header->objects[0].file_hash, k_csg_hash);
    EXPECT_EQ(header->objects[0].data_offset, 0x1000u);
    EXPECT_EQ(header->objects[0].combined_count, 2u);
    EXPECT_EQ(header->objects[1].file_hash, k_csg_hash);
    EXPECT_EQ(header->objects[1].data_offset, 0x2000u);
    EXPECT_EQ(header->objects[1].combined_count, 1u);

    fo4::previs::SharedCombinedRecordXform rec0{};
    fo4::previs::SharedCombinedRecordXform rec1{};
    ASSERT_TRUE(fo4::previs::read_shared_combined_record_xform(extra, 0, 0, rec0));
    ASSERT_TRUE(fo4::previs::read_shared_combined_record_xform(extra, 0, 1, rec1));
    EXPECT_FLOAT_EQ(rec0.translation[0], 5.0f);
    EXPECT_FLOAT_EQ(rec0.bound_radius, 5.0f);
    EXPECT_FLOAT_EQ(rec1.translation[0], 25.0f);
    EXPECT_FLOAT_EQ(rec1.bound_radius, 10.0f);
  }
  EXPECT_TRUE(found_extra);
}

TEST(PrevisFilteredOcBake, ConvertsFromPlanAndAppliesAllowlistAndDiskRoundTrip) {
  PrecombinePlan plan;
  plan.cell = make_key(0x1u);
  plan.plugin = "TestPlugin.esp";

  PrecombineModelGroup group_kept;
  group_kept.model_path = "Architecture\\Wall.nif";
  PrecombinePlanInstance inst_a;
  inst_a.reference = make_key(0x50u);
  inst_a.editor_id = "WallA";
  inst_a.transform.x = 12.0f;
  inst_a.scale = 1.0f;
  PrecombinePlanInstance inst_b;
  inst_b.reference = make_key(0x51u);
  inst_b.editor_id = "WallB";
  inst_b.transform.x = 24.0f;
  inst_b.scale = 1.0f;
  group_kept.instances = {inst_b, inst_a};

  PrecombineModelGroup group_unmapped;
  group_unmapped.model_path = "Architecture\\MissingMesh.nif";
  group_unmapped.instances = {inst_a};

  plan.groups = {group_kept, group_unmapped};

  const auto objects = fo4::previs::oc_filter_objects_from_plan(
      plan, [](std::string_view path) -> std::optional<OcObjectMesh> {
        if (path == "Architecture\\Wall.nif") return make_mesh(0x3000u, 80u, 40u, 6.0f);
        return std::nullopt;
      });
  ASSERT_EQ(objects.size(), 1u);

  OcBakeFilterRules rules;
  rules.include_references.insert(make_key(0x50u));

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("radicle_filtered_oc_" + std::to_string(stamp));
  std::filesystem::create_directories(dir);
  const auto stat_path = dir / "stat.nif";
  const auto shell_path = dir / "shell_OC.nif";
  const auto out_path = dir / "out" / "00000001_00000001_OC.NIF";

  const auto write_bin = [](const std::filesystem::path& p, const std::vector<std::byte>& data) {
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  };
  write_bin(stat_path, make_stat_nif());
  write_bin(shell_path, make_oc_shell_nif());

  const auto res = fo4::previs::bake_oc_filtered(stat_path, shell_path, 0xCAFEBABEu, objects, rules, out_path);
  EXPECT_EQ(res.status, BakeOcStatus::ok);
  EXPECT_EQ(res.counts.excluded_by_allowlist, 1u);
  EXPECT_EQ(res.kept_references, (std::vector<FormKey>{make_key(0x50u)}));
  EXPECT_TRUE(std::filesystem::exists(out_path));
  EXPECT_EQ(std::filesystem::file_size(out_path), res.oc_nif_bytes.size());

  const auto missing = fo4::previs::bake_oc_filtered(dir / "missing.nif", shell_path, 0x1u, objects, rules, out_path);
  EXPECT_EQ(missing.status, BakeOcStatus::io_error);

  OcFilterObject bad_geom;
  bad_geom.model_path = "Bad.nif";
  bad_geom.mesh = make_mesh(0x10u, 0u, 10u, 4.0f);
  bad_geom.candidates = {make_candidate(0x99u, 0.0f)};
  const auto bad_res = fo4::previs::filter_oc_objects(std::span<const OcFilterObject>(&bad_geom, 1));
  EXPECT_EQ(bad_res.status, BakeOcStatus::invalid_input);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

}  // namespace
