#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "c_api_condition_json.hpp"

#include "fo4/schema/condition_functions.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>

namespace {

using nlohmann::json;
using radicle_c_condition::lower;

constexpr std::string_view k_keys[] = {"function", "operator", "param1", "param2", "value", "compareGlobal",
                                       "runOn", "reference", "flags", "cis1", "cis2", "_native", "_edited"};
constexpr std::size_t k_editable_keys = 11;
constexpr std::int64_t k_param_min = std::numeric_limits<std::int32_t>::min();
constexpr std::int64_t k_param_max = std::numeric_limits<std::uint32_t>::max();
constexpr std::uint32_t k_run_on_reference = 2;

enum class Slot { form, integer, real };

[[noreturn]] void reject(const std::string& message) { throw std::invalid_argument(message); }

std::string hex8(std::uint32_t value) {
  std::ostringstream out;
  out << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << value;
  return out.str();
}

std::string form_text(std::uint32_t raw, const fo4::Plugin& plugin) {
  if (raw != 0) {
    try {
      const auto context = fo4::plugin_form_id_context(plugin);
      const auto text = fo4::resolve_plugin_form_id(fo4::RawFormId{raw}, context).to_string();
      if (!text.empty()) return text;
    } catch (const fo4::FormIdError&) {
      return hex8(raw) + ":";  // unresolvable master index: show the raw ID
    }
  }
  return hex8(raw) + ":";
}

std::string function_name(std::uint16_t index) {
  const auto* function = fo4::schema::condition_function(index);
  return function == nullptr ? std::string{} : std::string{function->name};
}

Slot param_slot(const std::string& function, std::size_t slot, const fo4::CtdaCondition& condition) {
  static constexpr std::string_view k_integers[] = {
      "integer", "string", "alias", "event", "packdata", "queststage", "alignment", "axis",
      "castingsource", "crimetype", "criticalstage", "formtype", "miscstat", "sex", "wardstate"};
  if (slot == 1 && fo4::ctda_param2_is_form(condition.function, condition.param1)) return Slot::form;
  if (function.empty()) return Slot::form;
  const auto declared = radicle_c_condition::editor_param_types(function);
  if (slot >= declared.size()) return Slot::integer;
  const auto type = lower(declared[slot]);
  if (type == "float") return Slot::real;
  if (type == "reference" || type == "actor" || type == "package") {
    if ((condition.flags() & fo4::k_ctda_flag_aliases) != 0) {
      const bool current_package = slot == 0 && condition.run_on == 5 && lower(function) == "getiscurrentpackage";
      return current_package ? Slot::form : Slot::integer;
    }
    if ((condition.flags() & fo4::k_ctda_flag_pack_data) != 0) return Slot::integer;
  }
  const bool integer = std::find(std::begin(k_integers), std::end(k_integers), type) != std::end(k_integers);
  return integer ? Slot::integer : Slot::form;
}

std::string operator_text(std::uint8_t index) {
  static constexpr const char* k_symbols[] = {"==", "!=", ">", ">=", "<", "<="};
  return index < 6 ? std::string(k_symbols[index]) : "Unknown (" + std::to_string(index) + ")";
}

std::string flag_text(std::uint8_t flags) {
  switch (flags) {
    case fo4::k_ctda_flag_or: return "OR";
    case fo4::k_ctda_flag_aliases: return "ParametersUseAliases";
    case fo4::k_ctda_flag_pack_data: return "UsePackData";
    case fo4::k_ctda_flag_swap: return "SwapSubjectAndTarget";
    default: return std::to_string(flags);
  }
}

json describe_param(std::int32_t raw, Slot slot, const fo4::Plugin& plugin) {
  if (slot == Slot::integer) return raw;
  if (slot == Slot::form) return form_text(static_cast<std::uint32_t>(raw), plugin);
  float number;
  std::memcpy(&number, &raw, sizeof(number));
  if (std::isfinite(number)) return number;
  return "0x" + hex8(static_cast<std::uint32_t>(raw));
}

void describe_params(json& out, const fo4::CtdaCondition& condition, const fo4::Plugin& plugin) {
  const auto name = function_name(condition.function);
  const std::int32_t raw[] = {condition.param1, condition.param2};
  const char* keys[] = {"param1", "param2"};
  for (std::size_t slot = 0; slot < 2; ++slot) {
    if (raw[slot] == 0) continue;
    const auto kind = condition.is_event_data() ? Slot::integer : param_slot(name, slot, condition);
    out[keys[slot]] = describe_param(raw[slot], kind, plugin);
  }
}

json native_bytes(const fo4::CtdaCondition& condition, const json& cis1, const json& cis2) {
  auto bytes = json::array();
  for (const auto byte : fo4::serialize_ctda_condition(condition)) {
    bytes.push_back(std::to_integer<std::uint8_t>(byte));
  }
  return {{"ctda", std::move(bytes)}, {"cis1", cis1}, {"cis2", cis2}};
}

json describe(const fo4::CtdaCondition& condition, const fo4::Plugin& plugin) {
  auto out = json::object();
  auto name = condition.is_event_data() ? std::string("GetEventData") : function_name(condition.function);
  if (name.empty()) name = "Unknown (" + std::to_string(condition.function) + ")";
  out["function"] = name;
  out["operator"] = operator_text(condition.compare_operator());
  describe_params(out, condition, plugin);
  if (condition.use_global()) {
    out["compareGlobal"] = form_text(condition.comparison_raw, plugin);
  } else {
    out["value"] = condition.comparison_float();
  }
  const auto run_on = radicle_c_condition::run_on_name(condition.run_on);
  out["runOn"] = run_on.empty() ? std::to_string(condition.run_on) : run_on;
  if (condition.reference != 0) out["reference"] = form_text(condition.reference, plugin);
  const auto flags = static_cast<std::uint8_t>(condition.flags() & ~fo4::k_ctda_flag_use_global);
  if (flags != 0) out["flags"] = flag_text(flags);
  const auto cis = [](const std::optional<std::string>& bytes) {
    return bytes ? json(fo4::text::windows1252_to_utf8(*bytes)) : json(nullptr);
  };
  const auto cis1 = cis(condition.parameter1_string);
  const auto cis2 = cis(condition.parameter2_string);
  if (!cis1.is_null()) out["cis1"] = cis1;
  if (!cis2.is_null()) out["cis2"] = cis2;
  out["_native"] = native_bytes(condition, cis1, cis2);
  return out;
}

struct Draft {
  const json& element;
  const fo4::Plugin& plugin;
  fo4::CtdaCondition condition{};
  json baseline{};
  json edited = json::array();
  bool preserved = false;

