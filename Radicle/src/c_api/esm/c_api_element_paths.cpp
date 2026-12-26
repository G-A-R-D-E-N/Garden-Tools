#include "c_api_element_internal.hpp"

#include <algorithm>
#include <charconv>
#include <exception>
#include <utility>

namespace radicle_c_element {
namespace {

std::optional<std::size_t> parse_index(std::string_view text) {
  std::size_t value = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, error] = std::from_chars(text.data(), end, value, 10);
  if (text.empty() || error != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

std::string normalise_path(fo4::Signature signature, std::string_view input) {
  std::string path;
  for (char ch : input) {
    if (ch == '.' || ch == '/') ch = '\\';
    if (ch == '\\' && (path.empty() || path.back() == '\\')) continue;
    path.push_back(ch);
  }
  const auto prefix = signature.to_string() + "\\";
  if (!path.starts_with(prefix) && !path.starts_with("Subrecords\\")) path = prefix + path;
  return path;
}

void strip_count(std::string& path) {
  if (path.ends_with("\\Count")) path.resize(path.size() - 6);
}

bool split_index(std::string& path, std::optional<std::size_t>& index) {
  const auto open = path.rfind('[');
  if (open == std::string::npos) return false;
  index = parse_index(std::string_view(path).substr(open + 1, path.size() - open - 2));
  if (!index) return false;
  path.resize(open);
  return true;
}

LinkList simple_list(const fo4::schema::FormLinkListDescriptor& descriptor, std::optional<std::size_t> index) {
  return LinkList{.simple = descriptor, .index = index, .base = std::string(descriptor.path)};
}

LinkList nested_list(const fo4::schema::NestedFormLinkListDescriptor& descriptor, std::size_t container,
                     std::optional<std::size_t> index) {
  return LinkList{.nested = true,
                  .inner = descriptor,
                  .container = container,
                  .index = index,
                  .base = std::string(descriptor.container_path) + "[" + std::to_string(container) + "]\\" +
                          std::string(descriptor.member)};
}

std::optional<LinkList> nested_at_ordinal(const fo4::Record& record,
                                          const fo4::schema::NestedFormLinkListDescriptor& descriptor,
                                          std::size_t ordinal) {
  std::size_t container = 0;
  std::size_t local = 0;
  std::size_t seen = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == descriptor.terminator) {
      ++container;
      local = 0;
      continue;
    }
    if (subrecord.signature != descriptor.subrecord) continue;
    if (seen == ordinal) return nested_list(descriptor, container, local);
    ++seen;
    ++local;
  }
  return std::nullopt;
}

std::optional<LinkList> resolve_raw(const fo4::Record& record, const RawPath& raw, std::string& error) {
  std::optional<LinkList> match;
  for (const auto& descriptor : fo4::schema::generated_formlink_lists()) {
    if (descriptor.record != record.header.signature || descriptor.subrecord != raw.signature) continue;
    if (match) {
      error = "Raw subrecord path is ambiguous across multiple schema lists";
      return std::nullopt;
    }
    match = simple_list(descriptor, raw.ordinal);
  }
  for (const auto& descriptor : fo4::schema::generated_nested_formlink_lists()) {
    if (descriptor.record != record.header.signature || descriptor.subrecord != raw.signature) continue;
    if (match) {
      error = "Raw subrecord path is ambiguous across simple and nested schema lists";
      return std::nullopt;
    }
    match = nested_at_ordinal(record, descriptor, raw.ordinal);
    if (!match) {
      error = "Raw nested-list element index is out of range";
      return std::nullopt;
    }
  }
  if (!match) error = "Subrecord is not registered as a native generic list";
  return match;
}

}  // namespace

void refuse(std::string type, std::string message) { throw Refusal{std::move(type), std::move(message)}; }

