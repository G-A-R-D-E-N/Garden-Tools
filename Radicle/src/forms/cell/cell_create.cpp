#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"

#include "fo4/core/formid.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/core/signature.hpp"
#include "../placed_reference_copy_internal.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
namespace {

std::string_view text_without_terminator(const Subrecord& subrecord) {
  const auto* begin = reinterpret_cast<const char*>(subrecord.data.data());
  auto size = subrecord.data.size();
  if (size != 0 && subrecord.data.back() == std::byte{0}) --size;
  return {begin, size};
}

bool equal_ignoring_ascii_case(std::string_view left, std::string_view right) {
  return std::equal(left.begin(), left.end(), right.begin(), right.end(),
                    [](char a, char b) {
                      return std::tolower(static_cast<unsigned char>(a)) ==
                             std::tolower(static_cast<unsigned char>(b));
                    });
}

bool editor_id_in_use(const std::vector<GroupChild>& children, std::string_view editor_id,
                      Signature type = sig_cell) {
  for (const auto& child : children) {
    if (const auto* group = std::get_if<Group>(&child)) {
      if (editor_id_in_use(group->children, editor_id, type)) return true;
      continue;
    }
    const auto& record = std::get<Record>(child);
    if (record.header.signature != type) continue;
    for (const auto& subrecord : record.subrecords) {
      if (subrecord.signature == sig_edid &&
          equal_ignoring_ascii_case(text_without_terminator(subrecord), editor_id)) {
        return true;
      }
    }
  }
  return false;
}

Group* ensure_sorted_group(std::vector<GroupChild>& children, GroupType type, std::uint32_t label) {
  const auto type_value = static_cast<std::int32_t>(type);
  auto position = children.begin();
  for (; position != children.end(); ++position) {
    const auto* group = std::get_if<Group>(&*position);
    if (group == nullptr || group->header.group_type != type_value) continue;
    if (group->header.label_as_u32() == label) return &std::get<Group>(*position);
    if (group->header.label_as_u32() > label) break;
  }

  Group created;
  created.header.group_type = type_value;
  created.header.label = detail::u32_label(label);
  return &std::get<Group>(*children.insert(position, std::move(created)));
}

std::vector<GroupChild>::iterator insert_cell(Group& subblock, Record record) {
  const auto form_id = record.header.form_id.value();
  auto position = subblock.children.begin();
  for (; position != subblock.children.end(); ++position) {
    const auto* existing = std::get_if<Record>(&*position);
    if (existing != nullptr && existing->header.signature == sig_cell &&
        existing->header.form_id.value() > form_id) {
      break;
    }
  }
  return subblock.children.emplace(position, std::move(record));
}

std::string checked_editor_id(const Plugin& plugin, std::string_view editor_id, Signature type = sig_cell) {
  const auto label = type == sig_cell ? std::string("CELL") : std::string("WRLD");
  if (editor_id.empty()) {
    throw CellError(type == sig_cell ? "interior CELL requires a non-empty editor ID"
                                     : "WRLD requires a non-empty editor ID");
  }
  if (editor_id.find('\0') != std::string_view::npos) {
    throw CellError(label + " editor ID cannot contain an embedded NUL");
  }
  auto stored = stored_editor_id(editor_id);
  for (const auto& group : plugin.groups) {
    if (editor_id_in_use(group.children, stored, type)) {
      throw CellError(label + " editor ID is already used in this plugin");
    }
  }
  return stored;
}

const Record* find_cell_with_parent(const std::vector<GroupChild>& children, std::int32_t parent_type,
                                    const FormKey& key, std::int32_t& found_parent) {
  for (const auto& child : children) {
    if (const auto* group = std::get_if<Group>(&child)) {
      if (const auto* found = find_cell_with_parent(group->children, group->header.group_type, key, found_parent)) {
        return found;
      }
      continue;
    }
    const auto& record = std::get<Record>(child);
    if (record.form_key != key) continue;
    found_parent = parent_type;
    return &record;
  }
  return nullptr;
}

void file_interior_cell(Plugin& plugin, Record record, std::optional<Group> children = std::nullopt) {
  const auto object_id = record.header.form_id.value() & k_full_local_mask;
  auto* top = find_or_create_top_group(plugin, sig_cell);
  auto* block = ensure_sorted_group(top->children, GroupType::interior_cell_block, object_id % 10u);
  auto* subblock = ensure_sorted_group(
      block->children, GroupType::interior_cell_subblock, (object_id / 10u) % 10u);
  const auto filed = insert_cell(*subblock, std::move(record));
  if (children.has_value()) subblock->children.emplace(std::next(filed), std::move(*children));
}

struct CellCopySource {
  const env::RecordRef* ref{nullptr};
  FormKey key;
  bool persistent{false};
};

class DuplicateKeys {
public:
  void add(const FormKey& from, const FormKey& to, Signature signature) {
    moved_.emplace(from, to);
    types_.emplace(to, signature);
  }

  std::optional<FormKey> translate(const FormKey& key) const {
    const auto found = moved_.find(key);
    if (found == moved_.end()) return std::nullopt;
    return found->second;
  }

