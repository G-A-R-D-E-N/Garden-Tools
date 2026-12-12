#pragma once

#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4/text/encoding.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <fo4/checks/conflict_kind.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/schema/form_links.hpp>

namespace fo4ide::plugin::support {

inline std::optional<float> finiteFloat(const nlohmann::json& value) {
    if (!value.is_number()) return std::nullopt;
    const auto number = value.get<double>();
    if (!std::isfinite(number) || number < -static_cast<double>(std::numeric_limits<float>::max()) ||
        number > static_cast<double>(std::numeric_limits<float>::max())) return std::nullopt;
    return static_cast<float>(number);
}

fo4::Plugin emptyPluginFor(std::string_view fileName);
std::optional<Error> newPluginNameError(std::string_view fileName);

bool sameLocalizedPath(const std::filesystem::path& left, const std::filesystem::path& right);
bool sameLocalizedSpelling(const std::filesystem::path& left, const std::filesystem::path& right);

struct EslSlots {
    std::uint32_t first;
    std::uint32_t last;
    std::size_t capacity;
    std::string range;
};

inline constexpr const char* lightFlagHint =
    "Run masters.SetLight to flag the plugin light; Radicle does not flag it from a .esl file name.";

inline std::string stringArgument(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size() || !args[index].is_string()) return {};
    return args[index].get<std::string>();
}

inline bool boolArgument(const nlohmann::json& args, std::size_t index, bool fallback = false) {
    if (!args.is_array() || index >= args.size() || !args[index].is_boolean()) return fallback;
    return args[index].get<bool>();
}

inline bool tryBoolArgument(const nlohmann::json& args, std::size_t index, bool& value) {
    if (!args.is_array() || index >= args.size() || !args[index].is_boolean()) return false;
    value = args[index].get<bool>();
    return true;
}

inline std::string localHex(std::uint32_t value) {
    return std::format("{:06X}", value);
}

inline nlohmann::json argumentAt(const nlohmann::json& args, std::size_t index) {
    return args.is_array() && index < args.size() ? args[index] : nlohmann::json();
}

template <class T>
std::optional<T> integerValue(const nlohmann::json& value) {
    if (!value.is_number_integer()) return std::nullopt;
    if (value.is_number_unsigned()) {
        const auto raw = value.get<std::uint64_t>();
        if (!std::in_range<T>(raw)) return std::nullopt;
        return static_cast<T>(raw);
    }
    const auto raw = value.get<std::int64_t>();
    if (!std::in_range<T>(raw)) return std::nullopt;
    return static_cast<T>(raw);
}

template <class T>
std::optional<T> integerArgument(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size()) return std::nullopt;
    return integerValue<T>(args[index]);
}

template <class T>
std::optional<T> integerField(const nlohmann::json& object, const char* name) {
    if (!object.is_object() || !object.contains(name)) return std::nullopt;
    return integerValue<T>(object.at(name));
}

inline std::string stringField(const nlohmann::json& object, const char* name) {
    if (!object.is_object() || !object.contains(name) || !object.at(name).is_string()) return {};
    return object.at(name).get<std::string>();
}

inline nlohmann::json dumpPayload(const nlohmann::json& payload) {
    return nlohmann::json(payload.dump());
}

inline bool parseIndex(std::string_view text, std::size_t& value) {
    if (text.empty()) return false;
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    const auto [ptr, error] = std::from_chars(begin, end, value, 10);
    return error == std::errc{} && ptr == end;
}

struct AuthoringPath {
    fo4::Signature signature{};
    std::optional<std::size_t> occurrence;
};

inline std::optional<AuthoringPath> parseAuthoringPath(std::string_view path) {
    constexpr std::string_view prefix = "Authoring\\";
    if (!path.starts_with(prefix)) return std::nullopt;
    path.remove_prefix(prefix.size());
    if (path.size() < 4) return std::nullopt;
    AuthoringPath result{fo4::Signature::from_string(path.substr(0, 4)), std::nullopt};
    if (path.size() > 4) {
        if (path[4] != '[' || path.back() != ']') return std::nullopt;
        std::size_t index = 0;
        if (!parseIndex(path.substr(5, path.size() - 6), index)) return std::nullopt;
        result.occurrence = index;
    }
    return result;
}

inline Result<std::string> stringLanguage(const nlohmann::json& arguments, std::size_t index = 1) {
    auto language = stringArgument(arguments, index);
    if (language.empty()) return std::string("en");
    const bool valid = std::all_of(language.begin(), language.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0;
    });
    if (!valid) {
        return std::unexpected(Error{
            "InvalidStringLanguage",
            "string table language must be an alphanumeric token"
        });
    }
    return fo4::text::fold(language);
}

