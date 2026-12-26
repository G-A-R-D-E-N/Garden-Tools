#include "fo4/forms/power_armor_dlc.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
namespace {

const Signature k_sig_race = Signature::from_string("RACE");
const Signature k_sig_armo = Signature::from_string("ARMO");
const Signature k_sig_cobj = Signature::from_string("COBJ");
const Signature k_sig_acti = Signature::from_string("ACTI");
const Signature k_sig_data = Signature::from_string("DATA");
const Signature k_sig_fnam = Signature::from_string("FNAM");
const Signature k_sig_bod2 = Signature::from_string("BOD2");
const Signature k_sig_rnam = Signature::from_string("RNAM");
const Signature k_sig_kwda = Signature::from_string("KWDA");
const Signature k_sig_bnam = Signature::from_string("BNAM");
const Signature k_sig_cnam = Signature::from_string("CNAM");
const Signature k_sig_nam1 = Signature::from_string("NAM1");
const Signature k_sig_fvpa = Signature::from_string("FVPA");

constexpr std::uint32_t k_biped_head = 1u << 0;
constexpr std::uint32_t k_biped_torso = 1u << 11;
constexpr std::uint32_t k_biped_left_arm = 1u << 12;
constexpr std::uint32_t k_biped_right_arm = 1u << 13;
constexpr std::uint32_t k_biped_left_leg = 1u << 14;
constexpr std::uint32_t k_biped_right_leg = 1u << 15;

template <typename T>
T read_le(std::span<const std::byte> data, std::size_t offset) {
  T value{};
  std::memcpy(&value, data.data() + offset, sizeof(T));
  return value;
}

std::string to_lower_ascii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (const char ch : input) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return out;
}

bool contains_ci(std::string_view haystack_lower, std::string_view needle_lower) {
  return haystack_lower.find(needle_lower) != std::string_view::npos;
}

std::vector<std::string> resolve_keyword_list_lower(const env::Environment& env,
                                                    const env::RecordRef& ref,
                                                    Signature list_tag,
                                                    std::uint32_t& raw_count) {
  std::vector<std::string> out;
  raw_count = 0;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != list_tag) continue;
    const std::size_t count = sub.data.size() / 4;
    raw_count += static_cast<std::uint32_t>(count);
    for (std::size_t i = 0; i < count; ++i) {
      const auto key = env.resolve_link(ref, RawFormId{read_le<std::uint32_t>(sub.data, i * 4)});
      if (key.owner().empty()) continue;
      const auto* kw = env.winner(key);
      if (kw == nullptr || kw->record == nullptr || kw->record->header.flags.is_deleted()) continue;
      if (const auto edid = editor_id_of(*kw->record); edid && !edid->empty()) {
        out.push_back(to_lower_ascii(*edid));
      }
    }
  }
  return out;
}

PowerArmorSlot infer_pa_slot_from_tokens(std::string_view token) {
  if (contains_ci(token, "frame") || contains_ci(token, "chassis")) return PowerArmorSlot::frame;
  if (contains_ci(token, "helmet") || contains_ci(token, "head")) return PowerArmorSlot::helmet;
  if (contains_ci(token, "torso") || contains_ci(token, "chest")) return PowerArmorSlot::torso;
  if (contains_ci(token, "armleft") || contains_ci(token, "leftarm") || contains_ci(token, "larm")) {
    return PowerArmorSlot::left_arm;
  }
  if (contains_ci(token, "armright") || contains_ci(token, "rightarm") || contains_ci(token, "rarm")) {
    return PowerArmorSlot::right_arm;
  }
  if (contains_ci(token, "legleft") || contains_ci(token, "leftleg") || contains_ci(token, "lleg")) {
    return PowerArmorSlot::left_leg;
  }
  if (contains_ci(token, "legright") || contains_ci(token, "rightleg") || contains_ci(token, "rleg")) {
    return PowerArmorSlot::right_leg;
  }
  return PowerArmorSlot::none;
}

