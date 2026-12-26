#include "runtime_hazards_internal.hpp"

#include "fo4/environment/navmesh.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace fo4::checks::hazards {
namespace {

// Constraint: CRC of the PathingCell class name, written into every navmesh and navmesh info row.
constexpr std::uint32_t k_pathing_cell_crc = 0xA5E9A03Cu;
constexpr std::uint32_t k_standard_descriptor = 0x1EEF540Au;
constexpr std::uint32_t k_shadow_spotlight = 0x400u;
constexpr std::uint32_t k_tri_part = 1u;
constexpr float k_minimum_shadow_near_clip = 1.0f;

constexpr Rule k_combat_package{
    "COMBAT_ONLY_PACKAGE", "warning",
    "BGSProcedureHoldPosition::Process 0x1406e3ef0; vanilla: 0 of 957 NPC_ packages only hold position"};
constexpr Rule k_navmesh_crc{"NAVMESH_CRC", "warning", "vanilla: all 12558 NAVM.NVNM carry this CRC"};
constexpr Rule k_navi_shape{"NAVI_SHAPE", "warning",
                            "vanilla: all 7 NAVI records override one record, with NVER 15 and 12568 whole NVMI rows"};
constexpr Rule k_model_info{"MODEL_INFO_INVALID", "warning",
                            "vanilla: all 44490 model blocks and 153 PROJ.NAM2 at form version 131 have this layout"};
constexpr Rule k_near_clip{"SHADOW_NEAR_CLIP", "warning",
                           "vanilla: all 113 shadow spotlights have a near clip of 1 or more"};
constexpr Rule k_self_template{"TEMPLATE_SELF_REFERENCE", "warning",
                               "vanilla: 0 of 29309 NPC_.TPTA slots name their own record"};
constexpr Rule k_alias_event{"ALIAS_EVENT_UNKNOWN", "warning",
                             "SMEN records of the load order; all 1329 vanilla event fills have one"};
constexpr Rule k_face_tri{"FACE_PART_NO_TRI", "warning",
                          "vanilla: all 103 worn face parts with a model have a Tri part"};
constexpr Rule k_loop_files{"SOUND_LOOP_ALTERNATIVES", "warning",
                            "vanilla: 0 of 197 KSSM play a looping descriptor that has several files"};
constexpr Rule k_loop_tail{"SOUND_LOOPING_TAIL", "warning",
                           "vanilla: 0 of 197 KSSM pair a one-shot with a looping tail"};

std::vector<const Record*> live_records(const Plugin& plugin, Signature signature) {
  std::vector<const Record*> out;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == signature && !record->header.flags.is_deleted())
      out.push_back(record);
  }
  return out;
}

