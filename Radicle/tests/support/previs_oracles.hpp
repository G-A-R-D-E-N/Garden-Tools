#pragma once

#include "fo4/archive/ba2_reader.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/sha256.hpp"
#include "real_data.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace fo4::test {

// Constraint: an empty result means every _OC named by previs/oracles/manifest.json was extracted into `into`; otherwise it is the skip reason. A hash mismatch fails the test here, before any later skip.
inline std::string load_previs_oracles(const std::filesystem::path& into) {
  const auto data = fo4_data_dir();
  if (!data) return "set FO4_DATA_DIR to a Fallout 4 Data folder with Far Harbor";
  std::ifstream in(std::filesystem::path(FO4_TESTDATA_DIR) / "previs" / "oracles" / "manifest.json");
  const auto manifest = nlohmann::json::parse(in);
  for (const auto& row : manifest.at("files")) {
    const auto entry = row.at("path").get<std::string>();
    const auto archive_name = row.at("archive").get<std::string>();
    if (!std::filesystem::exists(*data / archive_name)) return archive_name + " is not installed";
    const auto reader = fo4::archive::Ba2Reader::open(*data / archive_name);
    const auto index = reader.find(entry);
    if (!index) return entry + " is not in " + archive_name;
    const auto bytes = reader.extract(*index);
    EXPECT_EQ(fo4::io::sha256_hex(bytes), row.at("sha256").get<std::string>()) << entry;
    fo4::io::write_file_atomic(into / std::filesystem::path(entry).filename(), bytes);
  }
  return {};
}

}  // namespace fo4::test
