#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: radicle_npc_visual_part.source is 0 FaceGen head, 1 race or NPC_ skin, 2 default outfit, 3 object-template mesh. */
typedef struct radicle_npc_visual_part {
  const char* mesh_entry;
  uint32_t biped_slots;
  uint8_t source;
} radicle_npc_visual_part;

/* has_level 0 ignores level and uses 1; a set level must be 1..65535 and reserved must be zero. */
typedef struct radicle_npc_visual_options {
  uint8_t has_level;
  uint8_t reserved[3];
  uint32_t level;
  uint64_t seed;
} radicle_npc_visual_options;

/* Decoded views require radicle_npc_visual_free. Every pointer, array and string is owned by the view. */
typedef struct radicle_npc_visual {
  radicle_form_key npc;
  radicle_form_key race;
  uint8_t has_race;
  const char* race_editor_id;
  uint8_t female;
  uint8_t has_skin_tint;
  float skin_tint[4];
  const char* skeleton_hkx_entry;
  const radicle_npc_visual_part* parts;
  size_t part_count;
  const char* idle_clip_entry;
  const char* const* stubs;
  size_t stub_count;
  void* internal;
  /* Constraint: valid only for the options.level it was decoded with. */
  uint8_t seed_dependent;
} radicle_npc_visual;

/* An engine requires the level the actor spawns at. A record that is not an NPC_ reports RADICLE_STATUS_INVALID_ARGUMENT and a malformed NPC_ reports RADICLE_STATUS_PARSE_ERROR. A NULL options pointer requires the defaults (level 1, seed 0). has_level above 1, a non-zero reserved byte, or a set level outside 1..65535 reports RADICLE_STATUS_INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_npc_visual_decode_ex(const radicle_env* env,
                                                        const radicle_record* npc,
                                                        const radicle_npc_visual_options* options,
                                                        radicle_npc_visual** out_visual);
RADICLE_API void radicle_npc_visual_free(radicle_npc_visual* visual);

/* Decoded views require radicle_armor_addons_free. matched_slots includes addons without a model; slot conflicts between two ARMO are the caller's. */
typedef struct radicle_armor_addons {
  const radicle_npc_visual_part* parts;
  size_t part_count;
  uint32_t matched_slots;
  const char* const* stubs;
  size_t stub_count;
  void* internal;
} radicle_armor_addons;

