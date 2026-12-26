#include "patcher_internal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace fo4::patchers::detail {
namespace {

struct RobcoKey {
  std::string_view key;
  Signature form{};
};

constexpr auto k_robco_form_keys = std::to_array<RobcoKey>({
    {"filterByRaces", sig("RACE")},           {"filterByRacesExcluded", sig("RACE")},
    {"filterByKeywords", sig("KYWD")},        {"filterByKeywordsOr", sig("KYWD")},
    {"filterByKeywordsExclude", sig("KYWD")}, {"filterByKeywordsExcluded", sig("KYWD")},
    {"keywordsToAdd", sig("KYWD")},           {"keywordsToRemove", sig("KYWD")},
    {"attachParentSlotKeywordsToAdd", sig("KYWD")}, {"attachParentSlotKeywordsToRemove", sig("KYWD")},
    {"filterByWorkbenchKeywordsOr", sig("KYWD")}, {"filterByCategoryKeywordsOr", sig("KYWD")},
    {"categoryKeywordsToAdd", sig("KYWD")},   {"categoryKeywordsToRemove", sig("KYWD")},
    {"changeAVIFS", sig("AVIF")},             {"spellsToAdd", sig("SPEL")},
    {"filterByWeapons", sig("WEAP")},         {"filterByWeaponsExcluded", sig("WEAP")},
    {"filterByAmmos", sig("AMMO")},           {"setNewAmmo", sig("AMMO")},
    {"filterByArmors", sig("ARMO")},          {"filterByArmorsExcluded", sig("ARMO")},
    {"filterByNpcsExcluded", sig("NPC_")},    {"filterByClass", sig("CLAS")},
    {"filterByFactions", sig("FACT")},        {"filterByFactionsOr", sig("FACT")},
    {"filterByFactionsExcluded", sig("FACT")}, {"factionsToAdd", sig("FACT")},
    {"factionsToRemove", sig("FACT")},        {"filterByLLs", sig("LVLI")},
    {"filterByContainers", sig("CONT")},      {"filterByAlchs", sig("ALCH")},
    {"filterByAlchsExcluded", sig("ALCH")},   {"filterByMgef", sig("MGEF")},
    {"filterByCobjs", sig("COBJ")},           {"filterByFormLists", sig("FLST")},
    {"filterByMiscs", sig("MISC")},       {"filterByNpcs", sig("NPC_")},
    {"filterByMgefs", sig("MGEF")},       {"perksToAdd", sig("PERK")},
    {"filterByMgefsExcluded", sig("MGEF")}, {"filterByMgefsOr", sig("MGEF")},
    {"filterByAimModels", sig("AMDL")},   {"filterByExplosions", sig("EXPL")},
    {"filterByProjectiles", sig("PROJ")}, {"filterByOModExcluded", sig("OMOD")},
    {"targetKeywordsToAdd", sig("KYWD")}, {"targetKeywordsToRemove", sig("KYWD")},
});

constexpr auto k_robco_value_keys = std::to_array<std::string_view>({
    "filterByModNames", "filterByNameContainsAnd", "filterByNameContainsOr", "filterByNameContainsExclude",
    "filterByWeightLessThan", "filterByFlagsExclude", "filterByBipedSlot", "filterByBipedSlotOr",
    "filterByBipedSlotExcluded", "filterByGender", "filterByMgefOr", "filterByMgefExclude", "filterByOMod",
    "filterByPropertiesAnd", "filterByPropertiesOr", "filterByPropertiesExclude", "filterByAttachPoint",
    "filterByFormType", "connectionAnd", "filterByHasComponent", "filterByHasNoComponent", "noFilterLL",
    "attackDamage", "attackDamageToAdd", "attackDamageMult", "setNewProjectile", "value", "valueMult", "weight",
    "weightMult", "weightMultiply", "fullName", "setNewAmmoList", "changeDamageTypes", "changeDamageTypesByMult",
    "damageTypesToChange", "damageTypesToRemove", "attackActionPointCost", "weaponHitType", "soundLevel",
    "overrideProjectile", "minRange", "maxRange", "coneIronSightsMultiplier", "recoilDiminishSpringForce",
    "recoilPerShotMin", "recoilPerShotMax", "instanceNamingRule", "damageResist", "damageResistToAdd",
    "damageResistMult", "health", "healthMult", "objectEffect", "bipedSlotsToAdd", "bipedSlotsToRemove",
    "levelRange", "powerArmorStand", "outfitDefault", "outfitSleep", "deathItem", "skin", "race", "class",
    "setProtected", "xpValueOffset", "level", "calcLevelMin", "calcLevelMax", "setPcLevelMult", "setEssential",
    "setAutoCalcStats", "objectsToAdd", "objectsToRemove", "chance", "changeOModFunctionType",
    "changeOModPropertiesFloat", "changeOModPropertiesVP", "changeOModPropertiesForm", "removeOModProperties",
    "addToLLs", "addToLL", "removeFromLLs", "removeObjectsByKeyword", "removeFromContainers", "addToContainers",
    "clear", "calcForLevel", "calcEachItem", "calcForLevelAndEachItem", "calcUseAll", "mgefsToAdd",
    "mgefsToChange", "mgefsToRemove", "setWorkbenchKeyword", "workbenchKeyword", "formsToAdd", "formsToRemove",
    "formsToReplace", "aimModelBaseStability", "aimModelConeDecreaseDelayMs", "aimModelConeDecreasePerSec",
    "aimModelConeIncreasePerShot", "aimModelConeSneakMultiplier", "aimModelMaxConeDegrees",
    "aimModelMinConeDegrees", "aimModelRecoilArcDeg", "aimModelRecoilArcRotateDeg",
    "aimModelRecoilDiminishSightsMult", "aimModelRecoilDiminishSpringForce", "aimModelRecoilHipMult",
    "aimModelRecoilMaxDegPerShot", "aimModelRecoilMinDegPerShot", "aimModelRecoilShotsForRunaway",
    "ammoCategory", "addToFormList", "changeMgefs", "filterByHasAmmoFromWeaponList", "bashDamage",
    "outOfRangeDamageMult", "autoCalcStats", "setOmodProperty", "aimModel", "filterByEditorIdContains",
    "filterByBipedSlots", "filterByBipedSlotsOr", "filterByBipedSlotsExcluded", "filterByType", "setAttachPoint",
    "damage", "damageMult", "damageToAdd", "collisionLayer", "collisionRadius", "coneSpread", "decalData",
    "defaultWeaponSource", "explosionProximity", "explosionTimer", "explosionType", "fadeOutTime", "force", "forceMult",
    "gravity", "imageSpaceRadius", "impactDataSet", "impactPlacedObject", "innerRadius", "lifetime", "light",
    "muzzleFlashDuration", "muzzleFlashLight", "outerRadius", "placedObjectFadeDelay", "projectileCount",
    "projectileSpread", "projectileVectorX", "projectileVectorY", "projectileVectorZ", "range", "rangeMult",
    "relaunchInterval", "sound1", "sound2", "spawnProjectile", "speed", "speedMult", "staggerMagnitude",
    "tracerFrequency", "vatsProjectile", "verticalOffsetMult"});

constexpr std::array<Signature, 2> k_spid_spells{sig("SPEL"), sig("LVSP")};
constexpr std::array<Signature, 10> k_spid_items{sig("ALCH"), sig("AMMO"), sig("ARMO"), sig("BOOK"), sig("KEYM"),
                                                 sig("LVLI"), sig("MISC"), sig("NOTE"), sig("WEAP"), sig("OMOD")};
constexpr std::array<Signature, 2> k_spid_packages{sig("PACK"), sig("FLST")};
constexpr std::array<Signature, 1> k_spid_levspells{sig("LVSP")};
constexpr std::array<Signature, 5> k_spid_singles{sig("PERK"), sig("KYWD"), sig("OTFT"), sig("FACT"), sig("ARMO")};

struct SpidType {
  std::string_view name;
  std::span<const Signature> forms;
};

constexpr std::array<SpidType, 12> k_spid_types{{{"Spell", k_spid_spells},
                                                 {"LevSpell", k_spid_levspells},
                                                 {"Perk", std::span(k_spid_singles).subspan(0, 1)},
                                                 {"Item", k_spid_items},
                                                 {"DeathItem", k_spid_items},
                                                 {"Package", k_spid_packages},
                                                 {"Keyword", std::span(k_spid_singles).subspan(1, 1)},
                                                 {"Outfit", std::span(k_spid_singles).subspan(2, 1)},
                                                 {"SleepOutfit", std::span(k_spid_singles).subspan(2, 1)},
                                                 {"Faction", std::span(k_spid_singles).subspan(3, 1)},
                                                 {"Skin", std::span(k_spid_singles).subspan(4, 1)},
                                                 {"Form", {}}}};

constexpr std::array<std::string_view, 8> k_bos_transform_names{"pos",  "posR", "posA", "rot",
                                                                "rotR", "rotA", "scale", "scaleA"};

bool in_list(const auto& list, std::string_view value) noexcept {
  return std::any_of(list.begin(), list.end(), [&](std::string_view item) { return iequals(item, value); });
}

void fill_robco_items(std::string_view text, RobcoSegment& segment, ParseContext& context) {
  segment.items.clear();
  const auto forms = robco_key_forms(segment.key);
  if (!forms || forms->empty()) return;
  if (trim(segment.value).empty()) {
    add_diagnostic(*context.diagnostics, context.line_number, segment.key_span, Severity::warning, "empty_value",
                   "'" + segment.key + "' has no value");
    return;
  }
  for (const auto piece : split_spans(text, segment.value_span, ',', false)) {
    RobcoItem item;
    item.span = piece;
    item.form = parse_robco_form(text, piece, item.tail);
    const auto tail = trim(item.tail);
    if (!tail.empty() && tail.front() == '=') {
      item.assigned = parse_number(tail.substr(1));
      if (!item.assigned) {
        add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "bad_number",
                       "'" + std::string(tail.substr(1)) + "' is not a number");
      }
    } else if (!tail.empty() && tail.front() != '~') {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "trailing_text",
                     "unexpected text after the form id: '" + std::string(tail) + "'");
    }
    if (item.form.kind == FormRefKind::malformed) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "malformed_form",
                     "expected Plugin.esp|HEXID, found '" + item.form.text + "'");
    }
    segment.items.push_back(std::move(item));
  }
}

