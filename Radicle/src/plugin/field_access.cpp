#include "fo4/plugin/field_access.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/navmesh_types.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <system_error>

namespace fo4 {
namespace {

struct Resolved {
  std::optional<schema::ScalarFieldDescriptor> scalar;
  std::optional<schema::FormLinkFieldDescriptor> link;
  std::optional<schema::FormLinkListDescriptor> list;
  std::optional<schema::CountedArrayDescriptor> array;
  std::optional<schema::SubrecordGroupDescriptor> group;
  std::optional<schema::SubrecordGroupDescriptor> parent;
  std::size_t parent_index{0};

  bool any() const { return scalar || link || list || array || group; }
};

std::optional<Signature> path_signature(std::string_view path) {
  if (path.size() < 6 || path[4] != '\\') return std::nullopt;
  return Signature::from_string(path.substr(0, 4));
}

Resolved resolve_scoped(Signature record, std::string_view path, std::size_t open) {
  Resolved row;
  const auto close = path.find(']', open);
  if (close == std::string_view::npos || close == open + 1 || close - open > 10 || close + 2 >= path.size() ||
      path[close + 1] != '\\' || path.find('[', close) != std::string_view::npos) {
    return row;
  }
  std::size_t index = 0;
  for (const char digit : path.substr(open + 1, close - open - 1)) {
    if (digit < '0' || digit > '9') return row;
    index = index * 10 + static_cast<std::size_t>(digit - '0');
  }
  const auto parent = schema::subrecord_group_descriptor(record, path.substr(0, open));
  if (!parent) return row;
  const auto child_path = std::string(path.substr(0, 5)) + std::string(path.substr(close + 2));
  if (const auto child = schema::subrecord_group_descriptor(record, child_path);
      child && child->parent == parent->path) {
    row.group = child;
    row.parent = parent;
    row.parent_index = index;
    return row;
  }
  if (const auto scalar = schema::scalar_field_descriptor(record, child_path)) {
    const auto group = schema::subrecord_group_for_member(record, scalar->scalar.subrecord);
    if (group && group->path == parent->path) {
      row.scalar = scalar;
      row.parent = parent;
      row.parent_index = index;
      return row;
    }
  }
  if (const auto link = schema::formlink_field_descriptor(record, child_path)) {
    const auto group = schema::subrecord_group_for_member(record, link->subrecord);
    if (group && group->path == parent->path) {
      row.link = link;
      row.parent = parent;
      row.parent_index = index;
    }
  }
  return row;
}

Resolved resolve(Signature record, std::string_view path) {
  if (const auto open = path.find('['); open != std::string_view::npos) return resolve_scoped(record, path, open);
  Resolved row;
  row.scalar = schema::scalar_field_descriptor(record, path);
  if (row.scalar) return row;
  row.link = schema::formlink_field_descriptor(record, path);
  if (row.link) return row;
  row.list = schema::formlink_list_descriptor(record, path);
  if (row.list) return row;
  row.array = schema::counted_array_descriptor(record, path);
  if (row.array) return row;
  row.group = schema::subrecord_group_descriptor(record, path);
  return row;
}

bool is_string(const schema::ScalarFieldDescriptor& field) {
  return field.scalar.storage == schema::ScalarStorage::zstring ||
         field.scalar.storage == schema::ScalarStorage::fixed_string;
}

std::int32_t to_storage(schema::ScalarStorage storage) {
  switch (storage) {
    case schema::ScalarStorage::u8: return 0;
    case schema::ScalarStorage::u16: return 1;
    case schema::ScalarStorage::u32: return 2;
    case schema::ScalarStorage::i32: return 3;
    case schema::ScalarStorage::f32: return 4;
    case schema::ScalarStorage::i8: return 5;
    case schema::ScalarStorage::i16: return 6;
    case schema::ScalarStorage::zstring: return 7;
    case schema::ScalarStorage::fixed_string: return 8;
    case schema::ScalarStorage::bytes: return 9;
  }
  return -1;
}

std::int32_t to_presentation(schema::ScalarPresentation presentation) {
  switch (presentation) {
    case schema::ScalarPresentation::identity: return 0;
    case schema::ScalarPresentation::percent_0_100: return 1;
    case schema::ScalarPresentation::enumeration: return 2;
    case schema::ScalarPresentation::flags: return 3;
  }
  return -1;
}

void fill_scalar_ex(FieldSchemaExRow& row, const schema::ScalarFieldDescriptor& field) {
  const auto& scalar = field.scalar;
  row.kind = is_string(field) ? FieldKind::string : FieldKind::scalar;
  row.can_insert = field.can_insert;
  row.repeated = scalar.address.repeated;
  row.subrecord = scalar.subrecord.to_string();
  row.storage = to_storage(scalar.storage);
  row.presentation = to_presentation(scalar.presentation);
  row.embedded = scalar.embedded;
  row.localized = scalar.localized;
  row.offset = scalar.offset;
  row.payload_size = scalar.payload_size;
  row.minimum = scalar.minimum;
  row.maximum = scalar.maximum;
  row.min_form_version = scalar.min_form_version;
  row.max_form_version = scalar.max_form_version;
  row.names.clear();
  row.names.reserve(scalar.names.size());
  for (const auto& name : scalar.names) {
    row.names.push_back({std::string(name.name), name.value});
  }
}

FieldStatus convert(ScalarMutationStatus status) {
  switch (status) {
    case ScalarMutationStatus::record_missing: return FieldStatus::record_missing;
    case ScalarMutationStatus::subrecord_missing: return FieldStatus::occurrence_missing;
    case ScalarMutationStatus::next_alias_id_too_low: return FieldStatus::next_alias_id_too_low;
    default: return FieldStatus::ok;
  }
}

FieldStatus convert(FormLinkFieldMutationStatus status) {
  switch (status) {
    case FormLinkFieldMutationStatus::record_missing: return FieldStatus::record_missing;
    case FormLinkFieldMutationStatus::record_mismatch: return FieldStatus::record_mismatch;
    case FormLinkFieldMutationStatus::subrecord_missing: return FieldStatus::occurrence_missing;
    default: return FieldStatus::ok;
  }
}

FieldStatus convert(schema::FormLinkListMutationStatus status) {
  using Status = schema::FormLinkListMutationStatus;
  switch (status) {
    case Status::record_missing: return FieldStatus::record_missing;
    case Status::record_mismatch: return FieldStatus::record_mismatch;
    case Status::container_index_out_of_range:
    case Status::index_out_of_range: return FieldStatus::index_out_of_range;
    case Status::target_type_mismatch: return FieldStatus::target_type_mismatch;
    case Status::insertion_boundary_unavailable: return FieldStatus::boundary_unavailable;
    default: return FieldStatus::ok;
  }
}

FieldStatus convert(CountedArrayMutationStatus status) {
  switch (status) {
    case CountedArrayMutationStatus::record_missing: return FieldStatus::record_missing;
    case CountedArrayMutationStatus::index_out_of_range: return FieldStatus::index_out_of_range;
    case CountedArrayMutationStatus::subrecord_missing: return FieldStatus::occurrence_missing;
    case CountedArrayMutationStatus::would_empty: return FieldStatus::would_empty;
    default: return FieldStatus::ok;
  }
}

FieldStatus convert(SubrecordGroupMutationStatus status) {
  switch (status) {
    case SubrecordGroupMutationStatus::record_missing: return FieldStatus::record_missing;
    case SubrecordGroupMutationStatus::index_out_of_range: return FieldStatus::index_out_of_range;
    case SubrecordGroupMutationStatus::subrecord_missing: return FieldStatus::occurrence_missing;
    default: return FieldStatus::ok;
  }
}

FieldStatus check_record(const Plugin& plugin, const FormKey& key, Signature signature) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) return FieldStatus::record_missing;
  return record->header.signature == signature ? FieldStatus::ok : FieldStatus::record_mismatch;
}

