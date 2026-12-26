#include "c_api_typed_write.hpp"

#include "fo4/forms/faction.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/npc.hpp"
#include "fo4/text/encoding.hpp"

namespace radicle_c_typed {
namespace {

constexpr const char* k_bad_npc = "NPC entry values are missing or out of range";
constexpr const char* k_bad_faction = "FACT entry values are missing, out of range or use an unknown reaction";
constexpr const char* k_bad_leveled =
    "Leveled list entry needs level, item, count and chanceNone within range; extra needs owner, globalOrRank and itemCondition";

struct ListRequest {
  fo4::FormKey key;
  std::string list;
  std::string op;
  std::size_t index{0};
};

std::string string_field(const json& object, const char* name) {
  if (!object.is_object()) return {};
  const auto found = object.find(name);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

bool present(const json& object, const char* name) { return object.contains(name) && !object.at(name).is_null(); }

fo4::FormKey entry_key(const json& object, const char* name, const char* code, const char* message) {
  try {
    return form_key(string_field(object, name));
  } catch (const Refusal&) {
    throw Refusal(code, message);
  }
}

ListRequest list_request(const json& args, const std::string& kind, std::initializer_list<std::string_view> lists,
                         const char* list_message) {
  ListRequest request{form_key(string_arg(args, 1)), string_arg(args, 2), string_arg(args, 3)};
  const auto index = integer<std::uint32_t>(arg_at(args, 4));
  if (request.op != "add" && request.op != "set" && request.op != "remove") {
    throw Refusal("Invalid" + kind + "Operation", "Operation must be add, set or remove");
  }
  if (request.op != "add" && !index) {
    throw Refusal("Invalid" + kind + "Entry", "Entry index must be a non-negative integer");
  }
  if (std::find(lists.begin(), lists.end(), request.list) == lists.end()) {
    throw Refusal("Invalid" + kind + "List", list_message);
  }
  request.index = index.value_or(0);
  return request;
}

Edit list_reply(const EditContext& context, const ListRequest& request, bool changed) {
  const std::string verb = changed ? "Updated " : "No change for ";
  return {verb + request.list + " entry in " + request.key.to_string() + " in " + context.name + ".", changed};
}

fo4::forms::NpcFaction npc_faction(const json& value) {
  const auto faction = entry_key(value, "faction", "InvalidNpcEntry", k_bad_npc);
  const auto rank = integer_field<std::int8_t>(value, "rank");
  if (!rank) throw Refusal("InvalidNpcEntry", k_bad_npc);
  return {faction, *rank};
}

fo4::forms::NpcPerk npc_perk(const json& value) {
  const auto perk = entry_key(value, "perk", "InvalidNpcEntry", k_bad_npc);
  const auto rank = integer_field<std::uint8_t>(value, "rank");
  if (!rank) throw Refusal("InvalidNpcEntry", k_bad_npc);
  return {perk, *rank};
}

fo4::forms::NpcInventoryItem npc_item(const json& value) {
  fo4::forms::NpcInventoryItem entry;
  entry.item = entry_key(value, "item", "InvalidNpcEntry", k_bad_npc);
  const auto count = integer_field<std::int32_t>(value, "count");
  if (!count) throw Refusal("InvalidNpcEntry", k_bad_npc);
  entry.count = *count;
  if (!present(value, "extra")) return entry;
  const auto& extra = value.at("extra");
  const auto rank = integer_field<std::uint32_t>(extra, "globalOrRank");
  if (!rank || !extra.contains("condition") || !extra.at("condition").is_number()) {
    throw Refusal("InvalidNpcEntry", k_bad_npc);
  }
  fo4::forms::NpcItemExtraData data;
  data.global_or_rank = *rank;
  data.condition = extra.at("condition").get<float>();
  if (present(extra, "owner")) data.owner = form_key(string_field(extra, "owner"));
  entry.extra_data = data;
  return entry;
}

bool npc_factions(EditContext& context, const ListRequest& request, const json& value) {
  std::optional<fo4::forms::NpcFaction> entry;
  if (request.op != "remove") entry = npc_faction(value);
  const auto owner = entry ? entry->faction.owner() : fo4::PluginKey{};
  return edit_record(context, request.key, {owner}, [&] {
    if (request.op == "add") {
      fo4::forms::add_npc_faction(context.plugin, request.key, *entry);
    } else if (request.op == "set") {
      fo4::forms::set_npc_faction(context.plugin, request.key, request.index, *entry);
    } else {
      fo4::forms::remove_npc_faction(context.plugin, request.key, request.index);
    }
  });
}

bool npc_perks(EditContext& context, const ListRequest& request, const json& value) {
  std::optional<fo4::forms::NpcPerk> entry;
  if (request.op != "remove") entry = npc_perk(value);
  const auto owner = entry ? entry->perk.owner() : fo4::PluginKey{};
  return edit_record(context, request.key, {owner}, [&] {
    if (request.op == "add") {
      fo4::forms::add_npc_perk(context.plugin, request.key, *entry);
    } else if (request.op == "set") {
      fo4::forms::set_npc_perk(context.plugin, request.key, request.index, *entry);
    } else {
      fo4::forms::remove_npc_perk(context.plugin, request.key, request.index);
    }
  });
}

bool npc_inventory(EditContext& context, const ListRequest& request, const json& value) {
  std::optional<fo4::forms::NpcInventoryItem> entry;
  if (request.op != "remove") entry = npc_item(value);
  std::vector<fo4::PluginKey> owners;
  if (entry) owners.push_back(entry->item.owner());
  if (entry && entry->extra_data && entry->extra_data->owner) owners.push_back(entry->extra_data->owner->owner());
  return edit_record(context, request.key, owners, [&] {
    if (request.op == "add") {
      fo4::forms::add_npc_inventory_item(context.plugin, request.key, *entry);
    } else if (request.op == "set") {
      fo4::forms::set_npc_inventory_item(context.plugin, request.key, request.index, *entry);
    } else {
      fo4::forms::remove_npc_inventory_item(context.plugin, request.key, request.index);
    }
  });
}

std::optional<fo4::forms::FactionCombatReaction> reaction_of(const std::string& name) {
  using Reaction = fo4::forms::FactionCombatReaction;
  if (name == "neutral") return Reaction::neutral;
  if (name == "enemy") return Reaction::enemy;
  if (name == "ally") return Reaction::ally;
  if (name == "friendly") return Reaction::friendly;
  return std::nullopt;
}

bool faction_relations(EditContext& context, const ListRequest& request, const json& value) {
  std::optional<fo4::forms::FactionRelation> relation;
  if (request.op != "remove") {
    const auto faction = entry_key(value, "faction", "InvalidFactionEntry", k_bad_faction);
    const auto modifier = integer_field<std::int32_t>(value, "modifier");
    const auto reaction = reaction_of(string_field(value, "reaction"));
    if (!modifier || !reaction) throw Refusal("InvalidFactionEntry", k_bad_faction);
    relation = fo4::forms::FactionRelation{faction, *modifier, *reaction};
  }
  const auto owner = relation ? relation->faction.owner() : fo4::PluginKey{};
  return edit_record(context, request.key, {owner}, [&] {
    if (request.op == "add") {
      fo4::forms::add_faction_relation(context.plugin, request.key, *relation);
    } else if (request.op == "set") {
      fo4::forms::set_faction_relation(context.plugin, request.key, request.index, *relation);
    } else {
      fo4::forms::remove_faction_relation(context.plugin, request.key, request.index);
    }
  });
}

bool raw_id_title(const json& value) {
  return value.is_object() && value.size() == 1 && value.contains("rawId") && value.at("rawId").is_string();
}

bool valid_title(const json& value, const char* name) {
  if (!value.contains(name)) return true;
  const auto& title = value.at(name);
  return title.is_string() || title.is_null() || raw_id_title(title) ||
         integer_field<std::uint32_t>(title, "stringId").has_value();
}

// Constraint: an absent or rawId title leaves the stored one; null removes it.
void set_title(const json& value, const char* name, std::optional<fo4::schema::LocalizedString>& title) {
  if (!value.contains(name) || raw_id_title(value.at(name))) return;
  const auto& given = value.at(name);
  fo4::schema::LocalizedString next;
  if (given.is_string()) {
    auto stored = fo4::text::utf8_to_windows1252(given.get<std::string>());
    if (!stored) throw Refusal("InvalidFactionEntry", k_bad_faction);
    next.text = std::move(*stored);
  } else if (const auto id = integer_field<std::uint32_t>(given, "stringId")) {
    next.id = *id;
  } else {
    title.reset();
    return;
  }
  title = std::move(next);
}

bool faction_ranks(EditContext& context, const ListRequest& request, const json& value) {
  const bool remove = request.op == "remove";
  const auto number = integer_field<std::uint32_t>(value, "number");
  if (!remove && (!number || !valid_title(value, "maleTitle") || !valid_title(value, "femaleTitle"))) {
    throw Refusal("InvalidFactionEntry", k_bad_faction);
  }
  const auto raw = [&](const char* name) { return value.contains(name) && raw_id_title(value.at(name)); };
  if (request.op == "add" && (raw("maleTitle") || raw("femaleTitle"))) {
    throw Refusal("InvalidFactionEntry", "A rawId title can only be kept on set, not added");
  }
  return edit_record(context, request.key, {}, [&] {
    if (remove) {
      fo4::forms::remove_faction_rank(context.plugin, request.key, request.index);
      return;
    }
    const auto ranks = fo4::forms::decode_faction_ranks(context.plugin, request.key);
    if (request.op == "set" && request.index >= ranks.size()) {
      throw fo4::forms::FactionError("FACT rank index is out of range");
    }
    auto rank = request.op == "set" ? ranks[request.index] : fo4::forms::FactionRank{};
    rank.number = *number;
    set_title(value, "maleTitle", rank.male_title);
    set_title(value, "femaleTitle", rank.female_title);
    if (request.op == "add") {
      fo4::forms::add_faction_rank(context.plugin, request.key, rank);
    } else {
      fo4::forms::set_faction_rank(context.plugin, request.key, request.index, rank);
    }
  });
}

fo4::forms::LeveledListEntry leveled_entry(const json& value) {
  fo4::forms::LeveledListEntry entry;
  const auto level = integer_field<std::uint16_t>(value, "level");
  const auto count = integer_field<std::uint16_t>(value, "count");
  const auto chance = integer_field<std::uint8_t>(value, "chanceNone");
  entry.item = entry_key(value, "item", "InvalidLeveledListEntry", k_bad_leveled);
  if (!level || !count || !chance) throw Refusal("InvalidLeveledListEntry", k_bad_leveled);
  entry.level = *level;
  entry.count = *count;
  entry.chance_none = *chance;
  if (!present(value, "extra")) return entry;
  const auto& extra = value.at("extra");
  fo4::FormKey owner{};
  if (present(extra, "owner")) owner = form_key(string_field(extra, "owner"));
  const auto rank = integer_field<std::uint32_t>(extra, "globalOrRank");
  if (!rank || !extra.contains("itemCondition") || !extra.at("itemCondition").is_number()) {
    throw Refusal("InvalidLeveledListEntry", k_bad_leveled);
  }
  entry.extra = fo4::forms::LeveledListExtraData{owner, *rank, extra.at("itemCondition").get<float>()};
  return entry;
}

void apply_leveled(EditContext& context, const fo4::FormKey& key, const std::string& op, std::size_t index,
                   const std::optional<fo4::forms::LeveledListEntry>& entry) {
  if (!entry) {
    fo4::forms::remove_leveled_list_entry(context.plugin, key, index);
    return;
  }
  if (op == "add") {
    fo4::forms::insert_leveled_list_entry(context.plugin, key, index, *entry);
    return;
  }
  auto replacement = *entry;
  const auto existing = fo4::forms::decode_leveled_list(context.plugin, key).entries;
  if (index < existing.size()) {
    replacement.reserved_before_form_id = existing[index].reserved_before_form_id;
    replacement.reserved_tail = existing[index].reserved_tail;
  }
  fo4::forms::set_leveled_list_entry(context.plugin, key, index, replacement);
}

}  // namespace

Edit edit_npc(EditContext& context, const json& args) {
  const auto request = list_request(args, "Npc", {"factions", "perks", "inventory"},
                                    "NPC list must be factions, perks or inventory");
  const auto& value = arg_at(args, 5);
  const auto apply = request.list == "factions" ? npc_factions
                     : request.list == "perks"  ? npc_perks
                                                : npc_inventory;
  return list_reply(context, request, apply(context, request, value));
}

Edit edit_faction(EditContext& context, const json& args) {
  const auto request = list_request(args, "Faction", {"relations", "ranks"}, "FACT list must be relations or ranks");
  const auto& value = arg_at(args, 5);
  const auto apply = request.list == "relations" ? faction_relations : faction_ranks;
  return list_reply(context, request, apply(context, request, value));
}

Edit set_leveled_settings(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto chance = integer<std::uint8_t>(arg_at(args, 2));
  const auto max = integer<std::uint8_t>(arg_at(args, 3));
  const auto flags = integer<std::uint8_t>(arg_at(args, 4));
  if (!chance || !max || !flags) {
    throw Refusal("InvalidLeveledListSettings", "chanceNone, maxCount and flags must be integers from 0 to 255");
  }
  const bool changed = edit_record(context, key, {}, [&] {
    fo4::forms::set_leveled_list_settings(context.plugin, key, *chance, *max, *flags);
  });
  const std::string verb = changed ? "Updated leveled list settings for " : "No change for leveled list settings of ";
  return {verb + key.to_string() + " in " + context.name + ".", changed};
}

Edit edit_leveled_entry(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto op = string_arg(args, 2);
  const auto index = integer<std::uint32_t>(arg_at(args, 3));
  if (op != "add" && op != "set" && op != "remove") {
    throw Refusal("InvalidLeveledListOperation", "Leveled list entry operation must be add, set or remove");
  }
  if (!index) throw Refusal("InvalidLeveledListEntry", "Leveled list entry index must be a non-negative integer");
  std::optional<fo4::forms::LeveledListEntry> entry;
  if (op != "remove") entry = leveled_entry(arg_at(args, 4));
  std::vector<fo4::PluginKey> owners;
  if (entry) owners.push_back(entry->item.owner());
  if (entry && entry->extra) {
    if (require_record(context, key).header.signature == fo4::Signature::from_string("LVSP")) {
      throw fo4::forms::LeveledListError("LVSP entries take only LVLO; extra (COED) is not allowed on LVSP");
    }
    owners.push_back(entry->extra->owner.owner());
  }
  const bool changed = edit_record(context, key, owners, [&] { apply_leveled(context, key, op, *index, entry); });
  const std::string verb = changed ? "Updated leveled list entry " : "No change for leveled list entry ";
  return {verb + std::to_string(*index) + " in " + key.to_string() + " in " + context.name + ".", changed};
}

}  // namespace radicle_c_typed
