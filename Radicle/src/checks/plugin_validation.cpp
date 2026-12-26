#include "fo4/checks/plugin_validation.hpp"

#include "plugin_validation_internal.hpp"

#include "fo4/forms/magic_effects.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/quest/runtime.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/vmad.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fo4::checks {
namespace {

using detail::editor_id_of;
using detail::find_subrecord;
using detail::hex_form_id;
using detail::same_name;

bool is_start_game_enabled(const fo4::Record& record, bool& known) {
  const auto flag = fo4::quest::read_start_game_flag(record);
  known = flag.present && flag.size >= sizeof(std::uint16_t);
  return known && flag.enabled;
}

struct RequiredSubrecord {
  fo4::Signature record;
  fo4::Signature subrecord;
};

const std::vector<RequiredSubrecord>& required_subrecords() {
  static const std::vector<RequiredSubrecord> table = [] {
    static constexpr std::string_view types[] = {"SPEL", "ALCH", "ENCH", "INGR", "MGEF", "QUST"};
    std::vector<RequiredSubrecord> rows;
    for (const auto type : types) {
      const auto signature = fo4::Signature::from_string(type);
      const auto constraint = fo4::schema::record_authoring_constraint(signature);
      if (!constraint.has_value()) continue;
      for (const auto& rule : fo4::schema::authoring_subrecords(*constraint)) {
        if (rule.minimum == 0) continue;
        rows.push_back({signature, rule.signature});
      }
    }
    return rows;
  }();
  return table;
}

bool has_effect_list(fo4::Signature signature) {
  static const std::vector<fo4::Signature> types = {
      fo4::Signature::from_string("SPEL"),
      fo4::Signature::from_string("ALCH"),
      fo4::Signature::from_string("ENCH"),
      fo4::Signature::from_string("INGR"),
  };
  return std::find(types.begin(), types.end(), signature) != types.end();
}

void check_masters(const fo4::Plugin& plugin,
                   const std::vector<ValidationProfileEntry>& profile,
                   ValidationSeverity minimum,
                   ValidationReport& report) {
  const std::string plugin_name(plugin.key.filename());
  std::size_t self_index = profile.size();
  for (std::size_t index = 0; index < profile.size(); ++index) {
    if (same_name(profile[index].name, plugin_name)) {
      self_index = index;
      break;
    }
  }

  const auto& masters = plugin.header.masters;
  std::vector<std::size_t> missing_master_indices;
  for (std::size_t master_index = 0; master_index < masters.size(); ++master_index) {
    const std::string master_name(masters[master_index].key.filename());
    std::size_t found = profile.size();
    for (std::size_t index = 0; index < profile.size(); ++index) {
      if (same_name(profile[index].name, master_name)) {
        found = index;
        break;
      }
    }
    if (found == profile.size()) {
      missing_master_indices.push_back(master_index);
      continue;
    }
    if (self_index != profile.size() && found > self_index) {
      report.add("MASTER_ORDER", ValidationSeverity::error, {}, {}, "TES4", "MAST",
                 "Declared master " + master_name + " loads at position " +
                     std::to_string(found) + ", after " + plugin_name + " at position " +
                     std::to_string(self_index) +
                     "; a master must load first or every FormID from it resolves wrong",
                 minimum);
    }
  }

  if (!missing_master_indices.empty()) {
    std::map<fo4::PluginKey, std::size_t> links_by_master;
    for (const auto& link : fo4::collect_form_links(plugin)) {
      if (!link.key.owner().empty()) ++links_by_master[link.key.owner()];
    }
    for (const std::size_t master_index : missing_master_indices) {
      const auto& master_key = masters[master_index].key;
      const std::string master_name(master_key.filename());
      std::string message = "Declared master " + master_name + " (index " +
                            std::to_string(master_index) +
                            ") is not in the active profile, so the game cannot load this plugin";
      if (const auto it = links_by_master.find(master_key); it != links_by_master.end() && it->second > 0) {
        message += "; " + std::to_string(it->second) +
                   " FormLink(s) targeting this unloaded master cannot be verified until it is loaded";
      }
      report.add("MASTER_MISSING", ValidationSeverity::error, {}, {}, "TES4", "MAST",
                 std::move(message), minimum);
    }
  }

  if (self_index == profile.size()) {
    report.add("MASTER_ORDER_UNCHECKED", ValidationSeverity::info, {}, {}, "TES4", "MAST",
               plugin_name +
                   " is not in the active profile, so master load order was not compared",
               minimum);
  }
}

void check_hedr(const fo4::Plugin& plugin,
                ValidationSeverity minimum,
                ValidationReport& report) {
  const auto expected = fo4::expected_hedr_record_count(plugin);
  const auto stored = fo4::written_hedr_record_count(plugin).value_or(plugin.header.record_count);
  if (stored != expected) {
    report.add("HEDR_RECORD_COUNT_MISMATCH", ValidationSeverity::warning, {}, {}, "TES4", "HEDR",
               "HEDR numRecords is " + std::to_string(stored) +
                   " but the file holds " + std::to_string(expected) +
                   " records and groups; repair_hedr_count rewrites it, and so does a save "
                   "that adds or removes a record",
               minimum);
  }

  const auto master_count = plugin.header.masters.size();
  std::uint32_t highest = 0;
  bool saw_own = false;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    const auto raw = record->header.form_id;
    if (raw.is_created() || raw.is_runtime_light()) continue;
    if (static_cast<std::size_t>(raw.index_byte()) != master_count) continue;
    saw_own = true;
    highest = std::max(highest, raw.local_24());
  }
  if (saw_own && plugin.header.next_form_id <= highest) {
    report.add("HEDR_NEXT_OBJECT_ID", ValidationSeverity::error, {}, {}, "TES4", "HEDR",
               "HEDR nextObjectId 0x" + hex_form_id(plugin.header.next_form_id) +
                   " is not above the highest own local FormID 0x" + hex_form_id(highest) +
                   ", so the next created record would collide",
               minimum);
  }
}

