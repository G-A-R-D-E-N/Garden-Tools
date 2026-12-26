#include "c_api_test_common.hpp"
#include "fo4/c_api_actor_state.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_spawn.h"
#include "npc_visual_fixture.hpp"
#include "temp_data_dir.hpp"

namespace part_test_c_api_actor_state {
namespace {

struct BytesDeleter {
  void operator()(std::uint8_t* bytes) const { radicle_free_bytes(bytes); }
};

struct DecodedDeleter {
  void operator()(radicle_actor_state_decoded* decoded) const { radicle_actor_state_free(decoded); }
};

using BytesPtr = std::unique_ptr<std::uint8_t, BytesDeleter>;
using DecodedPtr = std::unique_ptr<radicle_actor_state_decoded, DecodedDeleter>;

radicle_actor_form_key key(const char* plugin, std::uint32_t local_id) {
  return {plugin, plugin == nullptr ? 0 : std::strlen(plugin), local_id};
}

std::string text(const char* data, std::size_t size) { return std::string(data, size); }

struct Fixture {
  std::vector<radicle_actor_inventory_delta> inventory;
  std::vector<radicle_actor_value_modifier> values;
  std::vector<radicle_actor_faction_rank> factions;
  std::vector<std::uint8_t> tail;
  radicle_actor_state state{};

  Fixture() {
    inventory = {{key("Fallout4.esm", 0x0Fu), 3}, {key("DLC01.esm", 0x10u), -1}};
    values = {{"Health", 6, 25.0f}, {"Armor", 5, -4.5f}};
    factions = {{key("Fallout4.esm", 0x0001C1F1u), 2}};
    state.ref.form = key("Fallout4.esm", 0xABCDu);
    state.flags = RADICLE_ACTOR_FLAG_ENABLED | RADICLE_ACTOR_FLAG_DEAD;
    state.cell = key("Fallout4.esm", 0x00012345u);
    state.position[0] = 1.5f;
    state.position[1] = -2.25f;
    state.position[2] = 3.0f;
    state.rotation[1] = 90.0f;
    state.scale = 1.25f;
    state.forced_package = key("Fallout4.esm", 0x0002B1E1u);
    state.has_combat_target = 1;
    state.combat_target.kind = RADICLE_ACTOR_REF_CREATED;
    state.combat_target.created_id = 77;
    state.combat_target.base = key("Fallout4.esm", 0xBEEFu);
    state.combat_target.spawn_seed = 0x1122334455667788ull;
    state.bounty = 500;
    state.spawn_level = 42;
    bind();
  }

  void bind() {
    state.inventory = inventory.data();
    state.inventory_count = inventory.size();
    state.actor_values = values.data();
    state.actor_value_count = values.size();
    state.factions = factions.data();
    state.faction_count = factions.size();
    state.unknown_tail = tail.empty() ? nullptr : tail.data();
    state.unknown_tail_size = tail.size();
  }
};

std::vector<std::uint8_t> encode_ok(const radicle_actor_state& state) {
  std::uint8_t* raw = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_actor_state_encode(&state, &raw, &size), RADICLE_STATUS_OK);
  const BytesPtr owned(raw);
  return raw == nullptr ? std::vector<std::uint8_t>() : std::vector<std::uint8_t>(raw, raw + size);
}

DecodedPtr decode_ok(const std::vector<std::uint8_t>& bytes) {
  radicle_actor_state_decoded* raw = nullptr;
  EXPECT_EQ(radicle_actor_state_decode(bytes.data(), bytes.size(), &raw), RADICLE_STATUS_OK);
  return DecodedPtr(raw);
}

radicle_actor_state view_of(const DecodedPtr& decoded) {
  radicle_actor_state view{};
  EXPECT_EQ(radicle_actor_state_view(decoded.get(), &view), RADICLE_STATUS_OK);
  return view;
}

void put_le32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) bytes[offset + i] = static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFu);
}

}  // namespace

TEST(CApiActorStateTest, PopulatedStateSurvivesEncodeDecodeViewAndReencodeByteForByte) {
  Fixture fixture;
  const std::vector<std::uint8_t> bytes = encode_ok(fixture.state);
  ASSERT_GT(bytes.size(), 12u);
  EXPECT_EQ(std::string(bytes.begin(), bytes.begin() + 4), "RASV");

  const DecodedPtr decoded = decode_ok(bytes);
  ASSERT_NE(decoded.get(), nullptr);
  const radicle_actor_state view = view_of(decoded);
  EXPECT_EQ(text(view.ref.form.plugin, view.ref.form.plugin_size), "Fallout4.esm");
  EXPECT_EQ(view.ref.form.local_id, 0xABCDu);
  EXPECT_EQ(view.flags, RADICLE_ACTOR_FLAG_ENABLED | RADICLE_ACTOR_FLAG_DEAD);
  EXPECT_EQ(view.position[1], -2.25f);
  EXPECT_EQ(view.rotation[1], 90.0f);
  EXPECT_EQ(view.scale, 1.25f);
  ASSERT_EQ(view.inventory_count, 2u);
  EXPECT_EQ(view.inventory[1].count, -1);
  EXPECT_EQ(text(view.inventory[1].item.plugin, view.inventory[1].item.plugin_size), "DLC01.esm");
  ASSERT_EQ(view.actor_value_count, 2u);
  EXPECT_EQ(text(view.actor_values[1].actor_value, view.actor_values[1].actor_value_size), "Armor");
  EXPECT_EQ(view.actor_values[1].value, -4.5f);
  ASSERT_EQ(view.faction_count, 1u);
  EXPECT_EQ(view.factions[0].rank, 2);
  EXPECT_EQ(view.forced_package.local_id, 0x0002B1E1u);
  EXPECT_EQ(view.current_package.plugin_size, 0u);
  EXPECT_EQ(view.has_combat_target, 1);
  EXPECT_EQ(view.combat_target.kind, RADICLE_ACTOR_REF_CREATED);
  EXPECT_EQ(view.combat_target.created_id, 77u);
  EXPECT_EQ(view.combat_target.spawn_seed, 0x1122334455667788ull);
  EXPECT_EQ(view.bounty, 500);
  EXPECT_EQ(view.spawn_level, 42);
  EXPECT_EQ(view.unknown_tail, nullptr);
  EXPECT_EQ(view.unknown_tail_size, 0u);

  EXPECT_EQ(encode_ok(view), bytes);
}

