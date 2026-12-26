#include "fo4/plugin/mutation.hpp"

#include "child_groups.hpp"
#include "copy_hierarchy.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cstring>
#include <set>

namespace fo4 {
namespace {

GroupHeader new_top_group_header(Signature signature) {
  GroupHeader header;
  const auto label = signature.bytes();
  for (std::size_t i = 0; i < label.size(); ++i) {
    header.label[i] = std::byte{static_cast<std::uint8_t>(label[i])};
  }
  header.group_type = 0;
  return header;
}

const Group* source_top_group_for_record(const Plugin& source,
                                         const Record* source_record) {
  for (const auto& group : source.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* record = std::get_if<Record>(&child);
      if (record == source_record) return &group;
    }
  }
  return nullptr;
}

using detail::find_mutable_record;
using detail::has_master;
using detail::owner_kind;
using detail::require_plugin_decodable;

Record* find_top_level_record(Plugin& plugin, const FormKey& record_key) {
  for (auto& group : plugin.groups) {
    if (group.header.group_type != 0) continue;
    for (auto& child : group.children) {
      auto* record = std::get_if<Record>(&child);
      if (record != nullptr && record->form_key == record_key) {
        require_decodable(*record);
        return record;
      }
    }
  }
  return nullptr;
}

bool erase_record(Group& group, const FormKey& record_key, std::set<FormKey>& removed) {
  for (std::size_t i = 0; i < group.children.size(); ++i) {
    if (auto* sub = std::get_if<Group>(&group.children[i])) {
      if (!erase_record(*sub, record_key, removed)) continue;
      if (sub->children.empty()) {
        group.children.erase(group.children.begin() + static_cast<std::ptrdiff_t>(i));
      }
      return true;
    }
    const auto& record = std::get<Record>(group.children[i]);
    if (record.form_key != record_key) continue;
    removed.insert(record.form_key);
    auto stop = i + 1;
    if (const auto* child = record_child_group(group, i); child != nullptr) {
      visit_group_records(*child, [&](const Record& inner) { removed.insert(inner.form_key); });
      stop = i + 2;
    }
    group.children.erase(group.children.begin() + static_cast<std::ptrdiff_t>(i),
                         group.children.begin() + static_cast<std::ptrdiff_t>(stop));
    return true;
  }
  return false;
}

std::set<FormKey> erase_subtree(Plugin& plugin, const FormKey& record_key) {
  std::set<FormKey> removed;
  for (auto it = plugin.groups.begin(); it != plugin.groups.end(); ++it) {
    if (!erase_record(*it, record_key, removed)) continue;
    if (it->children.empty()) plugin.groups.erase(it);
    break;
  }
  return removed;
}

}  // namespace

