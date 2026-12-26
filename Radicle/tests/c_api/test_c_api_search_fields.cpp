#include "c_api_test_common.hpp"
#include "byte_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_filtered.h"
#include "fo4/c_api_search.h"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include <initializer_list>
#include <nlohmann/json.hpp>

namespace part_test_c_api_search {
namespace {

struct Sub {
  std::string signature;
  std::string data;
};

struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<Sub> subs;
};

std::string zstr(const std::string& text) {
  return text + std::string(1, '\0');
}

std::vector<std::byte> make_plugin(const std::vector<Rec>& records,
                                   const std::vector<std::string>& masters,
                                   std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(flags, 1.0f, masters);
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", zstr(spec.editor_id));
    for (const auto& sub : spec.subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::string write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return path.string();
}

bool has_row(char** rows, size_t count, const std::string& expected) {
  for (size_t i = 0; i < count; ++i) {
    if (std::string(rows[i]) == expected) return true;
  }
  return false;
}

struct Fixture {
  std::filesystem::path root;
  std::string base;
  std::string patch;
  radicle_env* env{nullptr};

  Fixture() {
    root = std::filesystem::temp_directory_path() /
           ("radicle_c_search_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    base = write_file(root / "Base.esm",
                      make_plugin({
                                      {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Widget")}, {"FULL", zstr("Shiny Gadget")}}},
                                      {"KYWD", 0x801, "KwPlain", {{"DNAM", zstr("Plain text")}}},
                                      {"MISC", 0x802, "MiscBolt", {}},
                                  },
                                  {}));
    patch = write_file(root / "Patch.esp",
                       make_plugin({
                                       {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Widget v2")}}},
                                   },
                                   {"Base.esm"}));
    const char* paths[] = {base.c_str(), patch.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  }

  ~Fixture() {
    radicle_env_destroy(env);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
  }
};

}  // namespace

TEST(CApiSearch, DefaultQueryListsEveryVersionWithPluginIndex) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  radicle_record_search query{};
  char** rows = nullptr;
  size_t count = 0;
  int32_t truncated = -1;
  ASSERT_EQ(radicle_env_search_records(fixture.env, &query, &rows, &count, &truncated), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 4u);
  EXPECT_EQ(truncated, 0);
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tKYWD\t0\tKwWidget"));
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tKYWD\t1\tKwWidget"));
  EXPECT_TRUE(has_row(rows, count, "000802:Base.esm\tMISC\t0\tMiscBolt"));
  radicle_free_string_array(rows, count);
}

TEST(CApiSearch, FieldValueAndFormIdFiltersCombine) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  radicle_record_search query{};
  query.field_value = "hello";
  query.form_id = "00000800";
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_search_records(fixture.env, &query, &rows, &count, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tKYWD\t0\tKwWidget"));
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tKYWD\t1\tKwWidget"));
  radicle_free_string_array(rows, count);
}

TEST(CApiSearch, ConflictMaskSelectsSingleVersionRecords) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  radicle_record_search query{};
  query.conflict_category_mask = RADICLE_CONFLICT_BIT_ONLY_ONE;
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_search_records(fixture.env, &query, &rows, &count, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_TRUE(has_row(rows, count, "000801:Base.esm\tKYWD\t0\tKwPlain"));
  EXPECT_TRUE(has_row(rows, count, "000802:Base.esm\tMISC\t0\tMiscBolt"));
  radicle_free_string_array(rows, count);
}

TEST(CApiSearch, FilterSearchesByRegexPluginAndOffset) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  radicle_record_filter filter{};
  filter.search.text = "^kw(widget|plain)$";
  filter.text_is_regex = 1;
  const char* plugins[] = {"base.esm"};
  filter.plugins = plugins;
  filter.plugin_count = 1;
  filter.offset = 1;
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_filter_records(fixture.env, &filter, nullptr, &rows, &count, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  EXPECT_TRUE(has_row(rows, count, "000801:Base.esm\tKYWD\t0\tKwPlain"));
  radicle_free_string_array(rows, count);

  filter.search.text = "(";
  EXPECT_EQ(radicle_env_filter_records(fixture.env, &filter, nullptr, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  filter.search.text = nullptr;
  const char* roles[] = {"nope"};
  filter.conflict_roles = roles;
  filter.conflict_role_count = 1;
  EXPECT_EQ(radicle_env_filter_records(fixture.env, &filter, nullptr, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSearch, LimitTruncatesAndReports) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  radicle_record_search query{};
  query.limit = 1;
  char** rows = nullptr;
  size_t count = 0;
  int32_t truncated = 0;
  ASSERT_EQ(radicle_env_search_records(fixture.env, &query, &rows, &count, &truncated), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  EXPECT_EQ(truncated, 1);
  radicle_free_string_array(rows, count);
}

TEST(CApiSearch, InvalidQueriesAreRejected) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  char** rows = nullptr;
  size_t count = 0;

  radicle_record_search bad_signature{};
  const char* signatures[] = {"KY"};
  bad_signature.signatures = signatures;
  bad_signature.signature_count = 1;
  EXPECT_EQ(radicle_env_search_records(fixture.env, &bad_signature, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_record_search bad_mask{};
  bad_mask.conflict_category_mask = 1u << 20;
  EXPECT_EQ(radicle_env_search_records(fixture.env, &bad_mask, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_record_search bad_pattern{};
  const std::string long_pattern(129, '*');
  bad_pattern.editor_id_pattern = long_pattern.c_str();
  EXPECT_EQ(radicle_env_search_records(fixture.env, &bad_pattern, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_record_search bad_form_id{};
  bad_form_id.form_id = "not-hex";
  EXPECT_EQ(radicle_env_search_records(fixture.env, &bad_form_id, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_env_search_records(nullptr, &bad_form_id, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSearch, EightDigitFormIdFollowsTheRuntimeLoadOrderAroundLightPlugins) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  const auto light = write_file(fixture.root / "Light.esl", make_plugin({{"MISC", 0x801, "LightMisc", {}}}, {}));
  const auto later = write_file(fixture.root / "Later.esp", make_plugin({{"MISC", 0x803, "LaterMisc", {}}}, {}));
  const char* paths[] = {fixture.base.c_str(), light.c_str(), later.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 3, &env), RADICLE_STATUS_OK);
  ASSERT_NE(env, nullptr);

  const auto count_for = [&](const char* form_id, const char* text) {
    radicle_record_search query{};
    query.form_id = form_id;
    query.text = text;
    char** rows = nullptr;
    size_t count = 0;
    EXPECT_EQ(radicle_env_search_records(env, &query, &rows, &count, nullptr), RADICLE_STATUS_OK);
    radicle_free_string_array(rows, count);
    return count;
  };
  EXPECT_EQ(count_for("01000803", nullptr), 1u);
  EXPECT_EQ(count_for("FE000801", nullptr), 1u);
  EXPECT_EQ(count_for("FE001801", nullptr), 0u);
  EXPECT_EQ(count_for("02000803", nullptr), 0u);
  EXPECT_EQ(count_for(nullptr, "shiny"), 1u);
  radicle_env_destroy(env);
}

TEST(CApiSearch, LocalizedDisplayNameResolvesThroughLoadedStringTables) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  const auto localized = write_file(
      fixture.root / "Loc.esm",
      make_plugin({{"MISC", 0x800, "LocBlade", {{"FULL", std::string("\x07\x00\x00\x00", 4)}}}}, {}, 0x80));
  fo4::localization::LocalizedStringTable table;
  const std::string name = "Gleaming Blade";
  table.entries.push_back({7, {reinterpret_cast<const std::byte*>(name.data()),
                               reinterpret_cast<const std::byte*>(name.data()) + name.size()}});
  fo4::localization::write_string_table_file(table, fixture.root / "Loc_en.STRINGS");

  const char* paths[] = {fixture.base.c_str(), localized.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_strings* strings = nullptr;
  ASSERT_EQ(radicle_strings_load_with_assets(env, fixture.root.string().c_str(), "en", nullptr, &strings), RADICLE_STATUS_OK)
      << radicle_last_error();

  const auto count_for = [&](const radicle_strings* tables, bool general) {
    radicle_record_search query{};
    (general ? query.text : query.display_name) = "gleaming";
    char** rows = nullptr;
    size_t count = 0;
    EXPECT_EQ(radicle_env_search_records_with_strings(env, &query, tables, &rows, &count, nullptr),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    radicle_free_string_array(rows, count);
    return count;
  };
  EXPECT_EQ(count_for(strings, false), 1u) << "display_name filter missed a localized FULL";
  EXPECT_EQ(count_for(strings, true), 1u) << "general text filter missed a localized FULL";
  EXPECT_EQ(count_for(nullptr, false), 0u);

  radicle_record_search query{};
  char** rows = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_env_search_records_with_strings(fixture.env, &query, strings, &rows, &count, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT)
      << "string tables of another environment were accepted";

  radicle_strings_destroy(strings);
  radicle_env_destroy(env);
}

TEST(CApiSearch, DiffExportsChangedAndRemovedRecords) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_diff_plugins(fixture.env, "Base.esm", "Patch.esp", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);
  EXPECT_TRUE(has_row(rows, count, "000800:Base.esm\tchanged\tKYWD\t0\t0\tDNAM,FULL"));
  EXPECT_TRUE(has_row(rows, count, "000801:Base.esm\tremoved\tKYWD\t0\t0\t"));
  EXPECT_TRUE(has_row(rows, count, "000802:Base.esm\tremoved\tMISC\t0\t0\t"));
  radicle_free_string_array(rows, count);
}

TEST(CApiSearch, DiffOfAPluginThatAddsAMasterHasNoTes4Row) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  const auto adds = write_file(fixture.root / "Adds.esp",
                               make_plugin({
                                   {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Widget")}, {"FULL", zstr("Shiny Gadget")}}},
                               },
                               {"Base.esm"}));
  const char* paths[] = {fixture.base.c_str(), adds.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  ASSERT_NE(env, nullptr);
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_diff_plugins(env, "Base.esm", "Adds.esp", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_TRUE(has_row(rows, count, "000801:Base.esm\tremoved\tKYWD\t0\t0\t"));
  EXPECT_TRUE(has_row(rows, count, "000802:Base.esm\tremoved\tMISC\t0\t0\t"));
  for (size_t i = 0; i < count; ++i) {
    EXPECT_EQ(std::string(rows[i]).find("\tTES4\t"), std::string::npos);
  }
  radicle_free_string_array(rows, count);
  radicle_env_destroy(env);
}

TEST(CApiSearch, DiffOfAPluginWithItselfIsEmpty) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_diff_plugins(fixture.env, "Base.esm", "Base.esm", &rows, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(rows, nullptr);
}

TEST(CApiSearch, DiffRejectsUnknownPlugin) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  char** rows = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_env_diff_plugins(fixture.env, "Base.esm", "Missing.esp", &rows, &count),
            RADICLE_STATUS_NOT_FOUND);
}
TEST(CApiSearch, FindTextListsHitsAndStopsAtTheCancelledId) {
  Fixture fixture;
  ASSERT_NE(fixture.env, nullptr);
  const std::uint64_t cancelled_through = 5;
  const auto find = [&](const char* text, size_t limit, std::uint64_t search_id) {
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_env_find_text(fixture.env, text, limit, nullptr, nullptr, &cancelled_through, search_id, &bytes,
                                    &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const std::string reply(reinterpret_cast<const char*>(bytes), size);
    radicle_free_bytes(bytes);
    return nlohmann::json::parse(reply);
  };

  const auto all = find("kwwidget", 0, 0);
  ASSERT_EQ(all["Hits"].size(), 2u);
  EXPECT_EQ(all["Hits"][0]["FormKey"], "000800:Base.esm");
  EXPECT_EQ(all["Hits"][0]["EditorID"], "KwWidget");
  EXPECT_EQ(all["Hits"][0]["Type"], "KYWD");
  EXPECT_EQ(all["Hits"][0]["Field"], "EditorID");
  EXPECT_EQ(all["Hits"][0]["Excerpt"], "KwWidget");
  EXPECT_EQ(all["Hits"][1]["Plugin"], "Patch.esp");
  EXPECT_FALSE(all["Truncated"].get<bool>());

  EXPECT_TRUE(find("kwwidget", 1, 0)["Truncated"].get<bool>());

  const auto cancelled = find("kwwidget", 0, 5);
  EXPECT_TRUE(cancelled["Cancelled"].get<bool>());
  EXPECT_TRUE(cancelled["Hits"].empty());
  EXPECT_FALSE(find("kwwidget", 0, 6)["Cancelled"].get<bool>());

  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_env_find_text(fixture.env, "", 0, nullptr, nullptr, nullptr, 0, &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_find_text(fixture.env, std::string(257, 'a').c_str(), 0, nullptr, nullptr, nullptr, 0, &bytes,
                                  &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}

}  // namespace part_test_c_api_search

namespace part_test_c_api_fields {
namespace {

constexpr std::uint32_t k_flst = 0x01000810;
constexpr std::uint32_t k_refr = 0x01000820;
constexpr std::uint32_t k_expl = 0x01000830;
constexpr std::uint32_t k_race = 0x01000840;

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

using fo4::test::zstr;

void add_record(fo4::test::ByteWriter& out,
                std::string_view signature,
                std::uint32_t form_id,
                const std::vector<std::pair<std::string, std::vector<std::byte>>>& subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}

std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(5);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view("Master.esm\0", 11));
  fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  fo4::test::end_record(out, tes4);

  add_record(out, "FLST", k_flst, {{"EDID", zstr("List")}, {"LNAM", words({0x801})}, {"LNAM", words({0x802})}});
  add_record(out, "REFR", k_refr, {{"XHLT", words({50})}});
  std::vector<std::byte> data(84, std::byte{0});
  data[0] = std::byte{0x01};
  data[1] = std::byte{0x08};
  add_record(out, "EXPL", k_expl, {{"DATA", data}});
  add_record(out, "RACE", k_race,
             {{"RPRM", words({0x801})}, {"NAME", zstr("Hand")}, {"NAME", zstr("Foot")}, {"HNAM", zstr("hair.dds")}});
  return out.bytes;
}

class CApiFields : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_c_fields_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Fields.esp";
    const auto bytes = make_plugin();
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    ASSERT_EQ(radicle_plugin_read_file(path_.string().c_str(), &plugin_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  void TearDown() override {
    radicle_plugin_destroy(plugin_);
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  static radicle_form_key key(std::uint32_t form_id) { return {"Fields.esp", form_id & 0xFFFFFF}; }

  fo4::Plugin saved() {
    const auto out = root_ / "Saved.esp";
    EXPECT_EQ(radicle_plugin_write_file(plugin_, out.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    return fo4::read_plugin_file(out);
  }

  static std::vector<std::vector<std::byte>> subs(const fo4::Plugin& plugin, std::uint32_t form_id, std::string_view sig) {
    std::vector<std::vector<std::byte>> out;
    const auto* record = fo4::find_record(plugin, fo4::FormKey{plugin.key, fo4::LocalFormId{form_id & 0xFFFFFF}});
    if (record == nullptr) return out;
    for (const auto& sub : record->subrecords) {
      if (sub.signature.to_string() == sig) out.push_back(sub.data);
    }
    return out;
  }

  std::filesystem::path root_;
  std::filesystem::path path_;
  radicle_plugin* plugin_{nullptr};
};

}

TEST_F(CApiFields, ScalarExportsMapStatusesAndSurviveSaveReload) {
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "75"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "80"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "80"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_expl), "EXPL\\Damage", 0, "40"), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 1, "80"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\Scale", 0, "1.5"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(0x999), "REFR\\Scale", 0, "1.5"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(0x999), "REFR\\Scale", 0, "1.5"), RADICLE_STATUS_NOT_FOUND);

  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\Nope", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_expl), "REFR\\HealthPercent", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "abc"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "150"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_race), "RACE\\BipedObjectNames", 0, "x"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(nullptr, key(k_refr), "REFR\\HealthPercent", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, {nullptr, 1}, "REFR\\HealthPercent", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), nullptr, 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\HealthPercent", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin_, key(k_refr), "REFR\\Nope", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto reloaded = saved();
  EXPECT_EQ(subs(reloaded, k_refr, "XHLT").at(0), words({80}));
  const auto damage = subs(reloaded, k_expl, "DATA").at(0);
  ASSERT_EQ(damage.size(), 84u);
  EXPECT_EQ(damage[28], std::byte{0x00});
  EXPECT_EQ(damage[29], std::byte{0x00});
  EXPECT_EQ(damage[30], std::byte{0x20});
  EXPECT_EQ(damage[31], std::byte{0x42});
}

TEST_F(CApiFields, FormLinkExportMapsStatusesAndSurvivesSaveReload) {
  const radicle_form_key target{"Master.esm", 0x900};
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 0, &target), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 0, &target), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Sound1", 0, nullptr), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 1, &target), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(0x999), "EXPL\\Light", 0, &target), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Nope", 0, &target), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_refr), "EXPL\\Light", 0, &target), RADICLE_STATUS_INVALID_ARGUMENT);

  const radicle_form_key unknown_master{"Other.esm", 0x900};
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_form_key bad_key{nullptr, 0x900};
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 0, &bad_key), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto local_wrong_type = key(k_flst);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), "EXPL\\Light", 0, &local_wrong_type), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(nullptr, key(k_expl), "EXPL\\Light", 0, &target), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin_, key(k_expl), nullptr, 0, &target), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto reloaded = saved();
  const auto data = subs(reloaded, k_expl, "DATA").at(0);
  EXPECT_EQ(data[0], std::byte{0x00});
  EXPECT_EQ(data[1], std::byte{0x09});
  EXPECT_EQ(data[4], std::byte{0});
  EXPECT_EQ(data[5], std::byte{0});
}

TEST_F(CApiFields, StringExportMapsStatusesAndSurvivesSaveReload) {
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\BipedObjectNames", 1, "Torso"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\BipedObjectNames", 1, "Torso"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\HairColorLookupTexture", 0, "new.dds"), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\BipedObjectNames", 2, "x"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\HairColorExtendedLookupTexture", 0, "x"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(0x999), "RACE\\BipedObjectNames", 0, "x"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\Nope", 0, "x"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_refr), "RACE\\BipedObjectNames", 0, "x"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_refr), "REFR\\HealthPercent", 0, "x"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\BipedObjectNames", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(nullptr, key(k_race), "RACE\\BipedObjectNames", 0, "x"), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto reloaded = saved();
  const auto names = subs(reloaded, k_race, "NAME");
  ASSERT_EQ(names.size(), 2u);
  EXPECT_EQ(names[0], zstr("Hand"));
  EXPECT_EQ(names[1], zstr("Torso"));
  EXPECT_EQ(subs(reloaded, k_race, "HNAM").at(0), zstr("new.dds"));
}

TEST_F(CApiFields, StringExportConvertsUtf8ToWindows1252LikeEditorIds) {
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\HairColorLookupTexture", 0, "caf\xC3\xA9\xE2\x82\xAC"),
            RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\HairColorLookupTexture", 0, "\xC4\x80"),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin_, key(k_race), "RACE\\HairColorLookupTexture", 0, "\xFF"),
            RADICLE_STATUS_INVALID_ARGUMENT);
  const auto reloaded = saved();
  std::vector<std::byte> expected;
  for (const int ch : std::initializer_list<int>{'c', 'a', 'f', 0xE9, 0x80, 0}) expected.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  EXPECT_EQ(subs(reloaded, k_race, "HNAM").at(0), expected);
}

TEST_F(CApiFields, FieldCountReportsOccurrencesAndMapsStatuses) {
  size_t count = 99;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_race), "RACE\\BipedObjectNames", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_expl), "EXPL\\Light", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_refr), "REFR\\Scale", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_race), "RACE\\MalePresets", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);

  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(0x999), "REFR\\Scale", &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_refr), "REFR\\Nope", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_refr), "EXPL\\Force", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_refr), "REFR\\Scale", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_record_field_count(nullptr, key(k_refr), "REFR\\Scale", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin_, key(k_refr), nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiFields, FormLinkListExportsEditByPathAndSurviveSaveReload) {
  size_t count = 0;
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "FLST\\Items", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);

  const radicle_form_key added{"Master.esm", 0x900};
  const radicle_form_key replacement{"Master.esm", 0x901};
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin_, key(k_flst), "FLST\\Items", 1, &added), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_flst), "FLST\\Items", 2, &replacement), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_flst), "FLST\\Items", 2, &replacement), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "FLST\\Items", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 3u);

  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin_, key(k_flst), "FLST\\Items", 9, &added), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_flst), "FLST\\Items", 9, &added), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_formlink_list_remove(plugin_, key(k_flst), "FLST\\Items", 9), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin_, key(k_flst), "FLST\\Items", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_flst), "FLST\\Items", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  const radicle_form_key unknown_master{"Other.esm", 0x900};
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin_, key(k_flst), "FLST\\Items", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_flst), "FLST\\Items", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_refr), "FLST\\Items", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(0x999), "FLST\\Items", &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "FLST\\Nope", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "nonsense", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "FLST\\Items", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_remove(plugin_, key(k_refr), "FLST\\Items", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_clear(plugin_, key(k_refr), "FLST\\Items"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_formlink_list_clear(plugin_, key(0x999), "FLST\\Items"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_formlink_list_clear(nullptr, key(k_flst), "FLST\\Items"), RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_plugin_formlink_list_remove(plugin_, key(k_flst), "FLST\\Items", 0), RADICLE_STATUS_OK);

  const auto after_edit = saved();
  const auto items = subs(after_edit, k_flst, "LNAM");
  ASSERT_EQ(items.size(), 2u);
  EXPECT_EQ(items[0], words({0x900}));
  EXPECT_EQ(items[1], words({0x901}));

  EXPECT_EQ(radicle_plugin_formlink_list_clear(plugin_, key(k_flst), "FLST\\Items"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_clear(plugin_, key(k_flst), "FLST\\Items"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_flst), "FLST\\Items", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_TRUE(subs(saved(), k_flst, "LNAM").empty());
}

TEST_F(CApiFields, NullableListsAcceptNullElements) {
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin_, key(k_race), "RACE\\MalePresets", 1, nullptr), RADICLE_STATUS_OK);
  size_t count = 0;
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin_, key(k_race), "RACE\\MalePresets", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_plugin_formlink_list_set(plugin_, key(k_race), "RACE\\MalePresets", 0, nullptr), RADICLE_STATUS_OK);

  const auto reloaded = saved();
  const auto presets = subs(reloaded, k_race, "RPRM");
  ASSERT_EQ(presets.size(), 2u);
  EXPECT_EQ(presets[0], words({0}));
  EXPECT_EQ(presets[1], words({0}));
}
}  // namespace part_test_c_api_fields
