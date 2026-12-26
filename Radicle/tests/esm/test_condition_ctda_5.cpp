#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_condition_live.h"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_env.h"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/ctda.hpp"
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>

namespace sec_test_condition_events {
namespace {
constexpr const char* kPlugin = "Live.esp";
constexpr std::uint32_t k_keyword = 0x822, k_loc_keyworded = 0x830, k_loc_plain = 0x831, k_loc_list = 0x832, k_missing_ref = 0x860;
constexpr std::uint32_t k_ev_is_id = 0x930, k_ev_in_list = 0x931, k_ev_value_at_least = 0x932, k_ev_value_not = 0x933;
constexpr std::uint32_t k_ev_keyword = 0x934, k_ev_keyword_ref = 0x935, k_ev_item_value = 0x936, k_ev_value_less = 0x937;
constexpr std::uint32_t k_member_location = 0x314C, k_member_reference = 0x3152, k_member_value = 0x3156;
constexpr std::uint32_t k_event_get_is_id = 0, k_event_is_in_list = 1, k_event_get_value = 2, k_event_has_keyword = 3, k_event_get_item_value = 4;
constexpr std::uint8_t k_equal = 0x00, k_not_equal = 0x20, k_greater_equal = 0x60, k_less = 0x80;

using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

fo4::CtdaCondition event_row(std::uint32_t fn, std::uint32_t member, std::uint8_t flags, float cmp, std::uint32_t data = 0) {
  fo4::CtdaCondition c;
  c.function = fo4::schema::condition_function_by_name("GetEventData")->index;
  c.flags_byte = flags;
  std::memcpy(&c.comparison_raw, &cmp, sizeof(cmp));
  c.param1 = static_cast<std::int32_t>((member << 16) | fn);
  c.param2 = static_cast<std::int32_t>(data);
  return c;
}
void write_perk(fo4::test::ByteWriter& out, std::uint32_t id, const std::vector<fo4::CtdaCondition>& rows) {
  const auto perk = fo4::test::begin_record(out, "PERK", 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Live\0", 5));
  for (const auto& sub : fo4::serialize_ctda_run(rows)) { fo4::test::write_subrecord(out, sub.signature.to_string(), sub.data); }
  fo4::test::end_record(out, perk);
}
void write_location(fo4::test::ByteWriter& out, std::uint32_t id, bool keyworded) {
  const auto loc = fo4::test::begin_record(out, "LCTN", 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Loc\0", 4));
  if (keyworded) {
    fo4::test::ByteWriter count, kw;
    count.u32(1);
    kw.u32(k_keyword);
    fo4::test::write_subrecord(out, "KSIZ", count.bytes);
    fo4::test::write_subrecord(out, "KWDA", kw.bytes);
  }
  fo4::test::end_record(out, loc);
}
std::vector<std::byte> event_fixture() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto locs = fo4::test::begin_group(out, "LCTN", 0);
  write_location(out, k_loc_keyworded, true);
  write_location(out, k_loc_plain, false);
  fo4::test::end_group(out, locs);
  const auto lists = fo4::test::begin_group(out, "FLST", 0);
  const auto list = fo4::test::begin_record(out, "FLST", 0, k_loc_list);
  fo4::test::write_subrecord(out, "EDID", std::string_view("List\0", 5));
  fo4::test::ByteWriter entry;
  entry.u32(k_loc_keyworded);
  fo4::test::write_subrecord(out, "LNAM", entry.bytes);
  fo4::test::end_record(out, list);
  fo4::test::end_group(out, lists);
  const auto perks = fo4::test::begin_group(out, "PERK", 0);
  write_perk(out, k_ev_is_id, {event_row(k_event_get_is_id, k_member_location, k_equal, 1.0f, k_loc_keyworded)});
  write_perk(out, k_ev_in_list, {event_row(k_event_is_in_list, k_member_location, k_equal, 1.0f, k_loc_list)});
  write_perk(out, k_ev_value_at_least, {event_row(k_event_get_value, k_member_value, k_greater_equal, 5.0f)});
  write_perk(out, k_ev_value_not, {event_row(k_event_get_value, k_member_value, k_not_equal, 3.0f)});
  write_perk(out, k_ev_value_less, {event_row(k_event_get_value, k_member_value, k_less, 5.0f)});
  write_perk(out, k_ev_keyword, {event_row(k_event_has_keyword, k_member_location, k_equal, 1.0f, k_keyword)});
  write_perk(out, k_ev_keyword_ref, {event_row(k_event_has_keyword, k_member_reference, k_equal, 1.0f, k_keyword)});
  write_perk(out, k_ev_item_value, {event_row(k_event_get_item_value, k_member_value, k_greater_equal, 1.0f)});
  fo4::test::end_group(out, perks);
  return out.bytes;
}

struct Seen {
  int fact = 0;
  std::uint32_t run_on = 0, reference_id = 0, form_id = 0;
  std::string reference_plugin, form_plugin;
  std::int32_t integer = 0;
};
struct Fake {
  std::function<bool(const radicle_condition_query&, double&)> answer = [](const radicle_condition_query&, double&) { return false; };
  std::function<bool(const radicle_condition_query&, radicle_form_key&, double&)> member =
      [](const radicle_condition_query&, radicle_form_key&, double&) { return false; };
  std::vector<Seen> seen;
  void record(const radicle_condition_query& q) {
    Seen s{q.fact, q.run_on, q.reference.plugin ? q.reference.local_id : 0u, q.form.plugin ? q.form.local_id : 0u,
           q.reference.plugin ? q.reference.plugin : "", q.form.plugin ? q.form.plugin : "", q.integer};
    seen.push_back(std::move(s));
  }
  static std::int32_t thunk(void* u, const radicle_condition_query* q, double* out) {
    auto& self = *static_cast<Fake*>(u);
    self.record(*q);
    return self.answer(*q, *out) ? 1 : 0;
  }
  static std::int32_t member_thunk(void* u, const radicle_condition_query* q, radicle_form_key* out_form, double* out) {
    auto& self = *static_cast<Fake*>(u);
    self.record(*q);
    return self.member(*q, *out_form, *out) ? 1 : 0;
  }
  radicle_condition_live_state state() { return {sizeof(radicle_condition_live_state), this, &Fake::thunk}; }
  radicle_condition_event_state events() { return {sizeof(radicle_condition_event_state), this, &Fake::member_thunk}; }
};

class ConditionLiveEvents : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_condition_events_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    const auto path = root_ / kPlugin;
    const auto bytes = event_fixture();
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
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
  radicle_condition_result evaluate(std::uint32_t local, Fake& fake, bool with_events = true) {
    const auto* rec = record(local);
    const radicle_condition_list* list = nullptr;
    EXPECT_EQ(radicle_record_conditions(env_.get(), rec, nullptr, &list), RADICLE_STATUS_OK);
    const auto live = fake.state();
    const auto ev = fake.events();
    radicle_condition_result result{};
    const auto status = with_events
        ? radicle_conditions_evaluate_live_with_events(env_.get(), rec, list->rows, list->count, &live, &ev, &result)
        : radicle_conditions_evaluate_live(env_.get(), rec, list->rows, list->count, &live, &result);
    EXPECT_EQ(status, RADICLE_STATUS_OK);
    radicle_condition_list_free(list);
    return result;
  }
  std::filesystem::path root_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};

auto member_form(std::uint32_t local) {
  return [local](const radicle_condition_query&, radicle_form_key& out_form, double&) {
    out_form = radicle_form_key{kPlugin, local};
    return true;
  };
}
auto member_number(double value) {
  return [value](const radicle_condition_query&, radicle_form_key&, double& out) {
    out = value;
    return true;
  };
}
TEST_F(ConditionLiveEvents, EventGetIsIdComparesTheMemberFormWithTheDataForm) {
  Fake fake;
  fake.member = member_form(k_loc_keyworded);
  EXPECT_EQ(evaluate(k_ev_is_id, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 1u);
  EXPECT_EQ(fake.seen[0].fact, RADICLE_CONDITION_FACT_EVENT_MEMBER);
  EXPECT_EQ(fake.seen[0].integer, static_cast<std::int32_t>(k_member_location));
  EXPECT_TRUE(fake.seen[0].form_plugin.empty());
  fake.member = member_form(k_loc_plain);
  EXPECT_EQ(evaluate(k_ev_is_id, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  fake.member = member_form(k_missing_ref);
  EXPECT_EQ(evaluate(k_ev_is_id, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
}
TEST_F(ConditionLiveEvents, EventIsInListLooksTheMemberFormUpInTheListRecord) {
  Fake fake;
  fake.member = member_form(k_loc_keyworded);
  EXPECT_EQ(evaluate(k_ev_in_list, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  fake.member = member_form(k_loc_plain);
  EXPECT_EQ(evaluate(k_ev_in_list, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  fake.member = member_form(k_missing_ref);
  EXPECT_EQ(evaluate(k_ev_in_list, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLiveEvents, EventGetValueComparesTheHostNumberWithEachOperator) {
  Fake fake;
  fake.member = member_number(5.0);
  EXPECT_EQ(evaluate(k_ev_value_at_least, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  EXPECT_EQ(evaluate(k_ev_value_not, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  EXPECT_EQ(evaluate(k_ev_value_less, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  ASSERT_EQ(fake.seen.size(), 3u);
  EXPECT_EQ(fake.seen[0].integer, static_cast<std::int32_t>(k_member_value));
  fake.member = member_number(3.0);
  EXPECT_EQ(evaluate(k_ev_value_at_least, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  EXPECT_EQ(evaluate(k_ev_value_not, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
  EXPECT_EQ(evaluate(k_ev_value_less, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
}
TEST_F(ConditionLiveEvents, EventKeywordOnALocationReadsTheRecordAndNeverAsksTheHost) {
  Fake fake;
  fake.member = member_form(k_loc_keyworded);
  EXPECT_EQ(evaluate(k_ev_keyword, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  EXPECT_EQ(fake.seen.size(), 1u);
  fake.member = member_form(k_loc_plain);
  EXPECT_EQ(evaluate(k_ev_keyword, fake).verdict, RADICLE_CONDITION_VERDICT_FALSE);
}
TEST_F(ConditionLiveEvents, EventKeywordOnAReferenceWithoutARecordAsksTheHostHasKeyword) {
  Fake fake;
  fake.member = member_form(k_missing_ref);
  fake.answer = [](const radicle_condition_query& q, double& out) {
    out = 1.0;
    return q.fact == RADICLE_CONDITION_FACT_HAS_KEYWORD;
  };
  EXPECT_EQ(evaluate(k_ev_keyword_ref, fake).verdict, RADICLE_CONDITION_VERDICT_TRUE);
  ASSERT_EQ(fake.seen.size(), 2u);
  EXPECT_EQ(fake.seen[1].fact, RADICLE_CONDITION_FACT_HAS_KEYWORD);
  EXPECT_EQ(fake.seen[1].run_on, 2u);
  EXPECT_EQ(fake.seen[1].reference_plugin, kPlugin);
  EXPECT_EQ(fake.seen[1].reference_id, k_missing_ref);
  EXPECT_EQ(fake.seen[1].form_id, k_keyword);
  fake.answer = [](const radicle_condition_query&, double&) { return false; };
  EXPECT_EQ(evaluate(k_ev_keyword_ref, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLiveEvents, EventDataIsUnknownWithoutAHostAnswerOrWithTheWrongKindOfAnswer) {
  Fake none;
  for (const auto id : {k_ev_is_id, k_ev_in_list, k_ev_value_at_least, k_ev_keyword, k_ev_keyword_ref}) {
    EXPECT_EQ(evaluate(id, none).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE) << id;
  }
  Fake number;
  number.member = member_number(1.0);
  for (const auto id : {k_ev_is_id, k_ev_in_list, k_ev_keyword}) {
    EXPECT_EQ(evaluate(id, number).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE) << id;
  }
  Fake form;
  form.member = member_form(k_loc_keyworded);
  EXPECT_EQ(evaluate(k_ev_value_at_least, form).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  Fake nan;
  nan.member = member_number(std::numeric_limits<double>::quiet_NaN());
  EXPECT_EQ(evaluate(k_ev_value_at_least, nan).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
}
TEST_F(ConditionLiveEvents, EventItemValueIsNeverAskedOfTheHost) {
  Fake fake;
  fake.member = member_number(9.0);
  EXPECT_EQ(evaluate(k_ev_item_value, fake).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(fake.seen.empty());
}
TEST_F(ConditionLiveEvents, EventRowsAreUnknownAndUnaskedThroughTheExportsWithoutEvents) {
  Fake fake;
  fake.answer = [](const radicle_condition_query&, double& out) { out = 5.0; return true; };
  fake.member = member_number(5.0);
  EXPECT_EQ(evaluate(k_ev_value_at_least, fake, false).verdict, RADICLE_CONDITION_VERDICT_UNEVALUABLE);
  EXPECT_TRUE(fake.seen.empty());
}
TEST_F(ConditionLiveEvents, EventExportsRefuseAMissingOrShortEventState) {
  Fake fake;
  const auto live = fake.state();
  radicle_condition_result result{};
  const auto* rec = record(k_ev_value_at_least);
  EXPECT_EQ(radicle_conditions_evaluate_live_with_events(env_.get(), rec, nullptr, 0, &live, nullptr, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  auto short_state = fake.events();
  short_state.struct_size = sizeof(short_state) - 1;
  EXPECT_EQ(radicle_conditions_evaluate_live_with_events(env_.get(), rec, nullptr, 0, &live, &short_state, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  auto no_member = fake.events();
  no_member.member = nullptr;
  EXPECT_EQ(radicle_condition_live_values_with_events(env_.get(), rec, nullptr, 0, &live, &no_member, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace
}  // namespace sec_test_condition_events
