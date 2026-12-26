#include "fo4/c_api_filtered.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "fo4/c_api.h"
#include "fo4/checks/conflict_kind.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/graph/record_search.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <atomic>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using nlohmann::json;
using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

constexpr std::size_t k_max_results = 500;
constexpr std::size_t k_max_pattern = 256;
constexpr std::size_t k_max_text_hits = 2000;
constexpr std::size_t k_max_text = 256;

json error_reply(const char* type, const std::string& message) {
  return {{"error", {{"type", type}, {"message", message}}}};
}

struct Refusal {
  const char* type;
  std::string message;
};

std::string text_at(const json& args, std::size_t index) {
  return index < args.size() && args[index].is_string() ? args[index].get<std::string>() : std::string{};
}

bool flag_at(const json& args, std::size_t index) {
  return index < args.size() && args[index].is_boolean() && args[index].get<bool>();
}

std::size_t size_at(const json& args, std::size_t index) {
  if (index >= args.size() || !args[index].is_number_unsigned()) return 0;
  return args[index].get<std::size_t>();
}

std::vector<std::string> names_at(const json& args, std::size_t index) {
  std::vector<std::string> out;
  std::istringstream stream(text_at(args, index));
  for (std::string name; std::getline(stream, name, ',');) {
    if (!name.empty()) out.push_back(std::move(name));
  }
  return out;
}

template <class Value, class Name>
std::vector<Value> named(const json& args, std::size_t index, std::initializer_list<Value> known, Name name_of,
                         const char* type, const char* what) {
  std::vector<Value> out;
  for (const auto& wanted : names_at(args, index)) {
    const auto found = std::find_if(known.begin(), known.end(), [&](Value item) { return name_of(item) == wanted; });
    if (found == known.end()) throw Refusal{type, std::string("unknown ") + what + ": " + wanted};
    out.push_back(*found);
  }
  return out;
}

void apply_record_flags(fo4::RecordSearchQuery& query, const json& args) {
  for (const auto& name : names_at(args, 16)) {
    if (name == "persistent") query.persistent = true;
    else if (name == "initially_disabled") query.initially_disabled = true;
    else if (name == "visible_when_distant") query.visible_when_distant = true;
    else if (name == "injected") query.injected = true;
    else throw Refusal{"InvalidSearch", "unknown record flag filter: " + name};
  }
}

void apply_conflict_filters(fo4::RecordSearchQuery& query, const json& args) {
  using Category = fo4::ConflictCategory;
  using Role = fo4::ConflictRole;
  query.conflict_roles = named<Role>(
      args, 11,
      {Role::unknown, Role::ignored, Role::identical_to_master, Role::only_one, Role::master, Role::benign,
       Role::override_, Role::identical_to_master_wins, Role::wins, Role::loses},
      fo4::conflict_role_name, "InvalidConflictRole", "conflict role");
  query.conflict_categories = named<Category>(
      args, 7,
      {Category::unknown, Category::only_one, Category::no_conflict, Category::benign, Category::override_,
       Category::conflict, Category::critical},
      fo4::conflict_category_name, "InvalidConflictCategory", "conflict category");
}

fo4::RecordSearchQuery query_from(const json& args) {
  fo4::RecordSearchQuery query;
  query.text = text_at(args, 0);
  query.form_id = text_at(args, 2);
  query.editor_id = text_at(args, 3);
  query.editor_id_pattern = text_at(args, 4);
  query.display_name = text_at(args, 5);
  query.field_value = text_at(args, 6);
  query.text_is_regex = flag_at(args, 10) || flag_at(args, 2);
  if (query.text_is_regex && query.text.size() > k_max_pattern) {
    throw Refusal{"InvalidRegex", "pattern is longer than 256 characters"};
  }
  const auto requested = size_at(args, 8);
  query.limit = requested > 0 ? std::min(requested, k_max_results) : k_max_results;
  query.plugins = names_at(args, 12);
  query.deleted = flag_at(args, 13);
  query.itm = flag_at(args, 14);
  query.offset = size_at(args, 15);
  apply_record_flags(query, args);
  for (const auto& type : names_at(args, 17)) {
    if (type.size() != 4) throw Refusal{"InvalidSearch", "base type '" + type + "' is not four characters"};
    query.base_signatures.push_back(fo4::Signature::from_string(type));
  }
  apply_conflict_filters(query, args);
  return query;
}

