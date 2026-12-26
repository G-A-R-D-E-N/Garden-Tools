#include "esm_test_helpers.hpp"
#include "esm_record_schema_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_vegetation.h"
#include "fo4/core/flags.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/message_buttons.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace sec_test_static_light_records {
using fo4::test::esm::sig; using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
using Subrecords = std::vector<std::pair<std::string_view, Bytes>>;
constexpr auto k_updated = fo4::ScalarMutationStatus::updated;
constexpr auto k_link_updated = fo4::FormLinkFieldMutationStatus::updated;
constexpr std::array<std::string_view, 7> k_batch{"STAT", "LIGH", "BNDS", "LAYR", "LGTM", "MSWP", "TXST"};
bool in_batch(fo4::Signature signature) {
  return std::any_of(k_batch.begin(), k_batch.end(), [&](std::string_view name) { return signature == sig(name); });
}
Bytes u8le(std::uint8_t value) {
  fo4::test::ByteWriter out;
  out.u8(value);
  return out.bytes;
}
Bytes u16le(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}
Bytes u32le(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
Bytes f32le(float value) {
  fo4::test::ByteWriter out;
  out.f32(value);
  return out.bytes;
}
Bytes concat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}
Bytes patched(Bytes data, std::size_t offset, const Bytes& value) {
  std::copy(value.begin(), value.end(), data.begin() + static_cast<std::ptrdiff_t>(offset));
  return data;
}
Bytes light_data() {
  return concat({u32le(0), u32le(0), u8le(255), u8le(200), u8le(100), u8le(0), u32le(8), f32le(1.0f), f32le(90.0f),
                 f32le(10.0f), f32le(0.0f), f32le(0.0f), f32le(0.0f), f32le(0.0f), f32le(0.0f), f32le(0.0f), f32le(2.0f), f32le(0.5f), u32le(0), f32le(0.0f)});
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const Subrecords& subrecords) {
  const auto header = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& [name, data] : subrecords) fo4::test::write_subrecord(out, name, std::span<const std::byte>(data));
  fo4::test::end_record(out, header);
}
void write_group(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const Subrecords& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  write_record(out, signature, form_id, subrecords);
  fo4::test::end_group(out, group);
}
Bytes make_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  write_group(out, "STAT", 0x01000800, {{"MODL", zstr("Meshes\\Stat.nif")}, {"DNAM", concat({f32le(90.0f), u32le(0), f32le(1.0f), f32le(1.0f)})}});
  write_group(out, "LIGH", 0x01000801, {{"DATA", light_data()}, {"FNAM", f32le(1.0f)}, {"NAM0", zstr("Textures\\Gobo.dds")}, {"LNAM", u32le(0)}});
  write_group(out, "BNDS", 0x01000802, {{"DNAM", concat({f32le(1.0f), u16le(4), u16le(0), f32le(1.0f), f32le(1.0f), f32le(1.0f), f32le(0.5f), f32le(0.25f)})},
               {"TNAM", u32le(0)}});
  write_group(out, "LAYR", 0x01000803, {{"PNAM", u32le(0)}});
  write_group(out, "LGTM", 0x01000804, {{"DATA", Bytes(136)}, {"DALC", Bytes(32)}});
  write_group(out, "MSWP", 0x01000805, {{"BNAM", zstr("Materials\\A.bgsm")}, {"SNAM", zstr("Materials\\B.bgsm")}});
  write_group(out, "TXST", 0x01000806, {{"TX00", zstr("Textures\\Diffuse.dds")}, {"MNAM", zstr("Materials\\Test.bgsm")}, {"DODT", Bytes(36)},
               {"DNAM", u16le(1)}});
  return out.bytes;
}
Bytes payload(const fo4::Plugin& plugin, std::string_view key_text, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key_text));
  if (record == nullptr) return {};
  for (const auto& sub : record->subrecords) { if (sub.signature == sig(signature)) return sub.data; }
  return {};
}
}  // namespace
TEST(StaticLightSynthetic, EveryBatchRowDecodesOnItsRecord) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  std::size_t decoded = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (!in_batch(record.header.signature)) return;
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      for (const auto& sub : record.subrecords) {
        if (sub.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
        if (bytes.empty()) continue;
        static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
        ++decoded;
      }
    }
  });
  EXPECT_GE(decoded, 59u);
}
TEST(StaticLightSynthetic, EditsOneFieldPerRecordAndRereadsIt) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000800:Patch.esp"), *fo4::schema::scalar_field_descriptor("STAT\\MaxAngle"), 0, "45"),
            k_updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000800:Patch.esp"), *fo4::schema::formlink_field_descriptor("STAT\\Material"),
                                           fo4::FormKey::parse("000123:Fallout4.esm")), k_link_updated);
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse("000800:Patch.esp"), "STAT\\Model", 0, "Meshes\\Other.nif"), k_updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000801:Patch.esp"), *fo4::schema::scalar_field_descriptor("LIGH\\Radius"), 0, "512"),
            k_updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000802:Patch.esp"), *fo4::schema::scalar_field_descriptor("BNDS\\DefaultSlices"), 0, "6"),
            k_updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000803:Patch.esp"), *fo4::schema::formlink_field_descriptor("LAYR\\Parent"),
                                           fo4::FormKey::parse("000123:Fallout4.esm")), k_link_updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse("000804:Patch.esp"), *fo4::schema::scalar_field_descriptor("LGTM\\FogPower"), 0, "2"),
            k_updated);
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse("000806:Patch.esp"), "TXST\\Diffuse", 0, "Textures\\New_d.dds"), k_updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "000800:Patch.esp", "DNAM"), concat({f32le(45.0f), u32le(0x00000123), f32le(1.0f), f32le(1.0f)}));
  EXPECT_EQ(payload(reread, "000800:Patch.esp", "MODL"), zstr("Meshes\\Other.nif"));
  EXPECT_EQ(payload(reread, "000801:Patch.esp", "DATA"), patched(light_data(), 4, u32le(512)));
  EXPECT_EQ(payload(reread, "000802:Patch.esp", "DNAM"), patched(concat({f32le(1.0f), u16le(4), u16le(0), f32le(1.0f), f32le(1.0f), f32le(1.0f), f32le(0.5f),
                            f32le(0.25f)}), 4, u16le(6)));
  EXPECT_EQ(payload(reread, "000803:Patch.esp", "PNAM"), u32le(0x00000123));
  EXPECT_EQ(payload(reread, "000804:Patch.esp", "DATA"), patched(Bytes(136), 36, f32le(2.0f)));
  EXPECT_EQ(payload(reread, "000806:Patch.esp", "TX00"), zstr("Textures\\New_d.dds"));
}
TEST(StaticLightSynthetic, MaterialSwapArraysStayUntouchedAndFlatFnamHasNoRow) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor("MSWP\\FNAM").has_value());
  EXPECT_TRUE(fo4::schema::formlink_fields(sig("MSWP")).empty());
  EXPECT_EQ(payload(plugin, "000805:Patch.esp", "BNAM"), zstr("Materials\\A.bgsm"));
  EXPECT_EQ(payload(plugin, "000805:Patch.esp", "SNAM"), zstr("Materials\\B.bgsm"));
}
}  // namespace sec_test_static_light_records

