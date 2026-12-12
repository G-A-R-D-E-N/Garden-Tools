#pragma once

#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4ide::plugin::vwd_mesh {

std::vector<std::string> candidatePaths(std::string_view signature, std::string_view modelPath,
                                        std::span<const std::string> lodMeshes);

bool baseHasVwdMesh(std::string_view signature, std::string_view modelPath,
                    std::span<const std::string> lodMeshes,
                    const std::function<bool(std::string_view)>& exists);

}
