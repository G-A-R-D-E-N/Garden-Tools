#include "fo4/checks/check_errors.hpp"

#include "check_dialogue.hpp"
#include "check_errors_internal.hpp"
#include "check_errors_records.hpp"
#include "fo4/core/constants.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/formlink_slots.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace fo4 {
namespace {

struct GameMasterLinkExemption {
  Signature record;
  Signature subrecord;
};

constexpr std::array<GameMasterLinkExemption, 7> k_game_master_link_exemptions{{
    {sig_rfgp, sig_rnam},
    {sig_regn, sig_wnam},
    {sig_refr, sig_xrfg},
    {sig_refr, sig_xmsp},
    {sig_refr, sig_xlkr},
    {sig_achr, sig_xlcn},
    {sig_scco, sig_snam},
}};

bool is_leveled(Signature signature) noexcept {
  return signature == sig_lvli || signature == sig_lvln || signature == sig_lvsp;
}

std::map<FormKey, WinnerInfo> winning_records(std::span<const Plugin* const> load_order) {
  std::map<FormKey, WinnerInfo> winners;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    for (const auto* record : collect_first_records(*plugin)) {
      if (record->form_key.owner().filename().empty()) continue;
      winners[record->form_key] = make_winner_info(*record, *plugin);
    }
  }
  return winners;
}

struct SlotTargets {
  bool wildcard{false};
  std::span<const Signature> targets;
  bool nullable{true};
  std::string_view path;
};

// Invariant: the official masters store an empty value in these slots, so a schema row that is not nullable must not report them.
constexpr std::array<std::string_view, 3> k_empty_reference_exemptions{
    "PACK\\CombatStyle", "INFO\\Emotion", "NPC_\\ActorSoundSound"};

constexpr std::size_t k_ctda_compare = 4;
constexpr std::size_t k_ctda_function = 8;
constexpr std::size_t k_ctda_param1 = 12;
constexpr std::size_t k_ctda_param2 = 16;
constexpr std::size_t k_ctda_run_on = 20;
constexpr std::size_t k_ctda_reference = 24;

constexpr std::array<Signature, 1> k_glob_targets{Signature::from_string("GLOB")};
constexpr std::array<Signature, 12> k_reference_targets{
    Signature::from_string("NULL"), Signature::from_string("PLYR"), Signature::from_string("ACHR"),
    Signature::from_string("REFR"), Signature::from_string("PGRE"), Signature::from_string("PHZD"),
    Signature::from_string("PMIS"), Signature::from_string("PARW"), Signature::from_string("PBAR"),
    Signature::from_string("PBEA"), Signature::from_string("PCON"), Signature::from_string("PFLA")};

template <typename T>
T read_payload(const Subrecord& sub, std::size_t offset) {
  T value{};
  std::memcpy(&value, sub.data.data() + offset, sizeof(T));
  return value;
}

const Subrecord* nth_subrecord(const Record& record, Signature signature, std::size_t ordinal) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == signature && ordinal-- == 0) return &sub;
  }
  return nullptr;
}

std::optional<SlotTargets> ctda_slot_targets(const Record& record, std::size_t ordinal,
                                             std::size_t offset) {
  const auto* sub = nth_subrecord(record, sig_ctda, ordinal);
  if (sub == nullptr) return std::nullopt;
  if (offset == k_ctda_compare) return SlotTargets{false, k_glob_targets, true, {}};
  if (offset == k_ctda_reference) return SlotTargets{false, k_reference_targets, true, {}};
  if (offset != k_ctda_param1 && offset != k_ctda_param2) return std::nullopt;
  const auto* desc = schema::condition_function(read_payload<std::uint16_t>(*sub, k_ctda_function));
  if (desc == nullptr) return std::nullopt;
  const auto* type = desc->parameters[offset == k_ctda_param1 ? 0 : 1];
  if (type == nullptr || type->kind != schema::ConditionParameterKind::form_link ||
      type->targets.empty()) {
    return SlotTargets{true, {}, true, {}};
  }
  return SlotTargets{false, type->targets, true, {}};
}

std::optional<SlotTargets> slot_targets(const Record& record,
                                        Signature subrecord,
                                        std::size_t ordinal,
                                        std::size_t offset) {
  if (subrecord == sig_ctda) return ctda_slot_targets(record, ordinal, offset);
  if (const auto field = schema::formlink_field_at(schema::formlink_fields(record.header.signature),
                                                   record, subrecord, ordinal, offset)) {
    const auto targets = schema::formlink_field_targets(*field);
    return SlotTargets{targets.empty(), targets, field->nullable, field->path};
  }
  for (const auto& list : schema::generated_formlink_lists()) {
    if (list.record != record.header.signature || list.subrecord != subrecord) continue;
    const bool slot_matches = list.storage == schema::FormLinkListStorage::per_subrecord
                                  ? offset == 0
                                  : offset % 4 == 0;
    if (!slot_matches) continue;
    return SlotTargets{list.wildcard_target, schema::formlink_list_targets(list), list.nullable,
                       list.path};
  }
  return std::nullopt;
}

std::string join_signatures(std::span<const Signature> signatures) {
  std::string out;
  for (const auto signature : signatures) {
    if (!out.empty()) out += ", ";
    out += signature.to_string();
  }
  return out;
}

constexpr std::uint32_t k_first_non_hardcoded_id = 0x800;

