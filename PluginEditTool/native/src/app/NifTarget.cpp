#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/archive/ba2_reader.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/nif/havok/havok_names.hpp>

#include <fo4ide/assets/NifGltfService.hpp>
#include <fo4ide/assets/NifRender.hpp>
#include <fo4ide/assets/NifSkinBinding.hpp>
#include <fo4ide/assets/NifSliderStudio.hpp>
#include <fo4ide/assets/VertexColorSurface.hpp>

#include <fo4ide/assets/MaterialJson.hpp>
#include <fo4ide/core/StageTimer.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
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

namespace {

Result<nlohmann::json> serviceText(Result<std::string> result) {
    if (!result) return std::unexpected(result.error());
    return nlohmann::json(std::move(*result));
}

Result<nlohmann::json> serviceTextOrExists(Result<std::string> result) {
    if (!result && result.error().type == "OutputExists") return nlohmann::json("EXISTS: " + result.error().message);
    return serviceText(std::move(result));
}

Result<nlohmann::json> serviceJsonText(Result<std::string> result) {
    if (!result) {
        return nlohmann::json(
            nlohmann::json{{"error", result.error().message}, {"type", result.error().type}}
                .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
    }
    return nlohmann::json(std::move(*result));
}

Result<assets::NifCollisionShape> importCollision(const nlohmann::json& args) {
    const auto* value = argument(args, 5);
    if (value && value->is_string()) {
        if (const auto shape = assets::parseCollisionShape(value->get<std::string>())) return *shape;
        return std::unexpected(Error{"InvalidCollision", "collision must be none, box, hull or mesh"});
    }
    if (value && value->is_boolean()) {
        return value->get<bool>() ? assets::NifCollisionShape::box : assets::NifCollisionShape::none;
    }
    return assets::NifCollisionShape::none;
}

Result<double> massArgument(const nlohmann::json& args, std::size_t index) {
    const auto* mass = argument(args, index);
    if (!mass || mass->is_null()) return 0.0;
    if (!mass->is_number()) return std::unexpected(Error{"InvalidMass", "mass_kg must be a number of kilograms"});
    return mass->get<double>();
}

Result<assets::NifCollisionSet> collisionSetArguments(const nlohmann::json& args,
                                                      std::span<const fo4::nif::HavokLayerRow> layers) {
    assets::NifCollisionSet request;
    request.nifPath = stringArgument(args, 0);
    request.node = stringArgument(args, 1);
    request.outputPath = stringArgument(args, 2);
    const auto source = stringArgument(args, 3);
    if (source != "donor_nif" && source != "kind") {
        return std::unexpected(Error{"InvalidCollisionSource", "source must be donor_nif or kind"});
    }
    request.fromDonor = source == "donor_nif";
    request.donorPath = stringArgument(args, 4);
    if (!request.fromDonor) {
        const auto shape = assets::parseCollisionShape(stringArgument(args, 5));
        if (!shape || *shape == assets::NifCollisionShape::none) {
            return std::unexpected(Error{"InvalidCollisionKind", "kind must be box, hull or mesh"});
        }
        request.shape = *shape;
    }
    const auto mass = massArgument(args, 6);
    if (!mass) return std::unexpected(mass.error());
    request.massKg = *mass;
    if (const auto* body = argument(args, 7); body && !body->is_null()) {
        const auto index = core::jsonInt(*body);
        if (!index || *index < 0) {
            return std::unexpected(Error{"InvalidDonorBody", "donor_body must be a whole number, 0 or more"});
        }
        request.donorBody = static_cast<std::size_t>(*index);
    }
    request.overwrite = boolArgument(args, 8);
    request.expectedSource = stringArgument(args, 9);
    request.expectedDonorSource = stringArgument(args, 10);
    if (const auto* layer = argument(args, 11); layer && !layer->is_null()) {
        if (layer->is_string()) {
            const auto text = layer->get<std::string>();
            if (!text.empty()) {
                const auto resolved = assets::resolveCollisionLayer(text, layers);
                if (!resolved) return std::unexpected(resolved.error());
                request.layer = *resolved;
            }
        } else if (const auto id = core::jsonInt(*layer); id) {
            if (*id < 1 || *id > 255) {
                return std::unexpected(Error{"InvalidCollisionLayer", "layer numeric ID must be from 1 to 255"});
            }
            request.layer = static_cast<std::uint32_t>(*id);
        } else {
            return std::unexpected(Error{
                "InvalidCollisionLayer",
                "layer must be a Havok layer name (e.g. L_STATIC, L_STAIRHELPER) or an integer from 1 to 255"});
        }
    }
    return request;
}

std::vector<fo4::nif::HavokLayerRow> collisionLayers(plugin::IPluginBackend& plugins) {
    std::vector<fo4::nif::HavokLayerRow> rows;
    const auto found = plugins.invokeBackend("GetCollisionLayers", nlohmann::json::array());
    if (!found || !found->is_array()) return rows;
    for (const auto& row : *found) {
        if (!row.is_object()) continue;
        const auto index = core::jsonInt(row.value("index", nlohmann::json{}));
        if (!index || *index < 0) continue;
        rows.push_back({static_cast<std::uint32_t>(*index), row.value("name", std::string{})});
    }
    return rows;
}

std::vector<std::uint32_t> shapeBlocks(const nlohmann::json* value, const char* label = "blocks",
                                       const char* noun = "block ids") {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    const auto complaint = std::string(label) + " must be a list of " + noun;
    if (!list.is_array()) throw std::invalid_argument(complaint);
    std::vector<std::uint32_t> blocks;
    for (const auto& id : list) {
        if (!id.is_number_unsigned() || id.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
            throw std::invalid_argument(complaint);
        }
        blocks.push_back(id.get<std::uint32_t>());
    }
    return blocks;
}

std::vector<std::vector<std::uint32_t>> triangleGroups(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    if (!list.is_array()) throw std::invalid_argument("groups must be a list of triangle index lists");
    std::vector<std::vector<std::uint32_t>> groups;
    for (const auto& group : list) groups.push_back(shapeBlocks(&group, "each groups entry", "triangle indices"));
    return groups;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> vertexPairs(const nlohmann::json* value, const char* label) {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    const auto complaint = std::string(label) + " must be a list of [vertex, vertex] pairs";
    if (!list.is_array()) throw std::invalid_argument(complaint);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs;
    for (const auto& entry : list) {
        const auto pair = shapeBlocks(&entry, label, "[vertex, vertex] pairs");
        if (!entry.is_array() || pair.size() != 2) throw std::invalid_argument(complaint);
        pairs.emplace_back(pair[0], pair[1]);
    }
    return pairs;
}

std::optional<float> shapeNumber(const nlohmann::json* value, const char* label) {
    if (value == nullptr || value->is_null()) return std::nullopt;
    if (!value->is_number()) throw std::invalid_argument(std::string(label) + " must be a number");
    const auto number = value->get<float>();
    if (!std::isfinite(number)) throw std::invalid_argument(std::string(label) + " must be finite");
    return number;
}

std::optional<std::array<float, 3>> shapeNormal(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return std::nullopt;
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    if (!list.is_array() || list.size() != 3) throw std::invalid_argument("normal must be a list of three numbers");
    std::array<float, 3> normal{};
    for (std::size_t i = 0; i < 3; ++i) {
        const auto axis = shapeNumber(&list[i], "normal");
        if (!axis) throw std::invalid_argument("normal must be a list of three numbers");
        normal[i] = *axis;
    }
    return normal;
}

std::vector<assets::NifKeyArg> keyArguments(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    const std::string complaint = "keys must be a list of {\"time\": number, \"value\": [numbers]} entries";
    if (!list.is_array()) throw std::invalid_argument(complaint);
    std::vector<assets::NifKeyArg> keys;
    for (const auto& entry : list) {
        if (!entry.is_object() || !entry.contains("time") || !entry.contains("value") || !entry.at("value").is_array()) {
            throw std::invalid_argument(complaint);
        }
        const auto time = shapeNumber(&entry.at("time"), "key time");
        if (!time) throw std::invalid_argument(complaint);
        assets::NifKeyArg key;
        key.time = *time;
        for (const auto& number : entry.at("value")) {
            const auto parsed = shapeNumber(&number, "key value");
            if (!parsed) throw std::invalid_argument(complaint);
            key.value.push_back(*parsed);
        }
        keys.push_back(std::move(key));
    }
    return keys;
}

assets::NifModelOpArgs shapeModelArguments(const nlohmann::json& args) {
    assets::NifModelOpArgs model;
    model.tris = shapeBlocks(argument(args, 10), "tris", "triangle indices");
    model.distance = shapeNumber(argument(args, 11), "distance");
    model.loopA = shapeBlocks(argument(args, 12), "loop_a", "vertex indices");
    model.loopB = shapeBlocks(argument(args, 13), "loop_b", "vertex indices");
    model.normal = shapeNormal(argument(args, 14));
    model.offset = shapeNumber(argument(args, 15), "offset");
    model.edges = vertexPairs(argument(args, 16), "edges");
    model.width = shapeNumber(argument(args, 17), "width");
    return model;
}

std::uint32_t shapeInfluences(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return 4U;
    const auto count = core::jsonInt(*value);
    if (!count || *count < 1 || *count > 4) throw std::invalid_argument("max_influences must be between 1 and 4");
    return static_cast<std::uint32_t>(*count);
}

float shapePruneThreshold(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return 0.0f;
    if (!value->is_number()) throw std::invalid_argument("prune_threshold must be a number");
    const auto threshold = value->get<float>();
    if (!(threshold >= 0.0f && threshold < 1.0f)) {
        throw std::invalid_argument("prune_threshold must be at least 0 and below 1");
    }
    return threshold;
}

std::optional<std::uint32_t> shapeSourceBlock(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return std::nullopt;
    const auto block = core::jsonInt(*value);
    if (!block || *block < 0) throw std::invalid_argument("source_block must be a block id");
    return static_cast<std::uint32_t>(*block);
}

std::optional<std::uint32_t> optionalWhole(const nlohmann::json* value, const char* label, const char* noun) {
    if (value == nullptr || value->is_null()) return std::nullopt;
    if (!value->is_number_integer() || (!value->is_number_unsigned() && value->get<std::int64_t>() < 0) ||
        value->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument(std::string(label) + " must be " + noun);
    }
    return value->get<std::uint32_t>();
}

std::int64_t requiredIndex(const nlohmann::json* value, const char* label) {
    const auto index = value == nullptr || value->is_null() ? std::nullopt : core::jsonInt(*value);
    if (!index) throw std::invalid_argument(std::string(label) + " must be an integer");
    return *index;
}

std::vector<fo4::nif::Influence> skinInfluences(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    if (!list.is_array()) throw std::invalid_argument("influences must be a list of {bone, weight} objects");
    std::vector<fo4::nif::Influence> influences;
    for (const auto& entry : list) {
        if (!entry.is_object() || !entry.contains("bone") || !entry.contains("weight")) {
            throw std::invalid_argument("influences must be a list of {bone, weight} objects");
        }
        const auto bone = requiredIndex(&entry.at("bone"), "influence bone");
        if (!entry.at("weight").is_number()) throw std::invalid_argument("influence weight must be a number");
        influences.push_back(fo4::nif::Influence{static_cast<std::int32_t>(bone),
                                                entry.at("weight").get<float>()});
    }
    return influences;
}

fo4::nif::SkinEditRequest skinEditArguments(const nlohmann::json& args) {
    const auto kind = fo4::nif::parse_skin_edit_kind(stringArgument(args, 2));
    if (!kind) {
        throw std::invalid_argument("kind must be set_influences, copy_bone or mirror_weights");
    }
    const auto block = requiredIndex(argument(args, 3), "block");
    if (block < 0) throw std::invalid_argument("block must be a block id");
    fo4::nif::SkinEditRequest request;
    request.kind = *kind;
    request.block = static_cast<std::uint32_t>(block);
    const auto* vertex = argument(args, 4);
    if (vertex != nullptr && !vertex->is_null()) {
        const auto index = requiredIndex(vertex, "vertex");
        if (index < 0) throw std::invalid_argument("vertex must be a vertex index");
        request.vertex = static_cast<std::uint32_t>(index);
    }
    request.influences = skinInfluences(argument(args, 5));
    const auto* fromBone = argument(args, 6);
    if (fromBone != nullptr && !fromBone->is_null()) {
        request.from_bone = static_cast<std::int32_t>(requiredIndex(fromBone, "from_bone"));
    }
    const auto* toBone = argument(args, 7);
    if (toBone != nullptr && !toBone->is_null()) {
        request.to_bone = static_cast<std::int32_t>(requiredIndex(toBone, "to_bone"));
    }
    request.keep_source = boolArgument(args, 8, false);
    const auto* lane = argument(args, 9);
    if (lane != nullptr && !lane->is_null()) {
        const auto index = requiredIndex(lane, "lane");
        if (index < 0 || index > 2) throw std::invalid_argument("lane must be 0, 1 or 2");
        request.lane = static_cast<std::uint8_t>(index);
    }
    request.from_positive_side = boolArgument(args, 10, true);
    return request;
}

assets::SliderFiles sliderFiles(const nlohmann::json& args, std::size_t first) {
    return {stringArgument(args, first), stringArgument(args, first + 1), stringArgument(args, first + 2),
            stringArgument(args, first + 3)};
}

std::vector<fo4::nif::SliderWeight> sliderWeights(const nlohmann::json* value) {
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>()) : *value;
    if (!list.is_array()) throw std::invalid_argument("sliders must be a list of {name, weight} objects");
    std::vector<fo4::nif::SliderWeight> weights;
    for (const auto& entry : list) {
        if (!entry.is_object() || !entry.contains("name") || !entry.at("name").is_string() ||
            !entry.contains("weight") || !entry.at("weight").is_number()) {
            throw std::invalid_argument("sliders must be a list of {name, weight} objects");
        }
        weights.push_back({entry.at("name").get<std::string>(), entry.at("weight").get<float>()});
    }
    return weights;
}

assets::SliderOutput sliderOutput(const nlohmann::json& args, std::size_t outAt, std::size_t first) {
    assets::SliderOutput output;
    output.out = stringArgument(args, outAt);
    output.dryRun = boolArgument(args, first, false);
    output.overwrite = boolArgument(args, first + 1, false);
    output.expectedSource = stringArgument(args, first + 2);
    output.geometry = boolArgument(args, first + 3, false);
    return output;
}

float sliderNumber(const nlohmann::json& args, std::size_t index, const char* label) {
    const auto* value = argument(args, index);
    if (value == nullptr || value->is_null()) return 0.0f;
    if (!value->is_number()) throw std::invalid_argument(std::string(label) + " must be a number");
    const auto number = value->get<double>();
    if (!std::isfinite(number) || std::fabs(number) > std::numeric_limits<float>::max()) {
        throw std::invalid_argument(std::string(label) + " must be a finite number");
    }
    return static_cast<float>(number);
}

assets::ConformRequest sliderConformRequest(const nlohmann::json& args) {
    assets::ConformRequest request;
    request.body = stringArgument(args, 2);
    const auto bodyBlock = requiredIndex(argument(args, 3), "body_block");
    if (bodyBlock < 0 || bodyBlock > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("body_block must be a block id");
    }
    request.bodyBlock = static_cast<std::uint32_t>(bodyBlock);
    if (const auto* blocks = argument(args, 4); blocks != nullptr && !blocks->is_null()) {
        if (!blocks->is_array()) throw std::invalid_argument("blocks must be a list of block ids");
        for (const auto& entry : *blocks) {
            const auto block = requiredIndex(&entry, "blocks entry");
            if (block < 0 || block > std::numeric_limits<std::uint32_t>::max()) {
                throw std::invalid_argument("blocks must hold block ids");
            }
            request.blocks.push_back(static_cast<std::uint32_t>(block));
        }
    }
    const auto mode = stringArgument(args, 5);
    if (mode == "snap") {
        request.options.mode = fo4::nif::ConformMode::snap;
    } else if (mode.empty() || mode == "push_out") {
        request.options.mode = fo4::nif::ConformMode::push_out;
    } else {
        throw std::invalid_argument("mode must be snap or push_out");
    }
    request.options.offset = sliderNumber(args, 6, "offset");
    request.options.max_distance = sliderNumber(args, 7, "max_distance");
    if (request.options.max_distance < 0.0f) throw std::invalid_argument("max_distance must not be negative");
    request.bodyFiles = sliderFiles(args, 8);
    request.bodyWeights = sliderWeights(argument(args, 12));
    return request;
}

assets::PresetChoice presetChoice(const nlohmann::json& args, std::size_t first) {
    assets::PresetChoice choice;
    choice.path = stringArgument(args, first);
    choice.name = stringArgument(args, first + 1);
    const auto size = stringArgument(args, first + 2);
    if (size == "small") {
        choice.size = fo4::nif::PresetSize::small;
    } else if (!size.empty() && size != "big") {
        throw std::invalid_argument("size must be big or small");
    }
    return choice;
}

std::vector<std::string> stringList(const nlohmann::json& args, std::size_t index, const char* label) {
    const auto* value = argument(args, index);
    if (value == nullptr || value->is_null()) return {};
    const auto list = value->is_string() ? nlohmann::json::parse(value->get<std::string>(), nullptr, false) : *value;
    if (!list.is_array()) throw std::invalid_argument(std::string(label) + " must be a list of strings");
    std::vector<std::string> out;
    for (const auto& entry : list) {
        if (!entry.is_string()) throw std::invalid_argument(std::string(label) + " must be a list of strings");
        out.push_back(entry.get<std::string>());
    }
    return out;
}

assets::BatchRequest sliderBatchRequest(const nlohmann::json& args) {
    assets::BatchRequest request;
    for (auto& osp : stringList(args, 0, "osp_paths")) request.osps.emplace_back(std::move(osp));
    request.sets = stringList(args, 1, "sets");
    request.shapeData = stringArgument(args, 2);
    request.dataDir = stringArgument(args, 3);
    request.preset = presetChoice(args, 4);
    request.dryRun = boolArgument(args, 7, false);
    request.overwrite = boolArgument(args, 8, false);
    return request;
}


}

NifTarget::NifTarget(assets::NifService& service,
                     assets::TextureResolver& textures,
                     platform::Services& platform,
                     plugin::IPluginBackend& plugins)
    : service_(service), textures_(textures), platform_(platform), plugins_(plugins) {}

NifTarget::~NifTarget() {
    std::lock_guard lock(scratchMutex_);
    for (const auto& path : scratchPaths_) {
        std::error_code ec;
        std::filesystem::remove_all(path.parent_path(), ec);
    }
}

Result<nlohmann::json> NifTarget::invoke(std::string_view method,
                                         const nlohmann::json& args) {
    if (method == "CreateMeshScratch") {
        try {
            static std::atomic_uint64_t serial{0};
            const auto root = std::filesystem::temp_directory_path();
            for (;;) {
                const auto name = "garden-mesh-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(serial++);
                const auto directory = root / name;
                if (!std::filesystem::create_directory(directory)) continue;
                const auto path = directory / "scratch.nif";
                std::lock_guard lock(scratchMutex_);
                scratchPaths_.push_back(path);
                return nlohmann::json(path.string());
            }
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"ScratchFailed", ex.what()});
        }
    }
    if (method == "DiscardMeshScratch") {
        std::lock_guard lock(scratchMutex_);
        const std::filesystem::path path = stringArgument(args, 0);
        const auto it = std::find(scratchPaths_.begin(), scratchPaths_.end(), path);
        if (it == scratchPaths_.end()) return std::unexpected(Error{"InvalidPath", "Unknown mesh scratch file"});
        std::error_code ec;
        std::filesystem::remove_all(it->parent_path(), ec);
        if (ec) return std::unexpected(Error{"ScratchFailed", ec.message()});
        scratchPaths_.erase(it);
        return nlohmann::json("");
    }
    if (method == "BrowseForFile") {
        return pathResult(platform_.pickFile({stringArgument(args, 0), stringArgument(args, 1), {}}));
    }
    if (method == "BrowseForFolder") {
        return pathResult(platform_.pickFolder({stringArgument(args, 0), {}, {}}));
    }
    if (method == "BrowseForSave") {
        auto filter = stringArgument(args, 1);
        if (filter.empty()) filter = "NIF mesh|*.nif|All files|*.*";
        return pathResult(platform_.pickSavePath({stringArgument(args, 0), filter, {}}));
    }
    if (method == "Inspect") return serviceText(service_.inspect(stringArgument(args, 0)));
    if (method == "Geo") return serviceJsonText(service_.geometry(stringArgument(args, 0)));
    if (method == "GeoSkinned") return serviceJsonText(service_.geometry(stringArgument(args, 0), true));
    if (method == "Verify") return serviceText(service_.verify(stringArgument(args, 0)));
    if (method == "Tree") return serviceJsonText(service_.tree(stringArgument(args, 0)));
    if (method == "Segments") {
        const auto block = intNumberArgument(args, 1, -1);
        if (block < 0) return std::unexpected(Error{"BlockIndexMissing", "block index required"});
        return serviceJsonText(service_.segments(stringArgument(args, 0), static_cast<std::uint32_t>(block)));
    }
    if (method == "GenerateSsf") {
        const auto block = intNumberArgument(args, 1, -1);
        if (block < 0) return std::unexpected(Error{"BlockIndexMissing", "block index required"});
        return serviceTextOrExists(service_.generateSsf(stringArgument(args, 0), static_cast<std::uint32_t>(block),
                                                        stringArgument(args, 2), boolArgument(args, 3)));
    }
    if (method == "Fix") {
        if (const auto* check = argument(args, 2); check && !check->is_null() && (!check->is_string() || check->get<std::string>().empty()))
            return serviceText(std::unexpected(Error{"InvalidArgument", "Invalid NIF repair check"}));
        auto fixed = service_.fix(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                  boolArgument(args, 3));
        return serviceTextOrExists(std::move(fixed));
    }
    if (method == "ExportGltf") {
        const auto textureMode = assets::parseGltfTextureMode(stringArgument(args, 4));
        if (!textureMode) {
            return std::unexpected(
                Error{"InvalidTextureMode", "textures must be copy, png, embed or uri"});
        }
        assets::NifGltfOptions options;
        options.materials = boolArgument(args, 3, true);
        options.textures = *textureMode;
        options.tangents = boolArgument(args, 5, true);
        options.vertexColours = boolArgument(args, 6, true);
        const auto resolver = textures_.assetResolver();
        options.assets = resolver.get();
        auto exported = assets::exportNifGltf(stringArgument(args, 0), stringArgument(args, 1), boolArgument(args, 2), options);
        return serviceTextOrExists(std::move(exported));
    }
    if (method == "ShapeOp") {
        try {
            const auto* crease = argument(args, 4);
            const auto creaseDegrees = crease && crease->is_number() ? crease->get<float>() : 180.0f;
            const auto* ratio = argument(args, 6);
            const auto ratioValue = ratio && ratio->is_number() ? ratio->get<float>() : 0.5f;
            const auto maxInfluences = shapeInfluences(argument(args, 7));
            const auto pruneThreshold = shapePruneThreshold(argument(args, 8));
            const auto sourceBlock = shapeSourceBlock(argument(args, 9));
            auto result = service_.shapeOp(stringArgument(args, 0), stringArgument(args, 1),
                                           stringArgument(args, 2), shapeBlocks(argument(args, 3)),
                                           creaseDegrees, boolArgument(args, 5), ratioValue, maxInfluences,
                                           pruneThreshold, sourceBlock, shapeModelArguments(args),
                                           stringArgument(args, 18), stringArgument(args, 19));
            return serviceTextOrExists(std::move(result));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinInfluences") {
        try {
            const auto block = requiredIndex(argument(args, 1), "block");
            const auto vertex = requiredIndex(argument(args, 2), "vertex");
            if (block < 0) throw std::invalid_argument("block must be a block id");
            if (vertex < 0) throw std::invalid_argument("vertex must be a vertex index");
            return serviceJsonText(service_.influences(stringArgument(args, 0), static_cast<std::uint32_t>(block),
                                                        static_cast<std::uint32_t>(vertex)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinInfluencedBy") {
        try {
            const auto block = requiredIndex(argument(args, 1), "block");
            const auto bone = requiredIndex(argument(args, 2), "bone");
            if (block < 0) throw std::invalid_argument("block must be a block id");
            if (bone < 0 || bone > std::numeric_limits<std::int32_t>::max()) {
                throw std::invalid_argument("bone must be a bone index");
            }
            const auto* minimum = argument(args, 3);
            float threshold = 0.01f;
            if (minimum != nullptr && !minimum->is_null()) {
                if (!minimum->is_number()) throw std::invalid_argument("minimum must be a number");
                threshold = minimum->get<float>();
            }
            return serviceJsonText(service_.influencedBy(stringArgument(args, 0),
                                                         static_cast<std::uint32_t>(block),
                                                         static_cast<std::int32_t>(bone), threshold));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinValidate") {
        try {
            const auto block = requiredIndex(argument(args, 1), "block");
            if (block < 0) throw std::invalid_argument("block must be a block id");
            return serviceJsonText(service_.validateSkin(stringArgument(args, 0), static_cast<std::uint32_t>(block)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinBinding") {
        try {
            std::optional<std::uint32_t> block;
            if (const auto* value = argument(args, 1); value != nullptr && !value->is_null()) {
                const auto index = requiredIndex(value, "block");
                if (index < 0 || index > std::numeric_limits<std::uint32_t>::max()) {
                    throw std::invalid_argument("block must be a block id");
                }
                block = static_cast<std::uint32_t>(index);
            }
            return serviceJsonText(assets::readSkinBinding(stringArgument(args, 0), block, stringArgument(args, 2),
                                                           stringArgument(args, 3)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinEdit") {
        try {
            const auto request = skinEditArguments(args);
            auto edited = assets::applySkinEdit(stringArgument(args, 0), request, stringArgument(args, 1),
                                                stringArgument(args, 12), boolArgument(args, 11));
            return serviceTextOrExists(std::move(edited));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SkinToolOp") {
        nlohmann::json body;
        try {
            body = nlohmann::json::parse(stringArgument(args, 3));
        } catch (const std::exception& ex) {
            return serviceJsonText(std::unexpected(Error{"SkinToolFailed", std::string("the skin tool arguments are not JSON: ") + ex.what()}));
        }
        return serviceJsonText(assets::applySkinTool(stringArgument(args, 0), stringArgument(args, 2), body,
                                                     stringArgument(args, 1), stringArgument(args, 5),
                                                     boolArgument(args, 4)));
    }
    if (method == "SliderList") {
        return serviceJsonText(assets::listSliders(stringArgument(args, 0), sliderFiles(args, 1)));
    }
    if (method == "SliderApply") {
        try {
            return serviceJsonText(assets::applySliders(stringArgument(args, 0), sliderFiles(args, 2),
                                                        sliderWeights(argument(args, 6)), sliderOutput(args, 1, 7)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SliderConform") {
        try {
            return serviceJsonText(assets::conformOutfit(stringArgument(args, 0), sliderConformRequest(args),
                                                         sliderOutput(args, 1, 13)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "SliderPresets") {
        return serviceJsonText(assets::listPresets(stringArgument(args, 0)));
    }
    if (method == "SliderCategories") {
        return serviceJsonText(assets::listCategories(stringArgument(args, 0)));
    }
    if (method == "SliderPresetWeights" || method == "SliderSavePreset" || method == "SliderBatchBuild") {
        try {
            if (method == "SliderPresetWeights") {
                return serviceJsonText(assets::presetWeights(stringArgument(args, 0), sliderFiles(args, 4), presetChoice(args, 1)));
            }
            if (method == "SliderSavePreset") {
                assets::PresetSave save;
                save.set = stringArgument(args, 3);
                save.weights = sliderWeights(argument(args, 4));
                save.overwrite = boolArgument(args, 5, false);
                if (const auto* other = argument(args, 6); other != nullptr && !other->is_null()) save.otherWeights = sliderWeights(other);
                if (const auto* groups = argument(args, 7); groups != nullptr && !groups->is_null()) {
                    save.groups = stringList(args, 7, "groups");
                }
                return serviceJsonText(assets::savePreset(presetChoice(args, 0), save));
            }
            return serviceJsonText(assets::batchBuild(sliderBatchRequest(args)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "Import") {
        const auto collision = importCollision(args);
        if (!collision) return std::unexpected(collision.error());
        assets::NifImportOptions options;
        options.material = stringArgument(args, 2);
        options.diffuseTexture = stringArgument(args, 3);
        options.normalTexture = stringArgument(args, 4);
        options.collision = *collision;
        options.fromBlender = boolArgument(args, 6);
        const auto mass = massArgument(args, 7);
        if (!mass) return std::unexpected(mass.error());
        options.massKg = *mass;
        auto imported = service_.importObj(stringArgument(args, 0), stringArgument(args, 1), options, boolArgument(args, 8));
        return serviceTextOrExists(std::move(imported));
    }
    if (method == "CollisionInfo") {
        const auto layers = collisionLayers(plugins_);
        return serviceJsonText(collision_.info(stringArgument(args, 0), layers));
    }
    if (method == "CollisionGeo") return serviceJsonText(collision_.geometry(stringArgument(args, 0)));
    if (method == "CollisionSet") {
        const auto layers = collisionLayers(plugins_);
        const auto request = collisionSetArguments(args, layers);
        if (!request) return std::unexpected(request.error());
        auto result = collision_.set(*request);
        return serviceTextOrExists(std::move(result));
    }
    if (method == "CollisionRemove") {
        auto result = collision_.remove(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                        boolArgument(args, 3), stringArgument(args, 4));
        return serviceTextOrExists(std::move(result));
    }
    if (method == "ImportGltf") {
        assets::NifImportOptions options;
        options.material = stringArgument(args, 2);
        options.diffuseTexture = stringArgument(args, 3);
        options.normalTexture = stringArgument(args, 4);
        const auto collision = importCollision(args);
        if (!collision) return std::unexpected(collision.error());
        if (*collision != assets::NifCollisionShape::none && *collision != assets::NifCollisionShape::box) {
            return std::unexpected(Error{"InvalidCollisionKind", "glTF import supports collision 'none' or 'box' only"});
        }
        options.collision = *collision;
        options.skeleton = stringArgument(args, 6);
        auto imported = service_.importGltf(stringArgument(args, 0), stringArgument(args, 1), options, boolArgument(args, 7));
        return serviceTextOrExists(std::move(imported));
    }
    if (method == "ApplyEdits") {
        try {
            const auto editsText = stringArgument(args, 1);
            const auto edits = nlohmann::json::parse(editsText);
            return serviceText(service_.applyEdits(stringArgument(args, 0), edits, stringArgument(args, 2),
                                                   stringArgument(args, 3)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "ConnectPoints") return serviceJsonText(service_.connectPoints(stringArgument(args, 0)));
    if (method == "ApplyConnectPoints") {
        return serviceTextOrExists(service_.applyConnectPoints(stringArgument(args, 0), stringArgument(args, 1),
                                                               stringArgument(args, 2), boolArgument(args, 3),
                                                               stringArgument(args, 4)));
    }
    if (method == "UvGet") return serviceJsonText(assets::renderUvSummary(stringArgument(args, 0)));
    if (method == "UvTransform") {
        const int block = intNumberArgument(args, 1, -1);
        if (block < 0) return std::unexpected(Error{"InvalidBlock", "block must be a positive shape block id"});
        const auto* channelArgument = argument(args, 2);
        const int channel = channelArgument == nullptr || channelArgument->is_null() ? 0 : intNumberArgument(args, 2, -1);
        if (channel != 0 && channel != 2) return std::unexpected(Error{"InvalidChannel", "channel must be 0 or 2"});
        const auto number = [&args](std::size_t index, float fallback) {
            const auto* value = argument(args, index);
            if (value == nullptr || !value->is_number()) return fallback;
            const double parsed = value->get<double>();
            return std::isfinite(parsed) ? static_cast<float>(parsed) : fallback;
        };
        assets::UvTransform transform;
        transform.du = number(3, 0.0f);
        transform.dv = number(4, 0.0f);
        transform.sx = number(5, 1.0f);
        transform.sy = number(6, 1.0f);
        transform.rotation_degrees = number(7, 0.0f);
        return serviceTextOrExists(assets::applyUvTransform(stringArgument(args, 0), static_cast<std::uint32_t>(block),
                                                            channel, transform, stringArgument(args, 8),
                                                            boolArgument(args, 9)));
    }
    if (method == "UvOp") {
        nlohmann::json body;
        try {
            body = nlohmann::json::parse(stringArgument(args, 1));
        } catch (const std::exception& ex) {
            return serviceJsonText(std::unexpected(Error{"UvOpFailed", std::string("the UV arguments are not JSON: ") + ex.what()}));
        }
        return serviceJsonText(nifUvOp(stringArgument(args, 0), body));
    }
    if (method == "VertexColorGet") return serviceJsonText(assets::renderVertexColors(stringArgument(args, 0)));
    if (method == "VertexColorSet") {
        const auto op = assets::parseVertexColorOp(args);
        if (!op) return std::unexpected(op.error());
        return serviceTextOrExists(assets::applyVertexColor(stringArgument(args, 0), *op, stringArgument(args, 9),
                                                            stringArgument(args, 10), boolArgument(args, 11)));
    }
    if (method == "CreateTextureSet") {
        try {
            const auto* block = argument(args, 1);
            const auto* textures = argument(args, 2);
            if (block == nullptr || !block->is_number_integer() ||
                (!block->is_number_unsigned() && block->get<std::int64_t>() < 0) ||
                block->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(Error{"InvalidBlock", "CreateTextureSet needs a whole block index"});
            }
            if (textures == nullptr || !textures->is_array()) {
                return std::unexpected(Error{"InvalidArgument", "CreateTextureSet needs a list of texture paths"});
            }
            return serviceTextOrExists(service_.createTextureSet(stringArgument(args, 0), block->get<std::uint32_t>(),
                                                                 textures->get<std::vector<std::string>>(),
                                                                 stringArgument(args, 3), stringArgument(args, 4),
                                                                 boolArgument(args, 5)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "AttachAlpha") {
        try {
            const auto* block = argument(args, 1);
            const auto* flags = argument(args, 2);
            const auto* threshold = argument(args, 3);
            if (block == nullptr || !block->is_number_integer() ||
                (!block->is_number_unsigned() && block->get<std::int64_t>() < 0) ||
                block->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(Error{"InvalidBlock", "AttachAlpha needs a whole block index"});
            }
            std::uint16_t parsed_flags = 236;
            if (flags != nullptr && !flags->is_null()) {
                if (!flags->is_number_integer() ||
                    (!flags->is_number_unsigned() && flags->get<std::int64_t>() < 0) ||
                    flags->get<std::uint64_t>() > std::numeric_limits<std::uint16_t>::max()) {
                    return std::unexpected(Error{"InvalidArgument", "AttachAlpha needs flags from 0 to 65535"});
                }
                parsed_flags = static_cast<std::uint16_t>(flags->get<std::uint64_t>());
            }
            std::uint8_t parsed_threshold = 128;
            if (threshold != nullptr && !threshold->is_null()) {
                if (!threshold->is_number_integer() ||
                    (!threshold->is_number_unsigned() && threshold->get<std::int64_t>() < 0) ||
                    threshold->get<std::uint64_t>() > std::numeric_limits<std::uint8_t>::max()) {
                    return std::unexpected(Error{"InvalidArgument", "AttachAlpha needs a threshold from 0 to 255"});
                }
                parsed_threshold = static_cast<std::uint8_t>(threshold->get<std::uint64_t>());
            }
            return serviceTextOrExists(service_.attachAlpha(
                stringArgument(args, 0), block->get<std::uint32_t>(), parsed_flags, parsed_threshold,
                stringArgument(args, 4), stringArgument(args, 5), boolArgument(args, 6)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "RemoveBlock") {
        try {
            const auto* block = argument(args, 1);
            if (block == nullptr || !block->is_number_integer() ||
                (!block->is_number_unsigned() && block->get<std::int64_t>() < 0) ||
                block->get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
                return std::unexpected(Error{"InvalidBlock", "RemoveBlock needs a whole block index"});
            }
            return serviceTextOrExists(service_.removeBlock(stringArgument(args, 0), block->get<std::uint32_t>(),
                                                            stringArgument(args, 2), stringArgument(args, 3),
                                                            boolArgument(args, 4)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "BlockOp") {
        try {
            const bool named = rpcArgsAreNamed(args);
            const auto optionalBlock = [&](std::size_t index, const char* label, std::string_view key) {
                return optionalWhole(fieldArgument(args, index, key), label, "a whole block index");
            };
            const auto* blocksValue = fieldArgument(args, 5, "blocks");
            const auto* groupsValue = fieldArgument(args, 9, "groups");
            const auto* keysValue = fieldArgument(args, 14, "keys");
            return serviceTextOrExists(service_.blockOp(
                named ? stringField(args, 0, "path") : stringArgument(args, 0),
                named ? stringField(args, 1, "op") : stringArgument(args, 1),
                optionalBlock(2, "block", "block"), optionalBlock(3, "child", "child"),
                named ? stringField(args, 4, "donor_path") : stringArgument(args, 4),
                shapeBlocks(blocksValue), named ? stringField(args, 6, "out_nif") : stringArgument(args, 6),
                named ? stringField(args, 7, "expected_source") : stringArgument(args, 7),
                named ? boolField(args, 8, "overwrite") : boolArgument(args, 8), triangleGroups(groupsValue),
                named ? stringField(args, 10, "pose_path") : stringArgument(args, 10),
                named ? stringField(args, 11, "pose") : stringArgument(args, 11),
                named ? stringField(args, 12, "channel") : stringArgument(args, 12),
                optionalWhole(fieldArgument(args, 13, "interpolation"), "interpolation", "a whole number"),
                keyArguments(keysValue)));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "ReadKeys") {
        const auto block = intNumberArgument(args, 1, -1);
        if (block < 0) return std::unexpected(Error{"BlockIndexMissing", "block index required"});
        return serviceJsonText(service_.keys(stringArgument(args, 0), static_cast<std::uint32_t>(block)));
    }
    if (method == "PoseList") {
        try {
            return serviceText(service_.listPoses(stringArgument(args, 0), stringArgument(args, 1),
                                                  optionalWhole(argument(args, 2), "block", "a whole block index")));
        } catch (const std::exception& ex) {
            return std::unexpected(Error{"InvalidArgument", ex.what()});
        }
    }
    if (method == "GetTexture") {
        const auto* reconstruct = argument(args, 3);
        return nlohmann::json(textures_.getTexturePngDataUrl(
            stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
            reconstruct != nullptr && reconstruct->is_boolean() && reconstruct->get<bool>()));
    }
    if (method == "OpenFolder") {
        auto opened = platform_.openFolder(stringArgument(args, 0));
        if (!opened) return std::unexpected(opened.error());
        return nlohmann::json(std::string{});
    }
    if (method == "MaterialShapes") {
        return serviceJsonText(assets::NifMaterialLink(textures_).shapes(stringArgument(args, 0), stringArgument(args, 1)));
    }
    if (method == "MaterialCompare" || method == "MaterialTextureEdits") {
        const auto* shape = argument(args, 1);
        const int block = shape ? core::jsonIntSaturated(*shape).value_or(-1) : -1;
        const assets::NifMaterialLink link(textures_);
        return serviceJsonText(method == "MaterialCompare"
                                   ? link.compare(stringArgument(args, 0), block, stringArgument(args, 2))
                                   : link.textureEdits(stringArgument(args, 0), block, stringArgument(args, 2)));
    }
    if (method == "StageDroppedFile") return stageDroppedFile(args);
    if (method == "ResolveAsset") return resolveAsset(args);
    if (method == "AuditAssetUsage") return auditAssetUsage(args);
    if (method == "LoadOrderReport") return loadOrderReport(args);
    if (method == "LoadOrderReportProgress") {
        return nlohmann::json(nlohmann::json{{"done", reportDone_.load(std::memory_order_relaxed)},
                                             {"total", reportTotal_.load(std::memory_order_relaxed)}}.dump());
    }
    if (method == "RecalculateObjectBounds") return recalculateObjectBounds(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown NIF RPC method: " + std::string(method)});
}

}
