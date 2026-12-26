#include "c_api_typed_write.hpp"

#include "fo4/forms/magic_effects.hpp"
#include "fo4/forms/message_buttons.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/text/encoding.hpp"

namespace radicle_c_typed {
namespace {

constexpr std::size_t k_max_entries = 65535;

Refusal bad_buttons(const std::string& message) { return {"InvalidMessageButtons", message}; }
Refusal bad_terminal(const std::string& message) { return {"InvalidTerminalEntries", message}; }

std::size_t effect_index(const json& args) {
  const auto index = integer<std::uint32_t>(arg_at(args, 2));
  if (!index) throw Refusal("InvalidEffectIndex", "effect index is required");
  return *index;
}

fo4::forms::MagicEffectEntry magic_entry(const json& args, std::size_t first) {
  const auto effect = string_arg(args, first);
  const auto magnitude = finite_float(arg_at(args, first + 1));
  const auto area = integer<std::uint32_t>(arg_at(args, first + 2));
  const auto duration = integer<std::uint32_t>(arg_at(args, first + 3));
  if (effect.empty() || !magnitude || !area || !duration) {
    throw Refusal("InvalidMagicEffect", "effect, magnitude, area and duration are required");
  }
  return {form_key(effect), *magnitude, *area, *duration};
}

void prepare_effect(EditContext& context, const fo4::FormKey& effect) {
  const auto owner = effect.owner();
  if (owner.empty() || owner == context.plugin.key) return;
  if (!context.env.find_plugin(owner.filename())) {
    throw Refusal("MagicEffectOwnerNotLoaded", "The owner of effect " + effect.to_string() + " is not loaded");
  }
  if (version_of(context.env, "", effect).record.header.signature != fo4::Signature::from_string("MGEF")) {
    throw Refusal("NotMagicEffect", "effect must be a magic effect (MGEF) FormKey");
  }
  ensure_owner_master(context, owner);
}

void check_magic(fo4::forms::MagicEffectWrite status, const std::string& key) {
  using Write = fo4::forms::MagicEffectWrite;
  switch (status) {
    case Write::written: return;
    case Write::record_missing: throw Refusal("RecordNotFound", "Record is not present: " + key);
    case Write::unsupported_record:
      throw Refusal("UnsupportedRecord", "Record must carry an effect list: SPEL, ALCH, ENCH or INGR");
    case Write::unexpected_layout:
      throw Refusal("UnexpectedEffectLayout", "The record's effect block is not a contiguous EFID/EFIT list");
    case Write::index_out_of_range:
      throw Refusal("EffectIndexOutOfRange", "Effect index is outside the list: " + key);
    case Write::effect_not_magic_effect:
      throw Refusal("NotMagicEffect", "effect must be a magic effect (MGEF) FormKey");
  }
  throw Refusal("MagicEffectWriteFailed", "The effect list was not written");
}

Edit magic_reply(const fo4::FormKey& key, std::size_t index, const std::string& message) {
  return {json{{"index", index}, {"formKey", key.to_string()}, {"message", message}}, true};
}

json button_list(const json& argument) {
  json parsed = argument;
  if (parsed.is_null() ||
      (parsed.is_string() && parsed.get<std::string>().find_first_not_of(" \t\r\n") == std::string::npos)) {
    parsed = json::array();
  } else if (parsed.is_string()) {
    parsed = json::parse(parsed.get<std::string>(), nullptr, false);
  }
  if (!parsed.is_array()) throw bad_buttons("buttons must be a JSON array");
  if (parsed.size() > k_max_entries) throw bad_buttons("A MESG record holds at most 65535 buttons");
  return parsed;
}

std::string button_text(const json& item) {
  const json* text = &item;
  if (item.is_object()) {
    const auto found = item.find("text");
    if (found == item.end()) throw bad_buttons("Every button needs a non-empty 'text'");
    text = &*found;
  }
  if (!text->is_string()) throw bad_buttons("Every button must be a string or an object with a string 'text'");
  auto value = text->get<std::string>();
  if (value.empty()) throw bad_buttons("Every button needs a non-empty 'text'");
  if (value.find('\0') != std::string::npos) throw bad_buttons("A button text must not contain a NUL byte");
  return value;
}

void check_buttons(fo4::forms::MessageButtonsWrite status, const std::string& key) {
  using Write = fo4::forms::MessageButtonsWrite;
  switch (status) {
    case Write::written: return;
    case Write::record_missing: throw Refusal("RecordNotFound", "Record is not present: " + key);
    case Write::unsupported_record:
      throw Refusal("WrongRecordType", "set_message_buttons requires a MESG record: " + key);
    case Write::too_many_buttons: throw bad_buttons("A MESG record holds at most 65535 buttons");
    case Write::invalid_text: throw bad_buttons("A button text must be non-empty without a NUL byte");
    case Write::localization_mismatch:
      throw Refusal("MessageButtonsLocalization",
                    "A button text does not match how this plugin stores localized text");
    case Write::unexpected_layout:
      throw Refusal("MessageButtonsLayout",
                    "The button or flag subrecords of " + key + " are not in the expected layout");
    case Write::no_insertion_point:
      throw Refusal("ElementUnknownOrder", "A valid insertion order cannot be established for " + key);
  }
  throw Refusal("MessageButtonsWriteFailed", "Message buttons could not be written to " + key);
}

// Constraint: inline text for a localized plugin is left for the writer to refuse; this host allocates no string ids.
struct TextReader {
  bool localized;

