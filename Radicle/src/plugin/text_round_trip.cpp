#include "text_export_format.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <variant>

namespace fo4::text_export {
namespace {

std::string record_name(const Record& record) {
  auto name = record.header.signature.to_string() + " " + u32_hex(record.header.form_id.value());
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_edid || sub.data.empty()) continue;
    std::string editor_id;
    for (const auto byte : sub.data) {
      const auto ch = std::to_integer<unsigned char>(byte);
      if (ch == 0) break;
      editor_id += static_cast<char>(ch);
    }
    if (is_printable_ascii(editor_id)) name += " (" + editor_id + ")";
    break;
  }
  return name;
}

[[noreturn]] void refuse(const std::string& what) {
  throw std::invalid_argument("cannot build without losing data: " + what);
}

std::vector<const Subrecord*> payload_of(const Record& record, bool skip_onam) {
  std::vector<const Subrecord*> all;
  for (const auto& sub : record.subrecords) all.push_back(&sub);
  std::vector<const Subrecord*> kept;
  for (std::size_t index = 0; index < all.size(); ++index) {
    const bool size_prefix = all[index]->signature == sig_xxxx && index + 1 < all.size() &&
                             (all[index + 1]->extended_size || all[index + 1]->data.size() > 0xFFFF);
    if (size_prefix || (skip_onam && all[index]->signature == sig_onam)) continue;
    kept.push_back(all[index]);
  }
  return kept;
}

bool same_data(const Subrecord& want, const Subrecord& got, bool header_counts) {
  if (want.signature != got.signature || want.data.size() != got.data.size()) return false;
  for (std::size_t index = 0; index < want.data.size(); ++index) {
    const bool record_count = header_counts && want.signature == sig_hedr && index >= 4 && index < 8;
    if (!record_count && want.data[index] != got.data[index]) return false;
  }
  return true;
}

void require_same_record(const Record& want, const Record& got, bool tes4) {
  const auto& a = want.header;
  const auto& b = got.header;
  if (a.signature != b.signature || a.form_id != b.form_id || a.flags.value() != b.flags.value() ||
      a.timestamp != b.timestamp || a.version_control != b.version_control || a.form_version != b.form_version ||
      a.vc_version != b.vc_version) {
    refuse("the header of " + record_name(want) + " would change");
  }
  const auto expected = payload_of(want, tes4);
  const auto written = payload_of(got, tes4);
  for (std::size_t index = 0; index < std::max(expected.size(), written.size()); ++index) {
    if (index < expected.size() && index < written.size() && same_data(*expected[index], *written[index], tes4)) {
      continue;
    }
    const auto* culprit = index < expected.size() ? expected[index] : written[index];
    refuse(record_name(want) + " subrecord " + culprit->signature.to_string() + " would not be written as it is");
  }
}

std::set<std::uint32_t> onam_ids(const Record& tes4) {
  std::set<std::uint32_t> ids;
  for (const auto& sub : tes4.subrecords) {
    if (sub.signature != sig_onam) continue;
    if (sub.data.size() % 4 != 0) refuse("TES4 ONAM is not a list of FormIDs");
    for (std::size_t at = 0; at < sub.data.size(); at += 4) {
      std::uint32_t id = 0;
      for (std::size_t i = 0; i < 4; ++i) id |= std::to_integer<std::uint32_t>(sub.data[at + i]) << (8 * i);
      ids.insert(id);
    }
  }
  return ids;
}

// Invariant: the writer derives ONAM from the overrides, so only an entry whose record is still here counts as lost.
void require_kept_overrides(const Plugin& plugin, const Record& written_tes4) {
  const auto written = onam_ids(written_tes4);
  for (const auto id : onam_ids(plugin.tes4)) {
    if (written.contains(id)) continue;
    if (const auto* record = find_record(plugin, RawFormId{id})) {
      refuse("the TES4 ONAM entry for " + record_name(*record) + " would be dropped");
    }
  }
}

void require_same_group(const Group& want, const Group& got) {
  const auto& a = want.header;
  const auto& b = got.header;
  const auto name = "group " + u32_hex(a.label_as_u32()) + " of type " + std::to_string(a.group_type);
  if (a.label != b.label || a.group_type != b.group_type || a.timestamp != b.timestamp ||
      a.version_control != b.version_control || a.form_version != b.form_version || a.unknown != b.unknown ||
      want.children.size() != got.children.size()) {
    refuse(name + " would change");
  }
  for (std::size_t index = 0; index < want.children.size(); ++index) {
    const auto* record = std::get_if<Record>(&want.children[index]);
    if (record != nullptr) {
      const auto* other = std::get_if<Record>(&got.children[index]);
      if (other == nullptr) refuse(record_name(*record) + " would not be written as a record");
      require_same_record(*record, *other, false);
      continue;
    }
    const auto* other = std::get_if<Group>(&got.children[index]);
    if (other == nullptr) refuse(name + " would lose a child group");
    require_same_group(std::get<Group>(want.children[index]), *other);
  }
}

}

void require_lossless_write(const Plugin& plugin) {
  const auto written = read_plugin(write_plugin(plugin), io::from_utf8(std::string(plugin.key.filename())));
  require_same_record(plugin.tes4, written.tes4, true);
  require_kept_overrides(plugin, written.tes4);
  if (plugin.groups.size() != written.groups.size()) refuse("the top-level groups would change");
  for (std::size_t index = 0; index < plugin.groups.size(); ++index) {
    require_same_group(plugin.groups[index], written.groups[index]);
  }
}

}
