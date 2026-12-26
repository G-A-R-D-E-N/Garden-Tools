#include "text_export_format.hpp"

#include "fo4/core/formid.hpp"
#include "fo4/core/headers.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <variant>

namespace fo4 {
namespace {

using text_export::Json;
using text_export::PendingFile;
using text_export::TextLayout;
using text_export::dump_text_document;
using text_export::is_printable_ascii;
using text_export::k_json_layout;

struct ExportState {
  std::vector<PendingFile> files;
  std::set<std::string> taken;
  bool schema_labels{false};
  bool localized{false};
  const Plugin* plugin{nullptr};
  const TextLayout* layout{&k_json_layout};
};

std::string record_label(const Record& record) {
  return record.header.signature.to_string() + " " + text_export::u32_hex(record.header.form_id.value());
}

std::string signature_text(Signature signature, const char* what) {
  auto text = signature.to_string();
  if (!text_export::is_plain_signature(text)) {
    throw std::invalid_argument(std::string(what) + " signature is not 4 plain characters");
  }
  return text;
}

std::string subrecord_signature_text(Signature signature) {
  const auto text = signature.to_string();
  return text_export::is_printable_ascii(text) ? text : text_export::u32_hex(signature.packed());
}

std::string hex_upper(std::uint32_t value, std::size_t width) {
  constexpr char digits[] = "0123456789ABCDEF";
  std::string out(width, '0');
  for (std::size_t digit = width; digit-- > 0;) {
    out[digit] = digits[value & 15u];
    value >>= 4;
  }
  return out;
}

std::string record_stem(const Record& record) {
  const auto& key = record.form_key;
  if (key.owner().empty()) return "RAW_" + hex_upper(record.header.form_id.value(), 8);
  const auto owner = std::string(key.owner().filename());
  if (!text_export::is_safe_name(owner)) {
    throw std::invalid_argument("record owner cannot be used in a file name: " + owner);
  }
  return hex_upper(key.local().value() & k_full_local_mask, 6) + "@" + owner;
}

std::string reserve_record_path(ExportState& state, const Record& record) {
  const auto folder = signature_text(record.header.signature, "record");
  const auto stem = record_stem(record);
  const auto extension = std::string(state.layout->record_extension);
  std::string name = stem;
  for (std::size_t suffix = 2; state.taken.contains(text::fold(folder + "/" + name + extension)); ++suffix) {
    name = stem + "~" + std::to_string(suffix);
  }
  auto relative = folder + "/" + name + extension;
  state.taken.insert(text::fold(relative));
  return relative;
}

Json header_json(const RecordHeader& header) {
  Json out = Json::object();
  out["flags"] = text_export::u32_hex(header.flags.value());
  if (header.form_version != 0) out["form_version"] = header.form_version;
  if (header.timestamp != 0) out["timestamp"] = header.timestamp;
  if (header.version_control != 0) out["version_control"] = header.version_control;
  if (header.vc_version != 0) out["vc_version"] = header.vc_version;
  return out;
}

Json record_json(const Record& record, bool schema_labels, bool localized, const Plugin* plugin = nullptr) {
  if (record.undecodable) {
    throw std::invalid_argument("record " + record_label(record) + " is undecodable and cannot be exported");
  }
  if (record.compressed != record.header.flags.is_compressed()) {
    throw std::invalid_argument("record " + record_label(record) +
                                " compressed flag disagrees with its header flags");
  }
  Json out = Json::object();
  out["signature"] = signature_text(record.header.signature, "record");
  out["form_id"] = text_export::u32_hex(record.header.form_id.value());
  out["header"] = header_json(record.header);
  out["compressed"] = record.compressed;
  Json subrecords = Json::array();
  for (const auto& sub : record.subrecords) {
    Json entry = Json::object();
    entry["sig"] = subrecord_signature_text(sub.signature);
    entry["hex"] = text_export::hex_encode(sub.data);
    if (sub.extended_size) entry["extended"] = true;
    subrecords.push_back(std::move(entry));
  }
  out["subrecords"] = std::move(subrecords);
  if (record.compressed && plugin != nullptr) {
    std::span<const std::byte> payload;
    std::uint32_t declared = 0;
    bool found = false;
    if (record.raw_compressed) {
      declared = record.raw_compressed->declared_size;
      payload = record.raw_compressed->bytes;
      found = true;
    } else if (const auto original = record_original_bytes(*plugin, record);
               original.size() >= k_record_header_size + 4) {
      for (std::size_t i = 0; i < 4; ++i) {
        declared |= std::to_integer<std::uint32_t>(original[k_record_header_size + i]) << (8 * i);
      }
      payload = original.subspan(k_record_header_size + 4);
      found = true;
    }
    if (found) {
      Json stored = Json::object();
      stored["declared_size"] = declared;
      stored["base64"] = text_export::base64_encode(payload);
      stored["subrecords_fnv1a64"] = text_export::subrecords_digest(record.subrecords);
      out["compressed_payload"] = std::move(stored);
    }
  }
  if (schema_labels) out["labels"] = text_export::schema_labels_json(record, localized);
  return out;
}

bool label_is_printable(const GroupHeader& header) {
  for (const auto byte : header.label) {
    const auto code = std::to_integer<unsigned>(byte);
    if (code < 0x20 || code > 0x7E) return false;
  }
  return true;
}

Json group_fields_json(const GroupHeader& header) {
  Json out = Json::object();
  if (!group_label_is_form_id(header.group_type) && label_is_printable(header)) {
    std::string text;
    for (const auto byte : header.label) text += static_cast<char>(std::to_integer<std::uint8_t>(byte));
    out["label"] = text;
  } else {
    out["label"] = text_export::u32_hex(header.label_as_u32());
  }
  out["group_type"] = header.group_type;
  out["timestamp"] = header.timestamp;
  out["version_control"] = header.version_control;
  out["form_version"] = header.form_version;
  out["unknown"] = header.unknown;
  return out;
}

std::string top_label(const GroupHeader& header) {
  std::string label;
  for (const auto byte : header.label) label += static_cast<char>(std::to_integer<std::uint8_t>(byte));
  if (group_label_is_form_id(header.group_type) || !text_export::is_plain_signature(label)) {
    throw std::invalid_argument("top-level group label is not a record signature");
  }
  return label;
}

bool is_zstring_field(Signature record, Signature subrecord, bool localized) {
  if (subrecord.to_string() == "EDID") return true;
  const bool localized_field = schema::is_localized_field(record, subrecord);
  for (const auto& field : schema::scalar_fields(record)) {
    const auto& scalar = field.scalar;
    if (scalar.subrecord != subrecord || scalar.storage != schema::ScalarStorage::zstring || scalar.embedded) continue;
    return !(localized && (scalar.localized || localized_field));
  }
  return false;
}

void use_readable_strings(Json& document, const Record& record, bool localized) {
  auto& entries = document.at("subrecords");
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    const auto& data = record.subrecords[index].data;
    if (data.empty() || data.back() != std::byte{0}) continue;
    std::string text;
    text.reserve(data.size() - 1);
    for (std::size_t at = 0; at + 1 < data.size(); ++at) {
      text += static_cast<char>(std::to_integer<std::uint8_t>(data[at]));
    }
    if (!is_printable_ascii(text) ||
        !is_zstring_field(record.header.signature, record.subrecords[index].signature, localized)) {
      continue;
    }
    entries.at(index).erase("hex");
    entries.at(index)["zstring"] = std::move(text);
  }
}

Json children_json(ExportState& state, const Group& group) {
  Json children = Json::array();
  for (const auto& child : group.children) {
    Json entry = Json::object();
    if (const auto* record = std::get_if<Record>(&child)) {
      std::string relative = reserve_record_path(state, *record);
      Json document = record_json(*record, state.schema_labels, state.localized, state.plugin);
      if (state.layout->format == TextFormat::yaml) use_readable_strings(document, *record, state.localized);
      state.files.push_back(PendingFile{relative, dump_text_document(document, *state.layout)});
      entry["record"] = relative;
    } else {
      const auto& nested = std::get<Group>(child);
      Json fields = group_fields_json(nested.header);
      fields["children"] = children_json(state, nested);
      entry["group"] = std::move(fields);
    }
    children.push_back(std::move(entry));
  }
  return children;
}

void zero_hedr_record_count(Record& tes4) {
  for (auto& sub : tes4.subrecords) {
    if (sub.signature == sig_hedr && sub.data.size() >= 8) {
      std::fill(sub.data.begin() + 4, sub.data.begin() + 8, std::byte{0});
    }
  }
}

}

