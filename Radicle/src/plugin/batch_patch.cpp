#include "fo4/plugin/batch_patch.hpp"
#include "field_writer_internal.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/plugin_core/visit.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fo4 {
namespace {

std::string ascii_lower(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

bool is_null_link(std::string_view value) { return value.empty() || ascii_lower(value) == "null"; }

bool bespoke_field(std::string_view field) {
  for (const std::string_view prefix : {"ARMO\\", "ARMA\\", "EYES\\", "LVSP\\"}) {
    if (field.starts_with(prefix)) return true;
  }
  return field == "EDID" || field == "EditorID" || field == "Subrecords\\EDID[0]";
}

bool contains_ignore_case(std::string_view haystack, std::string_view needle) {
  return ascii_lower(haystack).find(ascii_lower(needle)) != std::string::npos;
}

std::optional<std::string> scalar_status_error(ScalarMutationStatus status, const BatchOperation& op) {
  switch (status) {
    case ScalarMutationStatus::record_missing:
      return "record is missing from the patch";
    case ScalarMutationStatus::subrecord_missing:
      return op.field + " has no " + op.scalar->scalar.subrecord.to_string() +
             " subrecord; Radicle will not guess a missing subrecord insertion position";
    case ScalarMutationStatus::next_alias_id_too_low:
      return "QUST Next Alias ID must stay above every existing alias ID";
    case ScalarMutationStatus::updated:
    case ScalarMutationStatus::unchanged:
      break;
  }
  return std::nullopt;
}

std::optional<std::string> link_status_error(FormLinkFieldMutationStatus status, const BatchOperation& op) {
  switch (status) {
    case FormLinkFieldMutationStatus::record_missing:
      return "record is missing from the patch";
    case FormLinkFieldMutationStatus::record_mismatch:
      return op.field + " does not apply to this record";
    case FormLinkFieldMutationStatus::subrecord_missing:
      return op.field + " has no " + op.link->subrecord.to_string() +
             " subrecord; Radicle will not guess a missing subrecord insertion position";
    case FormLinkFieldMutationStatus::updated:
    case FormLinkFieldMutationStatus::unchanged:
      break;
  }
  return std::nullopt;
}

std::string list_status_error(schema::FormLinkListMutationStatus status, const BatchOperation& op) {
  switch (status) {
    case schema::FormLinkListMutationStatus::record_missing:
      return "record is missing from the patch";
    case schema::FormLinkListMutationStatus::record_mismatch:
      return "record type does not match " + op.field;
    case schema::FormLinkListMutationStatus::target_type_mismatch:
      return "target type is not valid for " + op.field;
    case schema::FormLinkListMutationStatus::insertion_boundary_unavailable:
      return "cannot determine a safe insertion boundary for " + op.field;
    case schema::FormLinkListMutationStatus::container_index_out_of_range:
    case schema::FormLinkListMutationStatus::index_out_of_range:
      return "append index is outside " + op.field;
    case schema::FormLinkListMutationStatus::unchanged:
    case schema::FormLinkListMutationStatus::updated:
      break;
  }
  return {};
}

std::unexpected<BatchError> refuse(std::string code, std::string message) {
  return std::unexpected(BatchError{std::move(code), std::move(message)});
}

std::expected<BatchOperation, BatchError> prepare_operation(const BatchOperationSpec& spec,
                                                            Signature signature,
                                                            const std::string& type_text,
                                                            const BatchPatchHost& host) {
  BatchOperation op;
  op.op = spec.op;
  op.field = spec.field;
  op.value = spec.value;
  if (op.op != "set" && op.op != "add" && op.op != "remove") {
    return refuse("InvalidOperations", "op must be set, add or remove: " + op.op);
  }
  if (op.field.empty()) return refuse("InvalidOperations", "every operation needs a field");
  if (bespoke_field(op.field)) {
    return refuse("BatchFieldRefused",
                  op.field + " has a bespoke write path (ARMO/ARMA, EYES, LVSP, EDID); use set_field per record");
  }

  if (op.op == "set") {
    const auto address = semantic_field_address(op.field);
    const auto path = address ? address->path : std::string_view{op.field};
    if (const auto link = schema::formlink_field_descriptor(path)) {
      if (link->record != signature) {
        return refuse("BatchFieldRecordMismatch",
                      op.field + " applies to " + link->record.to_string() + " records, not " + type_text);
      }
      op.kind = BatchOpKind::set_link;
      op.link = link;
      op.index = address ? address->index : 0;
      if (is_null_link(op.value)) {
        if (!link->nullable) return refuse("FormLinkNullNotAllowed", op.field + " does not allow NULL");
      } else {
        const auto resolved = host.resolve_value(op.value);
        if (!resolved) {
          return refuse("ListValueUnresolved",
                        "'" + op.value + "' is not a FormKey and no loaded record has that EditorID.");
        }
        op.target = *resolved;
        const auto winner = host.winner_signature(op.target);
        if (!winner) return refuse("FormLinkTargetUnresolved", "FormLink target is not loaded: " + op.value);
        if (!schema::formlink_field_target_allowed(*link, *winner)) {
          return refuse("FormLinkTargetTypeMismatch",
                        op.value + " is a " + winner->to_string() + ", not an allowed target for " + op.field);
        }
      }
    } else if (const auto scalar = schema::scalar_field_descriptor(path)) {
      if (scalar->record != signature) {
        return refuse("BatchFieldRecordMismatch",
                      op.field + " applies to " + scalar->record.to_string() + " records, not " + type_text);
      }
      op.scalar = scalar;
      op.index = address ? address->index : 0;
      const auto storage = scalar->scalar.storage;
      if (storage == schema::ScalarStorage::zstring || storage == schema::ScalarStorage::fixed_string) {
        const auto stored = utf8_to_scalar_text(*scalar, op.value);
        if (!stored) {
          return refuse("ScalarFieldWriteFailed", "Text must be " + std::string(scalar_text_rule(*scalar)));
        }
        op.kind = BatchOpKind::set_string;
        op.stored = *stored;
      } else {
        op.kind = BatchOpKind::set_scalar;
      }
    } else {
      return refuse("BatchFieldUnsupported",
                    op.field + " is not a schema scalar or FormLink field; use add/remove for FormLink lists");
    }
    return op;
  }

  auto list = schema::formlink_list_descriptor(signature, op.field);
  if (!list) list = schema::formlink_list_descriptor_by_field(signature, op.field);
  if (!list) return refuse("ListFieldUnsupported", op.field + " is not a FormLink list on " + type_text + " records");
  if (op.value.empty()) return refuse("ListValueMissing", "List value is empty");
  const auto resolved = host.resolve_value(op.value);
  if (!resolved) {
    return refuse("ListValueUnresolved", "'" + op.value + "' is not a FormKey and no loaded record has that EditorID.");
  }
  op.kind = op.op == "add" ? BatchOpKind::add_to_list : BatchOpKind::remove_from_list;
  op.list = list;
  op.target = *resolved;
  if (op.kind == BatchOpKind::add_to_list && !list->wildcard_target) {
    const auto winner = host.winner_signature(op.target);
    if (!winner) {
      return refuse("FormLinkTargetMissing", "FormLink target does not resolve in the loaded environment: " + op.value);
    }
    if (!schema::formlink_list_target_allowed(*list, *winner)) {
      return refuse("FormLinkTargetTypeMismatch", op.field + " does not accept " + winner->to_string() + " targets");
    }
  }
  return op;
}

bool filter_hit(const Plugin& source, const Record& record, const BatchPlan& plan) {
  if (plan.filter_editor_id) return contains_ignore_case(record_editor_id(record), plan.filter_value);
  const auto cells = semantic_field_cells(source, record);
  if (!cells) return false;
  for (const auto& cell : *cells) {
    const bool named = cell.path == plan.filter_path || cell.path.starts_with(plan.filter_path + "[");
    if (named && cell.available && contains_ignore_case(cell.value, plan.filter_value)) return true;
  }
  return false;
}

}

std::string record_editor_id(const Record& record) {
  const auto data = record.subrecords.first_nonempty_data(sig_edid);
  if (!data) return {};
  const auto* begin = reinterpret_cast<const char*>(data->data());
  const auto* end = begin + data->size();
  const auto* nul = std::find(begin, end, '\0');
  return text::windows1252_to_utf8(std::string(begin, nul));
}

std::expected<BatchPlan, BatchError> plan_batch_patch(std::string_view type_text,
                                                      std::span<const BatchOperationSpec> operations,
                                                      std::string_view filter_field,
                                                      std::string_view filter_value,
                                                      const BatchPatchHost& host) {
  if (type_text.size() != 4) {
    return std::unexpected(BatchError{"InvalidRecordType",
                                      "type must be a four-letter record signature, e.g. COBJ; got '" +
                                          std::string(type_text) + "'"});
  }
  if (!host.resolve_value || !host.winner_signature || !host.ensure_master) {
    return std::unexpected(BatchError{"BatchHostIncomplete", "batch host callbacks are not all provided"});
  }
  BatchPlan plan;
  plan.type_text = std::string(type_text);
  std::transform(plan.type_text.begin(), plan.type_text.end(), plan.type_text.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
  plan.signature = Signature::from_string(plan.type_text);

  for (const auto& spec : operations) {
    auto prepared = prepare_operation(spec, plan.signature, plan.type_text, host);
    if (!prepared) return std::unexpected(prepared.error());
    plan.operations.push_back(std::move(*prepared));
  }

  plan.filter_field = std::string(filter_field);
  plan.filter_value = std::string(filter_value);
  plan.filter_path = plan.filter_field;
  if (!plan.filter_field.empty()) {
    plan.filter_editor_id = plan.filter_field == "EditorID" || plan.filter_field == "EDID";
    if (!plan.filter_editor_id) {
      auto list = schema::formlink_list_descriptor(plan.signature, plan.filter_field);
      if (!list) list = schema::formlink_list_descriptor_by_field(plan.signature, plan.filter_field);
      if (list) {
        plan.filter_path = std::string(list->path);
      } else if (!semantic_field_address(plan.filter_field)) {
        return refuse("FilterFieldUnknown",
                      plan.filter_field + " is not a schema field, FormLink list or EditorID");
      }
    }
  }
  plan.filtering = !plan.filter_field.empty() && !plan.filter_value.empty();
  return plan;
}

BatchSelection select_batch_records(const Plugin& source, const BatchPlan& plan, std::size_t limit) {
  BatchSelection selection;
  for (const auto* record : collect_records(source)) {
    if (record->header.signature != plan.signature || record->header.flags.is_deleted()) continue;
    ++selection.total;
    if (selection.matched.size() >= limit) continue;
    if (plan.filtering && !filter_hit(source, *record, plan)) continue;
    selection.matched.push_back(record);
  }
  return selection;
}

BatchApplyResult apply_batch_patch(const Plugin& base,
                                   const Plugin& source,
                                   std::span<const Record* const> matched,
                                   const BatchPlan& plan,
                                   const BatchPatchHost& host) {
  BatchApplyResult result;
  if (!host.ensure_master) {
    result.failed = matched.size();
    result.errors.emplace_back("batch host is missing ensure_master");
    return result;
  }
  Plugin target = base;
  const auto fail = [&](const Record& record, const std::string& message) {
    if (result.errors.size() >= k_batch_max_errors) return;
    const auto eid = record_editor_id(record);
    result.errors.push_back((eid.empty() ? record.form_key.to_string() : eid) + " [" + record.form_key.to_string() +
                            "]: " + message);
  };

  for (const auto* record : matched) {
    const auto key = record->form_key;
    const auto copy = copy_record_as_override(target, source, key, false);
    if (copy == RecordCopyStatus::source_missing) {
      ++result.failed;
      fail(*record, "record is not present in the source plugin");
      continue;
    }
    if (copy == RecordCopyStatus::source_containment_unsupported) {
      ++result.failed;
      fail(*record, "record requires nested source GRUP containment that native insertion does not support yet");
      continue;
    }
    if (copy == RecordCopyStatus::inserted || copy == RecordCopyStatus::replaced) {
      ++result.inserted;
      result.changed = true;
    }

    bool record_failed = false;
    for (const auto& op : plan.operations) {
      try {
        if (op.kind == BatchOpKind::set_scalar || op.kind == BatchOpKind::set_string) {
          const auto status = op.kind == BatchOpKind::set_string
                                  ? set_record_string(target, key, *op.scalar, op.index, op.stored, true)
                                  : set_record_scalar(target, key, *op.scalar, op.index, op.value, true);
          if (const auto message = scalar_status_error(status, op)) {
            fail(*record, *message);
            record_failed = true;
            continue;
          }
          if (status == ScalarMutationStatus::updated) result.changed = true;
        } else if (op.kind == BatchOpKind::set_link) {
          host.ensure_master(target, op.target.owner());
          const auto status = set_record_formlink_field(target, key, *op.link, op.index, op.target);
          if (const auto message = link_status_error(status, op)) {
            fail(*record, *message);
            record_failed = true;
            continue;
          }
          if (status == FormLinkFieldMutationStatus::updated) result.changed = true;
        } else if (op.kind == BatchOpKind::add_to_list) {
          const auto size = schema::record_formlink_list_size(target, key, *op.list);
          if (!size) {
            fail(*record, "record is missing from the patch");
            record_failed = true;
            continue;
          }
          host.ensure_master(target, op.target.owner());
          const auto status = schema::insert_record_formlink_list_element(target, key, *op.list, *size, op.target);
          if (status != schema::FormLinkListMutationStatus::updated) {
            fail(*record, list_status_error(status, op));
            record_failed = true;
            continue;
          }
          result.changed = true;
        } else {
          const auto owner = op.target.owner();
          const bool encodable = owner.empty() || owner == target.key ||
                                 std::any_of(target.header.masters.begin(), target.header.masters.end(),
                                             [&](const auto& master) { return master.key == owner; });
          const auto removed =
              encodable ? schema::remove_record_formlink_list_elements_matching(target, key, *op.list, op.target) : 0;
          if (removed == 0) {
            fail(*record, "no entry matching " + op.value + " found in " + op.field);
            record_failed = true;
            continue;
          }
          result.changed = true;
        }
        ++result.operations_applied;
      } catch (const std::exception& error) {
        fail(*record, error.what());
        record_failed = true;
      }
    }
    if (record_failed) {
      ++result.failed;
    } else {
      ++result.done;
    }
  }
  if (result.failed == 0 && result.changed) result.plugin = std::move(target);
  return result;
}

}

namespace fo4 {
namespace {

using Json = nlohmann::json;

struct MalformedRecordJson : std::runtime_error {
  using std::runtime_error::runtime_error;
};

int hex_value(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

std::optional<std::vector<std::byte>> decode_hex(const std::string& text) {
  if (text.size() % 2 != 0) return std::nullopt;
  std::vector<std::byte> bytes;
  bytes.reserve(text.size() / 2);
  for (std::size_t index = 0; index < text.size(); index += 2) {
    const int high = hex_value(text[index]);
    const int low = hex_value(text[index + 1]);
    if (high < 0 || low < 0) return std::nullopt;
    bytes.push_back(static_cast<std::byte>((high << 4) | low));
  }
  return bytes;
}

std::string subrecord_text(const Json& sub) {
  auto signature = sub.at("sig").get<std::string>();
  if (signature.size() != 4) throw MalformedRecordJson("subrecord signature must be four characters");
  return signature;
}

const schema::ScalarFieldDescriptor* find_scalar_field(Signature record,
                                                       const std::string& path,
                                                       const std::string& name) {
  for (const auto& field : schema::scalar_fields(record)) {
    if (field.path == path && field.scalar.field_name == name) return &field;
  }
  return nullptr;
}

RecordJsonEntryStatus apply_scalar_value(Plugin& plugin,
                                         const FormKey& key,
                                         Signature record,
                                         const std::string& path,
                                         const std::string& name,
                                         const std::string& value,
                                         std::optional<std::size_t> slot,
                                         std::map<std::string, std::size_t>& occurrences) {
  const auto* field = find_scalar_field(record, path, name);
  if (field == nullptr) return RecordJsonEntryStatus::unknown_path;

  auto& counted = occurrences[path + "|" + name];
  const auto index = slot.value_or(counted);
  counted = index + 1;
  const auto storage = field->scalar.storage;
  const bool is_string =
      storage == schema::ScalarStorage::zstring || storage == schema::ScalarStorage::fixed_string;
  try {
    const auto status = is_string ? set_record_string(plugin, key, *field, index, value)
                                  : set_record_scalar(plugin, key, *field, index, value, false, false);
    switch (status) {
      case ScalarMutationStatus::updated:
        return RecordJsonEntryStatus::applied;
      case ScalarMutationStatus::unchanged:
        return RecordJsonEntryStatus::unchanged;
      case ScalarMutationStatus::next_alias_id_too_low:
        return RecordJsonEntryStatus::invalid_value;
      case ScalarMutationStatus::record_missing:
      case ScalarMutationStatus::subrecord_missing:
        return RecordJsonEntryStatus::refused;
    }
  } catch (const detail::QuestAliasesUndecodable&) {
    return RecordJsonEntryStatus::refused;
  } catch (const schema::ScalarError&) {
    return RecordJsonEntryStatus::invalid_value;
  } catch (const std::exception&) {
    return RecordJsonEntryStatus::refused;
  }
  return RecordJsonEntryStatus::refused;
}

RecordJsonEntryStatus apply_localized_value(const Plugin& plugin,
                                            const FormKey& key,
                                            Signature record,
                                            Signature subrecord,
                                            std::size_t index,
                                            const std::string& value) {
  const auto* found = find_record(plugin, key);
  if (found == nullptr || index >= found->subrecords.size() ||
      found->subrecords[index].signature != subrecord) {
    return RecordJsonEntryStatus::refused;
  }
  try {
    const auto current = text::bytes_to_utf8(
        schema::read_localized_string(plugin, record, subrecord, found->subrecords[index]).inline_text());
    return current == value ? RecordJsonEntryStatus::unchanged : RecordJsonEntryStatus::invalid_value;
  } catch (const std::exception&) {
    return RecordJsonEntryStatus::refused;
  }
}

RecordJsonEntryStatus apply_raw(Plugin& plugin,
                                const FormKey& key,
                                Signature subrecord,
                                std::size_t index,
                                const std::string& hex,
                                bool allow_raw) {
  const auto* found = find_record(plugin, key);
  if (found == nullptr || index >= found->subrecords.size() ||
      found->subrecords[index].signature != subrecord) {
    return RecordJsonEntryStatus::refused;
  }
  const auto bytes = decode_hex(hex);
  if (!bytes) return RecordJsonEntryStatus::invalid_value;
  if (*bytes == found->subrecords[index].data) return RecordJsonEntryStatus::unchanged;
  if (!allow_raw) return RecordJsonEntryStatus::refused;
  auto* target = detail::locate_mutable_record(plugin, key);
  if (target == nullptr || index >= target->subrecords.size()) return RecordJsonEntryStatus::refused;
  target->subrecords[index].data = *bytes;
  detail::mark_record_modified(plugin, *target);
  return RecordJsonEntryStatus::applied;
}

}

std::string_view to_string(RecordJsonEntryStatus status) noexcept {
  switch (status) {
    case RecordJsonEntryStatus::applied:
      return "applied";
    case RecordJsonEntryStatus::unchanged:
      return "unchanged";
    case RecordJsonEntryStatus::unknown_path:
      return "unknown_path";
    case RecordJsonEntryStatus::invalid_value:
      return "invalid_value";
    case RecordJsonEntryStatus::refused:
      return "refused";
  }
  return "refused";
}

std::string_view to_string(RecordJsonImportStatus status) noexcept {
  switch (status) {
    case RecordJsonImportStatus::committed:
      return "committed";
    case RecordJsonImportStatus::refused:
      return "refused";
    case RecordJsonImportStatus::malformed_json:
      return "malformed_json";
    case RecordJsonImportStatus::form_key_mismatch:
      return "form_key_mismatch";
    case RecordJsonImportStatus::signature_mismatch:
      return "signature_mismatch";
    case RecordJsonImportStatus::record_missing:
      return "record_missing";
    case RecordJsonImportStatus::record_undecodable:
      return "record_undecodable";
  }
  return "refused";
}

RecordJsonImportResult record_apply_json(Plugin& plugin,
                                         const FormKey& key,
                                         std::string_view json_text,
                                         const RecordJsonImportOptions& options) {
  RecordJsonImportResult result;
  Json document;
  try {
    document = Json::parse(json_text.begin(), json_text.end());
  } catch (const Json::exception&) {
    result.status = RecordJsonImportStatus::malformed_json;
    return result;
  }

  const auto* record = find_record(plugin, key);
  if (record == nullptr) {
    result.status = RecordJsonImportStatus::record_missing;
    return result;
  }
  if (record->undecodable) {
    result.status = RecordJsonImportStatus::record_undecodable;
    return result;
  }
  const auto signature = record->header.signature;

  std::string json_key;
  std::string json_signature;
  try {
    json_key = document.at("formKey").get<std::string>();
    json_signature = document.at("signature").get<std::string>();
  } catch (const Json::exception&) {
    result.status = RecordJsonImportStatus::malformed_json;
    return result;
  }
  if (json_signature != signature.to_string()) {
    result.status = RecordJsonImportStatus::signature_mismatch;
    return result;
  }
  bool key_matches = false;
  try {
    key_matches = FormKey::parse(json_key) == key;
  } catch (const std::exception&) {
    key_matches = false;
  }
  if (!key_matches && !options.ignore_form_key) {
    result.status = RecordJsonImportStatus::form_key_mismatch;
    return result;
  }

  Plugin working = plugin;
  std::map<std::string, std::size_t> occurrences;
  try {
    const auto& subrecords = document.at("subrecords");
    if (!subrecords.is_array()) throw MalformedRecordJson("subrecords must be an array");
    for (std::size_t index = 0; index < subrecords.size(); ++index) {
      const auto& sub = subrecords[index];
      const auto sub_text = subrecord_text(sub);
      const auto sub_signature = Signature::from_string(sub_text);
      const auto expected_path = signature.to_string() + "\\" + sub_text;

      if (const auto fields = sub.find("fields"); fields != sub.end()) {
        if (!fields->is_array()) throw MalformedRecordJson("fields must be an array");
        const bool localized = schema::is_localized_field(signature, sub_signature);
        for (const auto& field : *fields) {
          const auto path = field.at("path").get<std::string>();
          const auto name = field.at("name").get<std::string>();
          const auto& value = field.at("value");
          RecordJsonEntryStatus status = RecordJsonEntryStatus::invalid_value;
          if (value.is_string()) {
            const auto text = value.get<std::string>();
            if (localized) {
              status = path == expected_path
                           ? apply_localized_value(working, key, signature, sub_signature, index, text)
                           : RecordJsonEntryStatus::unknown_path;
            } else {
              std::optional<std::size_t> slot;
              if (const auto found = field.find("slot"); found != field.end()) {
                if (!found->is_number_unsigned()) throw MalformedRecordJson("slot must be an unsigned integer");
                slot = found->get<std::size_t>();
              }
              status = apply_scalar_value(working, key, signature, path, name, text, slot, occurrences);
            }
          }
          result.entries.push_back({path, status});
        }
      }

      if (const auto raw = sub.find("raw"); raw != sub.end()) {
        const auto hex = raw->get<std::string>();
        const auto status = apply_raw(working, key, sub_signature, index, hex, options.allow_raw);
        result.entries.push_back({expected_path, status});
      }
    }
  } catch (const Json::exception&) {
    result.status = RecordJsonImportStatus::malformed_json;
    return result;
  } catch (const MalformedRecordJson&) {
    result.status = RecordJsonImportStatus::malformed_json;
    return result;
  }

  const auto* imported = find_record(working, key);
  if (imported != nullptr && duplicate_quest_alias_ids(*imported) > duplicate_quest_alias_ids(*record)) {
    result.entries.push_back({"QUST alias ID", RecordJsonEntryStatus::invalid_value});
  }

  for (const auto& entry : result.entries) {
    const bool acceptable = entry.status == RecordJsonEntryStatus::applied ||
                            entry.status == RecordJsonEntryStatus::unchanged ||
                            (entry.status == RecordJsonEntryStatus::unknown_path && options.skip_unknown);
    if (!acceptable) {
      result.status = RecordJsonImportStatus::refused;
      return result;
    }
  }

  plugin = std::move(working);
  result.status = RecordJsonImportStatus::committed;
  return result;
}

}

namespace fo4 {
namespace {

std::size_t record_bytes(const Record& record) {
  std::size_t bytes = sizeof(Record) + record.subrecords.capacity() * sizeof(Subrecord);
  for (const auto& subrecord : record.subrecords) bytes += subrecord.data.capacity();
  return bytes;
}

std::size_t group_bytes(const Group& group) {
  std::size_t bytes = sizeof(Group) + group.children.capacity() * sizeof(GroupChild);
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) bytes += record_bytes(*record);
    else bytes += group_bytes(std::get<Group>(child));
  }
  return bytes;
}

std::size_t snapshot_bytes(const Plugin& plugin) {
  std::size_t bytes = sizeof(Plugin) + plugin.groups.capacity() * sizeof(Group);
  bytes += record_bytes(plugin.tes4) + plugin.tes4_repaired_bytes.capacity();
  for (const auto& group : plugin.groups) bytes += group_bytes(group);
  bytes += plugin.header.author.capacity() + plugin.header.description.capacity();
  return bytes;
}

}

PluginEditHistory::PluginEditHistory(std::size_t byte_budget) : byte_budget_(byte_budget) {}

bool PluginEditHistory::bound_to(const PluginKey& key) const noexcept {
  return !plugin_.has_value() || *plugin_ == key;
}

void PluginEditHistory::record(const Plugin& before) {
  if (!bound_to(before.key)) {
    throw std::invalid_argument("edit history belongs to a different plugin");
  }
  plugin_ = before.key;
  const auto bytes = snapshot_bytes(before);
  undo_.push_back(Entry{before, bytes});
  redo_.clear();
  redo_bytes_ = 0;
  undo_bytes_ += bytes;
  trim_undo();
  ++revision_;
}

std::optional<Plugin> PluginEditHistory::undo(const Plugin& current) {
  if (!bound_to(current.key)) {
    throw std::invalid_argument("edit history belongs to a different plugin");
  }
  if (undo_.empty()) return std::nullopt;
  const auto bytes = snapshot_bytes(current);
  redo_.push_back(Entry{current, bytes});
  redo_bytes_ += bytes;
  Entry previous = std::move(undo_.back());
  undo_.pop_back();
  undo_bytes_ -= previous.bytes;
  ++revision_;
  return std::move(previous.plugin);
}

std::optional<Plugin> PluginEditHistory::redo(const Plugin& current) {
  if (!bound_to(current.key)) {
    throw std::invalid_argument("edit history belongs to a different plugin");
  }
  if (redo_.empty()) return std::nullopt;
  const auto bytes = snapshot_bytes(current);
  undo_.push_back(Entry{current, bytes});
  undo_bytes_ += bytes;
  trim_undo();
  Entry next = std::move(redo_.back());
  redo_.pop_back();
  redo_bytes_ -= next.bytes;
  ++revision_;
  return std::move(next.plugin);
}

std::size_t PluginEditHistory::undo_count() const noexcept { return undo_.size(); }

std::size_t PluginEditHistory::redo_count() const noexcept { return redo_.size(); }
std::size_t PluginEditHistory::undo_bytes() const noexcept { return undo_bytes_; }

void PluginEditHistory::clear() noexcept {
  undo_.clear();
  redo_.clear();
  undo_bytes_ = 0;
  redo_bytes_ = 0;
  plugin_.reset();
  ++revision_;
}

std::uint64_t PluginEditHistory::revision() const noexcept { return revision_; }

void PluginEditHistory::trim_undo() {
  const auto over_budget = [this] {
    return undo_bytes_ + redo_bytes_ > byte_budget_;
  };
  while (undo_.size() > k_edit_history_max_entries ||
         (undo_.size() > 1 && over_budget())) {
    undo_bytes_ -= undo_.front().bytes;
    undo_.pop_front();
  }
  while (redo_.size() > 1 && over_budget()) {
    redo_bytes_ -= redo_.front().bytes;
    redo_.pop_front();
  }
}

}