// Invariant: mirrors the aPersistent slots of xEdit's FO4 definitions; the PTDA path is limited to its reference arm by the schema.
constexpr std::array<std::string_view, 3> k_persistent_paths{
    "REFR\\TeleportDoor", "QUST\\AliasForcedReference", "PACK\\TargetReference"};
constexpr std::array<std::string_view, 2> k_persistent_params{"actor", "reference"};

struct FlstEntryParam {
  std::string_view name;
  Signature entry;
};
// Invariant: the only FO4 slots that carry a valid-FLST-signature list in xEdit are these condition parameters.
constexpr std::array<FlstEntryParam, 2> k_flst_entry_params{{
    {"voice_type", Signature::from_string("VTYP")},
    {"worldspace", Signature::from_string("WRLD")},
}};

constexpr Signature k_smqn = Signature::from_string("SMQN");
constexpr Signature k_door = Signature::from_string("DOOR");

std::optional<FormKey> raw_link_key(RawFormId raw, const PluginFormIdContext& context) {
  if (raw.is_null() || raw.is_none() || raw.is_created() ||
      raw.index_byte() > context.masters.size()) {
    return std::nullopt;
  }
  try {
    return resolve_plugin_link(raw, context);
  } catch (const FormIdError&) {
    return std::nullopt;
  }
}

std::optional<FormKey> stored_link_key(const Subrecord& sub, const PluginFormIdContext& context) {
  if (sub.data.size() != 4) return std::nullopt;
  return raw_link_key(RawFormId{read_payload<std::uint32_t>(sub, 0)}, context);
}

std::optional<FormKey> placed_base(const WinnerInfo& winner) {
  if (winner.record == nullptr || winner.source == nullptr) return std::nullopt;
  std::optional<Record> scratch;
  const auto& view = transient_view(*winner.record, scratch);
  for (const auto& sub : view.subrecords) {
    if (sub.signature == sig_name) {
      return stored_link_key(sub, plugin_form_id_context(*winner.source));
    }
  }
  return std::nullopt;
}

bool has_subrecord(const WinnerInfo& winner, Signature signature) {
  if (winner.record == nullptr) return false;
  std::optional<Record> scratch;
  const auto& view = transient_view(*winner.record, scratch);
  return std::any_of(view.subrecords.begin(), view.subrecords.end(),
                     [&](const Subrecord& sub) { return sub.signature == signature; });
}

constexpr std::string_view k_door_path = "REFR\\TeleportDoor";
constexpr std::string_view k_npc_package_path = "NPC_\\Packages";

struct SlotRules {
  bool persistent{false};
  bool door{false};
  bool unowned_package{false};
  Signature flst_entry{};
};

SlotRules slot_rules(const Record& record, Signature subrecord, std::size_t ordinal,
                     std::size_t offset, std::string_view path) {
  SlotRules rules;
  rules.door = path == k_door_path;
  rules.unowned_package = path == k_npc_package_path;
  if (std::find(k_persistent_paths.begin(), k_persistent_paths.end(), path) !=
      k_persistent_paths.end()) {
    rules.persistent = true;
    return rules;
  }
  if (subrecord != sig_ctda || (offset != k_ctda_param1 && offset != k_ctda_param2)) return rules;
  const auto* sub = nth_subrecord(record, sig_ctda, ordinal);
  if (sub == nullptr) return rules;
  const auto* desc = schema::condition_function(read_payload<std::uint16_t>(*sub, k_ctda_function));
  if (desc == nullptr) return rules;
  const auto* type = desc->parameters[offset == k_ctda_param1 ? 0 : 1];
  if (type == nullptr) return rules;
  rules.persistent = std::find(k_persistent_params.begin(), k_persistent_params.end(),
                               type->name) != k_persistent_params.end();
  for (const auto& param : k_flst_entry_params) {
    if (param.name == type->name) rules.flst_entry = param.entry;
  }
  return rules;
}

}  // namespace

std::optional<FormKey> stored_form_key(const Subrecord& sub, const PluginFormIdContext& context) {
  return stored_link_key(sub, context);
}

WinnerInfo make_winner_info(const Record& record, const Plugin& plugin) {
  WinnerInfo info;
  info.signature = record.header.signature;
  info.deleted = record.header.flags.is_deleted();
  info.plugin = plugin.key;
  info.persistent = record.header.flags.is_persistent();
  info.record = &record;
  info.source = &plugin;
  const bool is_flst = info.signature == sig_flst;
  if (info.signature == sig_qust && !is_partial_form(record)) {
    std::optional<Record> quest_scratch;
    for (const auto& sub : transient_view(record, quest_scratch).subrecords) {
      if (sub.signature == sig_indx && sub.data.size() >= 2) {
        info.stages.push_back(read_payload<std::uint16_t>(sub, 0));
      }
    }
    return info;
  }
  if (!is_flst && info.signature != k_smqn) return info;
  const auto member_signature = is_flst ? sig_lnam : sig_nnam;
  std::optional<Record> scratch;
  const auto& view = transient_view(record, scratch);
  const auto context = plugin_form_id_context(plugin);
  for (const auto& sub : view.subrecords) {
    if (sub.signature != member_signature) continue;
    if (const auto key = stored_link_key(sub, context)) info.members.push_back(*key);
  }
  return info;
}

