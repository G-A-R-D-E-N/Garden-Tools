#include "fo4/patch/list_merge.hpp"
#include "fo4/patch/override_patch.hpp"

#include "fo4/forms/leveled_list.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <cctype>
#include <cstring>
#include <memory>
#include <set>

namespace fo4::patch {
namespace {

using fo4::detail::has_master;

constexpr std::string_view k_form_list_path = "FLST\\Items";

const Plugin* master_file_holder(const Plugin& plugin,
                                 std::span<const Plugin* const> versions,
                                 std::size_t index) {
  for (std::size_t back = index; back > 0; --back) {
    const auto& candidate = versions[back - 1]->key;
    for (const auto& master : plugin.header.masters) {
      if (master.key == candidate) return versions[back - 1];
    }
  }
  return nullptr;
}

struct LeveledItem {
  forms::LeveledListEntry entry;
  std::optional<FormKey> global;

  friend bool operator==(const LeveledItem&, const LeveledItem&) = default;
};

bool same_leveled_item(const LeveledItem& left, const LeveledItem& right) {
  return left.entry.level == right.entry.level && left.entry.item == right.entry.item;
}

std::optional<FormKey> coed_global(const FormKey& record,
                                   const FormKey& owner,
                                   std::uint32_t raw,
                                   const PluginFormIdContext& context,
                                   const FormLinkTypeLookup& type_lookup) {
  if (owner == FormKey{} || raw == 0) return std::nullopt;
  const auto type = type_lookup(owner);
  if (!type.has_value()) {
    throw ListMergeError("the COED owner " + owner.to_string() + " in " + record.to_string() +
                         " is not loaded, so its global or rank cannot be told apart");
  }
  if (*type != sig_npc_) return std::nullopt;
  return resolve_record_link(RawFormId{raw}, context);
}

template <typename Entry, typename SameItem>
std::vector<Entry> merge_by_identity(std::vector<Entry> target,
                                     std::span<const Entry> previous,
                                     std::span<const Entry> current,
                                     SameItem same_item) {
  const auto entries_of = [&](std::span<const Entry> entries, const Entry& item) {
    std::vector<Entry> found;
    for (const auto& entry : entries) {
      if (same_item(entry, item)) found.push_back(entry);
    }
    return found;
  };
  const auto merge_item = [&](const Entry& item) {
    const auto before = entries_of(previous, item);
    const auto after = entries_of(current, item);
    if (std::is_permutation(before.begin(), before.end(), after.begin(), after.end())) return;
    std::vector<Entry> merged;
    bool placed = false;
    for (const auto& known : target) {
      if (!same_item(known, item)) {
        merged.push_back(known);
      } else if (!placed) {
        merged.insert(merged.end(), after.begin(), after.end());
        placed = true;
      }
    }
    if (!placed) merged.insert(merged.end(), after.begin(), after.end());
    target = std::move(merged);
  };
  for (const auto& entry : previous) merge_item(entry);
  for (const auto& entry : current) merge_item(entry);
  return target;
}

bool same_leveled_multiset(std::span<const LeveledItem> left,
                           std::span<const LeveledItem> right) {
  return std::is_permutation(left.begin(), left.end(), right.begin(), right.end());
}

bool holds_key(std::span<const FormKey> keys, const FormKey& wanted) {
  return std::find(keys.begin(), keys.end(), wanted) != keys.end();
}

std::vector<FormKey> merge_form_list(std::vector<FormKey> target,
                                     std::span<const FormKey> previous,
                                     std::span<const FormKey> current) {
  for (const auto& key : previous) {
    if (holds_key(current, key)) continue;
    std::erase(target, key);
  }
  for (const auto& key : current) {
    if (!holds_key(previous, key) && !holds_key(target, key)) target.push_back(key);
  }
  return target;
}

PluginKind owner_kind(const env::Environment& env, const PluginKey& owner,
                      std::span<const Plugin* const> sources) {
  const auto index = env.find_plugin(owner.filename());
  if (index.has_value()) return env.plugins()[*index].kind;
  for (const auto* source : sources) {
    for (const auto& master : source->header.masters) {
      if (master.key == owner) return master.kind;
    }
  }
  throw ListMergeError("list merge cannot type the owner " + std::string(owner.filename()) +
                       ": it is not loaded and no merged version carries it as a master");
}

FormLinkTypeLookup environment_type_lookup(const env::Environment& env) {
  return [&env](const FormKey& key) -> std::optional<Signature> {
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr) return std::nullopt;
    return winner->record->header.signature;
  };
}

FormLinkTypeLookup environment_type_lookup(const env::Environment& env, const Plugin& patch) {
  std::map<FormKey, Signature> patch_types;
  for (const auto* record : collect_records(patch)) {
    patch_types.emplace(record->form_key, record->header.signature);
  }
  return [&env, patch_types = std::move(patch_types)](const FormKey& key) -> std::optional<Signature> {
    if (const auto it = patch_types.find(key); it != patch_types.end()) return it->second;
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr) return std::nullopt;
    return winner->record->header.signature;
  };
}

