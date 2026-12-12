#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include <fo4/nif/havok/havok_names.hpp>
#include <fo4ide/assets/NifService.hpp>
#include <fo4ide/core/Result.hpp>

namespace fo4ide::assets {

struct NifCollisionSet {
    std::filesystem::path nifPath;
    std::string node;
    std::filesystem::path outputPath;
    bool fromDonor{false};
    std::filesystem::path donorPath;
    std::optional<std::size_t> donorBody;
    NifCollisionShape shape{NifCollisionShape::box};
    double massKg{0.0};
    std::optional<std::uint32_t> layer;
    bool overwrite{false};
    std::string expectedSource;
    std::string expectedDonorSource;
};

Result<std::uint32_t> resolveCollisionLayer(std::string_view text,
                                            std::span<const fo4::nif::HavokLayerRow> layers = {});

class NifCollisionService {
public:
    NifCollisionService() = default;

    Result<std::string> info(const std::filesystem::path& nifPath,
                             std::span<const fo4::nif::HavokLayerRow> layers) const;
    Result<std::string> geometry(const std::filesystem::path& nifPath) const;
    Result<std::string> set(const NifCollisionSet& request) const;
    Result<std::string> remove(const std::filesystem::path& nifPath, const std::string& node,
                               const std::filesystem::path& outputPath, bool overwrite,
                               std::string_view expectedSource = {}) const;
};

}
