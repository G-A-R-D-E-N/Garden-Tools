#include "fo4/c_api_plugin_forms.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_refusal.hpp"

#include <fo4/core/flags.hpp>
#include <fo4/core/formid.hpp>
#include <fo4/forms/copy_as_wrapper.hpp>
#include <fo4/forms/leveled_list.hpp>
#include <fo4/forms/placed_reference.hpp>
#include <fo4/plugin/copy_localization.hpp>
#include <fo4/plugin/merge.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/subrecord_ops.hpp>
#include <fo4/schema/form_links.hpp>
#include <fo4/text/encoding.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <set>

using namespace radicle_c_env_detail;

namespace {

using nlohmann::json;
using Referencers = std::map<fo4::FormKey, std::size_t>;
using Items = std::vector<std::pair<fo4::FormKey, std::size_t>>;

constexpr std::size_t k_default_referencers = 300;
constexpr std::size_t k_max_referencers = 2000;
constexpr std::size_t k_listed_referencers = 50;

struct Remap {
  const radicle_env& env;
  std::string patch_name;
  std::size_t cap;
  std::set<fo4::PluginKey> covered{};
};

struct Repointed {
  std::string text;
  bool changed{false};
};

bool blank(const char* text) { return text == nullptr || trimmed(text).empty(); }

template <typename Body>
auto failing_as(const char* code, Body body) {
  try {
    return body();
  } catch (const std::exception& error) {
    throw Refusal{code, error.what()};
  }
}

fo4::FormKey parse_record_key(const std::string& text) {
  return failing_as("InvalidFormKey", [&] { return fo4::FormKey::parse(text); });
}

fo4::FormKey resolve_record(const fo4::env::Environment& env, const std::string& text) {
  if (text.find(':') != std::string::npos) return parse_record_key(text);
  const auto* found = env.find_by_editor_id(text);
  if (found == nullptr) throw Refusal{"RecordNotFound", "No loaded record has EditorID '" + text + "'"};
  return found->record->form_key;
}

bool declares(const fo4::Plugin& plugin, const fo4::PluginKey& owner) {
  return std::any_of(plugin.header.masters.begin(), plugin.header.masters.end(),
                     [&](const auto& master) { return master.key == owner; });
}

void require_reference_coverage(const fo4::env::Environment& env, const fo4::FormKey& from) {
  for (std::size_t index = 0; index < env.plugins().size(); ++index) {
    const auto& plugin = env.plugin(index);
    if (plugin.key != from.owner() && !declares(plugin, from.owner())) continue;
    try {
      auto probe = plugin;
      fo4::rekey_form_links_in_place(probe, from, from);
    } catch (const std::exception& error) {
      throw Refusal{"ReferenceCoverageIncomplete", "Cannot prove reference remap safety while scanning " +
                                                       std::string(plugin.key.filename()) + ": " + error.what()};
    }
  }
}

Referencers referencers(const radicle_env& env, const fo4::FormKey& from, const fo4::Plugin& patch,
                        std::size_t patch_index) {
  const auto& graph = reference_graph(env);
  std::set<fo4::FormKey> held;
  for (const auto* record : fo4::collect_records(patch)) {
    if (record->header.signature != fo4::sig_tes4) held.insert(record->form_key);
  }
  Referencers found;
  for (const auto& hit : graph.referenced_by(from)) {
    const auto* winner = graph.winner(hit.source);
    if (winner == nullptr || winner->load_order != hit.load_order) continue;
    if (hit.load_order == patch_index || (hit.load_order < patch_index && held.contains(hit.source))) {
      continue;
    }
    found.emplace(hit.source, hit.load_order);
  }
  for (const auto& link : fo4::collect_form_links(patch)) {
    if (link.key != from || !held.contains(link.record)) continue;
    const auto* winner = graph.winner(link.record);
    if (winner == nullptr || winner->load_order <= patch_index) found.emplace(link.record, patch_index);
  }
  return found;
}

const fo4::Record& record_in(const fo4::env::Environment& env, const fo4::FormKey& key, std::size_t plugin) {
  for (const auto& ref : env.versions(key)) {
    if (ref.plugin == plugin) return *ref.record;
  }
  throw Refusal{"ReferenceRemapFailed", "Referencing record is not loaded: " + key.to_string()};
}

std::string preview(const fo4::env::Environment& env, const fo4::Plugin& scratch, const Items& items,
                    std::size_t total, const fo4::FormKey& from, const fo4::FormKey& to, const std::string& patch) {
  std::string text = "DRY RUN: " + std::to_string(items.size()) + " record(s) reference " + from.to_string() +
                     "; would repoint them at " + to.to_string() + " in " + patch + ":";
  for (std::size_t item = 0; item < std::min(items.size(), k_listed_referencers); ++item) {
    const auto& [key, index] = items[item];
    const auto* held = fo4::find_record(scratch, key);
    const auto& record = held != nullptr ? *held : record_in(env, key, index);
    text += "\n  " + record.header.signature.to_string() + " " + key.to_string();
    if (const auto edid = fo4::editor_id_of(record); edid && !edid->empty()) {
      text += " '" + fo4::text::windows1252_to_utf8(*edid) + "'";
    }
    text += " in " + std::string(env.plugin(index).key.filename());
  }
  if (items.size() > k_listed_referencers) {
    text += "\n  ... and " + std::to_string(items.size() - k_listed_referencers) + " more";
  }
  if (total > items.size()) {
    text += "\n  capped at " + std::to_string(items.size()) + " of " + std::to_string(total) +
            " referencing record(s)";
  }
  return text + "\nRe-run with apply=true.";
}

void declare_owner(fo4::Plugin& patch, const fo4::env::Environment& env, const fo4::FormKey& to,
                   std::size_t patch_index) {
  const auto& owner = to.owner();
  if (owner == patch.key || declares(patch, owner)) return;
  const std::string name(owner.filename());
  const auto index = env.find_plugin(name);
  if (!index) throw Refusal{"MasterNotLoaded", "The replacement target's plugin is not loaded: " + name};
  if (*index >= patch_index) {
    throw Refusal{"MasterOrder", "Master " + name + " does not load before " + std::string(patch.key.filename()) +
                                     "; a master must precede the plugin that declares it"};
  }
  auto stamped = patch;
  stamp_from_env(stamped, env);
  std::vector<fo4::MasterDescriptor> masters;
  for (const auto& master : stamped.header.masters) masters.push_back({master.key, master.kind});
  const auto& plugin = env.plugin(*index);
  masters.push_back({owner, fo4::classify_plugin_kind(plugin.header.tes4_flags, plugin.key)});
  patch = fo4::remap_plugin_masters(std::move(stamped), std::move(masters));
}

void copy_referencer(fo4::Plugin& patch, const fo4::Plugin& source, const fo4::FormKey& key) {
  const auto status = fo4::copy_record_as_override(patch, source, key, false);
  if (status == fo4::RecordCopyStatus::inserted) return;
  throw Refusal{status == fo4::RecordCopyStatus::source_containment_unsupported ? "ReferenceContainmentUnsupported"
                                                                               : "ReferenceCopyFailed",
                "Could not copy winning record into patch: " + key.to_string()};
}

// Constraint: a GRUP labelled with a FormID names a parent of every record inside it.
void collect_parents(const fo4::Group& group, const fo4::PluginFormIdContext& context,
                     const std::set<fo4::FormKey>& children, std::vector<std::uint32_t>& labels,
                     std::set<fo4::FormKey>& parents) {
  const bool labelled = fo4::group_label_is_form_id(group.header.group_type);
  if (labelled) labels.push_back(group.header.label_as_u32());
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<fo4::Group>(&child)) {
      collect_parents(*nested, context, children, labels, parents);
    } else if (children.contains(std::get<fo4::Record>(child).form_key)) {
      for (const auto label : labels) parents.insert(fo4::resolve_plugin_form_id(fo4::RawFormId{label}, context));
    }
  }
  if (labelled) labels.pop_back();
}