std::optional<AuthoringPath> parse_authoring_path(std::string_view path) {
  constexpr std::string_view prefix = "Authoring\\";
  if (!path.starts_with(prefix)) return std::nullopt;
  path.remove_prefix(prefix.size());
  if (path.size() < 4) return std::nullopt;
  std::optional<std::size_t> occurrence;
  if (path.size() > 4) {
    if (path[4] != '[' || path.back() != ']') return std::nullopt;
    occurrence = parse_index(path.substr(5, path.size() - 6));
    if (!occurrence) return std::nullopt;
  }
  try {
    return AuthoringPath{fo4::Signature::from_string(path.substr(0, 4)), occurrence};
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::optional<AuthoringPath> authoring_path(const fo4::Record& record, std::string_view path) {
  const auto parsed = parse_authoring_path(path);
  if (!parsed) return std::nullopt;
  const auto constraint = fo4::schema::record_authoring_constraint(record.header.signature);
  if (!constraint) return std::nullopt;
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  if (std::none_of(rules.begin(), rules.end(),
                   [&](const auto& rule) { return rule.signature == parsed->signature; })) {
    return std::nullopt;
  }
  return parsed;
}

fo4::FormKey record_key(const char* text) {
  if (text == nullptr || *text == '\0') refuse("RecordMissing", "Record FormKey is empty");
  try {
    return fo4::FormKey::parse(text);
  } catch (const std::exception& error) {
    refuse("InvalidFormKey", error.what());
  }
}

std::optional<TemplateTarget> template_target(const fo4::Record& record, std::string_view input) {
  const auto signature = record.header.signature;
  if (signature != fo4::sig_armo && signature != fo4::sig_furn && signature != fo4::sig_npc_ &&
      signature != fo4::sig_weap) {
    return std::nullopt;
  }
  auto path = normalise_path(signature, input);
  const auto prefix = signature.to_string() + "\\";
  if (!path.starts_with(prefix)) return std::nullopt;
  path.erase(0, prefix.size());
  strip_count(path);
  TemplateTarget target;
  if (path.ends_with(']') && !split_index(path, target.index)) return std::nullopt;
  if (path != "ObjectTemplates" && path != "Authoring\\OBTE" && path != "Authoring\\OBTS") return std::nullopt;
  return target;
}

std::string template_group(const fo4::Record& record) {
  return record.header.signature.to_string() + "\\ObjectTemplateCombinations";
}

std::optional<RawPath> raw_path(std::string_view path) {
  constexpr std::string_view prefix = "Subrecords\\";
  if (!path.starts_with(prefix) || path.back() != ']') return std::nullopt;
  const auto open = path.rfind('[');
  if (open == std::string_view::npos || open <= prefix.size()) return std::nullopt;
  const auto signature = path.substr(prefix.size(), open - prefix.size());
  const auto ordinal = parse_index(path.substr(open + 1, path.size() - open - 2));
  if (signature.size() != 4 || !ordinal) return std::nullopt;
  try {
    return RawPath{fo4::Signature::from_string(signature), *ordinal};
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::optional<LinkList> resolve_link_list(const fo4::Record& record, std::string_view input, std::string& error) {
  const auto signature = record.header.signature;
  auto path = normalise_path(signature, input);
  strip_count(path);
  if (const auto raw = raw_path(path)) return resolve_raw(record, *raw, error);
  if (const auto found = fo4::schema::indexed_formlink_list_path(path)) {
    if (found->descriptor.record == signature) return simple_list(found->descriptor, found->index);
    error = "List path does not apply to this record type";
    return std::nullopt;
  }
  if (const auto found = fo4::schema::formlink_list_descriptor(signature, path)) {
    return simple_list(*found, std::nullopt);
  }
  if (const auto found = fo4::schema::indexed_nested_formlink_list_path(path)) {
    if (found->descriptor.record == signature) {
      return nested_list(found->descriptor, found->container_index, found->index);
    }
    error = "Nested list path does not apply to this record type";
    return std::nullopt;
  }
  if (const auto found = fo4::schema::scoped_nested_formlink_list_path(path)) {
    if (found->descriptor.record == signature) {
      return nested_list(found->descriptor, found->container_index, std::nullopt);
    }
    error = "Nested list path does not apply to this record type";
    return std::nullopt;
  }
  error = "Path is not a schema-registered native list";
  return std::nullopt;
}

std::optional<std::size_t> link_count(const fo4::Plugin& plugin, const fo4::FormKey& key, const LinkList& list) {
  if (list.nested) {
    return fo4::schema::record_nested_formlink_list_size(plugin, key, list.inner, list.container);
  }
  return fo4::schema::record_formlink_list_size(plugin, key, list.simple);
}

// Invariant: a generic list is a counted_array or subrecord_group schema row; a trailing [n] is the element index and an inner Parent[i]\Child scope stays in the path.
std::optional<GenericList> resolve_generic_list(const fo4::Plugin& plugin, const fo4::FormKey& key,
                                                const fo4::Record& record, std::string_view input,
                                                std::string& error) {
  auto path = normalise_path(record.header.signature, input);
  if (path.starts_with("Subrecords\\")) return std::nullopt;
  strip_count(path);
  GenericList list;
  if (path.ends_with(']') && !split_index(path, list.index)) return std::nullopt;
  if (path.find('[') == std::string::npos) {
    const auto rows = fo4::record_field_schema_rows(record.header.signature);
    const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& item) { return item.path == path; });
    if (row == rows.end()) return std::nullopt;
    if (row->kind != fo4::FieldKind::counted_array && row->kind != fo4::FieldKind::subrecord_group) {
      return std::nullopt;
    }
    list.group = row->kind == fo4::FieldKind::subrecord_group;
  } else {
    fo4::ScopedGroupPath scoped;
    const auto status = fo4::resolve_group_path(plugin, key, path, scoped);
    if (status == fo4::FieldStatus::index_out_of_range) error = "List parent element index is out of range";
    if (status != fo4::FieldStatus::ok) return std::nullopt;
    list.group = true;
  }
  if (fo4::record_list_size(plugin, key, path, list.count) != fo4::FieldStatus::ok) {
    error = "List container is not present in this record";
    return std::nullopt;
  }
  list.path = std::move(path);
  return list;
}

void require_added(fo4::SubrecordAddStatus status) {
  switch (status) {
    case fo4::SubrecordAddStatus::added:
    case fo4::SubrecordAddStatus::already_present: return;
    case fo4::SubrecordAddStatus::record_missing: refuse("RecordNotFound", "Record is not present");
    case fo4::SubrecordAddStatus::not_authorable:
      refuse("ElementNotAuthorable", "Subrecord is coupled or has no independent authoring rule");
    case fo4::SubrecordAddStatus::unknown_order:
      refuse("ElementUnknownOrder", "A valid insertion order cannot be established");
    case fo4::SubrecordAddStatus::no_default:
      refuse("ElementNoDefault", "No usable default is proven for this subrecord");
  }
  refuse("ElementAddFailed", "Unknown authoring status");
}

void require_removed(fo4::SubrecordRemoveStatus status) {
  switch (status) {
    case fo4::SubrecordRemoveStatus::removed: return;
    case fo4::SubrecordRemoveStatus::record_missing: refuse("RecordNotFound", "Record is not present");
    case fo4::SubrecordRemoveStatus::absent:
      refuse("ElementIndexOutOfRange", "Subrecord occurrence is not present");
    case fo4::SubrecordRemoveStatus::below_minimum:
      refuse("ElementBelowMinimum", "Removal would violate the required subrecord count");
    case fo4::SubrecordRemoveStatus::not_authorable:
      refuse("ElementNotAuthorable", "Subrecord is coupled or has no independent authoring rule");
    case fo4::SubrecordRemoveStatus::unknown_order:
      refuse("ElementUnknownOrder",
             "Removal cannot be proven safe: the record has subrecords the authoring order does not describe");
  }
  refuse("ElementRemoveFailed", "Unknown authoring status");
}

void require_template(fo4::FieldStatus status) {
  switch (status) {
    case fo4::FieldStatus::ok: return;
    case fo4::FieldStatus::record_missing: refuse("RecordNotFound", "Record is not present");
    case fo4::FieldStatus::record_mismatch:
    case fo4::FieldStatus::unknown_path:
    case fo4::FieldStatus::wrong_kind:
      refuse("ElementNotAuthorable", "Record type carries no object templates");
    case fo4::FieldStatus::index_out_of_range:
      refuse("ElementIndexOutOfRange", "Object template combination is not present");
    default: refuse("ElementMutationFailed", "Unknown object template status");
  }
}

void refuse_template_block(const fo4::schema::SubrecordGroupError& error) {
  using Kind = fo4::schema::SubrecordGroupBlockError::Kind;
  if (const auto* block = dynamic_cast<const fo4::schema::SubrecordGroupBlockError*>(&error)) {
    if (block->kind() == Kind::no_insertion_point) {
      refuse("ElementUnknownOrder", "A valid insertion order cannot be established");
    }
    if (block->kind() == Kind::referenced) {
      refuse("ElementTemplateReferenced",
             "Another combination names this one or a later one as its parent; repoint its parent first");
    }
  }
  refuse("ElementTemplateBlockMalformed", "The object template block is malformed and was left untouched");
}

void require_link(fo4::schema::FormLinkListMutationStatus status, const std::string& path) {
  using Status = fo4::schema::FormLinkListMutationStatus;
  switch (status) {
    case Status::updated:
    case Status::unchanged: return;
    case Status::record_missing: refuse("RecordNotFound", "Record is not present while editing " + path);
    case Status::record_mismatch:
      refuse("ElementRecordMismatch", "List path does not match the record type: " + path);
    case Status::container_index_out_of_range:
      refuse("ElementContainerIndexOutOfRange", "Nested list container is out of range: " + path);
    case Status::index_out_of_range:
      refuse("ElementIndexOutOfRange", "List element index is out of range: " + path);
    case Status::target_type_mismatch:
      refuse("ElementTargetTypeMismatch", "List element target type is invalid: " + path);
    case Status::insertion_boundary_unavailable:
      refuse("ElementInsertionBoundaryUnavailable", "A safe binary insertion boundary is not available for: " + path);
  }
  refuse("ElementMutationFailed", "Unknown list mutation status");
}

void require_field(fo4::FieldStatus status, const std::string& path) {
  switch (status) {
    case fo4::FieldStatus::ok: return;
    case fo4::FieldStatus::record_missing:
      refuse("RecordNotFound", "Record is not present while editing " + path);
    case fo4::FieldStatus::record_mismatch:
      refuse("ElementRecordMismatch", "List path does not match the record type: " + path);
    case fo4::FieldStatus::unknown_path:
    case fo4::FieldStatus::wrong_kind:
      refuse("ElementPathUnsupported", "Path is not a schema-registered native list: " + path);
    case fo4::FieldStatus::occurrence_missing:
      refuse("ElementContainerMissing", "List container is not present: " + path);
    case fo4::FieldStatus::index_out_of_range:
      refuse("ElementIndexOutOfRange", "List element index is out of range: " + path);
    case fo4::FieldStatus::target_type_mismatch:
      refuse("ElementTargetTypeMismatch", "List element target type is invalid: " + path);
    case fo4::FieldStatus::boundary_unavailable:
      refuse("ElementInsertionBoundaryUnavailable", "A safe binary insertion boundary is not available for: " + path);
    case fo4::FieldStatus::would_empty:
      refuse("ElementBelowMinimum", "Removal would leave the list empty: " + path);
    case fo4::FieldStatus::next_alias_id_too_low: break;
  }
  refuse("ElementMutationFailed", "List mutation was refused: " + path);
}

void require_struct(fo4::StructEditStatus status, const std::string& path) {
  switch (status) {
    case fo4::StructEditStatus::updated:
    case fo4::StructEditStatus::unchanged: return;
    case fo4::StructEditStatus::record_missing:
      refuse("RecordNotFound", "Record is not present while editing " + path);
    case fo4::StructEditStatus::subrecord_missing:
      refuse("ElementContainerMissing", "Subrecord is not present: " + path);
    case fo4::StructEditStatus::unsupported: break;
  }
  refuse("ElementPathUnsupported", "This subrecord is not a resettable struct or a switchable union: " + path);
}

}  // namespace radicle_c_element
