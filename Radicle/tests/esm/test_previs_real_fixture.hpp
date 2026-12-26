#pragma once
#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_previs.h"
#include "fo4/core/error.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/vertex_desc.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/precombine_plan.hpp"
#include "fo4/previs/csg.hpp"
#include "real_data_plugins.hpp"
#include <cctype>
#include <cstdlib>
#include <tuple>

namespace test_previs_real_shared {
inline constexpr std::string_view k_cell_sig = "CELL";
namespace fs = std::filesystem;
inline std::optional<fs::path> data_dir_from_env() {
  const char* dir = std::getenv("FO4_DATA_DIR");
  if (dir == nullptr || *dir == '\0') return std::nullopt;
  return fs::path{dir};
}
inline std::vector<std::byte> read_bytes(const fs::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) throw std::runtime_error("cannot open " + path.string());
  const std::streamoff size = in.tellg();
  if (size < 0) throw std::runtime_error("cannot size " + path.string());
  std::vector<std::byte> out(static_cast<std::size_t>(size));
  in.seekg(0);
  if (!out.empty()) {
    in.read(reinterpret_cast<char*>(out.data()), size);
    if (!in) throw std::runtime_error("cannot read " + path.string());
  }
  return out;
}
inline std::uint32_t sub_u32(const fo4::Subrecord* sub, std::size_t offset) {
  std::uint32_t value = 0;
  if (sub != nullptr && sub->data.size() >= offset + 4) std::memcpy(&value, sub->data.data() + offset, 4);
  return value;
}
inline float sub_f32(const fo4::Subrecord* sub, std::size_t offset) {
  float value = 0.0f;
  if (sub != nullptr && sub->data.size() >= offset + 4) std::memcpy(&value, sub->data.data() + offset, 4);
  return value;
}
inline std::uint16_t sub_u16(const fo4::Subrecord* sub) {
  if (sub == nullptr || sub->data.size() < 2) return 0;
  std::uint16_t value = 0;
  std::memcpy(&value, sub->data.data(), 2);
  return value;
}
inline std::vector<fs::path> official_masters(const fs::path& dir) {
  const std::vector<std::string> names{"Fallout4.esm",        "DLCRobot.esm",      "DLCworkshop01.esm",
                                       "DLCCoast.esm",        "DLCworkshop03.esm", "DLCNukaWorld.esm"};
  std::vector<fs::path> paths;
  for (const auto& name : names) {
    const auto path = dir / name;
    if (!fs::is_regular_file(path)) return {};
    paths.push_back(path);
  }
  return paths;
}
inline bool is_general_archive(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::array<char, 12> header{};
  in.read(header.data(), static_cast<std::streamsize>(header.size()));
  if (!in) return false;
  return header[0] == 'B' && header[1] == 'T' && header[2] == 'D' && header[3] == 'X' &&
         header[8] == 'G' && header[9] == 'N' && header[10] == 'R' && header[11] == 'L';
}
inline std::string lowered(std::string text) {
  for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}
inline std::string archive_entry_key(const std::string& stored) {
  auto key = lowered(stored);
  std::replace(key.begin(), key.end(), '/', '\\');
  return key;
}
inline std::vector<fs::path> light_plugins(const fs::path& dir) {
  std::vector<fs::path> paths;
  for (const auto& entry : fs::directory_iterator(dir)) { if (lowered(entry.path().extension().string()) == ".esl") paths.push_back(entry.path()); }
  std::sort(paths.begin(), paths.end());
  return paths;
}
inline std::string issue_codes(const fo4::previs::CellPrevisStatus& status) {
  std::vector<std::string> codes;
  codes.reserve(status.issues.size());
  for (const auto& issue : status.issues) codes.emplace_back(fo4::previs::to_string(issue.code));
  std::sort(codes.begin(), codes.end());
  std::string joined;
  for (std::size_t i = 0; i < codes.size(); ++i) {
    if (i != 0) joined.push_back(',');
    joined += codes[i];
  }
  return joined;
}
// A .psg built from a shipped container's own rows and stream must convert back to that container byte for byte.
// Constraint: weekly suite only; the name is listed in PR_SLOW_TESTS of .github/scripts/real_data_impact.py so PR runs skip it.
// Constraint: weekly suite only; the name is listed in PR_SLOW_TESTS of .github/scripts/real_data_impact.py so PR runs skip it.
inline std::map<std::string, std::string> load_expected_broken(const fs::path& dir) {
  std::ifstream in(dir / "previs" / "vanilla_1_11_240_broken.tsv");
  if (!in) throw std::runtime_error("cannot open the pinned broken-cell table");
  std::map<std::string, std::string> expected;
  for (std::string line; std::getline(in, line);) {
    if (line.empty() || line.front() == '#') continue;
    const auto tab = line.find('\t');
    if (tab == std::string::npos) throw std::runtime_error("malformed pinned broken-cell row");
    expected.emplace(line.substr(0, tab), line.substr(tab + 1));
  }
  return expected;
}
}  // namespace test_previs_real_shared
