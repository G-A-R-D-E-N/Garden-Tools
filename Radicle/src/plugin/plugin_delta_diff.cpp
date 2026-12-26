#include "child_groups.hpp"

#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/plugin/merge.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <vector>

// --- merged from src/plugin/plugin_delta.cpp ---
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

std::set<FormKey> reparented_records(const Plugin& older, const Plugin& newer, const KeyMap& map) {
  const auto before = record_placements(older);
  std::set<FormKey> moved;
  for (const auto& [key, place] : record_placements(newer)) {
    const auto found = before.find(map.to_older(key));
    if (found != before.end() && map.to_older(place.parent) != found->second.parent)
      moved.insert(key);
  }
  return moved;
}

bool scan_identical(const Group& group, const RecordIndex& older, const KeyMap& map, const std::set<FormKey>& moved,
                    std::vector<FormKey>& unchanged) {
  bool cleared = true;
  for (std::size_t index = 0; index < group.children.size(); ++index) {
    if (const auto* nested = std::get_if<Group>(&group.children[index])) {
      cleared = scan_identical(*nested, older, map, moved, unchanged) && cleared;
      continue;
    }
    const auto& record = std::get<Record>(group.children[index]);
    const auto* child = record_child_group(group, index);
    const bool children_cleared = child == nullptr || scan_identical(*child, older, map, moved, unchanged);
    if (child != nullptr) ++index;
    const auto* previous = record.undecodable ? nullptr : older.find(map.to_older(record.form_key));
    if (children_cleared && previous != nullptr && !previous->undecodable && !moved.contains(record.form_key) &&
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

struct DeltaStep {
  const Group* group;
  const Record* owner;
};
using DeltaPath = std::vector<DeltaStep>;

template <class Fn> void walk_delta_records(const Group& group, DeltaPath& path, Fn&& fn) {
  for (std::size_t index = 0; index < group.children.size(); ++index) {
    if (const auto* nested = std::get_if<Group>(&group.children[index])) {
      path.push_back({nested, nullptr});
      walk_delta_records(*nested, path, fn);
      path.pop_back();
      continue;
    }
    const auto& record = std::get<Record>(group.children[index]);
    fn(record, path);
    const auto* child = record_child_group(group, index);
    if (child == nullptr)
      continue;
    path.push_back({child, &record});
    walk_delta_records(*child, path, fn);
    path.pop_back();
    ++index;
  }
}

std::size_t insert_delta_record(Group& parent, Record record) {
  auto position = parent.children.size();
  // Constraint: the persistent cell of a worldspace precedes its exterior block groups.
  if (parent.header.group_type == static_cast<std::int32_t>(GroupType::world_children)) {
    position = 0;
    for (std::size_t index = 0; index < parent.children.size(); ++index) {
      const auto* existing = std::get_if<Record>(&parent.children[index]);
      if (existing == nullptr || existing->header.signature != sig_cell)
        continue;
      position = index + (record_child_group(parent, index) != nullptr ? 2 : 1);
    }
  }
  parent.children.insert(parent.children.begin() + static_cast<std::ptrdiff_t>(position), std::move(record));
  return position;
}

Group& delta_block_group(Group& parent, const Group& like) {
  const auto type = like.header.group_type;
  const bool persistent = type == static_cast<std::int32_t>(GroupType::cell_persistent_children);
  const bool in_cell = parent.header.group_type == static_cast<std::int32_t>(GroupType::cell_children);
  // Constraint: group type 10 is visible distant under cell children and quest children elsewhere.
  const bool by_cell = persistent || type == static_cast<std::int32_t>(GroupType::cell_temporary_children) ||
                       (in_cell && type == static_cast<std::int32_t>(GroupType::cell_visible_distant_children));
  for (auto& child : parent.children) {
    auto* group = std::get_if<Group>(&child);
    if (group != nullptr && group->header.group_type == type && (by_cell || group->header.label == like.header.label)) {
      return *group;
    }
  }
  Group created;
  created.header = like.header;
  if (by_cell)
    created.header.label = parent.header.label;
  const auto position = std::find_if(parent.children.begin(), parent.children.end(), [&](const GroupChild& child) {
    const auto* group = std::get_if<Group>(&child);
    if (group == nullptr)
      return false;
    if (by_cell)
      return group->header.group_type > type;
    return group->header.group_type == type && group->header.label_as_u32() > like.header.label_as_u32();
  });
  return std::get<Group>(*parent.children.insert(position, std::move(created)));
}

struct DeltaPlacer {
  const KeyMap& keys;
  const RecordIndex& newer_records;
  const std::map<FormKey, DeltaPath>& newer_owners;
  PluginDeltaResult& result;
  bool localized;

  DeltaPath rebased(const DeltaPath& path) const {
    for (std::size_t depth = path.size(); depth-- > 0;) {
      if (path[depth].owner == nullptr)
        continue;
      const auto found = newer_owners.find(keys.to_newer(path[depth].owner->form_key));
      if (found == newer_owners.end())
        continue;
      DeltaPath moved = found->second;
      moved.insert(moved.end(), path.begin() + static_cast<std::ptrdiff_t>(depth), path.end());
      return moved;
    }
    return path;
  }

  bool can_anchor(const DeltaPath& path) const {
    for (std::size_t depth = 1; depth < path.size(); ++depth) {
      const auto* owner = path[depth].owner;
      const auto type = path[depth].group->header.group_type;
      if (owner == nullptr) {
        const bool in_cell =
            path[depth - 1].group->header.group_type == static_cast<std::int32_t>(GroupType::cell_children);
        if (is_owned_child_group_type(type) ||
            (type == static_cast<std::int32_t>(GroupType::quest_children) && !in_cell)) {
          return false;
        }
      } else if (newer_records.find(keys.to_newer(owner->form_key)) == nullptr &&
                 (owner->undecodable ||
                  (owner->form_key.owner() != keys.older && (localized || owner->header.flags.is_deleted())))) {
        return false;
      }
    }
    return true;
  }

  Group& owned_group(Group& parent, const DeltaStep& step) {
    const auto key = keys.to_newer(step.owner->form_key);
    std::size_t index = 0;
    for (; index < parent.children.size(); ++index) {
      const auto* record = std::get_if<Record>(&parent.children[index]);
      if (record != nullptr && record->form_key == key)
        break;
    }
    if (index == parent.children.size()) {
      if (const auto* kept = newer_records.find(key)) {
        index = insert_delta_record(parent, *kept);
        --result.removed_identical;
      } else if (step.owner->form_key.owner() == keys.older) {
        index = insert_delta_record(parent, deleted_stub(*step.owner, keys));
        ++result.deleted_added;
      } else {
        Record anchor = *step.owner;
        // Constraint: the range points into older's buffer; the writer rejects it in the patch.
        anchor.original_range.clear();
        index = insert_delta_record(parent, std::move(anchor));
      }
    }
    const auto label = std::get<Record>(parent.children[index]).header.form_id.value();
    const auto type = step.group->header.group_type;
    const auto next = index + 1;
    if (next < parent.children.size()) {
      auto* existing = std::get_if<Group>(&parent.children[next]);
      if (existing != nullptr && existing->header.group_type == type && existing->header.label_as_u32() == label) {
        return *existing;
      }
    }
    Group created;
    created.header = step.group->header;
    created.header.set_label_as_u32(label);
    const auto position = parent.children.begin() + static_cast<std::ptrdiff_t>(next);
    return std::get<Group>(*parent.children.insert(position, std::move(created)));
  }

  bool add_stub(const Record& record, const DeltaPath& older_path) {
    const auto path = rebased(older_path);
    if (!can_anchor(path))
      return false;
    Group* current = &top_group_for(result.plugin, *path.front().group);
    for (std::size_t depth = 1; depth < path.size(); ++depth) {
      current = path[depth].owner == nullptr ? &delta_block_group(*current, *path[depth].group)
                                             : &owned_group(*current, path[depth]);
    }
    insert_delta_record(*current, deleted_stub(record, keys));
    ++result.deleted_added;
    return true;
  }
};

}  // namespace

PluginDeltaResult create_plugin_delta(const Plugin& older, const Plugin& newer,
                                      const PluginDeltaOptions& options) {
  const auto same_masters =
      older.header.masters.size() == newer.header.masters.size() &&
      std::equal(older.header.masters.begin(), older.header.masters.end(), newer.header.masters.begin(),
                 [](const MasterReference& left, const MasterReference& right) { return left.key == right.key; });
  if ((options.require_same_masters || options.add_deleted) && !same_masters) {
    throw std::invalid_argument("delta patch requires both plugin versions to list the same masters in the same order");
  }

  const KeyMap map{older.key, newer.key};
  const RecordIndex older_index(older);
  const RecordIndex newer_index(newer);

  PluginDeltaResult out;
  out.plugin = newer;
  std::vector<FormKey> unchanged;
  const auto moved = reparented_records(older, newer, map);
  for (const auto& group : newer.groups)
    scan_identical(group, older_index, map, moved, unchanged);
  out.removed_identical = remove_records(out.plugin, unchanged);

  std::map<FormKey, DeltaPath> newer_owners;
  for (const auto& group : newer.groups) {
    DeltaPath path{{&group, nullptr}};
    walk_delta_records(group, path, [&](const Record& record, const DeltaPath& where) {
      if (can_be_partial(record.header.signature))
        newer_owners.emplace(record.form_key, where);
    });
  }

  const bool localized = older.header.tes4_flags.is_localized() || newer.header.tes4_flags.is_localized();
  DeltaPlacer placer{map, newer_index, newer_owners, out, localized};
  for (const auto& group : older.groups) {
    if (!options.add_deleted) break;
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top)) continue;
    DeltaPath path{{&group, nullptr}};
    walk_delta_records(group, path, [&](const Record& record, const DeltaPath& where) {
      if (record.undecodable || record.header.flags.is_deleted())
        return;
      if (newer_index.find(map.to_newer(record.form_key)) != nullptr)
        return;
      // Constraint: a deleted stub under a master's FormID would delete the master's record.
      if (record.form_key.owner() != older.key || !placer.add_stub(record, where))
        ++out.skipped_nested_deleted;
    });
  }
  if (out.deleted_added != 0) {
    out.plugin.original_range.clear();
    out.plugin.original_structure_fingerprint = 0;
  }
  out.kept = count_records(out.plugin);
  return out;
}

}  // namespace fo4