std::filesystem::path text_export_target(const Plugin& plugin,
                                         const std::filesystem::path& parent_dir,
                                         TextFormat format) {
  const auto& layout = text_export::layout_for(format);
  return parent_dir / io::from_utf8(std::string(plugin.key.filename()) + "." + std::string(layout.name));
}

std::filesystem::path export_plugin_text(const Plugin& plugin,
                                         const std::filesystem::path& parent_dir,
                                         const TextExportOptions& options) {
  static std::mutex export_lock;
  const std::lock_guard guard{export_lock};
  const auto filename = std::string(plugin.key.filename());
  if (!text_export::is_safe_name(filename)) {
    throw std::invalid_argument("plugin filename is empty or cannot be used as a file name: " + filename);
  }
  text_export::require_windows1252(filename, "plugin filename");
  for (const auto& master : plugin.header.masters) {
    text_export::require_windows1252(master.key.filename(), "master name");
  }
  if (plugin.tes4.header.signature != sig_tes4) {
    throw std::invalid_argument("plugin TES4 record is not a TES4 record");
  }

  Record tes4 = plugin.tes4;
  zero_hedr_record_count(tes4);
  const auto& layout = text_export::layout_for(options.format);

  ExportState state;
  state.schema_labels = options.schema_labels;
  state.localized = plugin.header.tes4_flags.is_localized();
  state.plugin = &plugin;
  state.layout = &layout;
  Json groups = Json::array();
  for (const auto& group : plugin.groups) {
    const auto label = top_label(group.header);
    std::string folder = label;
    for (std::size_t suffix = 2;
         state.taken.contains(text::fold(folder + "/" + std::string(layout.group_file))); ++suffix) {
      folder = label + "~" + std::to_string(suffix);
    }
    const auto relative = folder + "/" + std::string(layout.group_file);
    state.taken.insert(text::fold(relative));
    Json fields = group_fields_json(group.header);
    groups.push_back(fields);
    fields["children"] = children_json(state, group);
    state.files.push_back(PendingFile{relative, text_export::dump_text_document(fields, layout)});
  }

  Json header = Json::object();
  header["format"] = std::string(layout.marker);
  header["filename"] = filename;
  header["tes4"] = record_json(tes4, options.schema_labels, state.localized);
  if (options.format == TextFormat::yaml) use_readable_strings(header["tes4"], tes4, state.localized);
  header["groups"] = std::move(groups);
  if (const auto written = written_hedr_record_count(plugin);
      written && *written != expected_hedr_record_count(plugin)) {
    Json counts = Json::object();
    counts["stored"] = *written;
    counts["counted"] = expected_hedr_record_count(plugin);
    header["record_count"] = std::move(counts);
  }
  state.files.push_back(
      PendingFile{std::string(layout.header_file), text_export::dump_text_document(header, layout)});

  const auto target = text_export_target(plugin, parent_dir, options.format);
  text_export::publish_export(parent_dir, target, filename, state.files, layout);
  return target;
}

}