std::optional<double> parse_decimal(std::string_view text) noexcept {
  text = trim(text);
  if (text.empty() || text.find_first_not_of("0123456789.+-") != std::string_view::npos) return std::nullopt;
  return parse_number(text);
}

std::optional<LevelRange> parse_range(std::string_view text) {
  const auto slash = text.find('/');
  const auto low = parse_integer(text.substr(0, slash));
  if (!low || *low < 0) return std::nullopt;
  LevelRange range;
  range.min = *low;
  if (slash == std::string_view::npos) return range;
  const auto high_text = trim(text.substr(slash + 1));
  if (high_text.empty()) return range;
  const auto high = parse_integer(high_text);
  if (!high || *high < 0) return std::nullopt;
  range.max = *high;
  return range;
}

std::optional<SpidSkillLevel> parse_skill(std::string_view text, Span piece) {
  const auto body = slice(text, piece);
  const auto open = body.find('(');
  if (open == std::string_view::npos || body.back() != ')') return std::nullopt;
  SpidSkillLevel skill;
  skill.span = piece;
  skill.actor_value = parse_form_ref(text, {piece.begin, piece.begin + open});
  if (skill.actor_value.kind == FormRefKind::none) return std::nullopt;
  const auto values = body.substr(open + 1, body.size() - open - 2);
  const auto slash = values.find('/');
  const auto low = parse_decimal(values.substr(0, slash));
  if (!low) return std::nullopt;
  skill.min = *low;
  if (slash != std::string_view::npos && !trim(values.substr(slash + 1)).empty()) {
    const auto high = parse_decimal(values.substr(slash + 1));
    if (!high) return std::nullopt;
    skill.max = *high;
  }
  return skill;
}

