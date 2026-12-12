#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <fo4/archive/assets.hpp>

namespace fo4ide::app::support {

struct ExtendedResolver {
    std::shared_ptr<const fo4::archive::AssetResolver> resolver;
    std::size_t skippedArchives{0};
};

bool isRoot(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& directory);

ExtendedResolver extendResolverWithPlugin(std::shared_ptr<const fo4::archive::AssetResolver> base,
                                          const std::filesystem::path& pluginDirectory,
                                          const std::string& pluginName,
                                          bool pluginFirst);

}
