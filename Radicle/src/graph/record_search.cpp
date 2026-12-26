#include "fo4/graph/record_search.hpp"
#include "fo4/checks/conflict_kind.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"
#include <algorithm>
#include <cstdint>
#include <exception>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <regex>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include "fo4/schema/field_address.hpp"
#include <cstddef>
#include <span>

namespace fo4 {
namespace {

using LinkMap = std::map<FormKey, std::vector<FormKey>>;

const auto k_full = Signature::from_string("FULL");
const auto k_cell = Signature::from_string("CELL");
const auto k_wrld = Signature::from_string("WRLD");
const auto k_dial = Signature::from_string("DIAL");
const auto k_info = Signature::from_string("INFO");
const auto k_qust = Signature::from_string("QUST");

bool is_cell_child_signature(Signature sig) noexcept {
  const auto view = sig.view();
  return view == "REFR" || view == "ACHR" || view == "PGRE" || view == "PHZD" || view == "PMIS" ||
         view == "PARW" || view == "PBAR" || view == "PBEA" || view == "PCON" || view == "PFLA" ||
         view == "NAVM" || view == "LAND";
}

bool group_can_contain_any(const Group& group, std::span<const Signature> signatures) noexcept {
  if (signatures.empty()) return true;
  if (group.header.group_type == 0) {
    const auto top = group.header.top_label();
    return std::any_of(signatures.begin(), signatures.end(), [top](Signature sig) {
      if (sig == top) return true;
      if (top == k_wrld) return sig == k_cell || is_cell_child_signature(sig);
      if (top == k_cell) return is_cell_child_signature(sig);
      if (top == k_dial) return sig == k_info;
      if (top == k_qust) return sig == k_dial || sig == k_info;
      return false;
    });
  }
  if (group.header.group_type == 6 || group.header.group_type == 8 ||
      group.header.group_type == 9 || group.header.group_type == 10) {
    return std::any_of(signatures.begin(), signatures.end(),
                       [](Signature sig) { return sig != k_cell && sig != k_wrld; });
  }
  if (group.header.group_type == 1) {
    return std::any_of(signatures.begin(), signatures.end(), [](Signature sig) { return sig != k_wrld; });
  }
  return true;
}

template <class Visitor>
bool visit_matching_group(const Group& group, std::span<const Signature> signatures, Visitor&& visit) {
  if (!group_can_contain_any(group, signatures)) return true;
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (!visit(*record)) return false;
    } else if (!visit_matching_group(std::get<Group>(child), signatures, visit)) {
      return false;
    }
  }
  return true;
}

struct FormIdFilter {
  enum class Mode { exact_key, local, load_order };
  Mode mode{Mode::local};
  FormKey key;
  std::uint32_t local{0};
  std::uint32_t raw{0};
};

char ascii_lower(char ch) noexcept {
  return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
}

bool contains_insensitive(std::string_view value, std::string_view needle) {
  if (needle.empty()) return true;
  return std::search(value.begin(), value.end(), needle.begin(), needle.end(),
                     [](char a, char b) { return ascii_lower(a) == ascii_lower(b); }) != value.end();
}

std::optional<std::uint32_t> parse_hex_digits(std::string_view digits) {
  if (digits.empty() || digits.size() > 8) return std::nullopt;
  std::uint32_t value = 0;
  for (const char ch : digits) {
    std::uint32_t digit = 0;
    if (ch >= '0' && ch <= '9') {
      digit = static_cast<std::uint32_t>(ch - '0');
    } else if (ch >= 'a' && ch <= 'f') {
      digit = static_cast<std::uint32_t>(ch - 'a' + 10);
    } else if (ch >= 'A' && ch <= 'F') {
      digit = static_cast<std::uint32_t>(ch - 'A' + 10);
    } else {
      return std::nullopt;
    }
    value = (value << 4) | digit;
  }
  return value;
}