bool is_plugin_name(std::string_view text) noexcept {
  if (text.find('~') != std::string_view::npos) return false;
  for (const auto suffix : {std::string_view(".esp"), std::string_view(".esm"), std::string_view(".esl")}) {
    if (text.size() > suffix.size() && iequals(text.substr(text.size() - suffix.size()), suffix)) return true;
  }
  return false;
}

void check_spid_modifiers(std::string_view text, Span span, ParseContext& context) {
  for (const auto piece : split_spans(text, span, ',', false)) {
    const auto body = slice(text, piece);
    const int modifiers = (body.starts_with('-') ? 1 : 0) + (body.starts_with('*') ? 1 : 0) +
                          (body.find('+') != std::string_view::npos ? 1 : 0);
    if (modifiers > 1) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "mixed_modifiers",
                     "'" + std::string(body) + "' mixes '-', '*' and '+'; only one modifier works in one expression");
    }
  }
}

void parse_spid_levels(std::string_view text, Span span, SpidEntry& entry, ParseContext& context) {
  std::size_t levels = 0;
  for (const auto piece : split_spans(text, span, ',', false)) {
    const auto body = slice(text, piece);
    if (body.empty()) continue;
    if (body.find('(') != std::string_view::npos) {
      if (const auto skill = parse_skill(text, piece)) {
        if (skill->max && *skill->max < skill->min) {
          add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "level_range",
                         "skill range minimum is above its maximum");
        }
        entry.skill_levels.push_back(*skill);
        continue;
      }
    } else if (const auto range = parse_range(body)) {
      ++levels;
      entry.level = *range;
      if (range->max && *range->max < range->min) {
        add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "level_range",
                       "level range minimum is above its maximum");
      }
      continue;
    }
    entry.level_unsupported = true;
    add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "bad_level",
                   "'" + std::string(body) + "' is not min, min/max or ActorValue(min/max)");
  }
  if (levels > 1) {
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::warning, "multiple_levels",
                   "only the last level expression is used");
  }
}