  std::optional<Signature> type_of(const FormKey& key) const {
    const auto found = types_.find(key);
    if (found == types_.end()) return std::nullopt;
    return found->second;
  }

private:
  std::map<FormKey, FormKey> moved_;
  std::map<FormKey, Signature> types_;
};

Record copy_into(const Record& source,
                 const FormKey& key,
                 const PluginFormIdContext& source_context,
                 const PluginFormIdContext& destination_context,
                 const FormKeyTranslator& translate,
                 const FormLinkTypeLookup& types) {
  require_decodable(source);
  auto copied = source;
  copied.subrecords.own_record_bytes();
  copied.form_key = key;
  copied.header.form_id = encode_plugin_record_id(key, destination_context);
  remap_record_form_links_by_key(copied, source_context, destination_context, translate, types);
  copied.original_range.clear();
  copied.header.data_size = 0;
  copied.uncompressed_size = 0;
  return copied;
}

void rename_copied_cell(Record& record, const std::string& stored, bool drop_name) {
  std::vector<Subrecord> kept;
  kept.reserve(record.subrecords.size() + 1);
  bool named = false;
  for (auto& subrecord : record.subrecords) {
    if (subrecord.signature == sig_full && drop_name) continue;
    if (subrecord.signature == sig_edid) {
      if (named) continue;
      named = true;
      kept.push_back(Subrecord{sig_edid, encode_zstring(stored), false});
      continue;
    }
    kept.push_back(std::move(subrecord));
  }
  if (!named) kept.insert(kept.begin(), Subrecord{sig_edid, encode_zstring(stored), false});
  record.subrecords.clear();
  for (auto& subrecord : kept) record.subrecords.push_back(std::move(subrecord));
}

PluginKind environment_kind(const env::Environment& env, const PluginKey& owner) {
  if (const auto index = env.find_plugin(owner.filename())) return env.plugins()[*index].kind;
  return owner.looks_light() ? PluginKind::light : PluginKind::full;
}

}

FormKey create_interior_cell(Plugin& plugin, std::string_view editor_id) {
  auto next = plugin;
  assign_record_form_keys(next);
  const auto stored = checked_editor_id(next, editor_id);

  const auto key = reserve_local_form_key(next);
  const auto form_id = encode_plugin_record_id(key, plugin_form_id_context(next));

  Record record;
  record.header.signature = sig_cell;
  record.header.form_id = form_id;
  record.header.form_version = next.header.form_version;
  record.form_key = key;
  record.subrecords.push_back(Subrecord{sig_edid, encode_zstring(stored), false});
  record.subrecords.push_back(Subrecord{sig_data, {std::byte{1}, std::byte{0}}, false});

  file_interior_cell(next, std::move(record));

  next.original_range.clear();
  plugin = std::move(next);
  return key;
}


