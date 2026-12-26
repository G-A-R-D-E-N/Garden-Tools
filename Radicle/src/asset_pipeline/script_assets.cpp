#include "fo4/asset_pipeline/asset_collect.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstddef>
#include <exception>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fo4::archive {
namespace {

constexpr auto k_vmad = Signature::from_string("VMAD");
constexpr auto k_qust = Signature::from_string("QUST");
constexpr auto k_info = Signature::from_string("INFO");
constexpr auto k_scen = Signature::from_string("SCEN");
constexpr auto k_pack = Signature::from_string("PACK");
constexpr auto k_perk = Signature::from_string("PERK");
constexpr auto k_term = Signature::from_string("TERM");

struct RecordScripts {
  std::set<std::string> names;
  std::string failure;

  void add(const std::string& name) {
    if (!name.empty()) names.insert(name);
  }
  void add_all(const std::vector<VmadScript>& scripts) {
    for (const auto& script : scripts) add(script.name);
  }
  void fail(std::string reason) {
    if (failure.empty()) failure = std::move(reason);
  }
};

void read_extras(Signature signature, std::span<const std::byte> extras, std::int16_t format, RecordScripts& out) {
  if (signature == k_qust) {
    const auto read = read_quest_vmad_extras(extras, format);
    out.add(read.script_name);
    for (const auto& fragment : read.fragments) out.add(fragment.script);
    for (const auto& alias : read.aliases) out.add_all(alias.scripts);
    if (read.unsupported) out.fail(read.unsupported_reason);
  } else if (signature == k_info) {
    const auto read = read_info_vmad_extras(extras, format);
    out.add(read.script.name);
    for (const auto& fragment : read.fragments) out.add(fragment.script);
    if (read.unsupported) out.fail(read.unsupported_reason);
  } else if (signature == k_scen) {
    const auto read = read_scene_vmad_extras(extras, format);
    out.add(read.script.name);
    if (read.on_begin) out.add(read.on_begin->script);
    if (read.on_end) out.add(read.on_end->script);
    for (const auto& phase : read.phases) out.add(phase.script);
    if (read.unsupported) out.fail(read.unsupported_reason);
  } else if (signature == k_pack) {
    const auto read = read_pack_vmad_extras(extras, format);
    out.add(read.script_name);
    for (const auto& fragment : read.fragments) out.add(fragment.script);
    if (read.unsupported) out.fail(read.unsupported_reason);
  } else if (signature == k_perk || signature == k_term) {
    const auto read = signature == k_perk ? read_perk_vmad_extras(extras, format) : read_term_vmad_extras(extras, format);
    out.add(read.script_name);
    out.add(read.script.name);
    for (const auto& fragment : read.fragments) out.add(fragment.script);
    if (read.unsupported) out.fail(read.unsupported_reason);
  }
}

RecordScripts record_scripts(const Record& record) {
  RecordScripts out;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_vmad) continue;
    try {
      const auto scripts = read_vmad_scripts(sub.data);
      out.add_all(scripts.scripts);
      if (scripts.unsupported) {
        out.fail("a property in the script list could not be read, so later scripts are unknown");
        continue;
      }
      if (scripts.trailing_bytes == 0 || scripts.trailing_bytes > sub.data.size()) continue;
      const auto extras = std::span<const std::byte>(sub.data).subspan(sub.data.size() - scripts.trailing_bytes);
      read_extras(record.header.signature, extras, scripts.object_format, out);
    } catch (const std::exception& error) {
      out.fail(error.what());
    }
  }
  return out;
}

}  // namespace

std::vector<std::string> record_script_names(const Record& record, std::string& failure) {
  auto found = record_scripts(record);
  failure = std::move(found.failure);
  return {found.names.begin(), found.names.end()};
}

ScriptReferenceScan collect_script_references(const Plugin& plugin) {
  ScriptReferenceScan scan;
  for (const auto* record : collect_records(plugin)) {
    const auto found = record_scripts(*record);
    for (const auto& raw : found.names) {
      auto name = text::windows1252_to_utf8(raw);
      std::replace(name.begin(), name.end(), ':', '/');
      try {
        scan.references.push_back({record->form_key, normalize_asset_path("Scripts/" + name + ".pex")});
      } catch (const AssetPathError& error) {
        scan.warnings.push_back(record->form_key.to_string() + ": script name '" + name + "' is not a usable path: " +
                                error.what());
      }
    }
    if (!found.failure.empty()) {
      scan.warnings.push_back(record->form_key.to_string() + ": " + found.failure);
    }
  }
  return scan;
}

std::string plugin_voice_folder(std::string_view plugin_filename) {
  return normalize_asset_path("Sound/Voice/" + std::string(plugin_filename));
}

}  // namespace fo4::archive
