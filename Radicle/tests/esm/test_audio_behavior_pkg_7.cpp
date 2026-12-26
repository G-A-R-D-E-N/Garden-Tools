#include "esm_test_helpers.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_behavior.h"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/preflight.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace sec_test_sopm_onam_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_key = "000803:Patch.esp";
Bytes channels(std::initializer_list<std::uint8_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u8(value);
  return out.bytes;
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "SOPM", 0);
  const auto record = fo4::test::begin_record(out, "SOPM", 0, 0x01000803u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleOutput"));
  fo4::test::write_subrecord(out, "MNAM", channels({1, 0, 0, 0}));
  fo4::test::write_subrecord(out, "VNAM", channels({0x9c, 0xff}));
  fo4::test::write_subrecord(out, "ONAM", channels({100, 100, 0, 0, 50, 50, 50, 50, 80, 80, 0, 0, 25, 25, 25, 25}));
  fo4::test::write_subrecord(out, "ATTN", channels({0, 0, 0x80, 0x3f, 0, 0, 0, 0x40, 0, 0, 0x40, 0x40, 0, 0, 0x80, 0x40, 5, 10, 15, 20, 25, 30, 35, 40}));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes subrecord_at(const fo4::Plugin& plugin, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == signature) return sub.data; }
  ADD_FAILURE() << signature;
  return {};
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("SOPM"), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
std::string decoded(const fo4::Plugin& plugin, std::string_view path, std::size_t ordinal) {
  const auto field = row(path);
  const auto& record = *fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  const auto resolved = fo4::schema::resolve_field_slots( record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  const auto slot = resolved.slots.at(ordinal);
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(SopmOnamRows, ChannelsAreStridedU8Rows) {
  const auto left = row("SOPM\\FrontLeft");
  EXPECT_EQ(left.scalar.subrecord, fo4::Signature::from_string("ONAM"));
  EXPECT_EQ(left.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(left.scalar.offset, 0u);
  EXPECT_EQ(left.scalar.address.stride, 8u);
  const auto right = row("SOPM\\SideRight");
  EXPECT_EQ(right.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(right.scalar.offset, 7u);
  EXPECT_EQ(right.scalar.address.stride, 8u);
}
TEST(SopmOnamRows, ReadsOneSlotPerChannel) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("SOPM\\FrontLeft")), std::optional<std::size_t>{2});
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("SOPM\\SideRight")), std::optional<std::size_t>{2});
  EXPECT_EQ(decoded(plugin, "SOPM\\FrontLeft", 0), "100");
  EXPECT_EQ(decoded(plugin, "SOPM\\FrontLeft", 1), "80");
  EXPECT_EQ(decoded(plugin, "SOPM\\RearLeft", 0), "50");
  EXPECT_EQ(decoded(plugin, "SOPM\\RearLeft", 1), "25");
  EXPECT_EQ(decoded(plugin, "SOPM\\SideRight", 1), "25");
}
TEST(SopmOnamRows, WritesOneChannelAndLeavesTheOtherUntouched) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record, row("SOPM\\FrontLeft"), 1, "10"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record, row("SOPM\\SideRight"), 2, "0"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "ONAM"), channels({100, 100, 0, 0, 50, 50, 50, 50, 10, 80, 0, 0, 25, 25, 25, 25}));
  EXPECT_EQ(subrecord_at(reread, "VNAM"), channels({0x9c, 0xff}));
  EXPECT_EQ(subrecord_at(reread, "EDID"), zstr("RadicleOutput"));
}
TEST(SopmOnamRows, RefusesANonU8SetterOnAChannelRow) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_THROW(fo4::set_record_string(plugin, record, row("SOPM\\Center"), 0, "1"), fo4::schema::ScalarError);
}
TEST(SopmOnamRows, AddAndRemoveOnamRoundTrip) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto onam = fo4::Signature::from_string("ONAM");
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, onam, 0), fo4::SubrecordRemoveStatus::removed);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, record, onam, 0), fo4::SubrecordRemoveStatus::absent);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, record, onam), fo4::SubrecordAddStatus::added);
  const Bytes expected = channels({100, 100, 0, 0, 50, 50, 50, 50, 100, 100, 0, 0, 50, 50, 50, 50, 100, 100, 0, 0, 50, 50, 50, 50});
  EXPECT_EQ(subrecord_at(plugin, "ONAM"), expected);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, record, onam), fo4::SubrecordAddStatus::already_present);
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record)) {
    EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ": " << issue.message;
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "ONAM"), expected);
  EXPECT_EQ(decoded(reread, "SOPM\\FrontLeft", 0), "100");
}
TEST(SopmOnamRows, AuthoringCoversOnamBetweenVnamAndAttn) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(k_key))) {
    EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ": " << issue.message;
  }
}
}  // namespace sec_test_sopm_onam_rows