FieldStatus parent_element(const Record& record, const Resolved& row, std::optional<SubrecordGroupSpan>& within) {
  if (!row.parent) return FieldStatus::ok;
  const auto spans = subrecord_group_spans(record, *row.parent);
  if (row.parent_index >= spans.size()) return FieldStatus::index_out_of_range;
  within = spans[row.parent_index];
  return FieldStatus::ok;
}

FieldStatus parent_element(const Plugin& plugin,
                           const FormKey& key,
                           const Resolved& row,
                           std::optional<SubrecordGroupSpan>& within) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) return FieldStatus::record_missing;
  return parent_element(*record, row, within);
}

const SubrecordGroupSpan* span_ptr(const std::optional<SubrecordGroupSpan>& within) {
  return within ? &*within : nullptr;
}

std::optional<std::size_t> scoped_occurrence(const Record& record,
                                             const SubrecordGroupSpan& span,
                                             Signature subrecord,
                                             std::size_t index) {
  std::size_t before = 0;
  std::size_t local = 0;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature != subrecord) continue;
    if (at < span.first) {
      ++before;
      continue;
    }
    if (at >= span.end) break;
    if (local++ == index) return before + local - 1;
  }
  return std::nullopt;
}

std::size_t scoped_count(const Record& record, const SubrecordGroupSpan& span, Signature subrecord) {
  std::size_t count = 0;
  for (std::size_t at = span.first; at < span.end && at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature == subrecord) ++count;
  }
  return count;
}