// Constraint: top-group order is xEdit's FO4 AddGroupOrder sequence (SortOrder).
constexpr Signature k_canonical_top_groups[] = {
    Signature::from_string("GMST"), Signature::from_string("KYWD"), Signature::from_string("LCRT"),
    Signature::from_string("AACT"), Signature::from_string("TRNS"), Signature::from_string("CMPO"),
    Signature::from_string("TXST"), Signature::from_string("GLOB"), Signature::from_string("DMGT"),
    Signature::from_string("CLAS"), Signature::from_string("FACT"), Signature::from_string("HDPT"),
    Signature::from_string("EYES"), Signature::from_string("RACE"), Signature::from_string("SOUN"),
    Signature::from_string("ASPC"), Signature::from_string("MGEF"), Signature::from_string("LTEX"),
    Signature::from_string("ENCH"), Signature::from_string("SPEL"), Signature::from_string("ACTI"),
    Signature::from_string("TACT"), Signature::from_string("ARMO"), Signature::from_string("BOOK"),
    Signature::from_string("CONT"), Signature::from_string("DOOR"), Signature::from_string("INGR"),
    Signature::from_string("LIGH"), Signature::from_string("MISC"), Signature::from_string("STAT"),
    Signature::from_string("SCOL"), Signature::from_string("MSTT"), Signature::from_string("GRAS"),
    Signature::from_string("TREE"), Signature::from_string("FLOR"), Signature::from_string("FURN"),
    Signature::from_string("WEAP"), Signature::from_string("AMMO"), Signature::from_string("NPC_"),
    Signature::from_string("PLYR"), Signature::from_string("LVLN"), Signature::from_string("KEYM"),
    Signature::from_string("ALCH"), Signature::from_string("IDLM"), Signature::from_string("NOTE"),
    Signature::from_string("PROJ"), Signature::from_string("HAZD"), Signature::from_string("BNDS"),
    Signature::from_string("TERM"), Signature::from_string("LVLI"), Signature::from_string("WTHR"),
    Signature::from_string("CLMT"), Signature::from_string("SPGD"), Signature::from_string("RFCT"),
    Signature::from_string("REGN"), Signature::from_string("NAVI"), Signature::from_string("CELL"),
    Signature::from_string("WRLD"), Signature::from_string("NAVM"), Signature::from_string("DIAL"),
    Signature::from_string("QUST"), Signature::from_string("IDLE"), Signature::from_string("PACK"),
    Signature::from_string("CSTY"), Signature::from_string("LSCR"), Signature::from_string("LVSP"),
    Signature::from_string("ANIO"), Signature::from_string("WATR"), Signature::from_string("EFSH"),
    Signature::from_string("EXPL"), Signature::from_string("DEBR"), Signature::from_string("IMGS"),
    Signature::from_string("IMAD"), Signature::from_string("FLST"), Signature::from_string("PERK"),
    Signature::from_string("BPTD"), Signature::from_string("ADDN"), Signature::from_string("AVIF"),
    Signature::from_string("CAMS"), Signature::from_string("CPTH"), Signature::from_string("VTYP"),
    Signature::from_string("MATT"), Signature::from_string("IPCT"), Signature::from_string("IPDS"),
    Signature::from_string("ARMA"), Signature::from_string("ECZN"), Signature::from_string("LCTN"),
    Signature::from_string("MESG"), Signature::from_string("RGDL"), Signature::from_string("DOBJ"),
    Signature::from_string("DFOB"), Signature::from_string("LGTM"), Signature::from_string("MUSC"),
    Signature::from_string("FSTP"), Signature::from_string("FSTS"), Signature::from_string("SMBN"),
    Signature::from_string("SMQN"), Signature::from_string("SMEN"), Signature::from_string("DLBR"),
    Signature::from_string("MUST"), Signature::from_string("DLVW"), Signature::from_string("EQUP"),
    Signature::from_string("RELA"), Signature::from_string("SCEN"), Signature::from_string("ASTP"),
    Signature::from_string("OTFT"), Signature::from_string("ARTO"), Signature::from_string("MATO"),
    Signature::from_string("MOVT"), Signature::from_string("SNDR"), Signature::from_string("DUAL"),
    Signature::from_string("SNCT"), Signature::from_string("SOPM"), Signature::from_string("COLL"),
    Signature::from_string("CLFM"), Signature::from_string("REVB"), Signature::from_string("PKIN"),
    Signature::from_string("RFGP"), Signature::from_string("AMDL"), Signature::from_string("LAYR"),
    Signature::from_string("COBJ"), Signature::from_string("OMOD"), Signature::from_string("MSWP"),
    Signature::from_string("ZOOM"), Signature::from_string("INNR"), Signature::from_string("KSSM"),
    Signature::from_string("AECH"), Signature::from_string("SCCO"), Signature::from_string("AORU"),
    Signature::from_string("SCSN"), Signature::from_string("STAG"), Signature::from_string("NOCM"),
    Signature::from_string("LENS"), Signature::from_string("GDRY"), Signature::from_string("OVIS"),
};

std::optional<std::size_t> canonical_group_rank(Signature signature) {
  std::size_t rank = 0;
  for (const auto& entry : k_canonical_top_groups) {
    if (entry == signature) return rank;
    ++rank;
  }
  return std::nullopt;
}

