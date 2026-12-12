#include <fo4ide/app/ArchiveTarget.hpp>
#include <fo4ide/core/JsonInt.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {
namespace {

int intArgument(const nlohmann::json& args, std::size_t index, int fallback) {
    if (!args.is_array() || index >= args.size()) return fallback;
    return core::jsonIntSaturated(args[index]).value_or(fallback);
}

bool boolArgument(const nlohmann::json& args, std::size_t index) {
    return args.is_array() && index < args.size() && args[index].is_boolean() && args[index].get<bool>();
}

std::filesystem::path utf8Path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

std::vector<std::filesystem::path> lineRoots(const std::string& text) {
    std::vector<std::filesystem::path> roots;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        auto line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) roots.push_back(utf8Path(line));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return roots;
}

nlohmann::json pathResult(Result<std::filesystem::path> result) {
    if (!result) return std::string{};
    return result->string();
}

nlohmann::json textOrError(Result<std::string> result) {
    return result ? nlohmann::json(*result) : nlohmann::json("Error: " + result.error().message);
}

nlohmann::json jsonStringOrError(Result<nlohmann::json> result) {
    if (!result) return nlohmann::json{{"error", "Error: " + result.error().message}}.dump();
    return result->dump();
}

Result<archive::PackOptions> packOptionsFrom(const nlohmann::json& raw) {
    if (!raw.is_object()) return std::unexpected(Error{"ArchiveOptionsInvalid", "pack options must be a JSON object"});
    archive::PackOptions options;
    options.shareData = raw.value("shareData", true);
    const auto split = raw.value("splitMb", std::int64_t{0});
    if (split < 0 || split > (std::int64_t{1} << 20)) {
        return std::unexpected(Error{"ArchiveOptionsInvalid", "splitMb must be between 0 and 1048576"});
    }
    options.splitMb = static_cast<std::uint64_t>(split);
    const auto mode = raw.value("compression", std::string{"perType"});
    if (mode == "perType") options.compression = archive::PackCompression::perType;
    else if (mode == "all") options.compression = archive::PackCompression::all;
    else if (mode == "none") options.compression = archive::PackCompression::none;
    else return std::unexpected(Error{"ArchiveOptionsInvalid", "compression must be perType, all or none"});
    return options;
}

}

ArchiveTarget::ArchiveTarget(archive::ArchiveService& service, platform::Services& platform)
    : service_(service), platform_(platform) {}

