#include "fo4/patch/item_sorter.hpp"

namespace fo4::patch {

std::string_view default_sorter_rules_json() {
  static constexpr std::string_view k_rules = R"json({
  "version": 1,
  "rules": [
    {"id": "weap_grenade", "types": ["WEAP"], "when": {"facts_any": ["anim:Grenade"]}, "label": "Grenade"},
    {"id": "weap_mine", "types": ["WEAP"], "when": {"facts_any": ["anim:Mine"]}, "label": "Mine"},
    {"id": "weap_explosive", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeExplosive"]}, "label": "Explosive"},
    {"id": "weap_unarmed", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeUnarmed"]}, "label": "Unarmed"},
    {"id": "weap_melee", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeMelee1H", "WeaponTypeMelee2H"]}, "label": "Melee"},
    {"id": "weap_melee_anim", "types": ["WEAP"], "when": {"facts_any": ["anim:OneHandSword", "anim:OneHandDagger", "anim:OneHandAxe", "anim:OneHandMace", "anim:TwoHandSword", "anim:TwoHandAxe", "anim:HandToHandMelee"]}, "label": "Melee"},
    {"id": "weap_heavy", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeHeavyGun"]}, "label": "Heavy"},
    {"id": "weap_energy", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeLaser", "WeaponTypePlasma"]}, "label": "Energy"},
    {"id": "weap_rifle", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypeRifle"]}, "label": "Rifle"},
    {"id": "weap_pistol", "types": ["WEAP"], "when": {"keywords_any": ["WeaponTypePistol"]}, "label": "Pistol"},
    {"id": "weap_gun", "types": ["WEAP"], "when": {"facts_any": ["anim:Gun"]}, "label": "Gun"},
    {"id": "weap_other", "types": ["WEAP"], "when": {}, "label": "Weapon"},

    {"id": "armo_power_armor", "types": ["ARMO"], "when": {"keywords_any": ["ArmorTypePower", "isPowerArmorFrame"]}, "label": "Power Armor", "icon": "PowerArmor"},
    {"id": "armo_hat", "types": ["ARMO"], "when": {"keywords_any": ["ArmorTypeHat"]}, "label": "Hat"},
    {"id": "armo_clothing", "types": ["ARMO"], "when": {"facts_all": ["slot:33"], "facts_none": ["has_rating"]}, "label": "Clothing"},
    {"id": "armo_other", "types": ["ARMO"], "when": {}, "label": "Armor"},

    {"id": "alch_chem", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeChem"]}, "label": "Chem"},
    {"id": "alch_alcohol", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeAlcohol"]}, "label": "Alcohol"},
    {"id": "alch_soda", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeNukaCola"]}, "label": "Soda"},
    {"id": "alch_drink", "types": ["ALCH"], "when": {"keywords_any": ["ObjectTypeDrink", "ObjectTypeWater"]}, "label": "Drink"},
    {"id": "alch_poison", "types": ["ALCH"], "when": {"facts_all": ["flag:poison"]}, "label": "Poison"},
    {"id": "alch_food", "types": ["ALCH"], "when": {"facts_all": ["flag:food"]}, "label": "Food"},
    {"id": "alch_aid", "types": ["ALCH"], "when": {}, "label": "Aid"},

    {"id": "ammo_core", "types": ["AMMO"], "when": {"keywords_any": ["isPowerArmorBattery"]}, "label": "Fusion Core", "icon": "FusionCore"},
    {"id": "ammo_other", "types": ["AMMO"], "when": {}, "label": "Ammo"},

    {"id": "book_magazine", "types": ["BOOK"], "when": {"keywords_any": ["PerkMagKeyword"], "facts_any": ["flag:add_perk"]}, "label": "Magazine"},
    {"id": "book_skill", "types": ["BOOK"], "when": {"facts_all": ["flag:advance_actor_value"]}, "label": "Skill Book", "icon": "SkillBook"},
    {"id": "book_other", "types": ["BOOK"], "when": {}, "label": "Book"},

    {"id": "keym_other", "types": ["KEYM"], "when": {}, "label": "Key"},

    {"id": "misc_bobblehead", "types": ["MISC"], "when": {"keywords_any": ["BobbleheadKeyword"]}, "label": "Bobblehead"},
    {"id": "misc_mod", "types": ["MISC"], "when": {"keywords_any": ["ObjectTypeLooseMod"]}, "label": "Mod"},
    {"id": "misc_junk", "types": ["MISC"], "when": {"facts_all": ["has_components"]}, "label": "Junk"},
    {"id": "misc_other", "types": ["MISC"], "when": {}, "label": "Misc"},

    {"id": "note_holotape", "types": ["NOTE"], "when": {}, "label": "Holotape"}
  ]
}
)json";
  return k_rules;
}

}  // namespace fo4::patch