PowerArmorSlot infer_pa_slot_from_biped(std::uint32_t biped_flags) {
  if ((biped_flags & k_biped_head) != 0u) return PowerArmorSlot::helmet;
  if ((biped_flags & k_biped_torso) != 0u) return PowerArmorSlot::torso;
  if ((biped_flags & k_biped_left_arm) != 0u) return PowerArmorSlot::left_arm;
  if ((biped_flags & k_biped_right_arm) != 0u) return PowerArmorSlot::right_arm;
  if ((biped_flags & k_biped_left_leg) != 0u) return PowerArmorSlot::left_leg;
  if ((biped_flags & k_biped_right_leg) != 0u) return PowerArmorSlot::right_leg;
  return PowerArmorSlot::none;
}

DlcSettlementPack pack_from_plugin_name(std::string_view plugin_lower) {
  if (contains_ci(plugin_lower, "dlcrobot")) return DlcSettlementPack::automatron;
  if (contains_ci(plugin_lower, "dlcworkshop01")) return DlcSettlementPack::wasteland_workshop;
  if (contains_ci(plugin_lower, "dlccoast")) return DlcSettlementPack::far_harbor;
  if (contains_ci(plugin_lower, "dlcworkshop02")) return DlcSettlementPack::contraptions;
  if (contains_ci(plugin_lower, "dlcworkshop03")) return DlcSettlementPack::vault_tec;
  if (contains_ci(plugin_lower, "dlcnukaworld")) return DlcSettlementPack::nuka_world;
  return DlcSettlementPack::none;
}

void classify_token(std::string_view token, DlcSettlementPack& pack, DlcSettlementCategory& category, bool& powered) {
  if (contains_ci(token, "workshoppower") || contains_ci(token, "powerradiation") ||
      contains_ci(token, "logicgate") || contains_ci(token, "conveyor") ||
      contains_ci(token, "manufacturing") || contains_ci(token, "workshopbuilder")) {
    powered = true;
  }

  if (contains_ci(token, "dlc01") || contains_ci(token, "automatron") || contains_ci(token, "robotbench") ||
      contains_ci(token, "workbenchrobot") || contains_ci(token, "robotmod")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::automatron;
    }
    if (contains_ci(token, "bench") || contains_ci(token, "workbench")) {
      category = DlcSettlementCategory::robot_bench;
    } else if (category == DlcSettlementCategory::unknown || category == DlcSettlementCategory::workshop_general) {
      category = DlcSettlementCategory::robot_mod;
    }
  } else if (contains_ci(token, "dlc02") || contains_ci(token, "workshopcage") || contains_ci(token, "cage") ||
             contains_ci(token, "arena")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::wasteland_workshop;
    }
    if (contains_ci(token, "arena")) {
      category = DlcSettlementCategory::arena;
    } else {
      category = DlcSettlementCategory::cage;
    }
  } else if (contains_ci(token, "dlc05") || contains_ci(token, "conveyor") || contains_ci(token, "logicgate") ||
             contains_ci(token, "contraption") || contains_ci(token, "workshopbuilder") ||
             contains_ci(token, "manufacturing")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::contraptions;
    }
    if (contains_ci(token, "logicgate")) {
      category = DlcSettlementCategory::logic_gate;
    } else if (contains_ci(token, "conveyor")) {
      category = DlcSettlementCategory::conveyor;
    } else if (category == DlcSettlementCategory::unknown || category == DlcSettlementCategory::workshop_general) {
      category = DlcSettlementCategory::manufacturing_builder;
    }
  } else if (contains_ci(token, "dlc06") || contains_ci(token, "vaulttec") || contains_ci(token, "workshopvault") ||
             contains_ci(token, "overseer")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::vault_tec;
    }
    if (contains_ci(token, "experiment") || contains_ci(token, "overseer") || contains_ci(token, "soda") ||
        contains_ci(token, "slotmachine") || contains_ci(token, "powercycle")) {
      category = DlcSettlementCategory::vault_experiment;
    } else if (category == DlcSettlementCategory::unknown || category == DlcSettlementCategory::workshop_general) {
      category = DlcSettlementCategory::vault_structure;
    }
  } else if (contains_ci(token, "dlc04") || contains_ci(token, "nukaworld") || contains_ci(token, "raideroutpost") ||
             contains_ci(token, "workshopraider") || contains_ci(token, "nukaarcade")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::nuka_world;
    }
    if (contains_ci(token, "arcade")) {
      category = DlcSettlementCategory::nuka_arcade;
    } else if (category == DlcSettlementCategory::unknown || category == DlcSettlementCategory::workshop_general) {
      category = DlcSettlementCategory::raider_outpost;
    }
  } else if (contains_ci(token, "dlc03") || contains_ci(token, "farharbor")) {
    if (pack == DlcSettlementPack::none || pack == DlcSettlementPack::base_workshop) {
      pack = DlcSettlementPack::far_harbor;
    }
    if (category == DlcSettlementCategory::unknown) {
      category = DlcSettlementCategory::workshop_general;
    }
  } else if (contains_ci(token, "workshop")) {
    if (pack == DlcSettlementPack::none) pack = DlcSettlementPack::base_workshop;
    if (category == DlcSettlementCategory::unknown) category = DlcSettlementCategory::workshop_general;
  }
}

}  // namespace