std::set<PluginKey> entry_owners(std::span<const LeveledItem> items) {
  std::set<PluginKey> owners;
  for (const auto& [entry, global] : items) {
    if (!entry.item.owner().empty()) owners.insert(entry.item.owner());
    if (entry.extra.has_value() && !entry.extra->owner.owner().empty()) {
      owners.insert(entry.extra->owner.owner());
    }
    if (global.has_value() && !global->owner().empty()) owners.insert(global->owner());
  }
  return owners;
}

std::set<PluginKey> entry_owners(std::span<const FormKey> keys) {
  std::set<PluginKey> owners;
  for (const auto& key : keys) {
    if (!key.owner().empty()) owners.insert(key.owner());
  }
  return owners;
}

void add_link_owners(std::set<PluginKey>& owners,
                     const Plugin& source,
                     const FormKey& key,
                     const FormLinkTypeLookup& type_lookup) {
  const auto* record = find_record(source, key);
  if (record == nullptr) return;
  if (!key.owner().empty()) owners.insert(key.owner());
  std::optional<Record> scratch;
  const auto& viewed = transient_view(*record, scratch);
  const auto context = plugin_form_id_context(source);
  for (const auto& link : collect_record_form_links(viewed, context, type_lookup).links) {
    if (!link.key.owner().empty()) owners.insert(link.key.owner());
  }
}

std::vector<PluginKey> master_load_order(const env::Environment& env, const Plugin& patch) {
  std::vector<PluginKey> order;
  order.reserve(env.plugins().size() + patch.header.masters.size());
  for (const auto& info : env.plugins()) order.push_back(info.key);
  for (const auto& master : patch.header.masters) {
    if (std::find(order.begin(), order.end(), master.key) == order.end()) {
      order.push_back(master.key);
    }
  }
  return order;
}

void add_entry_masters(Plugin& patch,
                       const env::Environment& env,
                       std::span<const Plugin* const> sources,
                       const std::set<PluginKey>& owners,
                       const FormLinkTypeLookup& type_lookup) {
  std::vector<MasterDescriptor> masters;
  masters.reserve(patch.header.masters.size() + owners.size());
  for (const auto& master : patch.header.masters) masters.push_back({master.key, master.kind});

  bool added = false;
  for (const auto& owner : owners) {
    if (owner == patch.key || has_master(patch, owner)) continue;
    masters.push_back({owner, owner_kind(env, owner, sources)});
    added = true;
  }
  if (!added) return;

  patch = remap_plugin_masters(std::move(patch), std::move(masters), type_lookup);
  const auto order = master_load_order(env, patch);
  patch = sort_plugin_masters(std::move(patch), order, type_lookup);
}

std::vector<LeveledItem> leveled_items(const Plugin& plugin,
                                       const FormKey& key,
                                       const FormLinkTypeLookup& type_lookup) {
  const auto context = plugin_form_id_context(plugin);
  std::vector<LeveledItem> items;
  for (auto& entry : forms::decode_leveled_list(plugin, key).entries) {
    LeveledItem item{std::move(entry), std::nullopt};
    if (item.entry.extra.has_value()) {
      item.global = coed_global(key, item.entry.extra->owner, item.entry.extra->global_or_rank,
                                context, type_lookup);
      if (item.global.has_value()) item.entry.extra->global_or_rank = 0;
    }
    items.push_back(std::move(item));
  }
  return items;
}

std::vector<FormKey> form_list_entries(const Plugin& plugin,
                                       const FormKey& key,
                                       const schema::FormLinkListDescriptor& descriptor) {
  auto values = schema::record_formlink_list_values(plugin, key, descriptor);
  if (!values.has_value()) {
    if (find_record(plugin, key) != nullptr) return {};
    throw ListMergeError("form list record not found: " + key.to_string());
  }
  return std::move(*values);
}