/* False when a type filter cannot name any record, which finds nothing. */
bool apply_types(fo4::RecordSearchQuery& query, const json& args) {
  for (const auto& type : names_at(args, 1)) {
    if (type.size() != 4) return false;
    query.signatures.push_back(fo4::Signature::from_string(type));
  }
  return true;
}

std::vector<const fo4::Plugin*> load_order_of(const radicle_env& env) {
  std::vector<const fo4::Plugin*> out;
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) out.push_back(&env.value.plugin(i));
  return out;
}

using StringsPtr = std::unique_ptr<radicle_strings, decltype(&radicle_strings_destroy)>;

StringsPtr load_names(const radicle_env* env, const char* strings_dir, const std::string& language) {
  radicle_strings* strings = nullptr;
  if (strings_dir != nullptr) {
    const auto status = radicle_strings_load_with_assets(env, strings_dir, language.empty() ? "en" : language.c_str(),
                                                         nullptr, &strings);
    if (status != RADICLE_STATUS_OK) strings = nullptr;
    clear_error();
  }
  return {strings, &radicle_strings_destroy};
}

json text_search(const radicle_env* env, const fo4::TextSearchQuery& query, const radicle_assets* assets,
                 const char* language, const fo4::CancelCheck& cancelled) {
  radicle_strings* loaded = nullptr;
  if (assets != nullptr) {
    if (radicle_strings_load_from_assets(env, language, assets, &loaded) != RADICLE_STATUS_OK) loaded = nullptr;
    clear_error();
  }
  const StringsPtr strings{loaded, &radicle_strings_destroy};
  bool mismatch = false;
  const auto* tables = bound_string_tables(strings.get(), env, mismatch);
  fo4::LocalizedNameResolver resolve_text;
  if (tables != nullptr) {
    resolve_text = [tables](std::size_t plugin, std::uint32_t id) -> std::optional<std::string> {
      for (const auto source : {fo4::env::StringSource::normal, fo4::env::StringSource::dl, fo4::env::StringSource::il}) {
        if (const auto found = tables->lookup(plugin, source, id)) return fo4::text::bytes_to_utf8(*found);
      }
      return std::nullopt;
    };
  }
  const auto found = fo4::find_text(load_order_of(*env), query, resolve_text, cancelled);
  json hits = json::array();
  for (const auto& hit : found.hits) {
    hits.push_back({{"FormKey", hit.key.to_string()},
                    {"EditorID", hit.editor_id},
                    {"Type", hit.signature.to_string()},
                    {"Plugin", std::string(env->value.plugins()[hit.plugin_index].key.filename())},
                    {"Field", hit.field},
                    {"Excerpt", hit.excerpt}});
  }
  return {{"Hits", std::move(hits)},
          {"Truncated", found.truncated},
          {"Cancelled", found.cancelled},
          {"Scanned", found.records_scanned}};
}

json search(const radicle_env* env, const json& args, const char* strings_dir) {
  auto query = query_from(args);
  json rows = json::array();
  if (!apply_types(query, args)) return {{"rows", rows}};
  const bool needs_graph = !query.conflict_categories.empty() || !query.conflict_roles.empty() || query.itm;
  const fo4::ConflictGraph* graph = needs_graph ? &reference_graph(*env) : nullptr;
  const auto strings = load_names(env, strings_dir, text_at(args, 9));
  fo4::LocalizedNameResolver resolve_name;
  if (strings) {
    resolve_name = [&](std::size_t plugin, std::uint32_t id) { return strings_display_name(strings.get(), plugin, id); };
  }
  const auto found = fo4::search_records(load_order_of(*env), query, graph, {}, resolve_name);
  for (const auto& hit : found.hits) {
    rows.push_back({{"FormKey", hit.key.to_string()},
                    {"EditorID", hit.editor_id},
                    {"Name", hit.display_name},
                    {"Type", hit.signature.to_string()},
                    {"Plugin", std::string(env->value.plugins()[hit.plugin_index].key.filename())}});
  }
  return {{"rows", rows}};
}

