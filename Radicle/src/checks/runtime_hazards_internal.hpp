#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>

namespace fo4::checks::hazards {

// Constraint: form version of the record layouts these rules were counted on.
constexpr std::uint16_t k_current_form_version = 131;

struct Rule {
  const char* code;
  const char* severity;
  // The game function the rule follows, or the vanilla count that upholds it.
  const char* basis;
};

struct Scan {
  const env::Environment& env;
  std::size_t plugin;
  nlohmann::json rows = nlohmann::json::array();
  nlohmann::json warnings = nlohmann::json::array();

  void add(const Rule& rule, const Record& record, std::string message);
  // The scanned plugin's own version of a key, or null when the plugin does not touch it.
  const env::RecordRef* own(const FormKey& key) const;
};

// Zero when the offset is out of range.
inline std::uint32_t u32_at(std::span<const std::byte> data, std::size_t offset) noexcept {
  std::uint32_t value = 0;
  if (offset <= data.size() && data.size() - offset >= sizeof value) {
    std::memcpy(&value, data.data() + offset, sizeof value);
  }
  return value;
}

void check_layout(Scan& scan, const Record& record);
void check_model_info(Scan& scan, const Record& record);
void check_navmesh(Scan& scan, const Record& record);
void check_face_parts(Scan& scan);
void check_quest_alias_events(Scan& scan);
void check_fire_descriptors(Scan& scan);
void check_shadow_light(Scan& scan, const Record& record);
void check_self_template(Scan& scan, const Record& record);
void check_combat_only_packages(Scan& scan, const Record& record);

}  // namespace fo4::checks::hazards