FormIdFilter parse_form_id_filter(std::string_view text) {
  FormIdFilter filter;
  if (text.find(':') != std::string_view::npos) {
    try {
      filter.mode = FormIdFilter::Mode::exact_key;
      filter.key = FormKey::parse(text);
    } catch (const std::exception& error) {
      throw std::invalid_argument(std::string("form_id is not a valid FormKey: ") + error.what());
    }
    return filter;
  }

  auto digits = text;
  if (digits.size() >= 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
    digits.remove_prefix(2);
  }
  const auto value = parse_hex_digits(digits);
  if (!value) {
    throw std::invalid_argument("form_id must be hex digits, a load-order form ID or a FormKey");
  }
  if (digits.size() == 8) {
    filter.mode = FormIdFilter::Mode::load_order;
    filter.raw = *value;
    return filter;
  }
  if (digits.size() > 6) {
    throw std::invalid_argument("form_id must be six hex digits, eight load-order digits or a FormKey");
  }
  filter.mode = FormIdFilter::Mode::local;
  filter.local = *value;
  return filter;
}

bool resolve_load_order_key(FormIdFilter& filter, std::span<const Plugin* const> load_order) {
  try {
    filter.key = resolve_runtime_form_id(RawFormId{filter.raw}, build_runtime_form_id_context(load_order));
    return true;
  } catch (const FormIdError&) {
    return false;
  }
}

bool form_id_matches(const FormIdFilter& filter, const FormKey& key) {
  switch (filter.mode) {
    case FormIdFilter::Mode::exact_key:
    case FormIdFilter::Mode::load_order:
      return key == filter.key;
    case FormIdFilter::Mode::local:
      return (key.local().value() & 0x00FFFFFFu) == filter.local;
  }
  return false;
}

constexpr std::size_t k_max_editor_id_pattern = 128;

bool glob_matches(std::string_view pattern, std::string_view text) {
  constexpr auto none = std::string_view::npos;
  std::size_t p = 0;
  std::size_t t = 0;
  std::size_t star = none;
  std::size_t resume = 0;
  while (t < text.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      resume = t;
    } else if (p < pattern.size() && (pattern[p] == '?' || ascii_lower(pattern[p]) == ascii_lower(text[t]))) {
      ++p;
      ++t;
    } else if (star != none) {
      p = star + 1;
      t = ++resume;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') ++p;
  return p == pattern.size();
}

std::string editor_id_text(const Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_edid || sub.data.empty()) continue;
    const auto* begin = reinterpret_cast<const char*>(sub.data.data());
    const auto* end = begin + sub.data.size();
    const auto* nul = std::find(begin, end, '\0');
    return text::windows1252_to_utf8(std::string_view(begin, nul));
  }
  return {};
}

std::string display_name_text(const Plugin& plugin,
                              std::size_t plugin_index,
                              const Record& record,
                              const LocalizedNameResolver& resolve_name) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_full) continue;
    try {
      const auto value = schema::read_localized_string(plugin, record.header.signature, k_full, sub);
      if (!value.localized()) return text::bytes_to_utf8(value.inline_text());
      if (!resolve_name) return {};
      return resolve_name(plugin_index, *value.id).value_or(std::string{});
    } catch (const std::exception&) {
      return {};
    }
  }
  return {};
}

bool enumeration_name_matches(const schema::ScalarDescriptor& descriptor,
                              std::string_view decoded,
                              std::string_view needle) {
  if (descriptor.presentation != schema::ScalarPresentation::enumeration) return false;
  return std::any_of(descriptor.names.begin(), descriptor.names.end(), [&](const auto& name) {
    return contains_insensitive(name.name, needle) && decoded == std::to_string(name.value);
  });
}

