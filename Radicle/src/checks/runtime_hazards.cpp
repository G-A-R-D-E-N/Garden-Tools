#include "fo4/checks/runtime_hazards.hpp"

#include "fo4/checks/plugin_validation.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/text/encoding.hpp"

#include "runtime_hazards_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fo4::checks {
namespace hazards {

void Scan::add(const Rule& rule, const Record& record, std::string message) {
  std::optional<Record> scratch;
  const auto editor_id = editor_id_of(transient_view(record, scratch)).value_or(std::string{});
  rows.push_back({{"code", rule.code},
                  {"severity", rule.severity},
                  {"formKey", record.form_key.to_string()},
                  {"signature", record.header.signature.to_string()},
                  {"editorId", text::bytes_to_utf8(editor_id)},
                  {"message", std::move(message)},
                  {"basis", rule.basis}});
}

const env::RecordRef* Scan::own(const FormKey& key) const {
  for (const auto& version : env.versions(key)) {
    if (version.plugin == plugin) return &version;
  }
  return nullptr;
}

}  // namespace hazards

namespace {

using hazards::Rule;
using hazards::Scan;

constexpr auto k_lvli = Signature::from_string("LVLI");
constexpr auto k_lvln = Signature::from_string("LVLN");
constexpr auto k_lvsp = Signature::from_string("LVSP");
constexpr auto k_lvlo = Signature::from_string("LVLO");
constexpr auto k_lctn = Signature::from_string("LCTN");
constexpr auto k_pnam = Signature::from_string("PNAM");
constexpr auto k_vmad = Signature::from_string("VMAD");
constexpr auto k_qust = Signature::from_string("QUST");
constexpr auto k_info = Signature::from_string("INFO");
constexpr auto k_scen = Signature::from_string("SCEN");
constexpr auto k_pack = Signature::from_string("PACK");
constexpr auto k_perk = Signature::from_string("PERK");
constexpr auto k_ligh = Signature::from_string("LIGH");
constexpr auto k_npc = Signature::from_string("NPC_");

constexpr std::size_t k_leveled_list_limit = 255;
constexpr unsigned k_bound_fragment_version = 3;
constexpr unsigned k_read_fragment_version = 2;

constexpr Rule k_list_limit{"LEVELED_LIST_OVER_255", "error", "TESLeveledList::InsertLeveledEntry 0x14015bb10"};
constexpr Rule k_list_cycle{"LEVELED_LIST_CYCLE", "error",
                            "TESLeveledList::ForEachNonListFormRecursive 0x140485000"};
constexpr Rule k_location_cycle{"LOCATION_PARENT_CYCLE", "error", "BGSLocation::LoadLocation 0x14037f750"};
constexpr Rule k_fragments_unread{"SCRIPT_FRAGMENTS_UNREAD", "warning",
                                  "GameScript::ObjectBindPolicy::ReadExtraInfo 0x14131d100"};
constexpr Rule k_fragments_unbound{"SCRIPT_FRAGMENTS_UNBOUND", "warning",
                                   "GameScript::ObjectBindPolicy::ReadQuestFragmentExtraInfo 0x14131e200"};

bool is_leveled_list(Signature signature) {
  return signature == k_lvli || signature == k_lvln || signature == k_lvsp;
}

bool has_fragments(Signature signature) {
  return signature == k_qust || signature == k_info || signature == k_scen || signature == k_pack ||
         signature == k_perk;
}

void check_list_size(Scan& scan, const Record& record) {
  const auto entries = static_cast<std::size_t>(std::count_if(
      record.subrecords.begin(), record.subrecords.end(),
      [](const Subrecord& sub) { return sub.signature == k_lvlo; }));
  if (entries <= k_leveled_list_limit) return;
  scan.add(k_list_limit, record,
           "Leveled list has " + std::to_string(entries) +
               " entries; the game counts entries in one byte, so the count wraps past 255 and entries are lost");
}

// Whether the fragment block names a script; the name follows the record type's own block header.
bool names_fragment_script(Signature signature, std::span<const std::byte> block) {
  const std::size_t at = signature == k_qust ? 3 : signature == k_perk ? 1 : 2;
  if (block.size() < at + 2) return false;
  return block[at] != std::byte{0} || block[at + 1] != std::byte{0};
}

void check_fragment_version(Scan& scan, const Record& record) {
  const auto* vmad = find_subrecord(record, k_vmad);
  if (vmad == nullptr) return;
  const auto unreadable = [&](const std::string& reason) {
    scan.warnings.push_back(record.form_key.to_string() + ": VMAD fragment block not checked: " + reason);
  };
  try {
    const auto scripts = read_vmad_scripts(vmad->data);
    if (scripts.unsupported) return unreadable("a script property could not be read");
    if (scripts.trailing_bytes == 0 || scripts.trailing_bytes > vmad->data.size()) return;
    const auto block = std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes);
    const auto version = std::to_integer<unsigned>(block.front());
    if (version >= k_bound_fragment_version) return;
    const auto found = "Script fragment block has version " + std::to_string(version);
    if (version < k_read_fragment_version) {
      scan.add(k_fragments_unread, record,
               found + "; the game does not read a block older than version 2, so its fragments never run");
    } else if (names_fragment_script(record.header.signature, block)) {
      scan.add(k_fragments_unbound, record,
               found + "; the game reads only a bare script name before version 3, so no properties are bound");
    }
  } catch (const std::exception& error) {
    unreadable(error.what());
  }
}

