#include "fo4/plugin/plugin_delta.hpp"

#include "child_groups.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::identical {
bool same_record(const Record& left, const Record& right, bool exact = false);
}

namespace fo4 {
namespace {

struct KeyMap {
  PluginKey older;
  PluginKey newer;

  FormKey to_older(const FormKey& key) const {
    return key.owner() == newer ? FormKey(older, key.local()) : key;
  }
  FormKey to_newer(const FormKey& key) const {
    return key.owner() == older ? FormKey(newer, key.local()) : key;
  }
};

bool scan_identical(const Group& group, const RecordIndex& older, const KeyMap& map,
                    std::vector<FormKey>& unchanged) {
  bool cleared = true;
  for (std::size_t index = 0; index < group.children.size(); ++index) {
    if (const auto* nested = std::get_if<Group>(&group.children[index])) {
      cleared = scan_identical(*nested, older, map, unchanged) && cleared;
      continue;
    }
    const auto& record = std::get<Record>(group.children[index]);
    const auto* child = record_child_group(group, index);
    const bool children_cleared = child == nullptr || scan_identical(*child, older, map, unchanged);
    if (child != nullptr) ++index;
    const auto* previous = record.undecodable ? nullptr : older.find(map.to_older(record.form_key));
    if (children_cleared && previous != nullptr && !previous->undecodable &&
        identical::same_record(record, *previous, true)) {
      unchanged.push_back(record.form_key);
    } else {
      cleared = false;
    }
  }
  return cleared;
}

std::size_t count_records(const Plugin& plugin) {
  std::size_t count = 0;
  for (const auto& group : plugin.groups) visit_group_records(group, [&](const Record&) { ++count; });
  return count;
}

Record deleted_stub(const Record& source, const KeyMap& map) {
  Record stub = source;
  stub.form_key = map.to_newer(source.form_key);
  auto flags = (source.header.flags.value() | RecordFlags::deleted) & ~RecordFlags::compressed;
  if (can_be_partial(source.header.signature)) flags &= ~RecordFlags::partial_form;
  stub.header.flags = RecordFlags{flags};
  stub.compressed = false;
  stub.raw_compressed.reset();
  std::vector<Subrecord> kept;
  if (is_placed_reference_signature(source.header.signature)) {
    for (const auto& sub : source.subrecords) {
      if (sub.signature == sig_name) {
        kept.push_back(sub);
        break;
      }
    }
  }
  stub.subrecords = std::move(kept);
  stub.original_range.clear();
  stub.header.data_size = 0;
  stub.uncompressed_size = 0;
  return stub;
}

Group& top_group_for(Plugin& plugin, const Group& like) {
  for (auto& group : plugin.groups) {
    if (group.header.group_type == static_cast<std::int32_t>(GroupType::top) &&
        group.header.top_label() == like.header.top_label()) {
      return group;
    }
  }
  Group created;
  created.header = like.header;
  plugin.groups.push_back(std::move(created));
  return plugin.groups.back();
}

}  // namespace

PluginDeltaResult create_plugin_delta(const Plugin& older, const Plugin& newer,
                                      const PluginDeltaOptions& options) {
  const auto same_masters =
      older.header.masters.size() == newer.header.masters.size() &&
      std::equal(older.header.masters.begin(), older.header.masters.end(), newer.header.masters.begin(),
                 [](const MasterReference& left, const MasterReference& right) { return left.key == right.key; });
  if (options.require_same_masters && !same_masters) {
    throw std::invalid_argument("delta patch requires both plugin versions to list the same masters in the same order");
  }

  const KeyMap map{older.key, newer.key};
  const RecordIndex older_index(older);
  const RecordIndex newer_index(newer);

  PluginDeltaResult out;
  out.plugin = newer;
  std::vector<FormKey> unchanged;
  for (const auto& group : newer.groups) scan_identical(group, older_index, map, unchanged);
  out.removed_identical = remove_records(out.plugin, unchanged);

  for (const auto& group : older.groups) {
    if (!options.add_deleted) break;
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) continue;
    for (const auto& child : group.children) {
      if (const auto* nested = std::get_if<Group>(&child)) {
        visit_group_records(*nested, [&](const Record& record) {
          if (!record.undecodable && newer_index.find(map.to_newer(record.form_key)) == nullptr) {
            ++out.skipped_nested_deleted;
          }
        });
        continue;
      }
      const auto& record = std::get<Record>(child);
      if (record.undecodable || record.header.flags.is_deleted()) continue;
      if (newer_index.find(map.to_newer(record.form_key)) != nullptr) continue;
      top_group_for(out.plugin, group).children.push_back(deleted_stub(record, map));
      ++out.deleted_added;
    }
  }
  if (out.deleted_added != 0) {
    out.plugin.original_range.clear();
    out.plugin.original_structure_fingerprint = 0;
  }
  out.kept = count_records(out.plugin);
  return out;
}

}  // namespace fo4
