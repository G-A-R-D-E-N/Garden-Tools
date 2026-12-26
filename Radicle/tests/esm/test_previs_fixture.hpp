#pragma once
#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/core/error.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/uvd.hpp"
#include "nif_build.hpp"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace test_previs_shared {
namespace en = fo4::test::envnode;
using fo4::test::previs::bytes_of;
using fo4::test::previs::find_issue;
using fo4::test::previs::make_uvd_bytes;
inline std::vector<std::byte> make_previs_plugin() {
  const auto visi_cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"VISI", {std::byte{0x34}, std::byte{0x12}}},
                                  {"RVIS", en::bytes_of({0x801})}, {"XPRI", en::bytes_of({0x810})}});
  fo4::test::ByteWriter xcri;
  xcri.u32(1);
  xcri.u32(2);
  xcri.u32(0x55);
  xcri.u32(0x810);
  xcri.u32(0x56);
  const auto pcmb_cell = en::rec("CELL", 0x801, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}},
                                  {"XCRI", xcri.bytes}});
  const auto bad_xcri = en::rec("CELL", 0x802, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}},
                                 {"XCRI", bytes_of({1, 1, 0x55, 0x01})}});
  return en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {visi_cell, pcmb_cell, bad_xcri})})})});
}
inline const fo4::previs::CellDiagnosis* find_cell(const std::vector<fo4::previs::CellDiagnosis>& report, std::uint32_t local) {
  for (const auto& entry : report) { if ((entry.cell.local().value() & 0xFFFFFFu) == local) return &entry; }
  return nullptr;
}
constexpr std::uint32_t k_foreign_vertices = 100;
constexpr std::uint32_t k_foreign_triangles = 20;
constexpr std::uint64_t k_foreign_desc = 0x0001B00000430205ull;
inline std::vector<std::byte> oc_nif_stamped_with(std::uint32_t file_hash) {
  nif_build::Writer extra;
  extra.i32(-1);
  extra.u64(k_foreign_desc);
  extra.u32(k_foreign_vertices);
  extra.u32(k_foreign_triangles);
  extra.u64(0u);
  extra.u32(1u);
  extra.u32(file_hash);
  extra.u32(0u);
  extra.u32(k_foreign_vertices);
  extra.u32(3u);
  extra.u32(k_foreign_triangles);
  extra.u32(0u);
  extra.u32(0u);
  extra.u32(3u * k_foreign_triangles);
  extra.u32(0u);
  extra.u32(3u * k_foreign_triangles);
  extra.u32(1u);
  extra.u32(0u);
  for (const float value : {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}) { extra.f32(value); }
  extra.u64(k_foreign_desc);
  nif_build::Writer root;
  root.i32(-1);
  root.u32(1u);
  root.i32(1);
  root.i32(-1);
  root.u32(0u);
  root.transform(fo4::nif::Transform{});
  root.i32(-1);
  root.u32(0u);
  return nif_build::build_nif( {}, {nif_build::Block{"NiNode", root.bytes()}, nif_build::Block{"BSPackedCombinedSharedGeomDataExtra", extra.bytes()}}, {0});
}
inline std::vector<std::byte> csg_with_one_row_at(std::uint32_t row_offset) {
  fo4::previs::CsgFile file;
  fo4::previs::CsgRow row{};
  const std::uint32_t fields[5] = {row_offset, 0x00430205u, 0x0001B000u, k_foreign_vertices, 3u * k_foreign_triangles};
  for (std::size_t field = 0; field < 5; ++field) {
    for (std::size_t byte = 0; byte < 4; ++byte) { row.bytes[field * 4 + byte] = static_cast<std::byte>((fields[field] >> (8 * byte)) & 0xFFu); }
  }
  file.rows.push_back(row);
  const std::size_t stream = row_offset + k_foreign_vertices * 20u + 3u * k_foreign_triangles * 2u;
  for (std::size_t at = 0; at < stream; at += fo4::previs::k_csg_inflated_chunk_max) {
    const auto length = std::min(fo4::previs::k_csg_inflated_chunk_max, stream - at);
    file.chunks.push_back(fo4::test::zlib_compress(std::vector<std::byte>(length)));
  }
  return fo4::previs::write_csg(file);
}
class PrevisLoadOrderTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_previs_" + std::to_string(id));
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
  std::optional<fo4::previs::CellCsgAnswer> folderless_oc_answer(std::uint32_t mod_row_offset) {
    const auto base_cell = en::rec("CELL", 0x800);
    const auto mod_cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}});
    const auto base_plugin = en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {base_cell})})})});
    const auto mod_plugin = en::make_plugin( {"Fallout4.esm"}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {mod_cell})})})});
    const std::filesystem::path paths[] = {write("Fallout4.esm", base_plugin), write("Mod.esp", mod_plugin)};
    const auto env = fo4::env::Environment::load(paths);
    std::filesystem::create_directories(root_ / "Meshes" / "PreCombined" / "Fallout4.esm");
    write("Meshes/PreCombined/Fallout4.esm/00000800_00000050_OC.NIF", oc_nif_stamped_with(fo4::previs::csg_file_hash("Mod.esp")));
    write("Mod - Geometry.csg", csg_with_one_row_at(mod_row_offset));
    const std::filesystem::path roots[]{root_};
    const auto data = fo4::previs::PrevisData::load(roots, env);
    const auto base = env.find_plugin("Fallout4.esm");
    if (!base.has_value()) return std::nullopt;
    const auto cell = fo4::FormKey{env.plugins()[*base].key, fo4::LocalFormId{0x800}};
    const std::uint32_t ids[]{0x50u};
    return data.indexes().csg_rows(cell, ids);
  }
  std::filesystem::path root_;
};
inline void write_tome_archive(const std::filesystem::path& path, const std::string& entry_path, const std::vector<std::byte>& tome) {
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = entry_path;
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(tome));
  archive.entries = {entry};
  fo4::archive::write_ba2_general_file(archive, path);
}
// The report must compute its inputs from an Environment plus index answers;
// a malformed CELL must be reported, never thrown.
// Constraint: a tome that exists but could not be read must be reported as unreadable, never as invalid.
// Missing index answers require skips: the same load order is not condemned.
// Regression: an override whose plugin ships no previs containers must skip, not condemn the cell.
// Regression: the override skip must not hide a stale PCMB that the cell itself proves.
// Regression: a light plugin must skip its cells instead of receiving a full-plugin verdict.
// Regression: a scan without Fallout4.esm must not attribute three-part OC NIFs to plugin 0.
// Regression: a CELL that cannot be decoded must skip, never become a broken verdict.
// Regression: an invalid CDX must still count as a shipped container for the override rule.
// Regression: a higher-priority asset root must win, including loose files over archives in one root.
// Detects: a container that validates but whose last chunk does not inflate must skip the geometry check, not answer silence.
// Regression: a clean-mode .psg must be reported unsupported and never counted as CSG geometry.
// Regression: a loose tome must win over the archive copy, and archive paths must parse folded.
// Detects: a file-name-sorted archive winning over a later game-loaded archive that holds the same entry; the later archive must win.
// Detects: a loose tome losing to an archive copy in its own root when several archives hold the entry; the loose file must win.
// Winner invariant: a mod override of a base cell must not be reported as missing its _OC NIFs, which sit under the winning plugin's folder.
// Winner invariant: the geometry check must read the winning plugin's container when it and the Form-ID owner both hold the _OC NIF.
// Invariant: an object stamped with a loaded plugin's file hash is judged against that plugin's container, wherever its _OC.NIF is stored.
// Detects: a folderless _OC.NIF whose hashed container lacks the row must be broken, never clean and never a skip.
// Constraint: a tome that exists but cannot be read must not be reported as invalid, since the file may be fine.
// Constraint: an archive of a plugin that is not in the load order must not be mounted, or its entries make a cell look covered.
// Regression: a malformed or duplicate RVIS must not make decode_cell throw for the water caller.
// Detects: a malformed RVIS decoding as an absent root, which hid a broken cell; malformed must report broken and absent must not.
inline std::vector<std::byte> make_xcri_version_plugin() {
  fo4::test::ByteWriter xcri;
  xcri.u32(1);
  xcri.u32(2);
  xcri.u32(0x55);
  xcri.u32(0x810);
  xcri.u32(0x56);
  const auto ok = en::rec("CELL", 0x900, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}}, {"XCRI", xcri.bytes}});
  const auto malformed = en::rec("CELL", 0x901, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}},
                                  {"XCRI", bytes_of({1, 1, 0x55, 0x01})}});
  const auto unmeasured = en::rec("CELL", 0x902, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}},
                                   {"XCRI", xcri.bytes}}, 0, 0x71);
  return en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {ok, malformed, unmeasured})})})});
}
// A malformed XCRI in a mod must not fail the whole cell read and must be reported.
// An XCRI below the measured form version must skip, never parse or condemn.
}  // namespace test_previs_shared