// --- merged from src/plugin/record_diff.cpp ---
namespace fo4 {
namespace {

using SubrecordKey = std::pair<std::string, std::size_t>;
using SubrecordMap = std::map<SubrecordKey, std::span<const std::byte>>;

SubrecordMap index_subrecords(const Record* record) {
  SubrecordMap out;
  if (record == nullptr) return out;
  std::map<std::string, std::size_t> ordinals;
  for (const auto& subrecord : record->subrecords) {
    const auto signature = subrecord.signature.to_string();
    out.emplace(SubrecordKey{signature, ordinals[signature]++},
                std::span<const std::byte>{subrecord.data});
  }
  return out;
}

const Subrecord* nth_subrecord(const Record& record,
                               std::string_view signature,
                               std::size_t ordinal) {
  std::size_t found = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature.to_string() != signature) continue;
    if (found++ == ordinal) return &subrecord;
  }
  return nullptr;
}

bool bytes_equal(const Subrecord& lhs, const Subrecord& rhs) {
  return lhs.data == rhs.data;
}

std::vector<MatrixCellStatus> compute_statuses(const std::vector<const Subrecord*>& cells) {
  std::vector<MatrixCellStatus> statuses;
  statuses.reserve(cells.size());
  std::vector<std::size_t> present;
  present.reserve(cells.size());
  for (std::size_t i = 0; i < cells.size(); ++i) {
    if (cells[i] != nullptr) present.push_back(i);
  }

  bool all_same = present.size() > 1;
  if (all_same) {
    const auto& first = *cells[present.front()];
    for (const auto index : present) {
      if (!bytes_equal(*cells[index], first)) {
        all_same = false;
        break;
      }
    }
  }

  const auto winner = present.empty() ? cells.size() : present.back();
  for (std::size_t i = 0; i < cells.size(); ++i) {
    if (cells[i] == nullptr) {
      statuses.push_back(MatrixCellStatus::not_defined);
    } else if (present.size() == 1) {
      statuses.push_back(MatrixCellStatus::only);
    } else if (all_same) {
      statuses.push_back(i == present.front() ? MatrixCellStatus::master
                                              : MatrixCellStatus::identical);
    } else if (i == winner) {
      statuses.push_back(MatrixCellStatus::win);
    } else if (i == present.front()) {
      statuses.push_back(MatrixCellStatus::master);
    } else if (bytes_equal(*cells[i], *cells[winner])) {
      statuses.push_back(MatrixCellStatus::override_same);
    } else {
      statuses.push_back(MatrixCellStatus::lose);
    }
  }
  return statuses;
}