void check_record_form_ids(const fo4::Plugin& plugin,
                           ValidationSeverity minimum,
                           ValidationReport& report) {
  const auto master_count = static_cast<std::uint8_t>(
      std::min<std::size_t>(plugin.header.masters.size(), 0xFDu));
  std::unordered_set<std::uint32_t> seen;

  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    const auto raw = record->header.form_id;
    const auto form_key = record->form_key.to_string();
    const auto record_type = record->header.signature.to_string();
    const auto editor_id = editor_id_of(*record);

    if (raw.index_byte() > master_count) {
      report.add("FORM_ID_MASTER_OUT_OF_RANGE", ValidationSeverity::error, form_key, editor_id,
                 record_type, "FORMID",
                 "FormID index byte " + std::to_string(raw.index_byte()) + " is past the " +
                     std::to_string(plugin.header.masters.size()) +
                     " declared masters, so it names a plugin this file does not list",
                 minimum);
    }

    if (seen.count(raw.value()) != 0) {
      report.add("DUPLICATE_FORM_ID", ValidationSeverity::error, form_key, editor_id, record_type,
                 "FORMID",
                 "FormID 0x" + hex_form_id(raw.value()) +
                     " appears more than once; only one copy can win",
                 minimum);
      continue;
    }
    seen.insert(raw.value());
  }
}

void check_nvnm(const fo4::Record& record,
                ValidationSeverity minimum,
                ValidationReport& report) {
  const auto* nvnm = find_subrecord(record, fo4::Signature::from_string("NVNM"));
  if (nvnm == nullptr) return;
  const bool is_navm = record.header.signature == fo4::Signature::from_string("NAVM");
  const bool is_stat = record.header.signature == fo4::Signature::from_string("STAT");
  if (is_navm && record.header.form_version < 128) return;

  const auto record_type = record.header.signature.to_string();
  const auto form_key = record.form_key.to_string();
  const auto editor_id = editor_id_of(record);

  std::string error;
  const auto parsed = fo4::parse_raw_nvnm(nvnm->data, &error);
  if (!parsed) {
    report.add("NVNM_MALFORMED", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
               record_type + " NVNM subrecord failed structure check: " + error, minimum);
    return;
  }

  constexpr std::uint32_t k_invalid_triangle_flags = 0xFFF8E128u;
  for (std::size_t i = 0; i < parsed->triangles.size(); ++i) {
    const auto& tri = parsed->triangles[i];
    for (const auto v : tri.vertices) {
      if (v >= parsed->vertices.size()) {
        report.add("NVNM_INVALID_INDEX", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
                   "NVNM triangle " + std::to_string(i) + " references vertex " + std::to_string(v) +
                       " past vertex count " + std::to_string(parsed->vertices.size()),
                   minimum);
        return;
      }
    }
    for (std::size_t e = 0; e < tri.edges.size(); ++e) {
      if (tri.edge_is_extra(e)) {
        const auto extra = static_cast<std::size_t>(static_cast<std::uint16_t>(tri.edges[e]));
        if (extra >= parsed->edge_link_count) {
          report.add("NVNM_INVALID_INDEX", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
                     "NVNM triangle " + std::to_string(i) + " edge " + std::to_string(e) +
                         " marks extra-edge index " + std::to_string(extra) + " past edge link count " +
                         std::to_string(parsed->edge_link_count),
                     minimum);
          return;
        }
      } else if (tri.edges[e] != -1 &&
                 (tri.edges[e] < 0 || static_cast<std::size_t>(tri.edges[e]) >= parsed->triangles.size())) {
        report.add("NVNM_INVALID_INDEX", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
                   "NVNM triangle " + std::to_string(i) + " edge " + std::to_string(e) +
                       " references triangle " + std::to_string(tri.edges[e]) + " outside 0.." +
                       std::to_string(parsed->triangles.size()),
                   minimum);
        return;
      }
    }
    const bool bad_flags = (tri.flags & k_invalid_triangle_flags) != 0u;
    const bool bad_stat_traversal = is_stat && tri.traversal != 0u;
    const bool bad_height = !std::isfinite(tri.clearance);
    if (bad_flags || bad_stat_traversal || bad_height) {
      report.add("NVNM_TRIANGLE_FLAGS", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
                 "NVNM triangle " + std::to_string(i) + " has invalid or misaligned fields (traversal=" +
                     std::to_string(static_cast<unsigned>(tri.traversal)) + ", flags=0x" + hex_form_id(tri.flags) +
                     "); expected 21-byte layout (u16 v[3], i16 edge[3], f32 height, u8 traversal, u32 flags)",
                 minimum);
      return;
    }
  }
  for (std::size_t c = 0; c < parsed->grid.cells.size(); ++c) {
    for (const auto tri_index : parsed->grid.cells[c]) {
      if (tri_index >= parsed->triangles.size()) {
        report.add("NVNM_INVALID_INDEX", ValidationSeverity::error, form_key, editor_id, record_type, "NVNM",
                   "NVNM grid cell " + std::to_string(c) + " references triangle " + std::to_string(tri_index) +
                       " past triangle count " + std::to_string(parsed->triangles.size()),
                   minimum);
        return;
      }
    }
  }
}