/* female and first_person must be 0 or 1. A record that is not an ARMO, or an invalid race key, reports RADICLE_STATUS_INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_armor_addons_decode(const radicle_env* env,
                                                       const radicle_record* armor,
                                                       radicle_form_key race,
                                                       uint8_t female,
                                                       uint8_t first_person,
                                                       radicle_armor_addons** out_addons);
RADICLE_API void radicle_armor_addons_free(radicle_armor_addons* addons);

typedef struct radicle_armor_biped_slots {
  uint8_t has_bod2;
  uint8_t has_armor_type;
  uint8_t reserved[2];
  uint32_t first_person_flags;
  uint32_t armor_type;
} radicle_armor_biped_slots;

RADICLE_API radicle_status radicle_armor_biped_slots_decode(const radicle_env* env,
                                                            const radicle_record* armor,
                                                            radicle_armor_biped_slots* out_slots);

typedef struct radicle_color_form {
  radicle_form_key form_key;
  const char* editor_id;
  uint32_t flags;
  uint32_t raw_color;
  uint8_t rgba[4];
  float remapping_index;
} radicle_color_form;

typedef struct radicle_head_part_tri {
  uint32_t part_type;
  const char* mesh_entry;
} radicle_head_part_tri;

typedef struct radicle_head_part {
  radicle_form_key form_key;
  const char* editor_id;
  const char* model_entry;
  uint8_t flags;
  uint32_t part_type;
  uint8_t has_texture_set;
  radicle_form_key texture_set;
  uint8_t has_material_swap;
  radicle_form_key material_swap;
  uint8_t has_color;
  radicle_form_key color;
  uint8_t has_valid_races;
  radicle_form_key valid_races;
  const radicle_form_key* extra_parts;
  size_t extra_part_count;
  const radicle_head_part_tri* tri_parts;
  size_t tri_part_count;
} radicle_head_part;

typedef struct radicle_race_tint_template_color {
  uint8_t has_color_form;
  radicle_form_key color_form;
  uint8_t rgba[4];
  uint32_t color_flags;
  float remapping_index;
  float alpha;
  uint16_t template_index;
  uint32_t blend_op;
} radicle_race_tint_template_color;

typedef struct radicle_race_tint_layer {
  uint16_t slot;
  uint16_t index;
  uint16_t flags;
  uint32_t blend_op;
  float default_value;
  uint32_t category_index;
  uint8_t female;
  const char* group_name;
  uint32_t group_name_string_id;
  const char* const* mask_textures;
  size_t mask_texture_count;
  const radicle_race_tint_template_color* template_colors;
  size_t template_color_count;
} radicle_race_tint_layer;

typedef struct radicle_race_morph_preset {
  uint32_t index;
  const char* name;
  uint32_t name_string_id;
  const char* morph_name;
  uint8_t has_texture_set;
  radicle_form_key texture_set;
  uint8_t playable;
} radicle_race_morph_preset;

typedef struct radicle_race_morph_group {
  const char* name;
  uint16_t mask_index;
  uint8_t female;
  const radicle_race_morph_preset* presets;
  size_t preset_count;
  const uint32_t* slider_indices;
  size_t slider_index_count;
} radicle_race_morph_group;

typedef struct radicle_race_morph_slider {
  uint32_t id;
  const char* min_morph_name;
  const char* max_morph_name;
  uint8_t female;
} radicle_race_morph_slider;

typedef struct radicle_race_face_morph_region {
  uint32_t index;
  const char* name;
  uint32_t name_string_id;
  uint8_t female;
} radicle_race_face_morph_region;

typedef struct radicle_race_facegen {
  radicle_form_key race;
  const char* race_editor_id;
  uint8_t female;
  uint8_t has_default_hair_color;
  radicle_color_form default_hair_color;
  const radicle_race_tint_layer* tint_layers;
  size_t tint_layer_count;
  const radicle_race_morph_group* morph_groups;
  size_t morph_group_count;
  const radicle_race_morph_slider* morph_sliders;
  size_t morph_slider_count;
  const radicle_race_face_morph_region* face_morph_regions;
  size_t face_morph_region_count;
  const radicle_head_part* default_head_parts;
  size_t default_head_part_count;
  const char* const* stubs;
  size_t stub_count;
  void* internal;
} radicle_race_facegen;

RADICLE_API radicle_status radicle_race_facegen_decode(const radicle_env* env,
                                                       const radicle_record* race,
                                                       uint8_t female,
                                                       radicle_race_facegen** out_facegen);
RADICLE_API void radicle_race_facegen_free(radicle_race_facegen* facegen);

typedef struct radicle_npc_tint_layer {
  uint16_t data_type;
  uint16_t index;
  uint8_t value;
  uint8_t has_color;
  uint8_t color[4];
  uint8_t has_template_color_index;
  int16_t template_color_index;
  uint8_t resolved_from_race;
  uint16_t slot;
  uint16_t flags;
  uint32_t blend_op;
  const char* group_name;
  uint32_t group_name_string_id;
  const char* mask_texture;
} radicle_npc_tint_layer;

typedef struct radicle_npc_face_bone_morph {
  uint32_t region_index;
  float position[3];
  float rotation[3];
  float scale;
  const char* region_name;
  uint32_t region_name_string_id;
} radicle_npc_face_bone_morph;

typedef struct radicle_npc_morph_slider_weight {
  uint32_t key;
  float value;
  const char* tri_morph_name;
  float tri_weight;
  const char* preset_name;
  uint32_t preset_name_string_id;
} radicle_npc_morph_slider_weight;

typedef struct radicle_npc_facegen {
  radicle_form_key npc;
  radicle_form_key race;
  uint8_t has_race;
  const char* race_editor_id;
  uint8_t female;
  uint8_t has_skin_tint;
  float skin_tint[4];
  uint8_t has_hair_color;
  radicle_color_form hair_color;
  uint8_t has_facial_hair_color;
  radicle_color_form facial_hair_color;
  uint8_t has_facial_morph_intensity;
  float facial_morph_intensity;
  uint8_t has_body_morph_regions;
  float body_morph_regions[5];
  const radicle_head_part* head_parts;
  size_t head_part_count;
  const radicle_npc_tint_layer* tint_layers;
  size_t tint_layer_count;
  const radicle_npc_face_bone_morph* face_bone_morphs;
  size_t face_bone_morph_count;
  const radicle_npc_morph_slider_weight* morph_sliders;
  size_t morph_slider_count;
  const char* const* stubs;
  size_t stub_count;
  uint8_t seed_dependent;
  void* internal;
} radicle_npc_facegen;

RADICLE_API radicle_status radicle_npc_facegen_decode_ex(const radicle_env* env,
                                                         const radicle_record* npc,
                                                         const radicle_npc_visual_options* options,
                                                         radicle_npc_facegen** out_facegen);
RADICLE_API void radicle_npc_facegen_free(radicle_npc_facegen* facegen);

/* Invariant: path is data relative, and data and size are owned by the export. */
typedef struct radicle_facegen_file {
  const char* path;
  const uint8_t* data;
  size_t size;
} radicle_facegen_file;

