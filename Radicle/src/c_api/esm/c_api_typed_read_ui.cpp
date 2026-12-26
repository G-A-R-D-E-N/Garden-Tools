#include "c_api_typed_json.hpp"
#include "c_api_condition_json.hpp"

#include "fo4/environment/strings.hpp"
#include "fo4/forms/perk.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/schema/vmad.hpp"

#include <cstdio>
#include <map>

namespace radicle_c_typed {
namespace {

using StringLookup = std::map<fo4::env::StringSource, std::unordered_map<std::uint32_t, std::string>>;

// Constraint: loose tables beside the plugin win over Data (the first loaded plugin's folder), and loose over archives.
StringLookup string_lookup(const ReadContext& context, const std::string& name, const fo4::Plugin& plugin) {
  const auto& base = context.base;
  const auto index = base.value.find_plugin(name);
  auto folder = context.plugin_dir;
  if (folder.empty()) folder = index ? base.data_dirs[*index] : plugin.path.parent_path();
  const auto data = base.data_dirs.empty() ? folder : base.data_dirs.front();
  std::vector<std::string> plugin_names;
  for (const auto& info : base.value.plugins()) plugin_names.emplace_back(info.key.filename());
  if (!index) plugin_names.push_back(name);
  const std::vector<std::filesystem::path> roots{folder, data};
  // ponytail: every localized terminal read reopens these archives; cache them on the env if it gets slow.
  const auto assets = fo4::archive::AssetResolver::open_roots(
      {}, fo4::archive::report_archive_load_order_roots(roots, {}, plugin_names).archives,
      fo4::archive::ArchiveFailurePolicy::skip);
  const std::vector<std::filesystem::path> dirs{folder / "Strings", data / "Strings"};
  StringLookup out;
  for (const auto& table : fo4::env::load_plugin_string_tables(dirs, plugin, "en", &assets.resolver)) {
    auto& names = out[table.source];
    for (const auto& entry : table.table.entries) {
      const auto* bytes = reinterpret_cast<const char*>(entry.text.data());
      names.try_emplace(entry.id, fo4::text::bytes_to_utf8(std::string_view(bytes, entry.text.size())));
    }
  }
  return out;
}

json text_json(const std::optional<fo4::schema::LocalizedString>& value, const StringLookup& strings,
               const char* subrecord) {
  if (!value) return nullptr;
  if (!value->localized()) return {{"text", utf8(value->text.value_or(""))}};
  std::string text;
  const auto source = fo4::env::string_source(fo4::Signature::from_string("TERM"),
                                              fo4::Signature::from_string(subrecord));
  if (const auto table = strings.find(source); table != strings.end()) {
    if (const auto found = table->second.find(*value->id); found != table->second.end()) text = found->second;
  }
  return {{"id", *value->id}, {"text", text}};
}

void add_fragments(json& out, const std::optional<fo4::IndexedVmadExtras>& fragments) {
  out["fragmentScript"] = nullptr;
  out["fragments"] = json::array();
  if (!fragments) return;
  if (!fragments->script_name.empty()) out["fragmentScript"] = fragments->script_name;
  for (const auto& fragment : fragments->fragments) {
    out["fragments"].push_back({{"id", fragment.index}, {"script", fragment.script}, {"function", fragment.function}});
  }
}

std::string lower_hex(const std::vector<std::byte>& bytes) {
  std::string text;
  for (const auto byte : bytes) {
    char digits[3];
    std::snprintf(digits, sizeof(digits), "%02x", std::to_integer<unsigned>(byte));
    text += digits;
  }
  return text;
}

void add_typed_parameters(json& out, const fo4::forms::PerkEffectEntry& effect, const fo4::Plugin& plugin) {
  using Type = fo4::forms::PerkFunctionType;
  switch (fo4::forms::perk_function_type(effect)) {
    case Type::single_float:
      if (const auto value = fo4::forms::perk_epfd_float(effect)) out["value"] = *value;
      break;
    case Type::float_pair:
      if (const auto pair = fo4::forms::perk_epfd_float_pair(effect)) {
        out["value"] = pair->first;
        out["value2"] = pair->second;
      }
      break;
    case Type::leveled_item:
    case Type::labeled_spell:
    case Type::spell:
      if (const auto form = fo4::forms::perk_epfd_form(plugin, effect)) out["form"] = key_json(*form);
      break;
    case Type::text:
      if (const auto text = fo4::forms::perk_epfd_text(effect)) out["text"] = utf8(*text);
      break;
    case Type::actor_value:
      if (const auto actor = fo4::forms::perk_epfd_actor_value(plugin, effect)) {
        out["actorValue"] = key_json(actor->first);
        out["value"] = actor->second;
      }
      break;
    default:
      break;
  }
}

json parameters_json(const fo4::forms::PerkEffectEntry& effect, const fo4::Plugin& plugin) {
  const auto& parameters = effect.parameters;
  auto out = json::object();
  if (parameters.type) out["type"] = *parameters.type;
  if (parameters.entry_id) out["entryId"] = *parameters.entry_id;
  if (parameters.script_flags) out["scriptFlags"] = *parameters.script_flags;
  if (parameters.button_label) {
    if (parameters.button_label->localized()) {
      out["buttonLabelId"] = *parameters.button_label->id;
    } else {
      out["buttonLabel"] = utf8(parameters.button_label->inline_text());
    }
  }
  if (parameters.data) out["data"] = lower_hex(*parameters.data);
  add_typed_parameters(out, effect, plugin);
  return out;
}

json effect_json(const fo4::forms::PerkEffectEntry& effect, const fo4::Plugin& plugin) {
  auto out = json::object();
  out["rank"] = effect.rank;
  out["priority"] = effect.priority;
  switch (effect.type) {
    case fo4::forms::PerkEffectType::quest_stage:
      out["type"] = "quest_stage";
      out["quest"] = key_json(effect.quest);
      out["questStage"] = effect.quest_stage;
      break;
    case fo4::forms::PerkEffectType::ability:
      out["type"] = "ability";
      out["ability"] = key_json(effect.ability);
      break;
    default:
      out["type"] = "entry_point";
      out["entryPoint"] = effect.entry_point;
      out["function"] = effect.function;
      break;
  }
  auto tabs = json::array();
  for (const auto& tab : effect.tabs) {
    auto conditions = json::array();
    for (const auto& condition : tab.conditions) {
      conditions.push_back(radicle_c_condition::describe_condition(condition, plugin));
    }
    tabs.push_back({{"runOn", tab.run_on}, {"conditions", conditions}});
  }
  out["tabs"] = tabs;
  out["parameters"] = parameters_json(effect, plugin);
  return out;
}

}  // namespace

json read_perk(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto version = version_of(context.env, string_arg(args, 0), key);
  const auto signature = version.record.header.signature;
  if (signature != fo4::Signature::from_string("PERK")) {
    throw Refusal("InvalidTypedFormKey", "PERK form key must name a PERK record: " + key.to_string() + " is a " +
                                             signature.to_string());
  }
  auto effects = json::array();
  for (const auto& effect : fo4::forms::read_perk_effects(version.plugin, version.record)) {
    effects.push_back(effect_json(effect, version.plugin));
  }
  json out = {{"formKey", key.to_string()}, {"effects", effects}};
  add_fragments(out, fo4::read_record_perk_vmad_extras(version.record));
  return out;
}

json read_terminal(const ReadContext& context, const json& args) {
  const auto name = string_arg(args, 0);
  const auto key = form_key(string_arg(args, 1));
  const auto& plugin = loaded_plugin(context.env, name);
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) throw Refusal("RecordNotFound", "Record is not present: " + key.to_string());
  if (record->header.signature != fo4::Signature::from_string("TERM")) {
    throw Refusal("WrongRecordType", "Terminal entries need a TERM record: " + key.to_string());
  }
  const auto info = fo4::forms::decode_terminal_info(plugin, *record);
  const bool localized = plugin.header.tes4_flags.is_localized();
  const auto strings = localized ? string_lookup(context, name, plugin) : StringLookup{};
  auto body = json::array();
  for (const auto& entry : info.body_texts) {
    body.push_back({{"text", text_json(entry.text, strings, "BTXT")}, {"conditions", entry.condition_count}});
  }
  auto items = json::array();
  for (const auto& item : info.menu_items) {
    items.push_back({{"text", text_json(item.item_text, strings, "ITXT")},
                     {"response", text_json(item.response_text, strings, "RNAM")},
                     {"display", text_json(item.display_text, strings, "UNAM")},
                     {"type", item.type.value_or(0)},
                     {"id", item.item_id.value_or(0)},
                     {"image", utf8(item.image.value_or(""))},
                     {"submenu", key_json(item.submenu)},
                     {"conditions", item.condition_count}});
  }
  json out = {{"localized", localized},
              {"header", text_json(info.header_text, strings, "NAM0")},
              {"welcome", text_json(info.welcome_text, strings, "WNAM")},
              {"body", body},
              {"items", items}};
  add_fragments(out, fo4::read_record_term_vmad_extras(*record));
  return out;
}

}  // namespace radicle_c_typed
