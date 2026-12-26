#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum radicle_combat_reaction {
  RADICLE_COMBAT_REACTION_NEUTRAL = 0,
  RADICLE_COMBAT_REACTION_ENEMY = 1,
  RADICLE_COMBAT_REACTION_ALLY = 2,
  RADICLE_COMBAT_REACTION_FRIENDLY = 3,
  RADICLE_COMBAT_REACTION_UNKNOWN = 4
} radicle_combat_reaction;

typedef enum radicle_level_reason {
  RADICLE_LEVEL_REASON_FIXED = 0,
  RADICLE_LEVEL_REASON_LEVEL_MULT_UNPROVEN = 1,
  RADICLE_LEVEL_REASON_TEMPLATE_STATS_UNPROVEN = 2,
  RADICLE_LEVEL_REASON_XLCM_UNPROVEN = 3,
  RADICLE_LEVEL_REASON_ZONE_UNPROVEN = 4
} radicle_level_reason;

typedef enum radicle_reaction_reason {
  RADICLE_REACTION_REASON_RELATION = 0,
  RADICLE_REACTION_REASON_NO_RELATION = 1,
  RADICLE_REACTION_REASON_CONFLICT = 2
} radicle_reaction_reason;

typedef enum radicle_av_evidence {
  RADICLE_AV_EVIDENCE_RECORD_STORED = 0,
  RADICLE_AV_EVIDENCE_UNPROVEN = 1
} radicle_av_evidence;

typedef enum radicle_av_source {
  RADICLE_AV_SOURCE_NONE = 0,
  RADICLE_AV_SOURCE_CALCULATED_HEALTH = 1,
  RADICLE_AV_SOURCE_STORED_PROPERTY = 3,
  RADICLE_AV_SOURCE_CALCULATED_ACTION_POINTS = 2,
  RADICLE_AV_SOURCE_SUM_OF_RECORDS = 4
} radicle_av_source;

typedef enum radicle_combat_style_source {
  RADICLE_COMBAT_STYLE_SOURCE_OWN_RECORD = 0,
  RADICLE_COMBAT_STYLE_SOURCE_ABSENT_FALLBACK_UNPROVEN = 1
} radicle_combat_style_source;

typedef struct radicle_npc_faction_membership {
  radicle_form_key faction;
  int32_t rank;
} radicle_npc_faction_membership;

typedef struct radicle_npc_perk_rank {
  radicle_form_key perk;
  uint32_t rank;
} radicle_npc_perk_rank;

/* Constraint: owner, global_or_rank and condition require has_extra (COED) to be 1, and owner requires has_owner to be 1. */
typedef struct radicle_npc_inventory_item {
  radicle_form_key item;
  int32_t count;
  uint8_t has_extra;
  uint8_t has_owner;
  radicle_form_key owner;
  uint32_t global_or_rank;
  float condition;
} radicle_npc_inventory_item;

/* Constraint: free with radicle_npc_inventory_free. */
typedef struct radicle_npc_inventory {
  radicle_npc_inventory_item* items;
  size_t item_count;
  void* internal;
} radicle_npc_inventory;

typedef struct radicle_npc_ai_data {
  uint8_t aggression;
  uint8_t confidence;
  uint8_t energy_level;
  uint8_t morality;
  uint8_t mood;
  uint8_t assistance;
} radicle_npc_ai_data;

typedef struct radicle_npc_gameplay {
  radicle_form_key npc;
  uint32_t configuration_flags;
  uint32_t level_raw;
  uint32_t calc_min_level;
  uint32_t calc_max_level;
  uint32_t template_flags;
  uint8_t level_is_multiplier;
  uint8_t has_race;
  radicle_form_key race;
  uint8_t has_class;
  radicle_form_key class_form;
  uint8_t has_combat_style;
  radicle_form_key combat_style;
  uint8_t has_crime_faction;
  radicle_form_key crime_faction;
  uint8_t has_template;
  radicle_form_key template_base;
  radicle_form_key* template_chain;
  size_t template_chain_count;
  radicle_form_key* spells;
  size_t spell_count;
  radicle_npc_faction_membership* factions;
  size_t faction_count;
  radicle_npc_perk_rank* perks;
  size_t perk_count;
  uint8_t has_ai_data;
  radicle_npc_ai_data ai;
  uint8_t has_calculated_stats;
  uint32_t calculated_health;
  uint32_t calculated_action_points;
  const char* const* stubs;
  size_t stub_count;
  void* internal;
} radicle_npc_gameplay;