void parse_spid_traits(std::string_view text, Span span, SpidEntry& entry, ParseContext& context) {
  entry.traits = std::string(slice(text, span));
  std::string seen;
  for (const auto piece : split_spans(text, span, '/', false)) {
    auto body = slice(text, piece);
    SpidTrait trait;
    if (body.starts_with('-')) {
      trait.negated = true;
      body.remove_prefix(1);
    }
    if (body.size() != 1 || std::string_view("FMUSCL").find(body.front()) == std::string_view::npos) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "bad_trait",
                     "'" + std::string(slice(text, piece)) + "' is not a SPID-F4 trait; use M, F, U, S, C or L, optionally with '-', joined by '/'");
      continue;
    }
    trait.letter = body.front();
    const bool sex = trait.letter == 'F' || trait.letter == 'M';
    const char group = sex ? 'F' : trait.letter;
    const char value = sex ? ((trait.letter == 'M') != trait.negated ? 'm' : 'f') : (trait.negated ? 'n' : 'y');
    const auto earlier = seen.find(group);
    if (earlier != std::string::npos && seen[earlier + 1] != value) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "conflicting_traits",
                     "'" + std::string(slice(text, piece)) + "' contradicts an earlier trait; only the last one is used");
    }
    if (earlier != std::string::npos) seen.erase(earlier, 2);
    seen += group;
    seen += value;
    entry.trait_list.push_back(trait);
  }
}

void parse_spid_count(std::string_view body, Span span, SpidEntry& entry, ParseContext& context) {
  body = trim(body);
  const auto dash = body.find('-', 1);
  if (dash == std::string_view::npos) {
    entry.count = parse_integer(body);
  } else if (iequals(entry.type, "Package")) {
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "package_index",
                   "a Package takes one stack index, not an N-M range");
    entry.count_invalid = true;
    return;
  } else {
    const auto low = parse_integer(body.substr(0, dash));
    const auto high = parse_integer(body.substr(dash + 1));
    if (low && high) {
      entry.count = low;
      entry.count_max = high;
      if (*high < *low) {
        add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "count_range",
                       "count range minimum is above its maximum");
      }
    }
  }
  if (!entry.count) {
    entry.count_invalid = true;
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "bad_number",
                   "count '" + std::string(body) + "' is not an integer or an N-M range");
  }
}

