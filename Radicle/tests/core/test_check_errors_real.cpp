#include "core_real_common.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/preflight.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"
#include "real_sample_plugin.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"
#include <iostream>
#include <sstream>
#include "env_bench/env_bench.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/record_constraints.hpp"
#include <chrono>
#include <cstdio>
namespace sec_test_check_errors_real {
namespace {
std::uint64_t fnv1a(std::string_view text, std::uint64_t hash = 1469598103934665603ull) {
  for (const unsigned char c : text) {
    hash ^= c;
    hash *= 1099511628211ull;
  }
  return hash;
}
std::string canonical_row(const fo4::CheckFinding& finding) {
  std::string row{fo4::check_code_name(finding.code)};
  row += '|';
  row += fo4::check_severity_name(finding.severity);
  row += '|';
  row += finding.plugin.filename();
  row += '|';
  row += finding.record.to_string();
  row += '|';
  row += finding.subrecord.to_string();
  row += '|';
  row += std::to_string(finding.offset);
  row += '|';
  row += finding.target.to_string();
  row += '|';
  row += finding.message;
  row += '|';
  row += finding.detail;
  return row;
}
std::string hex_u64(std::uint64_t value) {
  std::ostringstream out;
  out << std::hex << value;
  return out.str();
}
}  // namespace
TEST(CheckErrorsReal, DlcSampleDiagnosticsAreDeterministic) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const auto path = std::filesystem::path(dir) / "DLCRobot.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "DLCRobot.esm is not installed";
  record_game_build(detect_game_build(dir));
  const auto master = fo4::read_plugin_file(path);
  std::size_t selected = 0;
  const auto sample = fo4::test::make_sample(master, [&](const fo4::Record&) {
    return selected++ < 64;
  }, 0);
  ASSERT_GT(fo4::collect_records(sample).size(), 0u);
  const std::vector<const fo4::Plugin*> load_order{&sample};
  const auto rows_of = [](const std::vector<fo4::CheckFinding>& findings) {
    std::vector<std::string> rows;
    for (const auto& finding : findings) rows.push_back(canonical_row(finding));
    std::sort(rows.begin(), rows.end());
    return rows;
  };
  EXPECT_EQ(rows_of(fo4::check_load_order(load_order)), rows_of(fo4::check_load_order(load_order)));
}
TEST(CheckErrorsReal, FullLoadOrderDiagnosticRunIsDeterministic) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir{dir};
  record_game_build(detect_game_build(data_dir));
  const std::vector<std::string> official(fo4::test::kOfficialMasters.begin(), fo4::test::kOfficialMasters.end());
  const auto installed = installed_master_and_cc_plugins(data_dir);
  std::vector<std::string> names;
  for (const auto& name : official) {
    if (std::find(installed.begin(), installed.end(), name) != installed.end()) names.push_back(name);
  }
  const std::size_t official_count = names.size();
  for (const auto& name : installed) {
    if (std::find(official.begin(), official.end(), name) == official.end()) names.push_back(name);
  }
  // Manifest order must be stable: keep master priority, sort the tail.
  std::sort(names.begin() + static_cast<std::ptrdiff_t>(official_count), names.end());
  if (names.empty()) {
    GTEST_SKIP() << "no official masters in FO4_DATA_DIR";
  }
  std::vector<fo4::Plugin> plugins;
  plugins.reserve(names.size());
  for (const auto& name : names) plugins.push_back(fo4::read_plugin_file(data_dir / name));
  std::vector<const fo4::Plugin*> load_order;
  load_order.reserve(plugins.size());
  for (const auto& plugin : plugins) load_order.push_back(&plugin);
  const auto first = fo4::check_load_order(load_order);
  const auto second = fo4::check_load_order(load_order);
  const auto manifest_of = [](const std::vector<fo4::CheckFinding>& findings) {
    std::vector<std::string> rows;
    rows.reserve(findings.size());
    for (const auto& finding : findings) rows.push_back(canonical_row(finding));
    std::sort(rows.begin(), rows.end());
    std::uint64_t hash = 1469598103934665603ull;
    for (const auto& row : rows) {
      hash = fnv1a(row, hash);
      hash = fnv1a(std::string_view{"\n"}, hash);
    }
    return std::make_pair(rows, hash);
  };
  const auto [rows, hash] = manifest_of(first);
  const auto [repeat_rows, repeat_hash] = manifest_of(second);
  EXPECT_EQ(repeat_rows, rows);
  EXPECT_EQ(repeat_hash, hash);
  std::map<std::string, std::size_t> per_code;
  std::size_t errors = 0;
  for (const auto& row : rows) per_code[row.substr(0, row.find('|'))]++;
  for (const auto& finding : first) {
    if (finding.severity == fo4::CheckSeverity::error) ++errors;
  }
  // Invariant: the new record-list checks must not fire on the official masters.
  // Requires: Creation Club files are excluded as third-party files may carry real defects.
  const auto official_end =
      names.begin() + static_cast<std::ptrdiff_t>(official_count);
  std::vector<std::string> unexpected;
  for (const auto& finding : first) {
    if (finding.code != fo4::CheckCode::schema_preflight) continue;
    if (!fo4::schema::is_record_list_invariant(finding.detail)) continue;
    if (std::find(names.begin(), official_end, finding.plugin.filename()) == official_end) continue;
    unexpected.push_back(canonical_row(finding));
  }
  for (const auto& row : unexpected) ADD_FAILURE() << row;
  EXPECT_TRUE(unexpected.empty());
  std::cout << "CheckErrorsReal plugins=" << names.size() << " findings=" << rows.size()
            << " errors=" << errors << " manifest=" << hex_u64(hash) << "\n";
  for (const auto& [code, count] : per_code) {
    std::cout << "  " << code << "=" << count << "\n";
  }
  testing::Test::RecordProperty("plugins", std::to_string(names.size()));
  testing::Test::RecordProperty("findings", std::to_string(rows.size()));
  testing::Test::RecordProperty("error_findings", std::to_string(errors));
  testing::Test::RecordProperty("manifest", hex_u64(hash));
  for (const auto& [code, count] : per_code) {
    testing::Test::RecordProperty(code, std::to_string(count));
  }
}
TEST(CheckErrorsReal, VanillaLoadOrderBaselineIsPinned) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir{dir};
  record_game_build(detect_game_build(data_dir));
  // Requires: pinned counts need the exact seven-master set; a partial install cannot pin anything.
  const std::vector<std::string> official(fo4::test::kOfficialMasters.begin(), fo4::test::kOfficialMasters.end());
  for (const auto& name : official) {
    if (!std::filesystem::exists(data_dir / name)) {
      GTEST_SKIP() << name << " not found";
    }
  }
  std::vector<fo4::Plugin> plugins;
  plugins.reserve(official.size());
  for (const auto& name : official) plugins.push_back(fo4::read_plugin_file(data_dir / name));
  std::vector<const fo4::Plugin*> load_order;
  load_order.reserve(plugins.size());
  for (const auto& plugin : plugins) load_order.push_back(&plugin);
  const auto findings = fo4::check_load_order(load_order);
  const auto count_of = [&](fo4::CheckCode code) {
    return std::count_if(findings.begin(), findings.end(),
                         [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  };
  // Requires: invalid_master_index is printed, not pinned, because DLCRobot.esm XRFG links sit past its master table.
  // Requires: the only wrong_target_type is the one DLCNukaWorld XNDP link pinned below; any other fails.
  EXPECT_EQ(count_of(fo4::CheckCode::wrong_target_type), 1);
  const auto wrong_target = std::find_if(findings.begin(), findings.end(), [](const fo4::CheckFinding& finding) {
    return finding.code == fo4::CheckCode::wrong_target_type;
  });
  if (wrong_target != findings.end()) {
    EXPECT_EQ(wrong_target->plugin.filename(), "DLCNukaWorld.esm");
    EXPECT_EQ(wrong_target->record, fo4::FormKey::parse("001B9AE2:Fallout4.esm"));
    EXPECT_EQ(wrong_target->subrecord, fo4::Signature::from_string("XNDP"));
    EXPECT_EQ(wrong_target->target, fo4::FormKey::parse("04F4D3:DLCNukaWorld.esm"));
  }
  EXPECT_EQ(count_of(fo4::CheckCode::branch_starting_topic_not_dial), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::null_reference), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::none_reference), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::required_subrecord_missing), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::non_persistent_target), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::quest_owned_package), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::not_a_door_reference), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::alias_forced_none), 0);
  EXPECT_EQ(count_of(fo4::CheckCode::quest_not_in_story_manager), 0);
  // Requires: the seven INFO conditions on FLST 001954AE (two NPC_ entries among 21 voice-type entries) are the only shipped defect.
  EXPECT_EQ(count_of(fo4::CheckCode::flst_invalid_entry), 7);
  std::map<std::string, std::size_t> per_code;
  std::size_t errors = 0;
  for (const auto& finding : findings) {
    if (finding.severity == fo4::CheckSeverity::error) ++errors;
    ++per_code[std::string{fo4::check_code_name(finding.code)}];
  }
  std::cout << "VanillaBaseline plugins=7 findings=" << findings.size() << " errors=" << errors << "\n";
  for (const auto& [code, count] : per_code) {
    std::cout << "  " << code << "=" << count << "\n";
  }
}
}  // namespace sec_test_check_errors_real
namespace sec_test_env_bench_real {
TEST(EnvBenchRealData, LoadsOfficialMasters) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const std::filesystem::path data_dir = dir;
  record_game_build(detect_game_build(data_dir));
  const auto plugins = radicle_bench::default_masters(data_dir);
  if (plugins.empty()) GTEST_SKIP() << "no official masters found under " << data_dir.string();
  const auto result = radicle_bench::run_env_bench(data_dir, plugins);
  radicle_bench::print(std::cout, result);
  RecordProperty("plugins", std::to_string(result.plugin_count));
  RecordProperty("plugin_bytes", std::to_string(result.plugin_bytes));
  RecordProperty("records", std::to_string(result.record_count));
  RecordProperty("archives", std::to_string(result.archive_count));
  RecordProperty("rss_before_load_kb", std::to_string(result.rss_before_load_kb));
  RecordProperty("rss_after_load_kb", std::to_string(result.rss_after_load_kb));
  RecordProperty("peak_rss_kb", std::to_string(result.peak_rss_after_load_kb));
  RecordProperty("load_ms", std::to_string(result.load_ms));
  RecordProperty("archives_ms", std::to_string(result.archives_ms));
  RecordProperty("strings_ms", std::to_string(result.strings_ms));
  RecordProperty("walk_ms", std::to_string(result.walk_ms));
  RecordProperty("retained_file_bytes", std::to_string(result.retained_file_bytes));
  RecordProperty("subrecord_bytes", std::to_string(result.subrecord_bytes));
  RecordProperty("subrecords", std::to_string(result.subrecord_count));
  RecordProperty("node_bytes", std::to_string(result.node_bytes));
  EXPECT_EQ(result.plugin_count, plugins.size());
  EXPECT_GT(result.plugin_bytes, 0u);
  EXPECT_GT(result.record_count, 0u);
  EXPECT_EQ(result.retained_file_bytes, result.plugin_bytes);
  EXPECT_GT(result.subrecord_count, result.record_count);
  EXPECT_GT(result.subrecord_bytes, 0u);
}
}  // namespace sec_test_env_bench_real
namespace sec_test_subrecord_authoring_real {
namespace {
bool authoring_clean(const fo4::Plugin& plugin, const fo4::FormKey& record) {
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record)) {
    if (issue.severity == fo4::schema::PreflightSeverity::error) return false;
  }
  return true;
}
void check_authoring_target(fo4::Plugin& plugin, const fo4::FormKey& target,
                            const fo4::schema::RecordAuthoringConstraint& constraint,
                            const char* family, std::size_t& calls,
                            std::chrono::steady_clock::duration& call_time,
                            std::map<std::string, std::size_t>& tally) {
  const auto& tracked = *fo4::find_record(plugin, target);
  for (const auto& rule : fo4::schema::authoring_subrecords(constraint)) {
    if (rule.add_only) continue;
    const auto before = tracked.subrecords;
    ++calls;
    const auto call_started = std::chrono::steady_clock::now();
    const auto status = fo4::add_record_subrecord(plugin, target, rule.signature);
    call_time += std::chrono::steady_clock::now() - call_started;
    const auto& after = tracked.subrecords;
    ++tally[std::string(family) + (status == fo4::SubrecordAddStatus::added            ? " added"
                                   : status == fo4::SubrecordAddStatus::already_present ? " present"
                                   : status == fo4::SubrecordAddStatus::no_default      ? " no_default"
                                   : status == fo4::SubrecordAddStatus::not_authorable  ? " not_authorable"
                                                                                        : " unknown_order")];
    if (rule.coupled) {
      EXPECT_EQ(status, fo4::SubrecordAddStatus::not_authorable);
    }
    if (status != fo4::SubrecordAddStatus::added) {
      EXPECT_EQ(after.size(), before.size());
      continue;
    }
    EXPECT_TRUE(authoring_clean(plugin, target)) << target.to_string();
    EXPECT_EQ(after.size(), before.size() + 1);
    EXPECT_EQ(fo4::remove_record_subrecord(plugin, target, rule.signature, 0),
              fo4::SubrecordRemoveStatus::removed);
    const auto& restored = tracked.subrecords;
    ASSERT_EQ(restored.size(), before.size());
    for (std::size_t index = 0; index < before.size(); ++index) {
      EXPECT_EQ(restored[index].signature, before[index].signature);
      EXPECT_EQ(restored[index].data, before[index].data);
    }
  }
}
}  // namespace
TEST(SubrecordAuthoringRealData, AddRemoveKeepEveryShippedRecordConsistent) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "Fallout4.esm not found";
  const auto started = std::chrono::steady_clock::now();
  auto plugin = fo4::read_plugin_file(path);
  const auto loaded = std::chrono::steady_clock::now();
  std::size_t calls = 0;
  std::chrono::steady_clock::duration call_time{};
  std::map<std::string, std::size_t> tally;
  for (const char* family : {"ARMO", "ARMA", "EYES", "LVSP"}) {
    const auto record_signature = fo4::Signature::from_string(family);
    const auto constraint = fo4::schema::record_authoring_constraint(record_signature);
    ASSERT_TRUE(constraint.has_value());
    std::vector<fo4::FormKey> targets;
    for (const auto* record : fo4::collect_records(plugin)) {
      if (record->header.signature == record_signature && targets.size() < 6) {
        targets.push_back(record->form_key);
      }
    }
    for (const auto& target : targets) {
      check_authoring_target(plugin, target, *constraint, family, calls, call_time, tally);
    }
  }
  const auto finished = std::chrono::steady_clock::now();
  std::printf("add only %lld ms; load %lld ms, %zu add calls %lld ms\n",
              static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(call_time).count()),
              static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(loaded - started).count()),
              calls,
              static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(finished - loaded).count()));
  for (const auto& [name, count] : tally) std::printf("%s %zu\n", name.c_str(), count);
}
}  // namespace sec_test_subrecord_authoring_real