Result<nlohmann::json> ArchiveTarget::invoke(std::string_view method,
                                              const nlohmann::json& args) {
    if (method == "BrowseForFile") {
        return pathResult(platform_.pickFile({support::stringArgument(args, 0), support::stringArgument(args, 1), {}}));
    }
    if (method == "BrowseForFolder") {
        return pathResult(platform_.pickFolder({support::stringArgument(args, 0), {}, {}}));
    }
    if (method == "BrowseForSave") {
        return pathResult(platform_.pickSavePath({support::stringArgument(args, 0), support::stringArgument(args, 1), {}}));
    }
    if (method == "List") {
        return jsonStringOrError(service_.list(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            intArgument(args, 2, 2000), support::stringArgument(args, 3)));
    }
    if (method == "ExtractFile") {
        return textOrError(service_.extractFile(
            support::stringArgument(args, 0), support::stringArgument(args, 1), support::stringArgument(args, 2),
            boolArgument(args, 3), boolArgument(args, 4)));
    }
    if (method == "ExtractSelected" || method == "ExtractSelectedForMcp") {
        const bool isMcp = method == "ExtractSelectedForMcp";
        try {
            const auto raw = nlohmann::json::parse(support::stringArgument(args, 1));
            if (!raw.is_array()) return nlohmann::json("Error: selected archive paths must be a JSON array");
            std::vector<std::string> paths;
            for (const auto& value : raw) {
                if (!value.is_string()) return nlohmann::json("Error: selected archive paths must be strings");
                paths.push_back(value.get<std::string>());
            }
            return textOrError(service_.extractSelected(
                support::stringArgument(args, 0), paths, support::stringArgument(args, 2),
                boolArgument(args, 3), isMcp, !isMcp && boolArgument(args, 4)));
        } catch (const std::exception& ex) {
            return nlohmann::json("Error: " + std::string(ex.what()));
        }
    }
    if (method == "ExtractAll" || method == "ExtractAllForMcp") {
        return textOrError(service_.extractAll(
            support::stringArgument(args, 0), support::stringArgument(args, 1), support::stringArgument(args, 2),
            intArgument(args, 3, 5000), support::stringArgument(args, 4), boolArgument(args, 5),
            method == "ExtractAllForMcp",
            method != "ExtractAllForMcp" && boolArgument(args, 6)));
    }
    if (method == "Compare") {
        return jsonStringOrError(service_.compare(support::stringArgument(args, 0), support::stringArgument(args, 1)));
    }
    if (method == "Preview") {
        return jsonStringOrError(service_.previewEntry(support::stringArgument(args, 0), support::stringArgument(args, 1)));
    }
    if (method == "RewriteVersion") {
        auto rewritten = service_.rewriteVersion(
            support::stringArgument(args, 0), support::stringArgument(args, 1),
            static_cast<std::uint32_t>(std::max(0, intArgument(args, 2, 0))), boolArgument(args, 3));
        if (!rewritten && rewritten.error().type == "ArchiveOutputExists") {
            return nlohmann::json(nlohmann::json{{"error", rewritten.error().message}, {"exists", true}}.dump());
        }
        return jsonStringOrError(std::move(rewritten));
    }
    if (method == "ScanTextures") {
        return jsonStringOrError(service_.scanTextures(
            lineRoots(support::stringArgument(args, 0)), utf8Path(support::stringArgument(args, 1)),
            utf8Path(support::stringArgument(args, 2)), intArgument(args, 3, 2000), intArgument(args, 4, 4096)));
    }
    if (method == "Pack") {
        try {
            const auto raw = nlohmann::json::parse(support::stringArgument(args, 0));
            if (!raw.is_array()) return nlohmann::json("Error: source paths must be a JSON array");
            std::vector<std::filesystem::path> paths;
            for (const auto& value : raw) {
                if (!value.is_string()) return nlohmann::json("Error: source paths must be strings");
                paths.emplace_back(value.get<std::string>());
            }
            std::optional<archive::PackOptions> options;
            if (const auto text = support::stringArgument(args, 7); !text.empty()) {
                auto parsed = packOptionsFrom(nlohmann::json::parse(text));
                if (!parsed) return nlohmann::json("Error: " + parsed.error().message);
                options = *parsed;
            }
            auto packed = service_.pack(
                paths, support::stringArgument(args, 1), support::stringArgument(args, 2),
                support::stringArgument(args, 3), boolArgument(args, 4), boolArgument(args, 5),
                boolArgument(args, 6), options);
            if (!packed && packed.error().type == "ArchiveOutputExists") {
                return nlohmann::json("EXISTS: " + packed.error().message);
            }
            return textOrError(std::move(packed));
        } catch (const std::exception& ex) {
            return nlohmann::json("Error: " + std::string(ex.what()));
        }
    }
    if (method == "Info") {
        return jsonStringOrError(service_.archiveInfo(support::stringArgument(args, 0)));
    }
    if (method == "FindIdentical") {
        return jsonStringOrError(service_.findIdentical(support::stringArgument(args, 0)));
    }
    if (method == "Edit") {
        try {
            const auto raw = nlohmann::json::parse(support::stringArgument(args, 1));
            if (!raw.is_array()) return nlohmann::json("Error: edits must be a JSON array");
            std::vector<archive::ArchiveEdit> edits;
            for (const auto& value : raw) {
                if (!value.is_object()) return nlohmann::json("Error: each edit must be an object");
                edits.push_back(archive::ArchiveEdit{
                    .relativePath = value.value("relativePath", std::string{}),
                    .sourcePath = std::filesystem::path(value.value("sourcePath", std::string{})),
                    .remove = value.value("remove", false)});
            }
            archive::PackOptions options{.shareData = true};
            if (const auto text = support::stringArgument(args, 3); !text.empty()) {
                auto parsed = packOptionsFrom(nlohmann::json::parse(text));
                if (!parsed) return nlohmann::json("Error: " + parsed.error().message);
                options = *parsed;
            }
            auto edited = service_.edit(
                support::stringArgument(args, 0), edits, support::stringArgument(args, 2), options,
                boolArgument(args, 4), boolArgument(args, 5));
            if (!edited && edited.error().type == "ArchiveOutputExists") {
                return nlohmann::json("EXISTS: " + edited.error().message);
            }
            return textOrError(std::move(edited));
        } catch (const std::exception& ex) {
            return nlohmann::json("Error: " + std::string(ex.what()));
        }
    }
    if (method == "ExportMod") {
        try {
            const auto raw = nlohmann::json::parse(support::stringArgument(args, 0));
            if (!raw.is_object()) {
                return nlohmann::json(nlohmann::json{{"error", "Error: ExportMod expects a JSON object"}}.dump());
            }
            archive::ModExportRequest req;
            req.modName = raw.value("modName", std::string{});
            req.outputDir = std::filesystem::path(raw.value("outputDir", std::string{}));
            req.format = raw.value("format", std::string{"ba2"});
            req.compress = raw.value("compress", true);
            req.overwrite = raw.value("overwrite", false);
            req.shareData = raw.value("shareData", true);
            if (const auto split = raw.value("splitMb", std::int64_t{0}); split < 0 || split > (std::int64_t{1} << 20)) {
                return nlohmann::json(nlohmann::json{{"error", "Error: splitMb must be between 0 and 1048576"}}.dump());
            } else {
                req.splitMb = static_cast<std::uint64_t>(split);
            }
            if (raw.contains("compressionMode")) {
                auto parsed = packOptionsFrom(nlohmann::json{{"compression", raw["compressionMode"]}});
                if (!parsed) return nlohmann::json(nlohmann::json{{"error", "Error: " + parsed.error().message}}.dump());
                req.compressionMode = parsed->compression;
            }
            req.forceGameDataOverride = raw.value("forceGameDataOverride", false);
            if (raw.contains("plugins") && raw["plugins"].is_array()) {
                for (const auto& p : raw["plugins"]) {
                    if (!p.is_object()) continue;
                    req.plugins.push_back(archive::ModExportPlugin{
                        .name = p.value("name", std::string{}),
                        .sourcePath = std::filesystem::path(p.value("sourcePath", std::string{}))
                    });
                }
            }
            if (raw.contains("assets") && raw["assets"].is_array()) {
                for (const auto& a : raw["assets"]) {
                    if (!a.is_object()) continue;
                    req.assets.push_back(archive::ModExportAsset{
                        .sourcePath = std::filesystem::path(a.value("sourcePath", std::string{})),
                        .relativePath = a.value("relativePath", std::string{})
                    });
                }
            }
            return jsonStringOrError(service_.exportMod(req));
        } catch (const std::exception& ex) {
            return nlohmann::json(nlohmann::json{{"error", "Error: " + std::string(ex.what())}}.dump());
        }
    }
    if (method == "ListFolderFiles") {
        return jsonStringOrError(service_.listFolderFiles(
            support::stringArgument(args, 0), support::stringArgument(args, 1)));
    }
    if (method == "OpenFolder") {
        auto opened = platform_.openFolder(support::stringArgument(args, 0));
        return nlohmann::json(opened ? std::string{} : "Error: " + opened.error().message);
    }
    return std::unexpected(Error{"UnknownMethod", "Unknown archive RPC method: " + std::string(method)});
}

}
