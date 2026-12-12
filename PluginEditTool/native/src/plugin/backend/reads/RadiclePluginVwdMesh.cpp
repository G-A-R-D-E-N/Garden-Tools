#include "RadiclePluginVwdMesh.hpp"

#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <fo4/archive/assets.hpp>
#include <fo4/environment/base_records.hpp>
#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/placed.hpp>
#include <fo4/forms/record_flags.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/schema/flag_rows.hpp>

namespace fo4ide::plugin {

namespace vwd_mesh {
namespace {

std::string lowered(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

std::string cleaned(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    std::string out(text);
    std::replace(out.begin(), out.end(), '/', '\\');
    return out;
}

std::string withoutMeshesPrefix(std::string path) {
    if (lowered(path).starts_with("meshes\\")) path.erase(0, 7);
    return path;
}

std::string withoutExtension(const std::string& path) {
    const auto slash = path.find_last_of('\\');
    const auto dot = path.find_last_of('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) return path;
    return path.substr(0, dot);
}

}

std::vector<std::string> candidatePaths(std::string_view signature, std::string_view modelPath,
                                        std::span<const std::string> lodMeshes) {
    std::vector<std::string> out;
    for (const auto& mesh : lodMeshes) {
        auto path = cleaned(mesh);
        if (path.empty()) continue;
        out.push_back("meshes\\" + withoutMeshesPrefix(std::move(path)));
    }
    const auto model = withoutMeshesPrefix(cleaned(modelPath));
    if (model.empty()) return out;
    const auto stem = withoutExtension(model);
    if (signature == "TREE") {
        out.push_back("textures\\trees\\billboards" + stem + ".dds");
        out.push_back("textures\\trees\\billboards\\" + stem + ".dds");
    } else {
        out.push_back("meshes\\" + stem + "_far.nif");
    }
    return out;
}

bool baseHasVwdMesh(std::string_view signature, std::string_view modelPath,
                    std::span<const std::string> lodMeshes,
                    const std::function<bool(std::string_view)>& exists) {
    const auto paths = candidatePaths(signature, modelPath, lodMeshes);
    return std::any_of(paths.begin(), paths.end(), [&](const std::string& path) { return exists(path); });
}

}

namespace {

constexpr std::uint32_t kVisibleWhenDistantBit = 15;
constexpr std::size_t kListedCandidates = 200;

bool namesVwdBit(std::string_view baseSignature) {
    const auto rows = fo4::schema::placed_ref_flag_rows("REFR", baseSignature);
    return std::any_of(rows.begin(), rows.end(),
                       [](const auto& row) { return row.bit == kVisibleWhenDistantBit; });
}

struct VwdScan {
    std::vector<fo4::FormKey> candidates;
    std::size_t alreadyVwd{0};
    std::size_t noMesh{0};
    std::size_t interior{0};
    std::size_t notApplicable{0};
    std::size_t unresolved{0};
};

VwdScan scanVwd(const fo4::env::Environment& env, const std::string& pluginName,
                const std::optional<std::set<std::string>>& only,
                const fo4::archive::AssetResolver& assets) {
    VwdScan scan;
    const auto pluginIndex = env.find_plugin(pluginName);
    if (!pluginIndex) return scan;
    const std::function<bool(std::string_view)> exists = [&assets](std::string_view path) {
        return assets.locate(path).has_value();
    };
    std::map<std::string, bool> meshByBase;
    std::map<std::string, bool> exteriorByCell;
    const std::uint32_t vwdMask = 1u << kVisibleWhenDistantBit;

    for (const auto* ref : env.plugin_records(*pluginIndex)) {
        if (ref == nullptr || ref->record == nullptr) continue;
        const auto& header = ref->record->header;
        if (header.signature.to_string() != "REFR") continue;
        const auto key = ref->record->form_key;
        if (only && !only->contains(key.to_string())) continue;
        if (header.flags.is_deleted()) continue;
        if ((header.flags.value() & vwdMask) != 0) {
            ++scan.alreadyVwd;
            continue;
        }
        try {
            const auto data = fo4::env::decode_placed_reference(env, *ref);
            if (!data.base || data.base->owner().empty()) {
                ++scan.unresolved;
                continue;
            }
            const auto info = fo4::env::describe_base_object(env, *data.base);
            const auto* baseRef = env.winner(*data.base);
            if (!info || baseRef == nullptr) {
                ++scan.unresolved;
                continue;
            }
            const auto baseSignature = info->signature.to_string();
            if (!namesVwdBit(baseSignature)) {
                ++scan.notApplicable;
                continue;
            }

            const auto baseText = data.base->to_string();
            auto mesh = meshByBase.find(baseText);
            if (mesh == meshByBase.end()) {
                std::vector<std::string> lodMeshes;
                if (baseSignature == "STAT") {
                    try {
                        const auto lod = fo4::env::decode_static_distant_lod(env, *baseRef);
                        for (const auto& level : lod.meshes) {
                            if (level) lodMeshes.emplace_back(*level);
                        }
                    } catch (const std::exception&) {
                        lodMeshes.clear();
                    }
                }
                mesh = meshByBase.emplace(baseText, vwd_mesh::baseHasVwdMesh(
                    baseSignature, info->model_path, lodMeshes, exists)).first;
            }
            if (!mesh->second) {
                ++scan.noMesh;
                continue;
            }

            const auto cell = env.cell_of(*ref);
            if (!cell) {
                ++scan.unresolved;
                continue;
            }
            const auto cellText = cell->to_string();
            auto exterior = exteriorByCell.find(cellText);
            if (exterior == exteriorByCell.end()) {
                const auto summary = fo4::env::describe_cell(env, *cell);
                exterior = exteriorByCell.emplace(cellText, summary && !summary->interior).first;
            }
            if (!exterior->second) {
                ++scan.interior;
                continue;
            }
            scan.candidates.push_back(key);
        } catch (const std::exception&) {
            ++scan.unresolved;
        }
    }
    return scan;
}

}

Result<nlohmann::json> RadiclePluginBackend::setVwdFromMeshes(const nlohmann::json& arguments) {
    const auto name = support::stringArgument(arguments, 0);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    bool apply = false;
    const auto applyArgument = support::argumentAt(arguments, 1);
    if (!applyArgument.is_null() && !support::tryBoolArgument(arguments, 1, apply)) {
        return std::unexpected(Error{"InvalidVwdArgument", "apply must be boolean"});
    }
    std::optional<std::set<std::string>> only;
    const auto filter = support::argumentAt(arguments, 2);
    if (filter.is_string() || filter.is_array()) {
        only.emplace();
        const auto add = [&](const nlohmann::json& item) -> std::optional<Error> {
            if (!item.is_string()) return Error{"InvalidFormKey", "FormKeys must be strings"};
            const auto key = support::formKeyArgument(item.get<std::string>());
            if (!key) return key.error();
            only->insert(key->to_string());
            return std::nullopt;
        };
        if (filter.is_string()) {
            if (const auto bad = add(filter)) return std::unexpected(*bad);
        } else {
            for (const auto& item : filter) {
                if (const auto bad = add(item)) return std::unexpected(*bad);
            }
        }
    } else if (!filter.is_null()) {
        return std::unexpected(Error{"InvalidFormKey", "FormKeys must be a string or an array of strings"});
    }

    std::optional<OpLock> lock;
    if (apply) {
        lock.emplace(*this, OpLock::Mode::Write, std::vector<std::string_view>{name});
    } else {
        lock.emplace(*this, OpLock::Mode::Read);
    }
    auto* loaded = findPlugin(name);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    }
    if (apply) {
        if (const auto guard = writeGuard(*loaded)) return std::unexpected(*guard);
    }