Group* find_or_create_top_group(Plugin& plugin, Signature signature) {
  for (auto& group : plugin.groups) {
    if (group.header.group_type == 0 && group.header.top_label() == signature) {
      return &group;
    }
  }

  Group group;
  group.header = new_top_group_header(signature);
  // Constraint: insert ahead of the first group that sorts after (xEdit SortOrder).
  auto position = plugin.groups.end();
  if (const auto rank = canonical_group_rank(signature)) {
    for (auto it = plugin.groups.begin(); it != plugin.groups.end(); ++it) {
      if (it->header.group_type != 0) continue;
      const auto existing = canonical_group_rank(it->header.top_label());
      if (existing && *existing > *rank) {
        position = it;
        break;
      }
    }
  }
  return &*plugin.groups.insert(position, std::move(group));
}

void set_hedr_next_form_id(Plugin& plugin, std::uint32_t next_form_id) {
  Subrecord* hedr = nullptr;
  for (auto& subrecord : plugin.tes4.subrecords) {
    if (subrecord.signature != sig_hedr) continue;
    if (hedr != nullptr) {
      throw FormIdError("TES4 contains duplicate HEDR subrecords");
    }
    hedr = &subrecord;
  }
  if (hedr == nullptr || hedr->data.size() < 12) {
    throw FormIdError("TES4 HEDR must be at least 12 bytes to update next form ID");
  }

  std::memcpy(hedr->data.data() + 8, &next_form_id, sizeof(next_form_id));
  plugin.header.next_form_id = next_form_id;
  plugin.original_range.clear();
  plugin.tes4.original_range.clear();
  plugin.tes4.header.data_size = 0;
  plugin.tes4.uncompressed_size = 0;
}

bool allows_hardcoded_range(const Plugin& plugin) {
  return plugin.header.version >= 1.0f && !plugin.header.masters.empty();
}

std::pair<std::uint32_t, std::uint32_t> local_form_id_range(const Plugin& plugin) {
  if (classify_plugin_kind(plugin.header.tes4_flags, plugin.key) == PluginKind::light) {
    return {allows_hardcoded_range(plugin) ? k_first_light_local_id : k_first_full_local_id, k_light_local_mask};
  }
  return {k_first_full_local_id, k_full_local_mask};
}

std::optional<std::uint32_t> lowered_light_next_form_id(const Plugin& plugin) {
  const auto lowest = allows_hardcoded_range(plugin) ? k_first_light_local_id : k_first_full_local_id;
  auto lowered = lowest;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == sig_tes4 || record->form_key.owner() != plugin.key) continue;
    const auto local = record->form_key.local().value();
    if (local < lowest || local > k_light_local_mask) return std::nullopt;
    lowered = std::max(lowered, local + 1u);
  }
  const auto next = plugin.header.next_form_id & k_full_local_mask;
  if (next <= k_light_local_mask || next <= lowered) return std::nullopt;
  return lowered;
}

FormKey reserve_local_form_key(Plugin& plugin) {
  if (plugin.key.empty()) {
    throw FormIdError("plugin has no identity for local FormID reservation");
  }

  assign_record_form_keys(plugin);

  const auto [lowest, highest] = local_form_id_range(plugin);
  // A light plugin's HEDR nextFormID may legitimately sit below the full-plugin
  // floor, so clamp up to this plugin's own floor rather than rejecting it.
  auto candidate = std::max(plugin.header.next_form_id & k_full_local_mask, lowest);
  if (candidate > highest + 1u) {
    throw FormIdError("HEDR nextFormID is outside this plugin's local FormID range");
  }

  while (candidate <= highest) {
    const FormKey probe{plugin.key, LocalFormId{candidate}};
    if (find_record(plugin, probe) == nullptr) break;
    ++candidate;
  }
  if (candidate > highest) {
    throw FormIdError("no local FormID remains at or above HEDR nextFormID");
  }

  const FormKey key{plugin.key, LocalFormId{candidate}};
  set_hedr_next_form_id(plugin, candidate + 1u);
  return key;
}

FormKey create_local_record(Plugin& plugin, Signature signature) {
  return create_local_record(plugin, signature, {});
}