  bool listed(const char* key) const { return std::find(edited.begin(), edited.end(), key) != edited.end(); }
  bool changed(const char* key) const {
    return !preserved || listed(key) || element.contains(key) != baseline.contains(key) ||
           (element.contains(key) && element[key] != baseline[key]);
  }
  std::string text(const char* key, std::string fallback = {}) const {
    if (!element.contains(key)) return fallback;
    if (!element[key].is_string()) reject(std::string(key) + " must be a string");
    return element[key].get<std::string>();
  }
};

void check_shape(const json& element) {
  if (!element.is_object()) reject("every condition must be an object");
  for (const auto& item : element.items()) {
    if (std::find(std::begin(k_keys), std::end(k_keys), item.key()) == std::end(k_keys)) {
      reject("unknown condition field '" + item.key() + "'");
    }
  }
  if (!element.contains("function") || !element["function"].is_string()) reject("condition function must be a string");
  if (element.contains("value") && element.contains("compareGlobal")) {
    reject("comparison value and global are mutually exclusive");
  }
}

void load_edited(Draft& draft) {
  if (!draft.element.contains("_edited")) return;
  draft.edited = draft.element["_edited"];
  if (!draft.preserved || !draft.edited.is_array()) reject("invalid edited fields");
  const auto* end = std::begin(k_keys) + k_editable_keys;
  for (const auto& key : draft.edited) {
    if (!key.is_string() || std::find(std::begin(k_keys), end, key.get<std::string>()) == end) {
      reject("invalid edited field");
    }
  }
}

std::string stored_text(const json& value, const std::string& key) {
  if (!value.is_string()) reject(key + " must be a string");
  auto bytes = fo4::text::utf8_to_windows1252(value.get<std::string>());
  if (!bytes || bytes->find('\0') != std::string::npos) {
    reject(key + " is not valid UTF-8 text representable in Windows-1252");
  }
  return std::move(*bytes);
}

void load_native(Draft& draft) {
  const auto& native = draft.element["_native"];
  if (!native.is_object() || native.size() != 3 || !native.contains("ctda") || !native.contains("cis1") ||
      !native.contains("cis2") || !native["ctda"].is_array() || native["ctda"].size() != 32) {
    reject("invalid native preservation data");
  }
  std::vector<std::byte> bytes;
  for (const auto& byte : native["ctda"]) {
    if (!byte.is_number_integer() || byte < 0 || byte > 255) reject("invalid native preservation byte");
    bytes.push_back(std::byte{byte.get<std::uint8_t>()});
  }
  draft.condition = fo4::parse_ctda_condition(bytes);
  if (fo4::serialize_ctda_condition(draft.condition) != bytes) reject("native payload cannot round-trip");
  if (!native["cis1"].is_null()) draft.condition.parameter1_string = stored_text(native["cis1"], "preserved cis1");
  if (!native["cis2"].is_null()) draft.condition.parameter2_string = stored_text(native["cis2"], "preserved cis2");
  draft.baseline = json::parse(describe(draft.condition, draft.plugin).dump());
  draft.baseline.erase("_native");
}

void require_unchanged(const Draft& draft) {
  for (const auto& item : draft.element.items()) {
    if (item.key() != "_native" && item.key() != "_edited" && draft.changed(item.key().c_str())) {
      reject("editing event or unknown-function conditions is unsupported");
    }
  }
  const std::size_t metadata = draft.element.contains("_edited") ? 2 : 1;
  if (draft.element.size() != draft.baseline.size() + metadata) reject("missing preserved condition fields");
}

// Constraint: returns true when the preserved row is opaque (event or unknown function) and must be kept byte for byte.
bool apply_function(Draft& draft) {
  const auto name = draft.element["function"].get<std::string>();
  const auto* function = fo4::schema::condition_function_by_name(name);
  if (!draft.preserved) {
    if (function == nullptr) reject("unknown function '" + name + "'");
    draft.condition.function = function->index;
    return false;
  }
  if (draft.changed("function")) reject("changing a preserved condition function is unsupported; replace the row");
  if (!draft.condition.is_event_data() && lower(name) != "geteventdata" && function != nullptr) return false;
  require_unchanged(draft);
  return true;
}

// Constraint: never adds a master; a form owned by a plugin outside the master list is refused.
std::uint32_t resolve_form(const std::string& text, const fo4::Plugin& plugin, const std::string& failure) {
  std::uint32_t placeholder = 0;
  if (text.size() == 9 && text[8] == ':') {
    const auto [end, error] = std::from_chars(text.data(), text.data() + 8, placeholder, 16);
    if (error == std::errc{} && end == text.data() + 8) return placeholder;
  }
  try {
    const auto key = fo4::FormKey::parse(text);
    return fo4::encode_plugin_form_id(key, fo4::plugin_form_id_context(plugin)).value();
  } catch (const std::exception& error) {
    reject(failure + " '" + text + "': " + error.what());
  }
}

void apply_run_on(Draft& draft) {
  if (draft.changed("runOn")) {
    const auto text = draft.text("runOn", "Subject");
    auto value = radicle_c_condition::run_on_value(text);
    std::uint32_t number = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (!value && error == std::errc{} && end == text.data() + text.size()) value = number;
    if (!value) reject("unknown runOn value");
    draft.condition.run_on = *value;
  }
  if (draft.changed("reference")) {
    draft.condition.reference = draft.element.contains("reference")
        ? resolve_form(draft.text("reference"), draft.plugin, "unresolved condition reference")
        : 0;
  }
  const bool by_reference = draft.condition.run_on == k_run_on_reference;
  if (!by_reference && draft.changed("reference") && draft.condition.reference != 0) {
    reject("reference requires runOn Reference");
  }
  if (!by_reference && draft.changed("runOn") && !draft.changed("reference")) draft.condition.reference = 0;
}

void apply_operator(Draft& draft) {
  static constexpr std::string_view k_names[6][3] = {
      {"==", "=", "EqualTo"},          {"!=", "<>", "NotEqualTo"},
      {">", "GreaterThan", ">"},       {">=", "GreaterThanOrEqualTo", ">="},
      {"<", "LessThan", "<"},          {"<=", "LessThanOrEqualTo", "<="}};
  if (!draft.changed("operator")) return;
  const auto text = draft.text("operator", "==");
  for (std::uint8_t index = 0; index < 6; ++index) {
    if (std::find(std::begin(k_names[index]), std::end(k_names[index]), text) != std::end(k_names[index])) {
      draft.condition.flags_byte = static_cast<std::uint8_t>((draft.condition.flags_byte & 0x1Fu) | (index << 5));
      return;
    }
  }
  reject("unknown comparison operator");
}

std::uint32_t flag_value(const std::string& name) {
  const auto wanted = lower(name);
  if (wanted == "or") return fo4::k_ctda_flag_or;
  if (wanted == "parametersusealiases") return fo4::k_ctda_flag_aliases;
  if (wanted == "usepackdata") return fo4::k_ctda_flag_pack_data;
  if (wanted == "swapsubjectandtarget") return fo4::k_ctda_flag_swap;
  std::uint32_t value = 0;
  const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), value);
  if (error != std::errc{} || end != name.data() + name.size() || value > 0x1Fu ||
      (value & fo4::k_ctda_flag_use_global) != 0) {
    reject("unknown flags or UseGlobal outside compareGlobal");
  }
  return value;
}

