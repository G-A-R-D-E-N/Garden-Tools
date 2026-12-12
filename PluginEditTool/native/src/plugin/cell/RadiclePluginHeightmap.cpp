#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/world_heightmap.hpp>
#include <fo4/forms/land_edit.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/land/height_image.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4ide::plugin {

namespace {

namespace env = fo4::env;
namespace land = fo4::land;

constexpr std::uintmax_t k_heightmap_file_limit = 256ull * 1024ull * 1024ull;
constexpr std::size_t k_heightmap_listed_cells = 200;
constexpr const char* k_sidecar_suffix = ".heightmap.json";

struct HeightmapSettings {
    std::optional<std::int32_t> minX;
    std::optional<std::int32_t> minY;
    std::optional<std::int32_t> maxX;
    std::optional<std::int32_t> maxY;
    std::optional<float> offset;
    std::optional<float> scale;
    std::optional<land::HeightImageFormat> format;
    std::uint32_t rawWidth{0};
};

nlohmann::json objectArgument(const nlohmann::json& arguments, std::size_t index) {
    auto value = support::argumentAt(arguments, index);
    if (value.is_string()) {
        const auto text = value.get<std::string>();
        if (text.empty()) return nlohmann::json::object();
        value = nlohmann::json::parse(text);
    }
    if (value.is_null()) return nlohmann::json::object();
    if (!value.is_object()) throw std::invalid_argument("options must be a JSON object");
    return value;
}

std::optional<std::int32_t> gridField(const nlohmann::json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end() || found->is_null()) return std::nullopt;
    if (!found->is_number_integer()) throw std::invalid_argument(std::string(name) + " must be an integer cell coordinate");
    const auto value = found->get<std::int64_t>();
    if (value < -1'000'000 || value > 1'000'000) throw std::invalid_argument(std::string(name) + " is out of range");
    return static_cast<std::int32_t>(value);
}

std::optional<float> numberField(const nlohmann::json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end() || found->is_null()) return std::nullopt;
    if (!found->is_number()) throw std::invalid_argument(std::string(name) + " must be a number");
    const auto value = found->get<double>();
    if (!std::isfinite(value) || std::abs(value) > 1.0e9) throw std::invalid_argument(std::string(name) + " is out of range");
    return static_cast<float>(value);
}

std::optional<land::HeightImageFormat> formatField(const nlohmann::json& object) {
    const auto found = object.find("format");
    if (found == object.end() || found->is_null()) return std::nullopt;
    if (!found->is_string()) throw std::invalid_argument("format must be \"png\" or \"raw\"");
    const auto text = support::asciiLower(found->get<std::string>());
    if (text == "png") return land::HeightImageFormat::png16;
    if (text == "raw" || text == "r16") return land::HeightImageFormat::raw16;
    throw std::invalid_argument("format must be \"png\" or \"raw\"");
}

HeightmapSettings settingsFrom(const nlohmann::json& object) {
    HeightmapSettings settings;
    settings.minX = gridField(object, "minX");
    settings.minY = gridField(object, "minY");
    settings.maxX = gridField(object, "maxX");
    settings.maxY = gridField(object, "maxY");
    settings.offset = numberField(object, "offset");
    settings.scale = numberField(object, "scale");
    settings.format = formatField(object);
    if (const auto width = gridField(object, "rawWidth")) {
        if (*width <= 0) throw std::invalid_argument("rawWidth must be positive");
        settings.rawWidth = static_cast<std::uint32_t>(*width);
    }
    if (settings.scale && *settings.scale <= 0.0f) throw std::invalid_argument("scale must be greater than 0");
    return settings;
}

void fillMissing(HeightmapSettings& settings, const HeightmapSettings& fallback) {
    if (!settings.minX) settings.minX = fallback.minX;
    if (!settings.minY) settings.minY = fallback.minY;
    if (!settings.maxX) settings.maxX = fallback.maxX;
    if (!settings.maxY) settings.maxY = fallback.maxY;
    if (!settings.offset) settings.offset = fallback.offset;
    if (!settings.scale) settings.scale = fallback.scale;
    if (settings.rawWidth == 0) settings.rawWidth = fallback.rawWidth;
}

