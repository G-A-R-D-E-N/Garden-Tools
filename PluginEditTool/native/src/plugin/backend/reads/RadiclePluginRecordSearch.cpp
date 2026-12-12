#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/graph/record_search.hpp>
#include <fo4/io/path_text.hpp>

namespace fo4ide::plugin {
using namespace support;

namespace {

std::unordered_map<std::uint32_t, std::string> buildSearchNameMap(
    const std::vector<fo4::env::PluginStringTable>& tables) {
    std::unordered_map<std::uint32_t, std::string> names;
    std::size_t total = 0;
    for (const auto& table : tables) {
        if (table.source == fo4::env::StringSource::normal) total += table.table.entries.size();
    }
    names.reserve(total);
    for (const auto& table : tables) {
        if (table.source != fo4::env::StringSource::normal) continue;
        for (const auto& entry : table.table.entries) {
            const auto [it, inserted] = names.try_emplace(entry.id);
            if (inserted) it->second = displayText(entry.text);
        }
    }
    return names;
}

Result<void> applyRecordFlagFilter(fo4::RecordSearchQuery& query, const std::string& text) {
    std::istringstream stream(text);
    for (std::string name; std::getline(stream, name, ',');) {
        if (name == "persistent") query.persistent = true;
        else if (name == "initially_disabled") query.initially_disabled = true;
        else if (name == "visible_when_distant") query.visible_when_distant = true;
        else if (name == "injected") query.injected = true;
        else return std::unexpected(Error{"InvalidSearch", "unknown record flag filter: " + name});
    }
    return {};
}

}

std::shared_ptr<const RadiclePluginBackend::SearchNameMap> RadiclePluginBackend::searchNameTables(
    const LoadedPlugin& loaded) const {
    std::vector<SearchNameStamp> stamps;
    bool stamped = true;
    try {
        auto candidates = stringArchiveCandidates(loaded);
        stamps.insert(stamps.end(), candidates.stamps.begin(), candidates.stamps.end());
        const auto prefix = fo4::text::fold(fo4::io::utf8(loaded.path.stem())) + "_en.";
        std::vector<std::filesystem::path> directories{loaded.path.parent_path() / "Strings"};
        if (!dataDirectory_.empty()) directories.push_back(dataDirectory_ / "Strings");
        for (const auto& directory : directories) {
            std::error_code ec;
            for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
                if (!fo4::text::fold(fo4::io::utf8(it->path().filename())).starts_with(prefix)) continue;
                std::error_code statEc;
                stamps.emplace_back(it->path(), std::filesystem::file_size(it->path(), statEc),
                                    std::filesystem::last_write_time(it->path(), statEc));
            }
        }
        std::sort(stamps.begin(), stamps.end());
    } catch (const std::exception&) {
        stamped = false;
    }

    const auto cacheable = stamped && !hasStagedStringTables(loaded.name);
    if (cacheable) {
        std::scoped_lock lock(searchNamesMutex_);
        const auto found = searchNames_.find(loaded.path);
        if (found != searchNames_.end() && found->second.stamps == stamps) return found->second.names;
    }
    auto read = readStringTables(loaded, "en");
    const auto names = std::make_shared<const SearchNameMap>(
        read ? buildSearchNameMap(*read) : SearchNameMap{});
    if (cacheable && read) {
        std::scoped_lock lock(searchNamesMutex_);
        searchNames_.insert_or_assign(loaded.path, SearchNameCache{std::move(stamps), names});
    }
    return names;
}