void apply_flags(Draft& draft) {
  if (!draft.changed("flags")) return;
  std::uint32_t flags = 0;
  std::istringstream stream(draft.text("flags"));
  std::string part;
  while (std::getline(stream, part, ',')) {
    const auto first = part.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) continue;
    flags |= flag_value(part.substr(first, part.find_last_not_of(" \t\r\n") - first + 1));
  }
  draft.condition.flags_byte =
      static_cast<std::uint8_t>((draft.condition.flags_byte & (0xe0u | fo4::k_ctda_flag_use_global)) | flags);
}

bool hex_bits(const std::string& text, std::int32_t& out) {
  std::uint32_t bits = 0;
  if (text.size() <= 2 || text.size() > 10 || text.compare(0, 2, "0x") != 0) return false;
  const auto [end, error] = std::from_chars(text.data() + 2, text.data() + text.size(), bits, 16);
  if (error != std::errc{} || end != text.data() + text.size()) return false;
  out = static_cast<std::int32_t>(bits);
  return true;
}

std::int32_t real_param(const json& value, const std::string& key) {
  float number = 0.0f;
  std::int32_t bits = 0;
  if (value.is_number()) {
    number = value.get<float>();
  } else if (value.is_string()) {
    const auto source = value.get<std::string>();
    if (source.empty()) return 0;
    if (hex_bits(source, bits)) return bits;
    const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), number);
    if (error != std::errc{} || end != source.data() + source.size()) reject(key + " " + source + " is not a number");
  } else {
    reject(key + " must be a number or numeric string");
  }
  if (!std::isfinite(number)) reject(key + " must be a finite number");
  std::memcpy(&bits, &number, sizeof(number));
  return bits;
}