TEST(CApiActorStateTest, ZeroedStateWithNullListsRoundTripsAndDecodesToNullLists) {
  radicle_actor_state state{};
  const std::vector<std::uint8_t> bytes = encode_ok(state);
  const DecodedPtr decoded = decode_ok(bytes);
  ASSERT_NE(decoded.get(), nullptr);
  const radicle_actor_state view = view_of(decoded);
  EXPECT_EQ(view.inventory, nullptr);
  EXPECT_EQ(view.inventory_count, 0u);
  EXPECT_EQ(view.actor_values, nullptr);
  EXPECT_EQ(view.factions, nullptr);
  EXPECT_EQ(view.has_combat_target, 0);
  EXPECT_EQ(view.ref.form.plugin_size, 0u);
  EXPECT_EQ(encode_ok(view), bytes);
}

TEST(CApiActorStateTest, UnknownTrailingBytesSurviveDecodeViewAndReencode) {
  Fixture fixture;
  std::vector<std::uint8_t> bytes = encode_ok(fixture.state);
  const std::vector<std::uint8_t> appended = {0xDE, 0xAD, 0xBE};
  bytes.insert(bytes.end(), appended.begin(), appended.end());
  put_le32(bytes, 8, static_cast<std::uint32_t>(bytes.size() - 12));

  const DecodedPtr decoded = decode_ok(bytes);
  ASSERT_NE(decoded.get(), nullptr);
  const radicle_actor_state view = view_of(decoded);
  ASSERT_EQ(view.unknown_tail_size, appended.size());
  EXPECT_EQ(std::vector<std::uint8_t>(view.unknown_tail, view.unknown_tail + view.unknown_tail_size), appended);
  EXPECT_EQ(encode_ok(view), bytes);

  Fixture with_tail;
  with_tail.tail = appended;
  with_tail.bind();
  EXPECT_EQ(encode_ok(with_tail.state), bytes);
}

TEST(CApiActorStateTest, TextCarriesItsLengthSoAnEmbeddedNulSurvives) {
  Fixture fixture;
  const std::string name("A\0B.esp", 7);
  fixture.state.cell = {name.data(), name.size(), 9};
  const std::vector<std::uint8_t> bytes = encode_ok(fixture.state);
  const DecodedPtr decoded = decode_ok(bytes);
  ASSERT_NE(decoded.get(), nullptr);
  const radicle_actor_state view = view_of(decoded);
  EXPECT_EQ(text(view.cell.plugin, view.cell.plugin_size), name);
  EXPECT_EQ(encode_ok(view), bytes);
}

TEST(CApiActorStateTest, CreatedRefsOfOneBaseKeepDistinctIdentitiesThroughTheCView) {
  radicle_actor_state first{};
  first.ref.kind = RADICLE_ACTOR_REF_CREATED;
  first.ref.created_id = 1001;
  first.ref.base = key("Fallout4.esm", 0xBEEFu);
  first.ref.spawn_seed = 7;
  radicle_actor_state second = first;
  second.ref.created_id = 1002;
  second.ref.spawn_seed = 8;

  const DecodedPtr first_back = decode_ok(encode_ok(first));
  const DecodedPtr second_back = decode_ok(encode_ok(second));
  ASSERT_NE(first_back.get(), nullptr);
  ASSERT_NE(second_back.get(), nullptr);
  const radicle_actor_state a = view_of(first_back);
  const radicle_actor_state b = view_of(second_back);
  EXPECT_EQ(a.ref.kind, RADICLE_ACTOR_REF_CREATED);
  EXPECT_EQ(a.ref.created_id, 1001u);
  EXPECT_EQ(a.ref.spawn_seed, 7u);
  EXPECT_EQ(b.ref.created_id, 1002u);
  EXPECT_EQ(b.ref.spawn_seed, 8u);
  EXPECT_EQ(a.ref.base.local_id, b.ref.base.local_id);
}

