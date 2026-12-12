#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <fo4/nif/shape/slider_studio.hpp>
#include <fo4/nif/skin/weight_transfer.hpp>

#include <fo4ide/core/Result.hpp>

namespace fo4ide::assets {

struct SliderFiles {
    std::filesystem::path osp;
    std::filesystem::path osd;
    std::filesystem::path tri;
    std::string set;
};

struct SliderOutput {
    std::filesystem::path out;
    bool dryRun{false};
    bool overwrite{false};
    bool geometry{false};
    std::string expectedSource;
};

struct ConformRequest {
    std::filesystem::path body;
    std::uint32_t bodyBlock{0};
    std::vector<std::uint32_t> blocks;
    fo4::nif::ConformOptions options;
    SliderFiles bodyFiles;
    std::vector<fo4::nif::SliderWeight> bodyWeights;
};

struct PresetChoice {
    std::filesystem::path path;
    std::string name;
    fo4::nif::PresetSize size{fo4::nif::PresetSize::big};
};

struct BatchRequest {
    std::vector<std::filesystem::path> osps;
    std::vector<std::string> sets;
    std::filesystem::path shapeData;
    std::filesystem::path dataDir;
    PresetChoice preset;
    bool dryRun{false};
    bool overwrite{false};
};

Result<std::string> listSliders(const std::filesystem::path& nifPath, const SliderFiles& files);
Result<std::string> applySliders(const std::filesystem::path& nifPath, const SliderFiles& files,
                                 const std::vector<fo4::nif::SliderWeight>& weights, const SliderOutput& output);
Result<std::string> conformOutfit(const std::filesystem::path& outfitPath, const ConformRequest& request,
                                  const SliderOutput& output);
Result<std::string> listPresets(const std::filesystem::path& presetPath);
Result<std::string> presetWeights(const std::filesystem::path& nifPath, const SliderFiles& files, const PresetChoice& preset);
struct PresetSave {
    std::string set;
    std::vector<fo4::nif::SliderWeight> weights;
    // Set: the preset carries both sizes, weights in preset.size and these in the other size.
    std::optional<std::vector<fo4::nif::SliderWeight>> otherWeights;
    // Unset: a replaced preset keeps the groups it had.
    std::optional<std::vector<std::string>> groups;
    bool overwrite{false};
};

// Invariant: the preset file keeps every other preset; a name already in it is replaced only with overwrite.
Result<std::string> savePreset(const PresetChoice& preset, const PresetSave& save);
// Invariant: a folder reads every .xml in it in name order and merges them; a file that fails is reported, not fatal.
Result<std::string> listCategories(const std::filesystem::path& path);
// Invariant: one failing set is reported and the others still build; nothing is written on a dry run.
Result<std::string> batchBuild(const BatchRequest& request);

}
