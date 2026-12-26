#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"

#include <algorithm>
#include <bit>
#include <cstdio>

// --- convert.cpp ---
namespace fo4::hkx {
namespace {

const HkxTypeRule kIdentityRule{};

struct Resolved {
  const HkxTypeRule* rule{nullptr};
  std::string target_type;
};

struct Pass {
  const std::set<std::uint64_t>& supported;
  HkxConversionReport& report;
  std::vector<HkxConversionDiagnostic>& diagnostics;
};

void note(Pass& pass, HkxDiagnosticLevel level, std::uint64_t object, std::string member, std::string message) {
  pass.diagnostics.push_back({level, object, std::move(member), std::move(message)});
}

std::optional<Resolved> resolve(const HkxConversionMap& map, const std::string& type) {
  if (const auto found = map.rules.find(type); found != map.rules.end()) {
    return Resolved{&found->second, found->second.target_type};
  }
  if (map.identity.contains(type)) return Resolved{&kIdentityRule, type};
  return std::nullopt;
}

std::optional<std::string> invalid_map_reason(const HkxConversionMap& map) {
  for (const auto& [source_type, rule] : map.rules) {
    if (source_type.empty() || rule.target_type.empty()) return "a type rule has an empty source or target type";
    std::set<std::string> targets;
    for (const auto& [from, to] : rule.renamed) {
      if (from.empty() || to.empty()) return source_type + " renames an empty member name";
      if (!targets.insert(to).second) return source_type + " renames two members onto " + to;
      if (rule.dropped.contains(from)) return source_type + " both renames and drops " + from;
    }
  }
  return std::nullopt;
}

HkxValue null_reference() {
  HkxValue value;
  value.kind = HkxValue::Kind::Reference;
  return value;
}

HkxValue clone_value(const HkxValue& value, std::uint64_t owner, const std::string& member, Pass& pass) {
  HkxValue copy = value;
  switch (value.kind) {
    case HkxValue::Kind::Reference:
      if (value.target && !pass.supported.contains(*value.target)) {
        ++pass.report.dropped_references;
        note(pass, HkxDiagnosticLevel::Error, owner, member,
             "reference to unsupported object " + std::to_string(*value.target) + " was replaced with null");
        return null_reference();
      }
      return copy;
    case HkxValue::Kind::Array:
      for (std::size_t at = 0; at < value.items.size(); ++at) copy.items[at] = clone_value(value.items[at], owner, member, pass);
      return copy;
    case HkxValue::Kind::Struct:
      for (std::size_t at = 0; at < value.items.size(); ++at) {
        const std::string name = at < value.names.size() ? value.names[at] : std::string{};
        copy.items[at] = clone_value(value.items[at], owner, member + "." + name, pass);
      }
      return copy;
    default:
      return copy;
  }
}

HkxValue convert_enum(const HkxValue& source, const std::map<std::int64_t, std::int64_t>& mapping, std::uint64_t owner,
                      const std::string& member, Pass& pass, bool& patched) {
  patched = true;
  if (source.kind != HkxValue::Kind::Integer) {
    ++pass.report.unsupported_enum_values;
    note(pass, HkxDiagnosticLevel::Error, owner, member, "enum mapping expected an integer value");
    return HkxValue{};
  }
  const auto found = mapping.find(source.integer);
  if (found == mapping.end()) {
    ++pass.report.unsupported_enum_values;
    note(pass, HkxDiagnosticLevel::Error, owner, member,
         "enum value " + std::to_string(source.integer) + " has no target mapping");
    return HkxValue{};
  }
  ++pass.report.enum_mapped_fields;
  patched = found->second != source.integer;
  HkxValue converted;
  converted.kind = HkxValue::Kind::Integer;
  converted.integer = found->second;
  return converted;
}

void validate_target_references(const HkxValue& value, std::uint64_t owner, const std::string& member,
                                const HkxSemanticDocument& target, Pass& pass) {
  switch (value.kind) {
    case HkxValue::Kind::Reference:
      if (value.target && !target.objects.contains(*value.target)) {
        ++pass.report.dropped_references;
        note(pass, HkxDiagnosticLevel::Error, owner, member,
             "converted reference targets missing object " + std::to_string(*value.target));
      }
      return;
    case HkxValue::Kind::Array:
      for (std::size_t at = 0; at < value.items.size(); ++at) {
        validate_target_references(value.items[at], owner, member + "[" + std::to_string(at) + "]", target, pass);
      }
      return;
    case HkxValue::Kind::Struct:
      for (std::size_t at = 0; at < value.items.size(); ++at) {
        const std::string name = at < value.names.size() ? value.names[at] : std::string{};
        validate_target_references(value.items[at], owner, member + "." + name, target, pass);
      }
      return;
    default:
      return;
  }
}

void convert_object(std::uint64_t id, const HkxSemanticObject& object, const Resolved& resolved_rule,
                    HkxSemanticDocument& target, Pass& pass) {
  const HkxTypeRule& rule = *resolved_rule.rule;
  HkxSemanticObject& converted = target.objects[id];
  converted.id = id;
  converted.type_name = resolved_rule.target_type;
  bool patched = object.type_name != converted.type_name;
  const std::size_t references_before = pass.report.dropped_references;

  for (const auto& [source_member, source_value] : object.members) {
    if (rule.dropped.contains(source_member)) {
      ++pass.report.dropped_fields;
      patched = true;
      note(pass, HkxDiagnosticLevel::Warning, id, source_member, "field was explicitly dropped by the conversion rule");
      continue;
    }
    std::string target_member = source_member;
    if (const auto renamed = rule.renamed.find(source_member); renamed != rule.renamed.end()) {
      target_member = renamed->second;
      patched = true;
    }
    HkxValue value = clone_value(source_value, id, source_member, pass);
    if (const auto mapping = rule.enums.find(source_member); mapping != rule.enums.end()) {
      bool enum_patched = false;
      value = convert_enum(source_value, mapping->second, id, source_member, pass, enum_patched);
      patched = patched || enum_patched;
    }
    if (converted.members.contains(target_member)) {
      note(pass, HkxDiagnosticLevel::Error, id, target_member,
           source_member + " maps onto " + target_member + ", which this object already wrote; the later value was discarded");
      patched = true;
      continue;
    }
    converted.members.emplace(std::move(target_member), std::move(value));
  }

  for (const auto& [member, value] : rule.defaults) {
    if (converted.members.contains(member)) continue;
    converted.members.emplace(member, clone_value(value, id, member, pass));
    ++pass.report.defaulted_fields;
    patched = true;
  }

  if (rule.special_converter && rule.special_converter(object, converted, pass.diagnostics)) {
    patched = true;
  }
  if (pass.report.dropped_references != references_before) patched = true;
  if (patched) {
    ++pass.report.patched_objects;
  } else {
    ++pass.report.exact_objects;
  }
}

}

HkxConvertStatus convert_document(const HkxSemanticDocument& source, const HkxConversionMap& map,
                                  HkxConversionResult& out) {
  out = HkxConversionResult{};
  if (map.evidence.empty()) {
    out.diagnostics.push_back({HkxDiagnosticLevel::Error, 0, "",
                               "the mapping names no evidence it was verified against, so it is not applied"});
    return HkxConvertStatus::UnverifiedMapping;
  }
  if (const auto reason = invalid_map_reason(map)) {
    out.diagnostics.push_back({HkxDiagnosticLevel::Error, 0, "", "invalid mapping: " + *reason});
    return HkxConvertStatus::InvalidMap;
  }

  HkxConversionReport& report = out.report;
  std::vector<HkxConversionDiagnostic>& diagnostics = out.diagnostics;
  std::map<std::uint64_t, Resolved> resolved;
  std::set<std::uint64_t> supported;
  for (const auto& [id, object] : source.objects) {
    auto rule = resolve(map, object.type_name);
    if (!rule) {
      ++report.unsupported_objects;
      diagnostics.push_back({HkxDiagnosticLevel::Error, id, "", "no conversion rule exists for " + object.type_name});
      continue;
    }
    supported.insert(id);
    resolved.emplace(id, std::move(*rule));
  }

  HkxSemanticDocument target;
  Pass pass{supported, report, diagnostics};
  for (const auto& [id, object] : source.objects) {
    const auto found = resolved.find(id);
    if (found == resolved.end()) continue;
    convert_object(id, object, found->second, target, pass);
  }

  for (const auto& [id, converted] : target.objects) {
    if (find_layout(converted.type_name) == nullptr) {
      note(pass, HkxDiagnosticLevel::Error, id, "", "target type " + converted.type_name + " has no verified layout");
    }
    for (const auto& [member, value] : converted.members) {
      validate_target_references(value, id, member, target, pass);
    }
  }

  if (source.root) {
    if (target.objects.contains(*source.root)) {
      target.root = source.root;
    } else {
      note(pass, HkxDiagnosticLevel::Error, *source.root, "",
           "the source root object is unsupported, so the converted document has no root");
    }
  }

  const bool refused = std::any_of(diagnostics.begin(), diagnostics.end(), [](const HkxConversionDiagnostic& diagnostic) {
    return diagnostic.level == HkxDiagnosticLevel::Error;
  });
  if (refused) return HkxConvertStatus::Refused;
  out.document = std::move(target);
  return HkxConvertStatus::Ok;
}

std::string_view convert_status_name(HkxConvertStatus status) {
  switch (status) {
    case HkxConvertStatus::Ok:
      return "ok";
    case HkxConvertStatus::UnverifiedMapping:
      return "unverified-mapping";
    case HkxConvertStatus::InvalidMap:
      return "invalid-map";
    case HkxConvertStatus::Refused:
      return "refused";
  }
  return "unknown";
}

std::string render_conversion_report(const HkxConversionMap& map, HkxConvertStatus status,
                                     const HkxConversionResult& result) {
  const HkxConversionReport& report = result.report;
  std::string text = "conversion " + map.source_version + " -> " + map.target_version + " status " +
                     std::string(convert_status_name(status)) + "\n";
  text += "objects exact " + std::to_string(report.exact_objects) + " patched " + std::to_string(report.patched_objects) +
          " unsupported " + std::to_string(report.unsupported_objects) + "\n";
  text += "fields defaulted " + std::to_string(report.defaulted_fields) + " dropped " +
          std::to_string(report.dropped_fields) + " enum_mapped " + std::to_string(report.enum_mapped_fields) +
          " enum_unsupported " + std::to_string(report.unsupported_enum_values) + "\n";
  text += "references dropped " + std::to_string(report.dropped_references) + "\n";
  for (const HkxConversionDiagnostic& diagnostic : result.diagnostics) {
    const char* level = diagnostic.level == HkxDiagnosticLevel::Error     ? "error"
                        : diagnostic.level == HkxDiagnosticLevel::Warning ? "warning"
                                                                          : "info";
    text += std::string(level) + " object " + std::to_string(diagnostic.object_id) + " member " +
            (diagnostic.member.empty() ? std::string{"-"} : diagnostic.member) + ": " + diagnostic.message + "\n";
  }
  return text;
}

}