FormKey create_local_record(Plugin& plugin,
                            Signature signature,
                            std::vector<Subrecord> subrecords) {
  if (signature.packed() == 0 || signature == sig_tes4 || signature == sig_grup) {
    throw FormIdError("invalid major-record signature for local record creation");
  }

  const auto key = reserve_local_form_key(plugin);

  Record record;
  record.header.signature = signature;
  record.header.form_id = encode_plugin_record_id(key, plugin_form_id_context(plugin));
  record.header.form_version = plugin.header.form_version;
  record.form_key = key;
  record.subrecords = std::move(subrecords);

  auto* group = find_or_create_top_group(plugin, signature);
  // Constraint: insert ahead of the first record with a greater form ID, because an override's owner is an earlier load-order index.
  detail::insert_record_by_form_id(*group, std::move(record));

  plugin.original_range.clear();
  plugin.original_structure_fingerprint = 0;
  return key;
}

RecordDeleteStatus delete_local_record(Plugin& plugin, const FormKey& record_key) {
  if (record_key.owner() != plugin.key) return RecordDeleteStatus::not_local;
  require_plugin_decodable(plugin, "delete");

  auto next = plugin;
  assign_record_form_keys(next);
  if (find_record(next, record_key) == nullptr) return RecordDeleteStatus::record_missing;

  // A same-key rekey is a strict no-op scan. It proves every supported mixed
  // FormLink surface is parseable before the tolerant collector is trusted.
  auto coverage_probe = next;
  rekey_form_links(coverage_probe, record_key, record_key);
  const auto links = collect_form_links(coverage_probe);

  const auto removed = erase_subtree(next, record_key);
  if (removed.empty()) return RecordDeleteStatus::record_missing;

  if (std::any_of(links.begin(), links.end(), [&](const auto& link) {
        return link.key == record_key ||
               (removed.contains(link.key) && !removed.contains(link.record));
      })) {
    return RecordDeleteStatus::referenced;
  }

  next.original_range.clear();
  next.original_structure_fingerprint = 0;
  plugin = std::move(next);
  return RecordDeleteStatus::deleted;
}

std::vector<FormKey> records_removed_by_delete(const Plugin& plugin, const FormKey& record_key) {
  if (record_key.owner() != plugin.key) return {};
  auto next = plugin;
  assign_record_form_keys(next);
  const auto removed = erase_subtree(next, record_key);
  return std::vector<FormKey>(removed.begin(), removed.end());
}

bool has_form_id_labelled_child_group(const Plugin& plugin, const FormKey& record_key) {
  const auto context = plugin_form_id_context(plugin);
  bool found = false;
  visit_groups(plugin, [&](const Group& group) {
    if (found || !group_label_is_form_id(group.header.group_type)) return;
    const RawFormId raw{group.header.label_as_u32()};
    if (raw.is_null()) return;
    found = resolve_plugin_form_id(raw, context) == record_key;
  });
  return found;
}

namespace {

void relabel_form_id_child_groups(Group& group,
                                  const PluginFormIdContext& context,
                                  const FormKey& from,
                                  const RawFormId to) {
  for (auto& child : group.children) {
    auto* nested = std::get_if<Group>(&child);
    if (nested == nullptr) continue;
    if (group_label_is_form_id(nested->header.group_type)) {
      const RawFormId raw{nested->header.label_as_u32()};
      if (!raw.is_null() && resolve_plugin_form_id(raw, context) == from) {
        nested->header.set_label_as_u32(to.value());
      }
    }
    relabel_form_id_child_groups(*nested, context, from, to);
  }
}

void relabel_record_child_groups(Plugin& plugin, const FormKey& from, const FormKey& to) {
  const auto context = plugin_form_id_context(plugin);
  const auto encoded = encode_plugin_record_id(to, context);
  for (auto& group : plugin.groups) {
    relabel_form_id_child_groups(group, context, from, encoded);
  }
}

}  // namespace

