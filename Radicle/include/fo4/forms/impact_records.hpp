#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {

class ImpactRecordError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline constexpr std::size_t k_ipct_data_size = 24;
inline constexpr std::size_t k_ipct_dodt_size = 36;
inline constexpr std::size_t k_ipds_pnam_size = 8;

struct ImpactDecal {
  float min_width{0.0F};
  float max_width{0.0F};
  float min_height{0.0F};
  float max_height{0.0F};
  float depth{0.0F};
  float shininess{0.0F};
  float parallax_scale{0.0F};
  std::uint8_t parallax_passes{0};
  std::uint8_t flags{0};
  std::uint8_t color_red{0};
  std::uint8_t color_green{0};
  std::uint8_t color_blue{0};

  friend bool operator==(const ImpactDecal&, const ImpactDecal&) = default;
};

struct Impact {
  std::string editor_id;
  std::optional<std::string> model;                 // MODL
  std::optional<std::vector<std::byte>> model_texture_data;  // MODT, raw
  std::optional<float> model_color_remapping;       // MODC
  std::optional<FormKey> material_swap;             // MODS, MSWP

  float effect_duration{0.0F};
  std::uint32_t effect_orientation{0};
  float angle_threshold{0.0F};
  float placement_radius{0.0F};
  std::uint32_t sound_level{0};       
  std::uint8_t flags{0};              
  std::uint8_t impact_result{0};      

  std::optional<ImpactDecal> decal;     // DODT
  std::optional<FormKey> texture_set;            // DNAM, TXST
  std::optional<FormKey> secondary_texture_set;  // ENAM, TXST
  std::optional<FormKey> sound1;                 // SNAM, SNDR
  std::optional<FormKey> sound2;                 // NAM1, SNDR
  std::optional<FormKey> hazard;                 // NAM2, HAZD
  std::optional<FormKey> footstep_explosion;     // NAM3, EXPL
  std::optional<float> footstep_particle_max_distance;  // FNAM

  friend bool operator==(const Impact&, const Impact&) = default;
};

struct ImpactDataSet {
  std::string editor_id;
  std::vector<std::pair<FormKey, FormKey>> impacts;

  friend bool operator==(const ImpactDataSet&, const ImpactDataSet&) = default;
};

Impact decode_impact(const Plugin& plugin, const FormKey& key);
ImpactDataSet decode_impact_data_set(const Plugin& plugin, const FormKey& key);

}  // namespace fo4::forms
