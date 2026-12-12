#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/archive/ba2_reader.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/nif/havok/havok_names.hpp>

#include <fo4ide/assets/NifGltfService.hpp>
#include <fo4ide/assets/NifRender.hpp>
#include <fo4ide/assets/NifSkinBinding.hpp>
#include <fo4ide/assets/VertexColorSurface.hpp>

#include <fo4ide/assets/MaterialJson.hpp>
#include <fo4ide/core/StageTimer.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fo4ide/core/PayloadLimits.hpp>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <fo4ide/core/JsonInt.hpp>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include <fo4ide/assets/NifMaterialLink.hpp>

#include "NifUvOps.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

Result<nlohmann::json> NifTarget::resolveAsset(const nlohmann::json& args) {
    const auto requested = stringArgument(args, 0);
    if (requested.empty()) return std::unexpected(Error{"AssetPathMissing", "Give a game-relative asset path, for example Meshes/Clutter/Rock01.nif"});
    const auto limit = static_cast<std::size_t>(std::max(1, intNumberArgument(args, 2, 25)));
    try {
        const auto resolver = textures_.assetResolver();
        if (resolver->roots().empty() && resolver->archives().empty()) {
            return std::unexpected(Error{"NoDataRoots", "No data roots are known; load a modlist or set a Data folder first."});
        }
        const auto key = fo4::archive::normalize_asset_path(requested);
        const auto owner = [&](const std::filesystem::path& file) {
            for (const auto& root : resolver->roots()) {
                const auto relative = file.lexically_relative(root);
                if (!relative.empty() && *relative.begin() != "..") return root.filename().string();
            }
            return std::string{};
        };

        nlohmann::json providers = nlohmann::json::array();
        std::optional<std::filesystem::path> winnerFile;
        std::optional<std::pair<std::size_t, std::size_t>> winnerEntry;
        for (const auto& root : resolver->roots()) {
            const auto single = fo4::archive::AssetResolver::open_roots(std::span<const std::filesystem::path>(&root, 1), {});
            const auto found = single.locate(key);
            if (!found) continue;
            std::error_code ec;
            const auto size = std::filesystem::file_size(found->loose_path, ec);
            providers.push_back({{"Kind", "loose"}, {"Provider", root.filename().string()},
                                 {"Container", found->loose_path.string()}, {"Size", ec ? 0 : size}});
            if (!winnerFile && !winnerEntry) winnerFile = found->loose_path;
        }
        const auto& archives = resolver->archives();
        for (std::size_t index = archives.size(); index-- > 0;) {
            const auto entry = archives[index].find(key);
            if (!entry) continue;
            providers.push_back({{"Kind", "ba2"}, {"Provider", owner(archives[index].path())},
                                 {"Container", archives[index].path().string()},
                                 {"Inner", archives[index].entries()[*entry].path},
                                 {"Size", archives[index].entries()[*entry].unpacked_size()}});
            if (!winnerFile && !winnerEntry) winnerEntry = std::pair{index, *entry};
        }

        nlohmann::json row{{"Path", key}, {"Found", !providers.empty()}, {"Providers", providers.size()},
                           {"Ambiguous", providers.size() > 1}};
        if (providers.empty()) return nlohmann::json(row.dump());
        row["Winner"] = providers.front();
        nlohmann::json rest = nlohmann::json::array();
        for (std::size_t index = 1; index < providers.size() && index < limit; ++index) rest.push_back(providers[index]);
        row["Others"] = std::move(rest);

        if (boolArgument(args, 1)) {
            if (winnerFile) {
                row["ExtractedTo"] = winnerFile->string();
            } else {
                const auto bytes = archives[winnerEntry->first].extract(winnerEntry->second);
                const auto tag = std::to_string(std::hash<std::string>{}(archives[winnerEntry->first].path().string() + "|" + key));
                const auto extension = std::filesystem::path(key).extension().string();
                const auto out = textures_.cacheDir() / ("asset_" + tag + extension);
                std::filesystem::create_directories(out.parent_path());
                auto temp = out;
                temp += ".tmp";
                {
                    std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
                    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                    if (!stream) return std::unexpected(Error{"AssetExtractFailed", "Could not write " + out.string()});
                }
                std::filesystem::rename(temp, out);
                row["ExtractedTo"] = out.string();
            }
        }
        return nlohmann::json(row.dump());
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"AssetResolveFailed", ex.what()});
    }
}

Result<nlohmann::json> NifTarget::stageDroppedFile(const nlohmann::json& args) const {
    try {
        auto name = std::filesystem::path(stringArgument(args, 0)).filename();
        if (name.empty()) name = "dropped.bin";
        auto decoded = decodeBase64(stringArgument(args, 1));
        if (!decoded) return nlohmann::json("ERR:" + decoded.error().message);

        const auto directory = uniqueStageDirectory();
        std::filesystem::create_directories(directory);
        const auto path = directory / name;
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        if (!stream) return nlohmann::json("ERR:Could not create staged file");
        stream.write(reinterpret_cast<const char*>(decoded->data()), static_cast<std::streamsize>(decoded->size()));
        stream.close();
        if (!stream) return nlohmann::json("ERR:Could not write staged file");
        return nlohmann::json(path.string());
    } catch (const std::exception& ex) {
        return nlohmann::json("ERR:" + std::string(ex.what()));
    }
}

}