std::string link_text(const FormKey& key) { return key.owner().empty() ? std::string{} : key.to_string(); }

std::string link_text(const Plugin& plugin, RawFormId raw) {
  return link_text(resolve_plugin_link(raw, plugin_form_id_context(plugin)));
}

}

std::vector<FieldSchemaRow> record_field_schema_rows(Signature record) {
  std::vector<FieldSchemaRow> rows;
  for (const auto& field : schema::scalar_fields(record)) {
    rows.push_back({std::string(field.path), is_string(field) ? FieldKind::string : FieldKind::scalar,
                    field.can_insert, field.scalar.address.repeated});
  }
  for (const auto& field : schema::formlink_fields(record)) {
    rows.push_back({std::string(field.path), FieldKind::formlink, false, field.address.repeated});
  }
  for (const auto& list : schema::formlink_lists(record)) {
    rows.push_back({std::string(list.path), FieldKind::formlink_list, list.can_insert, true});
  }
  for (const auto& array : schema::counted_arrays(record)) {
    rows.push_back({std::string(array.path), FieldKind::counted_array, true, true});
  }
  for (const auto& group : schema::subrecord_groups(record)) {
    rows.push_back({std::string(group.path), FieldKind::subrecord_group, true, true});
  }
  return rows;
}

std::vector<FieldSchemaExRow> record_field_schema_ex_rows(Signature record) {
  std::vector<FieldSchemaExRow> rows;
  for (const auto& field : schema::scalar_fields(record)) {
    FieldSchemaExRow row;
    row.path = std::string(field.path);
    fill_scalar_ex(row, field);
    rows.push_back(std::move(row));
  }
  for (const auto& field : schema::formlink_fields(record)) {
    rows.push_back({std::string(field.path), FieldKind::formlink, false, field.address.repeated,
                    field.subrecord.to_string(), {}, -1, -1, field.offset != 0, false, field.offset, 0, 0, 0.0, 0.0,
                    field.min_form_version, field.max_form_version, {}});
  }
  for (const auto& list : schema::formlink_lists(record)) {
    rows.push_back({std::string(list.path), FieldKind::formlink_list, list.can_insert, true,
                    list.subrecord.to_string(), {}, -1, -1, false, false, 0, 0, 0, 0.0, 0.0, 0, 0, {}});
  }
  for (const auto& array : schema::counted_arrays(record)) {
    rows.push_back({std::string(array.path), FieldKind::counted_array, true, true, array.subrecord.to_string(),
                    array.count_subrecord == Signature{} ? std::string{} : array.count_subrecord.to_string(),
                    -1, -1, false, false, 0, 0, array.stride, 0.0, 0.0, 0, 0, {}});
  }
  for (const auto& group : schema::subrecord_groups(record)) {
    rows.push_back({std::string(group.path), FieldKind::subrecord_group, true, true, {},
                    group.count_subrecord == Signature{} ? std::string{} : group.count_subrecord.to_string(),
                    -1, -1, false, false, 0, 0, 0, 0.0, 0.0, 0, 0, {}});
  }
  return rows;
}