/* Constraint: the slot number is the ACBS template flag bit and the TPTA link index (docs/NPCS.md). */
typedef enum radicle_npc_template_slot {
  RADICLE_NPC_TEMPLATE_TRAITS = 0,
  RADICLE_NPC_TEMPLATE_STATS = 1,
  RADICLE_NPC_TEMPLATE_FACTIONS = 2,
  RADICLE_NPC_TEMPLATE_SPELL_LIST = 3,
  RADICLE_NPC_TEMPLATE_AI_DATA = 4,
  RADICLE_NPC_TEMPLATE_AI_PACKAGES = 5,
  RADICLE_NPC_TEMPLATE_MODEL_ANIMATION = 6,
  RADICLE_NPC_TEMPLATE_BASE_DATA = 7,
  RADICLE_NPC_TEMPLATE_INVENTORY = 8,
  RADICLE_NPC_TEMPLATE_SCRIPT = 9,
  RADICLE_NPC_TEMPLATE_DEF_PACK_LIST = 10,
  RADICLE_NPC_TEMPLATE_ATTACK_DATA = 11,
  RADICLE_NPC_TEMPLATE_KEYWORDS = 12
} radicle_npc_template_slot;

/* Constraint: OWN and TEMPLATE_NPC are resolved; every other reason means the chain stopped at source and the engine must treat the slot as undecided. */
typedef enum radicle_npc_template_reason {
  RADICLE_NPC_TEMPLATE_REASON_OWN = 0,
  RADICLE_NPC_TEMPLATE_REASON_TEMPLATE_NPC = 1,
  RADICLE_NPC_TEMPLATE_REASON_NO_LINK = 2,
  RADICLE_NPC_TEMPLATE_REASON_NOT_FOUND = 3,
  RADICLE_NPC_TEMPLATE_REASON_UNDECODABLE = 4,
  RADICLE_NPC_TEMPLATE_REASON_NOT_NPC = 5,
  RADICLE_NPC_TEMPLATE_REASON_LEVELED_LIST = 6,
  RADICLE_NPC_TEMPLATE_REASON_TOO_DEEP = 7
} radicle_npc_template_reason;

typedef struct radicle_npc_template_source {
  radicle_form_key source;
  radicle_npc_template_reason reason;
  uint32_t hops;
  uint8_t has_blocker;
  radicle_form_key blocker;
} radicle_npc_template_source;

typedef enum radicle_glob_reason {
  RADICLE_GLOB_REASON_OK = 0,
  RADICLE_GLOB_REASON_NOT_GLOB = 1,
  RADICLE_GLOB_REASON_NOT_CONSTANT = 2,
  RADICLE_GLOB_REASON_NO_VALUE = 3
} radicle_glob_reason;

typedef struct radicle_actor_level {
  uint32_t level;
  uint32_t raw_level;
  radicle_level_reason reason;
  uint32_t zone_level;
} radicle_actor_level;

typedef struct radicle_faction_reaction_result {
  radicle_combat_reaction reaction;
  radicle_reaction_reason reason;
  uint8_t has_decider;
  radicle_form_key decider_actor_faction;
  radicle_form_key decider_target_faction;
} radicle_faction_reaction_result;

typedef struct radicle_actor_value_base_result {
  int32_t base;
  radicle_av_source source;
  radicle_av_evidence evidence;
} radicle_actor_value_base_result;

typedef struct radicle_actor_value_base_ex_result {
  float base;
  radicle_av_source source;
  radicle_av_evidence evidence;
} radicle_actor_value_base_ex_result;

typedef struct radicle_combat_profile {
  radicle_form_key npc;
  uint8_t has_style;
  radicle_form_key style;
  radicle_combat_style_source source;
} radicle_combat_profile;

typedef struct radicle_crime_rules {
  radicle_form_key faction;
  uint8_t has_crime_values;
  uint8_t arrest;
  uint8_t attack_on_sight;
  uint16_t murder;
  uint16_t assault;
  uint16_t trespass;
  uint16_t pickpocket;
  uint16_t unknown;
  uint8_t has_steal_multiplier;
  float steal_multiplier;
  uint8_t has_escape;
  uint16_t escape;
  uint8_t has_werewolf;
  uint16_t werewolf;
  uint8_t has_shared_crime_list;
  radicle_form_key shared_crime_list;
} radicle_crime_rules;

RADICLE_API radicle_status radicle_npc_gameplay_decode(const radicle_env* env,
                                                       const radicle_record* npc,
                                                       radicle_npc_gameplay** out_gameplay);