namespace detail {

RecordRenumberStatus renumber_local_record_in_place(Plugin& next,
                                                    const FormKey& record_key,
                                                    LocalFormId new_local,
                                                    bool repoint_links) {
  if (record_key.owner() != next.key) return RecordRenumberStatus::not_local;
  const auto [lowest, highest] = local_form_id_range(next);
  if (new_local.value() < lowest || new_local.value() > highest) {
    throw FormIdError("new local FormID is outside this plugin's local FormID range");
  }

  assign_record_form_keys(next);
  auto* target = find_mutable_record(next, record_key);
  if (target == nullptr) return RecordRenumberStatus::record_missing;
  if (!collect_supported_renumber_records(next).contains(record_key)) {
    throw FormIdError("nested record renumbering is not supported for this GRUP type");
  }

  const FormKey new_key{next.key, new_local};
  if (new_key == record_key) return RecordRenumberStatus::unchanged;
  if (find_record(next, new_key) != nullptr) return RecordRenumberStatus::target_exists;

  if (repoint_links) rekey_form_links_in_place(next, record_key, new_key);
  relabel_record_child_groups(next, record_key, new_key);
  target = find_mutable_record(next, record_key);
  if (target == nullptr) {
    throw FormIdError("record disappeared during transactional FormLink rekey");
  }

  target->form_key = new_key;
  target->header.form_id = encode_plugin_record_id(new_key, plugin_form_id_context(next));
  target->original_range.clear();
  target->header.data_size = 0;
  target->uncompressed_size = 0;
  if (target->header.signature == sig_cell) {
    relocate_interior_cell_if_needed(next, new_key, new_local.value());
  }

  if (new_local.value() >= (next.header.next_form_id & k_full_local_mask)) {
    set_hedr_next_form_id(next, new_local.value() + 1u);
  }
  next.original_range.clear();
  return RecordRenumberStatus::renumbered;
}

}  // namespace detail

RecordRenumberStatus renumber_local_record(Plugin& plugin,
                                           const FormKey& record_key,
                                           LocalFormId new_local,
                                           bool repoint_links) {
  if (record_key.owner() != plugin.key) return RecordRenumberStatus::not_local;
  require_plugin_decodable(plugin, "renumber");
  auto next = plugin;
  const auto status = detail::renumber_local_record_in_place(next, record_key, new_local, repoint_links);
  if (status == RecordRenumberStatus::renumbered) plugin = std::move(next);
  return status;
}

RecordRenumberStatus inject_local_record(Plugin& plugin,
                                         const FormKey& record_key,
                                         const FormKey& new_key) {
  if (record_key.owner() != plugin.key) return RecordRenumberStatus::not_local;
  require_plugin_decodable(plugin, "inject");
  const auto context = plugin_form_id_context(plugin);
  const auto is_master = std::any_of(context.masters.begin(), context.masters.end(),
                                     [&](const MasterDescriptor& master) {
                                       return master.key == new_key.owner();
                                     });
  if (!is_master) throw FormIdError("injected owner is not a master of this plugin");

  auto next = plugin;
  assign_record_form_keys(next);
  auto* target = find_top_level_record(next, record_key);
  if (target == nullptr) {
    if (find_record(next, record_key) != nullptr) {
      throw FormIdError("nested record injection is not supported");
    }
    return RecordRenumberStatus::record_missing;
  }

  if (find_record(next, new_key) != nullptr) return RecordRenumberStatus::target_exists;

  rekey_form_links(next, record_key, new_key);
  relabel_record_child_groups(next, record_key, new_key);
  target = find_top_level_record(next, record_key);
  if (target == nullptr) {
    throw FormIdError("record disappeared during FormLink rekey");
  }

  target->form_key = new_key;
  target->header.form_id = encode_plugin_record_id(new_key, plugin_form_id_context(next));
  target->original_range.clear();
  target->header.data_size = 0;
  target->uncompressed_size = 0;

  next.original_range.clear();
  plugin = std::move(next);
  return RecordRenumberStatus::renumbered;
}

