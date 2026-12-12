#include "../../common/RadiclePluginSupport.hpp"
#include "RadiclePluginCellListCatalog.hpp"

#include <fo4ide/core/JsonInt.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>

namespace fo4ide::plugin {
namespace {

using celllist::CellListEntry;
using celllist::asciiLower;

constexpr std::size_t k_cellListDefaultLimit = 250;
constexpr std::size_t k_cellListMaxLimit = 1000;

}

Result<nlohmann::json> RadiclePluginBackend::listCells(const nlohmann::json& arguments) const {
    const auto options = (arguments.is_array() && !arguments.empty() && arguments[0].is_object())
        ? arguments[0]
        : nlohmann::json::object();

    const std::string queryText = options.contains("query") && options["query"].is_string()
        ? options["query"].get<std::string>()
        : std::string{};
    const std::string kindFilter = options.contains("kind") && options["kind"].is_string()
        ? asciiLower(options["kind"].get<std::string>())
        : std::string{"all"};
    if (kindFilter != "all" && kindFilter != "interior" && kindFilter != "exterior") {
        return std::unexpected(Error{"CellListQueryInvalid", "kind must be all, interior, or exterior"});
    }
    const std::string worldspaceFilter = options.contains("worldspace") && options["worldspace"].is_string()
        ? options["worldspace"].get<std::string>()
        : std::string{};
    const std::string parentGroupFilter = options.contains("parentGroup") && options["parentGroup"].is_string()
        ? options["parentGroup"].get<std::string>()
        : std::string{};
    const std::string pluginFilter = options.contains("plugin") && options["plugin"].is_string()
        ? options["plugin"].get<std::string>()
        : std::string{};
    const std::string sortBy = options.contains("sortBy") && options["sortBy"].is_string()
        ? options["sortBy"].get<std::string>()
        : std::string{"editorId"};
    const std::string sortDir = options.contains("sortDir") && options["sortDir"].is_string()
        ? asciiLower(options["sortDir"].get<std::string>())
        : std::string{"asc"};
    const bool descending = sortDir == "desc";

    std::size_t offset = 0;
    if (options.contains("offset")) {
        const auto parsed = core::jsonInt(options["offset"]);
        if (!parsed || *parsed < 0) {
            return std::unexpected(Error{"CellListQueryInvalid", "offset must be >= 0"});
        }
        offset = static_cast<std::size_t>(*parsed);
    }
    std::size_t limit = k_cellListDefaultLimit;
    if (options.contains("limit")) {
        const auto parsed = core::jsonInt(options["limit"]);
        if (!parsed || *parsed < 1) {
            return std::unexpected(Error{"CellListQueryInvalid", "limit must be >= 1"});
        }
        limit = std::min(static_cast<std::size_t>(*parsed), k_cellListMaxLimit);
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto catalog = cellListCatalog();

        const auto search = fo4::env::parse_cell_search(queryText);
        const bool byRelevance = sortBy == "relevance" && !search.text.empty();
        const std::string worldFilterLower = asciiLower(worldspaceFilter);
        const std::string parentGroupFilterLower = asciiLower(parentGroupFilter);
        const std::string pluginFilterLower = asciiLower(pluginFilter);

        struct GroupSummary {
            const CellListEntry* first{nullptr};
            std::size_t cellCount{0};
        };
        std::unordered_map<std::string_view, GroupSummary> groupsById;

        struct Match {
            const CellListEntry* cell;
            const std::string* sortKey;
            int rank;
        };
        std::vector<Match> matched;
        matched.reserve(std::min<std::size_t>(catalog->cells.size(), 4096));

        for (const auto& entry : catalog->cells) {
            if (kindFilter == "interior" && !entry.interior) continue;
            if (kindFilter == "exterior" && entry.interior) continue;
            if (!pluginFilterLower.empty() && entry.pluginLower != pluginFilterLower) continue;
            if (!worldFilterLower.empty() && entry.worldspaceFormKeyLower != worldFilterLower
                && entry.worldspaceEditorIdLower != worldFilterLower) {
                continue;
            }

            const std::array<std::string_view, 6> searchContext{
                entry.worldspaceEditorId, entry.worldspaceName, entry.locationEditorId,
                entry.locationName, entry.parentGroup, entry.plugin};
            std::optional<std::pair<std::int32_t, std::int32_t>> searchGrid;
            if (entry.gridX && entry.gridY) searchGrid = std::pair{*entry.gridX, *entry.gridY};
            const auto rank = fo4::env::rank_cell_search(search, fo4::env::CellSearchFields{
                .editor_id = entry.editorId,
                .name = entry.name,
                .form_key = entry.formKey,
                .local_form_id = entry.localFormId,
                .grid = searchGrid,
                .context = searchContext});
            if (!rank) continue;

            auto& group = groupsById[entry.groupBucketKey];
            if (group.first == nullptr) group.first = &entry;
            ++group.cellCount;

            if (!parentGroupFilterLower.empty() && entry.parentGroupLower != parentGroupFilterLower
                && entry.locationFormKeyLower != parentGroupFilterLower
                && entry.locationEditorIdLower != parentGroupFilterLower) {
                continue;
            }

            const std::string* sortKey = &entry.editorIdLower;
            if (sortBy == "name") sortKey = &entry.nameLower;
            else if (sortBy == "worldspace") sortKey = &entry.worldSortKey;
            else if (sortBy == "plugin") sortKey = &entry.pluginLower;
            else if (sortBy == "formKey") sortKey = &entry.formKey;
            matched.push_back(Match{&entry, sortKey, static_cast<int>(*rank)});
        }

        const auto comparator = [&](const Match& ma, const Match& mb) {
            if (byRelevance && ma.rank != mb.rank) return ma.rank < mb.rank;
            const auto& a = *ma.cell;
            const auto& b = *mb.cell;
            const auto& aKey = *ma.sortKey;
            const auto& bKey = *mb.sortKey;
            int cmp = 0;
            if (sortBy == "name" || sortBy == "editorId" || sortBy == "relevance") {
                const bool aEmpty = aKey.empty();
                const bool bEmpty = bKey.empty();
                if (aEmpty != bEmpty) return !aEmpty;
                if (aKey != bKey) cmp = aKey < bKey ? -1 : 1;
            } else if (sortBy == "grid") {
                if (a.gridX.has_value() != b.gridX.has_value()) return a.gridX.has_value();
                if (a.gridX.has_value() && b.gridX.has_value()) {
                    if (*a.gridX != *b.gridX) cmp = *a.gridX < *b.gridX ? -1 : 1;
                    else if (*a.gridY != *b.gridY) cmp = *a.gridY < *b.gridY ? -1 : 1;
                }
            } else if (aKey != bKey) {
                cmp = aKey < bKey ? -1 : 1;
            }
            if (cmp == 0) {
                if (a.worldSortKey != b.worldSortKey) {
                    cmp = a.worldSortKey < b.worldSortKey ? -1 : 1;
                } else if (a.gridX.has_value() != b.gridX.has_value()) {
                    cmp = a.gridX.has_value() ? -1 : 1;
                } else if (a.gridX.has_value() && (*a.gridX != *b.gridX || *a.gridY != *b.gridY)) {
                    cmp = (*a.gridX != *b.gridX) ? (*a.gridX < *b.gridX ? -1 : 1) : (*a.gridY < *b.gridY ? -1 : 1);
                } else if (a.formKey != b.formKey) {
                    cmp = a.formKey < b.formKey ? -1 : 1;
                }
            }
            return descending ? (cmp > 0) : (cmp < 0);
        };

        const std::size_t filteredCount = matched.size();
        const std::size_t begin = std::min(offset, filteredCount);
        const std::size_t end = std::min(begin + limit, filteredCount);
        if (end < filteredCount) {
            std::partial_sort(matched.begin(), matched.begin() + static_cast<std::ptrdiff_t>(end), matched.end(), comparator);
        } else {
            std::sort(matched.begin(), matched.end(), comparator);
        }

        nlohmann::json items = nlohmann::json::array();
        for (std::size_t i = begin; i < end; ++i) {
            const auto& e = *matched[i].cell;
            items.push_back({
                {"formKey", e.formKey},
                {"editorId", e.editorId},
                {"name", e.name},
                {"plugin", e.plugin},
                {"interior", e.interior},
                {"persistent", e.persistent},
                {"worldspaceFormKey", e.worldspaceFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(e.worldspaceFormKey)},
                {"worldspaceEditorId", e.worldspaceEditorId},
                {"worldspaceName", e.worldspaceName},
                {"locationFormKey", e.locationFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(e.locationFormKey)},
                {"locationEditorId", e.locationEditorId},
                {"locationName", e.locationName},
                {"parentGroup", e.parentGroup},
                {"gridX", e.gridX.has_value() ? nlohmann::json(*e.gridX) : nlohmann::json(nullptr)},
                {"gridY", e.gridY.has_value() ? nlohmann::json(*e.gridY) : nlohmann::json(nullptr)}
            });
        }

        std::vector<GroupSummary> groupList;
        groupList.reserve(groupsById.size());
        for (const auto& [_, g] : groupsById) groupList.push_back(g);
        std::sort(groupList.begin(), groupList.end(), [](const GroupSummary& ga, const GroupSummary& gb) {
            const auto& a = *ga.first;
            const auto& b = *gb.first;
            const bool aWild = a.parentGroupLower == "wilderness";
            const bool bWild = b.parentGroupLower == "wilderness";
            if (aWild != bWild) return !aWild;
            if (a.interior != b.interior) return a.interior;
            if (a.worldspaceFormKey != b.worldspaceFormKey) return a.worldspaceFormKey < b.worldspaceFormKey;
            return a.parentGroupLower < b.parentGroupLower;
        });
        nlohmann::json groupsJson = nlohmann::json::array();
        for (const auto& g : groupList) {
            const auto& first = *g.first;
            groupsJson.push_back({
                {"name", first.parentGroup},
                {"locationFormKey", first.locationFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(first.locationFormKey)},
                {"worldspaceFormKey", first.worldspaceFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(first.worldspaceFormKey)},
                {"interior", first.interior},
                {"cellCount", g.cellCount}
            });
        }

        return nlohmann::json(nlohmann::json{
            {"total", catalog->cells.size()},
            {"totalInteriors", catalog->totalInteriors},
            {"totalExteriors", catalog->totalExteriors},
            {"filtered", filteredCount},
            {"offset", begin},
            {"limit", limit},
            {"returned", items.size()},
            {"worldspaces", catalog->worldspaces},
            {"groups", std::move(groupsJson)},
            {"plugins", catalog->plugins},
            {"items", std::move(items)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellListFailed", error.what()});
    }
}

}