std::filesystem::path sidecarPath(const std::filesystem::path& image) {
    auto text = image.native();
    text += std::filesystem::path(k_sidecar_suffix).native();
    return std::filesystem::path(text);
}

std::optional<std::vector<std::uint8_t>> readLimitedFile(const std::filesystem::path& path) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error)) return std::nullopt;
    const auto size = std::filesystem::file_size(path, error);
    if (error || size > k_heightmap_file_limit) return std::nullopt;
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (size > 0) in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!in) return std::nullopt;
    return bytes;
}

std::optional<HeightmapSettings> readSidecar(const std::filesystem::path& image, std::string& worldspace) {
    const auto bytes = readLimitedFile(sidecarPath(image));
    if (!bytes || bytes->size() > 64 * 1024) return std::nullopt;
    try {
        const auto parsed = nlohmann::json::parse(bytes->begin(), bytes->end());
        if (!parsed.is_object()) return std::nullopt;
        worldspace = parsed.value("worldspace", std::string());
        auto settings = settingsFrom(parsed);
        if (settings.rawWidth == 0) {
            if (const auto width = gridField(parsed, "width"); width && *width > 0) {
                settings.rawWidth = static_cast<std::uint32_t>(*width);
            }
        }
        return settings;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

void writeBytes(const std::filesystem::path& path, std::span<const std::uint8_t> bytes) {
    std::error_code error;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
    fo4::io::write_file_atomic(path, std::as_bytes(bytes));
}

const char* formatName(land::HeightImageFormat format) {
    return format == land::HeightImageFormat::png16 ? "png" : "raw";
}

nlohmann::json rangeJson(const env::HeightmapCellRange& range) {
    return {{"minX", range.min_x}, {"minY", range.min_y}, {"maxX", range.max_x}, {"maxY", range.max_y}};
}

std::string landStatusCode(fo4::forms::LandEditStatus status) {
    using Status = fo4::forms::LandEditStatus;
    switch (status) {
        case Status::edited: return "Edited";
        case Status::cell_missing: return "CellNotFound";
        case Status::cell_deleted: return "CellDeleted";
        case Status::not_a_cell: return "CellLandNotACell";
        case Status::land_missing: return "CellLandMissing";
        case Status::malformed: return "CellLandMalformed";
        case Status::invalid_value: return "CellLandInvalid";
        case Status::texture_invalid:
        case Status::texture_limit: return "CellLandWriteFailed";
    }
    return "CellLandWriteFailed";
}

Result<fo4::FormKey> resolveWorld(const env::Environment& environment, const std::string& worldId) {
    const auto key = env::resolve_worldspace_id(environment, worldId);
    if (!key) return std::unexpected(Error{"WorldNotFound", "Worldspace not found: " + worldId});
    return *key;
}

}

Result<nlohmann::json> RadiclePluginBackend::exportWorldHeightmap(const nlohmann::json& arguments) const {
    const auto worldId = support::stringArgument(arguments, 0);
    const auto pathText = support::stringArgument(arguments, 1);
    if (worldId.empty() || pathText.empty()) {
        return std::unexpected(Error{
            "HeightmapArgumentsMissing", "ExportWorldHeightmap requires a worldspace and an output file path"});
    }
    HeightmapSettings settings;
    try {
        settings = settingsFrom(objectArgument(arguments, 2));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"HeightmapOptionsInvalid", error.what()});
    }
    const std::filesystem::path path(pathText);
    const auto format = settings.format ? settings.format : land::height_image_format_for(pathText);
    if (!format) {
        return std::unexpected(Error{
            "HeightmapFormatUnknown", "Use a .png, .raw or .r16 file name, or set format to png or raw"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto environment = borrowedEnvironment();
        const auto world = resolveWorld(*environment, worldId);
        if (!world) return std::unexpected(world.error());

        env::HeightmapCellRange range;
        const bool anyGiven = settings.minX || settings.minY || settings.maxX || settings.maxY;
        if (anyGiven) {
            if (!settings.minX || !settings.minY || !settings.maxX || !settings.maxY) {
                return std::unexpected(Error{
                    "HeightmapRangeInvalid", "Give all of minX, minY, maxX and maxY, or none to use the worldspace bounds"});
            }
            range = {*settings.minX, *settings.minY, *settings.maxX, *settings.maxY};
        } else {
            const auto bounds = env::worldspace_cell_range(*environment, *world);
            if (!bounds) {
                return std::unexpected(Error{
                    "HeightmapRangeMissing",
                    "This worldspace has no object bounds; give minX, minY, maxX and maxY in cells"});
            }
            range = *bounds;
        }
        if (!env::heightmap_range_valid(range)) {
            return std::unexpected(Error{
                "HeightmapRangeInvalid",
                "The cell range must run from min to max with at most " +
                    std::to_string(env::k_heightmap_max_cells_per_side) + " cells on each side"});
        }

        std::optional<env::HeightmapScale> scale;
        if (settings.offset) {
            scale = env::HeightmapScale{*settings.offset, settings.scale.value_or(8.0f)};
        } else if (settings.scale) {
            const auto measured = env::export_world_heightmap(*environment, *world, range);
            scale = env::HeightmapScale{std::floor(measured.lowest), *settings.scale};
        }
        const auto exported = env::export_world_heightmap(*environment, *world, range, scale);
        if (exported.cells_with_land == 0) {
            return std::unexpected(Error{"HeightmapEmpty", "No cell in that range has landscape heights"});
        }
        const auto bytes = land::encode_height_image(exported.image, *format);
        writeBytes(path, bytes);

        const nlohmann::json sidecar{
            {"worldspace", world->to_string()},
            {"minX", range.min_x}, {"minY", range.min_y}, {"maxX", range.max_x}, {"maxY", range.max_y},
            {"offset", exported.scale.offset}, {"scale", exported.scale.scale},
            {"format", formatName(*format)}, {"width", exported.image.width}, {"height", exported.image.height}};
        const auto sidecarText = sidecar.dump(2);
        writeBytes(sidecarPath(path),
                   std::span(reinterpret_cast<const std::uint8_t*>(sidecarText.data()), sidecarText.size()));

        return nlohmann::json(nlohmann::json{
            {"worldspace", world->to_string()},
            {"path", path.string()},
            {"settingsPath", sidecarPath(path).string()},
            {"format", formatName(*format)},
            {"width", exported.image.width},
            {"height", exported.image.height},
            {"range", rangeJson(range)},
            {"offset", exported.scale.offset},
            {"scale", exported.scale.scale},
            {"cellsWithLand", exported.cells_with_land},
            {"cellsWithoutLand", exported.cells_without_land},
            {"malformedCells", exported.malformed_cells},
            {"clippedSamples", exported.clipped_samples},
            {"lowest", exported.lowest},
            {"highest", exported.highest}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"HeightmapExportFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::importWorldHeightmap(const nlohmann::json& arguments) {
    const auto worldId = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto pathText = support::stringArgument(arguments, 2);
    const bool apply = support::boolArgument(arguments, 4, false);
    if (worldId.empty() || patchName.empty() || pathText.empty()) {
        return std::unexpected(Error{
            "HeightmapArgumentsMissing", "ImportWorldHeightmap requires a worldspace, patch plugin and image file path"});
    }
    HeightmapSettings settings;
    try {
        settings = settingsFrom(objectArgument(arguments, 3));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"HeightmapOptionsInvalid", error.what()});
    }
    const std::filesystem::path path(pathText);
    std::string sidecarWorld;
    const auto sidecar = readSidecar(path, sidecarWorld);
    if (sidecar) fillMissing(settings, *sidecar);
    const auto format = settings.format ? settings.format
                                        : (sidecar && sidecar->format ? sidecar->format
                                                                      : land::height_image_format_for(pathText));
    if (!format) {
        return std::unexpected(Error{
            "HeightmapFormatUnknown", "Use a .png, .raw or .r16 file name, or set format to png or raw"});
    }
    if (!settings.offset) {
        return std::unexpected(Error{
            "HeightmapScaleMissing",
            "Give the offset the image was exported with, or keep its " + std::string(k_sidecar_suffix) +
                " settings file beside it"});
    }
    const auto bytes = readLimitedFile(path);
    if (!bytes) return std::unexpected(Error{"HeightmapFileUnreadable", "Cannot read the image file: " + pathText});
    const auto decoded = land::decode_height_image(*bytes, *format, settings.rawWidth);
    if (!decoded.image) return std::unexpected(Error{"HeightmapImageInvalid", decoded.error});
    const auto& image = *decoded.image;
    const env::HeightmapScale scale{*settings.offset, settings.scale.value_or(8.0f)};

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (apply) {
        if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);
    }

    try {
        CommitScope commit;
        const auto environment = borrowedEnvironment();
        const auto world = resolveWorld(*environment, worldId);
        if (!world) return std::unexpected(world.error());
        if (!sidecarWorld.empty() && sidecarWorld != world->to_string()) {
            return std::unexpected(Error{
                "HeightmapWorldMismatch",
                "The image was exported from " + sidecarWorld + ", not " + world->to_string()});
        }
        if (!settings.minX || !settings.minY) {
            const auto bounds = env::worldspace_cell_range(*environment, *world);
            if (!bounds) {
                return std::unexpected(Error{
                    "HeightmapRangeMissing", "Give minX and minY, the cell at the image's south-west corner"});
            }
            if (!settings.minX) settings.minX = bounds->min_x;
            if (!settings.minY) settings.minY = bounds->min_y;
        }
        const auto range = env::heightmap_range_for_image(image.width, image.height, *settings.minX, *settings.minY);
        if (!range || !env::heightmap_range_valid(*range)) {
            return std::unexpected(Error{
                "HeightmapImageSize",
                "Each side of the image must be 32 samples per cell plus 1, with at most " +
                    std::to_string(env::k_heightmap_max_cells_per_side) + " cells; this one is " +
                    std::to_string(image.width) + " by " + std::to_string(image.height)});
        }
        const auto plan = env::plan_world_heightmap_import(*environment, *world, image, *settings.minX,
                                                           *settings.minY, scale);

        nlohmann::json cells = nlohmann::json::array();
        float largest = 0.0f;
        for (const auto& cell : plan.changed) {
            largest = std::max(largest, cell.largest_change);
            if (cells.size() < k_heightmap_listed_cells) {
                cells.push_back({{"gridX", cell.grid_x}, {"gridY", cell.grid_y},
                                 {"formKey", cell.cell.to_string()}, {"largestChange", cell.largest_change}});
            }
        }
        nlohmann::json report{
            {"worldspace", world->to_string()},
            {"plugin", patchName},
            {"path", path.string()},
            {"format", formatName(*format)},
            {"usedSettingsFile", sidecar.has_value()},
            {"range", rangeJson(plan.range)},
            {"offset", scale.offset},
            {"scale", scale.scale},
            {"changedCells", plan.changed.size()},
            {"unchangedCells", plan.unchanged},
            {"cellsWithoutLand", plan.without_land},
            {"malformedCells", plan.malformed},
            {"largestChange", largest},
            {"cells", std::move(cells)},
            {"applied", false}
        };
        if (!apply || plan.changed.empty()) return nlohmann::json(report.dump());

        auto mutated = patch->plugin;
        std::size_t edited = 0;
        std::size_t neighboursUpdated = 0;
        nlohmann::json skipped = nlohmann::json::array();
        for (const auto& cell : plan.changed) {
            const auto result = fo4::forms::edit_land_heights(mutated, *environment, cell.cell, cell.heights);
            if (result.status != fo4::forms::LandEditStatus::edited) {
                skipped.push_back({{"gridX", cell.grid_x}, {"gridY", cell.grid_y},
                                   {"formKey", cell.cell.to_string()}, {"error", landStatusCode(result.status)}});
                continue;
            }
            ++edited;
            neighboursUpdated += result.neighbours_updated;
        }
        if (edited > 0) stageCellEditLocked(*patch, std::move(mutated));
        report["applied"] = edited > 0;
        report["editedCells"] = edited;
        report["neighboursUpdated"] = neighboursUpdated;
        report["skipped"] = std::move(skipped);
        return nlohmann::json(report.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"HeightmapImportFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