TEST(CApiActorStateTest, EncodeRefusesBadInputWithInvalidArgumentAndClearsOutputs) {
  Fixture fixture;
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_actor_state_encode(nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_actor_state_encode(&fixture.state, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_actor_state_encode(&fixture.state, &bytes, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto refused = [&](const radicle_actor_state& state) {
    bytes = reinterpret_cast<std::uint8_t*>(1);
    size = 99;
    EXPECT_EQ(radicle_actor_state_encode(&state, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
    EXPECT_EQ(bytes, nullptr);
    EXPECT_EQ(size, 0u);
  };

  radicle_actor_state bad_kind = fixture.state;
  bad_kind.ref.kind = static_cast<radicle_actor_ref_kind>(2);
  refused(bad_kind);

  radicle_actor_state bad_presence = fixture.state;
  bad_presence.has_combat_target = 2;
  refused(bad_presence);

  radicle_actor_state bad_target_kind = fixture.state;
  bad_target_kind.combat_target.kind = static_cast<radicle_actor_ref_kind>(-1);
  refused(bad_target_kind);

  radicle_actor_state null_list = fixture.state;
  null_list.inventory = nullptr;
  refused(null_list);

  radicle_actor_state huge_list = fixture.state;
  huge_list.faction_count = RADICLE_ACTOR_STATE_MAX_LIST_ENTRIES + 1;
  refused(huge_list);

  radicle_actor_state null_text = fixture.state;
  null_text.cell = {nullptr, 4, 0};
  refused(null_text);

  const std::string long_name(RADICLE_ACTOR_STATE_MAX_STRING_BYTES + 1, 'p');
  radicle_actor_state long_text = fixture.state;
  long_text.cell = {long_name.data(), long_name.size(), 0};
  refused(long_text);

  radicle_actor_state nameless_with_id = fixture.state;
  nameless_with_id.current_package = {nullptr, 0, 5};
  refused(nameless_with_id);

  radicle_actor_state null_tail = fixture.state;
  null_tail.unknown_tail_size = 3;
  refused(null_tail);
  EXPECT_NE(std::string(radicle_last_error()), "");
}

TEST(CApiActorStateTest, DecodeRefusesBadBlobsWithParseErrorAndLeavesOutNull) {
  Fixture fixture;
  const std::vector<std::uint8_t> good = encode_ok(fixture.state);

  const auto refused = [](const std::vector<std::uint8_t>& blob) {
    radicle_actor_state_decoded* decoded = reinterpret_cast<radicle_actor_state_decoded*>(1);
    EXPECT_EQ(radicle_actor_state_decode(blob.data(), blob.size(), &decoded), RADICLE_STATUS_PARSE_ERROR);
    EXPECT_EQ(decoded, nullptr);
  };

  std::vector<std::uint8_t> bad_magic = good;
  bad_magic[0] = 'X';
  refused(bad_magic);

  std::vector<std::uint8_t> bad_version = good;
  put_le32(bad_version, 4, RADICLE_ACTOR_STATE_FORMAT_VERSION + 1);
  refused(bad_version);

  std::vector<std::uint8_t> size_mismatch = good;
  put_le32(size_mismatch, 8, static_cast<std::uint32_t>(good.size()));
  refused(size_mismatch);

  refused(std::vector<std::uint8_t>());

  for (std::size_t length = 12; length < good.size(); ++length) {
    std::vector<std::uint8_t> cut(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length));
    put_le32(cut, 8, static_cast<std::uint32_t>(length - 12));
    refused(cut);
  }
}

TEST(CApiActorStateTest, NullArgumentsAreRefusedAndFreeAcceptsNull) {
  radicle_actor_state_decoded* decoded = nullptr;
  EXPECT_EQ(radicle_actor_state_decode(nullptr, 0, &decoded), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_actor_state_decode(nullptr, 5, &decoded), RADICLE_STATUS_INVALID_ARGUMENT);
  const std::uint8_t byte = 0;
  EXPECT_EQ(radicle_actor_state_decode(&byte, 1, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_actor_state view{};
  view.bounty = 9;
  EXPECT_EQ(radicle_actor_state_view(nullptr, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(view.bounty, 0);
  EXPECT_EQ(radicle_actor_state_view(nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_actor_state_free(nullptr);
}

TEST(CApiActorStateTest, DecodedViewDoesNotBorrowTheInputBlob) {
  Fixture fixture;
  std::vector<std::uint8_t> bytes = encode_ok(fixture.state);
  const DecodedPtr decoded = decode_ok(bytes);
  ASSERT_NE(decoded.get(), nullptr);
  std::fill(bytes.begin(), bytes.end(), std::uint8_t{0xFF});
  const radicle_actor_state view = view_of(decoded);
  EXPECT_EQ(text(view.actor_values[0].actor_value, view.actor_values[0].actor_value_size), "Health");
  EXPECT_EQ(text(view.cell.plugin, view.cell.plugin_size), "Fallout4.esm");
}
}  // namespace part_test_c_api_actor_state

namespace part_test_c_api_spawn {
using namespace npc_visual_fixture;

namespace {

using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

Bytes spawn_xesp(std::uint32_t parent, std::uint8_t flags) {
  fo4::test::ByteWriter out;
  out.u32(parent);
  out.u8(flags);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}

Bytes zone_data() {
  fo4::test::ByteWriter out;
  out.u32(0);
  out.u32(0);
  out.u8(0);
  out.u8(7);
  out.u8(0);
  out.u8(50);
  return out.bytes;
}

Bytes cnto(std::uint32_t item, std::int32_t count) {
  fo4::test::ByteWriter out;
  out.u32(item);
  out.u32(static_cast<std::uint32_t>(count));
  return out.bytes;
}

Bytes coed(std::uint32_t owner, std::uint32_t global_or_rank, float condition) {
  fo4::test::ByteWriter out;
  out.u32(owner);
  out.u32(global_or_rank);
  out.f32(condition);
  return out.bytes;
}

Rec lvli_with_row_count(std::uint32_t id, std::uint32_t item, std::uint16_t row_count) {
  auto rec = leveled("LVLI", id, 0x01, 0, {{1, item, 0}});
  for (auto& sub : rec.subs) {
    if (sub.first == "LVLO") {
      sub.second[8] = static_cast<std::byte>(row_count & 0xFFu);
      sub.second[9] = static_cast<std::byte>(row_count >> 8);
    }
  }
  return rec;
}

Rec lvli_two_rows(std::uint32_t id) {
  auto rec = leveled("LVLI", id, 0x01, 0, {{1, 0x910, 0}, {1, 0x872, 0}, {5, 0x872, 0}});
  std::uint16_t counts[] = {2, 6, 9};
  size_t row = 0;
  for (auto& sub : rec.subs) {
    if (sub.first == "LVLO") sub.second[8] = static_cast<std::byte>(counts[row++]);
  }
  return rec;
}

EnvPtr load_spawn_env() {
  auto records = base_records();
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  records.push_back(Rec{"REFR", 0x930,
                        {{"NAME", words({0x862})},
                         {"XCNT", words({3})},
                         {"XLCM", words({2})},
                         {"XEZN", words({0x940})},
                         {"XESP", spawn_xesp(0x931, 0x01)}}});
  records.push_back(Rec{"REFR", 0x931, {{"NAME", words({0x870})}}});
  records.push_back(Rec{"REFR", 0x932, {{"NAME", words({0x87F})}}});
  records.push_back(npc({.id = 0x872}));
  records.push_back(leveled("LVLN", 0x87F, 0x01, 0, {{1, 0x872, 0}}));
  records.push_back(lvli_with_row_count(0xB00, 0x910, 4));
  records.push_back(lvli_two_rows(0xB01));
  records.push_back(Rec{"NPC_", 0x873,
                        {{"EDID", zstr("Merchant")},
                         {"DOFT", words({0x910})},
                         {"COCT", words({3})},
                         {"CNTO", cnto(0x910, 2)},
                         {"COED", coed(0x872, 7, 0.5f)},
                         {"CNTO", cnto(0xB00, 1)},
                         {"CNTO", cnto(0x872, -3)}}});
  records.push_back(Rec{"ECZN", 0x940, {{"EDID", zstr("Zone")}, {"DATA", zone_data()}}});
  const auto bytes = build({}, 0x1, records);
  const auto root =
      std::filesystem::temp_directory_path() / ("radicle_c_api_spawn_" + std::to_string(fo4::test::process_id()));
  std::filesystem::create_directories(root);
  const auto path = (root / "Base.esm").string();
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  out.close();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  return EnvPtr(env, radicle_env_destroy);
}

radicle_form_key radicle_key(std::uint32_t local) { return radicle_form_key{"Base.esm", local}; }

}  // namespace

TEST(CApiSpawn, NullArgumentsAreRejected) {
  radicle_leveled_pick_result* pick = nullptr;
  EXPECT_EQ(radicle_leveled_pick(nullptr, radicle_key(0x870), 1, 0, 0, &pick), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  radicle_enable_verdict verdict{};
  EXPECT_EQ(radicle_ref_enable_state(nullptr, nullptr, nullptr, 0, &verdict), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_actor_spawn spawn{};
  EXPECT_EQ(radicle_placed_actor_spawn_decode(nullptr, nullptr, 1, 0, nullptr, 0, &spawn),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_spawn_plan* plan = nullptr;
  EXPECT_EQ(radicle_script_spawn_plan(nullptr, radicle_key(0x862), 1, 0, 0, 0, &plan),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(plan, nullptr);
  radicle_leveled_pick_result_free(nullptr);
  radicle_spawn_plan_free(nullptr);
}

TEST(CApiSpawn, LevelMustBeInRange) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_result* pick = nullptr;
  EXPECT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x870), 0, 0, 0, &pick), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x870), 0x10000u, 0, 0, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_spawn_plan* plan = nullptr;
  EXPECT_EQ(radicle_script_spawn_plan(env.get(), radicle_key(0x862), 0, 0, 0, 0, &plan),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_record* ref = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x930), &ref), RADICLE_STATUS_OK);
  radicle_actor_spawn spawn{};
  EXPECT_EQ(radicle_placed_actor_spawn_decode(env.get(), ref, 0, 0, nullptr, 0, &spawn),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_placed_actor_spawn_decode(env.get(), ref, 0x10000u, 0, nullptr, 0, &spawn),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSpawn, FlagsOverrideMaskAcceptsUseAllAndCalculateForEachAndRefusesTheRest) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_result* pick = nullptr;
  ASSERT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x87F), 1, 0, 0x02, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(pick->entry_count, 1u);
  radicle_leveled_pick_result_free(pick);
  pick = nullptr;
  EXPECT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x87F), 1, 0, 0x01, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  EXPECT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x87F), 1, 0, 0x08, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x87F), 1, 0, 0x04, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(pick->entry_count, 1u);
  EXPECT_EQ(pick->entries[0].local_id, 0x872u);
  EXPECT_EQ(pick->reason, 0u);
  radicle_leveled_pick_result_free(pick);
}

TEST(CApiSpawn, LeveledPickCountRejectsBadArguments) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_count_result* pick = nullptr;
  EXPECT_EQ(radicle_leveled_pick_count(nullptr, radicle_key(0x87F), 1, 0, 0, 1, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0, 1, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 0, 0, 0, 1, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0, 0, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0, 0x8000u, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0x01, 1, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  radicle_leveled_pick_count_result_free(nullptr);
}

TEST(CApiSpawn, LeveledPickCountMultipliesWhenTheFlagIsClearAndRollsWhenForced) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_count_result* pick = nullptr;
  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0, 3, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(pick->entry_count, 1u);
  EXPECT_EQ(pick->rolls, 1u);
  EXPECT_EQ(pick->multiplier, 3u);
  EXPECT_EQ(pick->reason, 0u);
  radicle_leveled_pick_count_result_free(pick);

  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x87F), 1, 0, 0x02, 3, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(pick->entry_count, 3u);
  EXPECT_EQ(pick->rolls, 3u);
  EXPECT_EQ(pick->multiplier, 1u);
  for (size_t i = 0; i < pick->entry_count; ++i) EXPECT_EQ(pick->entries[i].local_id, 0x872u);
  EXPECT_EQ(pick->reason, 0u);
  radicle_leveled_pick_count_result_free(pick);
}

TEST(CApiSpawn, LeveledPickCountKeepsRollingAndReportsTheReasonWhenEveryRollIsEmpty) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_count_result* pick = nullptr;
  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x870), 1, 0, 0x02, 4, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(pick->entry_count, 0u);
  EXPECT_EQ(pick->entries, nullptr);
  EXPECT_EQ(pick->reason, 2u);
  EXPECT_EQ(pick->rolls, 4u);
  radicle_leveled_pick_count_result_free(pick);
}

TEST(CApiSpawn, LeveledPickReportsItsReasonAndFreesCleanly) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_result* pick = nullptr;
  ASSERT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x870), 1, 0, 0, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(pick->entry_count, 0u);
  EXPECT_EQ(pick->reason, 2u);
  radicle_leveled_pick_result_free(pick);

  ASSERT_EQ(radicle_leveled_pick(env.get(), radicle_key(0x910), 1, 0, 0, &pick), RADICLE_STATUS_OK);
  EXPECT_EQ(pick->reason, 8u);
  radicle_leveled_pick_result_free(pick);
}