RADICLE_API void radicle_npc_gameplay_free(radicle_npc_gameplay* gameplay);

/* Constraint: the NPC_ own CNTO rows only; a list item is returned as its key and must be resolved with radicle_leveled_pick_count. */
RADICLE_API radicle_status radicle_npc_inventory_decode(const radicle_env* env,
                                                        const radicle_record* npc,
                                                        radicle_npc_inventory** out_inventory);
RADICLE_API void radicle_npc_inventory_free(radicle_npc_inventory* inventory);

RADICLE_API radicle_status radicle_actor_level_for_spawn(const radicle_env* env,
                                                         const radicle_record* npc,
                                                         uint32_t player_level,
                                                         int32_t level_modifier,
                                                         const radicle_form_key* encounter_zone,
                                                         radicle_actor_level* out);
RADICLE_API radicle_status radicle_encounter_zone_level(const radicle_env* env,
                                                        const radicle_form_key* encounter_zone,
                                                        uint32_t player_level,
                                                        uint32_t* out_level,
                                                        uint8_t* out_proven);

RADICLE_API radicle_status radicle_faction_reaction(const radicle_env* env,
                                                    const radicle_form_key* actor_factions,
                                                    size_t actor_faction_count,
                                                    const radicle_form_key* target_factions,
                                                    size_t target_faction_count,
                                                    radicle_faction_reaction_result* out);

RADICLE_API radicle_status radicle_actor_value_base(const radicle_env* env,
                                                    const radicle_record* npc,
                                                    radicle_form_key avif,
                                                    radicle_actor_value_base_result* out);

RADICLE_API radicle_status radicle_actor_value_base_ex(const radicle_env* env,
                                                       const radicle_record* npc,
                                                       radicle_form_key avif,
                                                       radicle_actor_value_base_ex_result* out);

RADICLE_API radicle_status radicle_combat_profile_decode(const radicle_env* env,
                                                         const radicle_record* npc,
                                                         radicle_combat_profile* out);

RADICLE_API radicle_status radicle_crime_rules_decode(const radicle_env* env,
                                                      const radicle_record* faction,
                                                      radicle_crime_rules* out);

RADICLE_API radicle_status radicle_ownership_check(const radicle_env* env,
                                                   radicle_form_key owner,
                                                   radicle_form_key actor,
                                                   const radicle_npc_faction_membership* actor_factions,
                                                   size_t actor_faction_count,
                                                   int32_t required_rank,
                                                   uint8_t* allowed);

/* Constraint: source is the NPC_ whose own data applies for the slot (read PKID, DPLT, RNAM, SNAM or KWDA from it); blocker is the link the walk could not follow (an LVLN is reported, never picked from). */
RADICLE_API radicle_status radicle_npc_template_source_resolve(const radicle_env* env,
                                                               const radicle_record* npc,
                                                               uint32_t slot,
                                                               radicle_npc_template_source* out);

/* Constraint: a slot whose ACBS template flag is clear on npc stays npc (OWN); a set flag ignores npc's own TPLT and TPTA links and follows legendary, the NPC_ picked from its LTPT list, whose own templates count from hops 1; a legendary that is not a live decodable NPC_ is returned as the blocker with the reason. */
RADICLE_API radicle_status radicle_npc_legendary_template_source_resolve(const radicle_env* env,
                                                                         const radicle_record* npc,
                                                                         uint32_t slot,
                                                                         radicle_form_key legendary,
                                                                         radicle_npc_template_source* out);

/* Constraint: keys are PKID entries of the AI Packages template source, then LNAM entries of the FLST named by DPLT on the Def Pack List template source, in stored order with null links dropped and no deduplication; a malformed PKID or LNAM or an undecodable FLST is PARSE_ERROR; out_reason is the first slot whose chain stopped (AI packages first), and a reason other than OWN or TEMPLATE_NPC means the list is undecided with *out_keys null; release with radicle_free_form_keys. */
RADICLE_API radicle_status radicle_npc_package_list(const radicle_env* env,
                                                    const radicle_record* npc,
                                                    radicle_form_key** out_keys,
                                                    size_t* out_count,
                                                    radicle_npc_template_source* out_reason);

/* Constraint: *out_value is set only when *out_reason is OK; the Constant record flag (0x40) is required only when constant_only is non-zero; a record that is not a GLOB reports NOT_GLOB with status OK. */
RADICLE_API radicle_status radicle_glob_value(const radicle_env* env,
                                              const radicle_record* glob,
                                              uint8_t constant_only,
                                              double* out_value,
                                              radicle_glob_reason* out_reason);