PowerArmorRaceInfo decode_power_armor_race(const env::Environment& environment, const env::RecordRef& race) {
  if (race.record == nullptr || race.record->header.signature != k_sig_race) {
    throw PowerArmorDlcError("expected RACE record");
  }
  PowerArmorRaceInfo out{};
  out.race = race.record->form_key;

  if (const auto* data = find_subrecord(*race.record, k_sig_data)) {
    const std::size_t flags_at = race.record->header.form_version >= 109 ? 32 : 16;
    if (data->data.size() >= flags_at + 4) {
      out.race_flags = read_le<std::uint32_t>(data->data, flags_at);
    } else if (data->data.size() >= 4) {
      out.race_flags = read_le<std::uint32_t>(data->data, 0);
    }
  }

  const auto edid_lower = to_lower_ascii(editor_id_of(*race.record).value_or(""));
  auto inspect = [&](std::string_view token) {
    if (contains_ci(token, "powerarmor")) out.is_power_armor_race = true;
    if (contains_ci(token, "fusioncore") || contains_ci(token, "powerarmorbattery") ||
        contains_ci(token, "ispowerarmorframe")) {
      out.has_fusion_core_slot = true;
      out.is_power_armor_race = true;
    }
  };
  inspect(edid_lower);
  for (const auto& kw : resolve_keyword_list_lower(environment, race, k_sig_kwda, out.keyword_count)) {
    inspect(kw);
  }
  if (out.is_power_armor_race && contains_ci(edid_lower, "powerarmorrace")) {
    out.has_fusion_core_slot = true;
  }
  return out;
}

PowerArmorPieceInfo decode_power_armor_piece(const env::Environment& environment, const env::RecordRef& armor) {
  if (armor.record == nullptr || armor.record->header.signature != k_sig_armo) {
    throw PowerArmorDlcError("expected ARMO record");
  }
  PowerArmorPieceInfo out{};
  out.armor = armor.record->form_key;

  if (const auto* data = find_subrecord(*armor.record, k_sig_data)) {
    if (data->data.size() >= 12) {
      out.value = read_le<std::uint32_t>(data->data, 0);
      out.weight = read_le<float>(data->data, 4);
      out.health = read_le<std::uint32_t>(data->data, 8);
    }
  }
  if (const auto* fnam = find_subrecord(*armor.record, k_sig_fnam)) {
    if (fnam->data.size() >= 2) {
      out.armor_rating = read_le<std::uint16_t>(fnam->data, 0);
    }
  }
  if (const auto* bod2 = find_subrecord(*armor.record, k_sig_bod2)) {
    if (bod2->data.size() >= 4) {
      out.biped_flags = read_le<std::uint32_t>(bod2->data, 0);
    }
  }
  if (const auto* rnam = find_subrecord(*armor.record, k_sig_rnam)) {
    if (rnam->data.size() >= 4) {
      const auto race_key = environment.resolve_link(armor, RawFormId{read_le<std::uint32_t>(rnam->data, 0)});
      if (!race_key.owner().empty()) {
        out.race = race_key;
        const auto* race_ref = environment.winner(race_key);
        if (race_ref != nullptr && race_ref->record != nullptr &&
            race_ref->record->header.signature == k_sig_race &&
            !race_ref->record->header.flags.is_deleted()) {
          if (decode_power_armor_race(environment, *race_ref).is_power_armor_race) {
            out.is_power_armor = true;
          }
        }
      }
    }
  }

  const auto edid_lower = to_lower_ascii(editor_id_of(*armor.record).value_or(""));
  auto inspect = [&](std::string_view token) {
    if (contains_ci(token, "armortypepower") || contains_ci(token, "powerarmor") ||
        contains_ci(token, "armor_power") || token.starts_with("pa_")) {
      out.is_power_armor = true;
    }
    if (contains_ci(token, "ispowerarmorframe") || contains_ci(token, "powerarmorframe") ||
        contains_ci(token, "armor_power_frame")) {
      out.is_power_armor = true;
      out.is_frame = true;
    }
    if (out.slot == PowerArmorSlot::none) {
      const auto inferred = infer_pa_slot_from_tokens(token);
      if (inferred != PowerArmorSlot::none) out.slot = inferred;
    }
  };

  inspect(edid_lower);
  for (const auto& kw : resolve_keyword_list_lower(environment, armor, k_sig_kwda, out.keyword_count)) {
    inspect(kw);
  }

  if (out.is_frame) {
    out.slot = PowerArmorSlot::frame;
  } else if (out.is_power_armor && out.slot == PowerArmorSlot::none) {
    out.slot = infer_pa_slot_from_biped(out.biped_flags);
  }
  return out;
}