// The key a raw form id in the record names, or none for null and unresolvable ids.
std::optional<FormKey> linked(const Scan& scan, const env::RecordRef& ref, std::uint32_t raw) {
  if (raw == 0)
    return std::nullopt;
  try {
    return scan.env.resolve_link(ref, RawFormId{raw});
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

bool filled_string(const Subrecord* sub) {
  return sub != nullptr && !sub->data.empty() && sub->data.front() != std::byte{0};
}

bool model_info_fits(std::span<const std::byte> data) {
  if (data.size() < 20 || u32_at(data, 0) != 4)
    return false;
  const auto textures = static_cast<std::uint64_t>(u32_at(data, 4));
  const auto addons = static_cast<std::uint64_t>(u32_at(data, 8));
  const auto materials = static_cast<std::uint64_t>(u32_at(data, 16));
  return 20 + textures * 12 + addons * 4 + materials * 12 == data.size();
}

void check_navi_override(Scan& scan, const Record& record) {
  if (scan.plugin == 0)
    return;
  const auto master = live_records(scan.env.plugin(0), sig("NAVI"));
  if (master.empty() || master.front()->form_key == record.form_key)
    return;
  scan.add(k_navi_shape, record,
           "NAVI does not override " + master.front()->form_key.to_string() + ", the game master's navmesh info map");
}

struct HeadPart {
  const Record* record{nullptr};
  std::optional<std::uint32_t> type;
  bool has_model{false};
  bool has_tri{false};
  std::vector<FormKey> extras;
};

HeadPart read_head_part(const Scan& scan, const env::RecordRef& ref, const Record& record) {
  HeadPart part;
  part.record = &record;
  const auto& subs = record.subrecords;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    const auto& sub = subs[i];
    if (sub.signature == sig("PNAM"))
      part.type = u32_at(sub.data, 0);
    if (sub.signature == sig("MODL"))
      part.has_model = filled_string(&sub);
    if (sub.signature == sig("HNAM")) {
      if (const auto extra = linked(scan, ref, u32_at(sub.data, 0)))
        part.extras.push_back(*extra);
    }
    if (sub.signature == sig("NAM0") && u32_at(sub.data, 0) == k_tri_part && i + 1 < subs.size() &&
        subs[i + 1].signature == sig("NAM1") && filled_string(&subs[i + 1])) {
      part.has_tri = true;
    }
  }
  return part;
}

// Face, facial hair, eyebrows and teeth move with the face.
bool face_driven(std::uint32_t type) {
  return type == 1 || type == 4 || type == 6 || type == 8;
}

struct Descriptor {
  bool loops{false};
  std::size_t files{0};
};

std::optional<Descriptor> standard_descriptor(const Scan& scan, const FormKey& key) {
  const auto* winner = scan.env.winner(key);
  if (winner == nullptr || winner->record->header.signature != sig("SNDR"))
    return std::nullopt;
  try {
    const auto data = env::decode_sound_descriptor(scan.env, *winner);
    if (data.kind && *data.kind != k_standard_descriptor)
      return std::nullopt;
    return Descriptor{data.controls && env::sound_is_looping((*data.controls)[1]), data.files.size()};
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::string_view name_of(const Subrecord& sub) {
  const std::string_view text{reinterpret_cast<const char*>(sub.data.data()), sub.data.size()};
  return text.substr(0, text.find('\0'));
}

// Whether the package's tree, its own or its template's, runs nothing but HoldPosition.
bool only_holds_position(const Scan& scan, const env::RecordRef& package) {
  std::optional<Record> scratch;
  std::optional<Record> template_scratch;
  const Record* tree = &transient_view(*package.record, scratch);
  if (const auto* use = find_subrecord(*tree, sig("PKCU"))) {
    if (const auto key = linked(scan, package, u32_at(use->data, 4))) {
      const auto* source = scan.env.winner(*key);
      if (source == nullptr || source->record->header.signature != sig("PACK"))
        return false;
      tree = &transient_view(*source->record, template_scratch);
    }
  }
  std::vector<std::string_view> procedures;
  bool in_procedure = false;
  for (const auto& sub : tree->subrecords) {
    if (sub.signature == sig("ANAM"))
      in_procedure = name_of(sub) == "Procedure";
    if (in_procedure && sub.signature == sig("PNAM")) {
      procedures.push_back(name_of(sub));
      in_procedure = false;
    }
  }
  return !procedures.empty() &&
         std::all_of(procedures.begin(), procedures.end(), [](auto name) { return name == "HoldPosition"; });
}

}  // namespace

void check_combat_only_packages(Scan& scan, const Record& record) {
  const auto* ref = scan.own(record.form_key);
  if (ref == nullptr)
    return;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig("PKID"))
      continue;
    const auto key = linked(scan, *ref, u32_at(sub.data, 0));
    const auto* package = key ? scan.env.winner(*key) : nullptr;
    if (package == nullptr || package->record->header.signature != sig("PACK") ||
        package->record->header.flags.is_deleted() || !only_holds_position(scan, *package)) {
      continue;
    }
    scan.add(k_combat_package, record,
             "Package " + key->to_string() +
                 " only holds position through the combat controller, so it does nothing out of combat");
  }
}

void check_model_info(Scan& scan, const Record& record) {
  if (record.header.form_version < k_current_form_version)
    return;
  constexpr std::array k_blocks{sig("MODT"), sig("MO2T"), sig("MO3T"), sig("MO4T"), sig("MO5T"), sig("DMDT")};
  for (const auto& sub : record.subrecords) {
    bool is_block = record.header.signature == sig("PROJ") && sub.signature == sig("NAM2");
    for (const auto block : k_blocks)
      is_block = is_block || sub.signature == block;
    if (!is_block || model_info_fits(sub.data))
      continue;
    scan.add(k_model_info, record,
             sub.signature.to_string() + " model info does not match its own counts (" +
                 std::to_string(sub.data.size()) + " bytes)");
  }
}