FieldStatus read_record_field(const Plugin& plugin,
                              const Record& record,
                              std::string_view path,
                              std::size_t index,
                              std::string& out_text,
                              const LocalizedStringLookup* strings,
                              std::size_t plugin_index) {
  out_text.clear();
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.any()) return FieldStatus::unknown_path;
  if (record.header.signature != *signature) return FieldStatus::record_mismatch;
  if (row.array) {
    const auto text = record_counted_array_element_hex(record, *row.array, index);
    if (!text) {
      return record_counted_array_size(plugin, record.form_key, *row.array).value_or(0) == 0
                 ? FieldStatus::occurrence_missing
                 : FieldStatus::index_out_of_range;
    }
    out_text = *text;
    return FieldStatus::ok;
  }
  if (row.group) {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(record, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto text = record_subrecord_group_element_hex(record, *row.group, index, span_ptr(within));
    if (!text) {
      if (subrecord_group_spans(record, *row.group, span_ptr(within)).empty()) return FieldStatus::occurrence_missing;
      return FieldStatus::index_out_of_range;
    }
    out_text = *text;
    return FieldStatus::ok;
  }
  std::size_t occurrence = index;
  if (row.parent && (row.scalar || row.link)) {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(record, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto subrecord = row.scalar ? row.scalar->scalar.subrecord : row.link->subrecord;
    const auto scoped = scoped_occurrence(record, *within, subrecord, index);
    if (!scoped) return FieldStatus::occurrence_missing;
    occurrence = *scoped;
  }
  if (row.scalar) {
    if (record_scalar_is_localized_string(plugin, *row.scalar)) {
      const auto id = record_localized_string_id(plugin, record, *row.scalar, occurrence);
      if (!id) return FieldStatus::occurrence_missing;
      if (*id == 0) return FieldStatus::ok;
      if (strings == nullptr) {
        throw schema::ScalarError(std::string(path) + " is a localized string in a localized plugin");
      }
      const auto text = strings->lookup_field(plugin_index, record.header.signature,
                                              row.scalar->scalar.subrecord, *id);
      if (!text) return FieldStatus::occurrence_missing;
      out_text = text::bytes_to_utf8(*text);
      return FieldStatus::ok;
    }
    const auto text = record_scalar_text(plugin, record, *row.scalar, occurrence);
    if (!text) return FieldStatus::occurrence_missing;
    out_text = *text;
    return FieldStatus::ok;
  }
  if (row.link) {
    const auto raw = record_formlink_field_raw(record, *row.link, occurrence);
    if (!raw) return FieldStatus::occurrence_missing;
    out_text = link_text(plugin, *raw);
    return FieldStatus::ok;
  }
  const auto values = schema::record_formlink_list_values(plugin, record.form_key, *row.list);
  if (!values) return FieldStatus::record_missing;
  if (index >= values->size()) return FieldStatus::index_out_of_range;
  out_text = link_text((*values)[index]);
  return FieldStatus::ok;
}

FieldStatus write_record_field(Plugin& plugin,
                               const FormKey& record_key,
                               std::string_view path,
                               std::size_t index,
                               std::string_view text,
                               localization::LocalizationTables* tables) {
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.any()) return FieldStatus::unknown_path;
  assign_record_form_keys(plugin);
  if (const auto status = check_record(plugin, record_key, *signature); status != FieldStatus::ok) {
    return status;
  }
  if (row.array) return convert(set_record_counted_element_hex(plugin, record_key, *row.array, index, text));
  if (row.group) {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto spans = subrecord_group_spans(plugin, record_key, *row.group, span_ptr(within));
    if (!spans || index != spans->size()) {
      return convert(set_record_subrecord_group_element_hex(plugin, record_key, *row.group, index, text,
                                                            span_ptr(within)));
    }
    const Record snapshot = *find_record(plugin, record_key);
    const auto plugin_range = plugin.original_range;
    const auto restore = [&] {
      *detail::find_mutable_record(plugin, record_key) = snapshot;
      plugin.original_range = plugin_range;
    };
    try {
      auto status = convert(insert_record_subrecord_group(plugin, record_key, *row.group, index, span_ptr(within)));
      if (status == FieldStatus::ok) {
        within.reset();
        status = parent_element(plugin, record_key, row, within);
      }
      if (status == FieldStatus::ok) {
        const auto set = set_record_subrecord_group_element_hex(plugin, record_key, *row.group, index, text,
                                                                span_ptr(within), true, false);
        if (set == SubrecordGroupMutationStatus::updated || set == SubrecordGroupMutationStatus::unchanged) {
          return FieldStatus::ok;
        }
        status = convert(set);
      }
      restore();
      return status;
    } catch (...) {
      restore();
      throw;
    }
  }
  std::size_t occurrence = index;
  if (row.parent && (row.scalar || row.link)) {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto subrecord = row.scalar ? row.scalar->scalar.subrecord : row.link->subrecord;
    auto scoped = scoped_occurrence(*find_record(plugin, record_key), *within, subrecord, index);
    if (!scoped && index == 0 && row.scalar) {
      const auto added = set_record_subrecord_group_member(plugin, record_key, *row.parent,
                                                           row.parent_index, subrecord, true,
                                                           nullptr);
      if (added != SubrecordGroupMutationStatus::updated) return convert(added);
      if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
        return status;
      }
      scoped = scoped_occurrence(*find_record(plugin, record_key), *within, subrecord, index);
    }
    if (!scoped) return FieldStatus::occurrence_missing;
    occurrence = *scoped;
  }
  if (row.scalar) {
    if (!is_string(*row.scalar)) {
      return convert(set_record_scalar(plugin, record_key, *row.scalar, occurrence, text));
    }
    const auto stored = utf8_to_scalar_text(*row.scalar, text);
    if (!stored) throw std::invalid_argument("text is not " + std::string(scalar_text_rule(*row.scalar)));
    if (tables != nullptr && record_scalar_is_localized_string(plugin, *row.scalar)) {
      return convert(set_record_localized_string(plugin, record_key, *row.scalar, occurrence, *stored, *tables));
    }
    return convert(set_record_string(plugin, record_key, *row.scalar, occurrence, *stored));
  }
  const FormKey target = text.empty() ? FormKey{} : FormKey::parse(text);
  if (row.link) return convert(set_record_formlink_field(plugin, record_key, *row.link, occurrence, target));
  if (text.empty() && !row.list->nullable) {
    throw std::invalid_argument("this list does not allow NULL elements");
  }
  return convert(schema::set_record_formlink_list_element(plugin, record_key, *row.list, index, target));
}