bool scalar_value_matches(const Record& record, bool localized, std::string_view needle) {
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    const auto resolved = schema::resolve_field_slots(record, schema::scalar_field_shape(field.scalar),
                                                      field.scalar.address);
    if (resolved.duplicate || resolved.malformed) continue;
    for (const auto& slot : resolved.slots) {
      if (!slot.valid) continue;
      const auto& payload = record.subrecords[slot.subrecord].data;
      if (localized && field.scalar.storage == schema::ScalarStorage::zstring && payload.size() == 4 &&
          (field.scalar.localized || schema::is_localized_field(field.record, field.scalar.subrecord))) {
        continue;
      }
      try {
        auto decoded =
            schema::decode_scalar(schema::scalar_slot_bytes(payload, slot, field.scalar), field.scalar);
        if (field.scalar.storage == schema::ScalarStorage::zstring ||
            field.scalar.storage == schema::ScalarStorage::fixed_string) {
          decoded = field.scalar.localized || schema::is_localized_field(field.record, field.scalar.subrecord)
                        ? text::bytes_to_utf8(decoded)
                        : text::windows1252_to_utf8(decoded);
        }
        if (contains_insensitive(decoded, needle) || enumeration_name_matches(field.scalar, decoded, needle)) {
          return true;
        }
      } catch (const schema::ScalarError&) {
        continue;
      }
    }
  }
  return false;
}

LinkMap link_targets(const Plugin& plugin) {
  LinkMap out;
  for (const auto& hit : collect_form_links_detailed(plugin).links) out[hit.record].push_back(hit.key);
  return out;
}

bool field_value_matches(const Record& record, bool localized, std::string_view needle, const LinkMap& links) {
  if (!record.undecodable && scalar_value_matches(record, localized, needle)) return true;
  const auto found = links.find(record.form_key);
  if (found == links.end()) return false;
  return std::any_of(found->second.begin(), found->second.end(), [needle](const FormKey& target) {
    return contains_insensitive(target.to_string(), needle);
  });
}

struct Classified {
  ConflictCategory category{ConflictCategory::unknown};
  std::vector<ConflictRole> roles;
};

using ClassifiedCache = std::map<FormKey, Classified>;

const Classified& classified(const ConflictGraph& graph,
                             std::span<const Plugin* const> load_order,
                             std::span<const ConflictPriorityRule> priorities,
                             const FormKey& key,
                             ClassifiedCache& cache) {
  auto found = cache.find(key);
  if (found != cache.end()) return found->second;
  Classified out;
  if (graph.versions(key).size() == 1) {
    out = {ConflictCategory::only_one, {ConflictRole::only_one}};
  } else {
    auto conflict = classify_record_conflict(
        graph, ConflictQuery{load_order, key, ConflictPriority::normal, priorities});
    out = {conflict.category, std::move(conflict.roles)};
  }
  return cache.emplace(key, std::move(out)).first->second;
}

std::optional<ConflictRole> version_role(const ConflictGraph& graph,
                                         std::span<const Plugin* const> load_order,
                                         const FormKey& key,
                                         const Plugin& plugin,
                                         const Classified& conflict) {
  std::size_t index = 0;
  for (const auto& version : graph.versions(key)) {
    const bool loaded = std::any_of(load_order.begin(), load_order.end(), [&](const Plugin* candidate) {
      return candidate != nullptr && candidate->key == version.plugin;
    });
    if (!loaded) continue;
    if (version.plugin == plugin.key) {
      if (index < conflict.roles.size()) return conflict.roles[index];
      return std::nullopt;
    }
    ++index;
  }
  return std::nullopt;
}

bool role_is_itm(ConflictRole role) noexcept {
  return role == ConflictRole::identical_to_master || role == ConflictRole::identical_to_master_wins;
}

constexpr RecordFlags::value_type k_visible_when_distant = 1u << 15;

class OwnerRecords {
public:
  explicit OwnerRecords(std::span<const Plugin* const> load_order) : load_order_(load_order) {}

  const Plugin* owner(const PluginKey& key) const {
    for (const auto* plugin : load_order_) {
      if (plugin != nullptr && plugin->key == key) return plugin;
    }
    return nullptr;
  }

  const Record* find(const FormKey& key) {
    auto cached = indexes_.find(key.owner());
    if (cached == indexes_.end()) {
      const auto* plugin = owner(key.owner());
      cached = indexes_.emplace(key.owner(), plugin ? std::make_unique<RecordIndex>(*plugin) : nullptr).first;
    }
    return cached->second ? cached->second->find(key) : nullptr;
  }