/* Constraint: the NPC_ own VTCK wins, else TPLT is followed regardless of ACBS template flags and TPTA; OWN or TEMPLATE_NPC in out_reason means *out_voice is set (out_reason->source carries it), any other reason leaves *out_voice zeroed and the walk stopped at out_reason->source. */
RADICLE_API radicle_status radicle_npc_voice_type(const radicle_env* env,
                                                  const radicle_record* npc,
                                                  radicle_form_key* out_voice,
                                                  radicle_npc_template_source* out_reason);

/* Constraint: flags bits are 0x01 NeverResets, 0x02 MatchPCBelowMin, 0x04 DisableCombatBoundary, 0x08 Workshop. Plain struct, nothing to free. */
typedef struct radicle_encounter_zone {
  radicle_form_key zone;
  uint8_t has_owner;
  radicle_form_key owner;
  uint8_t has_location;
  radicle_form_key location;
  int8_t rank;
  int8_t min_level;
  uint8_t flags;
  int8_t max_level;
  uint8_t never_resets;
  uint8_t match_pc_below_min;
  uint8_t disable_combat_boundary;
  uint8_t is_workshop;
} radicle_encounter_zone;

/* Constraint: TRNS DATA layout (position, rotation, scale, and optional zoom_min/zoom_max). Plain struct, nothing to free. */
typedef struct radicle_transform_record {
  radicle_form_key form;
  float position_x;
  float position_y;
  float position_z;
  float rotation_x;
  float rotation_y;
  float rotation_z;
  float scale;
  uint8_t has_zoom_min;
  float zoom_min;
  uint8_t has_zoom_max;
  float zoom_max;
} radicle_transform_record;

/* Constraint: typed stealth, companion, survival, and AI aggro/mood view for an NPC_ record. Plain struct, nothing to free. */
typedef struct radicle_npc_ai_behavior {
  radicle_form_key npc;
  uint32_t configuration_flags;
  int16_t disposition_base;
  uint16_t bleedout_override;
  uint8_t affects_stealth_meter;
  uint8_t essential;
  uint8_t unique;
  uint8_t protected_actor;
  uint8_t player_protected;
  uint8_t invulnerable;
  uint8_t disable_non_combat_regen;
  uint8_t doesnt_bleed;
  uint8_t no_bleedout_recovery;
  uint8_t disable_combat;
  uint8_t has_ai_data;
  uint8_t aggression;
  uint8_t confidence;
  uint8_t energy_level;
  uint8_t morality;
  uint8_t mood;
  uint8_t assistance;
  uint8_t aggro_radius_behavior;
  uint8_t aggro_unknown;
  uint32_t warn_radius;
  uint32_t warn_attack_radius;
  uint32_t attack_radius;
  uint8_t has_no_slow_approach;
  uint8_t no_slow_approach;
  uint8_t has_preview_transform;
  radicle_form_key preview_transform;
} radicle_npc_ai_behavior;

RADICLE_API radicle_status radicle_encounter_zone_decode(const radicle_env* env,
                                                         const radicle_record* eczn,
                                                         radicle_encounter_zone* out_zone);

RADICLE_API radicle_status radicle_transform_decode(const radicle_env* env,
                                                    const radicle_record* trns,
                                                    radicle_transform_record* out_transform);

RADICLE_API radicle_status radicle_npc_ai_behavior_decode(const radicle_env* env,
                                                          const radicle_record* npc,
                                                          radicle_npc_ai_behavior* out_behavior);

/* Constraint: record must be an AVIF; release with radicle_actor_value_info_free. */
typedef struct radicle_actor_value_info {
  radicle_form_key form_key;
  radicle_name_kind full_name_kind;
  const char* full_name;
  uint32_t full_name_string_id;
  radicle_name_kind description_kind;
  const char* description;
  uint32_t description_string_id;
  const char* abbreviation;
  int32_t has_flags;
  uint32_t flags;
  int32_t has_av_type;
  uint32_t av_type;
  int32_t has_default_value;
  float default_value;
  const char* const* enum_names;
  size_t enum_name_count;
  void* internal;
} radicle_actor_value_info;

