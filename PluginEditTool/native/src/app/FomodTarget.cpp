#include <fo4ide/app/FomodTarget.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string>
#include <system_error>
#include <vector>

#include <fo4ide/core/Base64.hpp>
#include <fo4ide/fomod/Fomod.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;
using fomod::lowerAscii;
using fomod::utf8Path;
using fomod::utf8Text;

constexpr std::size_t kMaxListEntries = 2000;
constexpr std::uintmax_t kMaxImageBytes = 4u * 1024u * 1024u;

Result<fs::path> modFolderArgument(const json& args) {
    const auto text = support::stringField(args, 0, "mod_folder");
    if (text.empty()) return std::unexpected(Error{"InvalidArgument", "mod_folder is required"});
    if (std::ranges::any_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x20u; })) {
        return std::unexpected(Error{"InvalidArgument", "mod_folder contains control characters"});
    }
    std::error_code ec;
    const auto folder = utf8Path(text);
    if (!folder.is_absolute() || !fs::is_directory(folder, ec)) {
        return std::unexpected(Error{"InvalidArgument", "mod_folder must be the full path of an existing folder"});
    }
    return folder;
}

json findingsJson(const std::vector<fomod::Finding>& findings) {
    json out = json::array();
    for (const auto& finding : findings) out.push_back(fomod::toJson(finding));
    return out;
}

json countsJson(const std::vector<fomod::Finding>& findings) {
    const auto errors = std::ranges::count_if(findings, [](const fomod::Finding& f) { return f.severity == "error"; });
    return json{{"errors", errors}, {"warnings", static_cast<std::ptrdiff_t>(findings.size()) - errors}};
}

Result<json> readFolder(const json& args) {
    auto folder = modFolderArgument(args);
    if (!folder) return std::unexpected(folder.error());
    auto outcome = fomod::readFomodFolder(*folder);
    if (!outcome) return std::unexpected(outcome.error());
    std::error_code ec;
    return json{{"folder", utf8Text(*folder)},
                {"infoPath", utf8Text(outcome->files.infoFile)},
                {"modulePath", utf8Text(outcome->files.moduleFile)},
                {"infoExists", fs::is_regular_file(outcome->files.infoFile, ec)},
                {"moduleExists", fs::is_regular_file(outcome->files.moduleFile, ec)},
                {"document", fomod::toJson(outcome->document)},
                {"errors", outcome->errors},
                {"notes", outcome->notes}};
}

Result<json> validate(const json& args) {
    auto folder = modFolderArgument(args);
    if (!folder) return std::unexpected(folder.error());
    fomod::FomodDocument document;
    std::vector<std::string> errors;
    const auto* supplied = support::fieldArgument(args, 1, "document");
    if (supplied != nullptr && !supplied->is_null() && !(supplied->is_string() && supplied->get<std::string>().empty())) {
        auto parsed = fomod::documentFromJson(*supplied);
        if (!parsed) return std::unexpected(parsed.error());
        document = std::move(*parsed);
    } else {
        auto outcome = fomod::readFomodFolder(*folder);
        if (!outcome) return std::unexpected(outcome.error());
        document = std::move(outcome->document);
        errors = std::move(outcome->errors);
    }
    const auto findings = fomod::validateFomod(document, *folder);
    return json{{"findings", findingsJson(findings)}, {"counts", countsJson(findings)}, {"errors", errors}};
}

Result<json> writeFolder(const json& args) {
    auto folder = modFolderArgument(args);
    if (!folder) return std::unexpected(folder.error());
    const auto* supplied = support::fieldArgument(args, 1, "document");
    if (supplied == nullptr || supplied->is_null()) return std::unexpected(Error{"InvalidArgument", "document is required"});
    auto document = fomod::documentFromJson(*supplied);
    if (!document) return std::unexpected(document.error());
    const bool dryRun = support::boolField(args, 2, "dry_run", true);
    auto outcome = fomod::writeFomodFolder(*folder, *document, dryRun);
    if (!outcome) return std::unexpected(outcome.error());
    const auto findings = fomod::validateFomod(*document, *folder);
    json written = json::array();
    for (const auto& path : outcome->written) written.push_back(utf8Text(path));
    json backups = json::array();
    for (const auto& path : outcome->backups) backups.push_back(utf8Text(path));
    json out{{"dryRun", dryRun},
             {"written", std::move(written)},
             {"backups", std::move(backups)},
             {"findings", findingsJson(findings)},
             {"counts", countsJson(findings)}};
    if (dryRun) {
        out["infoXml"] = outcome->infoXml;
        out["moduleXml"] = outcome->moduleXml;
    }
    return out;
}