void check_links(const Plugin& plugin,
                 const FormLinkCollection& detailed,
                 const std::map<FormKey, const Record*>& records,
                 const WinnerMap& winners,
                 const PluginKey& game_master,
                 FindingSink& sink,
                 const std::set<PluginKey>* loaded_plugins) {
  const auto context = plugin_form_id_context(plugin);
  std::set<PluginKey> unloaded_masters;
  if (loaded_plugins != nullptr) {
    for (const auto& master : plugin.header.masters) {
      if (!loaded_plugins->contains(master.key)) unloaded_masters.insert(master.key);
    }
  }
  std::map<PluginKey, std::size_t> suppressed_unloaded;
  // Invariant: links arrive grouped by record, so one transient view serves all hits of a record.
  std::optional<Record> scratch;
  const Record* viewed_source = nullptr;
  const Record* viewed = nullptr;
  for (const auto& key : detailed.unsupported_vmad_records) {
    CheckFinding unsupported;
    unsupported.code = CheckCode::unsupported_vmad_property;
    unsupported.severity = CheckSeverity::warning;
    unsupported.plugin = plugin.key;
    unsupported.record = key;
    unsupported.subrecord = sig_vmad;
    unsupported.message =
        "VMAD holds properties Radicle cannot parse; links after them are unchecked";
    sink.add(std::move(unsupported));
  }
  for (const auto& hit : detailed.links) {
    const auto owner = records.find(hit.record);
    // Requires: each path below calls slot_of at most once; it reads an undecoded record through a transient copy.
    const auto slot_of = [&]() -> std::optional<SlotTargets> {
      if (owner == records.end()) return std::nullopt;
      if (viewed_source != owner->second) {
        scratch.reset();
        viewed = &transient_view(*owner->second, scratch);
        viewed_source = owner->second;
      }
      return slot_targets(*viewed, hit.subrecord, hit.subrecord_ordinal, hit.offset);
    };

    if (hit.raw.is_null() || hit.raw.is_none()) {
      // Requires: DLBR SNAM nulls belong to check_dialogue_links, which reports them once.
      if (hit.subrecord == sig_snam && owner != records.end() &&
          owner->second->header.signature == sig_dlbr) {
        continue;
      }
      const auto slot = slot_of();
      if (!slot || slot->nullable ||
          std::find(k_empty_reference_exemptions.begin(), k_empty_reference_exemptions.end(),
                    slot->path) != k_empty_reference_exemptions.end()) {
        continue;
      }
      CheckFinding empty;
      empty.code = hit.raw.is_null() ? CheckCode::null_reference : CheckCode::none_reference;
      empty.severity = CheckSeverity::error;
      empty.plugin = plugin.key;
      empty.record = hit.record;
      empty.subrecord = hit.subrecord;
      empty.offset = hit.offset;
      empty.message = hit.subrecord.to_string() +
                      (hit.raw.is_null() ? " holds a NULL reference" : " holds a None (FFFFFFFF) reference") +
                      (slot->targets.empty() ? "" : ", expected: " + join_signatures(slot->targets));
      sink.add(std::move(empty));
      continue;
    }

    // Requires: an index past the master table never names a plugin.
    if (hit.raw.index_byte() > context.masters.size()) {
      CheckFinding finding;
      finding.code = CheckCode::invalid_master_index;
      finding.severity = CheckSeverity::warning;
      finding.plugin = plugin.key;
      finding.record = hit.record;
      finding.subrecord = hit.subrecord;
      finding.offset = hit.offset;
      finding.message = hit.subrecord.to_string() + " holds master index " +
                        std::to_string(hit.raw.index_byte()) + " which is outside " +
                        std::string{plugin.key.filename()} + "'s master table";
      sink.add(std::move(finding));
      continue;
    }

    CheckFinding finding;
    finding.plugin = plugin.key;
    finding.record = hit.record;
    finding.subrecord = hit.subrecord;
    finding.offset = hit.offset;
    finding.target = hit.key;

    // Requires: xEdit resolves ObjectID < $800 in the game master.
    auto target = winners.find(hit.key);
    if (target == winners.end() && hit.raw.value() < k_first_non_hardcoded_id) {
      target = winners.find(FormKey{game_master, LocalFormId{hit.raw.local_24()}});
      if (target == winners.end()) continue;
      finding.target = target->first;
    }
    if (target == winners.end()) {
      if (hit.subrecord == sig_snam && owner != records.end() &&
          owner->second->header.signature == sig_dlbr) {
        continue;
      }
      if (hit.key.owner() == game_master && owner != records.end() &&
          hit.record.owner() == game_master &&
          std::any_of(k_game_master_link_exemptions.begin(), k_game_master_link_exemptions.end(),
                      [&](const GameMasterLinkExemption& exemption) {
                        return exemption.record == owner->second->header.signature &&
                               exemption.subrecord == hit.subrecord;
                      })) {
        continue;
      }
      if (unloaded_masters.contains(hit.key.owner())) {
        ++suppressed_unloaded[hit.key.owner()];
        continue;
      }
      const auto slot = slot_of();
      finding.code = CheckCode::unresolved_link;
      finding.severity = slot ? CheckSeverity::error : CheckSeverity::warning;
      finding.message = hit.subrecord.to_string() + " target " + hit.key.to_string() +
                        " is not in any loaded plugin" +
                        (slot ? "" : " (slot not proven by the schema; it may not be a form ID)");
      sink.add(std::move(finding));
      continue;
    }

    if (target->second.deleted) {
      finding.code = CheckCode::deleted_target;
      finding.severity = CheckSeverity::warning;
      finding.message = hit.subrecord.to_string() + " target " + finding.target.to_string() +
                        " is deleted in its winning version";
      sink.add(finding);
    }

    // Requires: DLBR SNAM type errors belong to check_dialogue_links (one finding, like missing).
    if (hit.subrecord == sig_snam && owner != records.end() &&
        owner->second->header.signature == sig_dlbr && target->second.signature != sig_dial) {
      continue;
    }
    const auto slot = slot_of();
    if (!slot || slot->wildcard || slot->targets.empty()) continue;
    if (std::find(slot->targets.begin(), slot->targets.end(), target->second.signature) !=
        slot->targets.end()) {
      const auto& winner = target->second;
      const bool placed = is_placed_reference_signature(winner.signature);
      if (winner.deleted || !(placed || winner.signature == sig_flst || winner.signature == sig_pack)) {
        continue;
      }
      const auto rules = slot_rules(*viewed, hit.subrecord, hit.subrecord_ordinal, hit.offset,
                                    slot->path);
      const auto report = [&](CheckCode code, CheckSeverity severity, std::string message) {
        CheckFinding out = finding;
        out.code = code;
        out.severity = severity;
        out.message = hit.subrecord.to_string() + " target " + finding.target.to_string() + " " +
                      std::move(message);
        sink.add(std::move(out));
      };
      if (placed && rules.persistent && !winner.persistent) {
        report(CheckCode::non_persistent_target, CheckSeverity::error, "is not persistent");
      }
      if (placed && rules.door) {
        const auto base = placed_base(winner);
        const auto base_winner = base ? winners.find(*base) : winners.end();
        if (base_winner != winners.end() && base_winner->second.signature != k_door) {
          report(CheckCode::not_a_door_reference, CheckSeverity::warning,
                 "is not a Door reference (base is " + base_winner->second.signature.to_string() + ")");
        }
      }
      if (winner.signature == sig_pack && rules.unowned_package && has_subrecord(winner, sig_qnam)) {
        report(CheckCode::quest_owned_package, CheckSeverity::error,
               "is owned by a quest and cannot be assigned to an NPC record");
      }
      if (winner.signature == sig_flst && rules.flst_entry != Signature{}) {
        for (const auto& entry : winner.members) {
          const auto member = winners.find(entry);
          if (member == winners.end() || member->second.signature == rules.flst_entry) continue;
          report(CheckCode::flst_invalid_entry, CheckSeverity::warning,
                 "holds " + member->second.signature.to_string() + " entry " + entry.to_string() +
                     ", expected " + rules.flst_entry.to_string());
          break;
        }
      }
      continue;
    }
    finding.code = CheckCode::wrong_target_type;
    finding.severity = CheckSeverity::error;
    finding.message = hit.subrecord.to_string() + " target " + finding.target.to_string() + " is " +
                      target->second.signature.to_string() + ", expected one of " +
                      join_signatures(slot->targets);
    sink.add(std::move(finding));
  }
  for (const auto& [master_key, count] : suppressed_unloaded) {
    CheckFinding summary;
    summary.code = CheckCode::unresolved_link;
    summary.severity = CheckSeverity::warning;
    summary.plugin = plugin.key;
    summary.message = std::to_string(count) + " FormLink(s) targeting unloaded master " +
                      std::string{master_key.filename()} +
                      " were suppressed (load " + std::string{master_key.filename()} +
                      " to verify them)";
    sink.add(std::move(summary));
  }
}

