#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstdio>
#include <set>
#include <system_error>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4/checks/modgroups.hpp>

namespace fo4ide::plugin {

namespace {

using support::asciiLower;

std::string crcText(std::uint32_t crc) {
    char digits[9]{};
    std::snprintf(digits, sizeof(digits), "%08X", static_cast<unsigned>(crc));
    return digits;
}

std::optional<std::uint32_t> crcValue(const nlohmann::json& value) {
    if (value.is_number_unsigned()) {
        const auto raw = value.get<std::uint64_t>();
        if (raw > 0xFFFFFFFFull) return std::nullopt;
        return static_cast<std::uint32_t>(raw);
    }
    if (!value.is_string()) return std::nullopt;
    auto text = value.get<std::string>();
    if (!text.empty() && text.front() == '$') text.erase(text.begin());
    if (text.empty() || text.size() > 8) return std::nullopt;
    std::uint32_t out = 0;
    for (const char c : text) {
        std::uint32_t digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
        else return std::nullopt;
        out = (out << 4) | digit;
    }
    return out;
}

bool plainFilename(const std::string& name) {
    return !name.empty() && name.find_first_of("/\\:*?\"<>|") == std::string::npos;
}

nlohmann::json itemJson(const fo4::ModGroupItem& item) {
    nlohmann::json crcs = nlohmann::json::array();
    for (const auto crc : item.crc32s) crcs.push_back(crcText(crc));
    return {
        {"file", item.filename}, {"crcs", std::move(crcs)}, {"optional", item.optional},
        {"target", item.target}, {"source", item.source}, {"forbidden", item.forbidden},
        {"ignoreOrder", item.ignore_order}, {"ignoreOrderInBlock", item.ignore_order_in_block},
    };
}

nlohmann::json groupJson(const fo4::ModGroup& group) {
    nlohmann::json items = nlohmann::json::array();
    for (const auto& item : group.items) items.push_back(itemJson(item));
    return {{"name", group.name}, {"enabled", group.enabled}, {"items", std::move(items)}};
}

Result<fo4::ModGroup> groupFromJson(const nlohmann::json& json) {
    const auto bad = [](std::string message) {
        return std::unexpected(Error{"InvalidModGroup", std::move(message)});
    };
    if (!json.is_object()) return bad("a ModGroup must be an object");
    fo4::ModGroup group;
    group.name = support::stringField(json, "name");
    if (group.name.empty() || group.name.find_first_of("[]\r\n") != std::string::npos) {
        return bad("a ModGroup needs a name without brackets or line breaks");
    }
    group.enabled = !json.contains("enabled") || !json.at("enabled").is_boolean() || json.at("enabled").get<bool>();
    if (!json.contains("items") || !json.at("items").is_array()) return bad("ModGroup '" + group.name + "' needs an items array");
    const auto flag = [](const nlohmann::json& item, const char* name, bool fallback) {
        return item.contains(name) && item.at(name).is_boolean() ? item.at(name).get<bool>() : fallback;
    };
    for (const auto& entry : json.at("items")) {
        if (!entry.is_object()) return bad("ModGroup '" + group.name + "' has an item that is not an object");
        fo4::ModGroupItem item;
        item.filename = support::stringField(entry, "file");
        if (!plainFilename(item.filename)) return bad("ModGroup '" + group.name + "' has an invalid plugin name: " + item.filename);
        item.optional = flag(entry, "optional", false);
        item.forbidden = flag(entry, "forbidden", false);
        item.target = !item.forbidden && flag(entry, "target", true);
        item.source = !item.forbidden && flag(entry, "source", true);
        item.ignore_order = flag(entry, "ignoreOrder", false);
        item.ignore_order_in_block = flag(entry, "ignoreOrderInBlock", false);
        if (entry.contains("crcs")) {
            if (!entry.at("crcs").is_array()) return bad("crcs of '" + item.filename + "' must be an array");
            for (const auto& crc : entry.at("crcs")) {
                const auto value = crcValue(crc);
                if (!value) return bad("invalid CRC-32 for '" + item.filename + "'");
                item.crc32s.push_back(*value);
            }
        }
        group.items.push_back(std::move(item));
    }
    return group;
}

Result<std::vector<fo4::ModGroup>> groupsFromJson(const nlohmann::json& json) {
    if (!json.is_array()) return std::unexpected(Error{"InvalidModGroup", "ModGroups must be an array"});
    std::vector<fo4::ModGroup> out;
    std::set<std::string> names;
    for (const auto& entry : json) {
        auto group = groupFromJson(entry);
        if (!group) return std::unexpected(group.error());
        if (!names.insert(asciiLower(group->name)).second) {
            return std::unexpected(Error{"InvalidModGroup", "Duplicate ModGroup name: " + group->name});
        }
        out.push_back(std::move(*group));
    }
    return out;
}

nlohmann::json groupsJson(const std::vector<fo4::ModGroup>& groups) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& group : groups) out.push_back(groupJson(group));
    return out;
}

