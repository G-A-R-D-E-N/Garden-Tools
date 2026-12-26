#include "fo4/mods/mod_tools.hpp"

#include "mods_internal.hpp"

#include "fo4/io/atomic_write.hpp"

#include <nlohmann/json.hpp>

#include <span>
#include <stdexcept>
#include <system_error>

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;
using detail::lower;

std::string data_path(const fs::path& relative) {
  std::string out = "Data";
  for (const auto& part : relative) out += "\\" + io::utf8(part);
  return out;
}

bool listed(const fs::path& relative) {
  const auto ext = detail::lower_extension(relative);
  if (ext == ".achlist" || ext == ".archlist" || ext == ".ini" || detail::is_plugin_file(relative)) return false;
  return lower(io::utf8(*relative.begin())) != "fomod";
}

std::string plugin_stem(const std::vector<fs::path>& files) {
  for (const std::string_view wanted : {".esm", ".esp", ".esl"}) {
    for (const auto& file : files) {
      if (!file.has_parent_path() && detail::lower_extension(file) == wanted) return io::utf8(file.stem());
    }
  }
  return {};
}

PackCandidate inspect(const fs::path& root) {
  PackCandidate candidate{io::utf8(root.filename()), root, {}, {}, {}, {}};
  const auto files = detail::regular_files(root);
  bool archived = false;
  for (const auto& file : files) {
    if (!file.has_parent_path()) {
      archived = archived || detail::lower_extension(file) == ".ba2";
      continue;
    }
    const auto top = lower(io::utf8(*file.begin()));
    if (!detail::is_asset_folder(top)) continue;
    const bool texture = top == "textures" && detail::lower_extension(file) == ".dds";
    (texture ? candidate.textures : candidate.general).push_back(io::generic_utf8(file));
  }
  candidate.stem = plugin_stem(files);
  if (archived) {
    candidate.skip_reason = "already has an archive";
  } else if (candidate.stem.empty()) {
    candidate.skip_reason = "no plugin to name the archives after";
  } else if (candidate.general.empty() && candidate.textures.empty()) {
    candidate.skip_reason = "no loose assets";
  }
  return candidate;
}

}  // namespace

std::size_t write_archlist(const fs::path& source_dir, const fs::path& output) {
  if (!fs::is_directory(source_dir)) throw std::invalid_argument("not a folder: " + io::utf8(source_dir));
  if (output.empty()) throw std::invalid_argument("an output file is required");
  auto entries = nlohmann::json::array();
  for (const auto& file : detail::regular_files(source_dir)) {
    if (listed(file)) entries.push_back(data_path(file));
  }
  if (entries.empty()) throw std::invalid_argument("no packable files in " + io::utf8(source_dir));
  std::string text;
  for (const char ch : entries.dump(1, '\t')) {
    if (ch == '\n') text += '\r';
    text += ch;
  }
  text += "\r\n";
  io::write_file_atomic(output, std::as_bytes(std::span(text)));
  return entries.size();
}

std::vector<PackCandidate> scan_mass_pack(const fs::path& mods_dir) {
  if (!fs::is_directory(mods_dir)) throw std::invalid_argument("not a folder: " + io::utf8(mods_dir));
  std::vector<fs::path> roots;
  for (const auto& entry : fs::directory_iterator{mods_dir}) {
    const auto name = io::utf8(entry.path().filename());
    if (!entry.is_directory() || entry.is_symlink() || name.starts_with('.') || name.ends_with("_separator")) continue;
    roots.push_back(entry.path());
  }
  std::sort(roots.begin(), roots.end(), [](const auto& left, const auto& right) {
    return lower(io::utf8(left.filename())) < lower(io::utf8(right.filename()));
  });
  std::vector<PackCandidate> candidates;
  for (const auto& root : roots) candidates.push_back(inspect(root));
  return candidates;
}

std::size_t set_aside(const fs::path& mod_root, const std::vector<std::string>& files, const fs::path& destination) {
  if (destination.empty()) throw std::invalid_argument("a destination folder is required");
  std::vector<std::pair<fs::path, fs::path>> moves;
  for (const auto& name : files) {
    const auto relative = io::from_utf8(name).lexically_normal();
    if (relative.empty() || relative.has_root_path() || *relative.begin() == "..") {
      throw std::invalid_argument("not a path inside the mod: " + name);
    }
    const auto from = mod_root / relative;
    const auto to = destination / relative;
    if (!fs::is_regular_file(from)) throw std::invalid_argument("missing file: " + io::utf8(from));
    if (fs::exists(to)) throw std::invalid_argument("the destination already holds " + io::utf8(to));
    moves.emplace_back(from, to);
  }
  for (const auto& [from, to] : moves) {
    fs::create_directories(to.parent_path());
    std::error_code ec;
    fs::rename(from, to, ec);
    if (ec) {
      fs::copy_file(from, to);
      fs::remove(from);
    }
  }
  return moves.size();
}

}  // namespace fo4::mods