TEST(CApiSpawn, EnableStateAndOverridesAreApplied) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  const radicle_record* ref = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x930), &ref), RADICLE_STATUS_OK);
  radicle_enable_verdict verdict{};
  ASSERT_EQ(radicle_ref_enable_state(env.get(), ref, nullptr, 0, &verdict), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(verdict.enabled, 0u);
  EXPECT_EQ(verdict.stop, 0u);
  EXPECT_EQ(verdict.chain_length, 1u);
  EXPECT_EQ(std::string(verdict.deciding.plugin), "Base.esm");
  EXPECT_EQ(verdict.deciding.local_id, 0x931u);

  const radicle_ref_state_override override_parent{radicle_key(0x931), 0};
  ASSERT_EQ(radicle_ref_enable_state(env.get(), ref, &override_parent, 1, &verdict), RADICLE_STATUS_OK);
  EXPECT_EQ(verdict.enabled, 1u);
  EXPECT_EQ(verdict.stop, 1u);

  const radicle_ref_state_override duplicate[] = {{radicle_key(0x931), 0}, {radicle_key(0x931), 1}};
  EXPECT_EQ(radicle_ref_enable_state(env.get(), ref, duplicate, 2, &verdict), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSpawn, NonPlacedRecordIsRejectedForEnableState) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  const radicle_record* armor = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x910), &armor), RADICLE_STATUS_OK);
  radicle_enable_verdict verdict{};
  EXPECT_EQ(radicle_ref_enable_state(env.get(), armor, nullptr, 0, &verdict), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSpawn, PlacedActorSpawnDecodesWithoutAFreeStep) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  const radicle_record* ref = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x930), &ref), RADICLE_STATUS_OK);
  radicle_actor_spawn spawn{};
  ASSERT_EQ(radicle_placed_actor_spawn_decode(env.get(), ref, 1, 0, nullptr, 0, &spawn), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(spawn.has_base, 1u);
  EXPECT_EQ(spawn.base_kind, 1u);
  EXPECT_EQ(spawn.has_count, 1);
  EXPECT_EQ(spawn.count, 3);
  EXPECT_EQ(spawn.has_level_modifier, 1);
  EXPECT_EQ(spawn.level_modifier, 2);
  EXPECT_EQ(spawn.enable.enabled, 0u);
  EXPECT_EQ(spawn.has_encounter_zone, 1u);
  EXPECT_EQ(spawn.has_resolved_base, 1u);
  EXPECT_EQ(spawn.resolved_base.local_id, 0x862u);
  EXPECT_EQ(spawn.has_zone_min_level, 1u);
  EXPECT_EQ(spawn.zone_min_level, 7);
  EXPECT_EQ(spawn.level_rule_verified, 0u);
  EXPECT_EQ(spawn.resolved_level, 0u);
}