std::int32_t ranged(std::int64_t value, const std::string& key, const std::string& shown) {
  if (value < k_param_min || value > k_param_max) {
    reject(key + " " + shown + " is outside [-2147483648, 4294967295]");
  }
  return static_cast<std::int32_t>(static_cast<std::uint32_t>(value));
}

std::int32_t number_param(const json& value, Slot slot, const std::string& key) {
  if (value.is_number_integer()) {
    const bool huge = value.is_number_unsigned() &&
                      value.get<std::uint64_t>() > static_cast<std::uint64_t>(k_param_max);
    return ranged(huge ? k_param_max + 1 : value.get<std::int64_t>(), key, value.dump());
  }
  const auto number = value.get<double>();
  if (slot != Slot::integer || std::trunc(number) != number || number < k_param_min || number > k_param_max) {
    reject(key + " must be an integer or string");
  }
  return ranged(static_cast<std::int64_t>(number), key, value.dump());
}

std::int32_t text_param(const std::string& source, const std::string& key, const fo4::Plugin& plugin) {
  std::int32_t bits = 0;
  if (source.empty()) return 0;
  if (hex_bits(source, bits)) return bits;
  std::int64_t integer = 0;
  const auto [end, error] = std::from_chars(source.data(), source.data() + source.size(), integer);
  if (error == std::errc{} && end == source.data() + source.size()) return ranged(integer, key, source);
  return static_cast<std::int32_t>(resolve_form(source, plugin, "unresolved condition parameter"));
}

