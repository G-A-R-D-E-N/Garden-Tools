#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_condition_live.h"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_env.h"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/ctda.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>

namespace sec_test_condition_live {
namespace {
constexpr const char* kPlugin = "Live.esp";
constexpr std::uint32_t k_glob_plain = 0x810;
constexpr std::uint32_t k_glob_const = 0x811;
constexpr std::uint32_t k_glob_empty = 0x812;
constexpr std::uint32_t k_quest = 0x820;
constexpr std::uint32_t k_faction = 0x821;
constexpr std::uint32_t k_keyword = 0x822;
constexpr std::uint32_t k_reference = 0x850;
constexpr std::uint32_t k_level = 0x900;
constexpr std::uint32_t k_or = 0x901;
constexpr std::uint32_t k_stage_done = 0x902;
constexpr std::uint32_t k_use_global = 0x903;
constexpr std::uint32_t k_alias = 0x904;
constexpr std::uint32_t k_run_on = 0x905;
constexpr std::uint32_t k_narrow = 0x906;
constexpr std::uint32_t k_rank = 0x907;
constexpr std::uint32_t k_false_beats_unknown = 0x908;
constexpr std::uint32_t k_unmapped = 0x909;
constexpr std::uint32_t k_null_form = 0x90A;
constexpr std::uint32_t k_use_const = 0x90B;
constexpr std::uint32_t k_selector = 0x90C;
constexpr std::uint32_t k_sex = 0x90D;
constexpr std::uint32_t k_item_count = 0x90E;
constexpr std::uint32_t k_alias_ref = 0x90F;
constexpr std::uint32_t k_null_item = 0x910;
constexpr std::uint32_t k_in_cell = 0x911;
constexpr std::uint32_t k_null_cell = 0x912;
constexpr std::uint32_t k_in_cell_target = 0x913;
constexpr std::uint32_t k_same_sex = 0x914;
constexpr std::uint32_t k_same_sex_target = 0x915;
constexpr std::uint32_t k_same_sex_alias = 0x916;
constexpr std::uint32_t k_pkg_cryo_1 = 0x917;
constexpr std::uint32_t k_pkg_cryo_2 = 0x918;
constexpr std::uint32_t k_pkg_cryo_3 = 0x919;
constexpr std::uint32_t k_pkg_sanctuary = 0x91A;
constexpr std::uint32_t k_branch = 0x920;
constexpr std::uint32_t k_dial_quest = 0x921;
constexpr std::uint32_t k_info_quest = 0x922;
constexpr std::uint32_t k_dial_branch = 0x923;
constexpr std::uint32_t k_info_branch = 0x924;
constexpr std::uint32_t k_dial_unlinked = 0x925;
constexpr std::uint32_t k_info_unlinked = 0x926;
constexpr std::uint32_t k_pack_quest = 0x927;
constexpr std::uint32_t k_pack_unlinked = 0x928;
constexpr std::uint32_t k_dial_deleted = 0x929;
constexpr std::uint32_t k_info_in_deleted_dial = 0x92A;
constexpr std::uint32_t k_dial_with_deleted_info = 0x92B;
constexpr std::uint32_t k_info_deleted = 0x92C;
constexpr std::uint32_t k_pack_deleted = 0x92D;
constexpr std::uint32_t k_item = 0x823;
constexpr std::uint32_t k_cell_vault = 0x824;
constexpr std::uint8_t k_equal = 0x00;
constexpr std::uint8_t k_greater = 0x40;
constexpr std::uint8_t k_greater_equal = 0x60;
constexpr std::uint8_t k_or_flag = 0x01;
constexpr std::uint8_t k_alias_flag = 0x02;
constexpr std::uint8_t k_use_global_flag = 0x04;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
std::uint32_t float_bits(float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}
fo4::CtdaCondition row(std::string_view function, std::uint8_t flags, float comparison, std::int32_t param1 = 0, std::int32_t param2 = 0) {
  fo4::CtdaCondition c;
  c.function = fo4::schema::condition_function_by_name(function)->index;
  c.flags_byte = flags;
  c.comparison_raw = float_bits(comparison);
  c.param1 = param1;
  c.param2 = param2;
  return c;
}
void write_perk(fo4::test::ByteWriter& out, std::uint32_t id, const std::vector<fo4::CtdaCondition>& rows) {
  const auto perk = fo4::test::begin_record(out, "PERK", 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Live\0", 5));
  for (const auto& sub : fo4::serialize_ctda_run(rows)) { fo4::test::write_subrecord(out, sub.signature.to_string(), sub.data); }
  fo4::test::end_record(out, perk);
}
void write_glob(fo4::test::ByteWriter& out, std::uint32_t id, std::uint32_t flags, const float* value) {
  const auto glob = fo4::test::begin_record(out, "GLOB", flags, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Glob\0", 5));
  fo4::test::write_subrecord(out, "FNAM", std::string_view("f", 1));
  if (value != nullptr) {
    fo4::test::ByteWriter data;
    data.f32(*value);
    fo4::test::write_subrecord(out, "FLTV", data.bytes);
  }
  fo4::test::end_record(out, glob);
}
std::vector<std::byte> fixture() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto globs = fo4::test::begin_group(out, "GLOB", 0);
  const float three = 3.0f;
  const float half = 0.5f;
  write_glob(out, k_glob_plain, 0, &three);
  write_glob(out, k_glob_const, 0x40, &half);
  write_glob(out, k_glob_empty, 0, nullptr);
  fo4::test::end_group(out, globs);
  const auto perks = fo4::test::begin_group(out, "PERK", 0);
  write_perk(out, k_level, {row("GetLevel", k_greater_equal, 10.0f)});
  write_perk(out, k_or, {row("HasKeyword", k_equal | k_or_flag, 1.0f, static_cast<std::int32_t>(k_keyword)),
                         row("GetInFaction", k_equal, 1.0f, static_cast<std::int32_t>(k_faction))});
  write_perk(out, k_stage_done, {row("GetStageDone", k_equal, 1.0f, static_cast<std::int32_t>(k_quest), 10)});
  auto use_global = row("GetLevel", k_greater | k_use_global_flag, 0.0f);
  use_global.comparison_raw = k_glob_plain;
  write_perk(out, k_use_global, {use_global});
  write_perk(out, k_alias, {row("GetLevel", k_equal | k_alias_flag, 1.0f)});
  auto run_on = row("GetLevel", k_greater_equal, 1.0f);
  run_on.run_on = 2;
  run_on.reference = k_reference;
  write_perk(out, k_run_on, {run_on});
  auto use_const = row("GetLevel", k_greater | k_use_global_flag, 0.0f);
  use_const.comparison_raw = k_glob_const;
  write_perk(out, k_use_const, {use_const});
  auto selector = row("GetLevel", k_greater_equal, 1.0f);
  selector.run_on = 5;
  selector.unknown3 = 1234;
  write_perk(out, k_selector, {selector});
  write_perk(out, k_narrow, {row("GetGlobalValue", k_equal, 0.1f, static_cast<std::int32_t>(k_glob_plain))});
  write_perk(out, k_rank, {row("GetFactionRank", k_equal, -1.0f, static_cast<std::int32_t>(k_faction))});
  write_perk(out, k_false_beats_unknown, {row("GetLevel", k_greater_equal, 10.0f), row("GetDead", k_equal, 1.0f)});
  write_perk(out, k_unmapped, {row("GetWithinDistance", k_equal, 1.0f, static_cast<std::int32_t>(k_reference), 0)});
  write_perk(out, k_null_form, {row("GetInFaction", k_equal, 1.0f, 0)});
  write_perk(out, k_sex, {row("GetIsSex", k_equal, 1.0f, 1)});
  write_perk(out, k_item_count, {row("GetItemCount", k_greater_equal, 3.0f, static_cast<std::int32_t>(k_item))});
  write_perk(out, k_alias_ref, {row("GetIsAliasRef", k_equal, 1.0f, 7)});
  write_perk(out, k_null_item, {row("GetItemCount", k_greater_equal, 1.0f, 0)});
  write_perk(out, k_in_cell, {row("GetInCell", k_equal, 1.0f, static_cast<std::int32_t>(k_cell_vault))});
  write_perk(out, k_null_cell, {row("GetInCell", k_equal, 1.0f, 0)});
  auto in_cell_target = row("GetInCell", k_equal, 1.0f, static_cast<std::int32_t>(k_cell_vault));
  in_cell_target.run_on = 1;
  write_perk(out, k_in_cell_target, {in_cell_target});
  write_perk(out, k_same_sex, {row("SameSexAsPC", k_equal, 1.0f)});
  auto same_sex_target = row("SameSexAsPC", k_equal, 1.0f);
  same_sex_target.run_on = 1;
  write_perk(out, k_same_sex_target, {same_sex_target});
  write_perk(out, k_same_sex_alias, {row("SameSexAsPC", k_equal | k_alias_flag, 1.0f)});
  write_perk(out, k_pkg_cryo_1, {row("SameSexAsPC", k_equal, 1.0f), row("GetInCell", k_equal, 1.0f, static_cast<std::int32_t>(k_cell_vault))});
  write_perk(out, k_pkg_cryo_2, {row("GetInCell", k_equal, 1.0f, static_cast<std::int32_t>(k_cell_vault))});
  write_perk(out, k_pkg_cryo_3, {row("SameSexAsPC", k_equal, 1.0f)});
  write_perk(out, k_pkg_sanctuary, {row("GetDead", k_equal, 0.0f)});
  fo4::test::end_group(out, perks);
  const auto branches = fo4::test::begin_group(out, "DLBR", 0);
  {
    const auto dlbr = fo4::test::begin_record(out, "DLBR", 0, k_branch);
    fo4::test::write_subrecord(out, "EDID", std::string_view("Branch\0", 7));
    fo4::test::write_subrecord(out, "QNAM", fo4::test::u32_bytes(k_quest));
    fo4::test::end_record(out, dlbr);
  }
  fo4::test::end_group(out, branches);
  const auto dials = fo4::test::begin_group(out, "DIAL", 0);
  const auto write_topic = [&](std::uint32_t dial_id, std::uint32_t info_id, std::uint32_t quest_id,
                               std::uint32_t branch_id, std::int32_t alias_id,
                               std::uint32_t dial_flags = 0, std::uint32_t info_flags = 0) {
    const auto dial = fo4::test::begin_record(out, "DIAL", dial_flags, dial_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view("Topic\0", 6));
    if (quest_id != 0) fo4::test::write_subrecord(out, "QNAM", fo4::test::u32_bytes(quest_id));
    if (branch_id != 0) fo4::test::write_subrecord(out, "BNAM", fo4::test::u32_bytes(branch_id));
    fo4::test::end_record(out, dial);
    const auto children = fo4::test::begin_group(
        out, fo4::test::esm::label_of(dial_id), static_cast<std::int32_t>(fo4::GroupType::topic_children));
    const auto info = fo4::test::begin_record(out, "INFO", info_flags, info_id);
    const std::array<fo4::CtdaCondition, 1> conds{row("GetIsAliasRef", k_equal, 1.0f, alias_id)};
    for (const auto& sub : fo4::serialize_ctda_run(conds)) {
      fo4::test::write_subrecord(out, sub.signature.to_string(), sub.data);
    }
    fo4::test::end_record(out, info);
    fo4::test::end_group(out, children);
  };
  write_topic(k_dial_quest, k_info_quest, k_quest, 0, 11);
  write_topic(k_dial_branch, k_info_branch, 0, k_branch, 12);
  write_topic(k_dial_unlinked, k_info_unlinked, 0, 0, 13);
  write_topic(k_dial_deleted, k_info_in_deleted_dial, k_quest, 0, 16, fo4::RecordFlags::deleted, 0);
  write_topic(k_dial_with_deleted_info, k_info_deleted, k_quest, 0, 17, 0, fo4::RecordFlags::deleted);
  fo4::test::end_group(out, dials);
  const auto packs = fo4::test::begin_group(out, "PACK", 0);
  const auto write_pack = [&](std::uint32_t pack_id, std::uint32_t quest_id, std::int32_t alias_id,
                              std::uint32_t flags = 0) {
    const auto pack = fo4::test::begin_record(out, "PACK", flags, pack_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view("Pack\0", 5));
    if (quest_id != 0) fo4::test::write_subrecord(out, "QNAM", fo4::test::u32_bytes(quest_id));
    const std::array<fo4::CtdaCondition, 1> conds{row("GetIsAliasRef", k_equal, 1.0f, alias_id)};
    for (const auto& sub : fo4::serialize_ctda_run(conds)) {
      fo4::test::write_subrecord(out, sub.signature.to_string(), sub.data);
    }
    fo4::test::end_record(out, pack);
  };
  write_pack(k_pack_quest, k_quest, 14);
  write_pack(k_pack_unlinked, 0, 15);
  write_pack(k_pack_deleted, k_quest, 18, fo4::RecordFlags::deleted);
  fo4::test::end_group(out, packs);
  return out.bytes;
}
struct Seen {
  int fact = 0;
  std::uint32_t run_on = 0;
  std::string reference_plugin;
  std::uint32_t reference_id = 0;
  std::string form_plugin;
  std::uint32_t form_id = 0;
  std::int32_t integer = 0;
  std::uint32_t reference_raw = 0;
  std::int32_t param3 = 0;
};
struct Fake {
  std::function<bool(const radicle_condition_query&, double&)> answer;
  std::vector<Seen> seen;
  static std::int32_t thunk(void* user, const radicle_condition_query* query, double* out) {
    auto& self = *static_cast<Fake*>(user);
    Seen s;
    s.fact = query->fact;
    s.run_on = query->run_on;
    if (query->reference.plugin != nullptr) {
      s.reference_plugin = query->reference.plugin;
      s.reference_id = query->reference.local_id;
    }
    if (query->form.plugin != nullptr) {
      s.form_plugin = query->form.plugin;
      s.form_id = query->form.local_id;
    }
    s.integer = query->integer;
    s.reference_raw = query->reference_raw;
    s.param3 = query->param3;
    self.seen.push_back(s);
    return self.answer(*query, *out) ? 1 : 0;
  }
  radicle_condition_live_state state() { return {sizeof(radicle_condition_live_state), this, &Fake::thunk}; }
};
class ConditionLive : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_condition_live_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = root_ / kPlugin;
    const auto bytes = fixture();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const auto text = path.string();
    const char* paths[] = {text.c_str()};
    radicle_env* loaded = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &loaded), RADICLE_STATUS_OK);
    env_.reset(loaded);
  }
  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const radicle_record* record(std::uint32_t local) {
    const radicle_record* found = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{kPlugin, local}, &found), RADICLE_STATUS_OK);
    return found;
  }
  radicle_condition_result evaluate(std::uint32_t local, Fake& fake) {
    const auto* rec = record(local);
    const radicle_condition_list* list = nullptr;
    EXPECT_EQ(radicle_record_conditions(env_.get(), rec, nullptr, &list), RADICLE_STATUS_OK);
    const auto live = fake.state();
    radicle_condition_result result{};
    EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, &live, &result), RADICLE_STATUS_OK);
    radicle_condition_list_free(list);
    return result;
  }
  std::filesystem::path root_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};