std::string chain_text(const std::vector<FormKey>& chain) {
  std::string out;
  for (const auto& key : chain) {
    if (!out.empty()) out += " -> ";
    out += key.to_string();
  }
  return out;
}

void check_list_cycles(Scan& scan) {
  std::vector<const Plugin*> order;
  for (std::size_t index = 0; index < scan.env.plugins().size(); ++index) order.push_back(&scan.env.plugin(index));
  for (const auto& cycle : find_leveled_list_cycles(order)) {
    for (const auto& key : cycle) {
      const auto* ref = scan.own(key);
      if (ref == nullptr) continue;
      scan.add(k_list_cycle, *ref->record,
               "Leveled list nests itself: " + chain_text(cycle) +
                   "; the game follows nested lists with no visited check");
      break;
    }
  }
}

std::optional<FormKey> parent_location(const env::Environment& env, const env::RecordRef& ref) {
  std::optional<Record> scratch;
  const auto* parent = find_subrecord(transient_view(*ref.record, scratch), k_pnam);
  if (parent == nullptr || parent->data.size() < sizeof(std::uint32_t)) return std::nullopt;
  std::uint32_t raw = 0;
  std::memcpy(&raw, parent->data.data(), sizeof raw);
  if (raw == 0) return std::nullopt;
  try {
    return env.resolve_link(ref, RawFormId{raw});
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void check_location_cycles(Scan& scan, const std::vector<FormKey>& locations) {
  std::set<FormKey> settled;
  for (const auto& start : locations) {
    std::vector<FormKey> path;
    std::optional<FormKey> current = start;
    while (current && !settled.contains(*current)) {
      const auto repeated = std::find(path.begin(), path.end(), *current);
      if (repeated != path.end()) {
        std::vector<FormKey> cycle(repeated, path.end());
        cycle.push_back(*current);
        for (const auto& key : cycle) {
          const auto* ref = scan.own(key);
          if (ref == nullptr) continue;
          scan.add(k_location_cycle, *ref->record,
                   "Location parents form a loop: " + chain_text(cycle) +
                       "; the game loads parents recursively with no visited check");
          break;
        }
        break;
      }
      const auto* winner = scan.env.winner(*current);
      if (winner == nullptr || winner->record->header.signature != k_lctn ||
          winner->record->header.flags.is_deleted()) {
        break;
      }
      path.push_back(*current);
      current = parent_location(scan.env, *winner);
    }
    settled.insert(path.begin(), path.end());
  }
}

void check_record(Scan& scan, const Record& record) {
  const auto signature = record.header.signature;
  hazards::check_layout(scan, record);
  hazards::check_model_info(scan, record);
  hazards::check_navmesh(scan, record);
  if (is_leveled_list(signature)) check_list_size(scan, record);
  if (has_fragments(signature)) check_fragment_version(scan, record);
  if (signature == k_ligh) hazards::check_shadow_light(scan, record);
  if (signature == k_npc) {
    hazards::check_self_template(scan, record);
    hazards::check_combat_only_packages(scan, record);
  }
}

}  // namespace

nlohmann::json scan_runtime_hazards(const env::Environment& env, std::size_t plugin) {
  Scan scan{env, plugin};
  bool any_list = false;
  std::vector<FormKey> locations;
  for (const auto* original : collect_records(env.plugin(plugin))) {
    const auto signature = original->header.signature;
    any_list |= is_leveled_list(signature);
    if (original->header.flags.is_deleted()) continue;
    if (signature == k_lctn) locations.push_back(original->form_key);
    std::optional<Record> scratch;
    const Record& record = transient_view(*original, scratch);
    if (record.undecodable) {
      scan.warnings.push_back(record.form_key.to_string() + ": record could not be decoded and was not checked");
      continue;
    }
    check_record(scan, record);
  }
  if (any_list) check_list_cycles(scan);
  check_location_cycles(scan, locations);
  hazards::check_quest_alias_events(scan);
  hazards::check_face_parts(scan);
  hazards::check_fire_descriptors(scan);
  return {{"plugin", std::string(env.plugins()[plugin].key.filename())},
          {"rows", std::move(scan.rows)},
          {"warnings", std::move(scan.warnings)}};
}

}  // namespace fo4::checks