void copy_referencers(fo4::Plugin& patch, const fo4::env::Environment& env, const Items& items,
                      std::size_t patch_index) {
  std::map<std::size_t, std::set<fo4::FormKey>> missing;
  for (const auto& [key, index] : items) {
    if (fo4::find_record(patch, key) == nullptr) missing[index].insert(key);
  }
  std::set<fo4::FormKey> parents;
  for (const auto& [index, keys] : missing) {
    const auto context = fo4::plugin_form_id_context(env.plugin(index));
    std::vector<std::uint32_t> labels;
    for (const auto& group : env.plugin(index).groups) collect_parents(group, context, keys, labels, parents);
  }
  std::erase_if(parents, [&](const auto& key) { return fo4::find_record(patch, key) != nullptr; });

  Items others;
  for (const auto& [index, keys] : missing) {
    std::vector<fo4::FormKey> placed;
    for (const auto& key : keys) {
      const auto signature = record_in(env, key, index).header.signature;
      if (signature == fo4::Signature::from_string("REFR") || signature == fo4::Signature::from_string("ACHR")) {
        placed.push_back(key);
      } else {
        others.emplace_back(key, index);
      }
    }
    if (fo4::forms::copy_placed_references_as_overrides(patch, env.plugin(index), placed, false) !=
        fo4::forms::PlacedReferenceCopyStatus::inserted) {
      throw Refusal{"ReferenceCopyFailed", "Could not copy placed reference overrides from " +
                                               std::string(env.plugin(index).key.filename())};
    }
  }
  // Constraint: placed copies go first, because only they can bring a persistent worldspace CELL.
  for (const auto& [key, index] : others) {
    if (fo4::find_record(patch, key) == nullptr) copy_referencer(patch, env.plugin(index), key);
  }

  for (const auto& parent : parents) {
    std::optional<std::size_t> newest;
    for (const auto& ref : env.versions(parent)) {
      if (ref.plugin < patch_index) newest = std::max(newest.value_or(0), ref.plugin);
    }
    if (newest && fo4::copy_record_as_override(patch, env.plugin(*newest), parent, true) !=
                      fo4::RecordCopyStatus::replaced) {
      throw Refusal{"ReferenceCopyFailed", "Could not copy winning parent record into patch: " + parent.to_string()};
    }
  }
}