TEST_F(ConditionLive, HostLevelDecidesATrueAFalseAndAnUnknownRow) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 12;
    return q.fact == RADICLE_CONDITION_FACT_LEVEL;
  };
  EXPECT_EQ(evaluate(k_level, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_LEVEL);
  EXPECT_EQ(fake.seen[0].run_on, 0u);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 9;
    return true;
  };
  EXPECT_EQ(evaluate(k_level, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  const auto unknown = evaluate(k_level, fake);
  EXPECT_EQ(unknown.verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_EQ(unknown.first_unevaluable_row, 0u);
  EXPECT_EQ(unknown.first_unevaluable_function, fo4::schema::condition_function_by_name("GetLevel")->index);
}
TEST_F(ConditionLive, OrGroupIsTrueWhenOneMemberIsKnownTrueEvenIfTheOtherIsUnknown) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    if (q.fact == RADICLE_CONDITION_FACT_HAS_KEYWORD) return false;
    out = 1;
    return q.fact == RADICLE_CONDITION_FACT_IN_FACTION;
  };
  EXPECT_EQ(evaluate(k_or, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 2u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_HAS_KEYWORD);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_keyword);
  EXPECT_EQ(fake.seen[1].fact, RADICLE_CONDITION_FACT_IN_FACTION);
  EXPECT_EQ(fake.seen[1].form_id, k_faction);
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 0;
    return true;
  };
  EXPECT_EQ(evaluate(k_or, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
}
TEST_F(ConditionLive, StageDonePassesTheStageAndQuestKey) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 1;
    return true;
  };
  EXPECT_EQ(evaluate(k_stage_done, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_QUEST_STAGE_DONE);
  EXPECT_EQ(fake.seen[0].form_id, k_quest);
  EXPECT_EQ(fake.seen[0].integer, 10);
}
TEST_F(ConditionLive, UseGlobalComparisonAsksTheHostForTheGlobalAndAnUnknownGlobalIsUnevaluable) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = q.fact == RADICLE_CONDITION_FACT_LEVEL ? 5.0 : 4.0;
    return true;
  };
  EXPECT_EQ(evaluate(k_use_global, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 2u);
  EXPECT_EQ(fake.seen[1].fact, RADICLE_CONDITION_FACT_GLOBAL_VALUE);
  EXPECT_EQ(fake.seen[1].form_id, k_glob_plain);
  fake.seen.clear();
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 5.0;
    return q.fact == RADICLE_CONDITION_FACT_LEVEL;
  };
  EXPECT_EQ(evaluate(k_use_global, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLive, UseGlobalComparisonFallsBackToAConstantGlobalsRecordValue) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1.0;
    return q.fact == RADICLE_CONDITION_FACT_LEVEL;
  };
  EXPECT_EQ(evaluate(k_use_const, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 2u);
  EXPECT_EQ(fake.seen[1].fact, RADICLE_CONDITION_FACT_GLOBAL_VALUE);
  EXPECT_EQ(fake.seen[1].form_id, k_glob_const);
}
TEST_F(ConditionLive, RowsThatNeedMoreContextOrHaveNoFactNeverReachTheHost) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 1;
    return true;
  };
  EXPECT_EQ(evaluate(k_alias, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_EQ(evaluate(k_unmapped, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_EQ(evaluate(k_null_form, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(fake.seen.empty());
}
TEST_F(ConditionLive, RunOnAndTheResolvedReferenceReachTheHost) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 3;
    return true;
  };
  EXPECT_EQ(evaluate(k_run_on, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].run_on, 2u);
  EXPECT_EQ(fake.seen[0].reference_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].reference_id, k_reference);
  EXPECT_EQ(fake.seen[0].reference_raw, k_reference);
}
TEST_F(ConditionLive, SelectorRunOnsReachTheHostWithTheRawReferenceAndThirdParameter) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 3;
    return true;
  };
  EXPECT_EQ(evaluate(k_selector, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].run_on, 5u);
  EXPECT_EQ(fake.seen[0].param3, 1234);
}
TEST_F(ConditionLive, NonFiniteAndOutOfFloatRangeHostNumbersAreUnknown) {
  Fake fake;
  for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity(), 1e300}) {
    fake.answer = [bad](const radicle_condition_query&, double& out) {
      out = bad;
      return true;
    };
    EXPECT_EQ(evaluate(k_level, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  }
}
TEST_F(ConditionLive, HostDoublesAreNarrowedToFloatBeforeComparing) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) {
    out = 0.1;
    return true;
  };
  EXPECT_EQ(evaluate(k_narrow, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
}
TEST_F(ConditionLive, FactionRankOfANonMemberIsTheHostsMinusOne) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = -1;
    return q.fact == RADICLE_CONDITION_FACT_FACTION_RANK;
  };
  EXPECT_EQ(evaluate(k_rank, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
}
TEST_F(ConditionLive, AKnownFalseRowBeatsAnUnknownRowAndLiveValuesReportEachRow) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 0;
    return q.fact == RADICLE_CONDITION_FACT_IS_DEAD;
  };
  EXPECT_EQ(evaluate(k_false_beats_unknown, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  const auto* rec = record(k_false_beats_unknown);
  const radicle_condition_list* list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env_.get(), rec, nullptr, &list), RADICLE_STATUS_OK);
  const auto live = fake.state();
  std::vector<radicle_condition_value> values(list->count);
  ASSERT_EQ(radicle_condition_live_values(env_.get(), rec, list->rows, list->count, &live, values.data()), RADICLE_STATUS_OK);
  EXPECT_EQ(values[0].known, 0);
  EXPECT_EQ(values[1].known, 1);
  EXPECT_EQ(values[1].value, 0.0);
  EXPECT_EQ(values[1].resolved_run_on, list->rows[1].run_on);
  EXPECT_EQ(values[1].resolved_reference, list->rows[1].reference);
  radicle_condition_list_free(list);
}
TEST_F(ConditionLive, BadArgumentsAreRefusedWithAStatus) {
  const auto* rec = record(k_level);
  const radicle_condition_list* list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env_.get(), rec, nullptr, &list), RADICLE_STATUS_OK);
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  auto live = fake.state();
  radicle_condition_result result{};
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, nullptr, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  auto short_state = live;
  short_state.struct_size = sizeof(std::size_t);
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, &short_state, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  auto no_query = live;
  no_query.query = nullptr;
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, &no_query, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_conditions_evaluate_live(nullptr, rec, list->rows, list->count, &live, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, &live, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, nullptr, 1, &live, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_conditions_evaluate_live(env_.get(), rec, nullptr, 0, &live, &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.verdict, RADICLE_CONDITION_VERDICT_TRUE);
  radicle_condition_list_free(list);
}
TEST_F(ConditionLive, LiveGlobalAsksTheHostFirstAndOnlyAConstantFallsBackToTheRecord) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 7.25;
    return q.fact == RADICLE_CONDITION_FACT_GLOBAL_VALUE && q.form.local_id == k_glob_plain;
  };
  const auto live = fake.state();
  double value = -1;
  radicle_glob_live_reason reason = RADICLE_GLOB_LIVE_NO_VALUE;
  ASSERT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_plain), &live, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_LIVE_HOST);
  EXPECT_EQ(value, 7.25);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_glob_plain);
  ASSERT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_const), &live, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_LIVE_RECORD_CONSTANT);
  EXPECT_EQ(value, 0.5);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  ASSERT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_plain), &live, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_LIVE_NO_VALUE);
  EXPECT_EQ(value, 0.0);
  ASSERT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_empty), &live, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_LIVE_NO_VALUE);
  fake.seen.clear();
  ASSERT_EQ(radicle_glob_value_live(env_.get(), record(k_level), &live, &value, &reason), RADICLE_STATUS_OK);
  EXPECT_EQ(reason, RADICLE_GLOB_LIVE_NOT_GLOB);
  EXPECT_TRUE(fake.seen.empty());
}
TEST_F(ConditionLive, LiveGlobalRefusesBadArguments) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  const auto live = fake.state();
  double value = 0;
  radicle_glob_live_reason reason = RADICLE_GLOB_LIVE_HOST;
  EXPECT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_plain), nullptr, &value, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_glob_value_live(env_.get(), nullptr, &live, &value, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_glob_value_live(env_.get(), record(k_glob_plain), &live, nullptr, &reason), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST_F(ConditionLive, SexIsAskedOfTheSubjectAndComparedWithTheRowsSexParameter) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1;
    return q.fact == RADICLE_CONDITION_FACT_IS_SEX;
  };
  EXPECT_EQ(evaluate(k_sex, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_IS_SEX);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 0;
    return q.fact == RADICLE_CONDITION_FACT_IS_SEX;
  };
  EXPECT_EQ(evaluate(k_sex, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_sex, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLive, ItemCountPassesTheItemKeyAndAnUnknownOrNullItemIsUnevaluable) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 5;
    return q.fact == RADICLE_CONDITION_FACT_ITEM_COUNT;
  };
  EXPECT_EQ(evaluate(k_item_count, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_ITEM_COUNT);
  EXPECT_EQ(fake.seen[0].form_id, k_item);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_item_count, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  Fake never;
  never.answer = [](const radicle_condition_query&, double& out) {
    out = 5;
    return true;
  };
  EXPECT_EQ(evaluate(k_null_item, never).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(never.seen.empty());
}
TEST_F(ConditionLive, AliasRefPassesTheRawAliasInIntegerAndNoQuestForANonQuestRecord) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1;
    return q.fact == RADICLE_CONDITION_FACT_IS_ALIAS_REF;
  };
  EXPECT_EQ(evaluate(k_alias_ref, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_IS_ALIAS_REF);
  EXPECT_EQ(fake.seen[0].integer, 7);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_alias_ref, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLive, AliasRefResolvesOwningQuestForInfoDialAndPackRecords) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1.0;
    return q.fact == RADICLE_CONDITION_FACT_IS_ALIAS_REF;
  };

  EXPECT_EQ(evaluate(k_info_quest, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_IS_ALIAS_REF);
  EXPECT_EQ(fake.seen[0].integer, 11);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_quest);

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_info_branch, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 12);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_quest);

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_info_unlinked, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 13);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());

  fake.seen.clear();
  const auto* dial_rec = record(k_dial_quest);
  const auto* info_rec = record(k_info_quest);
  const radicle_condition_list* info_list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env_.get(), info_rec, nullptr, &info_list), RADICLE_STATUS_OK);
  const auto live = fake.state();
  radicle_condition_result dial_result{};
  ASSERT_EQ(radicle_conditions_evaluate_live(env_.get(), dial_rec, info_list->rows, info_list->count, &live, &dial_result),
            RADICLE_STATUS_OK);
  radicle_condition_list_free(info_list);
  EXPECT_EQ(dial_result.verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 11);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_quest);

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_pack_quest, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 14);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_quest);

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_pack_unlinked, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 15);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());

  fake.seen.clear();
  const auto* deleted_dial_rec = record(k_dial_deleted);
  const auto* info_in_deleted_dial_rec = record(k_info_in_deleted_dial);
  const radicle_condition_list* deleted_dial_list = nullptr;
  ASSERT_EQ(radicle_record_conditions(env_.get(), info_in_deleted_dial_rec, nullptr, &deleted_dial_list),
            RADICLE_STATUS_OK);
  radicle_condition_result deleted_dial_result{};
  ASSERT_EQ(radicle_conditions_evaluate_live(env_.get(), deleted_dial_rec, deleted_dial_list->rows,
                                             deleted_dial_list->count, &live, &deleted_dial_result),
            RADICLE_STATUS_OK);
  radicle_condition_list_free(deleted_dial_list);
  EXPECT_EQ(deleted_dial_result.verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 16);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_info_in_deleted_dial, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 16);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_info_deleted, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 17);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());

  fake.seen.clear();
  EXPECT_EQ(evaluate(k_pack_deleted, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].integer, 18);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
}
TEST_F(ConditionLive, GetInCellPassesCellKeyAndRunOnAndNullCellIsUnevaluable) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = (q.fact == RADICLE_CONDITION_FACT_IN_CELL && q.form.local_id == k_cell_vault) ? 1.0 : 0.0;
    return q.fact == RADICLE_CONDITION_FACT_IN_CELL;
  };
  EXPECT_EQ(evaluate(k_in_cell, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_IN_CELL);
  EXPECT_EQ(fake.seen[0].run_on, 0u);
  EXPECT_EQ(fake.seen[0].form_plugin, kPlugin);
  EXPECT_EQ(fake.seen[0].form_id, k_cell_vault);
  fake.seen.clear();
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 0.0;
    return q.fact == RADICLE_CONDITION_FACT_IN_CELL;
  };
  EXPECT_EQ(evaluate(k_in_cell_target, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].run_on, 1u);
  EXPECT_EQ(fake.seen[0].form_id, k_cell_vault);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_in_cell, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  Fake never;
  never.answer = [](const radicle_condition_query&, double& out) {
    out = 1.0;
    return true;
  };
  EXPECT_EQ(evaluate(k_null_cell, never).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(never.seen.empty());
}
TEST_F(ConditionLive, SameSexAsPcEvaluatesTrueFalseUnevaluableAndCarriesRunOn) {
  Fake fake;
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1.0;
    return q.fact == RADICLE_CONDITION_FACT_SAME_SEX_AS_PC;
  };
  EXPECT_EQ(evaluate(k_same_sex, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_SAME_SEX_AS_PC);
  EXPECT_EQ(fake.seen[0].run_on, 0u);
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
  fake.seen.clear();
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 0.0;
    return q.fact == RADICLE_CONDITION_FACT_SAME_SEX_AS_PC;
  };
  EXPECT_EQ(evaluate(k_same_sex_target, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].run_on, 1u);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_same_sex, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  Fake never;
  never.answer = [](const radicle_condition_query&, double& out) {
    out = 1.0;
    return true;
  };
  EXPECT_EQ(evaluate(k_same_sex_alias, never).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(never.seen.empty());
}
TEST_F(ConditionLive, PackageSelectSkipsSexAndCellGatedPackagesToPickNextValidPackage) {
  const std::uint32_t ids[] = {k_pkg_cryo_1, k_pkg_cryo_2, k_pkg_cryo_3, k_pkg_sanctuary};
  std::vector<const radicle_condition_list*> lists;
  for (const auto id : ids) {
    const radicle_condition_list* list = nullptr;
    ASSERT_EQ(radicle_record_conditions(env_.get(), record(id), nullptr, &list), RADICLE_STATUS_OK);
    lists.push_back(list);
  }
  auto select_with = [&](Fake& fake, std::vector<radicle_package_candidate_reason>& reasons) {
    const auto live = fake.state();
    std::vector<std::vector<radicle_condition_value>> values(lists.size());
    std::vector<radicle_package_candidate> candidates(lists.size());
    for (std::size_t i = 0; i < lists.size(); ++i) {
      values[i].resize(lists[i]->count);
      EXPECT_EQ(radicle_condition_live_values(env_.get(), record(ids[i]), lists[i]->rows, lists[i]->count, &live, values[i].data()), RADICLE_STATUS_OK);
      candidates[i].schedule = radicle_package_schedule_fields{-1, -1, -1, -1, -1, 0};
      candidates[i].conditions = lists[i]->rows;
      candidates[i].condition_count = lists[i]->count;
      candidates[i].condition_values = values[i].data();
      candidates[i].condition_value_count = values[i].size();
    }
    const radicle_schedule_clock clock{480, 3, 2, 14, 3, 1, 13};
    reasons.assign(lists.size(), RADICLE_PACKAGE_REASON_NOT_REACHED);
    radicle_package_selection out{};
    EXPECT_EQ(radicle_package_select(candidates.data(), candidates.size(), &clock, -1, reasons.data(), &out), RADICLE_STATUS_OK);
    return out;
  };
  Fake sanctuary_opposite_sex;
  sanctuary_opposite_sex.answer = [](const radicle_condition_query& q, double& out) {
    if (q.fact == RADICLE_CONDITION_FACT_SAME_SEX_AS_PC) {
      out = 0.0;
      return true;
    }
    if (q.fact == RADICLE_CONDITION_FACT_IN_CELL) {
      out = 0.0;
      return true;
    }
    if (q.fact == RADICLE_CONDITION_FACT_IS_DEAD) {
      out = 0.0;
      return true;
    }
    return false;
  };
  std::vector<radicle_package_candidate_reason> reasons;
  const auto selected = select_with(sanctuary_opposite_sex, reasons);
  EXPECT_EQ(selected.status, RADICLE_PACKAGE_SELECTION_SELECTED);
  EXPECT_EQ(selected.selected_index, 3);
  EXPECT_EQ(reasons[0], RADICLE_PACKAGE_REASON_CONDITION_FALSE);
  EXPECT_EQ(reasons[1], RADICLE_PACKAGE_REASON_CONDITION_FALSE);
  EXPECT_EQ(reasons[2], RADICLE_PACKAGE_REASON_CONDITION_FALSE);
  EXPECT_EQ(reasons[3], RADICLE_PACKAGE_REASON_SELECTED);
  Fake unknown_facts;
  unknown_facts.answer = [](const radicle_condition_query&, double&) { return false; };
  const auto blocked = select_with(unknown_facts, reasons);
  EXPECT_EQ(blocked.status, RADICLE_PACKAGE_SELECTION_UNDECIDED);
  EXPECT_EQ(blocked.blocking_index, 0);
  EXPECT_EQ(reasons[0], RADICLE_PACKAGE_REASON_CONDITION_UNEVALUABLE);
  for (const auto* list : lists) radicle_condition_list_free(list);
}
}  // namespace
}  // namespace sec_test_condition_live