TEST(CApiSpawn, LeveledPlacedBaseResolvesToItsNpcAtThePlayerLevel) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  const radicle_record* ref = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x932), &ref), RADICLE_STATUS_OK);
  radicle_actor_spawn spawn{};
  ASSERT_EQ(radicle_placed_actor_spawn_decode(env.get(), ref, 1, 0, nullptr, 0, &spawn), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(spawn.base_kind, 2u);
  EXPECT_EQ(spawn.has_resolved_base, 1u);
  EXPECT_EQ(spawn.resolved_base.local_id, 0x872u);
  EXPECT_EQ(spawn.has_encounter_zone, 0u);
  EXPECT_EQ(spawn.has_zone_min_level, 0u);
}

TEST(CApiSpawn, ScriptSpawnPlanPicksAndEchoesTheModifier) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_spawn_plan* plan = nullptr;
  ASSERT_EQ(radicle_script_spawn_plan(env.get(), radicle_key(0x862), 1, 0, 1, 2, &plan), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(plan->base_kind, 1u);
  EXPECT_EQ(plan->reason, 0u);
  ASSERT_EQ(plan->entry_count, 1u);
  EXPECT_EQ(plan->entries[0].local_id, 0x862u);
  EXPECT_EQ(plan->has_level_modifier, 1);
  EXPECT_EQ(plan->level_modifier, 2);
  radicle_spawn_plan_free(plan);
}

