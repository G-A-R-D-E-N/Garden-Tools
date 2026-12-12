#include "AssetResolverSupport.hpp"

#include <algorithm>
#include <utility>
#include <vector>

#include <fo4/archive/asset_scan.hpp>

namespace fo4ide::app::support {

bool isRoot(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& directory) {
    return std::any_of(roots.begin(), roots.end(), [&](const std::filesystem::path& root) {
        std::error_code ec;
        return std::filesystem::equivalent(root, directory, ec);
    });
}

ExtendedResolver extendResolverWithPlugin(std::shared_ptr<const fo4::archive::AssetResolver> base,
                                          const std::filesystem::path& pluginDirectory,
                                          const std::string& pluginName,
                                          bool pluginFirst) {
    ExtendedResolver result{std::move(base), 0};
    if (pluginDirectory.empty() || isRoot(result.resolver->roots(), pluginDirectory)) return result;

    auto roots = result.resolver->roots();
    roots.insert(pluginFirst ? roots.begin() : roots.end(), pluginDirectory);
    std::vector<std::filesystem::path> archives;
    for (const auto& archive : result.resolver->archives()) archives.push_back(archive.path());
    const std::vector<std::string> own{pluginName};
    for (auto& archive : fo4::archive::archive_load_order(pluginDirectory, {}, own)) {
        archives.push_back(std::move(archive));
    }
    auto opened = fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);
    result.skippedArchives = opened.failures.size();
    result.resolver = std::make_shared<const fo4::archive::AssetResolver>(std::move(opened.resolver));
    return result;
}

}