namespace sec_test_ctda_alias_formids {
namespace {
constexpr std::uint16_t k_get_distance = 1;
constexpr std::uint16_t k_get_faction_rank_difference = 60;
constexpr std::uint16_t k_get_is_current_package = 161;
constexpr std::uint16_t k_get_in_worldspace = 310;
constexpr std::uint32_t k_run_on_subject = 0;
constexpr std::uint32_t k_run_on_reference = 2;
constexpr std::uint32_t k_run_on_quest_alias = 5;
constexpr std::uint32_t k_run_on_linked_reference = 4;
constexpr std::uint16_t k_get_seconds_passed = 12;
constexpr std::uint16_t k_get_vats_value = 407;
constexpr std::uint32_t k_missing = 0xFFFFFFFFu;
std::vector<std::byte> make_ctda(std::uint8_t type, std::uint16_t function, std::uint32_t param1, std::uint32_t param2, std::uint32_t run_on,
                                 std::uint32_t reference = 0) {
  fo4::test::ByteWriter ctda;
  ctda.u8(type);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u32(0);
  ctda.u16(function);
  ctda.u16(0);
  ctda.u32(param1);
  ctda.u32(param2);
  ctda.u32(run_on);
  ctda.u32(reference);
  ctda.u32(static_cast<std::uint32_t>(-1));
  return ctda.bytes;
}
std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
  if (offset + 4 > data.size()) { return k_missing; }
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
fo4::test::ByteWriter plugin_with_masters() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DLC01.esm\0", 10});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"RadiationOverhaul.esp\0", 22});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  return out;
}
fo4::test::ByteWriter masterless_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  return out;
}
void write_cobj(fo4::test::ByteWriter& out, std::uint32_t form_id, const std::vector<std::byte>& ctda) {
  const auto grup = fo4::test::begin_group(out, "COBJ", 0);
  const auto rec = fo4::test::begin_record(out, "COBJ", 0, form_id);
  fo4::test::write_subrecord(out, "CTDA", ctda);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
}
std::vector<std::byte> remapped_ctda(const fo4::test::ByteWriter& out, const std::string& plugin_name, std::vector<fo4::PluginKey> masters) {
  auto plugin = fo4::read_plugin(out.bytes, plugin_name);
  plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), plugin_name);
  const auto* cobj = fo4::find_record(reread, fo4::FormKey::parse("000801:" + plugin_name));
  if (cobj == nullptr) {
    return {};
  }
  for (const auto& sub : cobj->subrecords) {
    if (sub.signature.to_string() == "CTDA") { return sub.data; }
  }
  return {};
}
struct CtdaCase {
  const char* name;
  bool masterless;
  std::uint32_t form_id;
  std::uint8_t type;
  std::uint16_t function;
  std::uint32_t param1;
  std::uint32_t param2;
  std::uint32_t run_on;
  std::uint32_t expected_param1;
  std::optional<std::uint32_t> expected_param2;
};
class CtdaReferenceParams : public testing::TestWithParam<CtdaCase> {};
}  // namespace
TEST_P(CtdaReferenceParams, RemapsParamsPerFlagsAndRunOn) {
  const auto& param = GetParam();
  SCOPED_TRACE(param.name);
  const std::string plugin_name = std::string(param.name) + ".esp";
  auto out = param.masterless ? masterless_plugin() : plugin_with_masters();
  write_cobj(out, param.form_id, make_ctda(param.type, param.function, param.param1, param.param2, param.run_on));
  const auto masters = param.masterless ? std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("Fallout4.esm")}
          : std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("RadiationOverhaul.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
  const auto ctda = remapped_ctda(out, plugin_name, masters);
  EXPECT_EQ(read_u32(ctda, 12), param.expected_param1);
  if (param.expected_param2) { EXPECT_EQ(read_u32(ctda, 16), *param.expected_param2); }
}
INSTANTIATE_TEST_SUITE_P( Rows, CtdaReferenceParams, testing::Values(
        CtdaCase{"AliasParamSurvivesMasterZeroMoving", false, 0x03000801, fo4::k_ctda_flag_aliases, k_get_distance, 3, 0, k_run_on_subject, 3u, std::nullopt},
        CtdaCase{"AliasParamSurvivesMasterlessPluginGainingMaster", true, 0x00000801, fo4::k_ctda_flag_aliases, k_get_distance, 3, 0, k_run_on_subject, 3u,
                 std::nullopt}, CtdaCase{"ReferenceParamWithoutAliasFlagIsStillRemapped", false, 0x03000801, 0,
                 k_get_distance, 3, 0, k_run_on_subject, 0x01000003u, std::nullopt},
        CtdaCase{"GetInWorldspaceParamOneIsRemappedOnMasterReorder", false, 0x03000801, 0,
                 k_get_in_worldspace, 3, 0, k_run_on_subject, 0x01000003u, std::nullopt}, CtdaCase{"PackdataFlagLeavesPackageParamAlone", false, 0x03000801,
                 fo4::k_ctda_flag_pack_data, k_get_is_current_package, 3, 0, k_run_on_subject, 3u, std::nullopt},
        CtdaCase{"PackdataFlagLeavesReferenceParamAlone", false, 0x03000801, fo4::k_ctda_flag_pack_data, k_get_distance, 3, 0, k_run_on_subject, 3u,
                 std::nullopt}, CtdaCase{"CurrentPackageOnQuestAliasStillRemapsPackage", false, 0x03000801,
                 fo4::k_ctda_flag_aliases, k_get_is_current_package, 0x00000812, 0, k_run_on_quest_alias, 0x01000812u, std::nullopt},
        CtdaCase{"CurrentPackageOnOtherRunOnWithAliasFlagIsLeftAlone", false, 0x03000801,
                 fo4::k_ctda_flag_aliases, k_get_is_current_package, 3, 0, k_run_on_subject, 3u, std::nullopt},
        CtdaCase{"AliasParamTwoLeftAloneWhileParamOneRemaps", false, 0x03000801, fo4::k_ctda_flag_aliases, k_get_faction_rank_difference, 0x00000812, 3,
                 k_run_on_subject, 0x01000812u, 3u}, CtdaCase{"PackdataFlagLeavesReferenceParamTwoAloneWhileParamOneRemaps", false, 0x03000801,
                 fo4::k_ctda_flag_pack_data, k_get_faction_rank_difference, 0x00000812, 3, k_run_on_subject, 0x01000812u, 3u},
        CtdaCase{"AliasAndPackdataOnQuestAliasPackageStillRemapsParamOne", false, 0x03000801, fo4::k_ctda_flag_aliases | fo4::k_ctda_flag_pack_data,
                 k_get_is_current_package, 0x00000812, 0, k_run_on_quest_alias, 0x01000812u, std::nullopt},
        CtdaCase{"VatsValueFormSelectorRemapsParamTwo", false, 0x03000801, 0, k_get_vats_value, 0, 0x00000812, k_run_on_subject, 0u, 0x01000812u},
        CtdaCase{"VatsValueNumberSelectorLeavesParamTwo", false, 0x03000801, 0, k_get_vats_value, 4, 0x00000812, k_run_on_subject, 4u, 0x00000812u}),
    [](const testing::TestParamInfo<CtdaCase>& info) { return std::string(info.param.name); });