void apply_param(Draft& draft, const char* key, std::size_t slot, std::int32_t& target) {
  if (!draft.changed(key)) return;
  target = 0;
  if (!draft.element.contains(key)) return;
  const auto& value = draft.element[key];
  const auto name = draft.element["function"].get<std::string>();
  const auto kind = draft.condition.is_event_data() ? Slot::integer : param_slot(name, slot, draft.condition);
  if (kind == Slot::real) {
    target = real_param(value, key);
  } else if (value.is_number()) {
    target = number_param(value, kind, key);
  } else if (value.is_string()) {
    target = text_param(value.get<std::string>(), key, draft.plugin);
  } else {
    reject("condition parameter must be an integer or string");
  }
}

void apply_cis(Draft& draft, const char* key, std::size_t slot, std::optional<std::string>& target) {
  if (!draft.changed(key)) return;
  if (draft.preserved && !draft.listed(key) && !draft.element.contains(key)) return;
  target.reset();
  if (!draft.element.contains(key)) return;
  auto stored = stored_text(draft.element[key], key);
  const auto declared = radicle_c_condition::editor_param_types(draft.element["function"].get<std::string>());
  if (slot >= declared.size() || radicle_c_condition::editor_for(declared[slot]).kind != "text") {
    reject(std::string(key) + " is only valid when parameter " + std::to_string(slot + 1) + " is String or Event");
  }
  target = std::move(stored);
}

void apply_comparison(Draft& draft) {
  if (!draft.changed("value") && !draft.changed("compareGlobal")) return;
  auto& condition = draft.condition;
  if (draft.element.contains("compareGlobal")) {
    condition.comparison_raw =
        resolve_form(draft.text("compareGlobal"), draft.plugin, "unresolved comparison global");
    condition.flags_byte = static_cast<std::uint8_t>(condition.flags_byte | fo4::k_ctda_flag_use_global);
    return;
  }
  float value = 0.0f;
  if (draft.element.contains("value")) {
    const auto& given = draft.element["value"];
    const auto number = given.is_number() ? given.get<double>() : std::numeric_limits<double>::quiet_NaN();
    if (!std::isfinite(number) || std::fabs(number) > std::numeric_limits<float>::max()) {
      reject("comparison value must be a finite number");
    }
    value = static_cast<float>(number);
  }
  std::memcpy(&condition.comparison_raw, &value, sizeof(value));
  condition.flags_byte = static_cast<std::uint8_t>(condition.flags_byte & ~fo4::k_ctda_flag_use_global);
}

fo4::CtdaCondition build_condition(const json& element, const fo4::Plugin& plugin) {
  check_shape(element);
  Draft draft{element, plugin};
  draft.preserved = element.contains("_native");
  load_edited(draft);
  if (draft.preserved) load_native(draft);
  if (apply_function(draft)) return draft.condition;
  apply_run_on(draft);
  apply_operator(draft);
  apply_flags(draft);
  apply_param(draft, "param1", 0, draft.condition.param1);
  apply_param(draft, "param2", 1, draft.condition.param2);
  apply_cis(draft, "cis1", 0, draft.condition.parameter1_string);
  apply_cis(draft, "cis2", 1, draft.condition.parameter2_string);
  apply_comparison(draft);
  return draft.condition;
}