typedef enum radicle_companion_affinity_tier {
  RADICLE_COMPANION_AFFINITY_HATED = 0,
  RADICLE_COMPANION_AFFINITY_DISLIKED = 1,
  RADICLE_COMPANION_AFFINITY_NEUTRAL = 2,
  RADICLE_COMPANION_AFFINITY_LIKED = 3,
  RADICLE_COMPANION_AFFINITY_ADMIRED = 4,
  RADICLE_COMPANION_AFFINITY_IDOLIZED = 5,
  RADICLE_COMPANION_AFFINITY_INFATUATED = 6
} radicle_companion_affinity_tier;

/* Constraint: decoded from environment GMSTs with Fallout 4 defaults; plain struct, nothing to free. */
typedef struct radicle_companion_affinity_config {
  float threshold_hated;
  float threshold_disliked;
  float threshold_neutral;
  float threshold_liked;
  float threshold_admired;
  float threshold_idolized;
  float threshold_infatuated;
  float event_size_small;
  float event_size_medium;
  float event_size_large;
  float event_size_huge;
  float event_cooldown_hours;
  float command_max_distance;
  uint32_t gmst_override_mask;
} radicle_companion_affinity_config;

typedef struct radicle_companion_av_prop {
  radicle_form_key actor_value;
  float value;
} radicle_companion_av_prop;

/* Constraint: record must be an NPC_; release with radicle_npc_companion_metadata_free. */
typedef struct radicle_npc_companion_metadata {
  radicle_form_key npc;
  uint32_t acbs_flags;
  int16_t disposition_base;
  uint16_t bleedout_override;
  uint8_t essential;
  uint8_t protected_actor;
  uint8_t unique;
  uint8_t invulnerable;
  uint8_t doesnt_bleed;
  uint8_t no_bleedout_recovery;
  uint8_t is_ghost;
  uint8_t is_companion_candidate;
  radicle_form_key voice_type;
  radicle_form_key class_form;
  radicle_form_key default_outfit;
  radicle_form_key sleep_outfit;
  radicle_form_key spectator_override_list;
  radicle_form_key observe_dead_override_list;
  radicle_form_key guard_warn_override_list;
  radicle_form_key combat_override_list;
  const radicle_form_key* packages;
  size_t package_count;
  const radicle_form_key* keywords;
  size_t keyword_count;
  const radicle_npc_faction_membership* factions;
  size_t faction_count;
  const radicle_companion_av_prop* properties;
  size_t property_count;
  void* internal;
} radicle_npc_companion_metadata;

RADICLE_API radicle_status radicle_actor_value_info_decode(
    const radicle_env* env,
    const radicle_record* record,
    const radicle_actor_value_info** out_info);
RADICLE_API void radicle_actor_value_info_free(const radicle_actor_value_info* info);

RADICLE_API radicle_status radicle_companion_affinity_config_decode(
    const radicle_env* env,
    radicle_companion_affinity_config* out_config);

RADICLE_API radicle_status radicle_companion_affinity_classify(
    float affinity,
    const radicle_companion_affinity_config* config,
    radicle_companion_affinity_tier* out_tier);

RADICLE_API radicle_status radicle_npc_companion_metadata_decode(
    const radicle_env* env,
    const radicle_record* npc,
    const radicle_npc_companion_metadata** out_meta);
RADICLE_API void radicle_npc_companion_metadata_free(
    const radicle_npc_companion_metadata* meta);

/* Constraint: VATS GMST curves and parameters decoded from environment with Fallout 4 defaults; plain struct, nothing to free. */
typedef struct radicle_vats_config {
  float min_chance;
  float max_chance;
  float target_select_cam_time;
  float cam_zoom_in_time;
  float menu_time_scale;
  float playback_time_scale;
  float max_engage_distance;
  float base_ap_cost;
  float melee_ap_mult;
  float distance_factor;
  float perception_bonus;
  float crit_meter_max;
  float crit_meter_fill_base;
  float crit_meter_fill_luck_mult;
  float crit_damage_mult;
  float vats_damage_mult;
  float player_damage_mult;
  float stranger_chance;
  uint32_t gmst_override_mask;
} radicle_vats_config;

/* Constraint: NPC grenade-throw GMSTs from the environment, else the Fallout4.exe 1.11.240 static defaults; plain struct, nothing to free. */
typedef struct radicle_combat_grenade_config {
  float throw_chance_min;
  float throw_chance_max;
  float throw_delay;
  float throw_group_delay;
  float throw_minimum_range;
  float throw_unreachable_delay;
  float inventory_equip_range;
  uint32_t gmst_override_mask;
} radicle_combat_grenade_config;