ReferenceRepointResult repoint_record_references(std::span<Plugin*> plugins,
                                                 const FormKey& from,
                                                 const FormKey& to) {
  ReferenceRepointResult result;
  if (from.owner().empty() || from.owner() != to.owner()) {
    result.status = ReferenceRepointStatus::mismatched_owners;
    return result;
  }
  if (from == to) return result;

  std::vector<std::size_t> touched;
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    const auto* plugin = plugins[index];
    if (plugin == nullptr) continue;
    std::size_t found = 0;
    for (const auto& link : collect_form_links(*plugin)) {
      if (link.key == from) ++found;
    }
    if (found == 0) continue;
    result.references += found;
    touched.push_back(index);
  }
  if (touched.empty()) return result;

  std::vector<Plugin> next;
  next.reserve(touched.size());
  for (const auto index : touched) {
    next.push_back(*plugins[index]);
    rekey_form_links(next.back(), from, to);
  }

  for (std::size_t slot = 0; slot < touched.size(); ++slot) {
    result.plugins.push_back(plugins[touched[slot]]->key);
    *plugins[touched[slot]] = std::move(next[slot]);
  }
  result.status = ReferenceRepointStatus::repointed;
  return result;
}

std::string stored_inline_text(std::string_view value, std::string_view field) {
  const auto stored = text::utf8_to_windows1252(value);
  if (!stored) {
    throw FormIdError(std::string(field) + " is not valid UTF-8 text representable in Windows-1252");
  }
  return *stored;
}

std::string stored_editor_id(std::string_view editor_id) {
  return stored_inline_text(editor_id, "editor ID");
}

bool set_record_editor_id(Plugin& plugin,
                          const FormKey& record_key,
                          std::string_view editor_id) {
  if (editor_id.find('\0') != std::string_view::npos) {
    throw FormIdError("editor ID contains an embedded NUL");
  }
  const auto stored = stored_editor_id(editor_id);
  assign_record_form_keys(plugin);
  bool found = false;
  bool changed = false;

  visit_records(plugin, [&](Record& record) {
    if (found || record.header.signature == sig_tes4 || record.form_key != record_key) {
      return;
    }
    found = true;
    require_decodable(record);

    for (auto& subrecord : record.subrecords) {
      if (subrecord.signature != sig_edid) continue;
      const auto next = encode_zstring(stored);
      if (subrecord.data == next) return;
      subrecord.data = next;
      record.original_range.clear();
      changed = true;
      return;
    }

    Subrecord edid;
    edid.signature = sig_edid;
    edid.data = encode_zstring(stored);
    record.subrecords.insert(record.subrecords.begin(), std::move(edid));
    record.original_range.clear();
    changed = true;
  });

  if (!found) return false;
  if (!changed) return true;

  plugin.original_range.clear();
  return true;
}

ScalarMutationStatus set_record_scalar(
    Plugin& plugin,
    const FormKey& record_key,
    const schema::ScalarFieldDescriptor& field,
    std::string_view value) {
  return set_record_scalar(plugin, record_key, field, 0, value);
}

ScalarMutationStatus set_record_scalar(Plugin& plugin,
                                       const FormKey& record_key,
                                       Signature subrecord_signature,
                                       std::string_view value) {
  assign_record_form_keys(plugin);
  auto* target = find_mutable_record(plugin, record_key);
  if (target == nullptr) return ScalarMutationStatus::record_missing;

  const auto fields = schema::scalar_fields(target->header.signature);
  const auto match = std::find_if(fields.begin(), fields.end(), [&](const auto& field) {
    return field.scalar.subrecord == subrecord_signature;
  });
  if (match == fields.end()) {
    throw schema::ScalarError(
        "subrecord is not registered for this record type in the scalar schema: " +
        subrecord_signature.to_string());
  }
  return set_record_scalar(plugin, record_key, *match, value);
}

FormLinkFieldMutationStatus set_record_formlink_field(
    Plugin& plugin,
    const FormKey& record_key,
    const schema::FormLinkFieldDescriptor& field,
    const FormKey& target) {
  return set_record_formlink_field(plugin, record_key, field, 0, target);
}