bool cells_differ(const std::vector<const Subrecord*>& cells) {
  if (cells.empty()) return false;
  const auto present = static_cast<std::size_t>(
      std::count_if(cells.begin(), cells.end(), [](const Subrecord* cell) { return cell != nullptr; }));
  if (present == 0) return false;
  if (present != cells.size()) return true;
  if (present < 2) return false;
  const auto& first = *cells.front();
  return std::any_of(cells.begin() + 1, cells.end(), [&](const Subrecord* cell) {
    return !bytes_equal(*cell, first);
  });
}

}  // namespace

std::string_view matrix_cell_status_name(MatrixCellStatus status) noexcept {
  switch (status) {
    case MatrixCellStatus::not_defined: return "notdefined";
    case MatrixCellStatus::only: return "only";
    case MatrixCellStatus::master: return "master";
    case MatrixCellStatus::identical: return "identical";
    case MatrixCellStatus::win: return "win";
    case MatrixCellStatus::override_same: return "override";
    case MatrixCellStatus::lose: return "lose";
  }
  return "notdefined";
}

std::size_t count_changed_subrecords(const Record* previous, const Record* current) {
  const auto before = index_subrecords(previous);
  const auto after = index_subrecords(current);
  std::set<SubrecordKey> keys;
  for (const auto& [key, unused] : before) {
    static_cast<void>(unused);
    keys.insert(key);
  }
  for (const auto& [key, unused] : after) {
    static_cast<void>(unused);
    keys.insert(key);
  }

  std::size_t changed = 0;
  for (const auto& key : keys) {
    const auto lhs = before.find(key);
    const auto rhs = after.find(key);
    if (lhs == before.end() || rhs == after.end() ||
        !std::equal(lhs->second.begin(), lhs->second.end(), rhs->second.begin(), rhs->second.end())) {
      ++changed;
    }
  }
  return changed;
}

