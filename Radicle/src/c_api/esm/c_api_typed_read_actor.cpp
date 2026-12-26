#include "c_api_typed_json.hpp"

#include "fo4/forms/faction.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/magic_effects.hpp"
#include "fo4/forms/npc.hpp"
#include "fo4/forms/typed_rpg.hpp"

#include <cstdio>

namespace radicle_c_typed {
namespace {

json item_extra(const std::optional<fo4::forms::NpcItemExtraData>& extra) {
  if (!extra) return nullptr;
  return {{"owner", key_json(extra->owner)},
          {"globalOrRank", extra->global_or_rank},
          {"condition", extra->condition}};
}

json title_json(const std::optional<fo4::schema::LocalizedString>& title) {
  if (!title) return nullptr;
  if (title->text) return utf8(*title->text);
  if (title->id) return {{"stringId", *title->id}};
  if (!title->raw_id) return nullptr;
  std::string hex;
  for (const auto byte : *title->raw_id) {
    char digits[3];
    std::snprintf(digits, sizeof(digits), "%02X", std::to_integer<unsigned>(byte));
    hex += digits;
  }
  return {{"rawId", hex}};
}

const char* reaction_name(fo4::forms::FactionCombatReaction reaction) {
  switch (reaction) {
    case fo4::forms::FactionCombatReaction::enemy: return "enemy";
    case fo4::forms::FactionCombatReaction::ally: return "ally";
    case fo4::forms::FactionCombatReaction::friendly: return "friendly";
    default: return "neutral";
  }
}

json leveled_extra(const std::optional<fo4::forms::LeveledListExtraData>& extra) {
  if (!extra) return nullptr;
  return {{"owner", key_json(extra->owner)},
          {"globalOrRank", extra->global_or_rank},
          {"itemCondition", extra->item_condition}};
}

}  // namespace

json read_npc(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 0));
  const auto version = version_of(context.env, string_arg(args, 1), key);
  auto factions = json::array();
  for (const auto& entry : fo4::forms::decode_npc_factions(version.plugin, key)) {
    factions.push_back({{"faction", key_json(entry.faction)}, {"rank", entry.rank}});
  }
  auto perks = json::array();
  for (const auto& entry : fo4::forms::decode_npc_perks(version.plugin, key)) {
    perks.push_back({{"perk", key_json(entry.perk)}, {"rank", entry.rank}});
  }
  auto inventory = json::array();
  for (const auto& entry : fo4::forms::decode_npc_inventory(version.plugin, key)) {
    inventory.push_back({{"item", key_json(entry.item)}, {"count", entry.count}, {"extra", item_extra(entry.extra_data)}});
  }
  return {{"formKey", key.to_string()}, {"factions", factions}, {"perks", perks}, {"inventory", inventory}};
}

json read_faction(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 0));
  const auto version = version_of(context.env, string_arg(args, 1), key);
  auto relations = json::array();
  for (const auto& entry : fo4::forms::decode_faction_relations(version.plugin, key)) {
    relations.push_back(
        {{"faction", key_json(entry.faction)}, {"modifier", entry.modifier}, {"reaction", reaction_name(entry.reaction)}});
  }
  auto ranks = json::array();
  for (const auto& entry : fo4::forms::decode_faction_ranks(version.plugin, key)) {
    ranks.push_back({{"number", entry.number},
                     {"maleTitle", title_json(entry.male_title)},
                     {"femaleTitle", title_json(entry.female_title)},
                     {"hasInsignia", entry.insignia.has_value()}});
  }
  return {{"formKey", key.to_string()}, {"relations", relations}, {"ranks", ranks}};
}

json read_leveled_list(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 0));
  const auto version = version_of(context.env, string_arg(args, 1), key);
  const auto list = fo4::forms::decode_leveled_list(version.plugin, key);
  auto entries = json::array();
  for (const auto& entry : list.entries) {
    entries.push_back({{"level", entry.level},
                       {"item", key_json(entry.item)},
                       {"count", entry.count},
                       {"chanceNone", entry.chance_none},
                       {"extra", leveled_extra(entry.extra)}});
  }
  return {{"formKey", key.to_string()},
          {"chanceNone", list.chance_none},
          {"maxCount", list.max_count},
          {"flags", list.flags},
          {"useGlobal", key_json(list.use_global)},
          {"epicLootChance", key_json(list.epic_loot_chance)},
          {"entries", entries}};
}

json read_weapon_damage(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 0));
  const auto version = version_of(context.env, std::string(), key);
  auto types = json::array();
  for (const auto& entry : fo4::forms::read_weapon_damage_types(version.plugin, key)) {
    types.push_back(
        {{"type", key_json(entry.type)}, {"amount", entry.amount}, {"curveTable", key_json(entry.curve_table)}});
  }
  return {{"formKey", key.to_string()}, {"damageTypes", types}};
}

json read_magic(const ReadContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto version = version_of(context.env, string_arg(args, 0), key);
  const auto effects = fo4::forms::read_magic_effects(version.plugin, version.record);
  auto rows = json::array();
  for (std::size_t index = 0; index < effects.size(); ++index) {
    const auto& entry = effects[index];
    rows.push_back({{"index", index},
                    {"effect", key_json(entry.effect)},
                    {"magnitude", entry.magnitude},
                    {"area", entry.area},
                    {"duration", entry.duration}});
  }
  return {{"formKey", key.to_string()}, {"count", effects.size()}, {"effects", rows}};
}

}  // namespace radicle_c_typed