void check_navmesh(Scan& scan, const Record& record) {
  if (record.header.signature == sig("NAVM")) {
    const auto* mesh = find_subrecord(record, sig("NVNM"));
    if (mesh == nullptr || mesh->data.size() < 8 || u32_at(mesh->data, 4) == k_pathing_cell_crc)
      return;
    scan.add(k_navmesh_crc, record, "NAVM.NVNM does not carry the PathingCell CRC");
    return;
  }
  if (record.header.signature != sig("NAVI"))
    return;
  check_navi_override(scan, record);
  const auto* ref = scan.own(record.form_key);
  if (ref == nullptr)
    return;
  try {
    std::size_t wrong = 0;
    for (const auto& info : env::decode_navmesh_info(scan.env, *ref)) {
      wrong += info.parent.crc != k_pathing_cell_crc ? 1u : 0u;
    }
    if (wrong != 0) {
      scan.add(k_navmesh_crc, record, std::to_string(wrong) + " NAVI.NVMI row(s) do not carry the PathingCell CRC");
    }
  } catch (const std::exception& error) {
    scan.add(k_navi_shape, record, std::string("NAVI cannot be read: ") + error.what());
  }
}

void check_shadow_light(Scan& scan, const Record& record) {
  const auto* data = find_subrecord(record, sig("DATA"));
  if (data == nullptr || data->data.size() < 28)
    return;
  if ((u32_at(data->data, 12) & k_shadow_spotlight) == 0)
    return;
  float near_clip = 0.0f;
  std::memcpy(&near_clip, data->data.data() + 24, sizeof near_clip);
  if (near_clip >= k_minimum_shadow_near_clip)
    return;
  scan.add(k_near_clip, record,
           "Shadow spotlight has a near clip of " + std::to_string(near_clip) + "; its shadow depth range collapses");
}

void check_self_template(Scan& scan, const Record& record) {
  const auto* slots = find_subrecord(record, sig("TPTA"));
  const auto* ref = scan.own(record.form_key);
  if (slots == nullptr || ref == nullptr)
    return;
  for (std::size_t slot = 0; slot * 4 + 4 <= slots->data.size(); ++slot) {
    const auto target = linked(scan, *ref, u32_at(slots->data, slot * 4));
    if (!target || *target != record.form_key)
      continue;
    scan.add(k_self_template, record, "Template slot " + std::to_string(slot) + " names the actor itself");
  }
}

void check_quest_alias_events(Scan& scan) {
  const auto quests = live_records(scan.env.plugin(scan.plugin), sig("QUST"));
  if (quests.empty())
    return;
  std::map<FormKey, std::uint32_t> codes;
  for (std::size_t index = 0; index < scan.env.plugins().size(); ++index) {
    for (const auto* original : live_records(scan.env.plugin(index), sig("SMEN"))) {
      const auto* winner = scan.env.winner(original->form_key);
      if (winner == nullptr || winner->plugin != index || winner->record->header.flags.is_deleted())
        continue;
      std::optional<Record> scratch;
      const auto* code = find_subrecord(transient_view(*original, scratch), sig("ENAM"));
      if (code != nullptr && code->data.size() >= 4)
        codes.insert_or_assign(original->form_key, u32_at(code->data, 0));
    }
  }
  // A later plugin's override replaces the node's event code.
  std::set<std::uint32_t> events;
  for (const auto& [node, code] : codes)
    events.insert(code);
  bool unchecked = false;
  for (const auto* original : quests) {
    std::optional<Record> scratch;
    const Record& quest = transient_view(*original, scratch);
    for (const auto& sub : quest.subrecords) {
      if (sub.signature != sig("ALFE") || sub.data.size() < 4)
        continue;
      if (events.empty()) {
        unchecked = true;
      } else if (!events.contains(u32_at(sub.data, 0))) {
        const std::string code(reinterpret_cast<const char*>(sub.data.data()), 4);
        scan.add(k_alias_event, quest,
                 "An alias fills from story event " + code + ", which has no story manager node, so it never fills");
      }
    }
  }
  if (unchecked)
    scan.warnings.push_back("Alias story events not checked: no SMEN record is loaded");
}