void parse_spid_chance(std::string_view body, Span span, SpidEntry& entry, ParseContext& context) {
  body = trim(body);
  entry.chance = parse_decimal(body);
  if (!entry.chance) {
    entry.chance_invalid = true;
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "bad_number",
                   "chance '" + std::string(body) + "' is not a number");
  } else if (*entry.chance < 0 || *entry.chance > 100) {
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "chance_range",
                   "chance must be 0 to 100");
  }
}

}  // namespace

FormRef parse_spid_filter_ref(std::string_view text, Span span, bool plugins) {
  span = trimmed_span(text, span);
  const bool negated = span.begin < span.end && text[span.begin] == '-';
  if (negated) span = trimmed_span(text, {span.begin + 1, span.end});
  FormRef ref;
  const auto body = slice(text, span);
  if (plugins && is_plugin_name(body)) {
    ref.kind = FormRefKind::plugin_name;
    ref.text = std::string(body);
    ref.plugin = ref.text;
    ref.span = span;
  } else {
    ref = parse_form_ref(text, span);
  }
  ref.negated = negated;
  return ref;
}

std::optional<std::span<const Signature>> robco_key_forms(std::string_view key) noexcept {
  for (const auto& item : k_robco_form_keys) {
    if (iequals(item.key, key)) return std::span<const Signature>(&item.form, 1);
  }
  if (in_list(k_robco_value_keys, key)) return std::span<const Signature>{};
  return std::nullopt;
}

std::optional<std::span<const Signature>> spid_type_forms(std::string_view type) noexcept {
  for (const auto& item : k_spid_types) {
    if (iequals(item.name, type)) return item.forms;
  }
  return std::nullopt;
}

void parse_robco_line(std::string_view text, Line& line, ParseContext& context) {
  line.kind = LineKind::entry;
  RobcoEntry entry;
  const auto whole = trimmed_span(text, {0, text.size()});
  for (const auto piece : split_spans(text, whole, ':', false)) {
    const auto segment_text = slice(text, piece);
    if (segment_text.empty()) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "empty_segment",
                     "empty segment between ':' separators");
      continue;
    }
    const auto equals = segment_text.find('=');
    if (equals == std::string_view::npos) {
      if (!entry.segments.empty() && entry.segments.back().has_equals && trim(entry.segments.back().value).empty()) {
        auto& previous = entry.segments.back();
        previous.value = std::string(segment_text);
        previous.value_span = piece;
        continue;
      }
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "malformed_segment",
                     "segment '" + std::string(segment_text) + "' is not key=value");
      RobcoSegment stray;
      stray.key = std::string(segment_text);
      stray.key_span = piece;
      entry.segments.push_back(std::move(stray));
      continue;
    }
    RobcoSegment segment;
    segment.has_equals = true;
    const auto split = piece.begin + equals;
    segment.key_span = trimmed_span(text, {piece.begin, split});
    segment.value_span = trimmed_span(text, {split + 1, piece.end});
    segment.key = std::string(slice(text, segment.key_span));
    segment.value = std::string(slice(text, segment.value_span));
    if (segment.key.empty()) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "empty_key",
                     "segment has a value but no key");
    }
    if (!robco_key_forms(segment.key) && !segment.key.empty()) {
      add_diagnostic(*context.diagnostics, context.line_number, segment.key_span, Severity::warning, "unknown_key",
                     "'" + segment.key + "' is not a RobCo Patcher key");
    }
    entry.segments.push_back(std::move(segment));
  }
  for (auto& segment : entry.segments) fill_robco_items(text, segment, context);
  line.parsed = std::move(entry);
}

