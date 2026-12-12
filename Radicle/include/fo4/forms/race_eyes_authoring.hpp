#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace fo4::forms {

class RaceEyesAuthoringError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct RaceCreate {
  std::optional<std::string> editor_id;
  std::optional<std::string> full_name;
  std::string description;
  float male_height{0.0F};
  float female_height{0.0F};
  std::uint32_t flags{0};
  std::uint32_t flags2{0};
  std::uint32_t size{0};
  float acceleration_rate{0.0F};
  float deceleration_rate{0.0F};
  float injured_health_percent{0.0F};
};

struct EyesCreate {
  std::optional<std::string> editor_id;
  std::string full_name;
  std::string icon;
  std::uint8_t data_flags{0};
  std::uint32_t record_flags{0};
};

FormKey create_race(Plugin& plugin, const RaceCreate& race);

FormKey create_eyes(Plugin& plugin, const EyesCreate& eyes);

}