// --- convert_packfile.cpp ---
namespace fo4::hkx {
namespace {

constexpr std::size_t kProbeWindow = 96;

bool version_byte(std::byte value) {
  const auto c = static_cast<unsigned char>(value);
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '.' || c == '-';
}

std::vector<HkxConversionMap> build_maps() {
  HkxConversionMap same;
  same.source_version = "hk_2014.1.0-r1";
  same.target_version = "hk_2014.1.0-r1";
  same.evidence =
      "same-version identity: decode_document and emit_document return the committed vanilla fixtures byte for byte "
      "(HkxDecodeReal); no field differs, so nothing is converted";
  for (const HkxDecodeClass& entry : decode_classes()) same.identity.insert(std::string(entry.name));
  std::vector<HkxConversionMap> maps;
  maps.push_back(std::move(same));
  return maps;
}

std::string show(const HkxValue& value) {
  switch (value.kind) {
    case HkxValue::Kind::Null:
      return "null";
    case HkxValue::Kind::Bool:
      return value.boolean ? "true" : "false";
    case HkxValue::Kind::Integer:
      return std::to_string(value.integer);
    case HkxValue::Kind::Real: {
      char text[40];
      std::snprintf(text, sizeof text, "%.9g", value.real);
      return text;
    }
    case HkxValue::Kind::String:
      return "\"" + value.text + "\"";
    case HkxValue::Kind::Reference:
      return value.target ? "object " + std::to_string(*value.target) : std::string("null");
    case HkxValue::Kind::Array:
      return "array of " + std::to_string(value.items.size());
    case HkxValue::Kind::Struct:
      return "struct of " + std::to_string(value.items.size());
  }
  return {};
}

bool same_scalar(const HkxValue& left, const HkxValue& right) {
  switch (left.kind) {
    case HkxValue::Kind::Bool:
      return left.boolean == right.boolean;
    case HkxValue::Kind::Integer:
      return left.integer == right.integer;
    case HkxValue::Kind::Real:
      return std::bit_cast<std::uint64_t>(left.real) == std::bit_cast<std::uint64_t>(right.real);
    case HkxValue::Kind::String:
      return left.text == right.text;
    case HkxValue::Kind::Reference:
      return left.target == right.target;
    default:
      return true;
  }
}

struct Sink {
  HkxPackfileConversion& out;
  std::uint64_t object;
  const std::string& class_name;