nlohmann::json jsonArgument(const nlohmann::json& arguments, std::size_t index) {
    auto value = support::argumentAt(arguments, index);
    if (value.is_string()) {
        auto parsed = nlohmann::json::parse(value.get<std::string>(), nullptr, false);
        if (!parsed.is_discarded()) return parsed;
    }
    return value;
}

std::string profileKey(const RadiclePluginBackend::ModGroupsStore& store) {
    auto name = store.profile ? store.profile() : std::string{};
    return name.empty() ? "default" : name;
}

}  // namespace

void RadiclePluginBackend::setModGroupsStore(ModGroupsStore store) {
    modGroupsStore_ = std::move(store);
}

std::vector<fo4::ModGroup> RadiclePluginBackend::storedModGroups() const {
    if (!modGroupsStore_.load) return {};
    const auto stored = modGroupsStore_.load(profileKey(modGroupsStore_));
    if (!stored.is_array()) return {};
    auto groups = groupsFromJson(stored);
    return groups ? std::move(*groups) : std::vector<fo4::ModGroup>{};
}

std::vector<fo4::ModGroup> RadiclePluginBackend::effectiveModGroupsLocked(std::set<std::string>* fileNames) const {
    std::vector<std::filesystem::path> paths;
    for (const auto& loaded : plugins_) {
        if (!loaded.path.empty()) paths.push_back(loaded.path);
    }
    auto groups = fo4::load_mod_groups_beside(paths);
    std::set<std::string> fromFiles;
    for (const auto& group : groups) fromFiles.insert(asciiLower(group.name));
    for (auto& stored : storedModGroups()) {
        const auto same = std::find_if(groups.begin(), groups.end(), [&](const fo4::ModGroup& existing) {
            return asciiLower(existing.name) == asciiLower(stored.name);
        });
        if (same == groups.end()) {
            groups.push_back(std::move(stored));
        } else if (stored.items.empty()) {
            same->enabled = stored.enabled;
        } else {
            fromFiles.erase(asciiLower(stored.name));
            *same = std::move(stored);
        }
    }
    if (fileNames != nullptr) *fileNames = std::move(fromFiles);
    return groups;
}

std::vector<fo4::ModGroupModule> RadiclePluginBackend::modGroupModulesLocked(
    const std::vector<fo4::ModGroup>& groups, bool allItems) const {
    std::set<std::string> needCrc;
    for (const auto& group : groups) {
        for (const auto& item : group.items) {
            if (allItems || !item.crc32s.empty()) needCrc.insert(asciiLower(item.filename));
        }
    }
    std::vector<fo4::ModGroupModule> modules;
    modules.reserve(plugins_.size());
    std::lock_guard cacheLock(modGroupCrcMutex_);
    for (std::size_t index = 0; index < plugins_.size(); ++index) {
        const auto& loaded = plugins_[index];
        std::uint32_t crc = 0;
        if (needCrc.contains(asciiLower(loaded.name)) && !loaded.path.empty()) {
            std::error_code sizeEc;
            std::error_code timeEc;
            const auto size = std::filesystem::file_size(loaded.path, sizeEc);
            const auto written = std::filesystem::last_write_time(loaded.path, timeEc);
            if (!sizeEc && !timeEc) {
                auto& entry = modGroupCrcCache_[loaded.path];
                if (entry.size != size || entry.written != written || entry.crc == 0) {
                    entry.crc = fo4::file_crc32(loaded.path).value_or(0);
                    entry.size = size;
                    entry.written = written;
                }
                crc = entry.crc;
            }
        }
        modules.push_back(fo4::ModGroupModule{loaded.plugin.key, index, crc});
    }
    return modules;
}

