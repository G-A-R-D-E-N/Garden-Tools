#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace fo4::forms {

class VolumetricLightingError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline constexpr std::size_t k_gdry_data_size = 60;

struct GodRaysRecord {
  std::string editor_id;
  std::array<float, 3> back_color{};
  std::array<float, 3> forward_color{};
  float intensity{0.0F};
  float air_color_scale{0.0F};
  float back_color_scale{0.0F};
  float forward_color_scale{0.0F};
  float back_phase{0.0F};
  std::array<float, 3> air_color{};
  float forward_phase{0.0F};

  friend bool operator==(const GodRaysRecord&, const GodRaysRecord&) = default;
};

struct VolumetricLightingRecord {
  std::string editor_id;
  std::optional<float> intensity;                  // CNAM
  std::optional<float> custom_color_contribution;  // DNAM
  std::optional<float> color_red;                  // ENAM
  std::optional<float> color_green;                // FNAM
  std::optional<float> color_blue;                 // GNAM
  std::optional<float> density_contribution;       // HNAM
  std::optional<float> density_size;               // INAM
  std::optional<float> density_wind_speed;         // JNAM
  std::optional<float> density_falling_speed;      // KNAM
  std::optional<float> phase_contribution;         // LNAM
  std::optional<float> phase_scattering;           // MNAM
  std::optional<float> falloff_range_factor;       // NNAM
  std::optional<float> noise_contribution;         // ONAM

  friend bool operator==(const VolumetricLightingRecord&, const VolumetricLightingRecord&) = default;
};

GodRaysRecord decode_god_rays(const Plugin& plugin, const FormKey& key);
VolumetricLightingRecord decode_volumetric_lighting(const Plugin& plugin, const FormKey& key);

}  // namespace fo4::forms