void write_form_list(Plugin& patch,
                     const FormKey& key,
                     const schema::FormLinkListDescriptor& descriptor,
                     std::span<const FormKey> values) {
  const auto cleared = schema::clear_record_formlink_list(patch, key, descriptor);
  if (cleared != schema::FormLinkListMutationStatus::updated &&
      cleared != schema::FormLinkListMutationStatus::unchanged) {
    throw ListMergeError("form list cannot be rewritten: " + key.to_string());
  }
  for (std::size_t index = 0; index < values.size(); ++index) {
    const auto status =
        schema::insert_record_formlink_list_element(patch, key, descriptor, index, values[index]);
    if (status != schema::FormLinkListMutationStatus::updated) {
      throw ListMergeError("form list element cannot be inserted: " + key.to_string());
    }
  }
}

bool has_ordered_edid(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) return false;
  const auto edid = editor_id_of(*record);
  constexpr std::string_view suffix = "orderedlist";
  if (!edid.has_value() || edid->size() < suffix.size()) return false;
  const auto tail = std::string_view(*edid).substr(edid->size() - suffix.size());
  for (std::size_t index = 0; index < suffix.size(); ++index) {
    if (std::tolower(static_cast<unsigned char>(tail[index])) != suffix[index]) return false;
  }
  return true;
}

struct RunSpec {
  Signature head;
  Signature tail;
  Signature counter;
  bool whole_identity{false};
};

const RunSpec k_items_run{sig_cnto, sig_coed, sig_coct, true};
const RunSpec k_factions_run{sig_snam, Signature{}, Signature{}, false};
const RunSpec k_perks_run{sig_prkr, Signature{}, sig_prkz, false};
const RunSpec k_effects_run{sig_splo, Signature{}, Signature::from_string("SPCT"), false};
const RunSpec k_relations_run{Signature::from_string("XNAM"), Signature{}, Signature{}, false};

struct RunLink {
  std::size_t sub{0};
  std::size_t offset{0};
  FormKey key;

  friend bool operator==(const RunLink&, const RunLink&) = default;
};

struct RunEntry {
  std::vector<Subrecord> subs;
  std::vector<FormKey> links;
  std::vector<RunLink> globals;

  friend bool operator==(const RunEntry& left, const RunEntry& right) {
    if (left.links != right.links || left.globals != right.globals ||
        left.subs.size() != right.subs.size()) {
      return false;
    }
    for (std::size_t index = 0; index < left.subs.size(); ++index) {
      if (left.subs[index].signature != right.subs[index].signature ||
          left.subs[index].data != right.subs[index].data) {
        return false;
      }
    }
    return true;
  }
};

bool has_signature(Signature value) { return value.packed() != 0; }

std::uint32_t read_raw(const Subrecord& sub, std::size_t offset) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, sub.data.data() + offset, sizeof(raw));
  return raw;
}

std::vector<RunEntry> decode_run(const Plugin& plugin,
                                 const FormKey& key,
                                 const RunSpec& spec,
                                 const FormLinkTypeLookup& type_lookup) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw ListMergeError("record not found: " + key.to_string());
  const auto context = plugin_form_id_context(plugin);
  std::vector<RunEntry> entries;
  for (const auto& sub : record->subrecords) {
    const bool is_head = sub.signature == spec.head;
    const bool is_tail = has_signature(spec.tail) && sub.signature == spec.tail;
    if (!is_head && !is_tail) continue;
    if (sub.data.size() < sizeof(std::uint32_t)) {
      throw ListMergeError(sub.signature.to_string() + " is too short in " + key.to_string());
    }
    if (is_tail && entries.empty()) {
      throw ListMergeError(sub.signature.to_string() + " has no entry to follow in " +
                           key.to_string());
    }
    Subrecord stored = sub;
    std::fill_n(stored.data.begin(), sizeof(std::uint32_t), std::byte{0});
    if (is_head) entries.emplace_back();
    auto& entry = entries.back();
    const auto link = resolve_record_link(RawFormId{read_raw(sub, 0)}, context);
    constexpr std::size_t global_offset = sizeof(std::uint32_t);
    if (sub.signature == sig_coed && sub.data.size() >= global_offset + sizeof(std::uint32_t)) {
      const auto global =
          coed_global(key, link, read_raw(sub, global_offset), context, type_lookup);
      if (global.has_value()) {
        std::fill_n(stored.data.begin() + global_offset, sizeof(std::uint32_t), std::byte{0});
        entry.globals.push_back({entry.subs.size(), global_offset, *global});
      }
    }
    entry.subs.push_back(std::move(stored));
    entry.links.push_back(link);
  }
  return entries;
}