    try {
        const auto env = borrowedEnvironment();
        std::vector<SkippedStringArchive> unreadable;
        const auto assets = stringAssets(*loaded, &unreadable);
        const auto scan = scanVwd(*env, loaded->name, only, *assets);

        std::size_t changed = 0;
        if (apply && !scan.candidates.empty()) {
            auto mutated = loaded->plugin;
            for (const auto& key : scan.candidates) {
                const auto* record = fo4::find_record(mutated, key);
                if (record == nullptr) continue;
                const auto flags = record->header.flags.value() | (1u << kVisibleWhenDistantBit);
                if (fo4::set_record_flags(mutated, key, flags) == fo4::RecordFlagStatus::changed) ++changed;
            }
            if (changed != 0) stagePluginMutationLocked(*loaded, std::move(mutated));
        }

        nlohmann::json listed = nlohmann::json::array();
        for (std::size_t index = 0; index < scan.candidates.size() && index < kListedCandidates; ++index) {
            listed.push_back(scan.candidates[index].to_string());
        }
        std::string message;
        if (apply) {
            message = "Set Visible when distant on " + std::to_string(changed) + " reference(s) in " + name + ".";
            if (changed != 0) message += " SavePlugin to persist it.";
        } else {
            message = std::to_string(scan.candidates.size()) + " reference(s) in " + name +
                      " would get Visible when distant. Nothing was changed.";
        }
        nlohmann::json unreadableArchives = nlohmann::json::array();
        for (const auto& archive : unreadable) {
            unreadableArchives.push_back({{"path", archive.path}, {"reason", archive.reason}});
        }
        if (!unreadable.empty()) {
            message += " " + std::to_string(unreadable.size()) +
                       " archive(s) could not be read, so some bases counted under baseHasNoDistantMesh may have a distant mesh inside them.";
        }
        return nlohmann::json(nlohmann::json{
            {"unreadableArchives", std::move(unreadableArchives)},
            {"applied", apply},
            {"candidates", scan.candidates.size()},
            {"changed", changed},
            {"formKeys", std::move(listed)},
            {"alreadyVisibleWhenDistant", scan.alreadyVwd},
            {"baseHasNoDistantMesh", scan.noMesh},
            {"inInteriorCells", scan.interior},
            {"baseHasNoVisibleWhenDistantFlag", scan.notApplicable},
            {"unresolved", scan.unresolved},
            {"message", std::move(message)},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SetVwdFromMeshesFailed", error.what()});
    }
}

}