void sort_masters(fo4::Plugin& patch, const fo4::env::Environment& env) {
  std::vector<fo4::PluginKey> order;
  for (const auto& info : env.plugins()) order.push_back(info.key);
  const bool all_loaded = std::all_of(patch.header.masters.begin(), patch.header.masters.end(), [&](const auto& master) {
    return std::find(order.begin(), order.end(), master.key) != order.end();
  });
  if (all_loaded) patch = fo4::sort_plugin_masters(std::move(patch), order);
}

// Constraint: a throw can leave patch half rewritten, so pass a transactional copy.
Repointed repoint(Remap& remap, fo4::Plugin& patch, const std::string& from_text, const std::string& to_text,
                  bool dry_run) {
  const auto& env = remap.env.value;
  const auto from = resolve_record(env, trimmed(from_text));
  const auto to = resolve_record(env, trimmed(to_text));
  if (from == to) throw Refusal{"ReferenceRemapSameKey", "'from' and 'to' are the same record"};
  if (env.winner(to) == nullptr) {
    throw Refusal{"ReferenceRemapTargetMissing",
                  "Replacement target does not resolve in the loaded environment: " + to.to_string()};
  }
  const auto patch_found = env.find_plugin(remap.patch_name);
  if (!patch_found) throw Refusal{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + remap.patch_name};
  const std::size_t patch_index = *patch_found;
  fo4::assign_record_form_keys(patch);
  if (!remap.covered.contains(from.owner())) {
    require_reference_coverage(env, from);
    remap.covered.insert(from.owner());
  }

  auto found = referencers(remap.env, from, patch, patch_index);
  const std::string skipped = found.erase(to) == 0 ? std::string{}
                                                   : "\nSkipped " + to.to_string() + ": the replacement target references " +
                                                         from.to_string() + " and would then reference itself.";
  if (found.empty()) {
    return {(skipped.empty() ? "Nothing references " : "No other record references ") + from.to_string() +
            "; nothing to change." + skipped};
  }
  const Items items(found.begin(),
                    std::next(found.begin(), static_cast<std::ptrdiff_t>(std::min(found.size(), remap.cap))));
  for (const auto& [key, index] : items) {
    if (index <= patch_index) continue;
    throw Refusal{"PatchLoadOrderTooEarly",
                  "Refused before changing any records: '" + remap.patch_name + "' loads before '" +
                      std::string(env.plugin(index).key.filename()) + "', which carries the winning version of " +
                      key.to_string() + ". Move the patch after that plugin first."};
  }
  std::size_t records = 0;
  std::size_t links = 0;
  copy_referencers(patch, env, items, patch_index);
  declare_owner(patch, env, to, patch_index);
  for (const auto& [key, index] : items) {
    const auto changed = fo4::rekey_record_form_links(patch, key, from, to);
    links += changed;
    if (changed != 0) ++records;
  }
  sort_masters(patch, env);
  if (dry_run) return {preview(env, patch, items, found.size(), from, to, remap.patch_name) + skipped, true};
  return {"Repointed " + std::to_string(records) + " of " + std::to_string(found.size()) +
              " referencing record(s) from " + from.to_string() + " to " + to.to_string() + " in " +
              remap.patch_name + " (" + std::to_string(links) +
              " link(s)). Ensure " + remap.patch_name +
              " loads after the plugins it copied from. SavePlugin to persist." + skipped,
          true};
}