std::vector<fo4::CtdaCondition> build_conditions(const json& document, const fo4::Plugin& plugin) {
  if (!document.is_array()) reject("expected a condition array");
  std::vector<fo4::CtdaCondition> built;
  for (const auto& element : document) {
    try {
      built.push_back(build_condition(element, plugin));
    } catch (const std::exception& error) {
      reject("#" + std::to_string(built.size() + 1) + ": " + error.what());
    }
  }
  return built;
}

bool padding_preserved(const std::vector<fo4::CtdaCondition>& current, const json& document,
                       const fo4::Plugin& plugin) {
  std::vector<bool> used(document.size(), false);
  return std::all_of(current.begin(), current.end(), [&](const fo4::CtdaCondition& row) {
    if (std::all_of(row.padding.begin(), row.padding.end(), [](std::byte value) { return value == std::byte{0}; })) {
      return true;
    }
    const auto native = describe(row, plugin)["_native"];
    for (std::size_t i = 0; i < document.size(); ++i) {
      if (!used[i] && document[i].contains("_native") && document[i]["_native"] == native) {
        used[i] = true;
        return true;
      }
    }
    return false;
  });
}

// Constraint: the editors address a record's own list as "Conditions".
const char* root_as_null(const char* scope_path) {
  if (scope_path == nullptr) return nullptr;
  const auto text = lower(scope_path);
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return nullptr;
  const auto trimmed = text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
  return trimmed == "conditions" ? nullptr : scope_path;
}

}  // namespace

std::vector<fo4::CtdaCondition> radicle_c_condition::build_rows(const nlohmann::json& document,
                                                                const fo4::Plugin& plugin) {
  return build_conditions(document, plugin);
}

nlohmann::json radicle_c_condition::describe_condition(const fo4::CtdaCondition& condition,
                                                       const fo4::Plugin& plugin) {
  return describe(condition, plugin);
}

radicle_status radicle_plugin_conditions_json(radicle_plugin* plugin, radicle_form_key record,
                                              const char* scope_path, uint8_t** out_text, size_t* out_size) {
  radicle_c_detail::clear_error();
  if (plugin == nullptr || out_text == nullptr || out_size == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_text and out_size are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  const auto key = radicle_c_env_detail::to_form_key(record);
  if (!key) return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid record form ID is required");
  return radicle_c_env_detail::guarded("unknown exception while reading conditions", [&]() -> radicle_status {
    std::vector<fo4::CtdaCondition> rows;
    const auto status = radicle_c_condition::read_conditions(plugin->value, *key, root_as_null(scope_path), rows);
    if (status != RADICLE_STATUS_OK) return status;
    auto out = json::array();
    for (const auto& row : rows) out.push_back(describe(row, plugin->value));
    return radicle_c_detail::copy_json(out, out_text, out_size);
  });
}

radicle_status radicle_plugin_set_conditions_json(radicle_plugin* plugin, radicle_form_key record,
                                                  const char* scope_path, const char* conditions_json,
                                                  radicle_condition_write_status* out_status) {
  radicle_c_detail::clear_error();
  if (plugin == nullptr || conditions_json == nullptr || out_status == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "plugin, conditions_json and out_status are required");
  }
  const auto key = radicle_c_env_detail::to_form_key(record);
  if (!key) return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid record form ID is required");
  return radicle_c_env_detail::guarded("unknown exception while setting conditions", [&]() -> radicle_status {
    try {
      const auto document = json::parse(conditions_json);
      const auto* scope = root_as_null(scope_path);
      std::vector<fo4::CtdaCondition> current;
      const auto status = radicle_c_condition::read_conditions(plugin->value, *key, scope, current);
      if (status != RADICLE_STATUS_OK) return status;
      const auto built = build_conditions(document, plugin->value);
      return radicle_c_condition::write_conditions(plugin->value, *key, scope, built,
                                                   padding_preserved(current, document, plugin->value), *out_status);
    } catch (const std::invalid_argument& error) {
      return radicle_c_detail::fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const json::exception& error) {
      return radicle_c_detail::fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}