void check_face_parts(Scan& scan) {
  const auto& plugin = scan.env.plugin(scan.plugin);
  std::set<FormKey> worn;
  for (std::size_t index = 0; index < scan.env.plugins().size(); ++index) {
    for (const auto* original : live_records(scan.env.plugin(index), sig("NPC_"))) {
      const auto* winner = scan.env.winner(original->form_key);
      if (winner == nullptr || winner->plugin != index || winner->record->header.flags.is_deleted())
        continue;
      std::optional<Record> scratch;
      for (const auto& sub : transient_view(*original, scratch).subrecords) {
        if (sub.signature != sig("PNAM"))
          continue;
        if (const auto part = linked(scan, *winner, u32_at(sub.data, 0)))
          worn.insert(*part);
      }
    }
  }
  if (worn.empty())
    return;
  std::set<FormKey> extras;
  for (std::size_t index = 0; index < scan.env.plugins().size(); ++index) {
    for (const auto* original : live_records(scan.env.plugin(index), sig("HDPT"))) {
      const auto* winner = scan.env.winner(original->form_key);
      if (winner == nullptr || winner->plugin != index || winner->record->header.flags.is_deleted())
        continue;
      if (!worn.contains(original->form_key))
        continue;
      std::optional<Record> scratch;
      const HeadPart part = read_head_part(scan, *winner, transient_view(*original, scratch));
      const bool parent = part.type == 1u || part.type == 2u || part.type == 4u;
      if (parent)
        extras.insert(part.extras.begin(), part.extras.end());
    }
  }
  std::vector<std::optional<Record>> scratches;
  const auto records = live_records(plugin, sig("HDPT"));
  scratches.resize(records.size());
  std::vector<HeadPart> parts;
  for (std::size_t i = 0; i < records.size(); ++i) {
    const auto* ref = scan.own(records[i]->form_key);
    if (ref != nullptr)
      parts.push_back(read_head_part(scan, *ref, transient_view(*records[i], scratches[i])));
  }
  for (const auto& part : parts) {
    const bool parent = part.type == 1u || part.type == 2u || part.type == 4u;
    if (parent && worn.contains(part.record->form_key))
      extras.insert(part.extras.begin(), part.extras.end());
  }
  for (const auto& part : parts) {
    const auto& key = part.record->form_key;
    const bool driven = part.type && face_driven(*part.type) && worn.contains(key);
    if ((!driven && !extras.contains(key)) || !part.has_model || part.has_tri)
      continue;
    scan.add(k_face_tri, *part.record,
             "Worn face part has no Tri part, so it stays still while the face talks and emotes");
  }
}

void check_fire_descriptors(Scan& scan) {
  for (const auto* original : live_records(scan.env.plugin(scan.plugin), sig("KSSM"))) {
    const auto* ref = scan.own(original->form_key);
    if (ref == nullptr)
      continue;
    std::optional<Record> scratch;
    const Record& record = transient_view(*original, scratch);
    std::optional<FormKey> primary;
    std::vector<FormKey> tails;
    for (const auto& sub : record.subrecords) {
      if (sub.signature == sig("DNAM"))
        primary = linked(scan, *ref, u32_at(sub.data, 0));
      if (sub.signature != sig("RNAM"))
        continue;
      if (const auto tail = linked(scan, *ref, u32_at(sub.data, 4)))
        tails.push_back(*tail);
    }
    bool one_shot = false;
    std::vector<FormKey> played = tails;
    if (primary) {
      played.insert(played.begin(), *primary);
      const auto found = standard_descriptor(scan, *primary);
      one_shot = found && !found->loops;
    }
    for (const auto& key : played) {
      const auto found = standard_descriptor(scan, key);
      if (!found || !found->loops || found->files <= 1)
        continue;
      scan.add(k_loop_files, record,
               "Plays looping descriptor " + key.to_string() + " with " + std::to_string(found->files) +
                   " files; one of them is picked and repeated");
    }
    if (!one_shot)
      continue;
    for (const auto& key : tails) {
      const auto found = standard_descriptor(scan, key);
      if (!found || !found->loops)
        continue;
      scan.add(k_loop_tail, record,
               "Fires a one-shot with looping reverb tail " + key.to_string() +
                   "; each shot starts a tail that never stops");
      break;
    }
  }
}

}  // namespace fo4::checks::hazards