namespace fo4::text_export {
namespace {

bool is_integral(schema::ScalarStorage storage) {
  return storage != schema::ScalarStorage::f32 && storage != schema::ScalarStorage::zstring &&
         storage != schema::ScalarStorage::fixed_string && storage != schema::ScalarStorage::bytes;
}

std::string named_value(const schema::ScalarDescriptor& scalar, std::string text) {
  if (scalar.names.empty() || !is_integral(scalar.storage)) return text;
  const auto value = std::stoll(text);
  if (scalar.presentation == schema::ScalarPresentation::enumeration) {
    const auto name = schema::scalar_value_name(scalar, value);
    return name ? std::string(*name) : text;
  }
  if (scalar.presentation != schema::ScalarPresentation::flags) return text;
  std::string out;
  std::int64_t remaining = value;
  for (const auto& entry : scalar.names) {
    if (entry.value == 0 || (value & entry.value) == 0) continue;
    if (!out.empty()) out += '|';
    out += std::string(entry.name);
    remaining &= ~entry.value;
  }
  if (out.empty()) return text;
  if (remaining != 0) out += '|' + std::to_string(remaining);
  return out;
}

std::string display_text(Signature record, const schema::ScalarDescriptor& scalar, std::string value) {
  if (scalar.storage == schema::ScalarStorage::fixed_string) {
    const auto end = value.find_last_not_of('\0');
    value.erase(end == std::string::npos ? 0 : end + 1);
  }
  if (scalar.storage == schema::ScalarStorage::zstring || scalar.storage == schema::ScalarStorage::fixed_string) {
    return scalar.localized || schema::is_localized_field(record, scalar.subrecord) ? text::bytes_to_utf8(value)
                                                                                   : text::windows1252_to_utf8(value);
  }
  return named_value(scalar, std::move(value));
}

}

Json schema_labels_json(const Record& record, bool localized) {
  Json labels = Json::array();
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    const auto& scalar = field.scalar;
    const auto resolved =
        schema::resolve_field_slots(record, schema::scalar_field_shape(scalar), scalar.address);
    if (resolved.duplicate || resolved.malformed || resolved.misaligned) continue;
    const auto slot = std::find_if(resolved.slots.begin(), resolved.slots.end(),
                                   [](const auto& candidate) { return candidate.valid; });
    if (slot == resolved.slots.end()) continue;
    const auto& data = record.subrecords[slot->subrecord].data;
    if (localized && scalar.storage == schema::ScalarStorage::zstring && data.size() == 4 &&
        (scalar.localized || schema::is_localized_field(record.header.signature, scalar.subrecord))) {
      continue;
    }
    std::string value;
    try {
      value = display_text(record.header.signature, scalar,
                           schema::decode_scalar(schema::scalar_slot_bytes(data, *slot, scalar), scalar));
    } catch (const schema::ScalarError&) {
      continue;
    }
    if (!text::is_valid_utf8(value)) continue;
    Json entry = Json::object();
    entry["subrecord"] = scalar.subrecord.to_string();
    entry["field"] = std::string(field.path);
    if (scalar.embedded) entry["offset"] = slot->offset;
    entry["value"] = std::move(value);
    labels.push_back(std::move(entry));
  }
  return labels;
}

}