TEST(CtdaReferenceRunOn, ReferenceSlotIsAFormIdOnlyOnReferenceRunOn) {
  const std::string plugin_name = "ReferenceRunOn.esp";
  auto out = plugin_with_masters();
  write_cobj(out, 0x03000801, make_ctda(0, k_get_seconds_passed, 0, 0, k_run_on_reference, 0x00000812));
  const auto masters = std::vector<fo4::PluginKey>{
      fo4::PluginKey::from_filename("RadiationOverhaul.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
  const auto ctda = remapped_ctda(out, plugin_name, masters);
  ASSERT_EQ(ctda.size(), 32u);
  EXPECT_EQ(read_u32(ctda, 24), 0x01000812u);
}
TEST(CtdaReferenceRunOn, KeywordSlotIsAFormIdOnlyOnLinkedReferenceRunOn) {
  const auto masters = std::vector<fo4::PluginKey>{
      fo4::PluginKey::from_filename("RadiationOverhaul.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
  const std::uint32_t keyword = 0x00000812;
  for (const auto run_on : {k_run_on_linked_reference, k_run_on_subject}) {
    auto condition = make_ctda(0, k_get_seconds_passed, 0, 0, run_on);
    std::memcpy(condition.data() + 28, &keyword, sizeof(keyword));
    auto out = plugin_with_masters();
    write_cobj(out, 0x03000801, condition);
    const auto ctda = remapped_ctda(out, "LinkedKeyword.esp", masters);
    ASSERT_EQ(ctda.size(), 32u);
    EXPECT_EQ(read_u32(ctda, 28), run_on == k_run_on_linked_reference ? 0x01000812u : keyword);
  }
}
TEST(CtdaReferenceRunOn, ReferenceSlotIsLeftAloneOnOtherRunOn) {
  const std::string plugin_name = "StaleReference.esp";
  auto out = plugin_with_masters();
  write_cobj(out, 0x03000801, make_ctda(0, k_get_seconds_passed, 0, 0, k_run_on_subject, 0x00000812));
  const auto masters = std::vector<fo4::PluginKey>{
      fo4::PluginKey::from_filename("RadiationOverhaul.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
  const auto ctda = remapped_ctda(out, plugin_name, masters);
  ASSERT_EQ(ctda.size(), 32u);
  EXPECT_EQ(read_u32(ctda, 24), 0x00000812u);
}
}  // namespace sec_test_ctda_alias_formids