Result<nlohmann::json> RadiclePluginBackend::searchRecords(const nlohmann::json& arguments) const {
    constexpr std::size_t maxResults = 500;
    const auto language = stringLanguage(arguments, 9);
    if (!language) return std::unexpected(language.error());
    fo4::RecordSearchQuery query;
    query.text = stringArgument(arguments, 0);
    query.form_id = stringArgument(arguments, 2);
    query.editor_id = stringArgument(arguments, 3);
    query.editor_id_pattern = stringArgument(arguments, 4);
    query.display_name = stringArgument(arguments, 5);
    query.field_value = stringArgument(arguments, 6);
    query.text_is_regex = boolArgument(arguments, 10) || boolArgument(arguments, 2);
    constexpr std::size_t maxPatternLength = 256;
    if (query.text_is_regex && query.text.size() > maxPatternLength) {
        return std::unexpected(Error{"InvalidRegex", "pattern is longer than 256 characters"});
    }
    query.limit = maxResults;
    if (const auto requested = integerArgument<std::size_t>(arguments, 8); requested && *requested > 0) {
        query.limit = std::min(*requested, maxResults);
    }

    nlohmann::json rows = nlohmann::json::array();
    std::istringstream typeStream(stringArgument(arguments, 1));
    for (std::string type; std::getline(typeStream, type, ',');) {
        if (type.size() != 4) return nlohmann::json(rows.dump());
        query.signatures.push_back(fo4::Signature::from_string(type));
    }
    std::istringstream pluginStream(stringArgument(arguments, 12));
    for (std::string name; std::getline(pluginStream, name, ',');) {
        if (!name.empty()) query.plugins.push_back(std::move(name));
    }
    query.deleted = boolArgument(arguments, 13);
    query.itm = boolArgument(arguments, 14);
    query.offset = integerArgument<std::size_t>(arguments, 15).value_or(0);
    if (auto flagged = applyRecordFlagFilter(query, stringArgument(arguments, 16)); !flagged) {
        return std::unexpected(flagged.error());
    }
    std::istringstream baseStream(stringArgument(arguments, 17));
    for (std::string type; std::getline(baseStream, type, ',');) {
        if (type.size() != 4) return std::unexpected(Error{"InvalidSearch", "base type '" + type + "' is not four characters"});
        query.base_signatures.push_back(fo4::Signature::from_string(type));
    }
    auto roles = conflictRoleFilter(stringArgument(arguments, 11));
    if (!roles) return std::unexpected(roles.error());
    query.conflict_roles = std::move(*roles);

    auto categories = conflictCategoryFilter(stringArgument(arguments, 7));
    if (!categories) return std::unexpected(categories.error());
    query.conflict_categories = std::move(*categories);

    OpLock lock(*this, OpLock::Mode::Read);
    const bool needsGraph = !query.conflict_categories.empty() || !query.conflict_roles.empty() || query.itm;
    const fo4::ConflictGraph* graph = needsGraph ? &*graph_ : nullptr;
    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& loaded : plugins_) loadOrder.push_back(&loaded.plugin);

    std::vector<std::shared_ptr<const SearchNameMap>> tables(plugins_.size());
    const auto resolveName = [&](std::size_t index, std::uint32_t id) -> std::optional<std::string> {
        auto& cached = tables[index];
        if (!cached) {
            if (*language == "en") {
                cached = searchNameTables(plugins_[index]);
            } else {
                auto read = readStringTables(plugins_[index], *language);
                cached = std::make_shared<const SearchNameMap>(
                    read ? buildSearchNameMap(*read) : SearchNameMap{});
            }
        }
        const auto found = cached->find(id);
        if (found == cached->end()) return std::nullopt;
        return found->second;
    };

    fo4::RecordSearchResult found;
    try {
        found = fo4::search_records(loadOrder, query, graph, {}, resolveName);
    } catch (const std::invalid_argument& error) {
        return std::unexpected(Error{"InvalidSearch", error.what()});
    } catch (const std::regex_error& error) {
        return std::unexpected(Error{"InvalidRegex", error.what()});
    }
    for (const auto& hit : found.hits) {
        rows.push_back({
            {"FormKey", hit.key.to_string()},
            {"EditorID", hit.editor_id},
            {"Name", hit.display_name},
            {"Type", hit.signature.to_string()},
            {"Plugin", plugins_[hit.plugin_index].name}
        });
    }
    return nlohmann::json(rows.dump());
}

}  // namespace fo4ide::plugin