std::string format_subrecord_preview(const Subrecord& subrecord, std::size_t max_bytes) {
  if (subrecord.signature == sig_edid) {
    if (subrecord.data.empty()) return "<empty>";
    const auto* begin = reinterpret_cast<const char*>(subrecord.data.data());
    const auto* end = begin + subrecord.data.size();
    const auto* nul = std::find(begin, end, '\0');
    return text::windows1252_to_utf8(std::string(begin, nul));
  }
  if (subrecord.data.empty()) return "<empty>";

  const auto shown = std::min(max_bytes, subrecord.data.size());
  std::ostringstream out;
  out << subrecord.data.size() << " B: ";
  for (std::size_t i = 0; i < shown; ++i) {
    if (i != 0) out << ' ';
    out << std::uppercase << std::hex << std::setw(2) << std::setfill('0')
        << std::to_integer<unsigned int>(subrecord.data[i]);
  }
  if (shown < subrecord.data.size()) out << " ...";
  return out.str();
}

RawSubrecordMatrix build_raw_subrecord_matrix(std::span<const Record* const> records) {
  std::set<SubrecordKey> keys;
  for (const auto* record : records) {
    if (record == nullptr) continue;
    std::map<std::string, std::size_t> ordinals;
    for (const auto& subrecord : record->subrecords) {
      const auto signature = subrecord.signature.to_string();
      keys.emplace(signature, ordinals[signature]++);
    }
  }

  RawSubrecordMatrix matrix;
  matrix.subrecord_counts.reserve(records.size());
  std::size_t first_count = 0;
  bool have_first = false;
  for (const auto* record : records) {
    if (record == nullptr) {
      matrix.subrecord_counts.push_back(std::nullopt);
      matrix.counts_differ = true;
      continue;
    }
    const auto count = record->subrecords.size();
    matrix.subrecord_counts.push_back(count);
    if (!have_first) {
      first_count = count;
      have_first = true;
    } else if (count != first_count) {
      matrix.counts_differ = true;
    }
  }

  matrix.rows.reserve(keys.size());
  for (const auto& [signature, ordinal] : keys) {
    std::vector<const Subrecord*> cells;
    cells.reserve(records.size());
    RawSubrecordMatrixRow row;
    row.signature = signature;
    row.ordinal = ordinal;
    row.values.reserve(records.size());
    for (const auto* record : records) {
      const auto* subrecord = record == nullptr ? nullptr : nth_subrecord(*record, signature, ordinal);
      cells.push_back(subrecord);
      row.values.push_back(subrecord == nullptr ? std::string{} : format_subrecord_preview(*subrecord));
    }
    row.differs = cells_differ(cells);
    row.statuses = compute_statuses(cells);
    matrix.rows.push_back(std::move(row));
  }
  return matrix;
}

}  // namespace fo4

// --- merged from src/plugin/reference_remap_list.cpp ---
namespace fo4 {
namespace {

constexpr std::size_t k_xedit_columns = 7;
constexpr std::int64_t k_max_local_id = 0xFFFFFF;

std::string_view trim(std::string_view value) {
  while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '\r')) {
    value.remove_prefix(1);
  }
  while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r')) {
    value.remove_suffix(1);
  }
  return value;
}

char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same_text(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (fold(left[index]) != fold(right[index])) return false;
  }
  return true;
}