Result<json> listDirectory(const json& args) {
    auto folder = modFolderArgument(args);
    if (!folder) return std::unexpected(folder.error());
    const auto relative = support::stringField(args, 1, "relative");
    if (const auto problem = fomod::unsafeRelativePath(relative)) {
        return std::unexpected(Error{"InvalidArgument", "relative path " + *problem});
    }
    const auto directory = fomod::resolveInFolder(*folder, relative);
    std::error_code ec;
    if (!directory || !fs::is_directory(*directory, ec)) {
        return std::unexpected(Error{"NotFound", "No such folder in the mod: " + relative});
    }
    struct Row {
        std::string name;
        bool directory;
        std::uintmax_t size;
    };
    std::vector<Row> rows;
    bool truncated = false;
    for (fs::directory_iterator it(*directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (rows.size() >= kMaxListEntries) {
            truncated = true;
            break;
        }
        std::error_code local;
        const bool isDirectory = it->is_directory(local);
        const auto size = isDirectory ? std::uintmax_t{0} : it->file_size(local);
        rows.push_back(Row{utf8Text(it->path().filename()), isDirectory, local ? std::uintmax_t{0} : size});
    }
    std::ranges::sort(rows, [](const Row& a, const Row& b) {
        if (a.directory != b.directory) return a.directory;
        return lowerAscii(a.name) < lowerAscii(b.name);
    });
    json entries = json::array();
    for (const auto& row : rows) entries.push_back({{"name", row.name}, {"isDirectory", row.directory}, {"size", row.size}});
    return json{{"relative", relative}, {"entries", std::move(entries)}, {"truncated", truncated}};
}

Result<json> readImage(const json& args) {
    auto folder = modFolderArgument(args);
    if (!folder) return std::unexpected(folder.error());
    const auto relative = support::stringField(args, 1, "relative");
    if (const auto problem = fomod::unsafeRelativePath(relative)) {
        return std::unexpected(Error{"InvalidArgument", "relative path " + *problem});
    }
    const auto dot = relative.find_last_of('.');
    const auto extension = dot == std::string::npos ? std::string{} : lowerAscii(relative.substr(dot));
    std::string mime;
    if (extension == ".png") mime = "image/png";
    else if (extension == ".jpg" || extension == ".jpeg") mime = "image/jpeg";
    else if (extension == ".gif") mime = "image/gif";
    else if (extension == ".bmp") mime = "image/bmp";
    else return std::unexpected(Error{"InvalidArgument", "Only png, jpg, gif and bmp images can be previewed"});
    const auto path = fomod::resolveInFolder(*folder, relative);
    std::error_code ec;
    if (!path || !fs::is_regular_file(*path, ec)) return std::unexpected(Error{"NotFound", "No such image in the mod: " + relative});
    const auto size = fs::file_size(*path, ec);
    if (ec || size > kMaxImageBytes) return std::unexpected(Error{"TooLarge", "The image is larger than 4 MiB"});
    std::ifstream stream(*path, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const auto encoded = core::encodeBase64(std::as_bytes(std::span<const char>(bytes.data(), bytes.size())));
    return json{{"mime", mime}, {"dataUri", "data:" + mime + ";base64," + encoded}};
}

}

FomodTarget::FomodTarget(platform::Services& platform) : platform_(platform) {}

Result<nlohmann::json> FomodTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "BrowseForFolder") {
        return support::pathResult(platform_.pickFolder({support::stringArgument(args, 0), {}, {}}));
    }
    if (method == "Read") return readFolder(args);
    if (method == "Validate") return validate(args);
    if (method == "Write") return writeFolder(args);
    if (method == "ListDirectory") return listDirectory(args);
    if (method == "ReadImage") return readImage(args);
    return std::unexpected(Error{"UnknownMethod", "Unknown fomod RPC method: " + std::string(method)});
}

}
