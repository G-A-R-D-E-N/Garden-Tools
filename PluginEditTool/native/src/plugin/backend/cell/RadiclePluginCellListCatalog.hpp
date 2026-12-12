#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

namespace fo4ide::plugin {
namespace celllist {

std::string asciiLower(std::string_view text);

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
    std::string worldSortKey;
    std::uint32_t localFormId{0};
    std::string editorIdLower;
    std::string nameLower;
    std::string pluginLower;
    std::string worldspaceFormKeyLower;
    std::string worldspaceEditorIdLower;
    std::string parentGroupLower;
    std::string locationFormKeyLower;
    std::string locationEditorIdLower;
    std::string groupBucketKey;
};

}

// Everything ListCells derives from the load order before filtering, built once per environment state.
struct CellListCatalog {
    std::uint64_t epoch{0};
    std::vector<std::shared_ptr<const std::unordered_map<std::uint32_t, std::string>>> nameTables;
    std::vector<celllist::CellListEntry> cells;
    std::size_t totalInteriors{0};
    std::size_t totalExteriors{0};
    nlohmann::json worldspaces = nlohmann::json::array();
    nlohmann::json plugins = nlohmann::json::array();
};

}