std::size_t run_insertion_position(Signature record_signature,
                                   const std::vector<Subrecord>& kept,
                                   const RunSpec& spec) {
  const auto constraint = schema::record_authoring_constraint(record_signature);
  if (!constraint.has_value()) return kept.size();
  const auto rules = schema::authoring_subrecords(*constraint);
  const auto rank = [&](Signature signature) -> std::optional<std::size_t> {
    for (std::size_t index = 0; index < rules.size(); ++index) {
      if (rules[index].signature == signature) return index;
    }
    return std::nullopt;
  };
  std::optional<std::size_t> anchor;
  if (has_signature(spec.counter)) anchor = rank(spec.counter);
  if (!anchor.has_value()) anchor = rank(spec.head);
  if (!anchor.has_value()) return kept.size();
  for (std::size_t index = 0; index < kept.size(); ++index) {
    const auto found = rank(kept[index].signature);
    if (found.has_value() && *found > *anchor) return index;
  }
  return kept.size();
}

void write_run(Plugin& patch,
               const FormKey& key,
               const RunSpec& spec,
               std::span<const RunEntry> entries) {
  auto* record = fo4::detail::locate_mutable_record(patch, key);
  if (record == nullptr) throw ListMergeError("record not found in the patch: " + key.to_string());
  const auto context = plugin_form_id_context(patch);

  std::vector<Subrecord> encoded;
  if (!entries.empty() && has_signature(spec.counter)) {
    Subrecord counter{spec.counter, std::vector<std::byte>(sizeof(std::uint32_t)), false};
    const auto count = static_cast<std::uint32_t>(entries.size());
    std::memcpy(counter.data.data(), &count, sizeof(count));
    encoded.push_back(std::move(counter));
  }
  for (const auto& entry : entries) {
    for (std::size_t index = 0; index < entry.subs.size(); ++index) {
      Subrecord sub = entry.subs[index];
      const auto raw = encode_plugin_form_id(entry.links[index], context).value();
      std::memcpy(sub.data.data(), &raw, sizeof(raw));
      for (const auto& global : entry.globals) {
        if (global.sub != index) continue;
        const auto encoded_global = encode_plugin_form_id(global.key, context).value();
        std::memcpy(sub.data.data() + global.offset, &encoded_global, sizeof(encoded_global));
      }
      encoded.push_back(std::move(sub));
    }
  }

  const auto owned = [&](Signature signature) {
    return signature == spec.head || (has_signature(spec.tail) && signature == spec.tail) ||
           (has_signature(spec.counter) && signature == spec.counter);
  };
  std::vector<Subrecord> kept;
  kept.reserve(record->subrecords.size());
  std::optional<std::size_t> first;
  for (auto& item : record->subrecords) {
    if (owned(item.signature)) {
      if (!first.has_value()) first = kept.size();
    } else {
      kept.push_back(std::move(item));
    }
  }
  const auto position =
      first.has_value() ? *first : run_insertion_position(record->header.signature, kept, spec);
  kept.insert(kept.begin() + static_cast<std::ptrdiff_t>(position),
              std::make_move_iterator(encoded.begin()), std::make_move_iterator(encoded.end()));
  record->subrecords = SubrecordList(std::move(kept));
  fo4::detail::mark_record_modified(patch, *record);
}

template <typename Entry, typename Decode, typename Step>
std::vector<Entry> fold_versions(std::span<const Plugin* const> versions,
                                 const FormKey& key,
                                 Decode decode,
                                 Step step) {
  std::vector<Entry> merged = decode(*versions.front(), key);
  for (std::size_t index = 1; index < versions.size(); ++index) {
    const auto* holder = master_file_holder(*versions[index], versions, index);
    if (holder == nullptr) continue;
    auto previous = decode(*holder, key);
    auto current = decode(*versions[index], key);
    merged = step(std::move(merged), previous, current);
  }
  return merged;
}

class ListMerger {
public:
  virtual ~ListMerger() = default;
  virtual bool compute(std::span<const Plugin* const> versions, const FormKey& key) = 0;
  virtual bool faulty() const { return false; }
  virtual void add_owners(std::set<PluginKey>& owners) const = 0;
  virtual void write(Plugin& patch, const FormKey& key) const = 0;
};

