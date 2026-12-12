#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <fo4/environment/environment.hpp>
#include <fo4/plugin_core/reader.hpp>

namespace fo4ide::plugin {
using namespace support;

namespace {

bool isPlacedReference(std::string_view signature) {
    static constexpr std::string_view placed[] = {"REFR", "ACHR", "PGRE", "PHZD", "PMIS",
                                                  "PARW", "PBAR", "PBEA", "PCON", "PFLA"};
    return std::find(std::begin(placed), std::end(placed), signature) != std::end(placed);
}

bool isLeveledList(std::string_view signature) {
    return signature == "LVLI" || signature == "LVLN" || signature == "LVSP";
}

struct Usage {
    std::string plugin;
    std::string source;
    std::string editor;
    std::string type;
    std::set<std::string> via;
};

}

Result<nlohmann::json> RadiclePluginBackend::getUseInfo(const nlohmann::json& arguments) const {
    const auto formKeyText = stringArgument(arguments, 0);
    if (formKeyText.empty()) return nlohmann::json("[]");

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    std::vector<Usage> usages;
    std::map<std::pair<std::string, std::string>, std::size_t> slots;
    for (const auto& hit : (*graph_).referenced_by(key)) {
        const auto source = hit.source.to_string();
        const auto pluginName = std::string(hit.plugin.filename());
        const auto [slot, inserted] = slots.try_emplace({pluginName, source}, usages.size());
        if (inserted) {
            Usage usage{pluginName, source, {}, {}, {}};
            if (const auto* loaded = findPlugin(pluginName)) {
                if (const auto* record = fo4::find_record(loaded->plugin, hit.source)) {
                    usage.editor = editorId(*record);
                    usage.type = record->header.signature.to_string();
                }
            }
            usages.push_back(std::move(usage));
        }
        usages[slot->second].via.insert(hit.subrecord.to_string());
    }

    const auto env = borrowedEnvironment();
    nlohmann::json rows = nlohmann::json::array();
    std::map<std::string, std::size_t> cellRows;
    for (const auto& usage : usages) {
        nlohmann::json row{
            {"Plugin", usage.plugin}, {"FormKey", usage.source}, {"EditorID", usage.editor},
            {"Type", usage.type}, {"Via", nlohmann::json(usage.via)}
        };
        if (isPlacedReference(usage.type)) {
            std::optional<fo4::FormKey> cell;
            const auto versions = env->versions(fo4::FormKey::parse(usage.source));
            for (auto version = versions.rbegin(); version != versions.rend() && !cell; ++version) {
                cell = env->cell_of(*version);
            }
            if (cell) {
                const auto cellText = cell->to_string();
                const auto [existing, fresh] = cellRows.try_emplace(cellText, rows.size());
                if (!fresh) {
                    rows[existing->second]["Refs"] = rows[existing->second]["Refs"].get<std::size_t>() + 1;
                    continue;
                }
                const auto* winner = env->winner(*cell);
                row = nlohmann::json{
                    {"Kind", "Cell"}, {"FormKey", cellText}, {"Type", "CELL"},
                    {"EditorID", winner == nullptr ? std::string{} : std::string(env->metadata(*winner).editor_id.value_or(""))},
                    {"Plugin", winner == nullptr ? usage.plugin : std::string(env->plugin(winner->plugin).key.filename())},
                    {"Via", nlohmann::json(usage.via)}, {"Refs", 1}
                };
                rows.push_back(std::move(row));
                continue;
            }
            row["Kind"] = "Other";
        } else if (usage.type == "CELL") {
            row["Kind"] = "Cell";
        } else if (usage.type == "QUST") {
            row["Kind"] = "Quest";
        } else if (isLeveledList(usage.type)) {
            row["Kind"] = "LeveledList";
        } else if (usage.via.count("VMAD") != 0) {
            row["Kind"] = "Script";
        } else {
            row["Kind"] = "Other";
        }
        rows.push_back(std::move(row));
    }
    return nlohmann::json(rows.dump());
}

}