namespace {

void check_condition_stage(const Plugin& plugin, const Record& record, const Subrecord& sub,
                           const schema::ConditionFunction& function, const WinnerMap& winners,
                           const std::set<PluginKey>* loaded_plugins, FindingSink& sink) {
  const auto* quest_param = function.parameters[0];
  const auto* stage_param = function.parameters[1];
  if (quest_param == nullptr || stage_param == nullptr || quest_param->name != "quest" ||
      stage_param->name != "quest_stage" || sub.data.size() < k_ctda_param2 + 4) {
    return;
  }
  const auto key = raw_link_key(RawFormId{read_payload<std::uint32_t>(sub, k_ctda_param1)},
                                plugin_form_id_context(plugin));
  if (key && loaded_plugins != nullptr && !loaded_plugins->contains(key->owner())) return;
  const auto stage = read_payload<std::int32_t>(sub, k_ctda_param2);
  const auto found = key ? winners.find(*key) : winners.end();
  std::string message;
  if (found == winners.end()) {
    message = "Could not resolve Parameter 1";
  } else if (found->second.signature != sig_qust) {
    message = key->to_string() + " is not a Quest record";
  } else if (found->second.record != nullptr && !is_partial_form(*found->second.record) &&
             std::find(found->second.stages.begin(), found->second.stages.end(), stage) ==
                 found->second.stages.end()) {
    message = "Quest Stage [" + std::to_string(stage) + "] not found in " + key->to_string();
  } else {
    return;
  }
  CheckFinding finding;
  finding.code = CheckCode::condition_stage_invalid;
  finding.severity = CheckSeverity::warning;
  finding.plugin = plugin.key;
  finding.record = record.form_key;
  finding.subrecord = sig_ctda;
  finding.offset = k_ctda_param2;
  if (key) finding.target = *key;
  finding.message = std::move(message);
  sink.add(std::move(finding));
}

void check_perk_ranks(const Plugin& plugin, const Record& record, FindingSink& sink) {
  if (record.header.signature != sig_perk || is_partial_form(record)) return;
  const auto* data = nth_subrecord(record, sig_data, 0);
  if (data == nullptr || data->data.size() < 3) return;
  const auto ranks = std::to_integer<unsigned>(data->data[2]);
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_prke || sub.data.size() < 2) continue;
    const auto rank = std::to_integer<unsigned>(sub.data[1]);
    if (rank <= ranks) continue;
    CheckFinding finding;
    finding.code = CheckCode::perk_rank_exceeds;
    finding.severity = CheckSeverity::warning;
    finding.plugin = plugin.key;
    finding.record = record.form_key;
    finding.subrecord = sig_prke;
    finding.message = "Rank " + std::to_string(rank) + " is greater than Num Ranks [" +
                      std::to_string(ranks) + "]";
    sink.add(std::move(finding));
  }
}

}  // namespace