TEST(CApiSpawn, NpcInventoryReportsCntoRowsWithCoedAndLeavesTheOutfitOut) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  const radicle_record* npc = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x873), &npc), RADICLE_STATUS_OK);
  radicle_npc_inventory* inventory = nullptr;
  ASSERT_EQ(radicle_npc_inventory_decode(env.get(), npc, &inventory), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(inventory->item_count, 3u);
  EXPECT_EQ(inventory->items[0].item.local_id, 0x910u);
  EXPECT_EQ(inventory->items[0].count, 2);
  EXPECT_EQ(inventory->items[0].has_extra, 1);
  EXPECT_EQ(inventory->items[0].has_owner, 1);
  EXPECT_EQ(inventory->items[0].owner.local_id, 0x872u);
  EXPECT_EQ(inventory->items[0].global_or_rank, 7u);
  EXPECT_FLOAT_EQ(inventory->items[0].condition, 0.5f);
  EXPECT_EQ(inventory->items[1].item.local_id, 0xB00u);
  EXPECT_EQ(inventory->items[1].has_extra, 0);
  EXPECT_EQ(inventory->items[2].count, -3);
  radicle_npc_inventory_free(inventory);

  radicle_npc_inventory* none = nullptr;
  const radicle_record* not_npc = nullptr;
  ASSERT_EQ(radicle_env_winner(env.get(), radicle_key(0x87F), &not_npc), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_npc_inventory_decode(env.get(), not_npc, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(none, nullptr);
  EXPECT_EQ(radicle_npc_inventory_decode(nullptr, npc, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_npc_inventory_free(nullptr);
}

TEST(CApiSpawn, LeveledPickCountReportsTheRowCountOfEveryEntryAndSkipsRowsAboveTheLevel) {
  const auto env = load_spawn_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_count_result* pick = nullptr;
  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0xB00), 1, 0, 0, 1, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(pick->entry_count, 1u);
  ASSERT_NE(pick->entry_counts, nullptr);
  EXPECT_EQ(pick->entries[0].local_id, 0x910u);
  EXPECT_EQ(pick->entry_counts[0], 4u);
  radicle_leveled_pick_count_result_free(pick);

  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0xB01), 1, 0, 0x04, 1, &pick), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(pick->entry_count, 2u);
  EXPECT_EQ(pick->entries[0].local_id, 0x910u);
  EXPECT_EQ(pick->entries[1].local_id, 0x872u);
  EXPECT_EQ(pick->entry_counts[0], 2u);
  EXPECT_EQ(pick->entry_counts[1], 6u);
  radicle_leveled_pick_count_result_free(pick);

  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0xB00), 1, 0, 0x02, 3, &pick), RADICLE_STATUS_OK);
  ASSERT_EQ(pick->entry_count, 3u);
  for (size_t i = 0; i < pick->entry_count; ++i) EXPECT_EQ(pick->entry_counts[i], 4u);
  radicle_leveled_pick_count_result_free(pick);

  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0x870), 1, 0, 0x02, 4, &pick), RADICLE_STATUS_OK);
  EXPECT_EQ(pick->entry_counts, nullptr);
  radicle_leveled_pick_count_result_free(pick);
}

