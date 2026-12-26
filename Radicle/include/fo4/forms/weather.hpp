#pragma once

#include "fo4/environment/weather_params.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::forms {

using env::k_weather_cloud_layer_slots;
using env::k_weather_eight_times_form_version;
using env::k_weather_god_ray_slots;
using env::k_weather_imagespace_slots;
using env::k_weather_time_slots;
using env::weather_color_groups;
using env::weather_dalc_count;
using env::weather_data_size;
using env::weather_fnam_size;
using env::weather_imsp_size;
using env::weather_nam0_size;
using env::weather_time_slots;
using env::weather_unam_size;

inline constexpr const char k_weather_api_status[] = "STABLE READ / SCHEMA FIELD EDITS / OPAQUE UNKNOWN FIELDS";

class WeatherError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct WeatherSound {
  std::optional<FormKey> sound;
  std::uint32_t type{0};
};

struct WeatherUnamSlot {
  std::optional<FormKey> spell;
  float threshold{0.0f};
};

struct WeatherAmbientColors {
  std::array<std::uint32_t, 6> directional{};
  std::optional<std::uint32_t> specular;
  std::optional<float> fresnel;
};

struct Weather {
  FormKey key{};
  RecordFlags record_flags{};
  std::uint16_t form_version{0};
  std::optional<std::string> editor_id;

  std::array<std::optional<std::string>, k_weather_cloud_layer_slots> cloud_textures{};
  std::array<std::uint8_t, k_weather_cloud_layer_slots> cloud_speed_y{};
  std::array<std::uint8_t, k_weather_cloud_layer_slots> cloud_speed_x{};
  std::uint32_t cloud_color_layer_count{0};
  std::vector<std::uint32_t> cloud_colors;
  std::vector<float> cloud_alphas;
  std::uint32_t nam1_bits{0};

  std::vector<std::byte> lnam;
  std::optional<FormKey> mnam;
  std::optional<FormKey> nnam;
  std::optional<FormKey> gnam;

  std::vector<std::byte> nam0;
  std::vector<std::byte> nam4;
  std::vector<std::byte> fnam;
  std::vector<std::byte> data;

  std::vector<WeatherSound> snam;
  std::vector<std::optional<FormKey>> tnam;
  std::array<std::optional<FormKey>, k_weather_imagespace_slots> imsp{};
  std::uint8_t imsp_count{0};
  std::array<std::optional<FormKey>, k_weather_god_ray_slots> wgdr{};
  bool has_wgdr{false};
  std::vector<WeatherAmbientColors> dalc;
  std::optional<std::string> modl;
  std::vector<std::byte> modt;
  std::array<WeatherUnamSlot, 2> unam{};
  bool has_unam{false};
  std::optional<float> vnam;
  std::optional<float> wnam;
};

Weather decode_weather(const Plugin& plugin, const FormKey& key);

// source:docs/WTHR_SEMANTIC_PROOF.md; mutation is limited to the verified MNAM link slot.
bool set_weather_mnam(Plugin& plugin,
                      const FormKey& key,
                      const std::optional<FormKey>& mnam,
                      std::span<const Plugin* const> environment = {});

}