CellDuplicateResult duplicate_interior_cell(Plugin& patch,
                                            const env::Environment& env,
                                            const FormKey& cell,
                                            std::string_view editor_id) {
  const auto* source = env.winner(cell);
  if (source == nullptr || source->record == nullptr) {
    throw CellError("CELL " + cell.to_string() + " is not in the load order");
  }
  if (source->record->header.signature != sig_cell) {
    throw CellError(cell.to_string() + " is not a CELL");
  }
  if (source->record->header.flags.is_deleted()) {
    throw CellError("CELL " + cell.to_string() + " is deleted in its winning plugin");
  }
  if (source->group != GroupType::interior_cell_subblock) {
    throw CellError("only interior CELLs can be duplicated");
  }

  auto next = patch;
  assign_record_form_keys(next);
  const auto stored = checked_editor_id(next, editor_id);

  DuplicateKeys keys;
  const auto new_cell = reserve_local_form_key(next);
  keys.add(cell, new_cell, sig_cell);

  CellDuplicateResult result;
  result.cell = new_cell;
  std::vector<CellCopySource> children;
  for (const auto& child : env.cell_children(cell)) {
    if (child.ref == nullptr || child.ref->record == nullptr) continue;
    const auto& record = *child.ref->record;
    if (record.header.signature == sig_navm) {
      ++result.navmeshes_skipped;
      continue;
    }
    const auto key = reserve_local_form_key(next);
    keys.add(record.form_key, key, record.header.signature);
    children.push_back({child.ref, key, child.persistent});
  }

  const FormLinkTypeLookup types = [&env, &keys](const FormKey& key) -> std::optional<Signature> {
    if (const auto own = keys.type_of(key)) return own;
    if (const auto* winner = env.winner(key); winner != nullptr && winner->record != nullptr) {
      return winner->record->header.signature;
    }
    return std::nullopt;
  };
  const FormKeyTranslator translate = [&keys](const FormKey& key) { return keys.translate(key); };

  std::map<std::size_t, PluginFormIdContext> contexts;
  const auto context_of = [&](std::size_t plugin) -> const PluginFormIdContext& {
    auto found = contexts.find(plugin);
    if (found == contexts.end()) {
      found = contexts.emplace(plugin, plugin_form_id_context(env.plugin(plugin))).first;
    }
    return found->second;
  };

  std::set<PluginKey> owners;
  const auto collect_owners = [&](const env::RecordRef& ref) {
    std::optional<Record> scratch;
    const auto links = collect_record_form_links(transient_view(*ref.record, scratch),
                                                 context_of(ref.plugin), types);
    for (const auto& link : links.links) {
      const auto key = keys.translate(link.key).value_or(link.key);
      if (!key.owner().empty() && key.owner() != next.key) owners.insert(key.owner());
    }
  };
  collect_owners(*source);
  for (const auto& child : children) collect_owners(*child.ref);

  std::vector<MasterDescriptor> masters;
  for (const auto& master : next.header.masters) masters.push_back({master.key, master.kind});
  bool added_master = false;
  for (const auto& owner : owners) {
    if (detail::has_master(next, owner)) continue;
    masters.push_back({owner, environment_kind(env, owner)});
    added_master = true;
  }
  if (added_master) next = remap_plugin_masters(std::move(next), std::move(masters), types);

  const auto destination = plugin_form_id_context(next);
  auto copied_cell = copy_into(*source->record, new_cell, context_of(source->plugin), destination,
                               translate, types);
  const Plugin& cell_source = env.plugin(source->plugin);
  const bool source_localized = cell_source.header.tes4_flags.is_localized();
  const bool drop_name = source_localized != next.header.tes4_flags.is_localized() ||
                         (source_localized && cell_source.key != next.key);
  rename_copied_cell(copied_cell, stored, drop_name);

  Group persistent_bucket;
  persistent_bucket.header = detail::group_header(GroupType::cell_persistent_children,
                                                  copied_cell.header.form_id.value());
  Group temporary_bucket;
  temporary_bucket.header = detail::group_header(GroupType::cell_temporary_children,
                                                 copied_cell.header.form_id.value());
  for (const auto& child : children) {
    auto copied = copy_into(*child.ref->record, child.key, context_of(child.ref->plugin), destination,
                            translate, types);
    carry_copied_text(env.plugin(child.ref->plugin), next, copied);
    auto& bucket = child.persistent ? persistent_bucket : temporary_bucket;
    bucket.children.emplace_back(std::move(copied));
    ++result.references;
  }

  Group cell_children;
  cell_children.header = detail::group_header(GroupType::cell_children,
                                              copied_cell.header.form_id.value());
  if (!persistent_bucket.children.empty()) cell_children.children.emplace_back(std::move(persistent_bucket));
  if (!temporary_bucket.children.empty()) cell_children.children.emplace_back(std::move(temporary_bucket));

  if (cell_children.children.empty()) {
    file_interior_cell(next, std::move(copied_cell));
  } else {
    file_interior_cell(next, std::move(copied_cell), std::move(cell_children));
  }

  next.original_range.clear();
  next.original_structure_fingerprint = 0;
  patch = std::move(next);
  return result;
}

WorldspaceCreation create_worldspace(Plugin& plugin, std::string_view editor_id) {
  auto next = plugin;
  assign_record_form_keys(next);
  const auto stored = checked_editor_id(next, editor_id, sig_wrld);
  const auto created = create_record(next, sig_wrld, stored);
  if (created.status != RecordCreateStatus::created) {
    throw CellError("WRLD could not be created from its schema defaults");
  }
  const auto persistent = create_worldspace_persistent_cell(next, created.key, 0);
  plugin = std::move(next);
  return {created.key, persistent};
}

CellDeleteResult delete_plugin_cell(Plugin& plugin, const FormKey& cell) {
  if (cell.owner() != plugin.key) {
    throw CellError("only a CELL that this plugin created can be deleted; this one comes from " +
                    std::string(cell.owner().filename()));
  }
  auto next = plugin;
  assign_record_form_keys(next);
  const Record* found = nullptr;
  std::int32_t parent_type = 0;
  for (const auto& group : next.groups) {
    if (group.header.top_label() != sig_cell && group.header.top_label() != sig_wrld) continue;
    found = find_cell_with_parent(group.children, group.header.group_type, cell, parent_type);
    if (found != nullptr) break;
  }
  if (found == nullptr) throw CellError("CELL is not in this plugin");
  if (found->header.signature != sig_cell) throw CellError("record is not a CELL");
  if (parent_type == static_cast<std::int32_t>(GroupType::world_children)) {
    throw CellError("a worldspace's persistent CELL cannot be deleted");
  }

  CellDeleteResult result;
  for (const auto& key : records_removed_by_delete(next, cell)) {
    if (key == cell) continue;
    const auto* record = find_record(next, key);
    if (record == nullptr) continue;
    if (record->header.signature == sig_navm) ++result.navmeshes;
    else if (record->header.signature != sig_land) ++result.references;
  }
  switch (delete_local_record(next, cell)) {
    case RecordDeleteStatus::deleted:
      break;
    case RecordDeleteStatus::referenced:
      throw CellError("another record in this plugin still points at this CELL or at something inside it");
    case RecordDeleteStatus::record_missing:
    case RecordDeleteStatus::not_local:
      throw CellError("CELL is not in this plugin");
  }
  plugin = std::move(next);
  return result;
}

}
