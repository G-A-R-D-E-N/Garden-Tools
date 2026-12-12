#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../common/RadiclePluginSupport.hpp"
#include "../backend/quest/RadiclePluginFragmentSupport.hpp"

#include <fo4/environment/strings.hpp>
#include <fo4/forms/terminal_entries.hpp>
#include <fo4/forms/ui_records.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {
namespace {

constexpr std::size_t k_max_entries = 65535;
const fo4::Signature k_terminal = fo4::Signature::from_string("TERM");

Error invalidTerminal(const std::string& message) { return Error{"InvalidTerminalEntries", message}; }

std::optional<std::uint64_t> wholeNumber(const nlohmann::json& value, std::uint64_t maximum) {
    if (value.is_number_unsigned()) {
        const auto number = value.get<std::uint64_t>();
        return number <= maximum ? std::optional<std::uint64_t>{number} : std::nullopt;
    }
    if (value.is_number_integer()) {
        const auto number = value.get<std::int64_t>();
        if (number < 0 || static_cast<std::uint64_t>(number) > maximum) return std::nullopt;
        return static_cast<std::uint64_t>(number);
    }
    return std::nullopt;
}

using StringLookup = std::map<fo4::env::StringSource, std::unordered_map<std::uint32_t, std::string>>;

StringLookup stringLookup(const std::vector<fo4::env::PluginStringTable>& tables) {
    StringLookup out;
    for (const auto& table : tables) {
        auto& names = out[table.source];
        for (const auto& entry : table.table.entries) names.try_emplace(entry.id, support::displayText(entry.text));
    }
    return out;
}

nlohmann::json textJson(const std::optional<fo4::schema::LocalizedString>& value, const StringLookup& strings,
                        const char* subrecord) {
    if (!value) return nullptr;
    nlohmann::json out = nlohmann::json::object();
    if (value->localized()) {
        out["id"] = *value->id;
        std::string text;
        const auto source = fo4::env::string_source(k_terminal, fo4::Signature::from_string(subrecord));
        if (const auto table = strings.find(source); table != strings.end()) {
            if (const auto found = table->second.find(*value->id); found != table->second.end()) text = found->second;
        }
        out["text"] = text;
    } else {
        out["text"] = fo4::text::windows1252_to_utf8(value->text.value_or(""));
    }
    return out;
}

struct PendingText {
    fo4::schema::LocalizedString* target{nullptr};
    fo4::Signature subrecord{};
    std::string utf8;
};

class TextReader {
public:
    TextReader(bool localized, std::vector<PendingText>& pending) : localized_(localized), pending_(pending) {}

    Result<fo4::schema::LocalizedString> read(const nlohmann::json& value, const std::string& what) {
        fo4::schema::LocalizedString out;
        const nlohmann::json* text = &value;
        if (value.is_object()) {
            if (const auto id = value.find("id"); id != value.end() && !id->is_null()) {
                if (!localized_) return std::unexpected(invalidTerminal(what + " gives a string id, but this plugin is not localized"));
                const auto number = wholeNumber(*id, 0xFFFFFFFFull);
                if (!number || *number == 0) {
                    return std::unexpected(invalidTerminal(what + " has an id that is not a positive 32-bit number"));
                }
                out.id = static_cast<std::uint32_t>(*number);
                return out;
            }
            const auto found = value.find("text");
            if (found == value.end()) return std::unexpected(invalidTerminal(what + " needs a 'text' or an 'id'"));
            text = &*found;
        }
        if (!text->is_string()) return std::unexpected(invalidTerminal(what + " must be a string or an object with 'text'"));
        const auto utf8 = text->get<std::string>();
        if (utf8.find('\0') != std::string::npos) return std::unexpected(invalidTerminal(what + " must not contain a NUL byte"));
        if (localized_) {
            out.id = 0;
            return out;
        }
        auto stored = fo4::text::utf8_to_windows1252(utf8);
        if (!stored) return std::unexpected(invalidTerminal(what + " must be valid UTF-8 representable in Windows-1252"));
        out.text = std::move(*stored);
        return out;
    }