namespace sec_test_record_keywords {
namespace {
using npc_visual_fixture::Rec;
using npc_visual_fixture::build;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;
constexpr std::uint32_t k_npc_two = 0x910;
constexpr std::uint32_t k_race_one = 0x911;
constexpr std::uint32_t k_npc_none = 0x912;
constexpr std::uint32_t k_npc_bad_count = 0x913;
constexpr std::uint32_t k_npc_null_entry = 0x914;
constexpr std::uint32_t k_npc_twice = 0x915;
constexpr std::uint32_t k_furn = 0x916;
constexpr std::uint32_t k_quest = 0x917;
constexpr std::uint32_t k_keyword_a = 0x920;
constexpr std::uint32_t k_keyword_b = 0x921;
std::vector<Rec> records() {
  return {
      Rec{"NPC_", k_npc_two, {{"EDID", zstr("Two")}, {"KSIZ", words({2})}, {"KWDA", words({k_keyword_b, k_keyword_a})}}},
      Rec{"RACE", k_race_one, {{"EDID", zstr("Race")}, {"KSIZ", words({1})}, {"KWDA", words({k_keyword_a})}}},
      Rec{"NPC_", k_npc_none, {{"EDID", zstr("None")}}},
      Rec{"NPC_", k_npc_bad_count, {{"EDID", zstr("Bad")}, {"KSIZ", words({3})}, {"KWDA", words({k_keyword_a})}}},
      Rec{"NPC_", k_npc_null_entry, {{"EDID", zstr("Null")}, {"KSIZ", words({2})}, {"KWDA", words({0, k_keyword_a})}}}, Rec{"NPC_", k_npc_twice,
          {{"EDID", zstr("Twice")}, {"KSIZ", words({1})}, {"KWDA", words({k_keyword_a})}, {"KWDA", words({k_keyword_b})}}},
      Rec{"QUST", k_quest, {{"EDID", zstr("Quest")}, {"KSIZ", words({1})}, {"KWDA", words({k_keyword_a})}}},
      Rec{"FURN", k_furn, {{"EDID", zstr("Furn")}, {"KSIZ", words({1})}, {"KWDA", words({k_keyword_a})}}}, };
}
class RecordKeywordsCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_record_keywords_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = (root_ / "Base.esm").string();
    const auto bytes = build({}, 0x1, records());
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    env_.reset(env);
  }
  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{"Base.esm", local}, &record), RADICLE_STATUS_OK);
    return record;
  }
  std::filesystem::path root_;
  std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)> env_{nullptr, radicle_env_destroy};
};
}  // namespace
TEST(RecordKeywordsDecode, ReadsKwdaInStoredOrderForAnyRecordSignature) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, records())}});
  const auto npc = fo4::env::decode_record_keywords(env, *env.winner(key(k_npc_two)));
  ASSERT_EQ(npc.size(), 2u);
  EXPECT_EQ(npc[0], key(k_keyword_b));
  EXPECT_EQ(npc[1], key(k_keyword_a));
  const auto race = fo4::env::decode_record_keywords(env, *env.winner(key(k_race_one)));
  ASSERT_EQ(race.size(), 1u);
  EXPECT_EQ(race[0], key(k_keyword_a));
  EXPECT_TRUE(fo4::env::decode_record_keywords(env, *env.winner(key(k_npc_none))).empty());
}
TEST(RecordKeywordsDecode, FailsClosedOnMismatchedKsizAndDuplicateKwda) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, records())}});
  EXPECT_THROW(fo4::env::decode_record_keywords(env, *env.winner(key(k_npc_bad_count))), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_record_keywords(env, *env.winner(key(k_npc_twice))), fo4::env::WorldDecodeError);
}
TEST(RecordKeywordsDecode, FurnitureReaderStillRejectsOtherSignatures) {
  const auto env = make_env({{"Base.esm", build({}, 0x1, records())}});
  EXPECT_EQ(fo4::env::decode_furniture_keywords(env, *env.winner(key(k_furn))).size(), 1u);
  EXPECT_THROW(fo4::env::decode_furniture_keywords(env, *env.winner(key(k_npc_two))), fo4::env::WorldDecodeError);
}
TEST_F(RecordKeywordsCApi, ReturnsKeysInStoredOrderAndFreeReleasesThem) {
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_two), &keys, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  EXPECT_STREQ(keys[0].plugin, "Base.esm");
  EXPECT_EQ(keys[0].local_id, k_keyword_b);
  EXPECT_EQ(keys[1].local_id, k_keyword_a);
  radicle_free_form_keys(keys);
}
TEST_F(RecordKeywordsCApi, RecordWithoutKwdaAnswersAnEmptyArray) {
  radicle_form_key sentinel{};
  radicle_form_key* keys = &sentinel;
  size_t count = 7;
  ASSERT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_none), &keys, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
}
TEST_F(RecordKeywordsCApi, NullKeywordEntriesAreDropped) {
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_null_entry), &keys, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(keys[0].local_id, k_keyword_a);
  radicle_free_form_keys(keys);
}
TEST_F(RecordKeywordsCApi, MalformedKeywordsAreParseErrorsAndArgumentsAreChecked) {
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_bad_count), &keys, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_twice), &keys, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_record_keywords(nullptr, winner(k_npc_two), &keys, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_record_keywords(env_.get(), nullptr, &keys, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_two), nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_record_keywords(env_.get(), winner(k_npc_two), &keys, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(RecordKeywordsCApi, QuestIsRejectedBecauseAliasBlocksRepeatKwda) {
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_record_keywords(env_.get(), winner(k_quest), &keys, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
}
}  // namespace sec_test_record_keywords

namespace sec_test_formlink_list_management {
namespace {
std::vector<std::byte> simple_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x804, 1.0f, 0, 131);
  const auto colors = fo4::test::begin_group(out, "CLFM", 0);
  for (std::uint32_t id = 0x800; id <= 0x802; ++id) {
    const auto color = fo4::test::begin_record(out, "CLFM", 0, id, 131);
    fo4::test::end_record(out, color);
  }
  fo4::test::end_group(out, colors);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000803, 131);
  for (std::uint32_t id : {0x800u, 0x801u, 0x802u}) {
    fo4::test::ByteWriter link;
    link.u32(id);
    fo4::test::write_subrecord(out, "AHCM", link.bytes);
    if (id == 0x800u) {
      fo4::test::write_subrecord(out, "SGNM", std::string_view{"keep\0", 5});
    }
  }
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}
std::vector<std::byte> nested_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 3, 0x803, 1.0f, 0, 131);
  const auto keywords = fo4::test::begin_group(out, "KYWD", 0);
  for (std::uint32_t id = 0x800; id <= 0x801; ++id) {
    const auto keyword = fo4::test::begin_record(out, "KYWD", 0, id, 131);
    fo4::test::end_record(out, keyword);
  }
  fo4::test::end_group(out, keywords);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000802, 131);
  for (std::uint32_t id : {0x800u, 0x801u}) {
    fo4::test::ByteWriter link;
    link.u32(id);
    fo4::test::write_subrecord(out, "SAKD", link.bytes);
    if (id == 0x800u) {
      fo4::test::write_subrecord(out, "SGNM", std::string_view{"preserve\0", 9});
    }
  }
  const std::vector<std::byte> terminator(4, std::byte{0});
  fo4::test::write_subrecord(out, "SRAF", terminator);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}
