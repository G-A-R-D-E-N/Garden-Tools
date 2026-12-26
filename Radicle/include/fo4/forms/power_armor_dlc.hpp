#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>

namespace fo4::forms {

class PowerArmorDlcError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class PowerArmorSlot : std::uint8_t {
  none = 0,
  helmet = 1,
  torso = 2,
  left_arm = 3,
  right_arm = 4,
  left_leg = 5,
  right_leg = 6,
  frame = 7,
};

struct PowerArmorRaceInfo {
  FormKey race{};
  bool is_power_armor_race{false};
  bool has_fusion_core_slot{false};
  std::uint32_t race_flags{0};
  std::uint32_t keyword_count{0};
};

struct PowerArmorPieceInfo {
  FormKey armor{};
  bool is_power_armor{false};
  bool is_frame{false};
  PowerArmorSlot slot{PowerArmorSlot::none};
  std::uint32_t biped_flags{0};
  std::uint32_t health{0};
  std::uint32_t armor_rating{0};
  std::uint32_t value{0};
  float weight{0.0F};
  std::optional<FormKey> race;
  std::uint32_t keyword_count{0};
};

enum class DlcSettlementPack : std::uint8_t {
  none = 0,
  base_workshop = 1,
  automatron = 2,
  wasteland_workshop = 3,
  far_harbor = 4,
  contraptions = 5,
  vault_tec = 6,
  nuka_world = 7,
};

enum class DlcSettlementCategory : std::uint8_t {
  unknown = 0,
  robot_bench = 1,
  robot_mod = 2,
  cage = 3,
  arena = 4,
  conveyor = 5,
  logic_gate = 6,
  manufacturing_builder = 7,
  vault_structure = 8,
  vault_experiment = 9,
  raider_outpost = 10,
  nuka_arcade = 11,
  workshop_general = 12,
};

struct DlcSettlementClassification {
  FormKey record{};
  DlcSettlementPack pack{DlcSettlementPack::none};
  DlcSettlementCategory category{DlcSettlementCategory::unknown};
  std::optional<FormKey> workbench_keyword;
  std::optional<FormKey> created_object;
  std::uint16_t created_count{1};
  std::uint32_t component_count{0};
  std::uint32_t keyword_count{0};
  bool is_powered{false};
};

PowerArmorRaceInfo decode_power_armor_race(const env::Environment& environment, const env::RecordRef& race);
PowerArmorPieceInfo decode_power_armor_piece(const env::Environment& environment, const env::RecordRef& armor);
DlcSettlementClassification classify_dlc_settlement_record(const env::Environment& environment,
                                                           const env::RecordRef& record);

}  // namespace fo4::forms