void parse_spid_line(std::string_view text, Line& line, ParseContext& context) {
  line.kind = LineKind::entry;
  const auto whole = trimmed_span(text, {0, text.size()});
  const auto equals = text.find('=');
  if (equals == std::string_view::npos || slice(text, whole).front() == '[') {
    line.kind = LineKind::unrecognized;
    add_diagnostic(*context.diagnostics, context.line_number, whole, Severity::error, "malformed_line",
                   "expected 'Type = form|strings|forms|level|traits|count|chance'");
    return;
  }
  SpidEntry entry;
  const auto type_span = trimmed_span(text, {0, equals});
  entry.type = std::string(slice(text, type_span));
  entry.known_type = spid_type_forms(entry.type).has_value();
  if (!entry.known_type) {
    add_diagnostic(*context.diagnostics, context.line_number, type_span, Severity::warning, "unknown_type",
                   "'" + std::string(slice(text, type_span)) + "' is not a SPID distribution type");
  }
  entry.field_spans = split_spans(text, {equals + 1, text.size()}, '|', false);
  for (const auto span : entry.field_spans) entry.fields.emplace_back(slice(text, span));
  const auto field = [&](std::size_t index) -> std::string_view {
    return index < entry.fields.size() ? std::string_view(entry.fields[index]) : std::string_view{};
  };
  const auto span_of = [&](std::size_t index) {
    return index < entry.field_spans.size() ? entry.field_spans[index] : whole;
  };

  entry.form = parse_form_ref(text, span_of(0));
  if (entry.form.kind == FormRefKind::none) {
    add_diagnostic(*context.diagnostics, context.line_number, span_of(0), Severity::error, "missing_form",
                   "the first field must name the form to distribute");
  } else if (entry.form.kind == FormRefKind::malformed) {
    add_diagnostic(*context.diagnostics, context.line_number, span_of(0), Severity::error, "malformed_form",
                   "'" + entry.form.text + "' is not 0xID, 0xID~Plugin.esp or an EditorID");
  }
  if (!is_none_token(field(1))) {
    check_spid_modifiers(text, span_of(1), context);
    for (const auto span : split_spans(text, span_of(1), ',', false)) {
      if (span.begin != span.end) entry.strings.emplace_back(slice(text, span));
    }
  }
  if (!is_none_token(field(2))) {
    check_spid_modifiers(text, span_of(2), context);
    for (const auto span : split_spans(text, span_of(2), ',', false)) {
      for (const auto part : split_spans(text, span, '+', false)) {
        if (part.begin != part.end) entry.forms.push_back(parse_spid_filter_ref(text, part));
      }
    }
  }
  if (!is_none_token(field(3))) parse_spid_levels(text, span_of(3), entry, context);
  if (!is_none_token(field(4))) parse_spid_traits(text, span_of(4), entry, context);
  if (!is_none_token(field(5))) parse_spid_count(field(5), span_of(5), entry, context);
  if (!is_none_token(field(6))) parse_spid_chance(field(6), span_of(6), entry, context);
  if (entry.fields.size() > 7) {
    add_diagnostic(*context.diagnostics, context.line_number, span_of(7), Severity::info, "extra_fields",
                   "fields after the seventh are not in the documented layout; not validated");
  }
  line.parsed = std::move(entry);
}

