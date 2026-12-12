#include "../../common/RadiclePluginSupport.hpp"
#include "RadiclePluginCellListCatalog.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/plugin_core/subrecord_ops.hpp>

namespace fo4ide::plugin {
namespace celllist {

std::string asciiLower(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

}

namespace {

constexpr auto k_cell = fo4::Signature::from_string("CELL");
constexpr auto k_wrld = fo4::Signature::from_string("WRLD");
constexpr auto k_lctn = fo4::Signature::from_string("LCTN");
constexpr auto k_xlcn = fo4::Signature::from_string("XLCN");
constexpr auto k_data = fo4::Signature::from_string("DATA");
constexpr auto k_xclc = fo4::Signature::from_string("XCLC");

std::string displayText(std::string_view value) {
    return fo4::text::is_valid_utf8(value) ? std::string(value)
                                           : fo4::text::windows1252_to_utf8(value);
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
    if (editorId.empty() || celllist::asciiLower(editorId) == "wilderness") return "Wilderness";

    std::string_view stem = editorId;
    while (!stem.empty() && std::isdigit(static_cast<unsigned char>(stem.back()))) {
        stem.remove_suffix(1);
    }
    while (!stem.empty() && stem.back() == '_') {
        stem.remove_suffix(1);
    }
    const std::string stemLower = celllist::asciiLower(stem);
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

struct CellListWorld {
    std::string formKey;
    std::string editorId;
    std::string editorIdLower;
    std::string name;
    std::size_t cellCount{0};
};

}

std::shared_ptr<const CellListCatalog> RadiclePluginBackend::cellListCatalog() const {
    std::scoped_lock lock(cellCatalogMutex_);
    if (cellCatalog_ && cellCatalog_->epoch == mutationEpoch_
        && cellCatalog_->nameTables.size() == plugins_.size()) {
        bool namesCurrent = true;
        for (std::size_t i = 0; i < plugins_.size() && namesCurrent; ++i) {
            const auto& cached = cellCatalog_->nameTables[i];
            if (cached && searchNameTables(plugins_[i]) != cached) namesCurrent = false;
        }
        if (namesCurrent) return cellCatalog_;
    }

    ++cellCatalogBuilds_;
    auto catalog = std::make_shared<CellListCatalog>();
    catalog->epoch = mutationEpoch_;
    catalog->nameTables.resize(plugins_.size());
    const auto env = borrowedEnvironment();
    const auto resolveName = [&](std::size_t pluginIndex, const fo4::env::RecordName& name) -> std::string {
        if (name.kind == fo4::env::NameKind::inline_text) {
            return displayText(name.text);
        }
        if (name.kind == fo4::env::NameKind::string_id && pluginIndex < plugins_.size()) {
            auto& cached = catalog->nameTables[pluginIndex];
            if (!cached) cached = searchNameTables(plugins_[pluginIndex]);
            if (cached) {
                const auto found = cached->find(name.string_id);
                if (found != cached->end()) return found->second;
            }
        }
        return {};
    };

    std::unordered_map<std::string, CellListWorld> worldsByKey;
    for (const auto* wref : env->winners_of(k_wrld)) {
        if (wref == nullptr || wref->record == nullptr || wref->record->header.flags.is_deleted()) continue;
        const auto meta = env->metadata(*wref);
        const auto keyText = wref->record->form_key.to_string();
        auto edid = displayText(meta.editor_id.value_or(std::string_view{}));
        auto edidLower = celllist::asciiLower(edid);
        worldsByKey.emplace(keyText, CellListWorld{
            .formKey = keyText,
            .editorId = std::move(edid),
            .editorIdLower = std::move(edidLower),
            .name = resolveName(wref->plugin, meta.name),
            .cellCount = 0
        });
    }

    struct LocationInfo {
        std::string editorId;
        std::string name;
    };
    std::unordered_map<std::string, LocationInfo> locationsByKey;
    for (const auto* lref : env->winners_of(k_lctn)) {
        if (lref == nullptr || lref->record == nullptr || lref->record->header.flags.is_deleted()) continue;
        const auto meta = env->metadata(*lref);
        locationsByKey.emplace(lref->record->form_key.to_string(), LocationInfo{
            .editorId = displayText(meta.editor_id.value_or(std::string_view{})),
            .name = resolveName(lref->plugin, meta.name)
        });
    }

    std::set<std::string> pluginSet;
    const auto winners = env->winners_of(k_cell);
    catalog->cells.reserve(winners.size());
    for (const auto* ref : winners) {
        if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) continue;
        celllist::CellListEntry entry;
        entry.interior = isCellInterior(*ref->record);
        if (entry.interior) {
            ++catalog->totalInteriors;
        } else {
            ++catalog->totalExteriors;
        }
        entry.plugin = ref->plugin < plugins_.size() ? plugins_[ref->plugin].name : std::string{};
        if (!entry.plugin.empty()) pluginSet.insert(entry.plugin);

        if (const auto world = env->world_of(*ref)) {
            entry.worldspaceFormKey = world->to_string();
            auto it = worldsByKey.find(entry.worldspaceFormKey);
            if (it != worldsByKey.end()) {
                ++it->second.cellCount;
                entry.worldspaceEditorId = it->second.editorId;
                entry.worldspaceName = it->second.name;
            } else {
                worldsByKey.emplace(entry.worldspaceFormKey,
                                    CellListWorld{.formKey = entry.worldspaceFormKey, .editorId = {},
                                                  .editorIdLower = {}, .name = {}, .cellCount = 1});
            }
        }

        const auto meta = env->metadata(*ref);
        entry.formKey = ref->record->form_key.to_string();
        entry.localFormId = ref->record->form_key.local().value();
        entry.editorId = displayText(meta.editor_id.value_or(std::string_view{}));
        entry.name = resolveName(ref->plugin, meta.name);
        entry.persistent = ref->group == fo4::GroupType::world_children;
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
        entry.editorIdLower = celllist::asciiLower(entry.editorId);
        entry.nameLower = celllist::asciiLower(entry.name);
        entry.pluginLower = celllist::asciiLower(entry.plugin);
        entry.worldspaceFormKeyLower = celllist::asciiLower(entry.worldspaceFormKey);
        entry.worldspaceEditorIdLower = celllist::asciiLower(entry.worldspaceEditorId);
        entry.parentGroupLower = celllist::asciiLower(entry.parentGroup);
        entry.locationFormKeyLower = celllist::asciiLower(entry.locationFormKey);
        entry.locationEditorIdLower = celllist::asciiLower(entry.locationEditorId);
        entry.worldSortKey = entry.worldspaceEditorId.empty() ? entry.worldspaceFormKeyLower : entry.worldspaceEditorIdLower;
        entry.groupBucketKey = (entry.interior ? std::string("INT:") : ("EXT:" + entry.worldspaceFormKey + ":"))
            + entry.parentGroupLower;
        catalog->cells.push_back(std::move(entry));
    }

    std::vector<CellListWorld> worldList;
    worldList.reserve(worldsByKey.size());
    for (auto& [_, info] : worldsByKey) worldList.push_back(std::move(info));
    std::sort(worldList.begin(), worldList.end(), [](const CellListWorld& a, const CellListWorld& b) {
        if (a.cellCount != b.cellCount) return a.cellCount > b.cellCount;
        return a.editorIdLower < b.editorIdLower;
    });
    for (const auto& w : worldList) {
        catalog->worldspaces.push_back({
            {"formKey", w.formKey},
            {"editorId", w.editorId},
            {"name", w.name},
            {"cellCount", w.cellCount}
        });
    }
    for (const auto& p : pluginSet) catalog->plugins.push_back(p);

    cellCatalog_ = catalog;
    return catalog;
}

#ifdef FO4IDE_TEST_HOOKS
std::uint64_t RadiclePluginBackend::testCellCatalogBuilds() const {
    std::scoped_lock lock(cellCatalogMutex_);
    return cellCatalogBuilds_;
}
#endif

}