std::uint32_t nth_raw(const fo4::Record& record, std::string_view signature, std::size_t wanted) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t ordinal = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig) continue;
    if (ordinal++ != wanted) continue;
    EXPECT_EQ(subrecord.data.size(), 4u);
    std::uint32_t raw = 0;
    if (subrecord.data.size() == 4) { std::memcpy(&raw, subrecord.data.data(), sizeof(raw)); }
    return raw;
  }
  ADD_FAILURE() << "missing requested subrecord";
  return 0;
}
std::size_t count_signature(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == sig) ++count; }
  return count;
}
}  // namespace
TEST(FormLinkListManagement, QueriesMovesAndClearsSimpleListsWithoutMovingNeighbors) {
  auto plugin = fo4::read_plugin(simple_plugin(), "Lists.esp");
  const auto race = fo4::FormKey::parse("000803:Lists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  const auto initial = fo4::schema::record_formlink_list_size(plugin, race, *descriptor);
  ASSERT_TRUE(initial.has_value());
  EXPECT_EQ(*initial, 3u);
  ASSERT_EQ( fo4::schema::move_record_formlink_list_element( plugin, race, *descriptor, 0, 2), fo4::schema::FormLinkListMutationStatus::updated);
  const auto* moved = fo4::find_record(plugin, race);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(nth_raw(*moved, "AHCM", 0), 0x00000801u);
  EXPECT_EQ(nth_raw(*moved, "AHCM", 1), 0x00000802u);
  EXPECT_EQ(nth_raw(*moved, "AHCM", 2), 0x00000800u);
  EXPECT_EQ(count_signature(*moved, "SGNM"), 1u);
  ASSERT_EQ( fo4::schema::clear_record_formlink_list(plugin, race, *descriptor), fo4::schema::FormLinkListMutationStatus::updated);
  const auto* cleared = fo4::find_record(plugin, race);
  ASSERT_NE(cleared, nullptr);
  EXPECT_EQ(count_signature(*cleared, "AHCM"), 0u);
  EXPECT_EQ(count_signature(*cleared, "SGNM"), 1u);
  const auto size = fo4::schema::record_formlink_list_size(plugin, race, *descriptor);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(*size, 0u);
}
TEST(FormLinkListManagement, QueriesMovesAndClearsNestedListsWithoutRemovingTerminator) {
  auto plugin = fo4::read_plugin(nested_plugin(), "Nested.esp");
  const auto race = fo4::FormKey::parse("000802:Nested.esp");
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[0]\\ActorKeywords");
  ASSERT_TRUE(scoped.has_value());
  const auto initial = fo4::schema::record_nested_formlink_list_size( plugin, race, scoped->descriptor, scoped->container_index);
  ASSERT_TRUE(initial.has_value());
  EXPECT_EQ(*initial, 2u);
  ASSERT_EQ( fo4::schema::move_record_nested_formlink_list_element( plugin, race, scoped->descriptor, scoped->container_index, 1, 0),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto* moved = fo4::find_record(plugin, race);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(nth_raw(*moved, "SAKD", 0), 0x00000801u);
  EXPECT_EQ(nth_raw(*moved, "SAKD", 1), 0x00000800u);
  EXPECT_EQ(count_signature(*moved, "SGNM"), 1u);
  EXPECT_EQ(count_signature(*moved, "SRAF"), 1u);
  ASSERT_EQ( fo4::schema::clear_record_nested_formlink_list( plugin, race, scoped->descriptor, scoped->container_index),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto* cleared = fo4::find_record(plugin, race);
  ASSERT_NE(cleared, nullptr);
  EXPECT_EQ(count_signature(*cleared, "SAKD"), 0u);
  EXPECT_EQ(count_signature(*cleared, "SGNM"), 1u);
  EXPECT_EQ(count_signature(*cleared, "SRAF"), 1u);
  const auto size = fo4::schema::record_nested_formlink_list_size( plugin, race, scoped->descriptor, scoped->container_index);
  ASSERT_TRUE(size.has_value());
  EXPECT_EQ(*size, 0u);
}
}  // namespace sec_test_formlink_list_management

namespace sec_test_vegetation {
using fo4::test::esm::words;
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec { std::string signature; std::uint32_t id; std::vector<Sub> subs; };
std::vector<std::byte> text(const char* value) {
  fo4::test::ByteWriter out;
  out.raw(value);
  out.u8(0);
  return out.bytes;
}
class VegetationRead : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_vegetation_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Vegetation.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto h = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1); hedr.u32(static_cast<std::uint32_t>(records.size())); hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, h);
    for (const auto& record : records) {
      const auto group = fo4::test::begin_group(out, record.signature, 0);
      const auto rec = fo4::test::begin_record(out, record.signature, 0, record.id, 131);
      for (const auto& [tag, bytes] : record.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, rec); fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() { const std::filesystem::path paths[] = {path}; return fo4::env::Environment::load(paths); }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Vegetation.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root, path;
};
std::vector<std::byte> grass_payload() {
  fo4::test::ByteWriter b;
  b.u8(0xFE); b.u8(4); b.u8(90); b.u8(0xAA); b.u16(500); b.u16(0xBBCC); b.u32(7);
  b.f32(32); b.f32(0.2f); b.f32(0.5f); b.f32(10); b.u32(0xDDCCBB81);
  return b.bytes;
}
TEST_F(VegetationRead, StoredFieldsAndRepeatedGrassLinksPreserveValuesAndBytes) {
  fo4::test::ByteWriter wind; for (int i = 0; i < 12; ++i) wind.f32(static_cast<float>(i));
  const auto seasons = words({0x04030201});
  write({{"GRAS", 0x800, {{"DATA", grass_payload()}, {"MODL", text("grass.nif")}}},
         {"TREE", 0x801, {{"CNAM", wind.bytes}, {"PFPC", seasons}, {"PFIG", words({0x810})}, {"SNAM", words({0x811})}}},
         {"FLOR", 0x802, {{"PFPC", seasons}, {"PFIG", words({0x812})}, {"FNAM", {std::byte{0x34}, std::byte{0x80}}}}},
         {"LTEX", 0x803, {{"GNAM", words({0x800})}, {"GNAM", words({0})}, {"GNAM", words({0x800})}}}});
  const auto env = load(); const auto g = fo4::env::decode_grass(env, record(env, 0x800));
  ASSERT_TRUE(g); EXPECT_EQ(g->density, 0xFE); EXPECT_EQ(g->min_slope, 4); EXPECT_EQ(g->max_slope, 90);
  EXPECT_EQ(g->units_from_water, 500); EXPECT_EQ(g->water_type, 7u); EXPECT_EQ(g->position_range, 32);
  EXPECT_EQ(g->height_range, 0.2f); EXPECT_EQ(g->color_range, 0.5f); EXPECT_EQ(g->wave_period, 10); EXPECT_EQ(g->flags, 0x81);
  EXPECT_EQ(env.metadata(record(env, 0x800)).model, "grass.nif");
  const auto t = fo4::env::decode_tree(env, record(env, 0x801)); ASSERT_TRUE(t.wind); EXPECT_EQ((*t.wind)[11], 11);
  EXPECT_EQ(t.harvest.ingredient->local().value(), 0x810u); EXPECT_EQ((*t.harvest.seasons)[3], 4);
  const auto f = fo4::env::decode_flora(env, record(env, 0x802)); EXPECT_EQ(f.flags, 0x8034);
  EXPECT_EQ(f.harvest.ingredient->local().value(), 0x812u);
  const auto links = fo4::env::decode_landscape_grasses(env, record(env, 0x803)); ASSERT_EQ(links.size(), 3);
  EXPECT_EQ(links[0].local().value(), 0x800u); EXPECT_TRUE(links[1].owner().empty()); EXPECT_EQ(links[2], links[0]);
  EXPECT_EQ(fo4::write_plugin(env.plugin(0)), fo4::test::original_bytes(env.plugin(0)));
}
TEST_F(VegetationRead, AbsentFieldsStayAbsentAndMalformedKnownFieldsFailClosed) {
  write({{"GRAS", 0x800, {}}, {"TREE", 0x801, {}}, {"FLOR", 0x802, {}}, {"LTEX", 0x803, {}}});
  const auto empty = load(); EXPECT_FALSE(fo4::env::decode_grass(empty, record(empty, 0x800)));
  EXPECT_FALSE(fo4::env::decode_tree(empty, record(empty, 0x801)).wind);
  EXPECT_FALSE(fo4::env::decode_flora(empty, record(empty, 0x802)).flags);
  EXPECT_TRUE(fo4::env::decode_landscape_grasses(empty, record(empty, 0x803)).empty());
  write({{"GRAS", 0x800, {{"DATA", words({1})}}}, {"TREE", 0x801, {{"CNAM", words({1})}}},
         {"FLOR", 0x802, {{"PFPC", {std::byte{1}}}}}, {"LTEX", 0x803, {{"GNAM", words({0x800, 0x800})}}}});
  const auto bad = load();
  ASSERT_TRUE(fo4::env::decode_grass(bad, record(bad, 0x800)));
  EXPECT_FALSE(fo4::env::decode_tree(bad, record(bad, 0x801)).wind);
  EXPECT_THROW(fo4::env::decode_flora(bad, record(bad, 0x802)), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::decode_landscape_grasses(bad, record(bad, 0x803)), fo4::env::WorldDecodeError);
  write({{"GRAS", 0x800, {{"DATA", grass_payload()}, {"DATA", grass_payload()}}}});
  const auto duplicate = load();
  EXPECT_THROW(fo4::env::decode_grass(duplicate, record(duplicate, 0x800)), fo4::env::WorldDecodeError);
}
TEST_F(VegetationRead, PresentGrassDataUsesZeroFilledPrefixAndTreeKeepsOtherLengthsOpaque) {
  for (const std::size_t size : {0u, 1u, 5u, 31u, 32u, 33u}) {
    auto data = grass_payload(); data.resize(size, std::byte{0xAA});
    write({{"GRAS", 0x800, {{"DATA", data}}}, {"TREE", 0x801, {{"CNAM", data}}}});
    const auto env = load();
    const auto grass = fo4::env::decode_grass(env, record(env, 0x800));
    ASSERT_TRUE(grass);
    EXPECT_EQ(grass->density, size == 0 ? 0 : 0xFE);
    EXPECT_EQ(grass->units_from_water, size < 5 ? 0 : (size == 5 ? 0xF4 : 500));
    EXPECT_EQ(grass->flags, size < 29 ? 0 : 0x81);
    EXPECT_FALSE(fo4::env::decode_tree(env, record(env, 0x801)).wind);
    EXPECT_EQ(fo4::write_plugin(env.plugin(0)), fo4::test::original_bytes(env.plugin(0)));
  }
}
TEST_F(VegetationRead, WaterFilterIsActiveOnlyForModesUpToFive) {
  fo4::env::GrassData grass;
  for (const std::uint32_t mode : {0u, 1u, 2u, 3u, 4u, 5u}) {
    grass.water_type = mode;
    EXPECT_TRUE(grass.water_filter_active()) << mode;
  }
  for (const std::uint32_t mode : {6u, 7u, 0x80000000u, 0xFFFFFFFFu}) {
    grass.water_type = mode;
    EXPECT_FALSE(grass.water_filter_active()) << mode;
  }
}
TEST_F(VegetationRead, RuntimeLandscapeGrassViewDropsNullLinksAndKeepsStoredOrder) {
  write({{"LTEX", 0x803, {{"GNAM", words({0x800})}, {"GNAM", words({0})}, {"GNAM", words({0x801})}}}});
  const auto env = load();
  const auto stored = fo4::env::decode_landscape_grasses(env, record(env, 0x803));
  ASSERT_EQ(stored.size(), 3u);
  const auto view = fo4::env::landscape_grasses_runtime_view(env, record(env, 0x803));
  ASSERT_EQ(view.size(), 2u);
  EXPECT_EQ(view[0], stored[0]);
  EXPECT_EQ(view[1], stored[2]);
  EXPECT_EQ(view[1].local().value(), 0x801u);
}
}
}  // namespace sec_test_vegetation