class LeveledMerger final : public ListMerger {
public:
  explicit LeveledMerger(const FormLinkTypeLookup& type_lookup) : type_lookup_(type_lookup) {}

  bool compute(std::span<const Plugin* const> versions, const FormKey& key) override {
    const auto decode = [this](const Plugin& plugin, const FormKey& record) {
      return leveled_items(plugin, record, type_lookup_);
    };
    merged_ = fold_versions<LeveledItem>(
        versions, key, decode,
        [](std::vector<LeveledItem> target, const std::vector<LeveledItem>& previous,
           const std::vector<LeveledItem>& current) {
          return merge_by_identity<LeveledItem>(std::move(target), previous, current,
                                                same_leveled_item);
        });
    return !same_leveled_multiset(merged_, decode(*versions.back(), key));
  }
  void add_owners(std::set<PluginKey>& owners) const override {
    const auto found = entry_owners(merged_);
    owners.insert(found.begin(), found.end());
  }
  void write(Plugin& patch, const FormKey& key) const override {
    const auto context = plugin_form_id_context(patch);
    std::vector<forms::LeveledListEntry> entries;
    entries.reserve(merged_.size());
    for (const auto& [entry, global] : merged_) {
      entries.push_back(entry);
      if (global.has_value()) {
        entries.back().extra->global_or_rank = encode_plugin_form_id(*global, context).value();
      }
    }
    if (!forms::replace_leveled_list_entries(patch, key, entries)) {
      throw ListMergeError("leveled list cannot be rewritten: " + key.to_string());
    }
  }

private:
  const FormLinkTypeLookup& type_lookup_;
  std::vector<LeveledItem> merged_;
};

class FormLinkMerger final : public ListMerger {
public:
  FormLinkMerger(schema::FormLinkListDescriptor descriptor, bool ordered_by_edid)
      : descriptor_(descriptor), ordered_by_edid_(ordered_by_edid) {}

  bool compute(std::span<const Plugin* const> versions, const FormKey& key) override {
    faulty_ = false;
    const auto decode = [this](const Plugin& plugin, const FormKey& record) {
      return form_list_entries(plugin, record, descriptor_);
    };
    const auto winner = form_list_entries(*versions.back(), key, descriptor_);
    if (ordered_by_edid_ && has_ordered_edid(*versions.front(), key)) {
      merged_ = fold_versions<FormKey>(
          versions, key, decode,
          [this](std::vector<FormKey> target, const std::vector<FormKey>& previous,
                 const std::vector<FormKey>& current) {
            const bool prefix = previous.size() <= current.size() &&
                                std::equal(previous.begin(), previous.end(), current.begin());
            if (!prefix) {
              faulty_ = true;
              return target;
            }
            target.insert(target.end(),
                          current.begin() + static_cast<std::ptrdiff_t>(previous.size()),
                          current.end());
            return target;
          });
      return merged_ != winner;
    }
    merged_ = fold_versions<FormKey>(
        versions, key, decode,
        [](std::vector<FormKey> target, const std::vector<FormKey>& previous,
           const std::vector<FormKey>& current) {
          return merge_form_list(std::move(target), previous, current);
        });
    return !std::is_permutation(merged_.begin(), merged_.end(), winner.begin(), winner.end());
  }
  bool faulty() const override { return faulty_; }
  void add_owners(std::set<PluginKey>& owners) const override {
    const auto found = entry_owners(merged_);
    owners.insert(found.begin(), found.end());
  }
  void write(Plugin& patch, const FormKey& key) const override {
    write_form_list(patch, key, descriptor_, merged_);
  }

private:
  schema::FormLinkListDescriptor descriptor_;
  bool ordered_by_edid_;
  bool faulty_{false};
  std::vector<FormKey> merged_;
};

class RunMerger final : public ListMerger {
public:
  RunMerger(const RunSpec& spec, const FormLinkTypeLookup& type_lookup)
      : spec_(spec), type_lookup_(type_lookup) {}

