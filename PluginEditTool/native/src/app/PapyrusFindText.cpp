#include <fo4ide/app/ServiceTargets.hpp>

#include <algorithm>
#include <cstdint>
#include <exception>

#include <filesystem>
#include <vector>

#include <fo4/io/path_text.hpp>
#include <fo4/papyrus/source_search.hpp>

#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

constexpr int maxSourceHits = 2000;
constexpr std::size_t maxTextLength = 256;

std::uint64_t searchIdArgument(const nlohmann::json& args, std::size_t index) {
    const auto* value = argument(args, index);
    if (value == nullptr) return 0;
    if (value->is_number_unsigned()) return value->get<std::uint64_t>();
    if (value->is_number_integer()) return static_cast<std::uint64_t>(std::max<std::int64_t>(0, value->get<std::int64_t>()));
    if (value->is_number_float() && value->get<double>() >= 1.0) return static_cast<std::uint64_t>(value->get<double>());
    return 0;
}

std::vector<std::filesystem::path> searchRoots(const std::string& imports, std::vector<std::filesystem::path> base) {
    std::vector<std::filesystem::path> roots;
    std::size_t begin = 0;
    while (begin <= imports.size()) {
        const auto end = imports.find(';', begin);
        const auto root = std::filesystem::path(trim(imports.substr(begin, end == std::string::npos ? std::string::npos : end - begin)));
        std::error_code error;
        if (!root.empty() && std::filesystem::is_directory(root, error)) roots.push_back(root);
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    roots.insert(roots.end(), base.begin(), base.end());
    std::vector<std::filesystem::path> unique;
    for (auto& root : roots) {
        if (std::find(unique.begin(), unique.end(), root) == unique.end()) unique.push_back(std::move(root));
    }
    return unique;
}

}

Result<nlohmann::json> PapyrusTarget::cancelFindText(const nlohmann::json& args) {
    const auto searchId = searchIdArgument(args, 0);
    auto seen = findTextCancelledId_.load();
    while (seen < searchId && !findTextCancelledId_.compare_exchange_weak(seen, searchId)) {}
    return nlohmann::json("");
}

Result<nlohmann::json> PapyrusTarget::findText(const nlohmann::json& args) const {
    const auto text = stringArgument(args, 0);
    if (text.empty() || text.size() > maxTextLength) {
        return nlohmann::json(nlohmann::json{{"error", "text to find must be 1 to 256 characters"}}.dump());
    }
    const auto searchId = searchIdArgument(args, 1);
    const auto requested = intNumberArgument(args, 2, maxSourceHits);
    const auto limit = static_cast<std::size_t>(std::clamp(requested, 1, maxSourceHits));
    const auto cancelled = [&] { return searchId != 0 && findTextCancelledId_.load() >= searchId; };

    try {
        const auto roots = searchRoots(stringArgument(args, 3), locator_.papyrusBaseImports());
        const auto found = fo4::papyrus::search_papyrus_sources(roots, text, limit, cancelled);
        nlohmann::json hits = nlohmann::json::array();
        for (const auto& hit : found.hits) {
            hits.push_back({{"Path", fo4::io::utf8(hit.path)}, {"Script", hit.script}, {"Line", hit.line}, {"Text", hit.text}});
        }
        return nlohmann::json(nlohmann::json{{"Hits", std::move(hits)}, {"Truncated", found.truncated},
                                             {"Cancelled", found.cancelled}, {"Scanned", found.files_scanned}}.dump());
    } catch (const std::exception& ex) {
        return nlohmann::json(nlohmann::json{{"error", ex.what()}}.dump());
    }
}

}