namespace {

Rec epic_setting(std::uint32_t id, std::string_view name, Bytes value) {
  return Rec{"GMST", id, {{"EDID", zstr(name)}, {"DATA", std::move(value)}}};
}

struct EpicEnvShape {
  std::uint32_t epic_keyword{0xB12};
  std::uint8_t inner_flags{0x00};
  std::uint32_t outer_keyword{0xB10};
  std::uint32_t outer_chance{100};
};

EnvPtr load_epic_env(std::string_view omitted_setting = {}, const EpicEnvShape& shape = {}) {
  auto records = base_records();
  records.push_back(Rec{"ARMO", 0x910, {{"EDID", zstr("Armor")}, {"BOD2", words({0x8})}}});
  records.push_back(Rec{"ARMO", 0xB18, {{"EDID", zstr("HighArmor")}, {"BOD2", words({0x8})}}});
  records.push_back(Rec{"KYWD", 0xB10, {{"EDID", zstr("OuterFilter")}}});
  records.push_back(Rec{"KYWD", 0xB11, {{"EDID", zstr("InnerFilter")}}});
  records.push_back(Rec{"KYWD", 0xB12, {{"EDID", zstr("EpicFilter")}}});
  records.push_back(Rec{"GLOB", 0xB13, {{"EDID", zstr("EpicChance")}, {"FLTV", floats({100.0f})}}});
  auto outer = leveled("LVLI", 0xB14, 0x00, 0, {{1, 0xB15, 0}});
  outer.subs.push_back({"LLKC", words({shape.outer_keyword, shape.outer_chance})});
  records.push_back(std::move(outer));
  auto inner = leveled("LVLI", 0xB15, shape.inner_flags, 0, {{1, 0x910, 0}, {40, 0xB18, 0}});
  inner.subs.push_back({"LVSG", words({0xB13})});
  inner.subs.push_back({"LLKC", words({0xB11, 30})});
  records.push_back(std::move(inner));
  records.push_back(leveled("LVLI", 0xB19, 0x03, 0, {{1, 0x910, 0}, {1, 0xB18, 0}}));
  records.push_back(Rec{"DFOB", 0xB17, {{"EDID", zstr("EpicLootEpicKeyword")}, {"DATA", words({shape.epic_keyword})}}});
  const std::pair<std::string_view, Bytes> settings[] = {
      {"fEpicLootMinPCLevelMult", floats({1.0f})},   {"fEpicLootMinPCLevelBase", floats({2.0f})},
      {"fEpicLootMinZoneLevelBase", floats({0.0f})}, {"fEpicLootMinZoneLevelMult", floats({0.5f})},
      {"fEpicLootMaxPCLevelMult", floats({1.0f})},   {"fEpicLootMaxPCLevelBase", floats({2.0f})},
      {"fEpicLootMaxZoneLevelBase", floats({0.0f})}, {"fEpicLootMaxZoneLevelMult", floats({0.5f})},
      {"fEpicLootWeighting", floats({1.0f})},        {"iEpicLootEpicKeywordChance", words({100})}};
  std::uint32_t id = 0xB20;
  for (const auto& [name, value] : settings) {
    if (name != omitted_setting) records.push_back(epic_setting(id, name, value));
    ++id;
  }
  const auto bytes = build({}, 0x1, records);
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_api_epic_" + std::to_string(fo4::test::process_id()) + "_" +
                     std::string(omitted_setting) + "_" + std::to_string(shape.epic_keyword) + "_" +
                     std::to_string(shape.inner_flags) + "_" + std::to_string(shape.outer_keyword));
  std::filesystem::create_directories(root);
  const auto path = (root / "Base.esm").string();
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  out.close();
  const char* paths[] = {path.c_str()};
  radicle_env* env = nullptr;
  EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  return EnvPtr(env, radicle_env_destroy);
}

using InstancePtr =
    std::unique_ptr<radicle_leveled_instance_result, decltype(&radicle_leveled_instance_result_free)>;