void check_record_shape(const fo4::Plugin& plugin,
                        const fo4::Record& record,
                        ValidationSeverity minimum,
                        ValidationReport& report) {
  check_nvnm(record, minimum, report);
  const auto record_type = record.header.signature.to_string();
  const auto form_key = record.form_key.to_string();
  const auto editor_id = editor_id_of(record);

  for (const auto& required : required_subrecords()) {
    if (required.record != record.header.signature) continue;
    if (fo4::is_partial_form(record)) break;
    if (find_subrecord(record, required.subrecord) != nullptr) continue;
    report.add("REQUIRED_SUBRECORD_MISSING", ValidationSeverity::error, form_key, editor_id,
               record_type, required.subrecord.to_string(),
               record_type + " has no " + required.subrecord.to_string() +
                   " subrecord, which this record type requires",
               minimum);
  }

  if (has_effect_list(record.header.signature)) {
    std::size_t effect_count = 0;
    std::string failure;
    try {
      effect_count = fo4::forms::read_magic_effects(plugin, record).size();
    } catch (const std::exception& error) {
      failure = error.what();
    }
    if (!failure.empty()) {
      report.add("EFFECT_LIST_UNREADABLE", ValidationSeverity::warning, form_key, editor_id,
                 record_type, "EFID", "Effect list could not be decoded: " + failure, minimum);
    } else if (effect_count == 0) {
      report.add("EFFECT_LIST_EMPTY", ValidationSeverity::warning, form_key, editor_id,
                 record_type, "EFID",
                 record_type +
                     " declares no magic effects, so using it has no effect at all",
                 minimum);
    }
  }

  if (record.header.signature != fo4::Signature::from_string("QUST")) return;
  const auto* vmad = find_subrecord(record, fo4::Signature::from_string("VMAD"));
  if (vmad == nullptr) return;
  try {
    if (fo4::read_vmad_scripts(vmad->data).scripts.empty()) return;
  } catch (const std::exception&) {
    return;
  }

  bool known = false;
  const bool enabled = is_start_game_enabled(record, known);
  if (!known) {
    if (fo4::is_partial_form(record)) return;
    report.add("QUEST_START_GAME_UNKNOWN", ValidationSeverity::warning, form_key, editor_id,
               record_type, "DNAM",
               "QUST DNAM is missing or shorter than 2 bytes, so Start Game Enabled cannot be read",
               minimum);
    return;
  }
  if (!enabled) {
    report.add("QUEST_SCRIPT_NOT_START_ENABLED", ValidationSeverity::info, form_key, editor_id,
               record_type, "DNAM",
               "QUST carries a VMAD script but Start Game Enabled (DNAM bit 0) is clear, so the "
               "quest does not start on game load; it runs only once SetStage or Start() starts it",
               minimum);
  }
}