void check_conditions(const Plugin& plugin, std::span<const Record* const> records,
                      const WinnerMap* winners, const std::set<PluginKey>* loaded_plugins,
                      FindingSink& sink) {
  const auto add = [&](const Record& record, std::size_t offset, std::string message) {
    CheckFinding finding;
    finding.code = CheckCode::invalid_condition;
    finding.severity = CheckSeverity::error;
    finding.plugin = plugin.key;
    finding.record = record.form_key;
    finding.subrecord = sig_ctda;
    finding.offset = offset;
    finding.message = std::move(message);
    sink.add(std::move(finding));
  };
  for (const auto* original : records) {
    std::optional<Record> scratch;
    const Record* record = &transient_view(*original, scratch);
    check_perk_ranks(plugin, *record, sink);
    for (const auto& sub : record->subrecords) {
      if (sub.signature != sig_ctda || sub.data.size() < k_ctda_function + 2) continue;
      const auto function = read_payload<std::uint16_t>(sub, k_ctda_function);
      if (const auto* known = schema::condition_function(function)) {
        if (winners != nullptr) {
          check_condition_stage(plugin, *record, sub, *known, *winners, loaded_plugins, sink);
        }
        check_condition_event(plugin, *record, sub, *known, sink);
      } else {
        add(*record, k_ctda_function,
            "CTDA function index " + std::to_string(function) +
                " is not a known condition function");
      }
      if (sub.data.size() < k_ctda_run_on + 4) continue;
      const auto run_on = read_payload<std::uint32_t>(sub, k_ctda_run_on);
      if (schema::condition_run_on(run_on) == nullptr) {
        const auto run_ons = schema::condition_run_ons();
        add(*record, k_ctda_run_on,
            "CTDA Run On " + std::to_string(run_on) + " is not a known Run On value (" +
                std::to_string(run_ons.front().value) + "-" + std::to_string(run_ons.back().value) +
                ")");
      }
    }
  }
}

void check_preflight(const Plugin& plugin, std::span<const Record* const> records, FindingSink& sink) {
  const bool localized = plugin.header.tes4_flags.is_localized();
  for (const auto* record : records) {
    std::optional<Record> scratch;
    const Record& view = transient_view(*record, scratch);
    check_required_subrecords(plugin, view, sink);
    for (auto& issue : schema::preflight_record(view, localized)) {
      CheckFinding finding;
      finding.code = CheckCode::schema_preflight;
      finding.severity = issue.severity == schema::PreflightSeverity::error ? CheckSeverity::error
                                                                            : CheckSeverity::warning;
      finding.plugin = plugin.key;
      finding.record = issue.record;
      finding.message = issue.path + ": " + issue.message;
      finding.detail = issue.code;
      sink.add(std::move(finding));
    }
  }
}

namespace {

using InfoTopics = std::map<FormKey, std::optional<FormKey>>;

std::optional<FormKey> resolved_or_empty(RawFormId raw, const PluginFormIdContext& context) {
  if (raw.is_null() || raw.is_created()) return FormKey{};
  try {
    // Requires: out-of-range labels fold to the current plugin (resolve_plugin_link) so they are checked.
    return resolve_plugin_link(raw, context);
  } catch (const FormIdError&) {
    return std::nullopt;
  }
}

bool has_null_snam(const Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_snam) continue;
    if (sub.data.size() != 4) return false;
    std::uint32_t value = 0;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    return RawFormId{value}.is_null();
  }
  return false;
}

std::optional<FormKey> stored_form_link(const Record& record, Signature subrecord,
                                        const PluginFormIdContext& context) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != subrecord) continue;
    if (sub.data.size() != 4) return std::nullopt;
    std::uint32_t value = 0;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    const RawFormId raw{value};
    if (raw.is_null()) return std::nullopt;
    // Requires: a link past the master table is reported by check_links (invalid_master_index), not resolved here.
    if (!raw.is_none() && raw.index_byte() > context.masters.size()) return std::nullopt;
    return resolved_or_empty(raw, context);
  }
  return std::nullopt;
}

void add_info_topics(const Group& group, const PluginFormIdContext& context, InfoTopics& out) {
  std::optional<FormKey> topic;
  if (group.header.group_type == static_cast<std::int32_t>(GroupType::topic_children)) {
    topic = resolved_or_empty(RawFormId{group.header.label_as_u32()}, context);
  }
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (record->header.signature == sig_info) out.try_emplace(record->form_key, topic);
    } else {
      add_info_topics(std::get<Group>(child), context, out);
    }
  }
}

