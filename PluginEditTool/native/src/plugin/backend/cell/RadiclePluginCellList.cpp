#include "../../common/RadiclePluginSupport.hpp"

#include <fo4ide/core/JsonInt.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/plugin_core/subrecord_ops.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {
namespace {

constexpr auto k_cell = fo4::Signature::from_string("CELL");
constexpr auto k_wrld = fo4::Signature::from_string("WRLD");
constexpr auto k_lctn = fo4::Signature::from_string("LCTN");
constexpr auto k_xlcn = fo4::Signature::from_string("XLCN");
constexpr auto k_data = fo4::Signature::from_string("DATA");
constexpr auto k_xclc = fo4::Signature::from_string("XCLC");
constexpr std::size_t k_cellListDefaultLimit = 250;
constexpr std::size_t k_cellListMaxLimit = 1000;

std::string displayText(std::string_view value) {
    return fo4::text::is_valid_utf8(value) ? std::string(value)
                                           : fo4::text::windows1252_to_utf8(value);
}

std::string asciiLower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool isCellInterior(const fo4::Record& record) noexcept {
    const auto* sub = fo4::find_subrecord(record, k_data);
    if (sub == nullptr || sub->data.empty()) return false;
    if (sub->data.size() == 1) {
        return (std::to_integer<std::uint8_t>(sub->data[0]) & 0x1u) != 0;
    }
    if (sub->data.size() >= 2) {
        std::uint16_t flags = 0;
        std::memcpy(&flags, sub->data.data(), sizeof(flags));
        return (flags & 0x1u) != 0;
    }
    return false;
}

std::optional<std::pair<std::int32_t, std::int32_t>> readCellGrid(const fo4::Record& record) noexcept {
    const auto* sub = fo4::find_subrecord(record, k_xclc);
    if (sub == nullptr || sub->data.size() < 8) return std::nullopt;
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::memcpy(&x, sub->data.data(), sizeof(x));
    std::memcpy(&y, sub->data.data() + 4, sizeof(y));
    return std::pair<std::int32_t, std::int32_t>{x, y};
}

std::optional<fo4::FormKey> readCellLocation(const fo4::env::Environment& env, const fo4::env::RecordRef& ref) {
    if (ref.record == nullptr) return std::nullopt;
    const auto* sub = fo4::find_subrecord(*ref.record, k_xlcn);
    if (sub == nullptr || sub->data.size() < 4) return std::nullopt;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub->data.data(), sizeof(raw));
    if (raw == 0) return std::nullopt;
    const auto resolved = env.resolve_link(ref, fo4::RawFormId{raw});
    if (resolved.owner().empty()) return std::nullopt;
    return resolved;
}

std::string deriveParentCellGroup(std::string_view editorId,
                                  std::string_view locationName,
                                  std::string_view locationEditorId) {
    if (!locationName.empty()) return std::string(locationName);
    if (!locationEditorId.empty()) return std::string(locationEditorId);
    if (editorId.empty() || asciiLower(editorId) == "wilderness") return "Wilderness";

    std::string_view stem = editorId;
    while (!stem.empty() && std::isdigit(static_cast<unsigned char>(stem.back()))) {
        stem.remove_suffix(1);
    }
    while (!stem.empty() && stem.back() == '_') {
        stem.remove_suffix(1);
    }
    const std::string stemLower = asciiLower(stem);
    for (const std::string_view suffix : {"exterior", "interior", "ext", "int"}) {
        if (stem.size() > suffix.size() + 2 && stemLower.ends_with(suffix)) {
            stem.remove_suffix(suffix.size());
            while (!stem.empty() && (stem.back() == '_' || std::isdigit(static_cast<unsigned char>(stem.back())))) {
                stem.remove_suffix(1);
            }
            break;
        }
    }
    return stem.empty() ? std::string(editorId) : std::string(stem);
}

