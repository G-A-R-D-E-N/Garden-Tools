#include "fo4/forms/material_swap_edit.hpp"
#include "fo4/binary/raw.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

using fo4::binary::raw::read_f32;
using fo4::binary::raw::write_f32;

const Signature k_mswp = Signature::from_string("MSWP");

bool is_member(Signature signature) {
  return signature == sig_bnam || signature == sig_snam || signature == sig_fnam || signature == sig_cnam;
}

std::optional<std::string> zstring_of(const Subrecord& sub) {
  if (sub.data.empty() || sub.data.back() != std::byte{0}) return std::nullopt;
  std::string text;
  text.reserve(sub.data.size() - 1);
  for (std::size_t index = 0; index + 1 < sub.data.size(); ++index) {
    const auto ch = static_cast<char>(std::to_integer<unsigned char>(sub.data[index]));
    if (ch == '\0') return std::nullopt;
    text.push_back(ch);
  }
  return text;
}

Subrecord zstring_subrecord(Signature signature, std::string_view text) {
  std::vector<std::byte> data;
  data.reserve(text.size() + 1);
  for (const char ch : text) data.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  data.push_back(std::byte{0});
  return Subrecord{signature, std::move(data), false};
}

std::string folded(std::string_view path) {
  std::string out;
  out.reserve(path.size());
  for (const char ch : path) {
    if (ch == '/') {
      out.push_back('\\');
    } else if (ch >= 'A' && ch <= 'Z') {
      out.push_back(static_cast<char>(ch - 'A' + 'a'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

bool nul_free(const std::optional<std::string>& text) {
  return !text.has_value() || text->find('\0') == std::string::npos;
}

MaterialSwapWrite validate(const MaterialSwapContents& contents) {
  if (contents.substitutions.size() > k_max_material_substitutions) return MaterialSwapWrite::too_many_substitutions;
  if (!nul_free(contents.tree_folder)) return MaterialSwapWrite::invalid_path;
  std::set<std::string> seen;
  for (const auto& entry : contents.substitutions) {
    if (entry.original.empty() || entry.original.find('\0') != std::string::npos) return MaterialSwapWrite::invalid_path;
    if (!nul_free(entry.replacement) || !nul_free(entry.folder)) return MaterialSwapWrite::invalid_path;
    if (entry.color_remapping_index.has_value() && !std::isfinite(*entry.color_remapping_index)) {
      return MaterialSwapWrite::invalid_color_remap;
    }
    if (!seen.insert(folded(entry.original)).second) return MaterialSwapWrite::duplicate_original;
  }
  return MaterialSwapWrite::written;
}

}  // namespace

std::optional<MaterialSwapContents> read_material_swap(const Record& record) {
  MaterialSwapContents out;
  bool in_substitutions = false;
  bool has_replacement = false;
  bool has_folder = false;
  bool has_remap = false;
  for (const auto& sub : record.subrecords) {
    const auto signature = sub.signature;
    if (signature == sig_bnam) {
      auto original = zstring_of(sub);
      if (!original) return std::nullopt;
      out.substitutions.push_back(MaterialSwapEntry{std::move(*original), std::nullopt, std::nullopt, std::nullopt});
      in_substitutions = true;
      has_replacement = has_folder = has_remap = false;
      continue;
    }
    if (!in_substitutions) {
      if (signature != sig_fnam) continue;
      if (out.tree_folder.has_value()) return std::nullopt;
      out.tree_folder = zstring_of(sub);
      if (!out.tree_folder) return std::nullopt;
      continue;
    }
    auto& entry = out.substitutions.back();
    if (signature == sig_snam) {
      if (std::exchange(has_replacement, true)) return std::nullopt;
      entry.replacement = zstring_of(sub);
      if (!entry.replacement) return std::nullopt;
    } else if (signature == sig_fnam) {
      if (std::exchange(has_folder, true)) return std::nullopt;
      entry.folder = zstring_of(sub);
      if (!entry.folder) return std::nullopt;
    } else if (signature == sig_cnam) {
      if (std::exchange(has_remap, true) || sub.data.size() != 4) return std::nullopt;
      entry.color_remapping_index = read_f32(sub.data, 0);
    } else {
      return std::nullopt;
    }
  }
  return out;
}

MaterialSwapWrite set_material_swap(Plugin& plugin, const FormKey& record_key, const MaterialSwapContents& contents) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (record == nullptr) return MaterialSwapWrite::record_missing;
  if (record->header.signature != k_mswp) return MaterialSwapWrite::unsupported_record;
  require_decodable(*record);
  if (const auto refused = validate(contents); refused != MaterialSwapWrite::written) return refused;

  const auto& source = record->subrecords;
  const auto first = std::find_if(source.begin(), source.end(), [](const Subrecord& sub) { return sub.signature == sig_bnam; });
  if (!std::all_of(first, source.end(), [](const Subrecord& sub) { return is_member(sub.signature); })) {
    return MaterialSwapWrite::unexpected_layout;
  }
  if (std::count_if(source.begin(), first, [](const Subrecord& sub) { return sub.signature == sig_fnam; }) > 1) {
    return MaterialSwapWrite::unexpected_layout;
  }

  Record edited = *record;
  auto& subrecords = edited.subrecords;
  subrecords.erase(subrecords.begin() + (first - source.begin()), subrecords.end());
  const auto old_folder = std::find_if(subrecords.begin(), subrecords.end(),
                                       [](const Subrecord& sub) { return sub.signature == sig_fnam; });
  const auto folder_at = old_folder - subrecords.begin();
  if (old_folder != subrecords.end()) subrecords.erase(old_folder);
  if (contents.tree_folder.has_value()) {
    subrecords.insert(subrecords.begin() + folder_at, zstring_subrecord(sig_fnam, *contents.tree_folder));
  }
  for (const auto& entry : contents.substitutions) {
    subrecords.push_back(zstring_subrecord(sig_bnam, entry.original));
    if (entry.replacement) subrecords.push_back(zstring_subrecord(sig_snam, *entry.replacement));
    if (entry.folder) subrecords.push_back(zstring_subrecord(sig_fnam, *entry.folder));
    if (entry.color_remapping_index) {
      std::vector<std::byte> payload(4, std::byte{0});
      write_f32(payload, 0, *entry.color_remapping_index);
      subrecords.push_back(Subrecord{sig_cnam, std::move(payload), false});
    }
  }

  *record = std::move(edited);
  fo4::detail::mark_record_modified(plugin, *record);
  return MaterialSwapWrite::written;
}

}  // namespace fo4::forms