typedef struct radicle_vats_body_part {
  radicle_name_kind name_kind;
  const char* name;
  uint32_t name_string_id;
  const char* part_node;
  const char* vats_target;
  uint8_t has_data;
  float damage_mult;
  uint8_t flags;
  uint8_t part_type;
  uint8_t health_percent;
  uint8_t to_hit_chance;
  uint8_t explodable_explosion_chance;
  uint8_t non_lethal_dismemberment_chance;
  uint8_t geometry_segment_index;
  uint8_t severable;
  uint8_t hit_reaction;
  uint8_t explodable;
  uint8_t on_cripple;
  uint8_t is_vats_targetable;
  radicle_form_key actor_value;
} radicle_vats_body_part;

/* Constraint: record must be a BPTD; release with radicle_vats_body_parts_free. */
typedef struct radicle_vats_body_part_list {
  radicle_form_key bptd;
  const radicle_vats_body_part* parts;
  size_t part_count;
  void* internal;
} radicle_vats_body_part_list;

RADICLE_API radicle_status radicle_vats_config_decode(
    const radicle_env* env,
    radicle_vats_config* out_config);

RADICLE_API radicle_status radicle_combat_grenade_config_decode(
    const radicle_env* env,
    radicle_combat_grenade_config* out_config);

RADICLE_API radicle_status radicle_vats_compute_hit_chance(
    const radicle_vats_config* config,
    float weapon_range,
    float distance,
    float body_part_to_hit_percent,
    int32_t perception,
    float accuracy_mult,
    float* out_chance);

RADICLE_API radicle_status radicle_vats_compute_ap_cost(
    const radicle_vats_config* config,
    float weapon_ap_cost,
    float agility_mult,
    uint8_t is_melee,
    float* out_ap_cost);

RADICLE_API radicle_status radicle_vats_compute_crit_fill(
    const radicle_vats_config* config,
    int32_t luck,
    float crit_mult,
    float* out_crit_fill);

RADICLE_API radicle_status radicle_vats_compute_limb_damage(
    const radicle_vats_config* config,
    float base_damage,
    float limb_damage_mult,
    uint8_t is_critical,
    float extra_crit_mult,
    float* out_damage);

RADICLE_API radicle_status radicle_vats_body_parts_decode(
    const radicle_env* env,
    const radicle_record* bptd,
    const radicle_vats_body_part_list** out_list);
RADICLE_API void radicle_vats_body_parts_free(
    const radicle_vats_body_part_list* list);
typedef struct radicle_combat_sneak_tuning {
  float sneak_attack_mult;
  float sneak_ranged_attack_mult;
  float sneak_melee_attack_mult;
  float sneak_unarmed_attack_mult;
  float sneak_critical_mult;
  float sneak_distance_attenuation_exp;
  float bash_reach;
  float bash_power_attack_mult;
  float block_h2h_mult;
  float block_max;
  float block_skill_base;
  float stagger_attack_mult;
  float stagger_block_mult;
  float stagger_max_duration;
  uint32_t present_mask;
  uint32_t gmst_found_count;
} radicle_combat_sneak_tuning;

typedef struct radicle_survival_tuning {
  float player_damage_mult;
  float enemy_damage_mult;
  float no_fast_travel;
  float ammo_weight_enabled;
  float disease_enabled;
  float sustenance_enabled;
  float hunger_level;
  float thirst_level;
  float fatigue_level;
  float adrenaline_kills;
  float adrenaline_max_rank;
  float hunger_check_hours;
  float thirst_check_hours;
  float fatigue_check_hours;
  uint32_t present_mask;
  uint32_t globals_found_count;
} radicle_survival_tuning;

typedef struct radicle_spell_disease_info {
  radicle_form_key spell;
  uint32_t base_cost;
  uint32_t spit_flags;
  uint32_t spell_type;
  uint32_t cast_type;
  uint32_t target_type;
  float charge_time;
  float cast_duration;
  float range;
  uint32_t effect_count;
  uint8_t is_disease;
  uint8_t is_addiction;
  uint8_t is_sustenance_effect;
  uint8_t is_adrenaline;
} radicle_spell_disease_info;

typedef struct radicle_consumable_survival_info {
  radicle_form_key consumable;
  int32_t value;
  float weight;
  uint32_t enit_flags;
  float addiction_chance;
  uint8_t has_addiction;
  radicle_form_key addiction;
  uint8_t has_use_sound;
  radicle_form_key use_sound;
  uint32_t effect_count;
  uint8_t is_food;
  uint8_t is_drink;
  uint8_t is_medicine;
  uint8_t is_poison;
  uint8_t is_caffeinated;
  uint8_t is_disease_cure;
  uint8_t is_herbal;
} radicle_consumable_survival_info;