  bool owner_loaded(const PluginKey& key) {
    auto cached = indexes_.find(key);
    if (cached != indexes_.end()) return cached->second != nullptr;
    return owner(key) != nullptr;
  }

private:
  std::span<const Plugin* const> load_order_;
  std::map<PluginKey, std::unique_ptr<RecordIndex>> indexes_;
};

bool is_injected(const Plugin& plugin, const Record& record, OwnerRecords& owners) {
  const auto signature = record.header.signature;
  if (signature == sig_gmst || signature == sig_dfob) return false;
  const auto& key = record.form_key;
  if (key.owner() == plugin.key || !owners.owner_loaded(key.owner())) return false;
  return owners.find(key) == nullptr;
}

std::optional<Signature> base_signature(const Plugin& plugin, const Record& record, OwnerRecords& owners) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_name || sub.data.size() != 4) continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data(), sizeof(raw));
    if (raw == 0) return std::nullopt;
    const auto* base = owners.find(resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(plugin)));
    if (base == nullptr) return std::nullopt;
    return base->header.signature;
  }
  return std::nullopt;
}

bool flags_match(const RecordSearchQuery& query, RecordFlags flags) {
  if (query.persistent && !flags.is_persistent()) return false;
  if (query.initially_disabled && !flags.test(RecordFlags::initially_disabled)) return false;
  return !query.visible_when_distant || flags.test(k_visible_when_distant);
}

bool plugin_selected(const RecordSearchQuery& query, const Plugin& plugin) {
  if (query.plugins.empty()) return true;
  const auto name = plugin.key.filename();
  return std::any_of(query.plugins.begin(), query.plugins.end(),
                     [&](const std::string& wanted) { return text::equals_folded(wanted, name); });
}

}