namespace {

std::vector<BosTransform> parse_transforms(std::string_view text, Span span, ParseContext& context) {
  std::vector<BosTransform> out;
  for (const auto piece : split_spans(text, span, ',', true)) {
    BosTransform transform;
    transform.span = piece;
    const auto body = slice(text, piece);
    const auto open = body.find('(');
    if (body.empty()) continue;
    if (open == std::string_view::npos || body.back() != ')') {
      transform.name = std::string(body);
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "malformed_transform",
                     "'" + transform.name + "' is not name(values)");
      out.push_back(std::move(transform));
      continue;
    }
    transform.name = std::string(trim(body.substr(0, open)));
    transform.args = std::string(body.substr(open + 1, body.size() - open - 2));
    const bool flags = iequals(transform.name, "flags") || iequals(transform.name, "flagsC");
    bool numeric = true;
    std::size_t components = 0;
    for (const auto part : split_spans(transform.args, {0, transform.args.size()}, ',', false)) {
      ++components;
      const auto part_text = slice(transform.args, part);
      if (flags) {
        const auto digits = part_text.starts_with("0x") || part_text.starts_with("0X") ? part_text.substr(2) : part_text;
        const auto hex = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; };
        if (digits.empty() || !std::all_of(digits.begin(), digits.end(), hex)) numeric = false;
        continue;
      }
      const auto slash = part_text.find('/');
      const auto take = [&](std::string_view number) {
        if (const auto value = parse_number(number)) transform.values.push_back(*value);
        else numeric = false;
      };
      if (slash == std::string_view::npos) {
        take(part_text);
      } else {
        take(part_text.substr(0, slash));
        take(part_text.substr(slash + 1));
      }
    }
    transform.well_formed = numeric;
    if (!numeric) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, flags ? "bad_flag" : "bad_number",
                     flags ? "'" + transform.name + "' takes hexadecimal record flag values"
                           : "'" + transform.name + "' has a value that is not a number or a/b range");
    }
    if (!flags && !in_list(k_bos_transform_names, transform.name)) {
      add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::warning, "unknown_transform",
                     "'" + transform.name + "' is not pos, rot, scale or flags (with A, R or C suffix)");
    } else if (numeric && !flags) {
      const std::size_t expected = transform.name.starts_with("scale") ? 1 : 3;
      if (components != expected) {
        add_diagnostic(*context.diagnostics, context.line_number, piece, Severity::error, "transform_arity",
                       "'" + transform.name + "' takes " + std::to_string(expected) + " value(s), found " +
                           std::to_string(components));
      }
    }
    out.push_back(std::move(transform));
  }
  return out;
}

std::optional<BosChance> parse_chance(std::string_view text, Span span, ParseContext& context) {
  const auto body = slice(text, span);
  if (is_none_token(body)) return std::nullopt;
  BosChance chance;
  chance.span = span;
  chance.valid = false;
  if (body.size() > 6 && iequals(body.substr(0, 6), "chance")) {
    auto rest = body.substr(6);
    if (!rest.empty() && std::string_view("SRLsrl").find(rest.front()) != std::string_view::npos) {
      chance.mode = static_cast<char>(std::toupper(static_cast<unsigned char>(rest.front())));
      rest.remove_prefix(1);
    }
    if (rest.size() >= 2 && rest.front() == '(' && rest.back() == ')') {
      if (const auto value = parse_decimal(rest.substr(1, rest.size() - 2))) {
        chance.percent = *value;
        chance.valid = true;
      }
    }
  }
  if (!chance.valid) {
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "bad_chance",
                   "'" + std::string(body) + "' is not chance(N), chanceS(N), chanceR(N) or chanceL(N)");
  } else if (chance.percent < 0 || chance.percent > 100) {
    add_diagnostic(*context.diagnostics, context.line_number, span, Severity::error, "chance_range",
                   "chance must be 0 to 100");
  }
  return chance;
}

}  // namespace

