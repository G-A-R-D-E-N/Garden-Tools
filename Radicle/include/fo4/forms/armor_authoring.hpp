#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fo4::forms {

class ArmorAuthoringError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct ArmorCreate {
  std::optional<std::string> editor_id;
  std::optional<std::string> male_world_model;
  std::optional<std::string> male_icon;
  std::optional<std::string> male_message_icon;
  std::optional<std::string> female_world_model;
  std::optional<std::string> female_icon;
  std::optional<std::string> female_message_icon;
  std::int32_t value{0};
  float weight{0.0F};
  std::uint32_t health{0};
};

struct ArmorAddonCreate {
  std::optional<std::string> editor_id;
  std::optional<std::string> male_biped_model;
  std::optional<std::string> female_biped_model;
  std::optional<std::string> male_first_person_model;
  std::optional<std::string> female_first_person_model;
  std::uint8_t male_priority{0};
  std::uint8_t female_priority{0};
  std::uint8_t male_weight_slider{0};
  std::uint8_t female_weight_slider{0};
  std::uint8_t detection_sound_value{0};
  float weapon_adjust{0.0F};
};

enum class ArmorModelWrite { written, record_missing, refused };

FormKey create_armor(Plugin& plugin, const ArmorCreate& armor);

FormKey create_armor_addon(Plugin& plugin, const ArmorAddonCreate& addon);

std::optional<std::string_view> armor_model_row(std::string_view field);

ArmorModelWrite set_armor_model_path(Plugin& plugin,
                                     const FormKey& key,
                                     std::string_view field,
                                     std::string_view value);

}
