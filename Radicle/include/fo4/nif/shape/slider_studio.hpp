#pragma once

#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/outfit_studio.hpp"
#include "fo4/nif/skin/weight_transfer.hpp"
#include "fo4/nif/tri_file.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct NamedOsd {
  std::string name;
  const OsdFile* file{nullptr};
};

// Requires: osd and osd_name are set together; any pointer left null means that source is not offered.
struct SliderSources {
  const OspSet* osp{nullptr};
  const OsdFile* osd{nullptr};
  std::string osd_name;
  const TriFile* tri{nullptr};
  std::vector<NamedOsd> more_osd;
};

struct SliderWeight {
  std::string name;
  float weight{0.0f};
};

struct SliderInfo {
  std::string name;
  std::string source;
  std::vector<std::string> shapes;
  float small_value{0.0f};
  float big_value{0.0f};
  std::string kind{"morph"};
  bool invert{false};
  bool hidden{false};
  std::string refusal;
};

struct ShapeChange {
  std::uint32_t block{0};
  std::string name;
  std::size_t moved{0};
  float max_move{0.0f};
  std::array<float, 3> before_min{};
  std::array<float, 3> before_max{};
  std::array<float, 3> after_min{};
  std::array<float, 3> after_max{};
  std::size_t uv_moved{0};
  std::size_t zapped_vertices{0};
  std::size_t removed_triangles{0};
  std::size_t vertices_after{0};
};

struct SliderResult {
  std::vector<std::byte> bytes;
  std::vector<ShapeChange> shapes;
};

std::vector<SliderInfo> list_sliders(const NifFile& nif, const SliderSources& sources);

// Requires: each weight in 0 to 1 and a known slider that moves a shape; otherwise std::invalid_argument.
// Invariant: an invert slider applies 1 - weight; morph, then uv, then zap sliders run, so no zap shifts another slider's vertex numbers.
// Constraint: a zap above 0.5 removes faces using a zapped vertex; a plain BSTriShape drops unused vertices, other shapes keep counts with faces collapsed.
SliderResult apply_sliders(const NifFile& nif, const SliderSources& sources, std::span<const SliderWeight> weights);

// Invariant: empty blocks means every tri-shape of the outfit, and the input bytes are never changed.
SliderResult conform_outfit(std::span<const std::byte> reference_nif, std::uint32_t reference_block,
                            std::span<const std::byte> outfit_nif, std::span<const std::uint32_t> blocks,
                            const ConformOptions& options);

struct PresetValue {
  std::string name;
  std::optional<float> small_value;
  std::optional<float> big_value;
};

struct SliderPreset {
  std::string name;
  std::string set;
  std::vector<std::string> groups;
  std::vector<PresetValue> values;
};

enum class PresetSize : std::uint8_t { big, small };

// Requires: a BodySlide SliderPresets document; anything else throws parse_error.
std::vector<SliderPreset> parse_slider_presets(std::string_view xml);
std::string write_slider_presets(std::span<const SliderPreset> presets);
// Invariant: a preset with the same name is replaced in place, so saving twice never repeats it.
void put_slider_preset(std::vector<SliderPreset>& presets, SliderPreset preset);
SliderPreset preset_from_weights(std::string name, std::string set, std::span<const SliderWeight> weights,
                                 PresetSize size);
// Invariant: each slider keeps the size it was given in, so a preset saved with both sizes never loses one of them.
// Requires: weights in 0 to 1 and a name; otherwise std::invalid_argument.
SliderPreset preset_from_sizes(std::string name, std::string set, std::span<const SliderWeight> small,
                               std::span<const SliderWeight> big);

struct PresetWeights {
  std::vector<SliderWeight> weights;
  std::vector<std::string> unknown;
  std::vector<std::string> skipped;
};

// Invariant: each usable slider takes the preset percent of the chosen size, else the other size, else the .osp default.
// Requires: preset values in 0 to 100; otherwise std::invalid_argument.
PresetWeights preset_weights(const NifFile& nif, const SliderSources& sources, const SliderPreset* preset,
                             PresetSize size);

struct CategorySlider {
  std::string name;
  std::string display_name;
};

struct SliderCategory {
  std::string name;
  bool hidden{false};
  std::vector<CategorySlider> sliders;
};

// Requires: a BodySlide SliderCategories document; anything else throws parse_error.
std::vector<SliderCategory> parse_slider_categories(std::string_view xml);
// Invariant: a category already in into gains the sliders it lacks; its hidden flag and first non-empty display names win.
void merge_slider_categories(std::vector<SliderCategory>& into, std::vector<SliderCategory> more);

struct SetBuildPlan {
  std::string set;
  std::string source_nif;
  std::vector<std::string> osd_files;
  std::string output_nif;
};

// Invariant: source_nif and osd_files are relative to ShapeData and output_nif to Data, all with '/' separators.
// Requires: relative paths that stay inside their folder; otherwise std::invalid_argument.
SetBuildPlan plan_set_build(const OspSet& set);

}