RecordSearchResult search_records(std::span<const Plugin* const> load_order,
                                  const RecordSearchQuery& query,
                                  const ConflictGraph* graph,
                                  std::span<const ConflictPriorityRule> priorities,
                                  const LocalizedNameResolver& resolve_name) {
  if (query.limit == 0) throw std::invalid_argument("record search limit must be positive");
  const bool needs_roles = !query.conflict_roles.empty() || query.itm;
  if ((!query.conflict_categories.empty() || needs_roles) && graph == nullptr) {
    throw std::invalid_argument("conflict filter requires a conflict graph");
  }

  std::optional<FormIdFilter> form_id;
  if (!query.form_id.empty()) form_id = parse_form_id_filter(query.form_id);
  if (query.editor_id_pattern.size() > k_max_editor_id_pattern) {
    throw std::invalid_argument("editor_id_pattern must be at most 128 bytes");
  }

  std::regex text_regex;
  if (query.text_is_regex && !query.text.empty()) {
    text_regex = std::regex(query.text, std::regex::ECMAScript | std::regex::icase | std::regex::optimize);
  }
  const auto text_matches = [&](std::string_view value) {
    if (!query.text_is_regex) return contains_insensitive(value, query.text);
    return !value.empty() && std::regex_search(value.begin(), value.end(), text_regex);
  };

  RecordSearchResult result;
  if (form_id && form_id->mode == FormIdFilter::Mode::load_order && !resolve_load_order_key(*form_id, load_order)) {
    return result;
  }
  ClassifiedCache cache;
  OwnerRecords owners(load_order);
  std::size_t skipped = 0;
  for (std::size_t index = 0; index < load_order.size(); ++index) {
    if (load_order[index] == nullptr || !plugin_selected(query, *load_order[index])) continue;
    const auto& plugin = *load_order[index];
    const bool localized = plugin.header.tes4_flags.is_localized();
    LinkMap links;
    bool links_built = false;

    const auto visit_record = [&](const Record& record) -> bool {
      if (record.header.signature == sig_tes4 || record.form_key.owner().empty()) return true;
      if (!query.signatures.empty() &&
          std::find(query.signatures.begin(), query.signatures.end(), record.header.signature) ==
              query.signatures.end()) {
        return true;
      }
      if (form_id && !form_id_matches(*form_id, record.form_key)) return true;
      if (!flags_match(query, record.header.flags)) return true;
      if (query.injected && !is_injected(plugin, record, owners)) return true;
      if (!query.base_signatures.empty()) {
        const auto base = base_signature(plugin, record, owners);
        if (!base || std::find(query.base_signatures.begin(), query.base_signatures.end(), *base) ==
                         query.base_signatures.end()) {
          return true;
        }
      }

      const auto type = record.header.signature.to_string();
      const auto editor = editor_id_text(record);
      std::optional<std::string> display_name;
      const auto get_display_name = [&]() -> const std::string& {
        if (!display_name) display_name = display_name_text(plugin, index, record, resolve_name);
        return *display_name;
      };
      if (!query.text.empty() && !text_matches(record.form_key.to_string()) && !text_matches(editor) &&
          !text_matches(type) && !text_matches(get_display_name())) {
        return true;
      }
      if (!contains_insensitive(editor, query.editor_id)) return true;
      if (!query.editor_id_pattern.empty() && !glob_matches(query.editor_id_pattern, editor)) return true;
      if (!query.display_name.empty() && !contains_insensitive(get_display_name(), query.display_name)) return true;
      if (!query.field_value.empty()) {
        if (!links_built) {
          links = link_targets(plugin);
          links_built = true;
        }
        if (!field_value_matches(record, localized, query.field_value, links)) return true;
      }
      const auto record_role = [&]() {
        return version_role(*graph, load_order, record.form_key, plugin,
                            classified(*graph, load_order, priorities, record.form_key, cache));
      };
      if (!query.conflict_categories.empty()) {
        const auto category = classified(*graph, load_order, priorities, record.form_key, cache).category;
        if (std::find(query.conflict_categories.begin(), query.conflict_categories.end(), category) ==
            query.conflict_categories.end()) {
          return true;
        }
      }
      if (!query.conflict_roles.empty()) {
        const auto role = record_role();
        if (!role || std::find(query.conflict_roles.begin(), query.conflict_roles.end(), *role) ==
                         query.conflict_roles.end()) {
          return true;
        }
      }
      if (query.deleted || query.itm) {
        const bool is_deleted = query.deleted && record.header.flags.is_deleted();
        if (!is_deleted) {
          std::optional<ConflictRole> role;
          if (query.itm) role = record_role();
          if (!role || !role_is_itm(*role)) return true;
        }
      }

      if (skipped < query.offset) {
        ++skipped;
        return true;
      }
      if (result.hits.size() == query.limit) {
        result.truncated = true;
        return false;
      }
      result.hits.push_back(RecordSearchHit{.key = record.form_key,
                                            .signature = record.header.signature,
                                            .editor_id = editor,
                                            .plugin_index = index,
                                            .display_name = get_display_name()});
      return true;
    };

    for (const auto& group : plugin.groups) {
      if (!visit_matching_group(group, query.signatures, visit_record)) return result;
    }
  }
  return result;
}

}

namespace fo4 {
namespace {

constexpr char k_hex_digits[] = "0123456789abcdef";

void append_json_string(std::string& out, std::string_view text) {
  const auto converted = text::bytes_to_utf8(text);
  out += '"';
  for (const char ch : converted) {
    const auto byte = static_cast<unsigned char>(ch);
    switch (ch) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (byte < 0x20) {
          out += "\\u00";
          out += k_hex_digits[byte >> 4];
          out += k_hex_digits[byte & 0x0F];
        } else {
          out += ch;
        }
        break;
    }
  }
  out += '"';
}

std::string hex_bytes(std::span<const std::byte> data) {
  std::string out;
  out.reserve(data.size() * 2);
  for (const auto byte : data) {
    const auto value = static_cast<unsigned char>(byte);
    out += k_hex_digits[value >> 4];
    out += k_hex_digits[value & 0x0F];
  }
  return out;
}

std::string raw_editor_id_text(const Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != sig_edid || sub.data.empty()) continue;
    const auto* begin = reinterpret_cast<const char*>(sub.data.data());
    const auto* end = begin + sub.data.size();
    const auto* nul = std::find(begin, end, '\0');
    return std::string(begin, nul);
  }
  return {};
}