typedef enum radicle_power_armor_slot {
  RADICLE_POWER_ARMOR_SLOT_NONE = 0,
  RADICLE_POWER_ARMOR_SLOT_HELMET = 1,
  RADICLE_POWER_ARMOR_SLOT_TORSO = 2,
  RADICLE_POWER_ARMOR_SLOT_LEFT_ARM = 3,
  RADICLE_POWER_ARMOR_SLOT_RIGHT_ARM = 4,
  RADICLE_POWER_ARMOR_SLOT_LEFT_LEG = 5,
  RADICLE_POWER_ARMOR_SLOT_RIGHT_LEG = 6,
  RADICLE_POWER_ARMOR_SLOT_FRAME = 7
} radicle_power_armor_slot;

typedef struct radicle_power_armor_race_info {
  radicle_form_key race;
  uint8_t is_power_armor_race;
  uint8_t has_fusion_core_slot;
  uint32_t race_flags;
  uint32_t keyword_count;
} radicle_power_armor_race_info;

typedef struct radicle_power_armor_piece_info {
  radicle_form_key armor;
  uint8_t is_power_armor;
  uint8_t is_frame;
  radicle_power_armor_slot slot;
  uint32_t biped_flags;
  uint32_t health;
  uint32_t armor_rating;
  uint32_t value;
  float weight;
  uint8_t has_race;
  radicle_form_key race;
  uint32_t keyword_count;
} radicle_power_armor_piece_info;

typedef enum radicle_dlc_settlement_pack {
  RADICLE_DLC_PACK_NONE = 0,
  RADICLE_DLC_PACK_BASE_WORKSHOP = 1,
  RADICLE_DLC_PACK_AUTOMATRON = 2,
  RADICLE_DLC_PACK_WASTELAND_WORKSHOP = 3,
  RADICLE_DLC_PACK_FAR_HARBOR = 4,
  RADICLE_DLC_PACK_CONTRAPTIONS = 5,
  RADICLE_DLC_PACK_VAULT_TEC = 6,
  RADICLE_DLC_PACK_NUKA_WORLD = 7
} radicle_dlc_settlement_pack;

typedef enum radicle_dlc_settlement_category {
  RADICLE_DLC_CATEGORY_UNKNOWN = 0,
  RADICLE_DLC_CATEGORY_ROBOT_BENCH = 1,
  RADICLE_DLC_CATEGORY_ROBOT_MOD = 2,
  RADICLE_DLC_CATEGORY_CAGE = 3,
  RADICLE_DLC_CATEGORY_ARENA = 4,
  RADICLE_DLC_CATEGORY_CONVEYOR = 5,
  RADICLE_DLC_CATEGORY_LOGIC_GATE = 6,
  RADICLE_DLC_CATEGORY_MANUFACTURING_BUILDER = 7,
  RADICLE_DLC_CATEGORY_VAULT_STRUCTURE = 8,
  RADICLE_DLC_CATEGORY_VAULT_EXPERIMENT = 9,
  RADICLE_DLC_CATEGORY_RAIDER_OUTPOST = 10,
  RADICLE_DLC_CATEGORY_NUKA_ARCADE = 11,
  RADICLE_DLC_CATEGORY_WORKSHOP_GENERAL = 12
} radicle_dlc_settlement_category;

typedef struct radicle_dlc_settlement_classification {
  radicle_form_key record;
  radicle_dlc_settlement_pack pack;
  radicle_dlc_settlement_category category;
  uint8_t has_workbench_keyword;
  radicle_form_key workbench_keyword;
  uint8_t has_created_object;
  radicle_form_key created_object;
  uint16_t created_count;
  uint32_t component_count;
  uint32_t keyword_count;
  uint8_t is_powered;
} radicle_dlc_settlement_classification;

RADICLE_API radicle_status radicle_combat_sneak_tuning_decode(const radicle_env* env,
                                                              radicle_combat_sneak_tuning* out);
RADICLE_API radicle_status radicle_survival_tuning_decode(const radicle_env* env,
                                                          radicle_survival_tuning* out);
RADICLE_API radicle_status radicle_spell_disease_info_decode(const radicle_env* env,
                                                             const radicle_record* spell,
                                                             radicle_spell_disease_info* out);