InfoTopics info_topics(const Plugin& plugin) {
  const auto context = plugin_form_id_context(plugin);
  InfoTopics out;
  for (const auto& group : plugin.groups) add_info_topics(group, context, out);
  return out;
}

bool plugin_selected(const CheckOptions& options, const PluginKey& key) {
  return options.plugins.empty() ||
         std::find(options.plugins.begin(), options.plugins.end(), key) != options.plugins.end();
}

void check_injected_records(std::span<const Plugin* const> load_order,
                            const CheckOptions& options,
                            FindingSink& sink) {
  std::map<PluginKey, std::set<FormKey>> present;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    auto& keys = present[plugin->key];
    for (const auto* record : collect_records(*plugin)) keys.insert(record->form_key);
  }

  std::set<FormKey> claimed;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    for (const auto* record : collect_records(*plugin)) {
      const auto& key = record->form_key;
      const bool first = claimed.insert(key).second;
      if (key.owner() == plugin->key) continue;
      const auto owner = present.find(key.owner());
      if (owner == present.end()) continue;
      if (owner->second.contains(key)) continue;
      if (!first) continue;
      if (!plugin_selected(options, plugin->key)) continue;
      CheckFinding finding;
      finding.code = CheckCode::injected_record;
      finding.severity = CheckSeverity::warning;
      finding.plugin = plugin->key;
      finding.record = key;
      finding.message = key.to_string() + " sits in " + std::string{plugin->key.filename()} +
                        " but its form ID belongs to " +
                        std::string{key.owner().filename()} + ", which has no such record";
      sink.add(std::move(finding));
    }
  }
}

}  // namespace

void check_dialogue_links(const Plugin& plugin,
                          std::span<const Record* const> records,
                          const DialogueTopics& topics,
                          const WinnerMap& winners,
                          FindingSink& sink) {
  const auto context = plugin_form_id_context(plugin);
  const auto is_loaded = [&](const FormKey& key, Signature signature) {
    const auto found = winners.find(key);
    return found != winners.end() && found->second.signature == signature;
  };
  const auto add = [&](const Record& record, CheckCode code, CheckSeverity severity,
                       Signature subrecord, const FormKey& target, std::string message) {
    CheckFinding finding;
    finding.code = code;
    finding.severity = severity;
    finding.plugin = plugin.key;
    finding.record = record.form_key;
    finding.subrecord = subrecord;
    finding.target = target;
    finding.message = std::move(message);
    sink.add(std::move(finding));
  };

  for (const auto* original : records) {
    std::optional<Record> scratch;
    const Record* record = &transient_view(*original, scratch);
    if (record->header.signature == sig_dlbr) {
      const auto start = stored_form_link(*record, sig_snam, context);
      // Requires: DLBR SNAM is required (xEdit SetRequired); a null link must report.
      if (!start && has_null_snam(*record)) {
        add(*record, CheckCode::branch_starting_topic_not_dial, CheckSeverity::error, sig_snam,
            FormKey{}, "SNAM is null but a branch starting topic is required");
      } else if (start && !is_loaded(*start, sig_dial)) {
        add(*record, CheckCode::branch_starting_topic_not_dial, CheckSeverity::error, sig_snam,
            *start, "SNAM target " + start->to_string() + " is not a loaded DIAL");
      }
      continue;
    }
    if (record->header.signature != sig_info) continue;
    const auto topic = topics.find(record->form_key);
    if (topic == topics.end()) continue;
    if (topic->second && !is_loaded(*topic->second, sig_dial)) {
      add(*record, CheckCode::topic_children_not_dial, CheckSeverity::warning, Signature{},
          *topic->second,
          "INFO topic children label " + topic->second->to_string() + " is not a loaded DIAL");
    }
  }
}

namespace {

void check_localized_strings(const Plugin& plugin,
                             const localization::LocalizationTables& tables,
                             FindingSink& sink) {
  if (!plugin.header.tes4_flags.is_localized()) return;
  for (const auto* record : collect_records(plugin)) {
    for (const auto& sub : record->subrecords) {
      if (!schema::is_localized_field(record->header.signature, sub.signature)) continue;
      if (sub.data.size() != sizeof(std::uint32_t)) continue;
      std::uint32_t id = 0;
      std::memcpy(&id, sub.data.data(), sizeof(id));
      if (id == 0) continue;
      const auto kind = localization::string_table_kind(record->header.signature, sub.signature);
      if (localization::find_string(localization::table_for(tables, kind), id) != nullptr) continue;
      CheckFinding finding;
      finding.code = CheckCode::unresolved_string_id;
      finding.severity = CheckSeverity::error;
      finding.plugin = plugin.key;
      finding.record = record->form_key;
      finding.subrecord = sub.signature;
      finding.message = sub.signature.to_string() + " string ID " + std::to_string(id) +
                        " is not in the " +
                        std::string{localization::string_table_extension(kind)} + " table";
      sink.add(std::move(finding));
    }
  }
}

void check_unexpected_subrecords(const Plugin& plugin,
                                 const std::set<Signature>& authored,
                                 FindingSink& sink) {
  for (const auto* record : collect_records(plugin)) {
    const auto constraint = schema::record_authoring_constraint(record->header.signature);
    if (!constraint.has_value()) continue;
    const auto rules = schema::authoring_subrecords(*constraint);
    for (const auto& sub : record->subrecords) {
      const bool listed = std::any_of(rules.begin(), rules.end(),
                                      [&](const schema::SubrecordAuthoringConstraint& rule) {
                                        return rule.signature == sub.signature;
                                      });
      if (listed || authored.contains(sub.signature)) continue;
      CheckFinding finding;
      finding.code = CheckCode::unexpected_subrecord;
      finding.severity = CheckSeverity::warning;
      finding.plugin = plugin.key;
      finding.record = record->form_key;
      finding.subrecord = sub.signature;
      finding.message = sub.signature.to_string() + " is not in the authoring list for " +
                        record->header.signature.to_string();
      sink.add(std::move(finding));
    }
  }
}

}  // namespace