InstancePtr pick_instances(const radicle_env* env, std::uint32_t list, std::uint32_t level, std::uint32_t player_level,
                           const radicle_leveled_global_value* globals = nullptr, size_t global_count = 0) {
  radicle_leveled_instance_result* raw = nullptr;
  EXPECT_EQ(radicle_leveled_pick_instances(env, radicle_key(list), level, player_level, 1, 0, 1, globals, global_count,
                                           &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return InstancePtr(raw, radicle_leveled_instance_result_free);
}

}  // namespace

TEST(CApiSpawn, LeveledInstancesCarryTheFilterKeywordsOfEveryListOnThePath) {
  const auto env = load_epic_env();
  ASSERT_NE(env, nullptr);
  const radicle_leveled_global_value no_epic[] = {{radicle_key(0xB13), 0.0f}};
  const auto pick = pick_instances(env.get(), 0xB14, 10, 50, no_epic, 1);
  ASSERT_NE(pick, nullptr);
  ASSERT_EQ(pick->entry_count, 1u);
  const auto& entry = pick->entries[0];
  EXPECT_EQ(entry.item.local_id, 0x910u);
  EXPECT_EQ(entry.count, 1u);
  EXPECT_EQ(entry.level, 10u);
  EXPECT_EQ(entry.epic, 0u);
  ASSERT_EQ(entry.keyword_count, 2u);
  EXPECT_EQ(entry.keywords[0].keyword.local_id, 0xB10u);
  EXPECT_EQ(entry.keywords[0].chance, 100u);
  EXPECT_EQ(entry.keywords[1].keyword.local_id, 0xB11u);
  EXPECT_EQ(entry.keywords[1].chance, 30u);
  EXPECT_EQ(pick->missing_setting, nullptr);
  EXPECT_EQ(pick->engine_default_used, 0u);
}

TEST(CApiSpawn, LeveledInstancesRaiseTheLevelOnAnEpicRollAndAddTheEpicKeyword) {
  const auto env = load_epic_env();
  ASSERT_NE(env, nullptr);
  const auto pick = pick_instances(env.get(), 0xB14, 10, 50);
  ASSERT_NE(pick, nullptr);
  ASSERT_EQ(pick->entry_count, 1u);
  const auto& entry = pick->entries[0];
  EXPECT_EQ(entry.item.local_id, 0xB18u);
  EXPECT_EQ(entry.level, 57u);
  EXPECT_EQ(entry.epic, 1u);
  ASSERT_EQ(entry.keyword_count, 3u);
  EXPECT_EQ(entry.keywords[2].keyword.local_id, 0xB12u);
  EXPECT_EQ(entry.keywords[2].chance, 100u);
  EXPECT_EQ(pick->missing_setting, nullptr);
}

TEST(CApiSpawn, LeveledInstancesKeepTheChanceOfAKeywordTheGameAddedBeforeTheEpicOne) {
  const std::pair<EpicEnvShape, std::vector<std::uint32_t>> cases[] = {
      {{0xB11, 0x00, 0xB10, 100}, {100, 100}},
      {{0xB11, 0x04, 0xB10, 100}, {100, 30}},
      {{0xB11, 0x06, 0xB10, 100}, {100, 100}},
      {{0xB11, 0x00, 0xB11, 60}, {60, 30}}};
  for (const auto& [shape, chances] : cases) {
    const auto env = load_epic_env({}, shape);
    ASSERT_NE(env, nullptr);
    const auto pick = pick_instances(env.get(), 0xB14, 10, 50);
    ASSERT_NE(pick, nullptr);
    ASSERT_GE(pick->entry_count, 1u);
    const auto& entry = pick->entries[0];
    EXPECT_EQ(entry.epic, 1u);
    ASSERT_EQ(entry.keyword_count, chances.size());
    for (size_t i = 0; i < chances.size(); ++i) {
      EXPECT_EQ(entry.keywords[i].chance, chances[i]) << "row " << i;
    }
  }
}

TEST(CApiSpawn, LeveledInstancesReportAMissingEpicSettingInsteadOfInventingIt) {
  const auto env = load_epic_env("fEpicLootWeighting");
  ASSERT_NE(env, nullptr);
  const auto pick = pick_instances(env.get(), 0xB15, 10, 50);
  ASSERT_NE(pick, nullptr);
  ASSERT_EQ(pick->entry_count, 1u);
  EXPECT_EQ(pick->entries[0].item.local_id, 0x910u);
  EXPECT_EQ(pick->entries[0].level, 10u);
  EXPECT_EQ(pick->entries[0].epic, 0u);
  ASSERT_NE(pick->missing_setting, nullptr);
  EXPECT_STREQ(pick->missing_setting, "fEpicLootWeighting");
}

TEST(CApiSpawn, LeveledInstancesKeepThePickOrderOfLeveledPickCountWithoutAnEpicRoll) {
  const auto env = load_epic_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_pick_count_result* counted = nullptr;
  ASSERT_EQ(radicle_leveled_pick_count(env.get(), radicle_key(0xB19), 1, 7, 0, 8, &counted), RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_leveled_instance_result* instances = nullptr;
  ASSERT_EQ(radicle_leveled_pick_instances(env.get(), radicle_key(0xB19), 1, 1, 7, 0, 8, nullptr, 0, &instances),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(instances->entry_count, counted->entry_count);
  for (size_t i = 0; i < counted->entry_count; ++i) {
    EXPECT_EQ(instances->entries[i].item.local_id, counted->entries[i].local_id) << i;
    EXPECT_EQ(instances->entries[i].keyword_count, 0u) << i;
  }
  EXPECT_EQ(instances->rolls, counted->rolls);
  radicle_leveled_instance_result_free(instances);
  radicle_leveled_pick_count_result_free(counted);
}

TEST(CApiSpawn, LeveledInstancesRefuseBadArgumentsAndClearTheOutput) {
  const auto env = load_epic_env();
  ASSERT_NE(env, nullptr);
  radicle_leveled_instance_result stale{};
  radicle_leveled_instance_result* pick = &stale;
  EXPECT_EQ(radicle_leveled_pick_instances(env.get(), radicle_key(0xB14), 1, 0, 0, 0, 1, nullptr, 0, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  pick = &stale;
  EXPECT_EQ(radicle_leveled_pick_instances(env.get(), radicle_key(0xB14), 1, 1, 0, 0, 1, nullptr, 1, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  pick = &stale;
  const radicle_leveled_global_value twice[] = {{radicle_key(0xB13), 0.0f}, {radicle_key(0xB13), 1.0f}};
  EXPECT_EQ(radicle_leveled_pick_instances(env.get(), radicle_key(0xB14), 1, 1, 0, 0, 1, twice, 2, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  pick = &stale;
  EXPECT_EQ(radicle_leveled_pick_instances(env.get(), radicle_form_key{"/", 0xB14}, 1, 1, 0, 0, 1, nullptr, 0, &pick),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(pick, nullptr);
  radicle_leveled_instance_result_free(nullptr);
}
}  // namespace part_test_c_api_spawn
