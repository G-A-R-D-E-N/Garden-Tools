#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <fo4/environment/strings.hpp>
#include <fo4/graph/text_search.hpp>

namespace fo4ide::plugin {
using namespace support;

namespace {

constexpr std::size_t maxFindTextResults = 2000;
constexpr std::size_t maxFindTextLength = 256;

}

Result<nlohmann::json> RadiclePluginBackend::cancelFindText(const nlohmann::json& arguments) const {
    const auto searchId = integerArgument<std::uint64_t>(arguments, 0).value_or(0);
    auto seen = findTextCancelledId_.load();
    while (seen < searchId && !findTextCancelledId_.compare_exchange_weak(seen, searchId)) {}
    return nlohmann::json("");
}

Result<nlohmann::json> RadiclePluginBackend::findText(const nlohmann::json& arguments) const {
    fo4::TextSearchQuery query;
    query.text = stringArgument(arguments, 0);
    if (query.text.empty()) return std::unexpected(Error{"InvalidSearch", "text to find is empty"});
    if (query.text.size() > maxFindTextLength) {
        return std::unexpected(Error{"InvalidSearch", "text to find is longer than 256 characters"});
    }
    const auto searchId = integerArgument<std::uint64_t>(arguments, 1).value_or(0);
    query.limit = maxFindTextResults;
    if (const auto requested = integerArgument<std::size_t>(arguments, 2); requested && *requested > 0) {
        query.limit = std::min(*requested, maxFindTextResults);
    }
    const auto language = stringLanguage(arguments, 3);
    if (!language) return std::unexpected(language.error());

    OpLock lock(*this, OpLock::Mode::Read);
    std::vector<const fo4::Plugin*> loadOrder;
    loadOrder.reserve(plugins_.size());
    for (const auto& loaded : plugins_) loadOrder.push_back(&loaded.plugin);

    std::vector<std::optional<std::unordered_map<std::uint32_t, std::string>>> tables(plugins_.size());
    const auto resolve = [&](std::size_t index, std::uint32_t id) -> std::optional<std::string> {
        auto& cached = tables[index];
        if (!cached) {
            cached.emplace();
            if (auto read = readStringTables(plugins_[index], *language)) {
                for (const auto& table : *read) {
                    for (const auto& entry : table.table.entries) cached->try_emplace(entry.id, displayText(entry.text));
                }
            }
        }
        const auto found = cached->find(id);
        if (found == cached->end()) return std::nullopt;
        return found->second;
    };
    const auto cancelled = [&] { return searchId != 0 && findTextCancelledId_.load() >= searchId; };

    fo4::TextSearchResult found;
    try {
        found = fo4::find_text(loadOrder, query, resolve, cancelled);
    } catch (const std::invalid_argument& error) {
        return std::unexpected(Error{"InvalidSearch", error.what()});
    }

    nlohmann::json hits = nlohmann::json::array();
    for (const auto& hit : found.hits) {
        hits.push_back({
            {"FormKey", hit.key.to_string()},
            {"EditorID", hit.editor_id},
            {"Type", hit.signature.to_string()},
            {"Plugin", plugins_[hit.plugin_index].name},
            {"Field", hit.field},
            {"Excerpt", hit.excerpt}
        });
    }
    return nlohmann::json(nlohmann::json{
        {"Hits", std::move(hits)},
        {"Truncated", found.truncated},
        {"Cancelled", found.cancelled},
        {"Scanned", found.records_scanned}
    }.dump());
}

}