std::string_view check_code_name(CheckCode code) noexcept {
  switch (code) {
    case CheckCode::invalid_master_index: return "invalid_master_index";
    case CheckCode::unresolved_link: return "unresolved_link";
    case CheckCode::wrong_target_type: return "wrong_target_type";
    case CheckCode::deleted_target: return "deleted_target";
    case CheckCode::circular_leveled_list: return "circular_leveled_list";
    case CheckCode::schema_preflight: return "schema_preflight";
    case CheckCode::branch_starting_topic_not_dial: return "branch_starting_topic_not_dial";
    case CheckCode::topic_children_not_dial: return "topic_children_not_dial";
    case CheckCode::deleted_record_content: return "deleted_record_content";
    case CheckCode::partial_form_content: return "partial_form_content";
    case CheckCode::light_object_id_overflow: return "light_object_id_overflow";
    case CheckCode::internal_form_id_mismatch: return "internal_form_id_mismatch";
    case CheckCode::invalid_condition: return "invalid_condition";
    case CheckCode::injected_record: return "injected_record";
    case CheckCode::unsupported_vmad_property: return "unsupported_vmad_property";
    case CheckCode::results_truncated: return "results_truncated";
    case CheckCode::dialogue_info_count_mismatch: return "dialogue_info_count_mismatch";
    case CheckCode::dialogue_previous_info_cycle: return "dialogue_previous_info_cycle";
    case CheckCode::dialogue_previous_info_topic_mismatch:
      return "dialogue_previous_info_topic_mismatch";
    case CheckCode::dialogue_branch_quest_mismatch: return "dialogue_branch_quest_mismatch";
    case CheckCode::dialogue_branch_category_invalid: return "dialogue_branch_category_invalid";
    case CheckCode::scene_parent_quest_missing: return "scene_parent_quest_missing";
    case CheckCode::scene_action_topic_not_dial: return "scene_action_topic_not_dial";
    case CheckCode::scene_action_phase_out_of_range: return "scene_action_phase_out_of_range";
    case CheckCode::scene_action_alias_unknown: return "scene_action_alias_unknown";
    case CheckCode::scene_action_index_order: return "scene_action_index_order";
    case CheckCode::unresolved_string_id: return "unresolved_string_id";
    case CheckCode::unexpected_subrecord: return "unexpected_subrecord";
    case CheckCode::duplicate_form_id: return "duplicate_form_id";
    case CheckCode::null_reference: return "null_reference";
    case CheckCode::none_reference: return "none_reference";
    case CheckCode::required_subrecord_missing: return "required_subrecord_missing";
    case CheckCode::non_persistent_target: return "non_persistent_target";
    case CheckCode::flst_invalid_entry: return "flst_invalid_entry";
    case CheckCode::quest_owned_package: return "quest_owned_package";
    case CheckCode::not_a_door_reference: return "not_a_door_reference";
    case CheckCode::alias_forced_none: return "alias_forced_none";
    case CheckCode::quest_not_in_story_manager: return "quest_not_in_story_manager";
    case CheckCode::condition_stage_invalid: return "condition_stage_invalid";
    case CheckCode::perk_rank_exceeds: return "perk_rank_exceeds";
    case CheckCode::morph_index_not_found: return "morph_index_not_found";
    case CheckCode::face_morph_index_not_found: return "face_morph_index_not_found";
    case CheckCode::tint_layer_index_not_found: return "tint_layer_index_not_found";
    case CheckCode::race_unresolved_for_index: return "race_unresolved_for_index";
    case CheckCode::event_enum_invalid: return "event_enum_invalid";
  }
  return "unknown";
}

std::string_view check_severity_name(CheckSeverity severity) noexcept {
  return severity == CheckSeverity::error ? "error" : "warning";
}

std::vector<std::vector<FormKey>> find_leveled_list_cycles(
    std::span<const Plugin* const> load_order) {
  std::map<FormKey, std::vector<FormKey>> edges;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr) continue;
    std::map<FormKey, std::vector<FormKey>> by_record;
    for (const auto& link : collect_form_links(*plugin)) {
      by_record[link.record].push_back(link.key);
    }
    for (const auto* record : collect_first_records(*plugin)) {
      if (!is_leveled(record->header.signature)) continue;
      edges[record->form_key] = std::move(by_record[record->form_key]);
    }
  }

  std::map<FormKey, int> state;
  std::set<std::vector<FormKey>> reported;
  std::vector<std::vector<FormKey>> cycles;
  for (const auto& entry : edges) {
    const auto& root = entry.first;
    if (state[root] != 0) continue;
    std::vector<FormKey> path{root};
    std::vector<std::pair<FormKey, std::size_t>> stack{{root, 0}};
    state[root] = 1;
    while (!stack.empty()) {
      auto& frame = stack.back();
      const auto node = frame.first;
      const auto& children = edges.at(node);
      if (frame.second >= children.size()) {
        state[node] = 2;
        stack.pop_back();
        path.pop_back();
        continue;
      }
      const auto child = children[frame.second++];
      if (!edges.contains(child)) continue;
      if (state[child] == 1) {
        const auto start = std::find(path.begin(), path.end(), child);
        std::vector<FormKey> cycle(start, path.end());
        cycle.push_back(child);
        auto identity = cycle;
        identity.pop_back();
        std::rotate(identity.begin(),
                    std::min_element(identity.begin(), identity.end()),
                    identity.end());
        if (reported.insert(identity).second) cycles.push_back(std::move(cycle));
      } else if (state[child] == 0) {
        state[child] = 1;
        path.push_back(child);
        stack.emplace_back(child, 0);
      }
    }
  }
  return cycles;
}

