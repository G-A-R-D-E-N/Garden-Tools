#include "c_api_test_common.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_material_file.h"
#include "fo4/c_api_materials.h"
#include "fo4/c_api_nif.h"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/nif/nif_write.hpp"
#include "material_asset_test_support.hpp"
#include "material_file_builder.hpp"

namespace part_test_c_api_material_file {
namespace {

const uint8_t* as_u8(const std::vector<std::byte>& bytes) {
  return reinterpret_cast<const uint8_t*>(bytes.data());
}

std::string take_text(uint8_t* bytes, size_t size) {
  std::string text;
  if (bytes && size != 0) {
    text.assign(reinterpret_cast<const char*>(bytes), size);
  }
  radicle_free_bytes(bytes);
  return text;
}

std::vector<std::byte> take_written(const radicle_material_file* file) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_material_file_write(file, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::byte> out(size);
  if (bytes && size != 0) {
    std::memcpy(out.data(), bytes, size);
  }
  radicle_free_bytes(bytes);
  return out;
}

radicle_material_file* open_material(const std::vector<std::byte>& bytes) {
  radicle_material_file* file = nullptr;
  EXPECT_EQ(radicle_material_file_read(as_u8(bytes), bytes.size(), &file), RADICLE_STATUS_OK)
      << radicle_last_error();
  return file;
}

radicle_status set_text(radicle_material_file* file, const char* name, const std::string& text) {
  return radicle_material_file_set_string(file, name, reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

}  // namespace

TEST(CApiMaterialFile, ReadsFormatVersionAndFieldTable) {
  const auto bytes = fo4::test::material_bgem({.version = 2});
  radicle_material_file* file = open_material(bytes);
  ASSERT_NE(file, nullptr);

  radicle_material_format format = RADICLE_MATERIAL_FORMAT_BGSM;
  ASSERT_EQ(radicle_material_file_format(file, &format), RADICLE_STATUS_OK);
  EXPECT_EQ(format, RADICLE_MATERIAL_FORMAT_BGEM);

  uint32_t version = 0;
  ASSERT_EQ(radicle_material_file_version(file, &version), RADICLE_STATUS_OK);
  EXPECT_EQ(version, 2u);

  size_t count = 0;
  ASSERT_EQ(radicle_material_file_field_count(file, &count), RADICLE_STATUS_OK);
  EXPECT_GT(count, 0u);

  uint8_t* name = nullptr;
  size_t name_size = 0;
  ASSERT_EQ(radicle_material_file_field_name(file, 0, &name, &name_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name, name_size), "Signature");

  radicle_material_field_type type = RADICLE_MATERIAL_FIELD_STRING;
  ASSERT_EQ(radicle_material_file_field_type(file, 0, &type), RADICLE_STATUS_OK);
  EXPECT_EQ(type, RADICLE_MATERIAL_FIELD_U32);

  radicle_material_file_destroy(file);
}

TEST(CApiMaterialFile, GetsSetsAndWritesTypedFields) {
  const auto bytes = fo4::test::material_bgsm({.version = 20, .emit = true});
  radicle_material_file* file = open_material(bytes);
  ASSERT_NE(file, nullptr);

  uint8_t emit = 0;
  ASSERT_EQ(radicle_material_file_get_bool(file, "EmitEnabled", &emit), RADICLE_STATUS_OK);
  EXPECT_EQ(emit, 1);

  radicle_material_color3 color{};
  ASSERT_EQ(radicle_material_file_get_color3(file, "EmittanceColor", &color), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(color.r, 0.25F);
  EXPECT_FLOAT_EQ(color.g, 0.5F);
  EXPECT_FLOAT_EQ(color.b, 0.75F);

  float smoothness = 0.0F;
  ASSERT_EQ(radicle_material_file_get_f32(file, "smoothness", &smoothness), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(smoothness, 0.5F);

  uint32_t tile_flags = 0;
  ASSERT_EQ(radicle_material_file_get_u32(file, "TileFlags", &tile_flags), RADICLE_STATUS_OK);
  EXPECT_EQ(tile_flags, 0x80000003u);

  uint8_t alpha_ref = 0;
  ASSERT_EQ(radicle_material_file_get_u8(file, "AlphaTestRef", &alpha_ref), RADICLE_STATUS_OK);
  EXPECT_EQ(alpha_ref, 128);

  uint8_t* text = nullptr;
  size_t text_size = 0;
  ASSERT_EQ(radicle_material_file_get_string(file, "NormalTexture", &text, &text_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(text, text_size), "NoNul");

  ASSERT_EQ(radicle_material_file_get_string(file, "RootMaterialPath", &text, &text_size), RADICLE_STATUS_OK);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(text_size, 0u);

  ASSERT_EQ(radicle_material_file_set_f32(file, "Smoothness", 0.25F), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_material_file_set_bool(file, "EmitEnabled", 0), RADICLE_STATUS_OK);
  const radicle_material_color3 next{0.1F, 0.2F, 0.3F};
  ASSERT_EQ(radicle_material_file_set_color3(file, "EmittanceColor", &next), RADICLE_STATUS_OK);
  ASSERT_EQ(set_text(file, "DiffuseTexture", "Textures/new.dds"), RADICLE_STATUS_OK);

  const auto written = take_written(file);
  radicle_material_file_destroy(file);

  radicle_material_file* reread = open_material(written);
  ASSERT_NE(reread, nullptr);
  ASSERT_EQ(radicle_material_file_get_bool(reread, "EmitEnabled", &emit), RADICLE_STATUS_OK);
  EXPECT_EQ(emit, 0);
  EXPECT_EQ(radicle_material_file_get_color3(reread, "EmittanceColor", &color), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_material_file_get_f32(reread, "Smoothness", &smoothness), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(smoothness, 0.25F);
  ASSERT_EQ(radicle_material_file_get_string(reread, "DiffuseTexture", &text, &text_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(text, text_size), "Textures/new.dds");
  radicle_material_file_destroy(reread);
}

TEST(CApiMaterialFile, ReportsStatusesForBadInput) {
  const std::vector<std::byte> bad_magic(4, std::byte{0});
  radicle_material_file* file = nullptr;
  EXPECT_EQ(radicle_material_file_read(as_u8(bad_magic), bad_magic.size(), &file), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(file, nullptr);
  EXPECT_NE(std::strlen(radicle_last_error()), 0u);

  const auto bytes = fo4::test::material_bgem({.version = 2});
  const std::vector<std::byte> truncated(bytes.begin(), bytes.begin() + 10);
  EXPECT_EQ(radicle_material_file_read(as_u8(truncated), truncated.size(), &file), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(file, nullptr);

  file = open_material(bytes);
  ASSERT_NE(file, nullptr);

  uint32_t value = 0;
  EXPECT_EQ(radicle_material_file_get_u32(file, "NoSuchField", &value), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_material_file_get_u32(file, "BaseTexture", &value), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_u32(file, "Version", 3), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_u32(file, "Signature", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_u32(file, "NoSuchField", 1), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_material_file_set_f32(file, "BaseTexture", 1.0F), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_material_field_type type = RADICLE_MATERIAL_FIELD_BOOL;
  EXPECT_EQ(radicle_material_file_field_type(file, 100000, &type), RADICLE_STATUS_INVALID_ARGUMENT);
  uint8_t* name = nullptr;
  size_t name_size = 0;
  EXPECT_EQ(radicle_material_file_field_name(file, 100000, &name, &name_size), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_material_file_destroy(file);
}

TEST(CApiMaterialFile, NullArgumentsReturnInvalidArgument) {
  const auto bytes = fo4::test::material_bgem({.version = 2});
  radicle_material_file* file = nullptr;
  radicle_material_format format{};
  uint32_t version = 0;
  size_t count = 0;
  uint8_t* out = nullptr;
  size_t size = 0;
  uint8_t flag = 0;
  float real = 0.0F;
  radicle_material_color3 color{};
  radicle_material_field_type type{};

  EXPECT_EQ(radicle_material_file_read(nullptr, 4, &file), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_read(as_u8(bytes), bytes.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_format(nullptr, &format), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_version(nullptr, &version), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_field_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_field_name(nullptr, 0, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_field_type(nullptr, 0, &type), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_get_bool(nullptr, "EmitEnabled", &flag), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_get_f32(nullptr, "Smoothness", &real), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_get_color3(nullptr, "EmittanceColor", &color), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_get_string(nullptr, "BaseTexture", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_write(nullptr, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_bool(nullptr, "EmitEnabled", 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_color3(nullptr, "EmittanceColor", &color), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_string(nullptr, "BaseTexture", nullptr, 0), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_material_file_destroy(nullptr);

  file = open_material(bytes);
  ASSERT_NE(file, nullptr);
  EXPECT_EQ(radicle_material_file_get_bool(file, nullptr, &flag), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_get_color3(file, "EmittanceColor", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_write(file, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_color3(file, "EmittanceColor", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_file_set_string(file, "BaseTexture", nullptr, 3), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_material_file_destroy(file);
}
}  // namespace part_test_c_api_material_file

namespace part_test_c_api_material_resolved {
using namespace resolved_fixture;

namespace {

constexpr const char* k_box = "Materials\\Props\\Box.bgsm";

struct Handles {
  radicle_nif* nif{nullptr};
  radicle_assets* assets{nullptr};
  radicle_resolved_material* material{nullptr};

  Handles(const std::vector<std::byte>& nif_bytes, const fo4::test::TempDataDir& dir) {
    EXPECT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(nif_bytes.data()), nif_bytes.size(), &nif),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const std::string root = dir.path().string();
    const char* roots[] = {root.c_str()};
    EXPECT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();
  }
  Handles(const Handles&) = delete;
  Handles& operator=(const Handles&) = delete;
  ~Handles() {
    radicle_resolved_material_free(material);
    radicle_assets_destroy(assets);
    radicle_nif_destroy(nif);
  }
};

Scene boxed() {
  Scene scene;
  scene.material = k_box;
  scene.slots = {"textures\\a_d.dds"};
  return scene;
}

}  // namespace

// Detects: an own BGSM that must cross the C boundary with its paths, ten texture slots, alpha mode and blend factors intact.
TEST(CApiMaterialResolved, ResolveMustCarryTheBgsmValuesAcrossTheAbi) {
  fo4::test::TempDataDir dir;
  put(dir, "materials/props/box.bgsm", bgsm());
  Handles h(lighting_bytes(boxed()), dir);

  ASSERT_EQ(radicle_material_resolve(h.nif, 0, h.assets, &h.material), RADICLE_STATUS_OK) << radicle_last_error();

  ASSERT_NE(h.material, nullptr);
  EXPECT_EQ(h.material->source, RADICLE_RESOLVED_MATERIAL_SOURCE_BGSM);
  EXPECT_STREQ(h.material->nif_material_path, "materials/props/box.bgsm");
  EXPECT_STREQ(h.material->material_path, "materials/props/box.bgsm");
  ASSERT_EQ(h.material->texture_count, 10U);
  EXPECT_STREQ(h.material->textures[0], "textures/d.dds");
  EXPECT_STREQ(h.material->textures[1], "textures/nonul");
  EXPECT_STREQ(h.material->textures[9], "");
  EXPECT_EQ(h.material->alpha_mode, RADICLE_RESOLVED_ALPHA_MODE_BLEND);
  EXPECT_EQ(h.material->blend_src, 6);
  EXPECT_EQ(h.material->blend_dst, 7);
  EXPECT_EQ(h.material->two_sided, 1);
  EXPECT_FLOAT_EQ(h.material->uv_scale[0], 1.5F);
  EXPECT_EQ(h.material->swapped, 0);
  EXPECT_EQ(h.material->has_color_remapping_index, 0);
  EXPECT_EQ(h.material->warning_count, 0U);
}

// Detects: a missing material file that must come back as a warning string on the handle, not as a failed status.
TEST(CApiMaterialResolved, MissingMaterialMustBeAWarningNotAFailure) {
  fo4::test::TempDataDir dir;
  Handles h(lighting_bytes(boxed()), dir);

  ASSERT_EQ(radicle_material_resolve(h.nif, 0, h.assets, &h.material), RADICLE_STATUS_OK) << radicle_last_error();

  EXPECT_EQ(h.material->source, RADICLE_RESOLVED_MATERIAL_SOURCE_NIF_ONLY);
  EXPECT_STREQ(h.material->textures[0], "textures/a_d.dds");
  ASSERT_GE(h.material->warning_count, 1U);
  EXPECT_NE(std::string(h.material->warnings[0]).find("material not found"), std::string::npos);
}

// Detects: a swap passed through the ABI that must re-resolve the handle in place and report out_applied, not leave stale pointers.
TEST(CApiMaterialResolved, ApplySwapMustReResolveTheHandleInPlace) {
  fo4::test::TempDataDir dir;
  put(dir, "materials/props/box.bgsm", bgsm());
  auto rust = bgsm();
  ASSERT_TRUE(fo4::material::set_text(rust, "DiffuseTexture", "Textures/rust_d.dds"));
  put(dir, "materials/props/rust.bgsm", rust);
  Handles h(lighting_bytes(boxed()), dir);
  ASSERT_EQ(radicle_material_resolve(h.nif, 0, h.assets, &h.material), RADICLE_STATUS_OK) << radicle_last_error();

  const radicle_material_substitution miss{"Materials\\Props\\Other.bgsm", "Materials\\Props\\Rust.bgsm", 0, 0.0F};
  const radicle_material_swap no_match{&miss, 1, nullptr};
  int32_t applied = -1;
  ASSERT_EQ(radicle_resolved_material_apply_swap(h.material, h.nif, 0, h.assets, &no_match, &applied),
            RADICLE_STATUS_OK);
  EXPECT_EQ(applied, 0);
  EXPECT_EQ(h.material->swapped, 0);
  EXPECT_STREQ(h.material->textures[0], "textures/d.dds");

  const radicle_material_substitution hit{k_box, "Materials\\Props\\Rust.bgsm", 1, 0.5F};
  const radicle_material_swap match{&hit, 1, nullptr};
  ASSERT_EQ(radicle_resolved_material_apply_swap(h.material, h.nif, 0, h.assets, &match, &applied), RADICLE_STATUS_OK)
      << radicle_last_error();

  EXPECT_EQ(applied, 1);
  EXPECT_EQ(h.material->swapped, 1);
  EXPECT_STREQ(h.material->material_path, "materials/props/rust.bgsm");
  EXPECT_STREQ(h.material->textures[0], "textures/rust_d.dds");
  EXPECT_EQ(h.material->has_color_remapping_index, 1);
  EXPECT_FLOAT_EQ(h.material->color_remapping_index, 0.5F);
}

// Detects: null and out-of-range arguments that must answer INVALID_ARGUMENT and leave the output null, not crash.
TEST(CApiMaterialResolved, BadArgumentsMustAnswerInvalidArgument) {
  fo4::test::TempDataDir dir;
  Handles h(lighting_bytes(boxed()), dir);
  radicle_resolved_material* out = nullptr;

  EXPECT_EQ(radicle_material_resolve(nullptr, 0, h.assets, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_resolve(h.nif, 0, nullptr, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_resolve(h.nif, 0, h.assets, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_material_resolve(h.nif, 9, h.assets, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);

  int32_t applied = 0;
  const radicle_material_swap empty{nullptr, 0, nullptr};
  EXPECT_EQ(radicle_resolved_material_apply_swap(nullptr, h.nif, 0, h.assets, &empty, &applied),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_resolved_material_free(nullptr);
}
}  // namespace part_test_c_api_material_resolved

namespace part_test_c_api_nif_hkx_file_ops {
namespace {

std::filesystem::path make_temp_dir(const char* name) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  auto dir = std::filesystem::temp_directory_path() /
             (std::string("radicle_") + name + "_" + std::to_string(stamp));
  std::filesystem::create_directories(dir);
  return dir;
}

std::string take_bytes(uint8_t* bytes, size_t size) {
  std::string out(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return out;
}

TEST(CApiNifHkxFileOps, ObjImportVerifyAndReadFile) {
  const auto dir = make_temp_dir("nif_file_ops");
  const auto obj_path = dir / "tri.obj";
  const auto nif_path = dir / "tri.nif";
  const std::string obj_text =
      "v 0 0 0\n"
      "v 10 0 0\n"
      "v 0 10 0\n"
      "vt 0 0\n"
      "vt 1 0\n"
      "vt 0 1\n"
      "vn 0 0 1\n"
      "f 1/1/1 2/2/1 3/3/1\n";
  fo4::io::write_file_atomic(obj_path, std::as_bytes(std::span(obj_text)));

  uint8_t* imported = nullptr;
  size_t imported_size = 0;
  ASSERT_EQ(radicle_nif_import_obj_file(
                obj_path.string().c_str(), "Materials\\test.bgsm", 0, &imported, &imported_size),
            RADICLE_STATUS_OK);
  ASSERT_NE(imported, nullptr);
  ASSERT_GT(imported_size, 0u);

  const std::span<const std::byte> nif_bytes(reinterpret_cast<const std::byte*>(imported), imported_size);
  fo4::io::write_file_atomic(nif_path, nif_bytes);
  EXPECT_TRUE(fo4::io::file_matches_bytes(nif_path, nif_bytes));
  radicle_free_bytes(imported);

  uint8_t* sha_bytes = nullptr;
  size_t sha_size = 0;
  ASSERT_EQ(radicle_nif_file_sha256(nif_path.string().c_str(), &sha_bytes, &sha_size), RADICLE_STATUS_OK);
  const auto sha = take_bytes(sha_bytes, sha_size);
  EXPECT_EQ(sha.size(), 64u);

  uint8_t* report_bytes = nullptr;
  size_t report_size = 0;
  size_t failed = 999;
  ASSERT_EQ(radicle_nif_verify_file_text(nif_path.string().c_str(), &report_bytes, &report_size, &failed),
            RADICLE_STATUS_OK);
  const auto report_text = take_bytes(report_bytes, report_size);
  EXPECT_NE(report_text.find("RESULT:"), std::string::npos);
  EXPECT_EQ(failed, 0u);

  radicle_nif* handle = nullptr;
  ASSERT_EQ(radicle_nif_read_file(nif_path.string().c_str(), &handle), RADICLE_STATUS_OK);
  ASSERT_NE(handle, nullptr);
  size_t shape_count = 0;
  ASSERT_EQ(radicle_nif_shape_count(handle, &shape_count), RADICLE_STATUS_OK);
  EXPECT_EQ(shape_count, 1u);
  radicle_nif_destroy(handle);

  EXPECT_TRUE(fo4::nif::is_material_path("Foo\\Bar.BGSM"));
  EXPECT_TRUE(fo4::nif::is_editor_marker_name("EditorMarker:0"));

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

TEST(CApiNifHkxFileOps, HkxStatusNameAndMissingFileGuards) {
  uint8_t* name_bytes = nullptr;
  size_t name_size = 0;
  ASSERT_EQ(radicle_hkx_status_name(static_cast<int32_t>(fo4::hkx::HkxStatus::BadMagic),
                                    &name_bytes,
                                    &name_size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(take_bytes(name_bytes, name_size), "BadMagic");

  radicle_hkx* hkx = nullptr;
  EXPECT_EQ(radicle_hkx_read_file("Z:/nonexistent/radicle_missing.hkx", &hkx), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(hkx, nullptr);

  char** bones = nullptr;
  size_t bone_count = 0;
  EXPECT_EQ(radicle_hkx_skeleton_bone_names_file("Z:/nonexistent/radicle_missing.hkx", &bones, &bone_count),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(bones, nullptr);

  const auto dir = make_temp_dir("hkx_parse_err");
  const auto bad_hkx = dir / "invalid.hkx";
  const std::vector<std::byte> junk(64, std::byte{0});
  fo4::io::write_file_atomic(bad_hkx, junk);
  EXPECT_EQ(radicle_hkx_read_file(bad_hkx.string().c_str(), &hkx), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(hkx, nullptr);
  EXPECT_EQ(radicle_hkx_skeleton_bone_names_file(bad_hkx.string().c_str(), &bones, &bone_count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(bones, nullptr);
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

}
}  // namespace part_test_c_api_nif_hkx_file_ops