std::string scalar_field_json(std::string_view name, std::string_view path, std::string_view value,
                              std::size_t slot) {
  std::string out = "{\"name\":";
  append_json_string(out, name);
  out += ",\"path\":";
  append_json_string(out, path);
  out += ",\"value\":";
  append_json_string(out, value);
  out += ",\"slot\":" + std::to_string(slot);
  out += '}';
  return out;
}

std::string localized_field_json(Signature record, Signature subrecord, const schema::LocalizedString& value) {
  std::string out = "{\"name\":";
  append_json_string(out, subrecord.to_string());
  out += ",\"path\":";
  append_json_string(out, record.to_string() + "\\" + subrecord.to_string());
  out += ",\"value\":";
  append_json_string(out, value.inline_text());
  if (value.id) out += ",\"stringId\":" + std::to_string(*value.id);
  out += '}';
  return out;
}

std::vector<std::vector<std::string>> scalar_rows(const Record& record, bool local_slots) {
  std::vector<std::vector<std::string>> rows(record.subrecords.size());
  if (record.undecodable) return rows;
  const auto signature = record.header.signature;
  for (const auto& field : schema::scalar_fields(signature)) {
    if (schema::is_localized_field(signature, field.scalar.subrecord)) continue;
    const auto resolved =
        schema::resolve_field_slots(record, schema::scalar_field_shape(field.scalar), field.scalar.address);
    if (resolved.duplicate || resolved.malformed) continue;
    std::size_t first = 0;
    for (std::size_t slot_index = 0; slot_index < resolved.slots.size(); ++slot_index) {
      const auto& slot = resolved.slots[slot_index];
      if (slot.subrecord != resolved.slots[first].subrecord) first = slot_index;
      if (!slot.valid) continue;
      const auto& payload = record.subrecords[slot.subrecord].data;
      try {
        const auto bytes = schema::scalar_slot_bytes(payload, slot, field.scalar);
        if (bytes.empty()) continue;
        const auto decoded = schema::decode_scalar(bytes, field.scalar);
        rows[slot.subrecord].push_back(
            scalar_field_json(field.scalar.field_name, field.path, decoded,
                              local_slots ? slot_index - first : slot_index));
      } catch (const schema::ScalarError&) {
        continue;
      }
    }
  }
  return rows;
}

}

std::string record_to_json(const Plugin& plugin, const FormKey& key, const RecordJsonOptions& options) {
  const auto* found = find_record(plugin, key);
  if (found == nullptr) throw std::out_of_range("record is not in plugin: " + key.to_string());
  const auto& record = *found;
  const auto rows = scalar_rows(record, options.local_slots);

  std::string out = "{\"formKey\":";
  append_json_string(out, record.form_key.to_string());
  out += ",\"signature\":";
  append_json_string(out, record.header.signature.to_string());
  out += ",\"flags\":" + std::to_string(record.header.flags.value());
  out += ",\"editorId\":";
  append_json_string(out, raw_editor_id_text(record));
  out += ",\"undecodable\":";
  out += record.undecodable ? "true" : "false";
  out += ",\"subrecords\":[";

  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    const auto& sub = record.subrecords[index];
    if (index != 0) out += ',';
    out += "{\"sig\":";
    append_json_string(out, sub.signature.to_string());

    std::optional<schema::LocalizedString> localized;
    if (schema::is_localized_field(record.header.signature, sub.signature)) {
      try {
        localized = schema::read_localized_string(plugin, record.header.signature, sub.signature, sub);
      } catch (const std::exception&) {
        localized.reset();
      }
    }
    std::vector<std::string> fields = rows[index];
    if (localized) fields = {localized_field_json(record.header.signature, sub.signature, *localized)};

    out += ",\"fields\":[";
    for (std::size_t field = 0; field < fields.size(); ++field) {
      if (field != 0) out += ',';
      out += fields[field];
    }
    out += ']';
    if (fields.empty() && options.include_raw) {
      out += ",\"raw\":\"" + hex_bytes(sub.data) + "\"";
    }
    out += '}';
  }
  out += "]}";
  return out;
}

}