std::vector<CheckFinding> check_load_order(std::span<const Plugin* const> load_order,
                                           const CheckOptions& options,
                                           CheckRunSummary* summary) {
  const auto winners = winning_records(load_order);
  const auto dialogue = make_dialogue_check_context(load_order);
  FindingSink sink{options.limit, {}, false, {}, {}};
  if (!options.records.empty() || !options.signatures.empty()) {
    const auto contains = [](const auto& list, const auto& value) {
      return std::find(list.begin(), list.end(), value) != list.end();
    };
    sink.keep = [&](const CheckFinding& finding) {
      if (contains(options.records, finding.record)) return true;
      const auto found = winners.find(finding.record);
      return found != winners.end() && contains(options.signatures, found->second.signature);
    };
  }
  const auto game_master = PluginKey::from_filename(k_game_master);
  std::set<Signature> authored;
  if (options.unexpected_subrecords) {
    for (const auto& rule : schema::generated_subrecord_authoring_constraints()) {
      authored.insert(rule.signature);
    }
  }

  // Requires: leveled-list cycles report before per-record findings so a limit cannot starve them.
  for (const auto& cycle : find_leveled_list_cycles(load_order)) {
    const auto member = std::find_if(cycle.begin(), cycle.end(), [&](const FormKey& key) {
      const auto it = winners.find(key);
      return it != winners.end() && plugin_selected(options, it->second.plugin);
    });
    if (member == cycle.end()) continue;
    std::string chain;
    for (const auto& key : cycle) {
      if (!chain.empty()) chain += " -> ";
      chain += key.to_string();
    }
    CheckFinding finding;
    finding.code = CheckCode::circular_leveled_list;
    finding.severity = CheckSeverity::error;
    finding.plugin = winners.at(*member).plugin;
    finding.record = *member;
    finding.message = "leveled list cycle: " + chain;
    sink.add(std::move(finding));
  }

  // A table set must describe one plugin; applying it to several would misreport IDs.
  std::size_t localized_selected = 0;
  for (const auto* plugin : load_order) {
    if (plugin == nullptr || !plugin_selected(options, plugin->key)) continue;
    if (plugin->header.tes4_flags.is_localized()) ++localized_selected;
  }

  std::set<PluginKey> loaded_plugins;
  for (const auto* plugin : load_order) {
    if (plugin != nullptr) loaded_plugins.insert(plugin->key);
  }
  std::set<FormKey> story_quests;
  for (const auto& [key, winner] : winners) {
    if (winner.signature != k_smqn || winner.deleted) continue;
    story_quests.insert(winner.members.begin(), winner.members.end());
  }

  for (const auto* plugin : load_order) {
    if (plugin == nullptr || !plugin_selected(options, plugin->key)) continue;
    std::map<FormKey, const Record*> records;
    for (const auto* record : collect_records(*plugin)) {
      records.try_emplace(record->form_key, record);
    }
    check_links(*plugin, collect_form_links_detailed(*plugin), records, winners, game_master, sink,
                options.suppress_unloaded_master_links ? &loaded_plugins : nullptr);
    check_dialogue_links(*plugin, collect_first_records(*plugin), info_topics(*plugin), winners, sink);
    for (auto& finding : check_dialogue(*plugin, dialogue)) sink.add(std::move(finding));
    check_preflight(*plugin, collect_records(*plugin), sink);
    for (auto& finding : check_record_levels(*plugin)) sink.add(std::move(finding));
    check_conditions(*plugin, collect_records(*plugin), &winners,
                     options.suppress_unloaded_master_links ? &loaded_plugins : nullptr, sink);
    check_quest_semantics(*plugin, collect_records(*plugin), story_quests, sink);
    check_race_indexes(*plugin, collect_records(*plugin), winners,
                       options.suppress_unloaded_master_links ? &loaded_plugins : nullptr, sink);
    if (options.localization_tables != nullptr && localized_selected <= 1) {
      check_localized_strings(*plugin, *options.localization_tables, sink);
    }
    if (options.unexpected_subrecords) check_unexpected_subrecords(*plugin, authored, sink);
  }

  check_injected_records(load_order, options, sink);

  if (sink.truncated) {
    CheckFinding finding;
    finding.code = CheckCode::results_truncated;
    finding.severity = CheckSeverity::warning;
    finding.plugin = sink.truncated_plugin;
    finding.message =
        "finding limit " + std::to_string(options.limit) + " reached; results truncated";
    sink.findings.push_back(std::move(finding));
  }
  if (summary != nullptr) summary->truncated = sink.truncated;

  return std::move(sink.findings);
}

}  // namespace fo4