json check(const radicle_env& env, const std::string& plugin, const std::string& form_key,
           const std::string& signature, std::size_t limit) {
  const auto load_order = load_order_of(env);
  fo4::CheckOptions options;
  options.limit = limit;
  // Record-scoped checks report unloaded-master links; load-order scans keep suppression.
  options.suppress_unloaded_master_links = form_key.empty();
  if (!plugin.empty()) {
    std::size_t index = 0;
    if (radicle_env_find_plugin(&env, plugin.c_str(), &index) != RADICLE_STATUS_OK) {
      return error_reply("PluginNotLoaded", "Plugin is not loaded: " + plugin);
    }
    options.plugins.push_back(load_order[index]->key);
  }
  if (!form_key.empty()) options.records.push_back(fo4::FormKey::parse(form_key));
  if (!signature.empty()) {
    if (signature.size() != 4) return error_reply("InvalidSignature", "Signature must be four characters");
    options.signatures.push_back(fo4::Signature::from_string(signature));
  }
  json rows = json::array();
  for (const auto& finding : fo4::check_load_order(load_order, options)) {
    rows.push_back({{"Code", std::string(fo4::check_code_name(finding.code))},
                    {"Detail", finding.detail},
                    {"Severity", std::string(fo4::check_severity_name(finding.severity))},
                    {"Plugin", std::string(finding.plugin.filename())},
                    {"FormKey", finding.record.to_string()},
                    {"Subrecord", finding.subrecord != fo4::Signature{} ? finding.subrecord.to_string() : std::string{}},
                    {"Target", finding.target.to_string()},
                    {"Message", finding.message}});
  }
  return {{"rows", rows}};
}

template <class Build>
radicle_status reply_with(uint8_t** out_json, size_t* out_size, Build build) {
  return guarded("unknown exception while filtering records", [&] {
    try {
      return copy_json(build(), out_json, out_size);
    } catch (const Refusal& refusal) {
      return copy_json(error_reply(refusal.type, refusal.message), out_json, out_size);
    } catch (const std::regex_error& error) {
      return copy_json(error_reply("InvalidRegex", error.what()), out_json, out_size);
    } catch (const std::invalid_argument& error) {
      return copy_json(error_reply("InvalidSearch", error.what()), out_json, out_size);
    }
  });
}

}  // namespace

radicle_status radicle_env_search_records_filtered(const radicle_env* env, const char* args_json,
                                                   const char* strings_dir, uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (!all_present(env, args_json, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, args_json and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  return reply_with(out_json, out_size, [&] {
    const auto args = json::parse(args_json, nullptr, false);
    if (!args.is_array()) throw Refusal{"InvalidSearch", "search arguments must be a JSON array"};
    return search(env, args, strings_dir);
  });
}

radicle_status radicle_env_check_errors_scoped(const radicle_env* env, const char* plugin, const char* form_key,
                                               const char* signature, size_t limit, uint8_t** out_json,
                                               size_t* out_size) {
  clear_error();
  if (!all_present(env, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  const auto text = [](const char* value) { return value == nullptr ? std::string{} : std::string(value); };
  return reply_with(out_json, out_size,
                    [&] { return check(*env, text(plugin), text(form_key), text(signature), limit); });
}

radicle_status radicle_env_find_text(const radicle_env* env, const char* text, size_t limit,
                                     const radicle_assets* assets, const char* language,
                                     const uint64_t* cancelled_through, uint64_t search_id, uint8_t** out_json,
                                     size_t* out_size) {
  clear_error();
  if (!all_present(env, text, out_json, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, text and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  return guarded("unknown exception while searching record text", [&]() -> radicle_status {
    fo4::TextSearchQuery query;
    query.text = text;
    if (query.text.empty() || query.text.size() > k_max_text) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text to find must be 1 to 256 bytes");
    }
    query.limit = limit == 0 ? k_max_text_hits : std::min(limit, k_max_text_hits);
    const auto cancelled = [cancelled_through, search_id] {
      return cancelled_through != nullptr && search_id != 0 &&
             std::atomic_ref<const std::uint64_t>(*cancelled_through).load(std::memory_order_relaxed) >= search_id;
    };
    const char* wanted = language != nullptr && *language != '\0' ? language : "en";
    return copy_json(text_search(env, query, assets, wanted, cancelled), out_json, out_size);
  });
}