DlcSettlementClassification classify_dlc_settlement_record(const env::Environment& environment,
                                                           const env::RecordRef& record) {
  if (record.record == nullptr ||
      (record.record->header.signature != k_sig_cobj && record.record->header.signature != k_sig_acti)) {
    throw PowerArmorDlcError("expected COBJ or ACTI record");
  }
  DlcSettlementClassification out{};
  out.record = record.record->form_key;

  if (record.plugin < environment.plugins().size()) {
    const auto plugin_lower = to_lower_ascii(environment.plugins()[record.plugin].key.filename());
    out.pack = pack_from_plugin_name(plugin_lower);
  }

  const auto edid_lower = to_lower_ascii(editor_id_of(*record.record).value_or(""));
  classify_token(edid_lower, out.pack, out.category, out.is_powered);

  if (record.record->header.signature == k_sig_cobj) {
    if (const auto* bnam = find_subrecord(*record.record, k_sig_bnam)) {
      if (bnam->data.size() >= 4) {
        const auto wb_key = environment.resolve_link(record, RawFormId{read_le<std::uint32_t>(bnam->data, 0)});
        if (!wb_key.owner().empty()) {
          out.workbench_keyword = wb_key;
          if (const auto* wb_ref = environment.winner(wb_key);
              wb_ref != nullptr && wb_ref->record != nullptr && !wb_ref->record->header.flags.is_deleted()) {
            classify_token(to_lower_ascii(editor_id_of(*wb_ref->record).value_or("")),
                           out.pack, out.category, out.is_powered);
          }
        }
      }
    }
    if (const auto* cnam = find_subrecord(*record.record, k_sig_cnam)) {
      if (cnam->data.size() >= 4) {
        const auto created_key = environment.resolve_link(record, RawFormId{read_le<std::uint32_t>(cnam->data, 0)});
        if (!created_key.owner().empty()) {
          out.created_object = created_key;
          if (const auto* created_ref = environment.winner(created_key);
              created_ref != nullptr && created_ref->record != nullptr &&
              !created_ref->record->header.flags.is_deleted()) {
            classify_token(to_lower_ascii(editor_id_of(*created_ref->record).value_or("")),
                           out.pack, out.category, out.is_powered);
          }
        }
      }
    }
    if (const auto* nam1 = find_subrecord(*record.record, k_sig_nam1)) {
      if (nam1->data.size() >= 2) {
        out.created_count = read_le<std::uint16_t>(nam1->data, 0);
      }
    }
    if (const auto* fvpa = find_subrecord(*record.record, k_sig_fvpa)) {
      out.component_count = static_cast<std::uint32_t>(fvpa->data.size() / 8);
    }
    for (const auto& kw : resolve_keyword_list_lower(environment, record, k_sig_fnam, out.keyword_count)) {
      classify_token(kw, out.pack, out.category, out.is_powered);
    }
  } else {
    for (const auto& kw : resolve_keyword_list_lower(environment, record, k_sig_kwda, out.keyword_count)) {
      classify_token(kw, out.pack, out.category, out.is_powered);
    }
  }

  return out;
}

}  // namespace fo4::forms
