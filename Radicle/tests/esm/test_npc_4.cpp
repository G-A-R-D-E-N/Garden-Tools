#include "esm_test_helpers.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/forms/npc_gameplay.hpp"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace sec_test_npc_template_source {
namespace {
using fo4::FormKey;
using fo4::forms::GlobalValueReason;
using fo4::forms::NpcTemplateReason;
using fo4::forms::NpcTemplateSlot;
using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::Subs;
using npc_visual_fixture::acbs;
using npc_visual_fixture::build;
using npc_visual_fixture::floats;
using npc_visual_fixture::key;
using npc_visual_fixture::make_env;
using npc_visual_fixture::words;
using npc_visual_fixture::zstr;
constexpr std::uint16_t k_bit_ai_packages = 0x20;
constexpr std::uint16_t k_bit_inventory = 0x100;
constexpr std::uint16_t k_bit_keywords = 0x1000;
constexpr std::uint32_t k_compressed_flag = 0x00040000;
constexpr std::uint32_t k_child = 0xA00;
constexpr std::uint32_t k_parent = 0xA01;
constexpr std::uint32_t k_grandparent = 0xA02;
constexpr std::uint32_t k_other = 0xA03;
constexpr std::uint32_t k_plain = 0xA04;
constexpr std::uint32_t k_dangling = 0xA05;
constexpr std::uint32_t k_to_race = 0xA06;
constexpr std::uint32_t k_to_lvln = 0xA07;
constexpr std::uint32_t k_loop = 0xA08;
constexpr std::uint32_t k_to_corrupt = 0xA09;
constexpr std::uint32_t k_no_link = 0xA0A;
constexpr std::uint32_t k_race = 0xA10;
constexpr std::uint32_t k_lvln = 0xA11;
constexpr std::uint32_t k_corrupt = 0xA12;
constexpr std::uint32_t k_missing = 0xAFF;
constexpr std::uint16_t k_bit_traits = 0x1;
constexpr std::uint16_t k_bit_def_pack_list = 0x400;
constexpr std::uint32_t k_glob_constant_flag = 0x40;
constexpr std::uint32_t k_pk_a = 0xC10;
constexpr std::uint32_t k_pk_b = 0xC11;
constexpr std::uint32_t k_pk_c = 0xC12;
constexpr std::uint32_t k_flst = 0xC20;
constexpr std::uint32_t k_pk_own = 0xC30;
constexpr std::uint32_t k_pk_child = 0xC31;
constexpr std::uint32_t k_pk_ai_only = 0xC32;
constexpr std::uint32_t k_pk_ai_stuck = 0xC33;
constexpr std::uint32_t k_pk_def_stuck = 0xC34;
constexpr std::uint32_t k_pk_dplt_not_flst = 0xC35;
constexpr std::uint32_t k_pk_dplt_missing = 0xC36;
constexpr std::uint32_t k_pk_bare = 0xC37;
constexpr std::uint32_t k_pk_bad_pkid = 0xC38;
constexpr std::uint32_t k_v_a = 0xC50;
constexpr std::uint32_t k_v_b = 0xC51;
constexpr std::uint32_t k_v_parent = 0xC60;
constexpr std::uint32_t k_v_own = 0xC61;
constexpr std::uint32_t k_v_child = 0xC62;
constexpr std::uint32_t k_v_flagged_own = 0xC63;
constexpr std::uint32_t k_v_tpta_split = 0xC64;
constexpr std::uint32_t k_v_none = 0xC65;
constexpr std::uint32_t k_v_to_lvln = 0xC66;
constexpr std::uint32_t k_v_loop = 0xC67;
constexpr std::uint32_t k_v_to_race = 0xC68;
constexpr std::uint32_t k_v_to_missing = 0xC69;
constexpr std::uint32_t k_v_null_vtck = 0xC6A;
constexpr std::uint32_t k_glob_const = 0xC70;
constexpr std::uint32_t k_glob_plain = 0xC71;
constexpr std::uint32_t k_glob_no_value = 0xC72;
constexpr std::uint32_t k_glob_bad_value = 0xC73;
Bytes tpta_at(std::size_t slot, std::uint32_t target) {
  std::array<std::uint32_t, 13> links{};
  links[slot] = target;
  fo4::test::ByteWriter out;
  for (const auto link : links) out.u32(link);
  return out.bytes;
}
Rec npc_with(std::uint32_t id, std::uint16_t template_flags, Subs extra = {}) {
  Subs subs{{"EDID", zstr("Npc" + std::to_string(id))}, {"ACBS", acbs(0, template_flags)}};
  subs.insert(subs.end(), extra.begin(), extra.end());
  return Rec{"NPC_", id, std::move(subs)};
}
std::vector<Rec> records() {
  return {
      Rec{"RACE", k_race, {{"EDID", zstr("Race")}}}, Rec{"LVLN", k_lvln, {{"EDID", zstr("Leveled")}}},
      Rec{"NPC_", k_corrupt, {{"EDID", zstr("Corrupt")}}, k_compressed_flag}, npc_with(k_grandparent, 0),
      npc_with(k_parent, k_bit_keywords, {{"TPLT", words({k_grandparent})}}), npc_with(k_other, 0), npc_with(k_plain, 0, {{"TPLT", words({k_parent})}}),
      npc_with(k_child, k_bit_keywords, {{"TPLT", words({k_parent})}}), npc_with(k_dangling, k_bit_keywords, {{"TPLT", words({k_missing})}}),
      npc_with(k_to_race, k_bit_keywords, {{"TPLT", words({k_race})}}), npc_with(k_to_lvln, k_bit_keywords, {{"TPLT", words({k_lvln})}}),
      npc_with(k_loop, k_bit_keywords, {{"TPLT", words({k_loop})}}), npc_with(k_to_corrupt, k_bit_keywords, {{"TPLT", words({k_corrupt})}}),
      npc_with(k_no_link, k_bit_keywords),
      Rec{"FLST", k_flst, {{"EDID", zstr("Defaults")}, {"LNAM", words({k_pk_b})}, {"LNAM", words({0})}, {"LNAM", words({k_pk_c})}}},
      npc_with(k_pk_own, 0, {{"PKID", words({k_pk_a})}, {"PKID", words({k_pk_a})}, {"DPLT", words({k_flst})}}),
      npc_with(k_pk_child, k_bit_ai_packages | k_bit_def_pack_list, {{"TPLT", words({k_pk_own})}}),
      npc_with(k_pk_ai_only, k_bit_ai_packages, {{"TPLT", words({k_pk_own})}, {"DPLT", words({k_flst})}}),
      npc_with(k_pk_ai_stuck, k_bit_ai_packages, {{"TPLT", words({k_lvln})}}), npc_with(k_pk_def_stuck, k_bit_def_pack_list, {{"PKID", words({k_pk_a})}}),
      npc_with(k_pk_dplt_not_flst, 0, {{"PKID", words({k_pk_b})}, {"DPLT", words({k_race})}}),
      npc_with(k_pk_dplt_missing, 0, {{"PKID", words({k_pk_b})}, {"DPLT", words({k_missing})}}), npc_with(k_pk_bare, 0),
      npc_with(k_pk_bad_pkid, 0, {{"PKID", Bytes(3)}}), npc_with(k_v_parent, 0, {{"VTCK", words({k_v_b})}}),
      npc_with(k_v_own, 0, {{"VTCK", words({k_v_a})}, {"TPLT", words({k_v_parent})}}), npc_with(k_v_child, 0, {{"TPLT", words({k_v_parent})}}),
      npc_with(k_v_flagged_own, k_bit_traits, {{"VTCK", words({k_v_a})}, {"TPLT", words({k_v_parent})}}),
      npc_with(k_v_tpta_split, k_bit_traits, {{"TPLT", words({k_v_parent})}, {"TPTA", tpta_at(0, k_other)}}), npc_with(k_v_none, 0),
      npc_with(k_v_to_lvln, 0, {{"TPLT", words({k_lvln})}}), npc_with(k_v_loop, 0, {{"TPLT", words({k_v_loop})}}),
      npc_with(k_v_to_race, 0, {{"TPLT", words({k_race})}}), npc_with(k_v_to_missing, 0, {{"TPLT", words({k_missing})}}),
      npc_with(k_v_null_vtck, 0, {{"VTCK", words({0})}, {"TPLT", words({k_v_parent})}}),
      Rec{"GLOB", k_glob_const, {{"EDID", zstr("Const")}, {"FNAM", Bytes{std::byte{'f'}}}, {"FLTV", floats({0.1f})}}, k_glob_constant_flag},
      Rec{"GLOB", k_glob_plain, {{"EDID", zstr("Plain")}, {"FNAM", Bytes{std::byte{'f'}}}, {"FLTV", floats({-2.25f})}}},
      Rec{"GLOB", k_glob_no_value, {{"EDID", zstr("NoValue")}, {"FNAM", Bytes{std::byte{'f'}}}}, k_glob_constant_flag},
      Rec{"GLOB", k_glob_bad_value, {{"EDID", zstr("BadValue")}, {"FLTV", Bytes(3)}}, k_glob_constant_flag}, };
}
std::vector<FormKey> keys_of(std::initializer_list<std::uint32_t> locals) {
  std::vector<FormKey> keys;
  for (const auto local : locals) keys.push_back(key(local));
  return keys;
}
fo4::forms::NpcTemplateSource resolve(const fo4::env::Environment& env, std::uint32_t local, NpcTemplateSlot slot) {
  return fo4::forms::resolve_npc_template_source(env, *env.winner(key(local)), slot);
}
fo4::forms::NpcPackageList packages(const fo4::env::Environment& env, std::uint32_t local) {
  return fo4::forms::npc_package_list(env, *env.winner(key(local)));
}
fo4::forms::NpcVoiceType voice(const fo4::env::Environment& env, std::uint32_t local) {
  return fo4::forms::resolve_npc_voice_type(env, *env.winner(key(local)));
}
fo4::forms::GlobalValue glob(const fo4::env::Environment& env, std::uint32_t local, bool constant_only) {
  return fo4::forms::read_global_value(*env.winner(key(local)), constant_only);
}
fo4::env::Environment env_with(std::vector<Rec> extra = {}) {
  auto all = records();
  for (auto& rec : extra) all.push_back(std::move(rec));
  return make_env({{"Base.esm", build({}, 0x1, all)}});
}
class NpcTemplateSourceCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_npc_template_source_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
TEST(NpcTemplateSource, ClearFlagMeansTheNpcOwnsTheSlotEvenWithATemplateLink) {
  const auto env = env_with();
  const auto result = resolve(env, k_plain, NpcTemplateSlot::keywords);
  EXPECT_EQ(result.reason, NpcTemplateReason::own);
  EXPECT_EQ(result.source, key(k_plain));
  EXPECT_EQ(result.hops, 0u);
  EXPECT_FALSE(result.blocker.has_value());
}
TEST(NpcTemplateSource, SetFlagFollowsTpltAndStopsAtTheFirstTemplateThatOwnsTheSlot) {
  const auto env = env_with();
  const auto result = resolve(env, k_child, NpcTemplateSlot::keywords);
  EXPECT_EQ(result.reason, NpcTemplateReason::template_npc);
  EXPECT_EQ(result.source, key(k_grandparent));
  EXPECT_EQ(result.hops, 2u);
  const auto other_slot = resolve(env, k_child, NpcTemplateSlot::traits);
  EXPECT_EQ(other_slot.reason, NpcTemplateReason::own);
  EXPECT_EQ(other_slot.source, key(k_child));
}
TEST(NpcTemplateSource, EachSlotReadsItsOwnFlagBitAndItsOwnTptaLink) {
  const auto env = env_with({npc_with(0xA20, k_bit_ai_packages | k_bit_inventory, {{"TPLT", words({k_other})}, {"TPTA", tpta_at(5, k_parent)}})});
  const auto packages = resolve(env, 0xA20, NpcTemplateSlot::ai_packages);
  EXPECT_EQ(packages.reason, NpcTemplateReason::template_npc);
  EXPECT_EQ(packages.source, key(k_parent));
  EXPECT_EQ(packages.hops, 1u);
  const auto inventory = resolve(env, 0xA20, NpcTemplateSlot::inventory);
  EXPECT_EQ(inventory.source, key(k_other));
  const auto def_pack = resolve(env, 0xA20, NpcTemplateSlot::def_pack_list);
  EXPECT_EQ(def_pack.reason, NpcTemplateReason::own);
}
TEST(NpcTemplateSource, ZeroTptaEntryFallsBackToTplt) {
  const auto env = env_with({npc_with(0xA21, k_bit_ai_packages, {{"TPLT", words({k_other})}, {"TPTA", tpta_at(4, k_parent)}})});
  const auto result = resolve(env, 0xA21, NpcTemplateSlot::ai_packages);
  EXPECT_EQ(result.source, key(k_other));
}
TEST(NpcTemplateSource, BrokenChainsKeepTheLastNpcAndNameTheReason) {
  const auto env = env_with();
  const auto no_link = resolve(env, k_no_link, NpcTemplateSlot::keywords);
  EXPECT_EQ(no_link.reason, NpcTemplateReason::no_link);
  EXPECT_EQ(no_link.source, key(k_no_link));
  EXPECT_FALSE(no_link.blocker.has_value());
  const auto dangling = resolve(env, k_dangling, NpcTemplateSlot::keywords);
  EXPECT_EQ(dangling.reason, NpcTemplateReason::not_found);
  EXPECT_EQ(dangling.source, key(k_dangling));
  EXPECT_EQ(dangling.blocker, key(k_missing));
  const auto race = resolve(env, k_to_race, NpcTemplateSlot::keywords);
  EXPECT_EQ(race.reason, NpcTemplateReason::not_npc);
  EXPECT_EQ(race.blocker, key(k_race));
  const auto leveled = resolve(env, k_to_lvln, NpcTemplateSlot::keywords);
  EXPECT_EQ(leveled.reason, NpcTemplateReason::leveled_list);
  EXPECT_EQ(leveled.source, key(k_to_lvln));
  EXPECT_EQ(leveled.blocker, key(k_lvln));
  const auto corrupt = resolve(env, k_to_corrupt, NpcTemplateSlot::keywords);
  EXPECT_EQ(corrupt.reason, NpcTemplateReason::undecodable);
  EXPECT_EQ(corrupt.blocker, key(k_corrupt));
}
TEST(NpcTemplateSource, ACycleStopsAfterEightHops) {
  const auto env = env_with();
  const auto result = resolve(env, k_loop, NpcTemplateSlot::keywords);
  EXPECT_EQ(result.reason, NpcTemplateReason::too_deep);
  EXPECT_EQ(result.hops, 8u);
  EXPECT_EQ(result.source, key(k_loop));
  EXPECT_EQ(result.blocker, key(k_loop));
}
TEST(NpcTemplateSource, ANonNpcRecordIsRejected) {
  const auto env = env_with();
  EXPECT_THROW(resolve(env, k_race, NpcTemplateSlot::keywords), fo4::forms::GameplayError);
}
TEST(NpcTemplateSource, EveryOfTheThirteenSlotsPairsItsFlagBitWithItsTptaLink) {
  constexpr std::uint32_t k_target_base = 0xB00;
  constexpr std::uint32_t k_host_base = 0xB20;
  std::vector<Rec> extra;
  for (std::uint32_t slot = 0; slot < 13; ++slot) {
    extra.push_back(npc_with(k_target_base + slot, 0));
    extra.push_back(npc_with(k_host_base + slot, static_cast<std::uint16_t>(1u << slot), {{"TPTA", tpta_at(slot, k_target_base + slot)}}));
  }
  const auto env = env_with(std::move(extra));
  for (std::uint32_t host = 0; host < 13; ++host) {
    for (std::uint32_t slot = 0; slot < 13; ++slot) {
      const auto result = resolve(env, k_host_base + host, static_cast<NpcTemplateSlot>(slot));
      if (slot == host) {
        EXPECT_EQ(result.reason, NpcTemplateReason::template_npc) << "slot " << slot;
        EXPECT_EQ(result.source, key(k_target_base + slot)) << "slot " << slot;
        EXPECT_EQ(result.hops, 1u) << "slot " << slot;
      } else {
        EXPECT_EQ(result.reason, NpcTemplateReason::own) << "host " << host << " slot " << slot;
        EXPECT_EQ(result.source, key(k_host_base + host)) << "host " << host << " slot " << slot;
      }
    }
  }
}
TEST_F(NpcTemplateSourceCApi, LegendarySubstitutionReplacesOnlyTheSlotsTheOriginalNpcTemplates) {
  radicle_npc_template_source out{};
  const radicle_form_key legendary{"Base.esm", k_parent};
  ASSERT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), RADICLE_NPC_TEMPLATE_KEYWORDS, legendary, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.source.local_id, k_grandparent);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC);
  EXPECT_EQ(out.hops, 2u);
  ASSERT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), RADICLE_NPC_TEMPLATE_STATS, legendary, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.source.local_id, k_child);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_OWN);
  EXPECT_EQ(out.hops, 0u);
  const radicle_form_key plain_legendary{"Base.esm", k_other};
  ASSERT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_to_lvln), RADICLE_NPC_TEMPLATE_KEYWORDS, plain_legendary, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.source.local_id, k_other);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC);
  EXPECT_EQ(out.hops, 1u);
  EXPECT_EQ(out.has_blocker, 0);
}
TEST_F(NpcTemplateSourceCApi, LegendaryThatIsNotAnNpcIsReportedAsTheBlocker) {
  radicle_npc_template_source out{};
  const radicle_form_key list{"Base.esm", k_lvln};
  ASSERT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), RADICLE_NPC_TEMPLATE_KEYWORDS, list, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_LEVELED_LIST);
  EXPECT_EQ(out.source.local_id, k_child);
  EXPECT_EQ(out.has_blocker, 1);
  EXPECT_EQ(out.blocker.local_id, k_lvln);
  const radicle_form_key missing{"Base.esm", k_missing};
  ASSERT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), RADICLE_NPC_TEMPLATE_KEYWORDS, missing, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_NOT_FOUND);
  EXPECT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), 13, list, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), 0, radicle_form_key{nullptr, 0}, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_legendary_template_source_resolve(env_.get(), winner(k_child), 0, radicle_form_key{"/", k_parent}, &out), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcTemplateSourceCApi, ReportsSourceHopsAndBlocker) {
  radicle_npc_template_source out{};
  ASSERT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_child), RADICLE_NPC_TEMPLATE_KEYWORDS, &out), RADICLE_STATUS_OK);
  EXPECT_STREQ(out.source.plugin, "Base.esm");
  EXPECT_EQ(out.source.local_id, k_grandparent);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC);
  EXPECT_EQ(out.hops, 2u);
  EXPECT_EQ(out.has_blocker, 0);
  ASSERT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_to_lvln), RADICLE_NPC_TEMPLATE_KEYWORDS, &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.reason, RADICLE_NPC_TEMPLATE_REASON_LEVELED_LIST);
  EXPECT_EQ(out.has_blocker, 1);
  EXPECT_EQ(out.blocker.local_id, k_lvln);
}
TEST_F(NpcTemplateSourceCApi, RejectedCallsLeaveAClearedOutput) {
  radicle_npc_template_source out{};
  out.hops = 99;
  out.has_blocker = 1;
  EXPECT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_child), 13, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out.hops, 0u);
  EXPECT_EQ(out.has_blocker, 0);
  EXPECT_EQ(out.source.plugin, nullptr);
}
TEST_F(NpcTemplateSourceCApi, RejectsBadArgumentsAndNonNpcRecords) {
  radicle_npc_template_source out{};
  EXPECT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_child), 13, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_race), 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_template_source_resolve(nullptr, winner(k_child), 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_template_source_resolve(env_.get(), nullptr, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_template_source_resolve(env_.get(), winner(k_child), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST(NpcPackageList, OwnPkidThenFlstMembersInStoredOrderWithoutDedupeAndNullLinksDropped) {
  const auto env = env_with();
  const auto result = packages(env, k_pk_own);
  EXPECT_EQ(result.source.reason, NpcTemplateReason::own);
  EXPECT_EQ(result.keys, keys_of({k_pk_a, k_pk_a, k_pk_b, k_pk_c}));
}
TEST(NpcPackageList, BothTemplateFlagsTakeTheListFromTheTemplateNpc) {
  const auto env = env_with();
  const auto result = packages(env, k_pk_child);
  EXPECT_EQ(result.source.reason, NpcTemplateReason::template_npc);
  EXPECT_EQ(result.source.source, key(k_pk_own));
  EXPECT_EQ(result.keys, keys_of({k_pk_a, k_pk_a, k_pk_b, k_pk_c}));
}
TEST(NpcPackageList, EachSlotIsResolvedAloneSoTheAiFlagAloneKeepsTheOwnDefPackListOfTheNpc) {
  const auto env = env_with();
  EXPECT_EQ(packages(env, k_pk_ai_only).keys, keys_of({k_pk_a, k_pk_a, k_pk_b, k_pk_c}));
  const auto bare = packages(env, k_pk_bare);
  EXPECT_EQ(bare.source.reason, NpcTemplateReason::own);
  EXPECT_TRUE(bare.keys.empty());
}
TEST(NpcPackageList, EitherSlotStoppingMakesTheWholeListUndecidedAndNamesTheBlocker) {
  const auto env = env_with();
  const auto ai = packages(env, k_pk_ai_stuck);
  EXPECT_EQ(ai.source.reason, NpcTemplateReason::leveled_list);
  EXPECT_EQ(ai.source.blocker, key(k_lvln));
  EXPECT_TRUE(ai.keys.empty());
  const auto def = packages(env, k_pk_def_stuck);
  EXPECT_EQ(def.source.reason, NpcTemplateReason::no_link);
  EXPECT_TRUE(def.keys.empty());
}
TEST(NpcPackageList, ADefaultListThatIsMissingOrNotAnFlstContributesNothingAndStaysDecided) {
  const auto env = env_with();
  EXPECT_EQ(packages(env, k_pk_dplt_not_flst).source.reason, NpcTemplateReason::own);
  EXPECT_EQ(packages(env, k_pk_dplt_not_flst).keys, keys_of({k_pk_b}));
  EXPECT_EQ(packages(env, k_pk_dplt_missing).keys, keys_of({k_pk_b}));
}
TEST(NpcPackageList, AMalformedPkidIsAParseFailureNotAShortList) {
  const auto env = env_with();
  EXPECT_THROW(packages(env, k_pk_bad_pkid), fo4::forms::GameplayError);
}
TEST(NpcVoiceType, OwnVtckWinsEvenWhenTheTraitsFlagWouldSendTheNpcToItsTemplate) {
  const auto env = env_with();
  const auto result = voice(env, k_v_flagged_own);
  EXPECT_EQ(result.voice, key(k_v_a));
  EXPECT_EQ(result.origin.reason, NpcTemplateReason::own);
  EXPECT_EQ(resolve(env, k_v_flagged_own, NpcTemplateSlot::traits).source, key(k_v_parent));
}
TEST(NpcVoiceType, TpltIsFollowedWithoutTemplateFlagsAndTheFirstVtckOnTheChainWins) {
  const auto env = env_with();
  const auto result = voice(env, k_v_child);
  EXPECT_EQ(result.voice, key(k_v_b));
  EXPECT_EQ(result.origin.reason, NpcTemplateReason::template_npc);
  EXPECT_EQ(result.origin.source, key(k_v_parent));
  EXPECT_EQ(result.origin.hops, 1u);
  EXPECT_EQ(voice(env, k_v_own).voice, key(k_v_a));
  EXPECT_EQ(voice(env, k_v_null_vtck).voice, key(k_v_b));
}
TEST(NpcVoiceType, TpltNotTptaDrivesTheWalkEvenWithTheTraitsFlagSet) {
  const auto env = env_with();
  EXPECT_EQ(voice(env, k_v_tpta_split).voice, key(k_v_b));
  EXPECT_EQ(resolve(env, k_v_tpta_split, NpcTemplateSlot::traits).source, key(k_other));
}
TEST(NpcVoiceType, ABrokenOrAbsentChainLeavesNoVoiceAndNamesWhyAndWhere) {
  const auto env = env_with();
  EXPECT_EQ(voice(env, k_v_none).origin.reason, NpcTemplateReason::no_link);
  const auto lvln = voice(env, k_v_to_lvln);
  EXPECT_FALSE(lvln.voice.has_value());
  EXPECT_EQ(lvln.origin.reason, NpcTemplateReason::leveled_list);
  EXPECT_EQ(lvln.origin.blocker, key(k_lvln));
  EXPECT_EQ(voice(env, k_v_to_race).origin.reason, NpcTemplateReason::not_npc);
  EXPECT_EQ(voice(env, k_v_to_missing).origin.reason, NpcTemplateReason::not_found);
}
TEST(NpcVoiceType, ACycleEndsAtTheHopLimitWithoutAVoice) {
  const auto env = env_with();
  const auto result = voice(env, k_v_loop);
  EXPECT_FALSE(result.voice.has_value());
  EXPECT_EQ(result.origin.reason, NpcTemplateReason::too_deep);
  EXPECT_EQ(result.origin.hops, 8u);
}
TEST(NpcVoiceType, AVoiceEightHopsAwayIsFoundAndNineHopsAwayIsNot) {
  std::vector<Rec> extra;
  for (std::uint32_t i = 0; i <= 9; ++i) {
    Subs near_subs{{"TPLT", words({0xD01 + i})}};
    Subs far_subs{{"TPLT", words({0xD21 + i})}};
    if (i == 8) near_subs.push_back({"VTCK", words({k_v_a})});
    if (i == 9) far_subs.push_back({"VTCK", words({k_v_a})});
    extra.push_back(npc_with(0xD00 + i, 0, near_subs));
    extra.push_back(npc_with(0xD20 + i, 0, far_subs));
  }
  const auto env = env_with(std::move(extra));
  const auto near_result = voice(env, 0xD00);
  EXPECT_EQ(near_result.voice, key(k_v_a));
  EXPECT_EQ(near_result.origin.hops, 8u);
  const auto far_result = voice(env, 0xD20);
  EXPECT_FALSE(far_result.voice.has_value());
  EXPECT_EQ(far_result.origin.reason, NpcTemplateReason::too_deep);
  EXPECT_EQ(far_result.origin.source, key(0xD28));
}
TEST(GlobalValue, ConstantOnlyRequiresTheConstantRecordFlagAndOtherwiseTheFlagIsIgnored) {
  const auto env = env_with();
  EXPECT_EQ(glob(env, k_glob_const, true).reason, GlobalValueReason::ok);
  EXPECT_EQ(glob(env, k_glob_const, true).value, static_cast<double>(0.1f));
  EXPECT_EQ(glob(env, k_glob_plain, true).reason, GlobalValueReason::not_constant);
  EXPECT_EQ(glob(env, k_glob_plain, false).reason, GlobalValueReason::ok);
  EXPECT_EQ(glob(env, k_glob_plain, false).value, -2.25);
}
TEST(GlobalValue, MissingFltvIsNoValueNotAnErrorAndAWrongSizedFltvIsAParseFailure) {
  const auto env = env_with();
  EXPECT_EQ(glob(env, k_glob_no_value, true).reason, GlobalValueReason::no_value);
  EXPECT_THROW(glob(env, k_glob_bad_value, true), fo4::forms::GameplayError);
  EXPECT_EQ(glob(env, k_race, false).reason, GlobalValueReason::not_glob);
}
TEST_F(NpcTemplateSourceCApi, PackageListReturnsKeysOrAnUndecidedReasonAndFreesWithFreeFormKeys) {
  radicle_form_key* keys = nullptr;
  size_t count = 0;
  radicle_npc_template_source reason{};
  ASSERT_EQ(radicle_npc_package_list(env_.get(), winner(k_pk_child), &keys, &count, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason.reason, RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC);
  ASSERT_EQ(count, 4u);
  EXPECT_EQ(keys[0].local_id, k_pk_a);
  EXPECT_EQ(keys[3].local_id, k_pk_c);
  EXPECT_STREQ(keys[2].plugin, "Base.esm");
  radicle_free_form_keys(keys);
  ASSERT_EQ(radicle_npc_package_list(env_.get(), winner(k_pk_ai_stuck), &keys, &count, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason.reason, RADICLE_NPC_TEMPLATE_REASON_LEVELED_LIST);
  EXPECT_EQ(reason.has_blocker, 1);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  ASSERT_EQ(radicle_npc_package_list(env_.get(), winner(k_pk_bare), &keys, &count, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason.reason, RADICLE_NPC_TEMPLATE_REASON_OWN);
  EXPECT_EQ(keys, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_npc_package_list(env_.get(), winner(k_race), &keys, &count, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_package_list(env_.get(), winner(k_pk_bad_pkid), &keys, &count, &reason), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_npc_package_list(env_.get(), winner(k_pk_own), nullptr, &count, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcTemplateSourceCApi, GlobValueReportsReasonAndSetsTheValueOnlyWhenOk) {
  double value = 7.0;
  radicle_glob_reason reason = RADICLE_GLOB_REASON_OK;
  ASSERT_EQ(radicle_glob_value(env_.get(), winner(k_glob_const), 1, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_REASON_OK);
  EXPECT_EQ(value, static_cast<double>(0.1f));
  ASSERT_EQ(radicle_glob_value(env_.get(), winner(k_glob_plain), 1, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_REASON_NOT_CONSTANT);
  EXPECT_EQ(value, 0.0);
  ASSERT_EQ(radicle_glob_value(env_.get(), winner(k_glob_plain), 0, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(value, -2.25);
  ASSERT_EQ(radicle_glob_value(env_.get(), winner(k_race), 0, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_REASON_NOT_GLOB);
  ASSERT_EQ(radicle_glob_value(env_.get(), winner(k_glob_no_value), 0, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_REASON_NO_VALUE);
  EXPECT_EQ(radicle_glob_value(env_.get(), winner(k_glob_bad_value), 0, &value, &reason), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_glob_value(env_.get(), nullptr, 0, &value, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_glob_value(env_.get(), winner(k_glob_const), 0, nullptr, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(NpcTemplateSourceCApi, VoiceTypeReturnsTheKeyAndTheOriginOrAZeroedKeyWithTheReason) {
  radicle_form_key voice_key{};
  radicle_npc_template_source reason{};
  ASSERT_EQ(radicle_npc_voice_type(env_.get(), winner(k_v_child), &voice_key, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(voice_key.local_id, k_v_b);
  EXPECT_STREQ(voice_key.plugin, "Base.esm");
  EXPECT_EQ(reason.reason, RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC);
  EXPECT_EQ(reason.source.local_id, k_v_parent);
  ASSERT_EQ(radicle_npc_voice_type(env_.get(), winner(k_v_to_lvln), &voice_key, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(voice_key.plugin, nullptr);
  EXPECT_EQ(reason.reason, RADICLE_NPC_TEMPLATE_REASON_LEVELED_LIST);
  EXPECT_EQ(radicle_npc_voice_type(env_.get(), winner(k_race), &voice_key, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_voice_type(env_.get(), winner(k_v_child), nullptr, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace sec_test_npc_template_source

namespace sec_test_npc_furn_attach_slots {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  for (const auto& [subrecord, data] : subrecords) { fo4::test::write_subrecord(out, subrecord, data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 1, 0x911, 1.0f, 0);
  add_record(out, "KYWD", 0xA30, {});
  add_record(out, "KYWD", 0xA31, {});
  add_record(out, "SNDR", 0xA40, {});
  add_record(out, "SNDR", 0xA41, {});
  add_record(out, "NPC_", 0x800, {{"KWDA", u32_words({0x00000A30u})}, {"DATA", Bytes(4)}});
  add_record(out, "NPC_", 0x801, {{"APPR", u32_words({0x02000A30u, 0x02000A31u})}});
  add_record(out, "NPC_", 0x802, {{"CS2K", u32_bytes(0x00000A30)}, {"CS2D", u32_bytes(0x00000A40)}, {"CS2K", u32_bytes(0x00000A31)},
              {"CS2D", u32_bytes(0x00000A41)}, {"CS2F", Bytes{std::byte{0}}}});
  add_record(out, "NPC_", 0x803, {{"CS2H", u32_bytes(2)}, {"CS2D", u32_bytes(0x00000A40)}, {"CS2K", u32_bytes(0x00000A30)}, {"CS2D", u32_bytes(0x00000A41)},
              {"CS2E", Bytes{}}, {"CS2F", Bytes{std::byte{0}}}, {"CSCR", u32_bytes(0)}});
  add_record(out, "NPC_", 0x804, {{"NAM8", Bytes(4)}, {"CSCR", u32_bytes(0)}});
  add_record(out, "NPC_", 0x805, {{"CS2H", u32_bytes(1)}, {"CS2K", u32_bytes(0x00000A30)}, {"CS2E", Bytes{}}});
  add_record(out, "FURN", 0x900, {{"XMRK", Bytes(7)}});
  add_record(out, "FURN", 0x901, {{"COCT", u32_bytes(1)}, {"CNTO", u32_words({0x02000A30u, 1u})}});
  return out;
}
fo4::schema::FormLinkListDescriptor list_row(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value();
}
fo4::schema::FormLinkFieldDescriptor formlink_row(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value();
}
fo4::schema::ScalarFieldDescriptor scalar_row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value();
}
std::string signature_list(const fo4::Plugin& plugin, std::string_view key) {
  std::string out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (std::size_t index = 0; index < record->subrecords.size(); ++index) {
    if (index != 0) out += ',';
    out += record->subrecords[index].signature.to_string();
  }
  return out;
}
Bytes payloads_of(const fo4::Plugin& plugin, std::string_view key, std::string_view signature, std::size_t index = 0) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  const auto wanted = fo4::Signature::from_string(signature);
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature != wanted) continue;
    if (seen == index) return sub.data;
    ++seen;
  }
  ADD_FAILURE() << key << ' ' << signature << ' ' << index;
  return {};
}
}  // namespace
TEST(NpcFurnAttachSlots, RowsDeclareAttachParentSlotsAndActorSounds) {
  for (const auto& entry : {std::pair<std::string_view, std::string_view>{"NPC_", "NPC_\\AttachParentSlots"}, {"FURN", "FURN\\AttachParentSlots"}}) {
    const auto appr = list_row(entry.first, entry.second);
    EXPECT_EQ(appr.storage, fo4::schema::FormLinkListStorage::packed_array) << entry.second;
    EXPECT_EQ(appr.subrecord, fo4::Signature::from_string("APPR")) << entry.second;
    EXPECT_FALSE(appr.nullable) << entry.second;
    EXPECT_TRUE(appr.can_insert) << entry.second;
    EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(appr, fo4::Signature::from_string("KYWD"))) << entry.second;
    EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(appr, fo4::Signature::from_string("SNDR"))) << entry.second;
  }
  const auto keyword = formlink_row("NPC_\\ActorSoundKeyword");
  EXPECT_EQ(keyword.subrecord, fo4::Signature::from_string("CS2K"));
  EXPECT_EQ(keyword.offset, 0u);
  EXPECT_FALSE(keyword.nullable);
  EXPECT_TRUE(keyword.address.repeated);
  EXPECT_EQ(keyword.payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(keyword, fo4::Signature::from_string("KYWD")));
  const auto sound = formlink_row("NPC_\\ActorSoundSound");
  EXPECT_EQ(sound.subrecord, fo4::Signature::from_string("CS2D"));
  EXPECT_FALSE(sound.nullable);
  EXPECT_TRUE(sound.address.repeated);
  EXPECT_EQ(sound.payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(sound, fo4::Signature::from_string("SNDR")));
  const auto finalize = scalar_row("NPC_\\ActorSoundsFinalize");
  EXPECT_EQ(finalize.scalar.subrecord, fo4::Signature::from_string("CS2F"));
  EXPECT_EQ(finalize.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_FALSE(finalize.scalar.embedded);
  EXPECT_TRUE(finalize.scalar.address.repeated);
}
TEST(NpcFurnAttachSlots, EmptyAttachParentSlotsAnchorsAfterItsPredecessor) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  const auto npc = fo4::FormKey::parse("000800:Patch.esp");
  const auto furn = fo4::FormKey::parse("000900:Patch.esp");
  const auto keyword = fo4::FormKey::parse("000A30:Patch.esp");
  const auto keyword2 = fo4::FormKey::parse("000A31:Patch.esp");
  const auto npc_appr = list_row("NPC_", "NPC_\\AttachParentSlots");
  const auto furn_appr = list_row("FURN", "FURN\\AttachParentSlots");
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, npc, npc_appr), 0u);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, furn, furn_appr), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc, npc_appr, 0, keyword), updated);
  EXPECT_EQ(signature_list(plugin, "000800:Patch.esp"), "EDID,KWDA,APPR,DATA");
  EXPECT_EQ(payloads_of(plugin, "000800:Patch.esp", "APPR"), u32_bytes(0x02000A30u));
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, furn, furn_appr, 0, keyword2), updated);
  EXPECT_EQ(signature_list(plugin, "000900:Patch.esp"), "EDID,XMRK,APPR");
  const auto furn_items = fo4::FormKey::parse("000901:Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, furn_items, furn_appr, 0, keyword2), updated);
  EXPECT_EQ(signature_list(plugin, "000901:Patch.esp"), "EDID,COCT,CNTO,APPR");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc, npc_appr, 1, keyword2), updated);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, npc, npc_appr), 2u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc, npc_appr, 3, keyword2), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc, npc_appr, 0, fo4::FormKey::parse("000A40:Patch.esp")),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads_of(reread, "000800:Patch.esp", "APPR"), u32_words({0x02000A30u, 0x02000A31u}));
  EXPECT_EQ(payloads_of(reread, "000900:Patch.esp", "APPR"), u32_bytes(0x02000A31u));
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, npc, npc_appr), 2u);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, npc, npc_appr, 0), updated);
  EXPECT_EQ(payloads_of(plugin, "000800:Patch.esp", "APPR"), u32_bytes(0x02000A31u));
}
TEST(NpcFurnAttachSlots, ExistingAttachParentSlotsIsReadAndRetargeted) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000801:Patch.esp");
  const auto appr = list_row("NPC_", "NPC_\\AttachParentSlots");
  const auto values = fo4::schema::record_formlink_list_values(plugin, npc, appr);
  ASSERT_TRUE(values.has_value());
  ASSERT_EQ(values->size(), 2u);
  EXPECT_EQ((*values)[0], fo4::FormKey::parse("000A30:Patch.esp"));
  EXPECT_EQ((*values)[1], fo4::FormKey::parse("000A31:Patch.esp"));
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, npc, appr, 1, fo4::FormKey::parse( "000A30:Patch.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto after = fo4::schema::record_formlink_list_values(reread, npc, appr);
  ASSERT_TRUE(after.has_value());
  ASSERT_EQ(after->size(), 2u);
  EXPECT_EQ((*after)[1], fo4::FormKey::parse("000A30:Patch.esp"));
  EXPECT_EQ((*after)[0], fo4::FormKey::parse("000A30:Patch.esp"));
}
TEST(NpcFurnAttachSlots, ActorSoundPairsAreReadAndRetargetedIndependently) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000802:Patch.esp");
  const auto keyword = formlink_row("NPC_\\ActorSoundKeyword");
  const auto sound = formlink_row("NPC_\\ActorSoundSound");
  const auto target = fo4::FormKey::parse("000A40:Patch.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc, keyword, 1, fo4::FormKey::parse( "000A31:Patch.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc, sound, 0, target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc, sound, 2, target), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc, sound, 1, fo4::FormKey::parse( "000A30:Patch.esp")), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc, scalar_row("NPC_\\ActorSoundsFinalize"), 0, "1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(reread, "000802:Patch.esp"), "EDID,CS2K,CS2D,CS2K,CS2D,CS2F");
  EXPECT_EQ(payloads_of(reread, "000802:Patch.esp", "CS2K", 0), u32_bytes(0x00000A30u));
  EXPECT_EQ(payloads_of(reread, "000802:Patch.esp", "CS2K", 1), u32_bytes(0x02000A31u));
  EXPECT_EQ(payloads_of(reread, "000802:Patch.esp", "CS2D", 0), u32_bytes(0x02000A40u));
  EXPECT_EQ(payloads_of(reread, "000802:Patch.esp", "CS2D", 1), u32_bytes(0x00000A41u));
  EXPECT_EQ(payloads_of(reread, "000802:Patch.esp", "CS2F"), Bytes{std::byte{1}});
}
namespace {
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
fo4::schema::SubrecordGroupDescriptor sounds_group() {
  const auto group = fo4::schema::subrecord_group_descriptor(k_npc, "NPC_\\ActorSounds");
  EXPECT_TRUE(group.has_value());
  return group.value();
}
std::uint32_t stored_sound_count(const fo4::Plugin& plugin, std::string_view key) {
  const auto bytes = payloads_of(plugin, key, "CS2H");
  return bytes.size() == 4 ? static_cast<std::uint32_t>(bytes[0]) | static_cast<std::uint32_t>(bytes[1]) << 8 |
                                static_cast<std::uint32_t>(bytes[2]) << 16 | static_cast<std::uint32_t>(bytes[3]) << 24 : 0xFFFFFFFFu;
}
}  // namespace
TEST(NpcFurnAttachSlots, ActorSoundGroupDeclaresAnOptionalKeywordBeforeTheRequiredSound) {
  const auto group = sounds_group();
  EXPECT_EQ(group.record, k_npc);
  EXPECT_EQ(group.count_subrecord, fo4::Signature::from_string("CS2H"));
  ASSERT_EQ(group.members.size(), 2u);
  EXPECT_EQ(group.members[0].subrecord, fo4::Signature::from_string("CS2K"));
  EXPECT_FALSE(group.members[0].required);
  EXPECT_TRUE(group.members[0].leading);
  EXPECT_EQ(group.members[0].payload_size, 4u);
  EXPECT_EQ(group.members[1].subrecord, fo4::Signature::from_string("CS2D"));
  EXPECT_TRUE(group.members[1].required);
  EXPECT_FALSE(group.members[1].leading);
  EXPECT_EQ(group.members[1].payload_size, 4u);
  EXPECT_EQ(fo4::schema::subrecord_group_for_member(k_npc, fo4::Signature::from_string("CS2K"))->path, "NPC_\\ActorSounds");
  EXPECT_TRUE(fo4::schema::is_subrecord_group_count_subrecord(k_npc, fo4::Signature::from_string("CS2H")));
  EXPECT_FALSE(fo4::schema::is_subrecord_group_count_subrecord(k_npc, fo4::Signature::from_string("CS2F")));
}
TEST(NpcFurnAttachSlots, ActorSoundRunsStartAtTheKeywordThatPrecedesTheirSound) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000803:Patch.esp");
  const auto spans = fo4::subrecord_group_spans(plugin, npc, sounds_group()).value();
  ASSERT_EQ(spans.size(), 2u);
  EXPECT_EQ(spans[0].first, 2u);
  EXPECT_EQ(spans[0].end, 3u);
  EXPECT_EQ(spans[1].first, 3u);
  EXPECT_EQ(spans[1].end, 5u);
  EXPECT_EQ(fo4::record_field_count(plugin, npc, formlink_row("NPC_\\ActorSoundKeyword")), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, npc, formlink_row("NPC_\\ActorSoundSound")), 2u);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc, scalar_row("NPC_\\ActorSoundTotal"), "5"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(NpcFurnAttachSlots, RemovingAnActorSoundTakesItsKeywordAndKeepsTheCountInSync) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000803:Patch.esp");
  const auto updated = fo4::SubrecordGroupMutationStatus::updated;
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, npc, sounds_group(), 0), updated);
  auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(after, "000803:Patch.esp"), "EDID,CS2H,CS2K,CS2D,CS2E,CS2F,CSCR");
  EXPECT_EQ(stored_sound_count(after, "000803:Patch.esp"), 1u);
  EXPECT_EQ(payloads_of(after, "000803:Patch.esp", "CS2K"), u32_bytes(0x00000A30u));
  EXPECT_EQ(payloads_of(after, "000803:Patch.esp", "CS2D"), u32_bytes(0x00000A41u));
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, npc, sounds_group(), 0), updated);
  after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(after, "000803:Patch.esp"), "EDID,CS2H,CS2E,CS2F,CSCR");
  EXPECT_EQ(stored_sound_count(after, "000803:Patch.esp"), 0u);
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, npc, sounds_group(), 0), fo4::SubrecordGroupMutationStatus::index_out_of_range);
}
TEST(NpcFurnAttachSlots, InsertingAnActorSoundGoesBeforeTheNextRunAndBeforeTheEndMarker) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000803:Patch.esp");
  const auto updated = fo4::SubrecordGroupMutationStatus::updated;
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, npc, sounds_group(), 1), updated);
  auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(after, "000803:Patch.esp"), "EDID,CS2H,CS2D,CS2D,CS2K,CS2D,CS2E,CS2F,CSCR");
  EXPECT_EQ(stored_sound_count(after, "000803:Patch.esp"), 3u);
  EXPECT_EQ(payloads_of(after, "000803:Patch.esp", "CS2D", 1), u32_bytes(0));
  EXPECT_EQ(payloads_of(after, "000803:Patch.esp", "CS2D", 2), u32_bytes(0x00000A41u));
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, npc, sounds_group(), 3), updated);
  after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(after, "000803:Patch.esp"), "EDID,CS2H,CS2D,CS2D,CS2K,CS2D,CS2D,CS2E,CS2F,CSCR");
  EXPECT_EQ(stored_sound_count(after, "000803:Patch.esp"), 4u);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, npc, sounds_group(), 5), fo4::SubrecordGroupMutationStatus::index_out_of_range);
}
TEST(NpcFurnAttachSlots, FirstActorSoundIsRefusedBecauseItWouldLeaveCS2EAndCS2FMissing) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000804:Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, npc, sounds_group(), 0), fo4::SubrecordGroupMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(NpcFurnAttachSlots, ActorSoundKeywordWithoutASoundFailsClosedWithoutMutation) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto npc = fo4::FormKey::parse("000805:Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::insert_record_subrecord_group(plugin, npc, sounds_group(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::remove_record_subrecord_group(plugin, npc, sounds_group(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc, formlink_row("NPC_\\ActorSoundKeyword"), 0, fo4::FormKey::parse("000A31:Patch.esp")),
               fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_npc_furn_attach_slots
