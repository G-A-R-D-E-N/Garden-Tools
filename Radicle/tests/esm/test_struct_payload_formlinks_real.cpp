#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"
#include "official_masters.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

struct Slot {
  const char* record;
  const char* subrecord;
  std::size_t offset;
  std::set<std::string> expected;  // record types the slot may name
};

const std::vector<Slot>& slots() {
  static const std::vector<Slot> value{
      {"EXPL", "DATA", 0, {"LIGH"}},
      {"EXPL", "DATA", 4, {"SNDR"}},
      {"EXPL", "DATA", 8, {"SNDR"}},
      {"EXPL", "DATA", 12, {"IPDS"}},
      {"EXPL", "DATA", 16, {}},
      {"EXPL", "DATA", 20, {"PROJ"}},
      {"PROJ", "DNAM", 16, {"LIGH"}},
      {"PROJ", "DNAM", 20, {"LIGH"}},
      {"PROJ", "DNAM", 32, {"EXPL"}},
      {"PROJ", "DNAM", 36, {"SNDR"}},
      {"PROJ", "DNAM", 52, {"SNDR"}},
      {"PROJ", "DNAM", 56, {"SNDR"}},
      {"PROJ", "DNAM", 60, {"WEAP"}},
      {"PROJ", "DNAM", 80, {"TXST"}},
      {"PROJ", "DNAM", 84, {"COLL"}},
      {"PROJ", "DNAM", 89, {"PROJ"}},
      {"HAZD", "DNAM", 24, {"SPEL", "ENCH"}},
      {"HAZD", "DNAM", 28, {"LIGH"}},
      {"HAZD", "DNAM", 32, {"IPDS"}},
      {"HAZD", "DNAM", 36, {"SNDR"}},
  };
  return value;
}

}  // namespace

TEST(StructPayloadFormLinksRealData, EverySlotResolvesToItsDocumentedType) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(dir));
  std::vector<std::filesystem::path> present;
  std::vector<std::string> missing;
  for (const char* name : fo4::test::kOfficialMasters) {
    auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) {
      missing.push_back(name);
      continue;
    }
    present.push_back(std::move(path));
  }
  if (present.empty()) {
    GTEST_SKIP() << "no official masters found under " << dir;
  }

  std::map<std::string, std::string> kinds;
  for (const auto& path : present) {
    auto plugin = fo4::read_plugin_file(path);
    for (const auto* record : fo4::collect_records(plugin)) {
      kinds[record->form_key.to_string()] = record->header.signature.to_string();
    }
  }

  std::map<std::string, std::size_t> resolved;
  std::vector<std::string> wrong;

  // Constraint: the unclaimed count carried here is what strict remap refuses on, so it must stay at zero.
  std::vector<std::string> unclaimed;
  for (const auto& path : present) {
    auto plugin = fo4::read_plugin_file(path);
    const auto collection = fo4::collect_form_links_detailed(plugin);
    for (const auto& payload : collection.unclaimed_link_payloads) {
      unclaimed.push_back(path.filename().string() + " " + payload.record.to_string() + " " +
                          payload.subrecord.to_string() + "#" +
                          std::to_string(payload.subrecord_ordinal) + " (" +
                          std::to_string(payload.size) + " bytes)");
    }
    for (const auto& hit : collection.links) {
      if (hit.raw.is_null()) continue;
      const auto record = kinds.count(hit.record.to_string())
                              ? kinds[hit.record.to_string()] : std::string{};
      for (const auto& slot : slots()) {
        if (record != slot.record) continue;
        if (hit.subrecord.to_string() != slot.subrecord) continue;
        if (hit.offset != slot.offset) continue;

        const auto key = std::string{slot.record} + " " + slot.subrecord + "+" +
                         std::to_string(slot.offset);
        const auto target = kinds.count(hit.key.to_string())
                                ? kinds[hit.key.to_string()] : std::string{};
        if (target.empty()) continue;  // points into a master we did not index
        ++resolved[key];
        if (!slot.expected.empty() && !slot.expected.count(target)) {
          wrong.push_back(key + " resolved to " + target + " (" + hit.key.to_string() + ")");
        }
      }
    }
  }

  for (std::size_t i = 0; i < wrong.size() && i < 20; ++i) ADD_FAILURE() << wrong[i];
  EXPECT_TRUE(wrong.empty()) << wrong.size() << " slot(s) resolved to an unexpected type";

  // Constraint: this must be asserted before the all-seven-masters skip, because it holds for any subset.
  for (std::size_t i = 0; i < unclaimed.size() && i < 20; ++i) ADD_FAILURE() << unclaimed[i];
  EXPECT_TRUE(unclaimed.empty())
      << unclaimed.size() << " unclaimed listed payload(s) in the vanilla masters";

  if (!missing.empty()) {
    GTEST_SKIP() << "coverage of every slot needs all seven masters; missing "
                 << missing.size() << " (" << missing.front() << (missing.size() > 1 ? ", ..." : "")
                 << ")";
  }
  for (const auto& slot : slots()) {
    const auto key = std::string{slot.record} + " " + slot.subrecord + "+" +
                     std::to_string(slot.offset);
    EXPECT_GT(resolved[key], 0u) << key << " was never exercised";
  }
}