namespace sec_test_message_buttons {
using fo4::test::esm::u32_bytes; using fo4::test::esm::Bytes;
namespace {
using fo4::test::scope::Body;
using fo4::test::scope::ctda_bytes;
using fo4::test::scope::zstring;
fo4::FormKey mesg_key() { return fo4::FormKey::parse("000800:Cond.esp"); }
std::vector<std::byte> make_localized_plugin(const Body& body, std::uint32_t tes4_flags) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x802, 1.0f, tes4_flags);
  const auto group = fo4::test::begin_group(out, "MESG", 0);
  const auto record = fo4::test::begin_record(out, "MESG", 0, 0x00000800);
  for (const auto& [sig, data] : body) fo4::test::write_subrecord(out, sig, std::span<const std::byte>{data});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000801);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  return out.bytes;
}
fo4::Plugin reparse(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp"); }
std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, mesg_key())->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view signature) {
  std::vector<Bytes> out;
  for (const auto& subrecord : fo4::find_record(plugin, mesg_key())->subrecords) {
    if (subrecord.signature.to_string() == signature) out.push_back(subrecord.data);
  }
  return out;
}
std::uint32_t word(const Bytes& data) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[i])) << (8 * i); }
  return value;
}
fo4::schema::LocalizedString inline_text(std::string text) {
  fo4::schema::LocalizedString value;
  value.text = std::move(text);
  return value;
}
fo4::schema::LocalizedString string_id(std::uint32_t id) {
  fo4::schema::LocalizedString value;
  value.id = id;
  return value;
}
Body base_body(std::uint32_t flags) {
  return {{"DESC", zstring("Body")}, {"INAM", Bytes(4)}, {"DNAM", u32_bytes(flags)}};
}
Body with_tail(Body body, Body tail) {
  body.insert(body.end(), tail.begin(), tail.end());
  return body;
}
}  // namespace
TEST(MessageButtons, ReplacesButtonsAndTheirConditionsAndSetsTheMessageBoxBit) {
  auto plugin = fo4::test::scope::make_plugin( "MESG", with_tail(base_body(0x2u), {{"ITXT", zstring("Old")}, {"CTDA", ctda_bytes(1)}, {"CIS1", zstring("p")},
                                          {"ITXT", zstring("Older")}, {"CTDA", ctda_bytes(2)}}));
  const std::vector<fo4::schema::LocalizedString> texts{inline_text("Use"), inline_text("Cancel")};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), texts), fo4::forms::MessageButtonsWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "DESC", "INAM", "DNAM", "ITXT", "ITXT"}));
  EXPECT_EQ(payloads(after, "ITXT"), (std::vector<Bytes>{zstring("Use"), zstring("Cancel")}));
  EXPECT_EQ(word(payloads(after, "DNAM").at(0)), 0x3u);
}
TEST(MessageButtons, AnEmptyListClearsTheButtonsAndStillSetsTheBit) {
  auto plugin = fo4::test::scope::make_plugin( "MESG", with_tail(base_body(0), {{"ITXT", zstring("Old")}, {"CTDA", ctda_bytes(1)}}));
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), {}), fo4::forms::MessageButtonsWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "DESC", "INAM", "DNAM"}));
  EXPECT_EQ(word(payloads(after, "DNAM").at(0)), 0x1u);
}
TEST(MessageButtons, InsertsAMissingDnamAtItsAuthoringPositionBeforeTheButtons) {
  auto plugin = fo4::test::scope::make_plugin( "MESG", {{"DESC", zstring("Body")}, {"INAM", Bytes(4)}, {"TNAM", u32_bytes(5)}, {"NNAM", zstring("n")}});
  const std::vector<fo4::schema::LocalizedString> texts{inline_text("Ok")};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), texts), fo4::forms::MessageButtonsWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "DESC", "INAM", "DNAM", "TNAM", "NNAM", "ITXT"}));
  EXPECT_EQ(word(payloads(after, "DNAM").at(0)), 0x1u);
}
TEST(MessageButtons, ALocalizedPluginTakesStringIdsAndRefusesInlineText) {
  auto plugin = fo4::read_plugin(make_localized_plugin(base_body(0), fo4::RecordFlags::localized), "Cond.esp");
  const std::vector<fo4::schema::LocalizedString> ids{string_id(0x1234), string_id(0x1235)};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), ids), fo4::forms::MessageButtonsWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(payloads(after, "ITXT"), (std::vector<Bytes>{u32_bytes(0x1234), u32_bytes(0x1235)}));
  const std::vector<fo4::schema::LocalizedString> text{inline_text("Use")};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), text), fo4::forms::MessageButtonsWrite::localization_mismatch);
  auto plain = fo4::test::scope::make_plugin("MESG", base_body(0));
  EXPECT_EQ(fo4::forms::set_message_buttons(plain, mesg_key(), ids), fo4::forms::MessageButtonsWrite::localization_mismatch);
}
TEST(MessageButtons, RefusalsChangeNothing) {
  auto plugin = fo4::test::scope::make_plugin( "MESG", with_tail(base_body(0x2u), {{"ITXT", zstring("Old")}, {"CTDA", ctda_bytes(1)}}));
  const auto before = fo4::write_plugin(plugin);
  const std::vector<fo4::schema::LocalizedString> good{inline_text("Use")};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, fo4::FormKey::parse("000999:Cond.esp"), good), fo4::forms::MessageButtonsWrite::record_missing);
  const std::vector<fo4::schema::LocalizedString> empty_text{inline_text("")};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), empty_text), fo4::forms::MessageButtonsWrite::invalid_text);
  const std::vector<fo4::schema::LocalizedString> nul_text{inline_text(std::string("a\0b", 3))};
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), nul_text), fo4::forms::MessageButtonsWrite::invalid_text);
  const std::vector<fo4::schema::LocalizedString> many(65536, inline_text("x"));
  EXPECT_EQ(fo4::forms::set_message_buttons(plugin, mesg_key(), many), fo4::forms::MessageButtonsWrite::too_many_buttons);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  auto foreign = fo4::test::scope::make_plugin( "MESG", with_tail(base_body(0), {{"ITXT", zstring("Old")}, {"ZZZZ", Bytes(1)}}));
  const auto foreign_before = fo4::write_plugin(foreign);
  EXPECT_EQ(fo4::forms::set_message_buttons(foreign, mesg_key(), good), fo4::forms::MessageButtonsWrite::unexpected_layout);
  EXPECT_EQ(fo4::write_plugin(foreign), foreign_before);
  auto doubled = fo4::test::scope::make_plugin("MESG", {{"DNAM", u32_bytes(0)}, {"DNAM", u32_bytes(0)}});
  EXPECT_EQ(fo4::forms::set_message_buttons(doubled, mesg_key(), good), fo4::forms::MessageButtonsWrite::unexpected_layout);
  auto short_dnam = fo4::test::scope::make_plugin("MESG", {{"DNAM", Bytes(2)}});
  EXPECT_EQ(fo4::forms::set_message_buttons(short_dnam, mesg_key(), good), fo4::forms::MessageButtonsWrite::unexpected_layout);
  auto unordered = fo4::test::scope::make_plugin("MESG", {{"ZZZZ", Bytes(1)}});
  EXPECT_EQ(fo4::forms::set_message_buttons(unordered, mesg_key(), good), fo4::forms::MessageButtonsWrite::no_insertion_point);
  auto other = fo4::read_plugin(make_localized_plugin(base_body(0), 0), "Cond.esp");
  EXPECT_EQ(fo4::forms::set_message_buttons(other, fo4::FormKey::parse("000801:Cond.esp"), good), fo4::forms::MessageButtonsWrite::unsupported_record);
}
}  // namespace sec_test_message_buttons