inline std::string displayText(const std::vector<std::byte>& bytes) {
    return fo4::text::bytes_to_utf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

inline Result<fo4::FormKey> formKeyArgument(std::string_view text) {
    if (text.empty()) return std::unexpected(Error{"FormKeyMissing", "FormKey is empty"});
    try {
        return fo4::FormKey::parse(text);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }
}

inline nlohmann::json formKeyJson(const fo4::FormKey& key) {
    return key == fo4::FormKey{} ? nlohmann::json(nullptr) : nlohmann::json(key.to_string());
}

template <class Plugins>
Result<const fo4::Plugin*> winningPlugin(const Plugins& plugins, const fo4::FormKey& key) {
    for (auto it = plugins.rbegin(); it != plugins.rend(); ++it) {
        const auto* record = fo4::find_record(it->plugin, key);
        if (record == nullptr) continue;
        if (record->header.flags.is_deleted()) {
            return std::unexpected(Error{
                "RecordDeleted",
                "The winning version of " + key.to_string() + " is deleted in " + it->name
            });
        }
        return &it->plugin;
    }
    return std::unexpected(Error{"RecordNotFound", "Record not found: " + key.to_string()});
}

// Constraint: the plugins must outlive the returned lookup and stay unmodified while it is used.
template <class Plugins>
fo4::FormLinkTypeLookup loadOrderTypeLookup(const Plugins& plugins) {
    auto indexes = std::make_shared<std::map<fo4::PluginKey, fo4::RecordIndex>>();
    return [&plugins, indexes](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
        auto held = indexes->find(key.owner());
        if (held == indexes->end()) {
            const auto owner = std::find_if(plugins.begin(), plugins.end(), [&](const auto& loaded) {
                return loaded.plugin.key == key.owner();
            });
            if (owner == plugins.end()) return std::nullopt;
            held = indexes->try_emplace(key.owner(), owner->plugin).first;
        }
        const auto* record = held->second.find(key);
        if (record == nullptr) return std::nullopt;
        return record->header.signature;
    };
}

struct MasterOrderError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

inline Error exceptionError(std::string code, const std::exception& error) {
    if (dynamic_cast<const MasterOrderError*>(&error) != nullptr) return Error{"MasterOrder", error.what()};
    return Error{std::move(code), error.what()};
}

template <class Plugins>
void ensureOwnerMaster(fo4::Plugin& plugin, const fo4::PluginKey& owner, const Plugins& plugins) {
    if (owner.empty() || owner == plugin.key) return;
    for (const auto& master : plugin.header.masters) {
        if (master.key == owner) return;
    }
    const auto loadIndex = [&plugins](const fo4::PluginKey& key) -> std::optional<std::size_t> {
        for (std::size_t index = 0; index < plugins.size(); ++index) {
            if (plugins[index].plugin.key == key) return index;
        }
        return std::nullopt;
    };
    const auto ownerIndex = loadIndex(owner);
    if (!ownerIndex) return;
    const auto targetIndex = loadIndex(plugin.key);
    if (targetIndex && *targetIndex <= *ownerIndex) {
        throw MasterOrderError(
            "Master " + std::string(owner.filename()) + " does not load before " +
            std::string(plugin.key.filename()) + "; a master must precede the plugin that declares it");
    }
    const auto kind = fo4::classify_plugin_kind(plugins[*ownerIndex].plugin.header.tes4_flags, owner);
    std::vector<fo4::MasterDescriptor> masters;
    masters.reserve(plugin.header.masters.size() + 1);
    bool placed = false;
    for (const auto& master : plugin.header.masters) {
        if (!placed) {
            const auto declaredIndex = loadIndex(master.key);
            if (declaredIndex && *declaredIndex > *ownerIndex) {
                masters.push_back({owner, kind});
                placed = true;
            }
        }
        masters.push_back({master.key, master.kind});
    }
    if (!placed) masters.push_back({owner, kind});
    plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
}

inline const fo4::Record* topLevelRecord(const fo4::Plugin& plugin, const fo4::FormKey& key) {
    for (const auto& group : plugin.groups) {
        if (group.header.group_type != static_cast<std::int32_t>(fo4::GroupType::top)) continue;
        for (const auto& child : group.children) {
            const auto* record = std::get_if<fo4::Record>(&child);
            if (record != nullptr && record->form_key == key) return record;
        }
    }
    return nullptr;
}

inline std::string editorId(const fo4::Record& record) {
    const auto data = record.subrecords.first_nonempty_data(fo4::sig_edid);
    if (!data) return {};
    const auto* begin = reinterpret_cast<const char*>(data->data());
    const auto* end = begin + data->size();
    const auto* nul = std::find(begin, end, '\0');
    return fo4::text::windows1252_to_utf8(std::string(begin, nul));
}

inline Result<std::string> encodeEditorId(std::string_view utf8) {
    auto stored = fo4::text::utf8_to_windows1252(utf8);
    if (!stored) {
        return std::unexpected(Error{
            "InvalidEditorId",
            "EditorID is not valid UTF-8 text representable in Windows-1252"
        });
    }
    return std::move(*stored);
}

inline std::string asciiLower(std::string_view value) {
    std::string out(value);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

inline bool officialPluginName(std::string_view name) {
    const auto lower = asciiLower(name);
    if (lower == "fallout4.esm" ||
        lower == "dlcrobot.esm" ||
        lower == "dlccoast.esm" ||
        lower == "dlcworkshop01.esm" ||
        lower == "dlcworkshop02.esm" ||
        lower == "dlcworkshop03.esm" ||
        lower == "dlcnukaworld.esm" ||
        lower == "dlcultrahighresolution.esm") {
        return true;
    }
    return lower.starts_with("cc") &&
           (lower.ends_with(".esm") || lower.ends_with(".esp") || lower.ends_with(".esl"));
}

inline std::string joinNames(const std::vector<std::string>& names) {
    std::string out;
    for (const auto& name : names) {
        if (!out.empty()) out += ", ";
        out += name;
    }
    return out;
}

inline EslSlots eslSlots(const fo4::Plugin& plugin) {
    fo4::Plugin targetPolicy;
    targetPolicy.header = plugin.header;
    targetPolicy.header.tes4_flags = fo4::RecordFlags{
        targetPolicy.header.tes4_flags.value() | fo4::RecordFlags::small_file};
    const auto [first, last] = fo4::local_form_id_range(targetPolicy);
    return {first, last, last - first + 1u, std::format("0x{:03X}-0x{:03X}", first, last)};
}

inline std::string lightFlagAdvice(const fo4::Plugin& plugin) {
    return fo4::classify_plugin_kind(plugin.header.tes4_flags, plugin.key) == fo4::PluginKind::light
        ? std::string{} : " " + std::string(lightFlagHint);
}

inline std::optional<fo4::ConflictCategory> conflictCategoryNamed(std::string_view name) {
    constexpr std::array categories{fo4::ConflictCategory::unknown, fo4::ConflictCategory::only_one,
                                    fo4::ConflictCategory::no_conflict, fo4::ConflictCategory::benign,
                                    fo4::ConflictCategory::override_, fo4::ConflictCategory::conflict,
                                    fo4::ConflictCategory::critical};
    for (const auto category : categories) {
        if (fo4::conflict_category_name(category) == name) return category;
    }
    return std::nullopt;
}

inline Result<std::vector<fo4::ConflictCategory>> conflictCategoryFilter(const std::string& text) {
    std::vector<fo4::ConflictCategory> categories;
    std::istringstream stream(text);
    for (std::string name; std::getline(stream, name, ',');) {
        const auto category = conflictCategoryNamed(name);
        if (!category) return std::unexpected(Error{"InvalidConflictCategory", "unknown conflict category: " + name});
        categories.push_back(*category);
    }
    return categories;
}

inline Result<std::vector<fo4::ConflictRole>> conflictRoleFilter(const std::string& text) {
    constexpr std::array roles{fo4::ConflictRole::unknown, fo4::ConflictRole::ignored,
                               fo4::ConflictRole::identical_to_master, fo4::ConflictRole::only_one,
                               fo4::ConflictRole::master, fo4::ConflictRole::benign,
                               fo4::ConflictRole::override_, fo4::ConflictRole::identical_to_master_wins,
                               fo4::ConflictRole::wins, fo4::ConflictRole::loses};
    std::vector<fo4::ConflictRole> out;
    std::istringstream stream(text);
    for (std::string name; std::getline(stream, name, ',');) {
        const auto found = std::find_if(roles.begin(), roles.end(),
                                        [&](fo4::ConflictRole role) { return fo4::conflict_role_name(role) == name; });
        if (found == roles.end()) return std::unexpected(Error{"InvalidConflictRole", "unknown conflict role: " + name});
        out.push_back(*found);
    }
    return out;
}

}

namespace fo4ide::plugin {

// Requires a NAVM record; an unreadable geometry yields one critical row instead of throwing.
nlohmann::json navmeshProblemRows(const fo4::Record& record);

}  // namespace fo4ide::plugin
