#include <fo4ide/app/PreviewTarget.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/preview/PreviewRender.hpp>
#include <fo4ide/textures/DdsDecoder.hpp>

namespace fo4ide::app {
namespace {

using json = nlohmann::json;

constexpr int kDefaultCellWidth = 800;
constexpr int kDefaultCellHeight = 600;
constexpr int kDefaultModelSide = 512;

Error failure(std::string type, std::string message) {
    return Error{std::move(type), std::move(message)};
}

Result<std::string> requiredString(const json& options, std::string_view key) {
    const std::string name(key);
    if (!options.is_object() || !options.contains(name) || !options.at(name).is_string() ||
        options.at(name).get<std::string>().empty()) {
        return std::unexpected(failure("InvalidArgument", name + " is required"));
    }
    return options.at(name).get<std::string>();
}

Result<json> parseReply(const json& reply, std::string_view what) {
    if (!reply.is_string()) return reply;
    const auto text = reply.get<std::string>();
    json parsed = json::parse(text, nullptr, false);
    if (parsed.is_discarded()) {
        return std::unexpected(failure("PreviewFailed", std::string(what) + " is not JSON: " + text.substr(0, 160)));
    }
    if (parsed.is_object() && parsed.contains("error") && parsed.at("error").is_string()) {
        return std::unexpected(failure("PreviewFailed", parsed.at("error").get<std::string>()));
    }
    return parsed;
}

Result<preview::CellData> loadCell(rpc::Target& cells, const std::string& cellId) {
    auto reply = cells.invoke("GetPlacedReferences", json::array({cellId}));
    if (!reply) return std::unexpected(reply.error());
    auto parsed = parseReply(*reply, "GetPlacedReferences");
    if (!parsed) return std::unexpected(parsed.error());
    auto cell = preview::parseCellReferences(*parsed);
    if (!cell) return std::unexpected(failure("PreviewFailed", "cell " + cellId + ": " + cell.error().message));
    return cell;
}

Result<preview::GeometryMap> loadGeometry(rpc::Target& cells, const std::vector<std::string>& paths) {
    if (paths.empty()) return preview::GeometryMap{};
    auto reply = cells.invoke("GetGeometryBatch", json::array({json(paths).dump()}));
    if (!reply) return std::unexpected(reply.error());
    auto parsed = parseReply(*reply, "GetGeometryBatch");
    if (!parsed) return std::unexpected(parsed.error());
    return preview::parseGeometry(*parsed);
}

std::vector<std::string> modelPaths(const preview::CellData& cell, std::size_t maxReferences) {
    std::set<std::string> unique;
    std::size_t walked = 0;
    for (const auto& ref : cell.references) {
        if (ref.isMarker) continue;
        if (walked++ >= maxReferences) break;
        if (ref.scolParts.empty()) {
            if (!ref.modelPath.empty()) unique.insert(ref.modelPath);
            continue;
        }
        for (const auto& part : ref.scolParts) {
            if (!part.modelPath.empty()) unique.insert(part.modelPath);
        }
    }
    return {unique.begin(), unique.end()};
}

Result<json> renderCellPng(rpc::Target& cells, const json& options) {
    auto cellId = requiredString(options, "cell_id");
    if (!cellId) return std::unexpected(cellId.error());
    auto render = preview::parseRenderOptions(options, kDefaultCellWidth, kDefaultCellHeight);
    if (!render) return std::unexpected(render.error());
    auto cell = loadCell(cells, *cellId);
    if (!cell) return std::unexpected(cell.error());
    auto geometry = loadGeometry(cells, modelPaths(*cell, render->budget.maxReferences));
    if (!geometry) return std::unexpected(geometry.error());
    auto image = preview::renderCell(*cell, *geometry, *render);
    if (!image) return std::unexpected(image.error());
    image->report["cellFormKey"] = cell->cellFormKey;
    auto png = preview::encodePngBase64(*image);
    if (!png) return std::unexpected(png.error());
    return json{{"image", {{"mimeType", "image/png"}, {"base64", *png}}}, {"report", image->report}};
}

std::string loweredKey(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

preview::TextureMap loadModelTextures(assets::TextureResolver* textures,
                                      const std::string& modelPath,
                                      const preview::ModelMesh& mesh) {
    preview::TextureMap loaded;
    if (textures == nullptr) return loaded;

    std::string nifPath;
    std::error_code ec;
    if (std::filesystem::path(modelPath).is_absolute() && std::filesystem::is_regular_file(modelPath, ec)) {
        nifPath = modelPath;
    } else if (const auto resolved = textures->resolveNif(modelPath)) {
        nifPath = resolved->string();
    }

    for (const auto& shape : mesh.shapes) {
        if (shape.diffuseTexture.empty()) continue;
        const auto key = loweredKey(shape.diffuseTexture);
        if (loaded.contains(key)) continue;
        const auto ddsPath = textures->resolveTextureFile(nifPath, shape.diffuseTexture, "");
        if (!ddsPath) continue;
        std::ifstream stream(*ddsPath, std::ios::binary);
        if (!stream) continue;
        const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                              std::istreambuf_iterator<char>());
        if (bytes.empty()) continue;
        int width = 0;
        int height = 0;
        auto rgba = textures::decodeDds(bytes, width, height);
        if (!rgba || width <= 0 || height <= 0) continue;
        preview::TextureImage image;
        image.width = width;
        image.height = height;
        image.rgba = std::move(*rgba);
        if (image.valid()) loaded.emplace(key, std::move(image));
    }
    return loaded;
}

Result<json> renderModelPng(rpc::Target& cells, assets::TextureResolver* textures, const json& options) {
    auto modelPath = requiredString(options, "model_path");
    if (!modelPath) return std::unexpected(modelPath.error());
    json sized = options;
    if (options.is_object() && options.contains("size")) {
        sized["width"] = options.at("size");
        sized["height"] = options.at("size");
    }
    auto render = preview::parseRenderOptions(sized, kDefaultModelSide, kDefaultModelSide);
    if (!render) return std::unexpected(render.error());
    auto geometry = loadGeometry(cells, {*modelPath});
    if (!geometry) return std::unexpected(geometry.error());
    if (geometry->size() != 1) return std::unexpected(failure("PreviewFailed", "model geometry was not returned"));
    const auto& entry = geometry->begin()->second;
    if (!entry.error.empty()) return std::unexpected(failure("PreviewFailed", entry.error));
    const auto loadedTextures = loadModelTextures(textures, *modelPath, entry);
    auto image = preview::renderModel(entry, *render, loadedTextures.empty() ? nullptr : &loadedTextures);
    if (!image) return std::unexpected(image.error());
    image->report["modelPath"] = *modelPath;
    auto png = preview::encodePngBase64(*image);
    if (!png) return std::unexpected(png.error());
    return json{{"image", {{"mimeType", "image/png"}, {"base64", *png}}}, {"report", image->report}};
}

Result<json> cellLayoutSummary(rpc::Target& cells, const json& options) {
    auto cellId = requiredString(options, "cell_id");
    if (!cellId) return std::unexpected(cellId.error());
    auto cell = loadCell(cells, *cellId);
    if (!cell) return std::unexpected(cell.error());
    auto geometry = loadGeometry(cells, modelPaths(*cell, std::numeric_limits<std::size_t>::max()));
    if (!geometry) return std::unexpected(geometry.error());
    return preview::layoutSummary(*cell, *geometry);
}

}  // namespace

PreviewTarget::PreviewTarget(rpc::Target& cells, assets::TextureResolver* textures)
    : cells_(cells), textures_(textures) {}

Result<json> PreviewTarget::invoke(std::string_view method, const json& args) {
    json options = args.is_array() && !args.empty() ? args[0] : json::object();
    if (method == "RenderCell") return renderCellPng(cells_, options);
    if (method == "RenderModel") return renderModelPng(cells_, textures_, options);
    if (method == "CellLayout") return cellLayoutSummary(cells_, options);
    return std::unexpected(failure("UnknownMethod", "Unknown preview RPC method: " + std::string(method)));
}

}  // namespace fo4ide::app