std::size_t referencer_cap(std::size_t requested) {
  return requested == 0 ? k_default_referencers : std::min(requested, k_max_referencers);
}

// A patch that is not loaded stays empty here; repoint refuses it before reading it.
fo4::Plugin scratch_patch(const Remap& remap, const radicle_plugin* patch) {
  if (patch != nullptr) return patch->value;
  const auto index = remap.env.value.find_plugin(remap.patch_name);
  return index ? remap.env.value.plugin(*index) : fo4::Plugin{};
}

json repoint_list(Remap& remap, radicle_plugin* patch, const char* list_text) {
  const auto parsed = fo4::parse_reference_remap_list(list_text);
  const bool dry_run = patch == nullptr;
  auto working = scratch_patch(remap, patch);
  json entries = json::array();
  std::size_t failed = parsed.messages.size();
  bool changed = false;
  for (const auto& entry : parsed.entries) {
    json row = {{"line", entry.line}, {"from", entry.from}, {"to", entry.to}, {"ok", false}};
    try {
      auto trial = working;
      auto result = repoint(remap, trial, entry.from, entry.to, dry_run);
      working = std::move(trial);
      changed = changed || result.changed;
      row["ok"] = true;
      row["result"] = std::move(result.text);
    } catch (const Refusal& refusal) {
      row["error"] = refusal.message;
      ++failed;
    } catch (const std::exception& error) {
      row["error"] = error.what();
      ++failed;
    }
    entries.push_back(std::move(row));
  }
  if (dry_run) changed = false;
  if (changed) patch->value = std::move(working);
  json reply = {{"entries", std::move(entries)},
                {"messages", parsed.messages},
                {"failed", failed},
                {"skipped", parsed.messages.size()},
                {"dryRun", dry_run}};
  return edit_reply(std::move(reply), changed);
}