  void add(const std::string& member, std::string before, std::string after) const {
    ++out.changed_total;
    if (out.changes.size() < HkxPackfileConversion::kMaxChanges) {
      out.changes.push_back({object, class_name, member, std::move(before), std::move(after)});
    }
  }
};

void diff_value(const Sink& sink, const std::string& member, const HkxValue* before, const HkxValue* after) {
  if (before == nullptr || after == nullptr) {
    sink.add(member, before ? show(*before) : std::string("absent"), after ? show(*after) : std::string("absent"));
    return;
  }
  const bool composite = before->kind == HkxValue::Kind::Array || before->kind == HkxValue::Kind::Struct;
  if (before->kind != after->kind || (composite && (before->items.size() != after->items.size() || before->names != after->names))) {
    sink.add(member, show(*before), show(*after));
    return;
  }
  if (!composite) {
    if (!same_scalar(*before, *after)) sink.add(member, show(*before), show(*after));
    return;
  }
  for (std::size_t at = 0; at < before->items.size(); ++at) {
    const std::string child = before->kind == HkxValue::Kind::Struct ? member + "." + before->names[at]
                                                                      : member + "[" + std::to_string(at) + "]";
    diff_value(sink, child, &before->items[at], &after->items[at]);
  }
}

void diff_documents(const HkxSemanticDocument& source, const HkxSemanticDocument& target, HkxPackfileConversion& out) {
  for (const auto& [id, before] : source.objects) {
    const Sink sink{out, id, before.type_name};
    const auto found = target.objects.find(id);
    if (found == target.objects.end()) {
      sink.add("", "object", "absent");
      continue;
    }
    const HkxSemanticObject& after = found->second;
    if (before.type_name != after.type_name) sink.add("", before.type_name, after.type_name);
    for (const auto& [name, value] : before.members) {
      const auto match = after.members.find(name);
      diff_value(sink, name, &value, match == after.members.end() ? nullptr : &match->second);
    }
    for (const auto& [name, value] : after.members) {
      if (!before.members.contains(name)) diff_value(sink, name, nullptr, &value);
    }
  }
}

void collect_targets(const HkxValue& value, const HkxSemanticDocument& document, std::set<std::uint64_t>& out) {
  if (value.kind == HkxValue::Kind::Reference && value.target && !document.objects.contains(*value.target)) {
    out.insert(*value.target);
  }
  for (const HkxValue& item : value.items) collect_targets(item, document, out);
}

std::string opaque_targets(const HkxSemanticDocument& document, const HkxPackfile& packfile) {
  std::set<std::uint64_t> targets;
  for (const auto& object : document.objects) {
    for (const auto& member : object.second.members) collect_targets(member.second, document, targets);
  }
  std::set<std::string> names;
  for (const HkxObjectView& view : packfile.objects) {
    if (targets.contains(view.offset)) names.insert(std::string(view.class_name));
  }
  std::string text;
  for (const std::string& name : names) text += (text.empty() ? "" : ", ") + name;
  return text;
}

std::string block_text(const HkxBlock& block) {
  std::string text = block.class_name;
  if (!block.member.empty()) text += (text.empty() ? "" : " ") + block.member;
  if (!text.empty()) text += ": ";
  return text + block.reason;
}

bool same_structure(const HkxRelayoutResult& a, const HkxRelayoutResult& b) {
  return a.block_count == b.block_count && a.local_fixups == b.local_fixups && a.global_fixups == b.global_fixups &&
         a.virtual_fixups == b.virtual_fixups && a.object_count == b.object_count && a.classes == b.classes;
}

using Restore = std::map<std::uint64_t, std::uint64_t>;

Restore restore_of(const HkxRelayoutResult& first, const HkxRelayoutResult& second) {
  const std::map<std::uint32_t, std::uint32_t> second_moves(second.object_moves.begin(), second.object_moves.end());
  Restore restore;
  for (const auto& [from, middle] : first.object_moves) {
    const auto found = second_moves.find(middle);
    if (found != second_moves.end()) restore[found->second] = from;
  }
  return restore;
}

std::uint64_t restored_id(std::uint64_t id, const Restore& restore) {
  const auto found = restore.find(id);
  return found == restore.end() ? id : found->second;
}

void restore_targets(HkxValue& value, const Restore& restore) {
  if (value.kind == HkxValue::Kind::Reference && value.target) value.target = restored_id(*value.target, restore);
  for (HkxValue& item : value.items) restore_targets(item, restore);
}

HkxSemanticDocument restored(const HkxSemanticDocument& document, const Restore& restore) {
  HkxSemanticDocument out;
  if (document.root) out.root = restored_id(*document.root, restore);
  for (const auto& [id, object] : document.objects) {
    HkxSemanticObject copy = object;
    copy.id = restored_id(id, restore);
    for (auto& member : copy.members) restore_targets(member.second, restore);
    out.objects.emplace(copy.id, std::move(copy));
  }
  return out;
}

std::string round_trip_failure(std::span<const std::byte> eight, const HkxRelayoutResult* widened_source) {
  const HkxRelayoutResult four = relayout_packfile(eight, 4);
  if (!four.ok) return "the 4-byte form cannot be produced: " + four.reason;
  const std::string cross = verify_narrow_layout_crosscheck(eight, four.bytes, four.object_moves);
  if (!cross.empty()) return "the 4-byte layout cross-check failed: " + cross;
  const HkxRelayoutResult back = relayout_packfile(four.bytes, 8);
  if (!back.ok) return "the 4-byte form cannot be read back: " + back.reason;
  if (!same_structure(four, back)) return "the 4-byte form does not read back as the same blocks, fixups and classes";
  if (widened_source != nullptr && !same_structure(*widened_source, back)) {
    return "the 4-byte source does not narrow back to the same blocks, fixups and classes after widening";
  }
  HkxDecodeOptions options;
  options.opaque_unlisted = true;
  const HkxDecodeResult before = decode_document(eight, options);
  if (before.status != HkxDecodeStatus::Ok) return "the 8-byte form does not decode: " + block_text(before.block);
  const HkxDecodeResult after = decode_document(back.bytes, options);
  if (after.status != HkxDecodeStatus::Ok) return "the round-tripped 8-byte form does not decode: " + block_text(after.block);
  const HkxSemanticDocument aligned = restored(after.document, restore_of(four, back));
  HkxPackfileConversion compare;
  diff_documents(before.document, aligned, compare);
  if (compare.changed_total != 0 || before.document.objects.size() != aligned.objects.size()) {
    return "the round trip through 4-byte pointers changed " + std::to_string(compare.changed_total) + " decoded fields";
  }
  return {};
}

}

std::optional<HkxHeaderVersion> probe_havok_version(std::span<const std::byte> bytes) {
  const std::size_t limit = std::min(bytes.size(), kProbeWindow);
  for (std::size_t at = 0; at + 3 < limit; ++at) {
    if (static_cast<unsigned char>(bytes[at]) != 'h' || static_cast<unsigned char>(bytes[at + 1]) != 'k' ||
        static_cast<unsigned char>(bytes[at + 2]) != '_') {
      continue;
    }
    std::size_t end = at + 3;
    bool digit = false;
    while (end < limit && version_byte(bytes[end])) {
      const auto c = static_cast<unsigned char>(bytes[end]);
      if (c >= '0' && c <= '9') digit = true;
      ++end;
    }
    if (!digit || end <= at + 3) continue;
    if (end == limit && limit < bytes.size() && version_byte(bytes[limit])) return std::nullopt;
    HkxHeaderVersion found;
    found.offset = at;
    for (std::size_t i = at; i < end; ++i) found.version.push_back(static_cast<char>(bytes[i]));
    return found;
  }
  return std::nullopt;
}

std::string_view packfile_convert_status_name(HkxPackfileConvertStatus status) {
  switch (status) {
    case HkxPackfileConvertStatus::Ok:
      return "ok";
    case HkxPackfileConvertStatus::Unreadable:
      return "unreadable";
    case HkxPackfileConvertStatus::UnknownVersion:
      return "unknown-version";
    case HkxPackfileConvertStatus::UnsupportedPair:
      return "unsupported-pair";
    case HkxPackfileConvertStatus::DecodeRefused:
      return "decode-refused";
    case HkxPackfileConvertStatus::ConversionRefused:
      return "conversion-refused";
    case HkxPackfileConvertStatus::EmitRefused:
      return "emit-refused";
  }
  return "unknown";
}

const std::vector<HkxConversionMap>& verified_conversion_maps() {
  static const std::vector<HkxConversionMap> maps = build_maps();
  return maps;
}

HkxPackfileConversion convert_packfile(std::span<const std::byte> bytes, std::string_view target_version,
                                       std::span<const HkxConversionMap> maps) {
  HkxPackfileConversion out;
  out.target_version = std::string(target_version);

  HkxPackfile packfile;
  if (read_packfile(bytes, packfile) != HkxStatus::Ok) {
    out.status = HkxPackfileConvertStatus::Unreadable;
    out.reason = describe_packfile_refusal(bytes);
    if (out.reason.empty()) out.reason = "the packfile structure is not valid";
    return out;
  }
  const auto version = probe_havok_version(bytes);
  if (!version) {
    out.status = HkxPackfileConvertStatus::UnknownVersion;
    out.reason = "the header names no hk_ version within its first 96 bytes";
    return out;
  }
  out.source_version = version->version;

  const auto chosen = std::find_if(maps.begin(), maps.end(), [&](const HkxConversionMap& map) {
    return map.source_version == out.source_version && map.target_version == target_version;
  });
  if (chosen == maps.end()) {
    out.status = HkxPackfileConvertStatus::UnsupportedPair;
    out.reason = "no verified conversion from " + out.source_version + " to " + out.target_version + "; supported:";
    for (const HkxConversionMap& map : maps) out.reason += " " + map.source_version + " -> " + map.target_version + ";";
    return out;
  }
  out.evidence = chosen->evidence;
  out.same_version = chosen->source_version == chosen->target_version;

  HkxDecodeOptions options;
  options.opaque_unlisted = true;
  HkxDecodeResult decoded = decode_document(bytes, options);
  if (decoded.status != HkxDecodeStatus::Ok) {
    out.status = decoded.status == HkxDecodeStatus::Unreadable ? HkxPackfileConvertStatus::Unreadable
                                                               : HkxPackfileConvertStatus::DecodeRefused;
    out.block = decoded.block;
    out.reason = block_text(decoded.block);
    return out;
  }
  out.opaque_classes = std::move(decoded.opaque_classes);
  out.object_count = decoded.document.objects.size();

  HkxConversionResult converted;
  const HkxConvertStatus converted_status = convert_document(decoded.document, *chosen, converted);
  out.report = converted.report;
  out.diagnostics = converted.diagnostics;
  if (converted_status != HkxConvertStatus::Ok) {
    out.status = HkxPackfileConvertStatus::ConversionRefused;
    out.reason = std::string(convert_status_name(converted_status));
    const auto error = std::find_if(out.diagnostics.begin(), out.diagnostics.end(), [](const HkxConversionDiagnostic& item) {
      return item.level == HkxDiagnosticLevel::Error;
    });
    if (error != out.diagnostics.end()) out.reason += ": " + error->message;
    if (out.report.dropped_references > 0) {
      const std::string names = opaque_targets(decoded.document, packfile);
      if (!names.empty()) out.reason += "; the unreachable objects are of classes this build leaves opaque: " + names;
    }
    return out;
  }
  diff_documents(decoded.document, converted.document, out);

  if (!out.same_version) {
    out.status = HkxPackfileConvertStatus::EmitRefused;
    out.reason = "the writer rewrites scalar values only and cannot restamp or re-lay a packfile for " + out.target_version;
    return out;
  }
  HkxEmitResult emitted = emit_document(bytes, converted.document, options);
  if (emitted.status != HkxDecodeStatus::Ok) {
    out.status = HkxPackfileConvertStatus::EmitRefused;
    out.block = emitted.block;
    out.reason = block_text(emitted.block);
    return out;
  }
  out.bytes = std::move(emitted.bytes);
  return out;
}

HkxPackfileConversion convert_packfile(std::span<const std::byte> bytes, std::string_view target_version) {
  return convert_packfile(bytes, target_version, verified_conversion_maps());
}

HkxPackfileConversion convert_packfile_pointer_size(std::span<const std::byte> bytes, std::uint8_t target_pointer_size) {
  HkxPackfileConversion out;
  out.target_pointer_size = target_pointer_size;
  out.same_version = true;
  const auto width = packfile_pointer_size(bytes);
  if (!width) {
    out.status = HkxPackfileConvertStatus::Unreadable;
    out.reason = "the file is not a version 11 packfile with a 4 or 8 byte pointer";
    return out;
  }
  out.source_pointer_size = *width;
  const auto version = probe_havok_version(bytes);
  if (!version) {
    out.status = HkxPackfileConvertStatus::UnknownVersion;
    out.reason = "the header names no hk_ version within its first 96 bytes";
    return out;
  }
  out.source_version = version->version;
  out.target_version = version->version;
  if (version->version != "hk_2014.1.0-r1") {
    out.status = HkxPackfileConvertStatus::UnsupportedPair;
    out.reason = "pointer re-layout is supported for hk_2014.1.0-r1 only, not " + version->version;
    return out;
  }
  out.evidence =
      "pointer re-layout of the decode-table document classes (BGS PackfileConverter port); the 4-byte layout is derived by the BGS "
      "LayoutWalker rule and is unverified, not measured on a real 32-bit file, "
      "so the proof does not claim agreement with real 32-bit Havok binaries; before the 8 to 4 to 8 round trip the cross-check compares each narrowed scalar at the decode-table 8-byte offset against the hand oracle "
      "4-byte offset in relayout_layout_oracle.cpp, not relayout_widths.generated.cpp, and refuses when the generated table disagrees with that oracle, so a wrong generated offset or a shifted narrowed payload fails even when both relayout passes share the table; "
      "HkxRelayoutLayout.ClassLayoutsMatchHandWrittenHavok2014Layouts pins oracle against generated; a wrong derivation rule shared with the oracle would not; then the 8-byte form is decoded; a widened 4-byte source is checked by that cross-check, block and fixup counts, and its field values are not decoded";

  HkxRelayoutResult relaid = relayout_packfile(bytes, target_pointer_size);
  if (!relaid.ok) {
    out.status = HkxPackfileConvertStatus::ConversionRefused;
    out.reason = relaid.reason;
    return out;
  }
  out.relaid_out = !relaid.unchanged;
  out.relayout_blocks = relaid.block_count;
  out.object_count = relaid.object_count;
  out.relayout_classes = relaid.classes;
  if (!relaid.unchanged) {
    const std::span<const std::byte> eight = *width == 8 ? bytes : std::span<const std::byte>(relaid.bytes);
    const std::string failure = round_trip_failure(eight, *width == 4 ? &relaid : nullptr);
    if (!failure.empty()) {
      out.status = HkxPackfileConvertStatus::ConversionRefused;
      out.reason = failure;
      return out;
    }
    out.derived_table_consistency_checked = true;
    out.fields_compared = *width == 8;
    out.narrow_layout_measured = false;
  }
  out.bytes = std::move(relaid.bytes);
  return out;
}

}