struct CellListEntry {
    std::string formKey;
    std::string editorId;
    std::string name;
    std::string plugin;
    bool interior{false};
    bool persistent{false};
    std::string worldspaceFormKey;
    std::string worldspaceEditorId;
    std::string worldspaceName;
    std::string locationFormKey;
    std::string locationEditorId;
    std::string locationName;
    std::string parentGroup;
    std::optional<std::int32_t> gridX;
    std::optional<std::int32_t> gridY;
    std::string sortKey;
    std::string worldSortKey;
    int rank{0};
};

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
        const auto env = borrowedEnvironment();
        std::vector<std::shared_ptr<const SearchNameMap>> nameTables(plugins_.size());
        const auto resolveName = [&](std::size_t pluginIndex, const fo4::env::RecordName& name) -> std::string {
            if (name.kind == fo4::env::NameKind::inline_text) {
                return displayText(name.text);
            }
            if (name.kind == fo4::env::NameKind::string_id && pluginIndex < plugins_.size()) {
                auto& cached = nameTables[pluginIndex];
                if (!cached) cached = searchNameTables(plugins_[pluginIndex]);
                if (cached) {
                    const auto found = cached->find(name.string_id);
                    if (found != cached->end()) return found->second;
                }
            }
            return {};
        };

        struct WorldInfo {
            std::string formKey;
            std::string editorId;
            std::string editorIdLower;
            std::string name;
            std::size_t cellCount{0};
        };
        std::unordered_map<std::string, WorldInfo> worldsByKey;
        for (const auto* wref : env->winners_of(k_wrld)) {
            if (wref == nullptr || wref->record == nullptr || wref->record->header.flags.is_deleted()) continue;
            const auto meta = env->metadata(*wref);
            const auto keyText = wref->record->form_key.to_string();
            auto edid = displayText(meta.editor_id.value_or(std::string_view{}));
            auto edidLower = asciiLower(edid);
            worldsByKey.emplace(keyText, WorldInfo{
                .formKey = keyText,
                .editorId = std::move(edid),
                .editorIdLower = std::move(edidLower),
                .name = resolveName(wref->plugin, meta.name),
                .cellCount = 0
            });
        }

        struct LocationInfo {
            std::string formKey;
            std::string editorId;
            std::string name;
        };
        std::unordered_map<std::string, LocationInfo> locationsByKey;
        for (const auto* lref : env->winners_of(k_lctn)) {
            if (lref == nullptr || lref->record == nullptr || lref->record->header.flags.is_deleted()) continue;
            const auto meta = env->metadata(*lref);
            const auto keyText = lref->record->form_key.to_string();
            locationsByKey.emplace(keyText, LocationInfo{
                .formKey = keyText,
                .editorId = displayText(meta.editor_id.value_or(std::string_view{})),
                .name = resolveName(lref->plugin, meta.name)
            });
        }

        const auto search = fo4::env::parse_cell_search(queryText);
        const bool byRelevance = sortBy == "relevance" && !search.text.empty();
        const std::string worldFilterLower = asciiLower(worldspaceFilter);
        const std::string parentGroupFilterLower = asciiLower(parentGroupFilter);
        const std::string pluginFilterLower = asciiLower(pluginFilter);

        struct GroupSummary {
            std::string name;
            std::string nameLower;
            std::string locationFormKey;
            std::string worldspaceFormKey;
            bool interior{false};
            std::size_t cellCount{0};
        };
        std::unordered_map<std::string, GroupSummary> groupsById;

        std::size_t total = 0;
        std::size_t totalInteriors = 0;
        std::size_t totalExteriors = 0;
        std::set<std::string> pluginSet;
        std::vector<CellListEntry> matched;

        const auto winners = env->winners_of(k_cell);
        matched.reserve(std::min<std::size_t>(winners.size(), 4096));

        for (const auto* ref : winners) {
            if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) continue;
            ++total;
            const bool interior = isCellInterior(*ref->record);
            if (interior) {
                ++totalInteriors;
            } else {
                ++totalExteriors;
            }
            const std::string pluginName = ref->plugin < plugins_.size()
                ? plugins_[ref->plugin].name
                : std::string{};
            if (!pluginName.empty()) pluginSet.insert(pluginName);

            std::string wsKey;
            std::string wsEditorId;
            std::string wsName;
            if (const auto world = env->world_of(*ref)) {
                wsKey = world->to_string();
                auto it = worldsByKey.find(wsKey);
                if (it != worldsByKey.end()) {
                    ++it->second.cellCount;
                    wsEditorId = it->second.editorId;
                    wsName = it->second.name;
                } else {
                    worldsByKey.emplace(wsKey, WorldInfo{.formKey = wsKey, .editorId = {}, .editorIdLower = {}, .name = {}, .cellCount = 1});
                }
            }

            if (kindFilter == "interior" && !interior) continue;
            if (kindFilter == "exterior" && interior) continue;
            if (!pluginFilterLower.empty() && asciiLower(pluginName) != pluginFilterLower) continue;
            if (!worldFilterLower.empty()) {
                if (asciiLower(wsKey) != worldFilterLower && asciiLower(wsEditorId) != worldFilterLower) {
                    continue;
                }
            }

            const auto meta = env->metadata(*ref);
            CellListEntry entry;
            entry.formKey = ref->record->form_key.to_string();
            entry.editorId = displayText(meta.editor_id.value_or(std::string_view{}));
            entry.name = resolveName(ref->plugin, meta.name);
            entry.plugin = pluginName;
            entry.interior = interior;
            entry.persistent = ref->group == fo4::GroupType::world_children;
            entry.worldspaceFormKey = std::move(wsKey);
            entry.worldspaceEditorId = std::move(wsEditorId);
            entry.worldspaceName = std::move(wsName);
            if (const auto locKey = readCellLocation(*env, *ref)) {
                entry.locationFormKey = locKey->to_string();
                const auto locIt = locationsByKey.find(entry.locationFormKey);
                if (locIt != locationsByKey.end()) {
                    entry.locationEditorId = locIt->second.editorId;
                    entry.locationName = locIt->second.name;
                }
            }
            entry.parentGroup = deriveParentCellGroup(entry.editorId, entry.locationName, entry.locationEditorId);
            if (const auto grid = readCellGrid(*ref->record)) {
                entry.gridX = grid->first;
                entry.gridY = grid->second;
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
                .local_form_id = ref->record->form_key.local().value(),
                .grid = searchGrid,
                .context = searchContext});
            if (!rank) continue;
            entry.rank = static_cast<int>(*rank);

            auto parentLower = asciiLower(entry.parentGroup);
            const std::string groupBucketKey = (entry.interior ? std::string("INT:") : ("EXT:" + entry.worldspaceFormKey + ":"))
                + parentLower;
            auto [git, inserted] = groupsById.try_emplace(groupBucketKey, GroupSummary{
                .name = entry.parentGroup,
                .nameLower = parentLower,
                .locationFormKey = entry.locationFormKey,
                .worldspaceFormKey = entry.worldspaceFormKey,
                .interior = entry.interior,
                .cellCount = 0
            });
            ++git->second.cellCount;

            if (!parentGroupFilterLower.empty()) {
                if (parentLower != parentGroupFilterLower
                    && asciiLower(entry.locationFormKey) != parentGroupFilterLower
                    && asciiLower(entry.locationEditorId) != parentGroupFilterLower) {
                    continue;
                }
            }

            entry.worldSortKey = asciiLower(entry.worldspaceEditorId.empty() ? entry.worldspaceFormKey : entry.worldspaceEditorId);
            if (sortBy == "name") entry.sortKey = asciiLower(entry.name);
            else if (sortBy == "worldspace") entry.sortKey = entry.worldSortKey;
            else if (sortBy == "plugin") entry.sortKey = asciiLower(entry.plugin);
            else if (sortBy == "formKey") entry.sortKey = entry.formKey;
            else entry.sortKey = asciiLower(entry.editorId);

            matched.push_back(std::move(entry));
        }

        const auto comparator = [&](const CellListEntry& a, const CellListEntry& b) {
            if (byRelevance && a.rank != b.rank) return a.rank < b.rank;
            int cmp = 0;
            if (sortBy == "name" || sortBy == "editorId" || sortBy == "relevance") {
                const bool aEmpty = a.sortKey.empty();
                const bool bEmpty = b.sortKey.empty();
                if (aEmpty != bEmpty) return !aEmpty;
                if (a.sortKey != b.sortKey) cmp = a.sortKey < b.sortKey ? -1 : 1;
            } else if (sortBy == "grid") {
                if (a.gridX.has_value() != b.gridX.has_value()) return a.gridX.has_value();
                if (a.gridX.has_value() && b.gridX.has_value()) {
                    if (*a.gridX != *b.gridX) cmp = *a.gridX < *b.gridX ? -1 : 1;
                    else if (*a.gridY != *b.gridY) cmp = *a.gridY < *b.gridY ? -1 : 1;
                }
            } else if (a.sortKey != b.sortKey) {
                cmp = a.sortKey < b.sortKey ? -1 : 1;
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
            const auto& e = matched[i];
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
        for (auto& [_, g] : groupsById) groupList.push_back(std::move(g));
        std::sort(groupList.begin(), groupList.end(), [](const GroupSummary& a, const GroupSummary& b) {
            const bool aWild = a.nameLower == "wilderness";
            const bool bWild = b.nameLower == "wilderness";
            if (aWild != bWild) return !aWild;
            if (a.interior != b.interior) return a.interior;
            if (a.worldspaceFormKey != b.worldspaceFormKey) return a.worldspaceFormKey < b.worldspaceFormKey;
            return a.nameLower < b.nameLower;
        });
        nlohmann::json groupsJson = nlohmann::json::array();
        for (const auto& g : groupList) {
            groupsJson.push_back({
                {"name", g.name},
                {"locationFormKey", g.locationFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.locationFormKey)},
                {"worldspaceFormKey", g.worldspaceFormKey.empty() ? nlohmann::json(nullptr) : nlohmann::json(g.worldspaceFormKey)},
                {"interior", g.interior},
                {"cellCount", g.cellCount}
            });
        }

        std::vector<WorldInfo> worldList;
        worldList.reserve(worldsByKey.size());
        for (auto& [_, info] : worldsByKey) worldList.push_back(std::move(info));
        std::sort(worldList.begin(), worldList.end(), [](const WorldInfo& a, const WorldInfo& b) {
            if (a.cellCount != b.cellCount) return a.cellCount > b.cellCount;
            return a.editorIdLower < b.editorIdLower;
        });
        nlohmann::json worldsJson = nlohmann::json::array();
        for (const auto& w : worldList) {
            worldsJson.push_back({
                {"formKey", w.formKey},
                {"editorId", w.editorId},
                {"name", w.name},
                {"cellCount", w.cellCount}
            });
        }

        nlohmann::json pluginsJson = nlohmann::json::array();
        for (const auto& p : pluginSet) pluginsJson.push_back(p);

        return nlohmann::json(nlohmann::json{
            {"total", total},
            {"totalInteriors", totalInteriors},
            {"totalExteriors", totalExteriors},
            {"filtered", filteredCount},
            {"offset", begin},
            {"limit", limit},
            {"returned", items.size()},
            {"worldspaces", std::move(worldsJson)},
            {"groups", std::move(groupsJson)},
            {"plugins", std::move(pluginsJson)},
            {"items", std::move(items)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellListFailed", error.what()});
    }
}

}