    void later(fo4::schema::LocalizedString& target, fo4::Signature subrecord, const nlohmann::json& value) {
        if (!localized_ || target.id.value_or(1) != 0) return;
        const auto& text = value.is_object() ? value.at("text") : value;
        pending_.push_back(PendingText{&target, subrecord, text.get<std::string>()});
    }

private:
    bool localized_;
    std::vector<PendingText>& pending_;
};

Result<std::optional<std::size_t>> fromIndex(const nlohmann::json& entry, const std::string& what) {
    if (!entry.is_object()) return std::optional<std::size_t>{};
    const auto found = entry.find("from");
    if (found == entry.end() || found->is_null()) return std::optional<std::size_t>{};
    const auto number = wholeNumber(*found, k_max_entries);
    if (!number) return std::unexpected(invalidTerminal(what + " has a 'from' that is not a list index"));
    return std::optional<std::size_t>{static_cast<std::size_t>(*number)};
}

Result<nlohmann::json> parsedEntries(const nlohmann::json& argument) {
    nlohmann::json parsed = argument;
    if (parsed.is_string()) parsed = nlohmann::json::parse(parsed.get<std::string>(), nullptr, false);
    if (!parsed.is_object()) return std::unexpected(invalidTerminal("terminal entries must be a JSON object"));
    for (const char* list : {"body", "items"}) {
        const auto found = parsed.find(list);
        if (found == parsed.end() || found->is_null()) {
            parsed[list] = nlohmann::json::array();
        } else if (!found->is_array()) {
            return std::unexpected(invalidTerminal(std::string("'") + list + "' must be an array"));
        } else if (found->size() > k_max_entries) {
            return std::unexpected(invalidTerminal("A terminal holds at most 65535 body texts and 65535 menu items"));
        }
    }
    return parsed;
}

Result<fo4::forms::TerminalEntries> entriesFromJson(const nlohmann::json& parsed, TextReader& reader) {
    fo4::forms::TerminalEntries entries;
    const auto optionalText = [&](const char* key, const std::string& what) -> Result<std::optional<fo4::schema::LocalizedString>> {
        const auto found = parsed.find(key);
        if (found == parsed.end() || found->is_null()) return std::optional<fo4::schema::LocalizedString>{};
        auto text = reader.read(*found, what);
        if (!text) return std::unexpected(text.error());
        return std::optional<fo4::schema::LocalizedString>{std::move(*text)};
    };
    auto header = optionalText("header", "The header");
    if (!header) return std::unexpected(header.error());
    entries.header = std::move(*header);
    auto welcome = optionalText("welcome", "The welcome text");
    if (!welcome) return std::unexpected(welcome.error());
    entries.welcome = std::move(*welcome);

    const auto& body = parsed.at("body");
    for (std::size_t at = 0; at < body.size(); ++at) {
        const auto what = "Body text " + std::to_string(at + 1);
        const auto& entry = body[at];
        auto text = reader.read(entry.is_object() && entry.contains("text") && entry.at("text").is_object() ? entry.at("text") : entry, what);
        if (!text) return std::unexpected(text.error());
        auto from = fromIndex(entry, what);
        if (!from) return std::unexpected(from.error());
        entries.body.push_back(fo4::forms::TerminalBodyEntry{std::move(*text), *from});
    }

    const auto& items = parsed.at("items");
    for (std::size_t at = 0; at < items.size(); ++at) {
        const auto what = "Menu item " + std::to_string(at + 1);
        const auto& entry = items[at];
        if (!entry.is_object()) return std::unexpected(invalidTerminal(what + " must be an object"));
        fo4::forms::TerminalMenuEntry item;
        const auto found = entry.find("text");
        if (found == entry.end()) return std::unexpected(invalidTerminal(what + " needs its 'text'"));
        auto text = reader.read(*found, what);
        if (!text) return std::unexpected(text.error());
        item.text = std::move(*text);
        for (const auto& [key, slot] : {std::pair{"response", &item.response}, std::pair{"display", &item.display}}) {
            const auto value = entry.find(key);
            if (value == entry.end() || value->is_null()) continue;
            auto read = reader.read(*value, what + " " + key + " text");
            if (!read) return std::unexpected(read.error());
            *slot = std::move(*read);
        }
        const auto number = [&](const char* key, std::uint32_t limit) -> Result<std::uint32_t> {
            const auto value = entry.find(key);
            if (value == entry.end() || value->is_null()) {
                return std::unexpected(invalidTerminal(what + " needs a '" + key + "'"));
            }
            const auto number = wholeNumber(*value, limit);
            if (!number) return std::unexpected(invalidTerminal(what + " has a '" + key + "' out of range"));
            return static_cast<std::uint32_t>(*number);
        };
        auto type = number("type", 255);
        if (!type) return std::unexpected(type.error());
        auto id = number("id", 65535);
        if (!id) return std::unexpected(id.error());
        item.type = static_cast<std::uint8_t>(*type);
        item.id = static_cast<std::uint16_t>(*id);
        if (const auto image = entry.find("image"); image != entry.end() && !image->is_null()) {
            if (!image->is_string()) return std::unexpected(invalidTerminal(what + " image must be a string"));
            auto stored = fo4::text::utf8_to_windows1252(image->get<std::string>());
            if (!stored) return std::unexpected(invalidTerminal(what + " image must be representable in Windows-1252"));
            item.image = std::move(*stored);
        }
        if (const auto submenu = entry.find("submenu"); submenu != entry.end() && !submenu->is_null() &&
                                                          !(submenu->is_string() && submenu->get<std::string>().empty())) {
            if (!submenu->is_string()) return std::unexpected(invalidTerminal(what + " submenu must be a form key"));
            auto key = support::formKeyArgument(submenu->get<std::string>());
            if (!key) return std::unexpected(key.error());
            item.submenu = *key;
        }
        auto from = fromIndex(entry, what);
        if (!from) return std::unexpected(from.error());
        item.from = *from;
        entries.items.push_back(std::move(item));
    }
    return entries;
}

void queueAllocations(fo4::forms::TerminalEntries& entries, const nlohmann::json& parsed, TextReader& reader) {
    if (entries.header) reader.later(*entries.header, fo4::Signature::from_string("NAM0"), parsed.at("header"));
    if (entries.welcome) reader.later(*entries.welcome, fo4::Signature::from_string("WNAM"), parsed.at("welcome"));
    const auto& body = parsed.at("body");
    for (std::size_t at = 0; at < entries.body.size(); ++at) {
        const auto& entry = body[at];
        const auto& text = entry.is_object() && entry.contains("text") && entry.at("text").is_object() ? entry.at("text") : entry;
        reader.later(entries.body[at].text, fo4::Signature::from_string("BTXT"), text);
    }
    const auto& items = parsed.at("items");
    for (std::size_t at = 0; at < entries.items.size(); ++at) {
        auto& item = entries.items[at];
        reader.later(item.text, fo4::Signature::from_string("ITXT"), items[at].at("text"));
        if (item.response) reader.later(*item.response, fo4::Signature::from_string("RNAM"), items[at].at("response"));
        if (item.display) reader.later(*item.display, fo4::Signature::from_string("UNAM"), items[at].at("display"));
    }
}

Error terminalWriteError(fo4::forms::TerminalEntriesWrite status, const std::string& key) {
    using Write = fo4::forms::TerminalEntriesWrite;
    switch (status) {
        case Write::written: break;
        case Write::record_missing: return Error{"RecordNotFound", "Record is not present: " + key};
        case Write::unsupported_record: return Error{"WrongRecordType", "Terminal entries need a TERM record: " + key};
        case Write::too_many_entries: return invalidTerminal("A terminal holds at most 65535 body texts and 65535 menu items");
        case Write::invalid_text: return invalidTerminal("Body and menu item text must be non-empty, and no text may contain a NUL byte");
        case Write::localization_mismatch:
            return Error{"TerminalLocalization", "A terminal text does not match how this plugin stores localized text"};
        case Write::unknown_source: return invalidTerminal("An entry's 'from' names a body text or menu item the terminal does not have");
        case Write::unknown_submenu: return invalidTerminal("A submenu is in a plugin that is not a master of this plugin");
        case Write::unexpected_layout:
            return Error{"TerminalLayout", "The body text or menu item subrecords of " + key + " are not in the expected layout"};
    }
    return Error{"TerminalWriteFailed", "Terminal entries could not be written to " + key};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getTerminalEntries(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!key) return std::unexpected(key.error());
    OpLock lock(*this, OpLock::Mode::Read, {pluginName});
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    const auto* record = fo4::find_record(loaded->plugin, *key);
    if (record == nullptr) return std::unexpected(Error{"RecordNotFound", "Record is not present: " + key->to_string()});
    if (record->header.signature != k_terminal) {
        return std::unexpected(Error{"WrongRecordType", "Terminal entries need a TERM record: " + key->to_string()});
    }
    try {
        const auto info = fo4::forms::decode_terminal_info(loaded->plugin, *record);
        const bool localized = loaded->plugin.header.tes4_flags.is_localized();
        StringLookup map;
        if (localized) {
            if (auto tables = readStringTables(*loaded, "en")) map = stringLookup(*tables);
        }
        nlohmann::json out = {{"localized", localized},
                              {"header", textJson(info.header_text, map, "NAM0")},
                              {"welcome", textJson(info.welcome_text, map, "WNAM")},
                              {"body", nlohmann::json::array()},
                              {"items", nlohmann::json::array()}};
        for (const auto& body : info.body_texts) {
            out["body"].push_back({{"text", textJson(body.text, map, "BTXT")}, {"conditions", body.condition_count}});
        }
        for (const auto& item : info.menu_items) {
            out["items"].push_back({{"text", textJson(item.item_text, map, "ITXT")},
                                    {"response", textJson(item.response_text, map, "RNAM")},
                                    {"display", textJson(item.display_text, map, "UNAM")},
                                    {"type", item.type.value_or(0)},
                                    {"id", item.item_id.value_or(0)},
                                    {"image", fo4::text::windows1252_to_utf8(item.image.value_or(""))},
                                    {"submenu", item.submenu ? support::formKeyJson(*item.submenu) : nlohmann::json(nullptr)},
                                    {"conditions", item.condition_count}});
        }
        out["fragmentScript"] = nullptr;
        out["fragments"] = nlohmann::json::array();
        if (const auto fragments = fragmentread::read_term_fragments(*record)) {
            if (!fragments->script_name.empty()) out["fragmentScript"] = fragments->script_name;
            for (const auto& fragment : fragments->fragments) {
                out["fragments"].push_back({{"id", fragment.index}, {"script", fragment.script}, {"function", fragment.function}});
            }
        }
        return out;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TerminalReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setTerminalEntries(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 1));
    if (!key) return std::unexpected(key.error());
    const auto parsed = parsedEntries(support::argumentAt(arguments, 2));
    if (!parsed) return std::unexpected(parsed.error());
    if (pluginName.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);
    const auto* record = fo4::find_record(loaded->plugin, *key);
    if (record == nullptr) return std::unexpected(Error{"RecordNotFound", "Record is not present: " + key->to_string()});
    if (record->header.signature != k_terminal) {
        return std::unexpected(Error{"WrongRecordType", "Terminal entries need a TERM record: " + key->to_string()});
    }

    try {
        auto mutated = loaded->plugin;
        const bool localized = mutated.header.tes4_flags.is_localized();
        std::vector<PendingText> pending;
        TextReader reader(localized, pending);
        auto entries = entriesFromJson(*parsed, reader);
        if (!entries) return std::unexpected(entries.error());
        queueAllocations(*entries, *parsed, reader);

        LocalizedStringAllocation strings;
        if (!pending.empty()) {
            auto opened = openLocalizedStrings(*loaded, "en");
            if (!opened) return std::unexpected(opened.error());
            strings = std::move(*opened);
            for (const auto& text : pending) {
                const auto id = allocateLocalizedString(strings, fo4::env::string_source(k_terminal, text.subrecord), text.utf8);
                if (!id) return std::unexpected(id.error());
                text.target->id = *id;
            }
        }

        const auto status = fo4::forms::set_terminal_entries(mutated, *key, *entries);
        if (status != fo4::forms::TerminalEntriesWrite::written) {
            return std::unexpected(terminalWriteError(status, key->to_string()));
        }
        if (!pending.empty()) {
            if (const auto staged = stageLocalizedStringsAndPlugin(loaded->name, std::move(strings), std::move(mutated)); !staged) {
                return std::unexpected(staged.error());
            }
        } else {
            stagePluginMutationLocked(*loaded, std::move(mutated));
        }
        return nlohmann::json("Set " + std::to_string(entries->body.size()) + " body text(s) and " +
                              std::to_string(entries->items.size()) + " menu item(s) on " + key->to_string() + " in " +
                              pluginName + ". Call save_plugin to persist.");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TerminalWriteFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