std::vector<std::string> split_fields(std::string_view line) {
  std::vector<std::string> out;
  std::string field;
  bool quoted = false;
  for (std::size_t index = 0; index < line.size(); ++index) {
    const char c = line[index];
    if (quoted) {
      if (c == '"' && index + 1 < line.size() && line[index + 1] == '"') {
        field += '"';
        ++index;
      } else if (c == '"') {
        quoted = false;
      } else {
        field += c;
      }
    } else if (c == '"') {
      quoted = true;
    } else if (c == ',') {
      out.emplace_back(trim(field));
      field.clear();
    } else {
      field += c;
    }
  }
  out.emplace_back(trim(field));
  return out;
}

std::optional<std::int64_t> parse_local_id(std::string_view text) {
  text = trim(text);
  int base = 10;
  if (!text.empty() && text.front() == '$') {
    base = 16;
    text.remove_prefix(1);
  } else if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    base = 16;
    text.remove_prefix(2);
  }
  if (text.empty() || text.size() > 10) return std::nullopt;
  std::int64_t value = 0;
  for (const char c : text) {
    int digit = 0;
    if (c >= '0' && c <= '9') digit = c - '0';
    else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
    else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
    else return std::nullopt;
    value = value * base + digit;
  }
  return value;
}

std::string form_key_text(std::int64_t local_id, std::string_view master) {
  std::array<char, 16> digits{};
  std::snprintf(digits.data(), digits.size(), "%06X", static_cast<unsigned>(local_id));
  return std::string(digits.data()) + ":" + std::string(master);
}

std::string skip(std::size_t line, const std::string& reason) {
  return "Skipping line " + std::to_string(line) + ": " + reason;
}

void parse_xedit_row(std::size_t line, const std::vector<std::string>& fields, ReferenceRemapList& out) {
  if (fields.size() != k_xedit_columns) {
    out.messages.push_back(skip(line, "7 values expected but " + std::to_string(fields.size()) + " found."));
    return;
  }
  if (fields[1].empty()) {
    out.messages.push_back(skip(line, "Old Master is empty."));
    return;
  }
  if (fields[5].empty()) {
    out.messages.push_back(skip(line, "New Master is empty."));
    return;
  }
  const auto old_id = parse_local_id(fields[2]);
  if (!old_id || *old_id < 0 || *old_id > k_max_local_id) {
    out.messages.push_back(skip(line, "Old FormID \"" + fields[2] + "\" is not in the valid range."));
    return;
  }
  const auto new_id = parse_local_id(fields[6]);
  if (!new_id || *new_id < 0 || *new_id > k_max_local_id) {
    out.messages.push_back(skip(line, "New FormID \"" + fields[6] + "\" is not in the valid range."));
    return;
  }
  ReferenceRemapEntry entry;
  entry.line = line;
  entry.from = form_key_text(*old_id, fields[1]);
  entry.to = form_key_text(*new_id, fields[5]);
  if (same_text(entry.from, entry.to)) {
    out.messages.push_back(skip(line, "Old and new Record are identical."));
    return;
  }
  entry.signature = fields[0];
  entry.old_editor_id = fields[3];
  entry.new_editor_id = fields[4];
  out.entries.push_back(std::move(entry));
}

void parse_pair_row(std::size_t line, const std::vector<std::string>& fields, ReferenceRemapList& out) {
  if (fields.size() != 2 || fields[0].empty() || fields[1].empty()) {
    out.messages.push_back(skip(line, "2 values expected (from,to)."));
    return;
  }
  if (same_text(fields[0], fields[1])) {
    out.messages.push_back(skip(line, "Old and new Record are identical."));
    return;
  }
  out.entries.push_back({line, fields[0], fields[1], {}, {}, {}});
}

}  // namespace

ReferenceRemapList parse_reference_remap_list(std::string_view text) {
  ReferenceRemapList out;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::optional<bool> xedit;
  std::size_t line_number = 0;
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto end = text.find('\n', position);
    const auto line = trim(text.substr(position, end == std::string_view::npos ? std::string_view::npos : end - position));
    position = end == std::string_view::npos ? text.size() + 1 : end + 1;
    ++line_number;
    if (line.empty() || line.front() == '#' || line.front() == ';') continue;
    const auto fields = split_fields(line);
    if (!xedit) {
      xedit = fields.size() == k_xedit_columns;
      if (*xedit) continue;
      if (fields.size() == 2 && same_text(fields[0], "from")) continue;
    }
    if (*xedit) parse_xedit_row(line_number, fields, out);
    else parse_pair_row(line_number, fields, out);
  }
  return out;
}

}  // namespace fo4