  fo4::schema::LocalizedString read(const json& value, const std::string& what) const {
    fo4::schema::LocalizedString out;
    const json* text = &value;
    if (value.is_object()) {
      if (value.contains("id") && !value.at("id").is_null()) {
        if (!localized) throw bad_terminal(what + " gives a string id, but this plugin is not localized");
        const auto id = integer<std::uint32_t>(value.at("id"));
        if (!id || *id == 0) throw bad_terminal(what + " has an id that is not a positive 32-bit number");
        out.id = *id;
        return out;
      }
      const auto found = value.find("text");
      if (found == value.end()) throw bad_terminal(what + " needs a 'text' or an 'id'");
      text = &*found;
    }
    if (!text->is_string()) throw bad_terminal(what + " must be a string or an object with 'text'");
    const auto utf8_text = text->get<std::string>();
    if (utf8_text.find('\0') != std::string::npos) throw bad_terminal(what + " must not contain a NUL byte");
    auto stored = fo4::text::utf8_to_windows1252(utf8_text);
    if (!stored) throw bad_terminal(what + " must be valid UTF-8 representable in Windows-1252");
    out.text = std::move(*stored);
    return out;
  }
};

json terminal_json(const json& argument) {
  json parsed = argument;
  if (parsed.is_string()) parsed = json::parse(parsed.get<std::string>(), nullptr, false);
  if (!parsed.is_object()) throw bad_terminal("terminal entries must be a JSON object");
  for (const char* list : {"body", "items"}) {
    const auto found = parsed.find(list);
    if (found == parsed.end() || found->is_null()) {
      parsed[list] = json::array();
    } else if (!found->is_array()) {
      throw bad_terminal(std::string("'") + list + "' must be an array");
    } else if (found->size() > k_max_entries) {
      throw bad_terminal("A terminal holds at most 65535 body texts and 65535 menu items");
    }
  }
  return parsed;
}

std::optional<std::size_t> from_index(const json& entry, const std::string& what) {
  if (!entry.is_object() || !entry.contains("from") || entry.at("from").is_null()) return std::nullopt;
  const auto number = integer<std::uint16_t>(entry.at("from"));
  if (!number) throw bad_terminal(what + " has a 'from' that is not a list index");
  return *number;
}

template <class T>
T item_number(const json& entry, const char* name, const std::string& what) {
  if (!entry.contains(name) || entry.at(name).is_null()) throw bad_terminal(what + " needs a '" + name + "'");
  const auto number = integer<T>(entry.at(name));
  if (!number) throw bad_terminal(what + " has a '" + name + "' out of range");
  return *number;
}

void item_links(fo4::forms::TerminalMenuEntry& item, const json& entry, const std::string& what) {
  if (entry.contains("image") && !entry.at("image").is_null()) {
    if (!entry.at("image").is_string()) throw bad_terminal(what + " image must be a string");
    auto stored = fo4::text::utf8_to_windows1252(entry.at("image").get<std::string>());
    if (!stored) throw bad_terminal(what + " image must be representable in Windows-1252");
    item.image = std::move(*stored);
  }
  if (!entry.contains("submenu")) return;
  const auto& submenu = entry.at("submenu");
  if (submenu.is_null() || (submenu.is_string() && submenu.get<std::string>().empty())) return;
  if (!submenu.is_string()) throw bad_terminal(what + " submenu must be a form key");
  item.submenu = form_key(submenu.get<std::string>());
}

fo4::forms::TerminalMenuEntry menu_item(const json& entry, const TextReader& reader, const std::string& what) {
  if (!entry.is_object()) throw bad_terminal(what + " must be an object");
  fo4::forms::TerminalMenuEntry item;
  if (!entry.contains("text")) throw bad_terminal(what + " needs its 'text'");
  item.text = reader.read(entry.at("text"), what);
  for (const auto& [name, slot] : {std::pair{"response", &item.response}, std::pair{"display", &item.display}}) {
    if (entry.contains(name) && !entry.at(name).is_null()) {
      *slot = reader.read(entry.at(name), what + " " + name + " text");
    }
  }
  item.type = item_number<std::uint8_t>(entry, "type", what);
  item.id = item_number<std::uint16_t>(entry, "id", what);
  item_links(item, entry, what);
  item.from = from_index(entry, what);
  return item;
}

fo4::forms::TerminalEntries terminal_entries(const json& parsed, const TextReader& reader) {
  fo4::forms::TerminalEntries entries;
  const auto optional_text = [&](const char* name, const char* what) -> std::optional<fo4::schema::LocalizedString> {
    if (!parsed.contains(name) || parsed.at(name).is_null()) return std::nullopt;
    return reader.read(parsed.at(name), what);
  };
  entries.header = optional_text("header", "The header");
  entries.welcome = optional_text("welcome", "The welcome text");
  const auto& body = parsed.at("body");
  for (std::size_t at = 0; at < body.size(); ++at) {
    const auto what = "Body text " + std::to_string(at + 1);
    const auto& entry = body[at];
    const bool nested = entry.is_object() && entry.contains("text") && entry.at("text").is_object();
    auto text = reader.read(nested ? entry.at("text") : entry, what);
    entries.body.push_back({std::move(text), from_index(entry, what)});
  }
  const auto& items = parsed.at("items");
  for (std::size_t at = 0; at < items.size(); ++at) {
    entries.items.push_back(menu_item(items[at], reader, "Menu item " + std::to_string(at + 1)));
  }
  return entries;
}

void check_terminal(fo4::forms::TerminalEntriesWrite status, const std::string& key) {
  using Write = fo4::forms::TerminalEntriesWrite;
  switch (status) {
    case Write::written: return;
    case Write::record_missing: throw Refusal("RecordNotFound", "Record is not present: " + key);
    case Write::unsupported_record:
      throw Refusal("WrongRecordType", "Terminal entries need a TERM record: " + key);
    case Write::too_many_entries:
      throw bad_terminal("A terminal holds at most 65535 body texts and 65535 menu items");
    case Write::invalid_text:
      throw bad_terminal("Body and menu item text must be non-empty, and no text may contain a NUL byte");
    case Write::localization_mismatch:
      throw Refusal("TerminalLocalization", "A terminal text does not match how this plugin stores localized text");
    case Write::unknown_source:
      throw bad_terminal("An entry's 'from' names a body text or menu item the terminal does not have");
    case Write::unknown_submenu: throw bad_terminal("A submenu is in a plugin that is not a master of this plugin");
    case Write::unexpected_layout:
      throw Refusal("TerminalLayout",
                    "The body text or menu item subrecords of " + key + " are not in the expected layout");
  }
  throw Refusal("TerminalWriteFailed", "Terminal entries could not be written to " + key);
}

}  // namespace

Edit add_magic(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto entry = magic_entry(args, 2);
  prepare_effect(context, entry.effect);
  std::size_t index = 0;
  check_magic(fo4::forms::add_magic_effect(context.plugin, key, entry, &index), key.to_string());
  return magic_reply(key, index, "Added effect " + entry.effect.to_string() + " at index " + std::to_string(index) +
                                     " in " + context.name + ".");
}

Edit set_magic(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto index = effect_index(args);
  const auto entry = magic_entry(args, 3);
  prepare_effect(context, entry.effect);
  check_magic(fo4::forms::set_magic_effect(context.plugin, key, index, entry), key.to_string());
  return magic_reply(key, index, "Updated effect " + std::to_string(index) + " in " + context.name + ".");
}

Edit remove_magic(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto index = effect_index(args);
  check_magic(fo4::forms::remove_magic_effect(context.plugin, key, index), key.to_string());
  return magic_reply(key, index, "Removed effect " + std::to_string(index) + " from " + context.name + ".");
}

Edit set_message_buttons(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  std::vector<fo4::schema::LocalizedString> values;
  for (const auto& item : button_list(arg_at(args, 2))) {
    auto stored = fo4::text::utf8_to_windows1252(button_text(item));
    if (!stored) throw bad_buttons("Button text must be valid UTF-8 representable in Windows-1252");
    fo4::schema::LocalizedString value;
    value.text = std::move(*stored);
    values.push_back(std::move(value));
  }
  check_buttons(fo4::forms::set_message_buttons(context.plugin, key, values), key.to_string());
  return {"Set " + std::to_string(values.size()) + " menu button(s) on " + key.to_string() + " in " + context.name +
          " and flagged it MessageBox. Show() returns the zero-based button index. Call save_plugin to persist."};
}

Edit set_terminal(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto parsed = terminal_json(arg_at(args, 2));
  const TextReader reader{context.plugin.header.tes4_flags.is_localized()};
  const auto entries = terminal_entries(parsed, reader);
  check_terminal(fo4::forms::set_terminal_entries(context.plugin, key, entries), key.to_string());
  return {"Set " + std::to_string(entries.body.size()) + " body text(s) and " + std::to_string(entries.items.size()) +
          " menu item(s) on " + key.to_string() + " in " + context.name + ". Call save_plugin to persist."};
}

}  // namespace radicle_c_typed
