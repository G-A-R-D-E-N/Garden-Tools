#include "core_test_common.hpp"
#include "fo4/c_api_fomod.h"
#include "fo4/fomod/fomod.hpp"
#include "support/temp_dir.hpp"
#include <nlohmann/json.hpp>
#include "temp_dir.hpp"
#include <system_error>
#include "fo4/schema/form_links.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/schema/scalar.hpp"
#include "hedr_count.hpp"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <aclapi.h>
#else
#include <unistd.h>
#endif
namespace sec_test_fomod {
namespace {
namespace fs = std::filesystem;
constexpr const char* k_module_xml = R"(<?xml version="1.0" encoding="UTF-8"?>
<config xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="http://qconsulting.ca/fo3/ModConfig5.0.xsd">
  <moduleName>Radicle FOMOD</moduleName>
  <requiredInstallFiles>
    <file source="Core.esp" destination="Core.esp"/>
  </requiredInstallFiles>
  <installSteps order="Explicit">
    <installStep name="Options">
      <optionalFileGroups order="Explicit">
        <group name="Style" type="SelectExactlyOne">
          <plugins order="Explicit">
            <plugin name="Default">
              <description>Default option</description>
              <files><file source="Default.esp" destination="Default.esp"/></files>
              <conditionFlags><flag name="Style">Default</flag></conditionFlags>
              <typeDescriptor><type name="Recommended"/></typeDescriptor>
            </plugin>
          </plugins>
        </group>
      </optionalFileGroups>
    </installStep>
  </installSteps>
  <conditionalFileInstalls>
    <patterns>
      <pattern>
        <dependencies operator="And"><flagDependency flag="Style" value="Default"/></dependencies>
        <files><file source="Core.esp" destination="Core.esp"/></files>
      </pattern>
    </patterns>
  </conditionalFileInstalls>
</config>
)";
void write_file(const fs::path& path, const std::string& content) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << content;
}
TEST(FomodCore, ParseWriteAndValidateRoundTrip) {
  fo4::test::TempDir temp("radicle_fomod_core");
  write_file(temp.path / "Core.esp", "x");
  write_file(temp.path / "Default.esp", "x");
  write_file(temp.path / "fomod" / "ModuleConfig.xml", k_module_xml);
  const auto read = fo4::fomod::read_fomod_folder(temp.path);
  ASSERT_TRUE(read.has_value());
  ASSERT_TRUE(read->document.config.has_value());
  EXPECT_EQ(read->document.config->module_name, "Radicle FOMOD");
  EXPECT_TRUE(read->errors.empty());
  const auto findings = fo4::fomod::validate_fomod(read->document, temp.path);
  for (const auto& finding : findings) {
    EXPECT_NE(finding.severity, "error") << finding.code << ": " << finding.message;
  }
  const auto roundtrip = fo4::fomod::document_from_json(fo4::fomod::to_json(read->document));
  ASSERT_TRUE(roundtrip.has_value());
  EXPECT_EQ(fo4::fomod::to_json(read->document), fo4::fomod::to_json(*roundtrip));
}
TEST(FomodCore, CApiReadValidateWriteAndListDirectory) {
  fo4::test::TempDir temp("radicle_fomod_capi");
  write_file(temp.path / "Core.esp", "x");
  write_file(temp.path / "Default.esp", "x");
  write_file(temp.path / "fomod" / "ModuleConfig.xml", k_module_xml);
  const auto folder = fo4::fomod::utf8_text(temp.path);
  char* read_json = nullptr;
  ASSERT_EQ(radicle_fomod_read_folder_json(folder.c_str(), &read_json), RADICLE_STATUS_OK);
  ASSERT_NE(read_json, nullptr);
  const auto parsed_read = nlohmann::json::parse(read_json);
  radicle_fomod_string_free(read_json);
  EXPECT_TRUE(parsed_read.at("moduleExists").get<bool>());
  EXPECT_EQ(parsed_read.at("document").at("module").at("moduleName").get<std::string>(), "Radicle FOMOD");
  char* validate_json = nullptr;
  ASSERT_EQ(radicle_fomod_validate_json(folder.c_str(), nullptr, &validate_json), RADICLE_STATUS_OK);
  ASSERT_NE(validate_json, nullptr);
  const auto parsed_val = nlohmann::json::parse(validate_json);
  radicle_fomod_string_free(validate_json);
  EXPECT_EQ(parsed_val.at("counts").at("errors").get<int>(), 0);
  auto doc = parsed_read.at("document");
  doc["module"]["moduleName"] = "Updated Name";
  char* dry_json = nullptr;
  ASSERT_EQ(radicle_fomod_write_folder_json(folder.c_str(), doc.dump().c_str(), 1, &dry_json), RADICLE_STATUS_OK);
  ASSERT_NE(dry_json, nullptr);
  const auto parsed_dry = nlohmann::json::parse(dry_json);
  radicle_fomod_string_free(dry_json);
  EXPECT_TRUE(parsed_dry.at("dryRun").get<bool>());
  EXPECT_NE(parsed_dry.at("moduleXml").get<std::string>().find("Updated Name"), std::string::npos);
  char* list_json = nullptr;
  ASSERT_EQ(radicle_fomod_list_directory_json(folder.c_str(), "", &list_json), RADICLE_STATUS_OK);
  ASSERT_NE(list_json, nullptr);
  const auto parsed_list = nlohmann::json::parse(list_json);
  radicle_fomod_string_free(list_json);
  EXPECT_FALSE(parsed_list.at("entries").empty());
  char* escape_json = nullptr;
  EXPECT_EQ(radicle_fomod_list_directory_json(folder.c_str(), "../", &escape_json), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(escape_json, nullptr);
}
TEST(FomodCore, DocumentFromJsonRejectsNonObjectSections) {
  const auto bad_info_num = fo4::fomod::document_from_json(nlohmann::json{{"info", 123}});
  ASSERT_FALSE(bad_info_num.has_value());
  EXPECT_EQ(bad_info_num.error().code, "InvalidDocument");
  const auto bad_info_str = fo4::fomod::document_from_json(nlohmann::json{{"info", "oops"}});
  ASSERT_FALSE(bad_info_str.has_value());
  EXPECT_EQ(bad_info_str.error().code, "InvalidDocument");
  const auto bad_module_arr = fo4::fomod::document_from_json(nlohmann::json{{"module", nlohmann::json::array()}});
  ASSERT_FALSE(bad_module_arr.has_value());
  EXPECT_EQ(bad_module_arr.error().code, "InvalidDocument");
  const auto bad_nested =
      fo4::fomod::document_from_json(nlohmann::json{{"module", {{"moduleImage", "not-an-object"}}}});
  ASSERT_FALSE(bad_nested.has_value());
  EXPECT_EQ(bad_nested.error().code, "InvalidDocument");
  const auto empty_nulls = fo4::fomod::document_from_json(nlohmann::json{{"info", nullptr}, {"module", nullptr}});
  ASSERT_TRUE(empty_nulls.has_value());
  EXPECT_FALSE(empty_nulls->info.has_value());
  EXPECT_FALSE(empty_nulls->config.has_value());
  fo4::test::TempDir temp("radicle_fomod_reject_overwrite");
  const auto info_path = temp.path / "fomod" / "info.xml";
  const std::string original = "<fomod><Name>KeepMe</Name></fomod>";
  write_file(info_path, original);
  const auto folder = fo4::fomod::utf8_text(temp.path);
  char* out_json = nullptr;
  EXPECT_EQ(radicle_fomod_write_folder_json(folder.c_str(), R"({"info":"oops","module":{}})", 0, &out_json),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out_json, nullptr);
  std::ifstream in(info_path, std::ios::binary);
  const std::string after((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  EXPECT_EQ(after, original);
}
struct ScopedDenyListDirectory {
  fs::path path;
  bool active = false;
  explicit ScopedDenyListDirectory(fs::path dir) : path(std::move(dir)) {
#ifdef _WIN32
    BYTE sid_buf[SECURITY_MAX_SID_SIZE];
    DWORD sid_size = sizeof(sid_buf);
    if (!CreateWellKnownSid(WinWorldSid, nullptr, sid_buf, &sid_size)) return;
    EXPLICIT_ACCESSW ea{};
    ea.grfAccessPermissions = FILE_LIST_DIRECTORY;
    ea.grfAccessMode = DENY_ACCESS;
    ea.grfInheritance = NO_INHERITANCE;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    ea.Trustee.ptstrName = reinterpret_cast<LPWSTR>(sid_buf);
    PACL dacl = nullptr;
    if (SetEntriesInAclW(1, &ea, nullptr, &dacl) != ERROR_SUCCESS) return;
    std::wstring wide = path.wstring();
    const DWORD status =
        SetNamedSecurityInfoW(wide.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr, nullptr, dacl, nullptr);
    LocalFree(dacl);
    active = (status == ERROR_SUCCESS);
#else
    if (::geteuid() == 0) return;
    std::error_code ec;
    fs::permissions(path, fs::perms::none, fs::perm_options::replace, ec);
    active = !ec;
#endif
  }
  ~ScopedDenyListDirectory() {
    if (!active) return;
#ifdef _WIN32
    std::wstring wide = path.wstring();
    SetNamedSecurityInfoW(wide.data(), SE_FILE_OBJECT,
                          DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr,
                          nullptr);
#else
    std::error_code ec;
    fs::permissions(path, fs::perms::owner_all, fs::perm_options::replace, ec);
#endif
  }
};
TEST(FomodCore, ListDirectoryReturnsErrorOnUnreadableFolder) {
  fo4::test::TempDir temp("radicle_fomod_unreadable_dir");
  const auto locked = temp.path / "locked";
  write_file(locked / "secret.esp", "x");
  ScopedDenyListDirectory guard(locked);
  if (!guard.active) GTEST_SKIP() << "Could not restrict directory read permissions in this environment";
  const auto listing = fo4::fomod::list_directory(temp.path, "locked");
  ASSERT_FALSE(listing.has_value());
  EXPECT_EQ(listing.error().code, "ReadFailed");
  const auto folder = fo4::fomod::utf8_text(temp.path);
  char* list_json = nullptr;
  EXPECT_EQ(radicle_fomod_list_directory_json(folder.c_str(), "locked", &list_json), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(list_json, nullptr);
}
}  // namespace
}  // namespace sec_test_fomod
namespace sec_test_plugin_flags {
namespace {
std::vector<std::byte> make_plugin(std::uint32_t flags,
                                   float version = 1.0f,
                                   bool has_master = false,
                                   std::uint32_t next_form_id = 0x800) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(version);
  hedr.u32(0);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (has_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  return out.bytes;
}
std::vector<std::byte> make_plugin_with_owned_records(const std::vector<std::uint32_t>& form_ids,
                                                      float version,
                                                      bool has_master,
                                                      std::uint32_t next_form_id) {
  auto bytes = make_plugin(0, version, has_master, next_form_id);
  fo4::test::ByteWriter group;
  const auto group_header = fo4::test::begin_group(group, "KYWD", 0);
  for (const auto form_id : form_ids) {
    const auto record = fo4::test::begin_record(group, "KYWD", 0, form_id);
    fo4::test::write_subrecord(group, "EDID", std::string_view{"OwnedRecord\0", 12});
    fo4::test::end_record(group, record);
  }
  fo4::test::end_group(group, group_header);
  bytes.insert(bytes.end(), group.bytes.begin(), group.bytes.end());
  return bytes;
}
std::vector<std::byte> make_plugin_with_owned_record(std::uint32_t form_id,
                                                     float version = 1.0f,
                                                     bool has_master = false) {
  return make_plugin_with_owned_records({form_id}, version, has_master, 0x800);
}
using fo4::test::TempDir;
}  // namespace
TEST(RecordFlags, ModelsPersistentBitAt0400) {
  const fo4::RecordFlags persistent{0x00000400u};
  EXPECT_TRUE(persistent.is_persistent());
  EXPECT_TRUE(persistent.test(fo4::RecordFlags::persistent));
  const fo4::RecordFlags clear{0x00000800u};
  EXPECT_FALSE(clear.is_persistent());
}
TEST(PluginFlags, SetsAndClearsSmallFileFlagThroughSerialization) {
  auto plugin = fo4::read_plugin(make_plugin(0), "Flagged.esp");
  ASSERT_FALSE(plugin.header.tes4_flags.is_small_file());
  plugin = fo4::set_plugin_light_flag(std::move(plugin), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_small_file());
  EXPECT_TRUE(plugin.tes4.header.flags.is_small_file());
  auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Flagged.esp");
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
  EXPECT_TRUE(reloaded.tes4.header.flags.is_small_file());
  reloaded = fo4::set_plugin_light_flag(std::move(reloaded), false);
  EXPECT_FALSE(reloaded.header.tes4_flags.is_small_file());
  EXPECT_FALSE(reloaded.tes4.header.flags.is_small_file());
  const auto cleared = fo4::read_plugin(fo4::write_plugin(reloaded), "Flagged.esp");
  EXPECT_FALSE(cleared.header.tes4_flags.is_small_file());
  EXPECT_FALSE(cleared.tes4.header.flags.is_small_file());
}
TEST(PluginFlags, RejectsLightFlagWhenOwnedLocalIdExceedsTwelveBits) {
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00001234), "TooLarge.esp");
  ASSERT_EQ(plugin.groups.size(), 1u);
  EXPECT_THROW(
      static_cast<void>(fo4::set_plugin_light_flag(std::move(plugin), true)),
      fo4::FormIdError);
}
TEST(PluginFlags, RejectsLightFlagWhenMasterlessLocalIdIsBelowTheFullFloor) {
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00000005u), "Low.esp");
  EXPECT_THROW(
      static_cast<void>(fo4::set_plugin_light_flag(plugin, true)),
      fo4::FormIdError);
  EXPECT_NO_THROW(static_cast<void>(fo4::set_plugin_light_flag(plugin, false)));
}
TEST(PluginFlags, RejectsLightFlagBelowTheFloorWhenHedrIsBelowOne) {
  auto plugin = fo4::read_plugin(
      make_plugin_with_owned_record(0x01000005u, 0.95f, true), "OldHedr.esp");
  EXPECT_THROW(
      static_cast<void>(fo4::set_plugin_light_flag(plugin, true)),
      fo4::FormIdError);
}
TEST(PluginFlags, AllowsLightFlagForLowLocalIdsWithHedrOneAndAMaster) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin_with_owned_record(0x01000005u, 1.0f, true), "Hardcoded.esp"),
      true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_small_file());
}
TEST(PluginFlags, AllowsLightFlagForMasterlessIdsAtTheFullFloor) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin_with_owned_record(0x00000800u), "Floor.esp"), true);
  EXPECT_TRUE(plugin.header.tes4_flags.is_small_file());
}
TEST(PluginFlags, LightFlagLowersHedrNextToOnePastTheHighestOwnId) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin_with_owned_records({0x01000800u, 0x01000801u}, 1.0f, true, 0x5000u),
                       "Lowered.esp"),
      true);
  EXPECT_EQ(plugin.header.next_form_id, 0x802u);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Lowered.esp");
  EXPECT_EQ(reloaded.header.next_form_id, 0x802u);
}
TEST(PluginFlags, LightFlagKeepsHedrNextThatIsAlreadyInRange) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin_with_owned_records({0x01000800u, 0x01000801u}, 1.0f, true, 0x900u),
                       "InRange.esp"),
      true);
  EXPECT_EQ(plugin.header.next_form_id, 0x900u);
}
TEST(PluginFlags, LightFlagLowersMasterlessHedrNextToTheFullFloor) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin(0, 1.0f, false, 0x5000u), "Empty.esp"), true);
  EXPECT_EQ(plugin.header.next_form_id, 0x800u);
}
TEST(PluginFlags, ClearingLightFlagNeverChangesHedrNext) {
  auto plugin = fo4::set_plugin_light_flag(
      fo4::read_plugin(make_plugin(fo4::RecordFlags::small_file, 1.0f, true, 0x5000u), "Cleared.esp"),
      false);
  EXPECT_FALSE(plugin.header.tes4_flags.is_small_file());
  EXPECT_EQ(plugin.header.next_form_id, 0x5000u);
}
TEST(PluginFlags, WriteFileToEslSetsMasterAndLightFlags) {
  const TempDir dir;
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00000800u), "Save.esp");
  const auto target = dir.path / "Save.esl";
  fo4::write_plugin_file(plugin, target);
  const auto reloaded = fo4::read_plugin_file(target);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  EXPECT_TRUE(reloaded.header.tes4_flags.is_small_file());
}
TEST(PluginFlags, WriteFileToEsmSetsMasterFlagOnly) {
  const TempDir dir;
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00000800u), "Save.esp");
  const auto target = dir.path / "Save.esm";
  fo4::write_plugin_file(plugin, target);
  const auto reloaded = fo4::read_plugin_file(target);
  EXPECT_TRUE(reloaded.header.tes4_flags.is_master());
  EXPECT_FALSE(reloaded.header.tes4_flags.is_small_file());
}
TEST(PluginFlags, WriteFileToEspKeepsFlags) {
  const TempDir dir;
  const auto master = fo4::read_plugin(make_plugin(fo4::RecordFlags::master), "Master.esp");
  const auto plain = fo4::read_plugin(make_plugin(0), "Plain.esp");
  fo4::write_plugin_file(master, dir.path / "Master.esp");
  fo4::write_plugin_file(plain, dir.path / "Plain.esp");
  EXPECT_TRUE(fo4::read_plugin_file(dir.path / "Master.esp").header.tes4_flags.is_master());
  EXPECT_FALSE(fo4::read_plugin_file(dir.path / "Plain.esp").header.tes4_flags.is_master());
}
TEST(PluginFlags, WriteFileToEslRefusesOutOfRangeFormIds) {
  const TempDir dir;
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00001000u), "TooLarge.esp");
  const auto target = dir.path / "TooLarge.esl";
  EXPECT_TRUE(fo4::validate_extension_flags(plugin, target).has_value());
  EXPECT_THROW(fo4::write_plugin_file(plugin, target), fo4::FormIdError);
  EXPECT_FALSE(std::filesystem::exists(target));
}
TEST(PluginFlags, WriteFileOptOutPreservesFlagsOnEslAndEsm) {
  const TempDir dir;
  auto plugin = fo4::read_plugin(make_plugin_with_owned_record(0x00001000u), "KeepFlags.esp");
  const auto esl_target = dir.path / "KeepFlags.esl";
  const auto esm_target = dir.path / "KeepFlags.esm";
  const fo4::WritePluginOptions no_auto_flags{.apply_extension_flags = false};
  fo4::write_plugin_file(plugin, esl_target, no_auto_flags);
  fo4::write_plugin_file(plugin, esm_target, no_auto_flags);
  const auto esl_reloaded = fo4::read_plugin_file(esl_target);
  const auto esm_reloaded = fo4::read_plugin_file(esm_target);
  EXPECT_FALSE(esl_reloaded.header.tes4_flags.is_master());
  EXPECT_FALSE(esl_reloaded.header.tes4_flags.is_small_file());
  EXPECT_FALSE(esm_reloaded.header.tes4_flags.is_master());
  EXPECT_FALSE(fo4::validate_extension_flags(plugin, esm_target).has_value());
}
TEST(PluginFlags, OpenPluginDoesNotPreventReplacingItsFile) {
  const TempDir dir;
  const auto path = dir.path / "Loose.esp";
  const auto original = fo4::read_plugin(make_plugin_with_owned_record(0x00000800u), "Loose.esp");
  fo4::write_plugin_file(original, path);
  const auto open = fo4::read_plugin_file(path);
  const auto open_bytes = fo4::write_plugin(open);
  const auto replacement = fo4::read_plugin(make_plugin(fo4::RecordFlags::master), "Loose.esp");
  ASSERT_NO_THROW(fo4::write_plugin_file(replacement, path));
  EXPECT_FALSE(open.header.tes4_flags.is_master());
  EXPECT_EQ(fo4::write_plugin(open), open_bytes);
  EXPECT_TRUE(fo4::read_plugin_file(path).header.tes4_flags.is_master());
}
}  // namespace sec_test_plugin_flags
namespace sec_test_real_plugin {
namespace {
std::filesystem::path testdata(const char* name) {
  return std::filesystem::path{FO4_TESTDATA_DIR} / name;
}
struct SubrecordSnapshot {
  fo4::Signature signature{};
  std::vector<std::byte> data;
  bool extended_size{false};
  friend bool operator==(const SubrecordSnapshot&, const SubrecordSnapshot&) = default;
};
struct RecordPayloadSnapshot {
  fo4::FormKey key;
  fo4::Signature signature{};
  std::vector<SubrecordSnapshot> subrecords;
  friend bool operator==(const RecordPayloadSnapshot&, const RecordPayloadSnapshot&) = default;
};
std::vector<RecordPayloadSnapshot> masked_record_payloads(const fo4::Plugin& plugin) {
  const auto links = fo4::collect_form_links(plugin);
  std::vector<RecordPayloadSnapshot> snapshots;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4 || record->form_key.owner().empty()) {
      continue;
    }
    RecordPayloadSnapshot snapshot;
    snapshot.key = record->form_key;
    snapshot.signature = record->header.signature;
    snapshot.subrecords.reserve(record->subrecords.size());
    std::map<std::uint32_t, std::size_t> ordinals;
    for (const auto& subrecord : record->subrecords) {
      const auto ordinal = ordinals[subrecord.signature.packed()]++;
      SubrecordSnapshot sub{
          .signature = subrecord.signature,
          .data = subrecord.data,
          .extended_size = subrecord.extended_size,
      };
      for (const auto& link : links) {
        if (link.record != record->form_key || link.subrecord != subrecord.signature ||
            link.subrecord_ordinal != ordinal) {
          continue;
        }
        if (link.offset + 4 > sub.data.size()) continue;
        std::fill_n(sub.data.begin() + static_cast<std::ptrdiff_t>(link.offset),
                    4, std::byte{0});
      }
      snapshot.subrecords.push_back(std::move(sub));
    }
    snapshots.push_back(std::move(snapshot));
  }
  std::ranges::sort(snapshots, {}, [](const RecordPayloadSnapshot& value) {
    return value.key.to_string();
  });
  return snapshots;
}
void expect_same_logical_links(const std::vector<fo4::FormLinkHit>& before,
                               const std::vector<fo4::FormLinkHit>& after,
                               bool* raw_changed = nullptr) {
  ASSERT_EQ(before.size(), after.size());
  bool changed = false;
  for (std::size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(after[i].record, before[i].record);
    EXPECT_EQ(after[i].subrecord, before[i].subrecord);
    EXPECT_EQ(after[i].subrecord_ordinal, before[i].subrecord_ordinal);
    EXPECT_EQ(after[i].offset, before[i].offset);
    EXPECT_EQ(after[i].key, before[i].key);
    changed = changed || after[i].raw != before[i].raw;
  }
  if (raw_changed != nullptr) *raw_changed = changed;
}
}  // namespace
TEST(RealPluginPreservation, UnmodifiedFallout4MasterIsByteIdentical) {
  const char* data_dir = ::fo4::test::fo4_data_dir_cstr();
  if (data_dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(data_dir));
  const auto path = std::filesystem::path{data_dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) {
    GTEST_SKIP() << "Fallout4.esm is not present under " << data_dir;
  }
  auto plugin = fo4::read_plugin_file(path);
  const auto original = fo4::plugin_original_bytes(plugin);
  const std::vector<std::byte> expected{original.begin(), original.end()};
  plugin.original_range.clear();
  const auto written = fo4::write_plugin(plugin);
  EXPECT_EQ(written, expected);
}
TEST(RealPlugin, ReadsHeatherSurvivalPatch) {
  const auto path = testdata("FW_HeatherSurvivalPatch.esp");
  ASSERT_TRUE(std::filesystem::exists(path)) << path;
  auto plugin = fo4::read_plugin_file(path);
  EXPECT_EQ(plugin.tes4.header.signature, fo4::sig_tes4);
  EXPECT_EQ(plugin.tes4.header.form_version, 131);
  EXPECT_FLOAT_EQ(plugin.header.version, 1.0f);
  EXPECT_EQ(plugin.header.record_count, 7u);
  EXPECT_EQ(plugin.header.next_form_id, 0x802u);
  EXPECT_EQ(plugin.header.author, "NomadsReach");
  ASSERT_EQ(plugin.header.masters.size(), 3u);
  EXPECT_EQ(plugin.header.masters[0].key, fo4::PluginKey::from_filename("Fallout4.esm"));
  EXPECT_EQ(plugin.header.masters[1].key,
            fo4::PluginKey::from_filename("llamaCompanionHeatherv2.esp"));
  EXPECT_EQ(plugin.header.masters[2].key,
            fo4::PluginKey::from_filename("Survival Mode Overhaul.esp"));
  ASSERT_EQ(plugin.groups.size(), 3u);
  EXPECT_EQ(plugin.groups[0].header.top_label().to_string(), "MGEF");
  EXPECT_EQ(plugin.groups[1].header.top_label().to_string(), "SPEL");
  EXPECT_EQ(plugin.groups[2].header.top_label().to_string(), "ALCH");
  const auto records = fo4::collect_records(plugin);
  EXPECT_EQ(records.size(), 5u);
  const auto* mgef = fo4::find_record(plugin, fo4::RawFormId{0x03000800});
  ASSERT_NE(mgef, nullptr);
  EXPECT_EQ(mgef->header.signature.to_string(), "MGEF");
  EXPECT_EQ(fo4::plugin_original_bytes(plugin).size(), std::filesystem::file_size(path));
}
TEST(RealPlugin, SameMastersRemapPreservesFormKeys) {
  for (const char* name : {"FW_HeatherSurvivalPatch.esp", "SlowTime.esp"}) {
    SCOPED_TRACE(name);
    auto plugin = fo4::read_plugin_file(testdata(name));
    const auto before = fo4::collect_form_links(plugin);
    ASSERT_FALSE(before.empty());
    std::vector<fo4::PluginKey> masters;
    masters.reserve(plugin.header.masters.size());
    for (const auto& master : plugin.header.masters) {
      masters.push_back(master.key);
    }
    plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
    const auto after = fo4::collect_form_links(plugin);
    expect_same_logical_links(before, after);
  }
}
TEST(RealPlugin, HeatherReverseMasterRemapPreservesAllNonFormLinkPayloadBytes) {
  const auto path = testdata("FW_HeatherSurvivalPatch.esp");
  auto plugin = fo4::read_plugin_file(path);
  ASSERT_EQ(plugin.header.masters.size(), 3u);
  const auto before_links = fo4::collect_form_links(plugin);
  ASSERT_FALSE(before_links.empty());
  const auto before_payloads = masked_record_payloads(plugin);
  ASSERT_FALSE(before_payloads.empty());
  std::vector<fo4::PluginKey> reversed_masters;
  reversed_masters.reserve(plugin.header.masters.size());
  for (auto it = plugin.header.masters.rbegin(); it != plugin.header.masters.rend(); ++it) {
    reversed_masters.push_back(it->key);
  }
  plugin = fo4::remap_plugin_masters(std::move(plugin), reversed_masters);
  ASSERT_EQ(plugin.header.masters.size(), 3u);
  EXPECT_EQ(plugin.header.masters[0].key,
            fo4::PluginKey::from_filename("Survival Mode Overhaul.esp"));
  EXPECT_EQ(plugin.header.masters[1].key,
            fo4::PluginKey::from_filename("llamaCompanionHeatherv2.esp"));
  EXPECT_EQ(plugin.header.masters[2].key,
            fo4::PluginKey::from_filename("Fallout4.esm"));
  const auto remapped_links = fo4::collect_form_links(plugin);
  bool raw_changed = false;
  expect_same_logical_links(before_links, remapped_links, &raw_changed);
  EXPECT_TRUE(raw_changed) << "real fixture did not exercise a changed MAST ordinal";
  EXPECT_EQ(masked_record_payloads(plugin), before_payloads);
  const auto serialized = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(serialized, path);
  ASSERT_EQ(reread.header.masters.size(), 3u);
  EXPECT_EQ(reread.header.masters[0].key,
            fo4::PluginKey::from_filename("Survival Mode Overhaul.esp"));
  EXPECT_EQ(reread.header.masters[1].key,
            fo4::PluginKey::from_filename("llamaCompanionHeatherv2.esp"));
  EXPECT_EQ(reread.header.masters[2].key,
            fo4::PluginKey::from_filename("Fallout4.esm"));
  const auto reread_links = fo4::collect_form_links(reread);
  expect_same_logical_links(before_links, reread_links);
  EXPECT_EQ(masked_record_payloads(reread), before_payloads);
}
}  // namespace sec_test_real_plugin
namespace sec_test_plugin_corpus {
namespace {
std::string normalize(std::string message) {
  std::string out;
  bool in_number = false;
  for (const char ch : message) {
    if (std::isdigit(static_cast<unsigned char>(ch)) ||
        (in_number && (ch == 'x' || std::isxdigit(static_cast<unsigned char>(ch))))) {
      if (!in_number) {
        out += '#';
        in_number = true;
      }
      continue;
    }
    in_number = false;
    out += ch;
  }
  return out;
}
void read_rows(const fo4::Plugin& plugin, const fo4::Record& record,
               std::initializer_list<std::string_view> paths) {
  for (const auto path : paths) {
    const auto field = fo4::schema::scalar_field_descriptor(path);
    if (!field.has_value()) throw std::runtime_error(std::string(path) + " row is missing");
    static_cast<void>(fo4::record_scalar_text(plugin, record, *field, 0));
  }
  static_cast<void>(fo4::record_full_name(plugin, record));
}
struct Tally {
  std::size_t plugins{0};
  std::size_t records{0};
  std::map<std::string, std::size_t> failures;
  std::map<std::string, std::string> first_example;
  void fail(const std::string& message, const std::string& where) {
    const auto key = normalize(message);
    if (!failures.count(key)) first_example[key] = where + ": " + message;
    failures[key]++;
  }
};
template <class Fn>
void try_decode(Tally& tally, const std::string& where, Fn&& fn) {
  ++tally.records;
  try {
    fn();
  } catch (const std::exception& error) {
    tally.fail(error.what(), where);
  }
}
void decode_corpus_record(Tally& decode_tally, const fo4::Plugin& plugin,
                          const fo4::Record& record, const std::string& name) {
  const auto signature = record.header.signature.to_string();
  const auto where = name + " " + record.form_key.to_string();
  if (signature == "QUST") {
    try_decode(decode_tally, where,
               [&] { fo4::forms::decode_quest_aliases(plugin, record.form_key); });
    try_decode(decode_tally, where,
               [&] { fo4::forms::decode_quest_stages(plugin, record.form_key); });
    try_decode(decode_tally, where,
               [&] { fo4::forms::decode_quest_objectives(plugin, record.form_key); });
  } else if (signature == "ARMO") {
    try_decode(decode_tally, where, [&] {
      read_rows(plugin, record,
                {"ARMO\\MaleWorldModel", "ARMO\\FemaleWorldModel", "ARMO\\MaleIcon",
                 "ARMO\\MaleMessageIcon", "ARMO\\FemaleIcon", "ARMO\\FemaleMessageIcon",
                 "ARMO\\Value", "ARMO\\Weight", "ARMO\\Health"});
    });
  } else if (signature == "ARMA") {
    try_decode(decode_tally, where, [&] {
      read_rows(plugin, record,
                {"ARMA\\BipedMaleModel", "ARMA\\BipedFemaleModel", "ARMA\\FirstPersonMaleModel",
                 "ARMA\\FirstPersonFemaleModel", "ARMA\\MalePriority", "ARMA\\FemalePriority",
                 "ARMA\\WeightSliderMale", "ARMA\\WeightSliderFemale",
                 "ARMA\\DetectionSoundValue", "ARMA\\WeaponAdjust"});
    });
  }
}
}  // namespace
TEST(PluginCorpus, EveryDecoderSurvivesThirdPartyPlugins) {
  const char* dir = std::getenv("FO4_PLUGIN_CORPUS");
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_PLUGIN_CORPUS to a directory of plugins to run this";
  }
  std::vector<std::filesystem::path> paths;
  for (const auto& entry : std::filesystem::recursive_directory_iterator{
           dir, std::filesystem::directory_options::skip_permission_denied}) {
    if (!entry.is_regular_file()) continue;
    auto ext = entry.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (ext == ".esp" || ext == ".esl" || ext == ".esm") paths.push_back(entry.path());
  }
  if (paths.empty()) GTEST_SKIP() << "no plugins under " << dir;
  std::sort(paths.begin(), paths.end());
  Tally read_tally;
  Tally decode_tally;
  for (const auto& path : paths) {
    const auto name = path.filename().string();
    fo4::Plugin plugin;
    try {
      plugin = fo4::read_plugin_file(path);
    } catch (const std::exception& error) {
      read_tally.fail(error.what(), name);
      continue;
    }
    ++read_tally.plugins;
    for (const auto* record : fo4::collect_records(plugin)) {
      decode_corpus_record(decode_tally, plugin, *record, name);
    }
  }
  std::cout << "corpus: " << paths.size() << " files, " << read_tally.plugins
            << " parsed, " << decode_tally.records << " decode attempts\n";
  if (!read_tally.failures.empty()) {
    std::cout << "--- parse failures ---\n";
    for (const auto& [message, count] : read_tally.failures) {
      std::cout << "  " << count << "x  " << read_tally.first_example[message] << "\n";
    }
  }
  if (!decode_tally.failures.empty()) {
    std::cout << "--- decode failures ---\n";
    for (const auto& [message, count] : decode_tally.failures) {
      std::cout << "  " << count << "x  " << decode_tally.first_example[message] << "\n";
    }
  }
  EXPECT_TRUE(read_tally.failures.empty()) << "plugins failed to parse";
  EXPECT_TRUE(decode_tally.failures.empty()) << "records failed to decode";
  EXPECT_GT(read_tally.plugins, 100u);
}
TEST(PluginCorpus, EveryUnmodifiedPluginWritesByteIdentically) {
  const char* dir = std::getenv("FO4_PLUGIN_CORPUS");
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_PLUGIN_CORPUS to a directory of plugins to run this";
  }
  std::vector<std::filesystem::path> paths;
  for (const auto& entry : std::filesystem::recursive_directory_iterator{
           dir, std::filesystem::directory_options::skip_permission_denied}) {
    if (!entry.is_regular_file()) continue;
    auto ext = entry.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (ext == ".esp" || ext == ".esl" || ext == ".esm") paths.push_back(entry.path());
  }
  if (paths.empty()) GTEST_SKIP() << "no plugins under " << dir;
  std::sort(paths.begin(), paths.end());
  std::vector<std::string> failures;
  std::size_t processed = 0;
  for (const auto& path : paths) {
    try {
      auto plugin = fo4::read_plugin_file(path);
      const auto original = fo4::plugin_original_bytes(plugin);
      plugin.original_range.clear();
      const auto written = fo4::write_plugin(plugin);
      if (written.size() != original.size() ||
          !std::equal(written.begin(), written.end(), original.begin())) {
        if (!fo4::test::hedr_count_only_difference(written, original, plugin)) {
          failures.push_back(path.string());
        }
      }
      ++processed;
    } catch (const std::exception& error) {
      failures.push_back(path.string() + ": " + error.what());
    }
  }
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) {
    ADD_FAILURE() << failures[i];
  }
  EXPECT_TRUE(failures.empty()) << failures.size() << " plugin(s) were not byte-identical";
  EXPECT_GT(processed, 100u);
}
}  // namespace sec_test_plugin_corpus