std::vector<fo4::ModGroupHide> RadiclePluginBackend::modGroupHidesLocked() const {
    const auto groups = effectiveModGroupsLocked();
    if (groups.empty()) return {};
    return fo4::active_mod_group_hides(groups, modGroupModulesLocked(groups, false));
}

namespace {

nlohmann::json describeGroups(const std::vector<fo4::ModGroup>& groups,
                              const std::vector<fo4::ModGroupModule>& modules,
                              const std::string& profile,
                              const std::set<std::string>& fileNames) {
    nlohmann::json rows = nlohmann::json::array();
    for (const auto& group : groups) {
        const auto status = fo4::check_mod_group(group, modules);
        auto row = groupJson(group);
        row["source"] = fileNames.contains(asciiLower(group.name)) ? "file" : "profile";
        row["valid"] = status.valid;
        row["present"] = status.present;
        row["active"] = status.valid && group.enabled;
        auto messages = nlohmann::json::array();
        for (const auto& message : status.messages) {
            messages.push_back({{"level", std::string(fo4::mod_group_level_name(message.level))}, {"text", message.text}});
        }
        row["messages"] = std::move(messages);
        auto items = nlohmann::json::array();
        for (const auto& item : group.items) {
            auto entry = itemJson(item);
            const auto module = std::find_if(modules.begin(), modules.end(), [&](const fo4::ModGroupModule& candidate) {
                return asciiLower(candidate.key.filename()) == asciiLower(item.filename);
            });
            entry["loaded"] = module != modules.end();
            entry["currentCrc"] = module != modules.end() && module->crc32 != 0 ? nlohmann::json(crcText(module->crc32)) : nlohmann::json(nullptr);
            items.push_back(std::move(entry));
        }
        row["items"] = std::move(items);
        rows.push_back(std::move(row));
    }
    const auto hides = fo4::active_mod_group_hides(groups, modules);
    auto hideRows = nlohmann::json::array();
    for (const auto& hide : hides) {
        hideRows.push_back({{"source", std::string(hide.source.filename())}, {"target", std::string(hide.target.filename())}});
    }
    return {{"profile", profile}, {"groups", std::move(rows)}, {"hides", std::move(hideRows)},
            {"text", fo4::format_mod_groups(groups)}};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getModGroups(const nlohmann::json&) const {
    OpLock lock(*this, OpLock::Mode::Read);
    std::set<std::string> fileNames;
    const auto groups = effectiveModGroupsLocked(&fileNames);
    return describeGroups(groups, modGroupModulesLocked(groups, true), profileKey(modGroupsStore_), fileNames);
}

Result<nlohmann::json> RadiclePluginBackend::setModGroups(const nlohmann::json& arguments) {
    if (!modGroupsStore_.save) {
        return std::unexpected(Error{"ModGroupsStoreUnavailable", "ModGroups cannot be saved without a settings store"});
    }
    const auto rows = jsonArgument(arguments, 0);
    auto groups = groupsFromJson(rows);
    if (!groups) return std::unexpected(groups.error());
    nlohmann::json stored = nlohmann::json::array();
    for (std::size_t index = 0; index < groups->size(); ++index) {
        const auto& group = (*groups)[index];
        if (rows[index].value("source", std::string{}) != "file") {
            stored.push_back(groupJson(group));
        } else if (!group.enabled) {
            stored.push_back({{"name", group.name}, {"enabled", false}, {"items", nlohmann::json::array()}});
        }
    }
    if (auto saved = modGroupsStore_.save(profileKey(modGroupsStore_), std::move(stored)); !saved) {
        return std::unexpected(saved.error());
    }
    return getModGroups(nlohmann::json::array());
}

Result<nlohmann::json> RadiclePluginBackend::importModGroups(const nlohmann::json& arguments) {
    if (!modGroupsStore_.save) {
        return std::unexpected(Error{"ModGroupsStoreUnavailable", "ModGroups cannot be saved without a settings store"});
    }
    const auto text = support::stringArgument(arguments, 0);
    const bool replace = support::boolArgument(arguments, 1, false);
    auto imported = fo4::parse_mod_groups(text);
    if (imported.empty()) {
        return std::unexpected(Error{"NoModGroupsFound", "No [Name] sections were found in the .modgroups text"});
    }
    if (modGroupsStore_.load) {
        const auto raw = modGroupsStore_.load(profileKey(modGroupsStore_));
        if (raw.is_array() && !raw.empty() && !groupsFromJson(raw)) {
            return std::unexpected(Error{"InvalidModGroup", "Stored ModGroups are unreadable; import refused so they are not overwritten"});
        }
    }
    const auto previous = storedModGroups();
    auto groups = replace ? std::vector<fo4::ModGroup>{} : previous;
    const auto find = [](std::vector<fo4::ModGroup>& list, const std::string& name) {
        return std::find_if(list.begin(), list.end(), [&](const fo4::ModGroup& existing) {
            return asciiLower(existing.name) == asciiLower(name);
        });
    };
    for (auto& incoming : imported) {
        if (const auto old = std::find_if(previous.begin(), previous.end(), [&](const fo4::ModGroup& existing) {
                return asciiLower(existing.name) == asciiLower(incoming.name);
            });
            old != previous.end()) {
            incoming.enabled = old->enabled;
        }
        const auto same = find(groups, incoming.name);
        if (same == groups.end()) {
            groups.push_back(std::move(incoming));
        } else {
            *same = std::move(incoming);
        }
    }
    auto stored = groupsJson(groups);
    if (auto valid = groupsFromJson(stored); !valid) return std::unexpected(valid.error());
    if (auto saved = modGroupsStore_.save(profileKey(modGroupsStore_), std::move(stored)); !saved) {
        return std::unexpected(saved.error());
    }
    auto result = getModGroups(nlohmann::json::array());
    if (result && result->is_object()) (*result)["imported"] = imported.size();
    return result;
}

Result<nlohmann::json> RadiclePluginBackend::updateModGroupCrcs(const nlohmann::json& arguments) {
    if (!modGroupsStore_.save) {
        return std::unexpected(Error{"ModGroupsStoreUnavailable", "ModGroups cannot be saved without a settings store"});
    }
    const auto name = support::stringArgument(arguments, 0);
    const bool add = support::boolArgument(arguments, 1, true);
    const bool update = support::boolArgument(arguments, 2, true);
    auto groups = storedModGroups();
    std::size_t changed = 0;
    bool found = name.empty();
    {
        OpLock lock(*this, OpLock::Mode::Read);
        std::set<std::string> fileNames;
        effectiveModGroupsLocked(&fileNames);
        const auto modules = modGroupModulesLocked(groups, true);
        for (auto& group : groups) {
            if (!name.empty() && asciiLower(group.name) != asciiLower(name)) continue;
            if (fileNames.contains(asciiLower(group.name))) continue;
            found = true;
            if (fo4::update_mod_group_crcs(group, modules, add, update)) ++changed;
        }
    }
    if (!found) return std::unexpected(Error{"ModGroupNotFound", "No ModGroup of this profile is named '" + name + "' (groups from .modgroups files are read only)"});
    if (changed != 0) {
        if (auto saved = modGroupsStore_.save(profileKey(modGroupsStore_), groupsJson(groups)); !saved) {
            return std::unexpected(saved.error());
        }
    }
    auto result = getModGroups(nlohmann::json::array());
    if (result && result->is_object()) (*result)["changedGroups"] = changed;
    return result;
}

}  // namespace fo4ide::plugin