  bool compute(std::span<const Plugin* const> versions, const FormKey& key) override {
    const auto decode = [this](const Plugin& plugin, const FormKey& record) {
      return decode_run(plugin, record, spec_, type_lookup_);
    };
    const bool whole = spec_.whole_identity;
    merged_ = fold_versions<RunEntry>(
        versions, key, decode,
        [whole](std::vector<RunEntry> target, const std::vector<RunEntry>& previous,
                const std::vector<RunEntry>& current) {
          return merge_by_identity<RunEntry>(
              std::move(target), previous, current,
              [whole](const RunEntry& left, const RunEntry& right) {
                return whole ? left == right : left.links.front() == right.links.front();
              });
        });
    const auto winner = decode(*versions.back(), key);
    return !std::is_permutation(merged_.begin(), merged_.end(), winner.begin(), winner.end());
  }
  void add_owners(std::set<PluginKey>& owners) const override {
    for (const auto& entry : merged_) {
      const auto found = entry_owners(entry.links);
      owners.insert(found.begin(), found.end());
      for (const auto& global : entry.globals) {
        if (!global.key.owner().empty()) owners.insert(global.key.owner());
      }
    }
  }
  void write(Plugin& patch, const FormKey& key) const override {
    write_run(patch, key, spec_, merged_);
  }

private:
  const RunSpec& spec_;
  const FormLinkTypeLookup& type_lookup_;
  std::vector<RunEntry> merged_;
};

const std::array<Signature, 21> k_merge_signatures{
    sig_lvli, sig_lvln, sig_lvsp, sig_flst,
    Signature::from_string("CONT"), Signature::from_string("FACT"),
    Signature::from_string("RACE"), Signature::from_string("NPC_"),
    Signature::from_string("ALCH"), Signature::from_string("AMMO"),
    Signature::from_string("ARMO"), Signature::from_string("BOOK"),
    Signature::from_string("FLOR"), Signature::from_string("FURN"),
    Signature::from_string("INGR"), Signature::from_string("MGEF"),
    Signature::from_string("MISC"), Signature::from_string("SCRL"),
    Signature::from_string("SLGM"), Signature::from_string("SPEL"),
    Signature::from_string("WEAP"),
};

std::vector<std::unique_ptr<ListMerger>> make_mergers(Signature signature,
                                                      const FormLinkTypeLookup& type_lookup) {
  std::vector<std::unique_ptr<ListMerger>> mergers;
  if (signature == sig_lvli || signature == sig_lvln || signature == sig_lvsp) {
    mergers.push_back(std::make_unique<LeveledMerger>(type_lookup));
    return mergers;
  }
  if (signature == sig_flst) {
    const auto descriptor = schema::formlink_list_descriptor(signature, k_form_list_path);
    if (!descriptor.has_value()) {
      throw ListMergeError("no FormLink list row for " + std::string(k_form_list_path));
    }
    mergers.push_back(std::make_unique<FormLinkMerger>(*descriptor, true));
    return mergers;
  }
  const auto name = signature.to_string();
  if (name == "CONT") {
    mergers.push_back(std::make_unique<RunMerger>(k_items_run, type_lookup));
    return mergers;
  }
  if (name == "FACT") {
    mergers.push_back(std::make_unique<RunMerger>(k_relations_run, type_lookup));
    return mergers;
  }
  if (name == "RACE") {
    mergers.push_back(std::make_unique<RunMerger>(k_effects_run, type_lookup));
    return mergers;
  }
  if (name == "NPC_") {
    mergers.push_back(std::make_unique<RunMerger>(k_items_run, type_lookup));
    mergers.push_back(std::make_unique<RunMerger>(k_factions_run, type_lookup));
    mergers.push_back(std::make_unique<RunMerger>(k_effects_run, type_lookup));
    mergers.push_back(std::make_unique<RunMerger>(k_perks_run, type_lookup));
  }
  const auto keywords = schema::formlink_list_descriptor(signature, name + "\\Keywords");
  if (keywords.has_value()) {
    mergers.push_back(std::make_unique<FormLinkMerger>(*keywords, false));
  }
  return mergers;
}

struct Contest {
  Signature signature{};
  std::vector<const Plugin*> plugins;
};

bool merge_supported(Signature signature) {
  return std::find(k_merge_signatures.begin(), k_merge_signatures.end(), signature) !=
         k_merge_signatures.end();
}