namespace {

std::set<PluginKey> collect_required_owners(
    const Plugin& source,
    const Record* source_record,
    const std::optional<NestedCopyPlan>& nested_plan,
    const std::optional<CellContainmentPlan>& cell_plan,
    const FormLinkTypeLookup& type_lookup) {
  std::vector<const Record*> required_records{source_record};
  if (nested_plan) {
    if (nested_plan->cell != nullptr) required_records.push_back(nested_plan->cell);
    if (nested_plan->world != nullptr) required_records.push_back(nested_plan->world);
    if (nested_plan->quest != nullptr) required_records.push_back(nested_plan->quest);
  }
  if (cell_plan && cell_plan->world != nullptr) required_records.push_back(cell_plan->world);
  const auto source_links_context = plugin_form_id_context(source);
  const auto source_links_lookup = type_lookup ? type_lookup : plugin_type_lookup(source);
  std::set<PluginKey> required_owners;
  for (const auto* required : required_records) {
    if (!required->form_key.owner().empty()) required_owners.insert(required->form_key.owner());
    std::optional<Record> scratch;
    const auto& viewed = transient_view(*required, scratch);
    for (const auto& link :
         collect_record_form_links(viewed, source_links_context, source_links_lookup).links) {
      if (!link.key.owner().empty()) required_owners.insert(link.key.owner());
    }
  }
  return required_owners;
}

std::vector<MasterDescriptor> build_override_masters(
    const Plugin& destination,
    const Plugin& source,
    const std::set<PluginKey>& required_owners,
    bool& added_master) {
  std::vector<MasterDescriptor> masters;
  masters.reserve(destination.header.masters.size() + required_owners.size());
  for (const auto& master : destination.header.masters) {
    masters.push_back({master.key, master.kind});
  }
  added_master = false;
  for (const auto& owner : required_owners) {
    if (owner == destination.key || has_master(destination, owner)) continue;
    masters.push_back({owner, owner_kind(source, owner)});
    added_master = true;
  }
  return masters;
}

bool replace_existing_record(Plugin& next, const FormKey& record_key, const Record& copied_record) {
  bool replaced = false;
  visit_records(next, [&](Record& record) {
    if (replaced || record.header.signature == sig_tes4 || record.form_key != record_key) return;
    require_decodable(record);
    record = copied_record;
    replaced = true;
  });
  return replaced;
}

void append_to_top_group(Plugin& next, const Group& source_top_group, Record copied_record) {
  Group* target_group = nullptr;
  for (auto& group : next.groups) {
    if (group.header.group_type == 0 &&
        group.header.top_label() == copied_record.header.signature) {
      target_group = &group;
      break;
    }
  }
  if (target_group == nullptr) {
    Group group;
    group.header = source_top_group.header;
    next.groups.push_back(std::move(group));
    target_group = &next.groups.back();
  }
  target_group->children.emplace_back(std::move(copied_record));
}

Record prepare_copied_record(const Record& source_record,
                             const Plugin& source,
                             const Plugin& next,
                             const FormKey& record_key,
                             FormLinkTypeLookup type_lookup) {
  auto copied_record = source_record;
  copied_record.subrecords.own_record_bytes();
  copied_record.raw_compressed.reset();
  const auto source_context = plugin_form_id_context(source);
  const auto destination_context = plugin_form_id_context(next);
  copied_record.header.form_id = encode_plugin_record_id(record_key, destination_context);
  remap_record_form_links(copied_record, source_context, destination_context, type_lookup);
  resolve_copied_localized_text(copied_record);
  copied_record.original_range.clear();
  copied_record.header.data_size = 0;
  copied_record.uncompressed_size = 0;
  return copied_record;
}

struct OverridePlacementPlan {
  const Group* top_group = nullptr;
  std::optional<NestedCopyPlan> nested;
  std::optional<CellContainmentPlan> cell;
  bool unsupported = false;
  bool has_containment() const { return nested.has_value() || cell.has_value(); }
};

OverridePlacementPlan plan_override_placement(
    const Plugin& source, const Record* source_record, bool target_exists) {
  OverridePlacementPlan plan;
  if (target_exists) return plan;
  plan.top_group = source_top_group_for_record(source, source_record);
  if (plan.top_group != nullptr) return plan;
  plan.nested = plan_nested_copy(source, source_record);
  if (!plan.nested) plan.cell = plan_cell_containment(source, source_record);
  plan.unsupported = !plan.has_containment();
  return plan;
}

bool apply_override_insertion(Plugin& next, const Plugin& source,
                              const OverridePlacementPlan& plan,
                              bool replaced, Record copied_record) {
  if (plan.nested) return insert_nested_copy(next, source, *plan.nested, std::move(copied_record));
  if (plan.cell) return insert_cell_containment(next, source, *plan.cell, std::move(copied_record));
  if (!replaced) append_to_top_group(next, *plan.top_group, std::move(copied_record));
  return true;
}

}