/* Requires radicle_facegen_export_free; every pointer, array and string is owned by the export. */
typedef struct radicle_facegen_export {
  const radicle_facegen_file* files;
  size_t file_count;
  const char* const* notes;
  size_t note_count;
  void* internal;
} radicle_facegen_export;

/* Requires radicle_facegen_export_free; writes the NPC_ FaceGeom head NIF and face tint textures in memory, with the head part and face-bone morphs baked; a face-bone morph or part left off is named in notes. A record that is not an NPC_ reports RADICLE_STATUS_INVALID_ARGUMENT and an NPC_ without a readable head mesh reports RADICLE_STATUS_PARSE_ERROR. */
RADICLE_API radicle_status radicle_npc_facegen_export(const radicle_env* env,
                                                      const radicle_assets* assets,
                                                      const radicle_record* npc,
                                                      radicle_facegen_export** out_export);
RADICLE_API void radicle_facegen_export_free(radicle_facegen_export* facegen_export);

/* Invariant: out_state is 0 when no FaceGeom NIF exists for the NPC_, 1 when its shapes miss a current head part, 2 otherwise. */
RADICLE_API radicle_status radicle_npc_facegen_state(const radicle_env* env,
                                                     const radicle_assets* assets,
                                                     const radicle_record* npc,
                                                     uint8_t* out_state);

/* Requires radicle_armor_races_free. */
typedef struct radicle_armor_races {
  const radicle_form_key* races;
  size_t race_count;
  radicle_form_key default_race;
  uint8_t has_default_race;
  void* internal;
} radicle_armor_races;

RADICLE_API radicle_status radicle_armor_races_decode(const radicle_env* env,
                                                      const radicle_record* armor,
                                                      radicle_armor_races** out_races);
RADICLE_API void radicle_armor_races_free(radicle_armor_races* races);

/* Constraint: record must be a CLFM; NOT_FOUND when it has no CNAM; rgba is zero when flags bit 0x2 marks color.remapping_index; release with radicle_color_form_free. */
typedef struct radicle_color_form_info {
  radicle_color_form color;
  void* internal;
} radicle_color_form_info;

RADICLE_API radicle_status radicle_color_form_decode(const radicle_env* env,
                                                     const radicle_record* color_form,
                                                     radicle_color_form_info** out_info);
RADICLE_API void radicle_color_form_free(radicle_color_form_info* info);

#ifdef __cplusplus
}
#endif