json wrap_record(radicle_plugin& destination, const radicle_plugin& source, const fo4::FormKey& key,
                 const std::string& editor_id) {
  const auto* tables = source.tables_loaded ? &source.tables : nullptr;
  const fo4::CopiedTextRequired text_required;
  const auto result =
      fo4::forms::copy_record_as_wrapper(destination.value, source.value, key, editor_id, tables);
  const std::string text = key.to_string();
  const std::string target(destination.value.key.filename());
  switch (result.status) {
    case fo4::forms::WrapperCopyStatus::wrapped:
      break;
    case fo4::forms::WrapperCopyStatus::source_missing:
      throw Refusal{"RecordNotFound",
                    "Record is not present in " + std::string(source.value.key.filename()) + ": " + text};
    case fo4::forms::WrapperCopyStatus::unsupported_signature:
      throw Refusal{"WrapperUnsupportedType",
                    "Copy as wrapper supports only LVLI, LVLN, or LVSP, not " +
                        fo4::find_record(source.value, key)->header.signature.to_string() + ": " + text};
    case fo4::forms::WrapperCopyStatus::editor_id_unchanged:
      throw Refusal{"WrapperEditorIdSameAsSource",
                    "Wrapped copy needs an EditorID different from " + editor_id + ": " + text};
    case fo4::forms::WrapperCopyStatus::override_failed:
      throw Refusal{"WrapperTargetOverrideDiffers",
                    target + " already overrides " + text + " with different content; wrap from " + target +
                        " instead so its entries are kept"};
    case fo4::forms::WrapperCopyStatus::nested_source:
      throw Refusal{"RecordContainmentUnsupported",
                    "Cannot insert this record without reproducing its nested source GRUP hierarchy: " + text};
    case fo4::forms::WrapperCopyStatus::leveled_list_failed:
      throw Refusal{"LeveledListCreateFailed", "Wrapper entry could not be added to " + text};
  }
  return edit_reply("Copied " + text + " as wrapper in " + target + "; entries moved to NEW record " +
                        result.copy.to_string() +
                        (editor_id.empty() ? std::string{} : " ('" + editor_id + "')") + ".",
                    true);
}

}  // namespace

radicle_status radicle_plugin_repoint_referencing_records(radicle_plugin* patch,
                                                         const radicle_env* env,
                                                         const char* patch_name,
                                                         const char* from,
                                                         const char* to,
                                                         size_t max_records,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size) {
  return reply_json("unknown exception while repointing referencing records", out_bytes, out_size, [&] {
    if (env == nullptr || blank(patch_name) || blank(from) || blank(to)) {
      throw Refusal{"ReferenceRemapArgumentsMissing",
                    "ChangeReferencingRecords requires from, to, and patch plugin"};
    }
    const fo4::CopiedTextRequired text_required;
    const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
    return failing_as("ReferenceRemapFailed", [&] {
      Remap remap{*env, patch_name, referencer_cap(max_records)};
      auto working = scratch_patch(remap, patch);
      auto result = repoint(remap, working, from, to, patch == nullptr);
      const bool changed = result.changed && patch != nullptr;
      if (changed) patch->value = std::move(working);
      return edit_reply(std::move(result.text), changed);
    });
  });
}

radicle_status radicle_plugin_repoint_referencing_list(radicle_plugin* patch,
                                                      const radicle_env* env,
                                                      const char* patch_name,
                                                      const char* list_text,
                                                      size_t max_records,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size) {
  return reply_json("unknown exception while repointing a reference list", out_bytes, out_size, [&] {
    if (env == nullptr || blank(patch_name) || blank(list_text)) {
      throw Refusal{"BatchReferenceRemapArgumentsMissing",
                    "BatchChangeReferencingRecords requires the list text and the patch plugin"};
    }
    const fo4::CopiedTextRequired text_required;
    const fo4::ProvidedCopyStrings strings(env->provided_copy_strings());
    return failing_as("ReferenceRemapFailed", [&] {
      Remap remap{*env, patch_name, referencer_cap(max_records)};
      return repoint_list(remap, patch, list_text);
    });
  });
}

radicle_status radicle_plugin_copy_record_as_wrapper(radicle_plugin* destination,
                                                    const radicle_plugin* source,
                                                    const char* form_key,
                                                    const char* editor_id,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size) {
  return reply_json("unknown exception while copying a record as a wrapper", out_bytes, out_size, [&] {
    if (destination == nullptr || source == nullptr || blank(form_key)) {
      throw Refusal{"FormKeyMissing", "destination, source and a record FormKey are required"};
    }
    const auto key = parse_record_key(form_key);
    try {
      return wrap_record(*destination, *source, key, editor_id != nullptr ? editor_id : "");
    } catch (const fo4::forms::LeveledListError& error) {
      throw Refusal{"LeveledListCreateFailed", error.what()};
    } catch (const std::exception& error) {
      throw Refusal{"CopyWrapperFailed", error.what()};
    }
  });
}
