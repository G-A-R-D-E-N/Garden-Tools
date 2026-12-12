#include "fo4/asset_pipeline/asset_optimize.hpp"

#include "asset_file_read.hpp"
#include "fo4/core/error.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/nif/describe.hpp"
#include "fo4/nif/lint/nif_fix.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/texture/dds.hpp"
#include "fo4/texture/dds_mips.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::archive {
namespace {

namespace fs = std::filesystem;

std::string lower_extension(const fs::path& path) {
  auto text = path.extension().generic_string();
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

OptimizeItem nif_item(const std::vector<std::uint8_t>& bytes, std::string path, std::vector<std::uint8_t>& changed) {
  OptimizeItem item;
  item.path = std::move(path);
  item.kind = "nif";
  const auto parsed = nif::read_nif(std::as_bytes(std::span(bytes)));
  const auto report = nif::verify_nif(parsed);
  bool fixable = false;
  for (const auto& check : report.checks) {
    if (check.failure.empty()) continue;
    item.checks.push_back(check.name);
    fixable = fixable || check.fixable;
  }
  if (!fixable) return item;

  const auto fixed = nif::fix_nif(parsed);
  const auto after = nif::verify_nif(nif::read_nif(fixed));
  std::vector<std::string> left;
  for (const auto& check : after.checks) {
    if (!check.failure.empty() && check.fixable) left.push_back(check.name);
  }
  item.action = OptimizeAction::fixed;
  if (!left.empty()) {
    item.detail = "still failing after the repair:";
    for (const auto& name : left) item.detail += " " + name + ";";
  }
  const auto raw = reinterpret_cast<const std::uint8_t*>(fixed.data());
  changed.assign(raw, raw + fixed.size());
  return item;
}

OptimizeItem dds_item(const std::vector<std::uint8_t>& bytes, std::string path, std::vector<std::uint8_t>& changed,
                      bool compress) {
  OptimizeItem item;
  item.path = std::move(path);
  item.kind = "dds";
  const auto check = texture::check_dds_mips(bytes);
  item.checks = check.warnings;
  if (compress) {
    if (const auto target = texture::suggested_compressed_format(bytes, item.path); target != 0) {
      changed = texture::convert_dds(bytes, target);
      item.action = OptimizeAction::converted;
      item.detail = check.format + " -> " + std::string(texture::lookup_format(target)->name) + ", " +
                    std::to_string(texture::full_mip_count(check.width, check.height)) + " mips";
      return item;
    }
  }
  if (check.complete) return item;
  if (!check.can_generate) {
    item.action = OptimizeAction::needs_mips;
    item.detail = check.reason;
    return item;
  }
  try {
    changed = texture::generate_dds_mips(bytes);
  } catch (const texture::dds_error& error) {
    if (error.type() != "UnsupportedFormat") throw;
    item.action = OptimizeAction::needs_mips;
    item.detail = error.what();
    return item;
  }
  item.action = OptimizeAction::generated_mips;
  item.detail = std::to_string(check.mip_count) + " -> " + std::to_string(check.expected_mip_count) + " mips";
  return item;
}

void write_output(const fs::path& destination, const std::vector<std::uint8_t>& bytes, OptimizeItem& item) {
  fs::create_directories(destination.parent_path());
  auto staged = io::StagedFile::create(destination);
  const auto span = std::as_bytes(std::span(bytes));
  staged.write(span);
  staged.finish();
  staged.verify(span.size());
  if (std::move(staged).commit_if_absent()) {
    item.written = true;
    return;
  }
  item.action = OptimizeAction::failed;
  item.detail = "output file already exists and was not replaced";
}

}  // namespace

std::string_view optimize_action_name(OptimizeAction action) noexcept {
  switch (action) {
    case OptimizeAction::unchanged: return "unchanged";
    case OptimizeAction::fixed: return "fixed";
    case OptimizeAction::generated_mips: return "generated_mips";
    case OptimizeAction::converted: return "converted";
    case OptimizeAction::needs_mips: return "needs_mips";
    case OptimizeAction::failed: return "failed";
  }
  return "unchanged";
}

OptimizeReport optimize_folder(const fs::path& input, const fs::path& output, const OptimizeOptions& options) {
  if (!fs::is_directory(input)) throw std::invalid_argument("input is not a folder");
  if (output.empty() || detail::path_is_same(input, output) || detail::path_is_inside(output, input)) {
    throw std::invalid_argument("output must be a different folder outside the input folder");
  }

  struct Found {
    std::string display;
    fs::path relative;
    fs::path source;
  };
  std::vector<Found> files;
  std::vector<std::string> warnings;
  const auto shown = [&](const fs::path& path) {
    auto text = path == input ? std::string(".") : io::utf8(path.lexically_relative(input));
    std::replace(text.begin(), text.end(), '\\', '/');
    return text;
  };
  std::vector<fs::path> pending{input};
  while (!pending.empty()) {
    const auto folder = std::move(pending.back());
    pending.pop_back();
    std::error_code ec;
    fs::directory_iterator it(folder, ec);
    fs::directory_iterator end;
    if (ec) {
      warnings.push_back("could not read folder " + shown(folder) + ": " + ec.message());
      continue;
    }
    for (; it != end; it.increment(ec)) {
      std::error_code entry_ec;
      const auto status = it->symlink_status(entry_ec);
      if (entry_ec) {
        warnings.push_back("could not read " + shown(it->path()) + ": " + entry_ec.message());
        continue;
      }
      if (fs::is_directory(status)) {
        pending.push_back(it->path());
        continue;
      }
      if (!it->is_regular_file(entry_ec)) continue;
      const auto extension = lower_extension(it->path());
      if ((extension == ".nif" && options.nif) || (extension == ".dds" && options.dds)) {
        auto relative = it->path().lexically_relative(input);
        auto display = io::utf8(relative);
        std::replace(display.begin(), display.end(), '\\', '/');
        files.push_back({std::move(display), std::move(relative), it->path()});
      }
    }
    if (ec) warnings.push_back("stopped reading folder " + shown(folder) + " part way: " + ec.message());
  }
  std::sort(files.begin(), files.end(), [](const Found& a, const Found& b) { return a.display < b.display; });
  std::sort(warnings.begin(), warnings.end());

  OptimizeReport report;
  report.warnings = std::move(warnings);
  for (const auto& [display, relative, source] : files) {
    const bool is_nif = lower_extension(source) == ".nif";
    (is_nif ? report.nif_files : report.dds_files) += 1;
    OptimizeItem item;
    std::vector<std::uint8_t> changed;
    try {
      const auto bytes = detail::read_file_u8(source);
      item = is_nif ? nif_item(bytes, display, changed) : dds_item(bytes, display, changed, options.compress_textures);
      if (!changed.empty()) {
        ++report.changed;
        if (options.apply) write_output(output / relative, changed, item);
      }
    } catch (const parse_error& error) {
      item = OptimizeItem{display, is_nif ? "nif" : "dds", OptimizeAction::failed, error.parse_message(), {}, false};
    } catch (const std::exception& error) {
      item = OptimizeItem{display, is_nif ? "nif" : "dds", OptimizeAction::failed, error.what(), {}, false};
    }
    if (item.written) ++report.written;
    if (item.action == OptimizeAction::failed) ++report.failed;
    report.items.push_back(std::move(item));
  }
  return report;
}

}  // namespace fo4::archive