FieldStatus record_list_size(const Plugin& plugin,
                             const FormKey& record_key,
                             std::string_view path,
                             std::size_t& out_size) {
  out_size = 0;
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.any()) return FieldStatus::unknown_path;
  if (const auto status = check_record(plugin, record_key, *signature); status != FieldStatus::ok) {
    return status;
  }
  std::optional<std::size_t> size;
  if (row.parent && (row.scalar || row.link)) {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto* record = find_record(plugin, record_key);
    if (record == nullptr) return FieldStatus::record_missing;
    const auto subrecord = row.scalar ? row.scalar->scalar.subrecord : row.link->subrecord;
    size = scoped_count(*record, *within, subrecord);
  } else if (row.scalar) {
    size = record_field_count(plugin, record_key, *row.scalar);
  } else if (row.link) {
    size = record_field_count(plugin, record_key, *row.link);
  } else if (row.list) {
    size = schema::record_formlink_list_size(plugin, record_key, *row.list);
  } else if (row.array) {
    size = record_counted_array_size(plugin, record_key, *row.array);
  } else {
    std::optional<SubrecordGroupSpan> within;
    if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
      return status;
    }
    const auto spans = subrecord_group_spans(plugin, record_key, *row.group, span_ptr(within));
    if (spans) size = spans->size();
  }
  if (!size) return FieldStatus::record_missing;
  out_size = *size;
  return FieldStatus::ok;
}

FieldStatus insert_record_list_element(Plugin& plugin,
                                       const FormKey& record_key,
                                       std::string_view path,
                                       std::size_t index,
                                       const FormKey* target) {
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.any()) return FieldStatus::unknown_path;
  if (row.scalar || row.link) return FieldStatus::wrong_kind;
  assign_record_form_keys(plugin);
  if (const auto status = check_record(plugin, record_key, *signature); status != FieldStatus::ok) {
    return status;
  }
  if (row.list) {
    return convert(target == nullptr
                       ? schema::insert_record_formlink_list_null_element(plugin, record_key, *row.list, index)
                       : schema::insert_record_formlink_list_element(plugin, record_key, *row.list, index, *target));
  }
  if (target != nullptr) throw std::invalid_argument("only FormLink lists take a target");
  if (row.array) return convert(insert_record_counted_element(plugin, record_key, *row.array, index));
  std::optional<SubrecordGroupSpan> within;
  if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
    return status;
  }
  return convert(insert_record_subrecord_group(plugin, record_key, *row.group, index, span_ptr(within)));
}

