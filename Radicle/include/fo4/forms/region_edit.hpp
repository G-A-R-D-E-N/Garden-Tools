#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/environment/region.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::forms {

struct RegionEditEntry {
  std::optional<std::size_t> source;
  std::uint32_t type{0};
  std::uint8_t override_value{0};
  std::uint8_t priority{0};
  std::optional<FormKey> music;
  std::optional<std::string> map_name;
  std::optional<std::uint32_t> map_name_id;
  std::vector<fo4::env::RegionObject> objects;
  std::vector<FormKey> grasses;
  std::vector<fo4::env::RegionWeather> weathers;
  std::vector<fo4::env::RegionSound> sounds;
  std::optional<float> lod_multiplier;
  std::optional<float> occlusion_accuracy_dist;
};

struct RegionEdit {
  std::optional<fo4::env::ByteColor> map_color;
  std::optional<FormKey> worldspace;
  std::optional<std::vector<fo4::env::RegionArea>> areas;
  std::optional<std::vector<RegionEditEntry>> entries;
};

enum class RegionEditStatus {
  edited,
  region_missing,
  region_deleted,
  not_a_region,
  target_missing,
  target_type_not_allowed,
  target_not_master,
  invalid_value,
  malformed,
};

struct RegionEditResult {
  RegionEditStatus status{RegionEditStatus::region_missing};
  std::string copied_from;
};

// Constraint: each block (colour and worldspace, areas, entries) the edit names is rewritten and every other block stays byte-identical.
RegionEditResult edit_region(Plugin& patch,
                             const fo4::env::Environment& env,
                             const FormKey& region,
                             const RegionEdit& edit);

}  // namespace fo4::forms