RADICLE_API radicle_status radicle_consumable_survival_info_decode(const radicle_env* env,
                                                                   const radicle_record* consumable,
                                                                   radicle_consumable_survival_info* out);
RADICLE_API radicle_status radicle_power_armor_race_decode(const radicle_env* env,
                                                           const radicle_record* race,
                                                           radicle_power_armor_race_info* out);
RADICLE_API radicle_status radicle_power_armor_piece_decode(const radicle_env* env,
                                                            const radicle_record* armor,
                                                            radicle_power_armor_piece_info* out);
RADICLE_API radicle_status radicle_dlc_settlement_classify(const radicle_env* env,
                                                           const radicle_record* record,
                                                           radicle_dlc_settlement_classification* out);

/* Constraint: barter GMST curve thresholds; plain struct, nothing to free. */
typedef struct radicle_barter_curve_config {
  float barter_max;
  float barter_min;
  float barter_buy_min;
  float barter_sell_max;
  float charisma_slope;
  uint32_t overridden_count;
} radicle_barter_curve_config;

typedef struct radicle_barter_price_quote {
  float buy_multiplier;
  float sell_multiplier;
  uint32_t buy_price;
  uint32_t sell_price;
} radicle_barter_price_quote;

/* Constraint: FACT or NPC_ vendor faction, buy/sell list, and merchant chest resolver; plain struct. */
typedef struct radicle_vendor_info {
  radicle_form_key source_record;
  uint8_t has_vendor_faction;
  radicle_form_key vendor_faction;
  uint8_t is_vendor;
  radicle_form_key buy_sell_list;
  radicle_form_key merchant_container_ref;
  radicle_form_key merchant_container_base;
  uint8_t has_hours;
  uint16_t start_hour;
  uint16_t end_hour;
  uint16_t radius;
  uint8_t only_buys_stolen;
  uint8_t not_buy_sell;
} radicle_vendor_info;

RADICLE_API radicle_status radicle_barter_curve_config_read(
    const radicle_env* env,
    radicle_barter_curve_config* out_config);

RADICLE_API radicle_status radicle_barter_evaluate_prices(
    const radicle_barter_curve_config* config,
    float base_value,
    float charisma,
    float buy_perk_mult,
    float sell_perk_mult,
    radicle_barter_price_quote* out_quote);

RADICLE_API radicle_status radicle_vendor_info_decode(const radicle_env* env,
                                                      const radicle_record* record,
                                                      radicle_vendor_info* out_info);
typedef enum radicle_game_setting_kind {
  RADICLE_GAME_SETTING_INT = 0,
  RADICLE_GAME_SETTING_FLOAT = 1,
  RADICLE_GAME_SETTING_BOOL = 2,
  RADICLE_GAME_SETTING_STRING = 3
} radicle_game_setting_kind;

typedef enum radicle_game_setting_source {
  RADICLE_GAME_SETTING_SOURCE_RECORD = 0,
  RADICLE_GAME_SETTING_SOURCE_ENGINE_DEFAULT = 1
} radicle_game_setting_source;

/* Constraint: for record settings, kind is determined by the first letter of editor_id (f=float, b=bool, s=string, else int); release with radicle_game_setting_free. */
/* Constraint: source ENGINE_DEFAULT means no GMST record exists and the value is the built-in default read from Fallout4.exe; record is empty and uint values above INT32_MAX wrap in int_value. */
typedef struct radicle_game_setting_info {
  radicle_form_key record;
  const char* editor_id;
  radicle_game_setting_kind kind;
  uint8_t has_data;
  int32_t int_value;
  float float_value;
  uint8_t bool_value;
  radicle_name_kind string_kind;
  const char* string_value;
  uint32_t string_id;
  void* internal;
  radicle_game_setting_source source;
} radicle_game_setting_info;

RADICLE_API radicle_status radicle_game_setting_decode(const radicle_env* env,
                                                       const radicle_record* record,
                                                       radicle_game_setting_info** out_info);
RADICLE_API radicle_status radicle_game_setting_lookup(const radicle_env* env,
                                                       const char* editor_id,
                                                       radicle_game_setting_info** out_info);
/* Falls back to the engine default in Fallout4.exe (the Data folder's parent) when no GMST record exists; NOT_FOUND when neither has the name. */
RADICLE_API radicle_status radicle_game_setting_lookup_or_default(const radicle_env* env,
                                                                  const char* editor_id,
                                                                  radicle_game_setting_info** out_info);
RADICLE_API void radicle_game_setting_free(radicle_game_setting_info* info);

#ifdef __cplusplus
}
#endif