FieldStatus remove_record_list_element(Plugin& plugin,
                                       const FormKey& record_key,
                                       std::string_view path,
                                       std::size_t index) {
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.any()) return FieldStatus::unknown_path;
  if (row.scalar || row.link) return FieldStatus::wrong_kind;
  assign_record_form_keys(plugin);
  if (const auto status = check_record(plugin, record_key, *signature); status != FieldStatus::ok) {
    return status;
  }
  if (row.list) return convert(schema::remove_record_formlink_list_element(plugin, record_key, *row.list, index));
  if (row.array) return convert(remove_record_counted_element(plugin, record_key, *row.array, index));
  std::optional<SubrecordGroupSpan> within;
  if (const auto status = parent_element(plugin, record_key, row, within); status != FieldStatus::ok) {
    return status;
  }
  return convert(remove_record_subrecord_group(plugin, record_key, *row.group, index, span_ptr(within)));
}

FieldStatus resolve_group_path(const Plugin& plugin,
                               const FormKey& record_key,
                               std::string_view path,
                               ScopedGroupPath& out) {
  const auto signature = path_signature(path);
  if (!signature) return FieldStatus::unknown_path;
  const auto row = resolve(*signature, path);
  if (!row.group) return FieldStatus::unknown_path;
  out.group = *row.group;
  out.within.reset();
  return parent_element(plugin, record_key, row, out.within);
}

}

namespace fo4 {
namespace {

std::string indexed_path(std::string_view path, const schema::FieldAddress& address, std::size_t index) {
  if (!address.repeated && address.stride == 0) return std::string(path);
  return std::string(path) + "[" + std::to_string(index) + "]";
}

}

std::optional<SemanticFieldAddress> semantic_field_address(std::string_view path) {
  if (schema::scalar_field_descriptor(path) || schema::formlink_field_descriptor(path)) {
    return SemanticFieldAddress{path, 0};
  }
  if (path.empty() || path.back() != ']') return std::nullopt;
  const auto open = path.rfind('[');
  if (open == std::string_view::npos) return std::nullopt;
  const auto base = path.substr(0, open);
  const auto scalar = schema::scalar_field_descriptor(base);
  const auto link = schema::formlink_field_descriptor(base);
  if (!scalar && !link) return std::nullopt;
  const auto& address = scalar ? scalar->scalar.address : link->address;
  if (!address.repeated && address.stride == 0) return std::nullopt;
  const auto digits = path.substr(open + 1, path.size() - open - 2);
  std::size_t index = 0;
  const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), index);
  if (error != std::errc{} || end != digits.data() + digits.size()) return std::nullopt;
  return SemanticFieldAddress{base, index};
}