std::map<FormKey, Contest> collect_contests(const env::Environment& env, std::span<const Signature> signatures) {
  std::map<FormKey, Contest> contests;
  for (std::size_t index = 0; index < env.plugins().size(); ++index) {
    const auto& plugin = env.plugin(index);
    for (const auto* record : collect_records(plugin)) {
      if (record->undecodable) continue;
      const auto signature = record->header.signature;
      if (std::find(signatures.begin(), signatures.end(), signature) == signatures.end()) continue;
      auto& contest = contests[record->form_key];
      contest.signature = signature;
      contest.plugins.push_back(&plugin);
    }
  }
  return contests;
}

bool touches_required_source(const Contest& contest, std::span<const PluginKey> required_sources) {
  if (required_sources.empty()) return true;
  for (const auto* plugin : contest.plugins) {
    if (std::find(required_sources.begin(), required_sources.end(), plugin->key) != required_sources.end()) {
      return true;
    }
  }
  return false;
}

void merge_contest(const env::Environment& env, const FormLinkTypeLookup& type_lookup, const FormKey& key,
                   const Contest& contest, Plugin& patch, ListMergeReport& report) {
  const std::span<const Plugin* const> versions(contest.plugins);
  auto mergers = make_mergers(contest.signature, type_lookup);
  std::vector<ListMerger*> changed;
  bool faulty = false;
  for (auto& merger : mergers) {
    const bool differs = merger->compute(versions, key);
    if (merger->faulty()) faulty = true;
    if (differs) changed.push_back(merger.get());
  }
  if (faulty) {
    ++report.counts.faulty;
    report.problems.push_back(key.to_string() +
                              ": ordered list is not a prefix extension, left as the winner");
    return;
  }
  if (changed.empty()) {
    ++report.counts.unchanged;
    return;
  }

  // Invariant: every plugin the winner links to is a patch master before the copy.
  // Stage all mutations in a copy and resolve remaps against the current patch types + env.
  const auto contest_lookup = environment_type_lookup(env, patch);
  Plugin staged = patch;

  std::set<PluginKey> owners;
  for (const auto* merger : changed) merger->add_owners(owners);
  add_link_owners(owners, *versions.back(), key, contest_lookup);
  add_entry_masters(staged, env, versions, owners, contest_lookup);

  const auto masters_before = staged.header.masters.size();
  validate_copy_owner_types(env, staged, *versions.back(), key);
  const auto copied =
      copy_record_as_override(staged, *versions.back(), key, false, contest_lookup);
  if (copied != RecordCopyStatus::inserted && copied != RecordCopyStatus::replaced &&
      copied != RecordCopyStatus::already_exists) {
    throw ListMergeError("the winning record cannot be copied into the patch: " +
                         key.to_string());
  }
  if (staged.header.masters.size() != masters_before) {
    staged = sort_plugin_masters(std::move(staged), master_load_order(env, staged), contest_lookup);
  }

  if (fo4::detail::locate_mutable_record(staged, key) == nullptr) {
    throw ListMergeError("record missing from the patch: " + key.to_string());
  }
  for (const auto* merger : changed) merger->write(staged, key);
  patch = std::move(staged);
  ++report.counts.merged;
  ++report.merged_by_signature[contest.signature.to_string()];
}

}  // namespace

std::span<const Signature> list_merge_signatures() { return k_merge_signatures; }

ListMergeReport merge_lists_into(const env::Environment& env,
                                 std::span<const Signature> signatures,
                                 Plugin& patch,
                                 std::span<const PluginKey> required_sources) {
  for (const auto signature : signatures) {
    if (!merge_supported(signature)) {
      throw ListMergeError("list merging does not cover " + signature.to_string());
    }
  }

  ListMergeReport report;
  const auto type_lookup = environment_type_lookup(env);
  for (const auto& [key, contest] : collect_contests(env, signatures)) {
    if (contest.plugins.size() < 2 || !touches_required_source(contest, required_sources)) continue;
    try {
      merge_contest(env, type_lookup, key, contest, patch, report);
    } catch (const std::exception& error) {
      ++report.counts.failed;
      report.problems.push_back(key.to_string() + ": " + error.what());
    }
  }
  return report;
}

ListMergeResult build_list_merge_patch(const env::Environment& env,
                                       Signature signature,
                                       std::string_view patch_name) {
  if (!merge_supported(signature)) {
    throw ListMergeError("list merging does not cover " + signature.to_string());
  }
  ListMergeResult result;
  result.patch = make_empty_plugin(patch_name);
  static_cast<ListMergeReport&>(result) =
      merge_lists_into(env, std::span<const Signature>(&signature, 1), result.patch);
  return result;
}

}  // namespace fo4::patch