namespace sec_test_wp9_misc_rows_c {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr std::uint32_t k_retarget_raw = 0x01000A20;
struct Link {
  std::string_view record;
  std::string_view key;
  std::string_view path;
  std::string_view subrecord;
  std::string_view target;
  std::uint32_t initial_raw;
};
constexpr Link k_links[] = {
    {"STAT", "000F01:Patch.esp", "STAT\\PreviewTransform", "PTRN", "TRNS", 0x01000F10},
    {"STAT", "000F01:Patch.esp", "STAT\\ForcedLocRefType", "FTYP", "LCRT", 0x00000F20}, };
Bytes proj_dnam(std::uint32_t vats_raw) {
  ByteWriter out;
  out.bytes.resize(89, std::byte{0});
  out.u32(vats_raw);
  return out.bytes;
}
void write_record(ByteWriter& out, std::string_view record, std::uint32_t self_raw, const std::vector<std::pair<std::string_view, Bytes>>& subrecords) {
  const auto group = fo4::test::begin_group(out, record, 0);
  const auto header = fo4::test::begin_record(out, record, 0, self_raw);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  for (const auto& [signature, data] : subrecords) { fo4::test::write_subrecord(out, signature, data); }
  fo4::test::end_record(out, header);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  write_record(out, "PROJ", 0x02000E01, {{"DNAM", proj_dnam(0x00000E10)}});
  write_record(out, "STAT", 0x02000F01, {{"PTRN", u32_bytes(0x01000F10)}, {"FTYP", u32_bytes(0x00000F20)}});
  write_record(out, "SNDR", 0x02001001, {{"CNAM", u32_bytes(0x54651A43)}});
  return out;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
std::uint32_t u32_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data.at(offset + i))) << (8 * i); }
  return value;
}
}  // namespace
TEST(WP9MiscRowsC, StatTransformAndLocRefRowsAreNonNullableLinks) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  for (const auto& link : k_links) {
    SCOPED_TRACE(link.path);
    const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(link.record), link.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string(link.subrecord));
    EXPECT_EQ(field->offset, 0u);
    EXPECT_FALSE(field->nullable);
    const auto targets = fo4::schema::formlink_field_targets(*field);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fo4::Signature::from_string(link.target));
    EXPECT_EQ(u32_at(subrecord_data(plugin, link.key, link.subrecord), 0), link.initial_raw);
    EXPECT_THROW(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(link.key), *field, fo4::FormKey{}), fo4::schema::FormLinkFieldError);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(link.key), *field, fo4::FormKey::parse("000A20:Objects.esp")),
              fo4::FormLinkFieldMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (const auto& link : k_links) {
    SCOPED_TRACE(link.path);
    EXPECT_EQ(u32_at(subrecord_data(reread, link.key, link.subrecord), 0), k_retarget_raw);
  }
}
TEST(WP9MiscRowsC, ProjVatsProjectileIsNullableAtOffset89) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("PROJ"), "PROJ\\VATSProjectile");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->subrecord, fo4::Signature::from_string("DNAM"));
  EXPECT_EQ(field->offset, 89u);
  EXPECT_TRUE(field->nullable);
  const auto targets = fo4::schema::formlink_field_targets(*field);
  ASSERT_EQ(targets.size(), 1u);
  EXPECT_EQ(targets[0], fo4::Signature::from_string("PROJ"));
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_EQ(u32_at(subrecord_data(plugin, "000E01:Patch.esp", "DNAM"), 89), 0x00000E10u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000E01:Patch.esp"), *field, fo4::FormKey{}), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(u32_at(subrecord_data(reread, "000E01:Patch.esp", "DNAM"), 89), 0u);
}
TEST(WP9MiscRowsC, SndrDescriptorTypeUsesXEditNames) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("SNDR"), "SNDR\\DescriptorType");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("CNAM"));
  EXPECT_EQ(field->scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(field->scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(*fo4::schema::scalar_value_name(field->scalar, 0x1EEF540A), "Standard");
  EXPECT_EQ(*fo4::schema::scalar_value_name(field->scalar, 0x54651A43), "Compound");
  EXPECT_EQ(*fo4::schema::scalar_value_name(field->scalar, 0xED157AE3), "AutoWeapon");
  EXPECT_FALSE(fo4::schema::scalar_value_name(field->scalar, 1).has_value());
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto raw = u32_at(subrecord_data(plugin, "001001:Patch.esp", "CNAM"), 0);
  EXPECT_EQ(raw, 0x54651A43u);
  EXPECT_EQ(*fo4::schema::scalar_value_name(field->scalar, raw), "Compound");
}
TEST(WP9MiscRowsC, ProjMuzzleFlashModelIsZstring) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("PROJ"), "PROJ\\MuzzleFlashModel");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("NAM1"));
  EXPECT_EQ(field->scalar.storage, fo4::schema::ScalarStorage::zstring);
}
}  // namespace sec_test_wp9_misc_rows_c