std::expected<std::vector<SemanticFieldCell>, SemanticFieldError> semantic_field_cells(
    const Plugin& plugin, const Record& record) {
  std::vector<SemanticFieldCell> cells;
  const auto creatable = [&](Signature subrecord) {
    return schema::optional_authoring_member(record.header.signature, subrecord) &&
           std::none_of(record.subrecords.begin(), record.subrecords.end(),
                        [&](const auto& present) { return present.signature == subrecord; });
  };
  if (record.header.signature != Signature::from_string("EYES")) {
    const auto name = record_full_name(plugin, record);
    const auto path = record.header.signature.to_string() + "\\Full";
    if (name.state == RecordNameState::absent) {
      cells.push_back(SemanticFieldCell{path, {}, true, false});
    } else if (name.state == RecordNameState::opaque) {
      cells.push_back(SemanticFieldCell{path, "<opaque>", false, false, false});
    } else if (name.state == RecordNameState::present) {
      if (name.value.text.has_value()) {
        cells.push_back(SemanticFieldCell{path, text::bytes_to_utf8(*name.value.text), true, false});
      } else {
        cells.push_back(SemanticFieldCell{path, "<opaque/localized>", false, false, false});
      }
    }
  }
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    try {
      static_cast<void>(record_field_count(plugin, record.form_key, field));
    } catch (const schema::ScalarError& error) {
      return std::unexpected(SemanticFieldError{"ScalarReadFailed", error.what()});
    }
    const auto& scalar = field.scalar;
    if (scalar.payload_size != 0 &&
        std::any_of(record.subrecords.begin(), record.subrecords.end(), [&](const auto& subrecord) {
          return subrecord.signature == scalar.subrecord && subrecord.data.size() != scalar.payload_size;
        })) {
      cells.push_back(SemanticFieldCell{std::string(field.path), "<opaque>", false, false, false});
      continue;
    }
    const auto resolved =
        schema::resolve_field_slots(record, schema::scalar_field_shape(scalar), scalar.address);
    if (resolved.misaligned) {
      return std::unexpected(SemanticFieldError{
          "ScalarReadFailed",
          record.form_key.to_string() + ": invalid " + std::string(field.path) + " storage"});
    }
    const auto count = scalar.address.repeated || scalar.address.stride != 0
                           ? resolved.slots.size()
                           : std::max(std::size_t{1}, resolved.slots.size());
    if (scalar.address.repeated || scalar.address.stride != 0) {
      cells.push_back(SemanticFieldCell{std::string(field.path) + "\\Count", std::to_string(count), true, false, false});
    }
    for (std::size_t index = 0; index < count; ++index) {
      SemanticFieldCell cell{indexed_path(field.path, scalar.address, index), {}, false, false};
      const bool localized =
          scalar.storage == schema::ScalarStorage::zstring && plugin.header.tes4_flags.is_localized() &&
          (schema::is_localized_field(field.record, scalar.subrecord) ||
           (scalar.localized && index < resolved.slots.size() && resolved.slots[index].valid));
      if (localized) {
        cell.value = "<opaque/localized>";
      } else if (index < resolved.slots.size() && resolved.slots[index].valid) {
        const auto& slot = resolved.slots[index];
        try {
          cell.value = schema::decode_scalar(
              schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, scalar), scalar);
          if (scalar.storage == schema::ScalarStorage::zstring ||
              scalar.storage == schema::ScalarStorage::fixed_string) {
            cell.value = scalar_text_to_utf8(field, cell.value);
          }
          cell.available = true;
        } catch (const schema::ScalarError&) {
          cell.value = "<opaque>";
        }
      }
      if (!cell.available) cell.writable = cell.value.empty() && creatable(scalar.subrecord);
      cells.push_back(std::move(cell));
    }
  }
  for (const auto& field : schema::formlink_fields(record.header.signature)) {
    try {
      static_cast<void>(record_field_count(plugin, record.form_key, field));
    } catch (const schema::FormLinkFieldError&) {
      cells.push_back(SemanticFieldCell{std::string(field.path), "<opaque>", false, true, false});
      continue;
    }
    const schema::FieldShape shape{.subrecord = field.subrecord,
                                   .offset = field.offset,
                                   .width = sizeof(std::uint32_t),
                                   .min_form_version = field.min_form_version,
                                   .max_form_version = field.max_form_version};
    const auto resolved = schema::resolve_field_slots(record, shape, field.address);
    if (resolved.misaligned) {
      return std::unexpected(SemanticFieldError{
          "FormLinkReadFailed",
          record.form_key.to_string() + ": invalid " + std::string(field.path) + " storage"});
    }
    const auto short_entry = [&](const auto& slot) {
      return slot.misfit && field.payload_sizes[1] != 0 &&
             record.subrecords[slot.subrecord].data.size() == field.payload_sizes[1];
    };
    if (std::any_of(resolved.slots.begin(), resolved.slots.end(),
                    [&](const auto& slot) { return slot.misfit && !short_entry(slot); })) {
      return std::unexpected(SemanticFieldError{
          "FormLinkReadFailed",
          record.form_key.to_string() + ": " + std::string(field.path) + " does not fit in the subrecord payload"});
    }
    const auto count = field.address.repeated || field.address.stride != 0
                           ? resolved.slots.size()
                           : std::max(std::size_t{1}, resolved.slots.size());
    if (field.address.repeated || field.address.stride != 0) {
      cells.push_back(SemanticFieldCell{std::string(field.path) + "\\Count", std::to_string(count), true, false, false});
    }
    for (std::size_t index = 0; index < count; ++index) {
      SemanticFieldCell cell{indexed_path(field.path, field.address, index), {}, false, true};
      if (index < resolved.slots.size() && (resolved.slots[index].valid || short_entry(resolved.slots[index]))) {
        const auto& slot = resolved.slots[index];
        std::uint32_t raw = 0;
        if (slot.valid) {
          std::memcpy(&raw, record.subrecords[slot.subrecord].data.data() + slot.offset, sizeof(raw));
        }
        try {
          cell.value =
              resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(plugin)).to_string();
          cell.available = true;
        } catch (const FormIdError&) {
          cell.value = "<opaque>";
        }
      }
      if (!cell.available) cell.writable = cell.value.empty() && creatable(field.subrecord);
      cells.push_back(std::move(cell));
    }
  }
  for (const auto& descriptor : schema::generated_formlink_lists()) {
    if (descriptor.record != record.header.signature) continue;
    try {
      const auto values = schema::record_formlink_list_values(plugin, record.form_key, descriptor);
      if (!values) continue;
      cells.push_back(SemanticFieldCell{std::string(descriptor.path) + "\\Count", std::to_string(values->size()), true, false, false});
      for (std::size_t index = 0; index < values->size(); ++index) {
        cells.push_back(SemanticFieldCell{std::string(descriptor.path) + "[" + std::to_string(index) + "]",
                                          (*values)[index].to_string(), true, true});
      }
    } catch (const schema::FormLinkListError& error) {
      if (descriptor.segment_count == 0) {
        return std::unexpected(SemanticFieldError{"FormLinkReadFailed", error.what()});
      }
      cells.push_back(SemanticFieldCell{std::string(descriptor.path), "<opaque>", false, true, false});
    } catch (const std::exception& error) {
      return std::unexpected(SemanticFieldError{"FormLinkReadFailed", error.what()});
    }
  }
  if (record.header.signature == Signature::from_string("STAT")) {
    const auto nvnm_it = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) {
      return sub.signature == Signature::from_string("NVNM");
    });
    if (nvnm_it != record.subrecords.end()) {
      std::string error;
      const auto parsed = parse_raw_nvnm(nvnm_it->data, &error);
      if (!parsed) {
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Error", error, false, false, false});
      } else {
        const auto format_vec3 = [](const std::array<float, 3>& v) {
          std::ostringstream oss;
          oss << std::setprecision(6) << "(" << v[0] << ", " << v[1] << ", " << v[2] << ")";
          return oss.str();
        };
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Version", std::to_string(parsed->version), true, false, false});
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Vertices\\Count", std::to_string(parsed->vertices.size()), true,
                                          false, false});
        for (std::size_t i = 0; i < parsed->vertices.size(); ++i) {
          cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Vertices[" + std::to_string(i) + "]",
                                            format_vec3(parsed->vertices[i]), true, false, false});
        }
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Triangles\\Count", std::to_string(parsed->triangles.size()),
                                          true, false, false});
        for (std::size_t i = 0; i < parsed->triangles.size(); ++i) {
          const auto& t = parsed->triangles[i];
          std::ostringstream oss;
          oss << "v=(" << t.vertices[0] << "," << t.vertices[1] << "," << t.vertices[2] << ")"
              << " edges=(" << t.edges[0] << "," << t.edges[1] << "," << t.edges[2] << ")"
              << " height=" << std::setprecision(6) << t.clearance
              << " traversal=0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
              << static_cast<unsigned>(t.traversal)
              << " flags=0x" << std::setw(8) << t.flags;
          cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Triangles[" + std::to_string(i) + "]", oss.str(), true, false,
                                            false});
        }
        std::size_t grid_refs = 0;
        for (const auto& cell : parsed->grid.cells) grid_refs += cell.size();
        std::ostringstream bounds;
        bounds << "min=" << format_vec3(parsed->grid.min) << " max=" << format_vec3(parsed->grid.max)
               << " dist=(" << std::setprecision(6) << parsed->grid.max_x_distance << ", "
               << parsed->grid.max_y_distance << ")";
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Grid\\Divisor", std::to_string(parsed->grid.divisor), true,
                                          false, false});
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Grid\\Cells", std::to_string(parsed->grid.cells.size()), true,
                                          false, false});
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Grid\\TriangleRefs", std::to_string(grid_refs), true, false,
                                          false});
        cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Grid\\Bounds", bounds.str(), true, false, false});
      }
    }
  }
  if (const auto constraint = schema::record_authoring_constraint(record.header.signature)) {
    for (const auto& rule : schema::authoring_subrecords(*constraint)) {
      const auto count = static_cast<std::size_t>(std::count_if(
          record.subrecords.begin(), record.subrecords.end(),
          [&](const auto& subrecord) { return subrecord.signature == rule.signature; }));
      const auto path = "Authoring\\" + rule.signature.to_string();
      cells.push_back(SemanticFieldCell{path, std::to_string(count), true, false, false});
      for (std::size_t index = 0; index < count; ++index) {
        cells.push_back(SemanticFieldCell{path + "[" + std::to_string(index) + "]", "present", true, false, false});
      }
    }
  }
  return cells;
}

}