RecordCopyStatus copy_record_as_override(Plugin& destination, const Plugin& source,
                                         const FormKey& record_key, bool overwrite,
                                         FormLinkTypeLookup type_lookup,
                                         const localization::LocalizationTables* source_strings) {
  const CopyLocalizationScope localization_scope(source, destination, source_strings);
  type_lookup = without_copy_conversion(std::move(type_lookup));
  const auto* source_record = find_record(source, record_key);
  if (source_record == nullptr) return RecordCopyStatus::source_missing;
  require_decodable(*source_record);
  const bool target_exists = find_record(destination, record_key) != nullptr;
  if (target_exists && !overwrite) return RecordCopyStatus::already_exists;
  const auto plan = plan_override_placement(source, source_record, target_exists);
  if (plan.unsupported) return RecordCopyStatus::source_containment_unsupported;
  bool added_master = false;
  auto masters = build_override_masters(
      destination, source,
      collect_required_owners(source, source_record, plan.nested, plan.cell, type_lookup), added_master);
  std::optional<Plugin> staged;
  if (added_master || plan.has_containment()) staged = destination;
  Plugin& next = staged ? *staged : destination;
  if (added_master) next = remap_plugin_masters(std::move(next), std::move(masters), type_lookup);
  auto copied_record = prepare_copied_record(*source_record, source, next, record_key, type_lookup);
  const bool replaced = target_exists && replace_existing_record(next, record_key, copied_record);
  if (!apply_override_insertion(next, source, plan, replaced, std::move(copied_record))) {
    return RecordCopyStatus::source_containment_unsupported;
  }
  next.original_range.clear();
  if (!replaced || plan.has_containment()) next.original_structure_fingerprint = 0;
  if (staged) destination = std::move(*staged);
  return replaced ? RecordCopyStatus::replaced : RecordCopyStatus::inserted;
}

RecordDeepCopyResult copy_record_deep(Plugin& destination,
                                      const Plugin& source,
                                      const FormKey& record,
                                      bool overwrite,
                                      const localization::LocalizationTables* source_strings) {
  const CopyLocalizationScope localization_scope(source, destination, source_strings);
  RecordDeepCopyResult result;
  result.key = record;
  if (find_record(source, record) == nullptr) return result;
  const auto target = locate_deep_copy_target(source, record);
  if (!target.supported) {
    result.status = RecordCopyStatus::source_containment_unsupported;
    return result;
  }
  const auto original_groups = collect_groups(destination).size();
  const auto original_records = collect_records(destination).size();
  auto next = destination;
  prepare_deep_copy_masters(next, source, record, target);
  const auto parent_status = copy_record_as_override(next, source, record, overwrite, {}, source_strings);
  if (parent_status != RecordCopyStatus::inserted && parent_status != RecordCopyStatus::replaced) {
    result.status = parent_status;
    return result;
  }
  if (target.child_group != nullptr &&
      !merge_deep_copy_children(next, source, record, *target.child_group, overwrite, result.children)) {
    result.children.clear();
    result.status = RecordCopyStatus::source_containment_unsupported;
    return result;
  }
  next.original_range.clear();
  if (target.child_group != nullptr &&
      (collect_groups(next).size() != original_groups ||
       collect_records(next).size() != original_records)) {
    next.original_structure_fingerprint = 0;
  }
  destination = std::move(next);
  result.status = parent_status;
  return result;
}

}  // namespace fo4