void parse_bos_line(std::string_view text, Line& line, ParseContext& context) {
  const auto whole = trimmed_span(text, {0, text.size()});
  const auto trimmed = slice(text, whole);
  if (trimmed.front() == '[') {
    line.kind = LineKind::section;
    BosHeader header;
    const auto close = trimmed.find(']');
    if (close == std::string_view::npos) {
      add_diagnostic(*context.diagnostics, context.line_number, whole, Severity::error, "malformed_header",
                     "section header is missing ']'");
    }
    const auto inner_end = whole.begin + (close == std::string_view::npos ? trimmed.size() : close);
    const Span inner{whole.begin + 1, inner_end};
    const auto bar = text.substr(0, inner.end).find('|', inner.begin);
    header.name_span = trimmed_span(text, {inner.begin, bar == std::string_view::npos ? inner.end : bar});
    header.name = std::string(slice(text, header.name_span));
    std::string_view canonical;
    if (iequals(header.name, "Forms")) {
      header.section = BosSection::forms;
      canonical = "Forms";
    } else if (iequals(header.name, "References")) {
      header.section = BosSection::references;
      canonical = "References";
    } else if (iequals(header.name, "Transforms")) {
      header.section = BosSection::transforms;
      canonical = "Transforms";
    } else if (iequals(header.name, "Properties")) {
      header.section = BosSection::transforms;
      canonical = "Properties";
    } else {
      add_diagnostic(*context.diagnostics, context.line_number, header.name_span, Severity::info, "unknown_section",
                     "section '" + header.name + "' is not Forms, References, Transforms or Properties; its lines are not validated");
    }
    if (!canonical.empty() && header.name != canonical) {
      add_diagnostic(*context.diagnostics, context.line_number, header.name_span, Severity::warning, "section_case",
                     "section names are matched exactly; write '" + std::string(canonical) + "'");
    }
    context.bos_filters.clear();
    context.bos_conditions.clear();
    if (bar != std::string_view::npos) {
      for (const auto span : split_spans(text, {bar + 1, inner.end}, ',', false)) {
        header.filters.push_back(parse_spid_filter_ref(text, span, false));
        context.bos_conditions.push_back(header.filters.back());
        context.bos_filters.push_back((header.filters.back().negated ? "-" : "") + header.filters.back().text);
      }
    }
    context.bos_section = header.section;
    context.bos_has_header = true;
    line.parsed = std::move(header);
    return;
  }

  line.kind = LineKind::entry;
  BosEntry entry;
  entry.section = context.bos_section;
  entry.filters = context.bos_filters;
  entry.conditions = context.bos_conditions;
  if (!context.bos_has_header) {
    add_diagnostic(*context.diagnostics, context.line_number, whole, Severity::warning, "entry_outside_section",
                   "entry appears before any [Forms], [References], [Transforms] or [Properties] header");
  }
  entry.field_spans = split_spans(text, whole, '|', false);
  entry.field_count = entry.field_spans.size();
  const bool transforms_only = entry.section == BosSection::transforms;
  const bool known = entry.section != BosSection::unknown;
  const std::size_t transform_index = transforms_only ? 1 : 2;
  const std::size_t chance_index = transforms_only ? 2 : 3;
  const std::size_t max_fields = transforms_only ? 3 : 4;
  const auto span_of = [&](std::size_t index) { return index < entry.field_spans.size() ? entry.field_spans[index] : whole; };

  entry.original = parse_form_ref(text, span_of(0));
  if (known) {
    if (entry.original.kind == FormRefKind::none) {
      add_diagnostic(*context.diagnostics, context.line_number, span_of(0), Severity::error, "missing_original",
                     "the first field must name the original object");
    }
    if (entry.field_count < 2) {
      add_diagnostic(*context.diagnostics, context.line_number, whole, Severity::error, "missing_field",
                     transforms_only ? "a [Transforms] line needs original|transformOverrides"
                                     : "a swap line needs original|swapBase");
    }
    if (entry.field_count > max_fields) {
      add_diagnostic(*context.diagnostics, context.line_number, span_of(max_fields), Severity::info, "extra_fields",
                     "fields after the documented ones are not validated");
    }
  }
  if (known && !transforms_only && entry.field_count > 1) {
    for (const auto span : split_spans(text, span_of(1), ',', false)) {
      if (span.begin != span.end) entry.swaps.push_back(parse_form_ref(text, span));
    }
    if (entry.swaps.empty()) {
      add_diagnostic(*context.diagnostics, context.line_number, span_of(1), Severity::error, "missing_swap",
                     "the swap object field is empty");
    }
  }
  if (known && entry.field_count > transform_index && !is_none_token(slice(text, span_of(transform_index)))) {
    entry.transforms_none = false;
    entry.transforms = parse_transforms(text, span_of(transform_index), context);
  }
  if (known && entry.field_count > chance_index) entry.chance = parse_chance(text, span_of(chance_index), context);
  for (const auto& swap : entry.swaps) {
    if (swap.kind == FormRefKind::malformed) {
      add_diagnostic(*context.diagnostics, context.line_number, swap.span, Severity::error, "malformed_form",
                     "'" + swap.text + "' is not 0xID, 0xID~Plugin.esp or an EditorID");
    }
  }
  if (entry.original.kind == FormRefKind::malformed) {
    add_diagnostic(*context.diagnostics, context.line_number, entry.original.span, Severity::error, "malformed_form",
                   "'" + entry.original.text + "' is not 0xID, 0xID~Plugin.esp or an EditorID");
  }
  line.parsed = std::move(entry);
}

}  // namespace fo4::patchers::detail