namespace sec_test_behavior_writer_c_api {
namespace {
using namespace behavior_writer_test;
class BehaviorWriterAbi : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_behavior_writer_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    input = root / "Behavior.esp";
    const auto bytes = fixture();
    std::ofstream stream(input, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  std::filesystem::path root, input;
};
TEST_F(BehaviorWriterAbi, WritersSaveReparseAndExposeSignedOptionalValues) {
  radicle_plugin* raw = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(input.string().c_str(), &raw), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)> plugin(raw, radicle_plugin_destroy);
  const radicle_form_key pack{"Behavior.esp",0x800}, style{"Behavior.esp",0x801}, idle{"Behavior.esp",0x802};
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, pack, "PACK\\DurationMinutes", 0, "4294967295"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, pack, "PACK\\Month", 0, "-1"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, pack, "PACK\\LocationRadius", 0, "-2147483648"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(raw, pack, "PACK\\LocationRadius", 2, "1"), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, style, "CSTY\\ThrowMaxTargets", 0, "4294967295"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, style, "CSTY\\OffensiveMult", 0, "0.75"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_string(raw, idle, "IDLE\\AnimationEvent", 0, "edited"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_scalar_at(raw, idle, "IDLE\\ReplayDelay", 0, "65535"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_formlink(raw, pack, "PACK\\LocationObject", 1, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(raw, pack, "PACK\\LocationKeyword", 1, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(raw, pack, "PACK\\LocationKeyword", 0, &idle), RADICLE_STATUS_INVALID_ARGUMENT);
  std::size_t count = 0;
  ASSERT_EQ(radicle_plugin_record_field_count(raw, pack, "PACK\\CombatStyle", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  radicle_form_key made{};
  EXPECT_EQ(radicle_plugin_create_record(raw, "PACK", "Refused", &made), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_create_record(raw, "CSTY", "NewStyle", &made), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_create_record(raw, "IDLE", "NewIdle", &made), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_add_subrecord(raw, made, "DNAM"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_remove_subrecord(raw, made, "DNAM", 0), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(raw, made, "DATA", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(raw, pack, "PKCU", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto output = (root / "out" / "Behavior.esp").string();
  ASSERT_EQ(radicle_plugin_write_file(raw, output.c_str()), RADICLE_STATUS_OK);
  const char* paths[]{output.c_str()}; radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_env), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env(raw_env, radicle_env_destroy);
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(raw_env, pack, &record), RADICLE_STATUS_OK);
  const radicle_package_info* raw_package = nullptr;
  ASSERT_EQ(radicle_package_decode(raw_env, record, &raw_package), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_package_info, decltype(&radicle_package_free)> package(raw_package, radicle_package_free);
  EXPECT_EQ(package->duration_minutes, 0xFFFFFFFFu); EXPECT_EQ(package->month, -1);
  ASSERT_EQ(package->location_count, 4u);
  EXPECT_EQ(package->locations[0].radius, INT32_MIN); EXPECT_EQ(package->locations[0].has_radius, 1);
  EXPECT_EQ(package->locations[1].form.plugin, nullptr); EXPECT_EQ(package->locations[1].type, 4);
  EXPECT_EQ(package->locations[2].has_radius, 0); EXPECT_EQ(package->locations[2].form.local_id, 0x804u);
  ASSERT_EQ(radicle_env_winner(raw_env, style, &record), RADICLE_STATUS_OK);
  radicle_combat_style_info combat{};
  ASSERT_EQ(radicle_combat_style_get_info(raw_env, record, &combat), RADICLE_STATUS_OK);
  EXPECT_EQ(combat.general[0], .75f); EXPECT_EQ(combat.throw_max_targets, 0xFFFFFFFFu);
  ASSERT_EQ(radicle_env_winner(raw_env, idle, &record), RADICLE_STATUS_OK);
  const radicle_idle_info* raw_idle = nullptr;
  ASSERT_EQ(radicle_idle_decode(raw_env, record, &raw_idle), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_idle_info, decltype(&radicle_idle_free)> decoded(raw_idle, radicle_idle_free);
  EXPECT_STREQ(decoded->animation_event, "edited"); EXPECT_EQ(decoded->replay_delay, 65535);
}
TEST_F(BehaviorWriterAbi, RecordFromAnotherEnvironmentIsRejectedByBehaviorDecoders) {
  const auto path = input.string();
  const char* paths[]{path.c_str()};
  radicle_env* raw_a = nullptr; radicle_env* raw_b = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_a), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env_a(raw_a, radicle_env_destroy);
  ASSERT_EQ(radicle_env_load(paths, 1, &raw_b), RADICLE_STATUS_OK);
  const std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env_b(raw_b, radicle_env_destroy);
  const radicle_form_key pack_key{"Behavior.esp",0x800}, style_key{"Behavior.esp",0x801}, idle_key{"Behavior.esp",0x802};
  const radicle_record *pack = nullptr, *style = nullptr, *idle = nullptr;
  ASSERT_EQ(radicle_env_winner(raw_a, pack_key, &pack), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(raw_a, style_key, &style), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(raw_a, idle_key, &idle), RADICLE_STATUS_OK);
  radicle_package_info package_sentinel{};
  const radicle_package_info* package_out = &package_sentinel;
  EXPECT_EQ(radicle_package_decode(raw_b, pack, &package_out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(package_out, &package_sentinel);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  radicle_combat_style_info combat{};
  combat.throw_max_targets = 7u;
  EXPECT_EQ(radicle_combat_style_get_info(raw_b, style, &combat), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(combat.throw_max_targets, 7u);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  radicle_idle_info idle_sentinel{};
  const radicle_idle_info* idle_out = &idle_sentinel;
  EXPECT_EQ(radicle_idle_decode(raw_b, idle, &idle_out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(idle_out, &idle_sentinel);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  ASSERT_EQ(radicle_package_decode(raw_a, pack, &package_out), RADICLE_STATUS_OK);
  const std::unique_ptr<const radicle_package_info, decltype(&radicle_package_free)> owned(package_out, radicle_package_free);
  ASSERT_EQ(radicle_combat_style_get_info(raw_a, style, &combat), RADICLE_STATUS_OK);
  EXPECT_NE(combat.throw_max_targets, 7u);
}
}
}  // namespace sec_test_behavior_writer_c_api

namespace sec_test_package_targets {
namespace {
std::vector<std::byte> tagged_target(std::uint32_t type, std::uint32_t data) {
  fo4::test::ByteWriter out;
  out.u32(type);
  out.u32(data);
  return out.bytes;
}
std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
std::vector<const fo4::Subrecord*> find_subs(const fo4::Record& record, std::string_view signature) {
  std::vector<const fo4::Subrecord*> out;
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) out.push_back(&sub); }
  return out;
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DropMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"KeepMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "PACK", 0);
  const auto record = fo4::test::begin_record(out, "PACK", 0, 0x03000800);
  fo4::test::write_subrecord(out, "PTDT", tagged_target(0, 0x02000812));
  fo4::test::write_subrecord(out, "PTDT", tagged_target(1, 0x02000813));
  fo4::test::write_subrecord(out, "PTDT", tagged_target(2, 0x02000814));
  fo4::test::write_subrecord(out, "PTDT", tagged_target(3, 0x02000815));
  fo4::test::write_subrecord(out, "PDTO", tagged_target(0, 0x02000816));
  fo4::test::write_subrecord(out, "PDTO", tagged_target(1, 0x02000817));
  fo4::test::ByteWriter shortTarget;
  shortTarget.u32(0);
  fo4::test::write_subrecord(out, "PTDT", shortTarget.bytes);
  fo4::test::write_subrecord(out, "PDTO", shortTarget.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}
TEST(FormLink, PackageTargetsRemapOnlyTypeTaggedFormIds) {
  auto plugin = fo4::read_plugin(make_plugin(), "PackagePatch.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "PackagePatch.esp");
  const auto* record = fo4::find_record( reread, fo4::FormKey::parse("000800:PackagePatch.esp"));
  ASSERT_NE(record, nullptr);
  const auto ptdt = find_subs(*record, "PTDT");
  ASSERT_EQ(ptdt.size(), 5u);
  EXPECT_EQ(read_u32(ptdt[0]->data, 4), 0x01000812u);
  EXPECT_EQ(read_u32(ptdt[1]->data, 4), 0x01000813u);
  EXPECT_EQ(read_u32(ptdt[2]->data, 4), 0x02000814u);
  EXPECT_EQ(read_u32(ptdt[3]->data, 4), 0x02000815u);
  ASSERT_EQ(ptdt[4]->data.size(), 4u);
  EXPECT_EQ(read_u32(ptdt[4]->data, 0), 0u);
  const auto pdto = find_subs(*record, "PDTO");
  ASSERT_EQ(pdto.size(), 3u);
  EXPECT_EQ(read_u32(pdto[0]->data, 4), 0x01000816u);
  EXPECT_EQ(read_u32(pdto[1]->data, 4), 0x02000817u);
  ASSERT_EQ(pdto[2]->data.size(), 4u);
  EXPECT_EQ(read_u32(pdto[2]->data, 0), 0u);
}
TEST(FormLink, PackageTargetCollectionReportsOnlyFormIdVariants) {
  auto plugin = fo4::read_plugin(make_plugin(), "PackagePatch.esp");
  const auto hits = fo4::collect_form_links(plugin);
  std::size_t ptdtHits = 0;
  std::size_t pdtoHits = 0;
  for (const auto& hit : hits) {
    if (hit.subrecord.to_string() == "PTDT") {
      ++ptdtHits;
      EXPECT_EQ(hit.offset, 4u);
      EXPECT_TRUE(hit.raw.value() == 0x02000812u || hit.raw.value() == 0x02000813u);
    }
    if (hit.subrecord.to_string() == "PDTO") {
      ++pdtoHits;
      EXPECT_EQ(hit.offset, 4u);
      EXPECT_EQ(hit.raw.value(), 0x02000816u);
    }
  }
  EXPECT_EQ(ptdtHits, 2u);
  EXPECT_EQ(pdtoHits, 1u);
}
}  // namespace sec_test_package_targets
