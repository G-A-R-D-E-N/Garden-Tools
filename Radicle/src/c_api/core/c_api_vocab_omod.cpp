#include "c_api_vocab_rows.hpp"
#include "fo4/c_api_env.h"

namespace radicle_vocab_detail {
namespace {

// Source: commonlibf4-nomad include/RE/B/BGSMod.h BGSMod::Property::WEAPON, ARMOR and NPC; an OMOD DATA property id is read against its DATA form type.
constexpr ValueRow k_omod_weapon_properties[] = {
    {0, "Speed"},
    {1, "Reach"},
    {2, "MinRange"},
    {3, "MaxRange"},
    {4, "AttackDelaySec"},
    {6, "OutOfRangeDamageMult"},
    {7, "SecondaryDamage"},
    {8, "CriticalChargeBonus"},
    {9, "HitBehavior"},
    {10, "Rank"},
    {12, "AmmoCapacity"},
    {15, "Type"},
    {16, "PlayerOnly"},
    {17, "NPCUseAmmo"},
    {18, "Charge"},
    {19, "Crime"},
    {20, "FixedRange"},
    {21, "EffectOnDeath"},
    {22, "AlternateRumble"},
    {23, "NonHostile"},
    {24, "IgnoreResist"},
    {25, "Automatic"},
    {26, "CantDrop"},
    {27, "NonPlayable"},
    {28, "AttackDamage"},
    {29, "Value"},
    {30, "Weight"},
    {31, "Keywords"},
    {32, "AimModel"},
    {33, "AimModelMinConeDegrees"},
    {34, "AimModelMaxConeDegrees"},
    {35, "AimModelConeIncreasePerShot"},
    {36, "AimModelConeDecreasePerSec"},
    {37, "AimModelConeDecreaseDelayMs"},
    {38, "AimModelConeSneakMultiplier"},
    {39, "AimModelRecoilDiminishSpringForce"},
    {40, "AimModelRecoilDiminishSightsMult"},
    {41, "AimModelRecoilMaxDegPerShot"},
    {42, "AimModelRecoilMinDegPerShot"},
    {43, "AimModelRecoilHipMult"},
    {44, "AimModelRecoilShotsForRunaway"},
    {45, "AimModelRecoilArcDeg"},
    {46, "AimModelRecoilArcRotateDeg"},
    {47, "AimModelConeIronSightsMultiplier"},
    {48, "HasScope"},
    {49, "FOVMult"},
    {50, "FireSeconds"},
    {51, "NumProjectiles"},
    {52, "AttackSound"},
    {53, "AttackSound2D"},
    {54, "AttackLoop"},
    {55, "AttackFailSound"},
    {56, "IdleSound"},
    {57, "EquipSound"},
    {58, "UnEquipSound"},
    {59, "SoundLevel"},
    {60, "ImpactDataSet"},
    {61, "Ammo"},
    {62, "Effect"},
    {63, "BlockBashImpactData"},
    {64, "BlockBashMaterial"},
    {65, "Enchantments"},
    {66, "AimModelBaseStability"},
    {67, "ZoomData"},
    {68, "ZoomOverlay"},
    {69, "ZoomImageSpace"},
    {70, "CameraOffsetX"},
    {71, "CameraOffsetY"},
    {72, "CameraOffsetZ"},
    {73, "EquipSlot"},
    {74, "SoundLevelMult"},
    {75, "NPCAddAmmoList"},
    {76, "ReloadSpeed"},
    {77, "DamageTypes"},
    {78, "AccuracyBonus"},
    {79, "AttackActionPointCost"},
    {80, "RangedOverrideProjectile"},
    {81, "BoltAction"},
    {82, "StaggerValue"},
    {83, "SightedTransitionSeconds"},
    {84, "FullPowerSeconds"},
    {85, "HoldInputToPower"},
    {86, "RepeatableSingleFire"},
    {87, "MinPowerPerShot"},
    {88, "ColorRemappingIndex"},
    {89, "MaterialSwaps"},
    {90, "CriticalDamageMult"},
    {91, "FastEquipSound"},
    {92, "DisableShells"},
    {93, "ChargeAttack"},
    {94, "ActorValues"},
};

constexpr ValueRow k_omod_armor_properties[] = {
    {0, "Enchantments"},
    {1, "BlockBashImpactData"},
    {2, "BlockBashMaterial"},
    {3, "Keywords"},
    {4, "Weight"},
    {5, "Value"},
    {6, "Rating"},
    {7, "Index"},
    {9, "DamageTypes"},
    {10, "ActorValues"},
    {11, "Health"},
    {12, "ColorRemappingIndex"},
    {13, "MaterialSwaps"},
};

constexpr ValueRow k_omod_npc_properties[] = {
    {0, "Keywords"},
    {1, "ForcedInventory"},
    {2, "XPOffset"},
    {3, "Enchantments"},
    {4, "ColorRemappingIndex"},
    {5, "MaterialSwaps"},
};

// Source: xEdit wbDefinitionsFO4.pas wbOMODDataFunctionTypeDecider (TES5Edit dev-4.1.6 @59ecd096f0), names as commonlibf4-nomad BGSMod::Property::OP except xEdit MUL+ADD as MulAdd (CommonLib kMul); string rows use the numeric names as in xEdit; key is value_type << 8 | function_type.
constexpr ValueRow k_omod_function_types[] = {
    {0x000, "Set"}, {0x001, "MulAdd"}, {0x002, "Add"},
    {0x100, "Set"}, {0x101, "MulAdd"}, {0x102, "Add"},
    {0x200, "Set"}, {0x201, "And"},    {0x202, "Or"},
    {0x300, "Set"}, {0x301, "MulAdd"}, {0x302, "Add"},
    {0x400, "Set"}, {0x401, "Rem"},    {0x402, "Add"},
    {0x500, "Set"},
    {0x600, "Set"}, {0x601, "MulAdd"}, {0x602, "Add"},
};

}  // namespace

const char* omod_vocab_name(std::uint32_t table, std::uint32_t value) {
  switch (table) {
    case RADICLE_VOCAB_OMOD_WEAPON_PROPERTY: return find_value(k_omod_weapon_properties, value);
    case RADICLE_VOCAB_OMOD_ARMOR_PROPERTY: return find_value(k_omod_armor_properties, value);
    case RADICLE_VOCAB_OMOD_NPC_PROPERTY: return find_value(k_omod_npc_properties, value);
    case RADICLE_VOCAB_OMOD_FUNCTION_TYPE: return find_value(k_omod_function_types, value);
    default: return nullptr;
  }
}

}  // namespace radicle_vocab_detail