void check_navmesh_index(const fo4::Plugin& plugin,
                         ValidationSeverity minimum,
                         ValidationReport& report) {
  std::vector<const fo4::Record*> navmeshes;
  bool has_navi = false;
  std::set<fo4::FormKey> indexed_navmeshes;
  const auto form_id_context = fo4::plugin_form_id_context(plugin);

  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_navm) {
      if (!record->header.flags.is_deleted()) {
        navmeshes.push_back(record);
      }
      continue;
    }
    if (record->header.signature != fo4::sig_navi) continue;
    has_navi = true;
    for (const auto& subrecord : record->subrecords) {
      if (subrecord.signature != fo4::sig_nvmi) continue;
      if (subrecord.data.size() < 4u) continue;
      const std::uint32_t navm_id =
          static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[0])) |
          (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[1])) << 8u) |
          (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[2])) << 16u) |
          (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[3])) << 24u);
      try {
        indexed_navmeshes.insert(
            fo4::resolve_plugin_form_id(fo4::RawFormId{navm_id}, form_id_context));
      } catch (const std::exception&) {
        continue;
      }
    }
  }

  if (navmeshes.empty()) return;

  if (!has_navi) {
    for (const auto* navm : navmeshes) {
      report.add("NAVM_MISSING_NAVI", ValidationSeverity::warning,
                 navm->form_key.to_string(), editor_id_of(*navm), "NAVM", "NAVI",
                 "Plugin defines NAVM 0x" + hex_form_id(navm->header.form_id.value()) +
                     " without a NAVI navigation mesh info map record; rebuild or update NAVI/NVMI "
                     "to prevent broken NPC pathing or CTDs",
                 minimum);
    }
    return;
  }

  for (const auto* navm : navmeshes) {
    if (indexed_navmeshes.count(navm->form_key) != 0u) continue;
    report.add("NAVM_MISSING_NVMI", ValidationSeverity::warning,
               navm->form_key.to_string(), editor_id_of(*navm), "NAVM", "NVMI",
               "NAVM 0x" + hex_form_id(navm->header.form_id.value()) +
                   " has no matching NVMI entry in the plugin's NAVI record; update NAVI/NVMI "
                   "to prevent broken NPC pathing or CTDs",
               minimum);
  }
}

}  // namespace

std::string_view validation_severity_name(ValidationSeverity severity) {
  switch (severity) {
    case ValidationSeverity::error: return "error";
    case ValidationSeverity::warning: return "warning";
    case ValidationSeverity::info: return "info";
  }
  return "info";
}

bool parse_validation_severity(std::string_view text, ValidationSeverity& out) {
  const auto value = detail::ascii_lower(text);
  if (value == "error") {
    out = ValidationSeverity::error;
    return true;
  }
  if (value == "warning") {
    out = ValidationSeverity::warning;
    return true;
  }
  if (value == "info") {
    out = ValidationSeverity::info;
    return true;
  }
  return false;
}

void ValidationReport::add(std::string code,
                           ValidationSeverity severity,
                           std::string form_key,
                           std::string editor_id,
                           std::string record_type,
                           std::string field,
                           std::string message,
                           ValidationSeverity minimum) {
  if (severity < minimum) return;
  ValidationFinding finding;
  finding.code = std::move(code);
  finding.severity = severity;
  finding.form_key = std::move(form_key);
  finding.editor_id = std::move(editor_id);
  finding.record_type = std::move(record_type);
  finding.field = std::move(field);
  finding.message = std::move(message);
  switch (severity) {
    case ValidationSeverity::error: ++errors; break;
    case ValidationSeverity::warning: ++warnings; break;
    case ValidationSeverity::info: ++infos; break;
  }
  findings.push_back(std::move(finding));
}

void ValidationReport::sort() {
  std::stable_sort(findings.begin(), findings.end(),
                   [](const ValidationFinding& left, const ValidationFinding& right) {
                     if (left.severity != right.severity) return left.severity > right.severity;
                     if (left.code != right.code) return left.code < right.code;
                     return left.form_key < right.form_key;
                   });
}

ValidationReport validate_plugin(const PluginValidationOptions& options) {
  ValidationReport report;

  if (options.plugin == nullptr) {
    report.add("PLUGIN_INPUT_MISSING", ValidationSeverity::error, {}, {}, {}, {},
               "No plugin was supplied to the validator", options.minimum);
    return report;
  }

  const auto& plugin = *options.plugin;

  if (options.profile != nullptr) {
    check_masters(plugin, *options.profile, options.minimum, report);
  } else {
    report.add("MASTER_CHECK_SKIPPED", ValidationSeverity::info, {}, {}, "TES4", "MAST",
               "No active profile was supplied, so master presence and load order "
               "were not checked",
               options.minimum);
  }

  check_hedr(plugin, options.minimum, report);
  check_record_form_ids(plugin, options.minimum, report);
  check_navmesh_index(plugin, options.minimum, report);
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    check_record_shape(plugin, *record, options.minimum, report);
  }

  if (options.contract != nullptr) {
    validate_plugin_contract(plugin, *options.contract, options.minimum, report);
  }

  report.sort();
  return report;
}

}  // namespace fo4::checks
