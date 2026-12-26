#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_nif radicle_nif;

RADICLE_API radicle_status radicle_nif_read(const uint8_t* bytes, size_t size, radicle_nif** out_nif);
RADICLE_API void radicle_nif_destroy(radicle_nif* nif);

RADICLE_API radicle_status radicle_nif_node_count(const radicle_nif* nif, size_t* out_count);
RADICLE_API radicle_status radicle_nif_node_block(const radicle_nif* nif, size_t index, uint32_t* out_block);
RADICLE_API radicle_status radicle_nif_node_type(const radicle_nif* nif,
                                                 size_t index,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size);
RADICLE_API radicle_status radicle_nif_node_name(const radicle_nif* nif,
                                                 size_t index,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size);
RADICLE_API radicle_status radicle_nif_node_parent(const radicle_nif* nif, size_t index, int32_t* out_parent);
RADICLE_API radicle_status radicle_nif_node_children(const radicle_nif* nif,
                                                     size_t index,
                                                     uint32_t** out_values,
                                                     size_t* out_count);
RADICLE_API radicle_status radicle_nif_node_transform(const radicle_nif* nif,
                                                      size_t index,
                                                      float* out_translation,
                                                      float* out_rotation,
                                                      float* out_scale);
RADICLE_API radicle_status radicle_nif_node_for_block(const radicle_nif* nif, uint32_t block, int32_t* out_node);
RADICLE_API radicle_status radicle_nif_node_value(const radicle_nif* nif,
                                                  size_t index,
                                                  int32_t* out_has_value,
                                                  int32_t* out_value);

RADICLE_API radicle_status radicle_nif_shape_count(const radicle_nif* nif, size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_name(const radicle_nif* nif,
                                                  size_t index,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);

RADICLE_API radicle_status radicle_nif_shape_block(const radicle_nif* nif, size_t index, uint32_t* out_block);

RADICLE_API radicle_status radicle_nif_shape_transform(const radicle_nif* nif,
                                                       size_t index,
                                                       float* out_translation,
                                                       float* out_rotation,
                                                       float* out_scale);

RADICLE_API radicle_status radicle_nif_shape_parent_node(const radicle_nif* nif, size_t index, int32_t* out_node);

RADICLE_API radicle_status radicle_nif_shape_refs(const radicle_nif* nif,
                                                  size_t index,
                                                  int32_t* out_skin_ref,
                                                  int32_t* out_shader_ref,
                                                  int32_t* out_alpha_ref);

RADICLE_API radicle_status radicle_nif_shape_warning(const radicle_nif* nif,
                                                     size_t index,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size);

/* Requires radicle_free_bytes; one line per finding, "severity<TAB>rule<TAB>block<TAB>message", block -1 for the whole file, empty for a clean file. */
RADICLE_API radicle_status radicle_nif_audit_text(const radicle_nif* nif, uint8_t** out_bytes, size_t* out_size);

/* Requires radicle_free_bytes and a JSON array of {"id": block, "key": text, "value": text, number or list} objects, applied in order; a refused edit or text that is not that array answers RADICLE_STATUS_PARSE_ERROR. */
/* Invariant: out_bytes is a new NIF and the input NIF is never written. */
RADICLE_API radicle_status radicle_nif_apply_edits_json(const radicle_nif* nif,
                                                        const char* edits_json,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size);

/* Requires radicle_free_bytes and returns UTF-8 JSON {"fo4", "blocks": [{id, type, name, group, cat, fields: [{key, label, type, value}]}]}. */
RADICLE_API radicle_status radicle_nif_describe_json(const radicle_nif* nif, uint8_t** out_json, size_t* out_size);

/* Requires radicle_free_bytes and returns UTF-8 JSON {"fo4", "fileVersion", "userVersion", "shapes", "editorOnly"?,
 * "markerShapes"?} for drawing. "shapes" leaves out hidden and editor-marker shapes; a model that is only markers sets
 * editorOnly and lists them in "markerShapes". */
RADICLE_API radicle_status radicle_nif_geometry_json(const radicle_nif* nif, uint8_t** out_json, size_t* out_size);

/* Same as radicle_nif_geometry_json, optionally resolving material files from "assets" (may be NULL). When "assets" is
 * provided, a shape naming a material file that can be read carries "material", the textures and draw state that file
 * and the shape resolve to. */
RADICLE_API radicle_status radicle_nif_geometry_json_with_assets(const radicle_nif* nif,
                                                                 const radicle_assets* assets,
                                                                 uint8_t** out_json,
                                                                 size_t* out_size);

/* Requires radicle_free_bytes and returns UTF-8 JSON {"systems": [one per collision owner], "findings": [{issue, block}]}; positions are not included. */
RADICLE_API radicle_status radicle_nif_collision_report_json(const radicle_nif* nif,
                                                             uint8_t** out_json,
                                                             size_t* out_size);

/* Requires radicle_free_bytes and returns UTF-8 JSON {block, block_type, channels: [{channel, interpolation, components, keys: [{time, value}]}]} for a float key data block. */
RADICLE_API radicle_status radicle_nif_controller_keys_json(const radicle_nif* nif,
                                                            uint32_t block,
                                                            uint8_t** out_json,
                                                            size_t* out_size);

/* The three skin replies below require radicle_free_bytes and return UTF-8 JSON {block, name, ...} for a tri-shape block: one vertex's {vertex, bones, influences}, one bone's {bone, bone_name, vertices: [index], weight, minimum, min?, max?}, and the validation report {ok, errors, warnings, findings, ...}. */
RADICLE_API radicle_status radicle_nif_skin_influences_json(const radicle_nif* nif,
                                                            uint32_t block,
                                                            uint32_t vertex,
                                                            uint8_t** out_json,
                                                            size_t* out_size);
RADICLE_API radicle_status radicle_nif_skin_influenced_by_json(const radicle_nif* nif,
                                                               uint32_t block,
                                                               int32_t bone,
                                                               float minimum,
                                                               uint8_t** out_json,
                                                               size_t* out_size);
RADICLE_API radicle_status radicle_nif_skin_report_json(const radicle_nif* nif,
                                                        uint32_t block,
                                                        uint8_t** out_json,
                                                        size_t* out_size);

/* Requires radicle_free_bytes and returns UTF-8 JSON {skeleton, shapes, refused, unskinned} binding the skinned shapes (one when block is given) to a skeleton HKX; skeleton_nif_path is optional. */
RADICLE_API radicle_status radicle_nif_skin_binding_json(const radicle_nif* nif,
                                                         const uint32_t* block,
                                                         const char* skeleton_hkx_path,
                                                         const char* skeleton_nif_path,
                                                         uint8_t** out_json,
                                                         size_t* out_size);

RADICLE_API radicle_status radicle_nif_shape_vertex_count(const radicle_nif* nif, size_t index, size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_positions(const radicle_nif* nif,
                                                       size_t index,
                                                       float** out_values,
                                                       size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_normals(const radicle_nif* nif,
                                                     size_t index,
                                                     float** out_values,
                                                     size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_tangents(const radicle_nif* nif,
                                                      size_t index,
                                                      float** out_values,
                                                      size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_bitangents(const radicle_nif* nif,
                                                        size_t index,
                                                        float** out_values,
                                                        size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_uvs(const radicle_nif* nif,
                                                 size_t index,
                                                 float** out_values,
                                                 size_t* out_count);
/* Requires radicle_free_floats. The second UV channel, u and v per vertex; out_count is 0 when the shape has none. */
RADICLE_API radicle_status radicle_nif_shape_uvs2(const radicle_nif* nif,
                                                  size_t index,
                                                  float** out_values,
                                                  size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_colors(const radicle_nif* nif,
                                                    size_t index,
                                                    float** out_values,
                                                    size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_triangles(const radicle_nif* nif,
                                                       size_t index,
                                                       uint16_t** out_values,
                                                       size_t* out_count);

RADICLE_API radicle_status radicle_nif_shape_material(const radicle_nif* nif,
                                                      size_t index,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
RADICLE_API radicle_status radicle_nif_shape_texture_count(const radicle_nif* nif, size_t index, size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_texture(const radicle_nif* nif,
                                                     size_t index,
                                                     size_t slot,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size);

RADICLE_API radicle_status radicle_nif_shape_skinned(const radicle_nif* nif, size_t index, int32_t* out_skinned);
RADICLE_API radicle_status radicle_nif_shape_weights(const radicle_nif* nif,
                                                     size_t index,
                                                     float** out_values,
                                                     size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_bone_indices(const radicle_nif* nif,
                                                          size_t index,
                                                          uint8_t** out_values,
                                                          size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_bone_count(const radicle_nif* nif, size_t index, size_t* out_count);
RADICLE_API radicle_status radicle_nif_shape_bone_name(const radicle_nif* nif,
                                                       size_t index,
                                                       size_t bone,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);
RADICLE_API radicle_status radicle_nif_shape_bone_transform(const radicle_nif* nif,
                                                            size_t index,
                                                            size_t bone,
                                                            float* out_center,
                                                            float* out_radius,
                                                            float* out_rotation,
                                                            float* out_translation,
                                                            float* out_scale);

RADICLE_API radicle_status radicle_nif_collision_count(const radicle_nif* nif, size_t* out_count);
RADICLE_API radicle_status radicle_nif_collision_block(const radicle_nif* nif, size_t index, uint32_t* out_block);
RADICLE_API radicle_status radicle_nif_collision_type(const radicle_nif* nif,
                                                      size_t index,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
RADICLE_API radicle_status radicle_nif_collision_bytes(const radicle_nif* nif,
                                                       size_t index,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);
RADICLE_API radicle_status radicle_nif_collision_owner_block(const radicle_nif* nif,
                                                             size_t index,
                                                             int32_t* out_block);
RADICLE_API radicle_status radicle_nif_collision_flags(const radicle_nif* nif,
                                                       size_t index,
                                                       uint16_t* out_flags);
RADICLE_API radicle_status radicle_nif_collision_system_ref(const radicle_nif* nif,
                                                            size_t index,
                                                            int32_t* out_block);
RADICLE_API radicle_status radicle_nif_collision_body_id(const radicle_nif* nif,
                                                         size_t index,
                                                         uint32_t* out_body_id);
RADICLE_API radicle_status radicle_nif_collision_target_block(const radicle_nif* nif,
                                                              size_t index,
                                                              int32_t* out_block);
RADICLE_API radicle_status radicle_nif_collision_target_node(const radicle_nif* nif,
                                                             size_t index,
                                                             int32_t* out_node);

/* Invariant: one entry per bhkNPCollisionObject that names the system, in block order; entry 0 equals the scalar radicle_nif_collision_* fields, and a system no object names has none. */
typedef struct radicle_nif_collision_owner {
  int32_t owner_block;
  uint16_t flags;
  uint32_t body_id;
  int32_t target_block;
  int32_t target_node;
} radicle_nif_collision_owner;

RADICLE_API radicle_status radicle_nif_collision_owner_count(const radicle_nif* nif, size_t index, size_t* out_count);
RADICLE_API radicle_status radicle_nif_collision_owner_read(const radicle_nif* nif,
                                                            size_t index,
                                                            size_t owner,
                                                            radicle_nif_collision_owner* out_owner);
/* Invariant: the owner's target node chain without the root, in engine axes and metres: out_translation 3 floats, out_rotation 9 floats row-major column-vector like a plain basis, out_scale the chain's uniform scale (not folded into the rotation); a target that is not a node or is the root gives identity. */
RADICLE_API radicle_status radicle_nif_collision_owner_transform(const radicle_nif* nif,
                                                                 size_t index,
                                                                 size_t owner,
                                                                 float* out_translation,
                                                                 float* out_rotation,
                                                                 float* out_scale);

/* Invariant: a block index names the shader block, and its strings come back as caller-owned bytes. */
typedef struct radicle_nif_lighting_shader {
  uint32_t block;
  uint32_t shader_type;
  uint32_t flags1;
  uint32_t flags2;
  float uv_offset[2];
  float uv_scale[2];
  int32_t texture_set_ref;
  size_t texture_count;
  float emissive_color[3];
  float emissive_multiple;
  uint8_t has_root_material;
  uint32_t texture_clamp;
  float alpha;
  float refraction_strength;
  float smoothness;
  float specular_color[3];
  float specular_strength;
  float subsurface_rolloff;
  float rimlight_power;
  uint8_t has_backlight;
  float backlight_power;
  uint8_t has_grayscale_to_palette_scale;
  float grayscale_to_palette_scale;
  float fresnel_power;
  uint8_t has_wetness;
  float wetness[6];
  uint8_t has_env_map;
  float env_map_scale;
  uint8_t env_map_ssr;
  uint8_t env_map_wetness_ssr;
  uint8_t has_skin_tint;
  float skin_tint[4];
  uint8_t has_hair_tint;
  float hair_tint[3];
  uint8_t has_snow;
  float snow[4];
  uint8_t has_parallax_occ;
  float parallax_occ[2];
  uint8_t has_multi_layer_parallax;
  float multi_layer_parallax[5];
  uint8_t has_eye;
  float eye_cubemap_scale;
  float eye_left[3];
  float eye_right[3];
  size_t tail_bytes;
} radicle_nif_lighting_shader;

typedef struct radicle_nif_effect_shader {
  uint32_t block;
  uint32_t flags1;
  uint32_t flags2;
  float uv_offset[2];
  float uv_scale[2];
  uint8_t texture_clamp;
  uint8_t lighting_influence;
  uint8_t env_map_min_lod;
  uint8_t unused;
  float falloff_start_angle;
  float falloff_stop_angle;
  float falloff_start_opacity;
  float falloff_stop_opacity;
  float base_color[4];
  float base_color_scale;
  float soft_falloff_depth;
  size_t texture_count;
  float env_map_scale;
} radicle_nif_effect_shader;

typedef struct radicle_nif_alpha_property {
  uint32_t block;
  uint16_t flags;
  uint8_t threshold;
  /* Invariant: the five decoded fields are flags bits 0, 1-4, 5-8, 9 and 10-12. */
  uint8_t blend_enabled;
  uint8_t source_blend;
  uint8_t destination_blend;
  uint8_t test_enabled;
  uint8_t test_function;
} radicle_nif_alpha_property;

/* Invariant: counts here bound every index the segment getters accept for the same block. */
typedef struct radicle_nif_segment_table {
  uint32_t primitives;
  uint32_t total_segments;
  size_t segment_count;
  size_t segment_start_count;
  size_t user_data_count;
} radicle_nif_segment_table;

typedef struct radicle_nif_segment {
  uint32_t start_index;
  uint32_t primitives;
  uint32_t parent_array_index;
  size_t sub_segment_count;
} radicle_nif_segment;

typedef struct radicle_nif_sub_segment {
  uint32_t start_index;
  uint32_t primitives;
  uint32_t parent_array_index;
  uint32_t unused;
} radicle_nif_sub_segment;

typedef struct radicle_nif_segment_user_data {
  uint32_t user_index;
  uint32_t bone_id;
  size_t cut_offset_count;
} radicle_nif_segment_user_data;

RADICLE_API radicle_status radicle_nif_read_lighting_shader(const radicle_nif* nif,
                                                       uint32_t block,
                                                       radicle_nif_lighting_shader* out_shader);
RADICLE_API radicle_status radicle_nif_lighting_shader_name(const radicle_nif* nif,
                                                            uint32_t block,
                                                            uint8_t** out_bytes,
                                                            size_t* out_size);
RADICLE_API radicle_status radicle_nif_lighting_shader_root_material(const radicle_nif* nif,
                                                                    uint32_t block,
                                                                    uint8_t** out_bytes,
                                                                    size_t* out_size);
RADICLE_API radicle_status radicle_nif_read_effect_shader(const radicle_nif* nif,
                                                     uint32_t block,
                                                     radicle_nif_effect_shader* out_shader);
RADICLE_API radicle_status radicle_nif_effect_shader_name(const radicle_nif* nif,
                                                          uint32_t block,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);
RADICLE_API radicle_status radicle_nif_effect_shader_texture(const radicle_nif* nif,
                                                            uint32_t block,
                                                            size_t slot,
                                                            uint8_t** out_bytes,
                                                            size_t* out_size);
RADICLE_API radicle_status radicle_nif_read_alpha_property(const radicle_nif* nif,
                                                     uint32_t block,
                                                     radicle_nif_alpha_property* out_alpha);
RADICLE_API size_t radicle_nif_shader_flag_count(void);
/* Requires bit below the 64-entry flag word; past it the call answers RADICLE_STATUS_NOT_FOUND. */
RADICLE_API radicle_status radicle_nif_shader_flag_name(uint32_t bit, uint8_t** out_bytes, size_t* out_size);

/* Requires a BSSubIndexTriShape block: any other block type answers RADICLE_STATUS_NOT_FOUND, a block past the file INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_nif_read_segments(const radicle_nif* nif,
                                                     uint32_t block,
                                                     radicle_nif_segment_table* out_table);
RADICLE_API radicle_status radicle_nif_read_segment(const radicle_nif* nif,
                                                    uint32_t block,
                                                    size_t segment,
                                                    radicle_nif_segment* out_segment);
RADICLE_API radicle_status radicle_nif_read_sub_segment(const radicle_nif* nif,
                                                        uint32_t block,
                                                        size_t segment,
                                                        size_t sub_segment,
                                                        radicle_nif_sub_segment* out_sub_segment);
RADICLE_API radicle_status radicle_nif_segment_start(const radicle_nif* nif,
                                                     uint32_t block,
                                                     size_t index,
                                                     uint32_t* out_start);
RADICLE_API radicle_status radicle_nif_read_segment_user_data(const radicle_nif* nif,
                                                              uint32_t block,
                                                              size_t index,
                                                              radicle_nif_segment_user_data* out_user_data);
/* Requires radicle_free_floats for a non-empty result. */
RADICLE_API radicle_status radicle_nif_segment_cut_offsets(const radicle_nif* nif,
                                                           uint32_t block,
                                                           size_t index,
                                                           float** out_values,
                                                           size_t* out_count);
RADICLE_API radicle_status radicle_nif_segment_ssf_file(const radicle_nif* nif,
                                                        uint32_t block,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size);

RADICLE_API void radicle_free_floats(float* values);
RADICLE_API void radicle_free_triangles(uint16_t* values);
RADICLE_API void radicle_free_node_refs(uint32_t* values);

/* Invariant: radicle_nif_light holds only the NiAVObject prefix of a light block; colours, dimmer and attenuation come from radicle_nif_read_light_data. */
typedef struct radicle_nif_light {
  uint32_t block;
  int32_t parent_block;
  uint32_t flags;
  float translation[3];
  float rotation[9];
  float scale;
} radicle_nif_light;

/* Requires a parsed NIF; lights are NiPointLight, NiAmbientLight, NiDirectionalLight and NiSpotLight blocks in block order. */
RADICLE_API radicle_status radicle_nif_light_count(const radicle_nif* nif, size_t* out_count);
RADICLE_API radicle_status radicle_nif_read_light(const radicle_nif* nif, size_t index, radicle_nif_light* out_light);
RADICLE_API radicle_status radicle_nif_light_name(const radicle_nif* nif,
                                                  size_t index,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);
RADICLE_API radicle_status radicle_nif_light_type(const radicle_nif* nif,
                                                  size_t index,
                                                  uint8_t** out_bytes,
                                                  size_t* out_size);

/* Invariant: has_colors and has_attenuation are 0 with every value 0 when the block is too short to hold them; spot angles are not decoded. */
/* Constraint: specular_or_radius is the third colour triple of the block; vanilla point lights keep their radius there. */
/* Constraint: attenuation holds the three floats after it in file order (nif.xml Constant, Linear, Quadratic), present on point and spot lights only. */
typedef struct radicle_nif_light_data {
  uint8_t has_colors;
  float dimmer;
  float ambient_color[3];
  float diffuse_color[3];
  float specular_or_radius[3];
  uint8_t has_attenuation;
  float attenuation[3];
} radicle_nif_light_data;

/* Requires an index below radicle_nif_light_count; the index is the same one radicle_nif_read_light takes. */
RADICLE_API radicle_status radicle_nif_read_light_data(const radicle_nif* nif,
                                                       size_t index,
                                                       radicle_nif_light_data* out_data);

/* Invariant: reads only the header of any NetImmerse or Gamebryo file; an unreadable header returns RADICLE_STATUS_OK with out_readable 0, and out_type_names holds the names read before the failure. */
/* Constraint: out_type_names is a malloc'd NUL separated list freed with radicle_free_bytes, or NULL with size 0 when empty. */
RADICLE_API radicle_status radicle_nif_header_read(const uint8_t* bytes,
                                                   size_t size,
                                                   uint32_t* out_file_version,
                                                   uint32_t* out_user_version,
                                                   uint32_t* out_block_count,
                                                   int32_t* out_readable,
                                                   uint8_t** out_type_names,
                                                   size_t* out_type_names_size);

/* Invariant: out_scan is 0 when the header lists no skin instance type, 1 when it lists BSSkin::Instance, NiSkinInstance or BSDismemberSkinInstance (even if the header is truncated after it), 2 when the bytes are not a readable NIF header. */
RADICLE_API radicle_status radicle_nif_skin_scan(const uint8_t* bytes, size_t size, int32_t* out_scan);

typedef enum radicle_nif_connect_resolution {
  RADICLE_NIF_CONNECT_LOCAL = 0,
  RADICLE_NIF_CONNECT_RESOLVED = 1,
  RADICLE_NIF_CONNECT_UNRESOLVED = 2,
  RADICLE_NIF_CONNECT_AMBIGUOUS = 3
} radicle_nif_connect_resolution;

/* Invariant: rotation is w, x, y, z (nif.xml:Quaternion); world_position equals translation when resolution is unresolved or ambiguous. */
typedef struct radicle_nif_connect_point {
  uint32_t block;
  const char* block_name;
  const char* parent;
  const char* name;
  float rotation[4];
  float translation[3];
  float scale;
  float world_position[3];
  radicle_nif_connect_resolution resolution;
  uint8_t is_cpa;
} radicle_nif_connect_point;

/* Constraint: extracts all BSConnectPoint::Parents (including workshop CPA) and BSConnectPoint::Children blocks; release with radicle_nif_connect_points_free. */
typedef struct radicle_nif_connect_point_list {
  const radicle_nif_connect_point* points;
  size_t point_count;
  const char* const* child_targets;
  size_t child_target_count;
  uint8_t has_skinned_children;
  void* internal;
} radicle_nif_connect_point_list;

RADICLE_API radicle_status radicle_nif_connect_points_decode(
    const radicle_nif* nif,
    const radicle_nif_connect_point_list** out_list);
RADICLE_API void radicle_nif_connect_points_free(
    const radicle_nif_connect_point_list* list);

/* Invariant: block is the NiStringExtraData block; owner_block is the first node or shape block that lists it, -1 when none does. */
typedef struct radicle_nif_string_extra_data {
  uint32_t block;
  int32_t owner_block;
  const char* name;
  const char* value;
} radicle_nif_string_extra_data;

/* Constraint: one entry per NiStringExtraData block in block order; name and value are the NIF's Latin-1 bytes with no zero byte; PARSE_ERROR when one has a zero byte or the text exceeds 16 MiB in all; release with radicle_nif_string_extra_data_free. */
typedef struct radicle_nif_string_extra_data_list {
  const radicle_nif_string_extra_data* entries;
  size_t entry_count;
  void* internal;
} radicle_nif_string_extra_data_list;

RADICLE_API radicle_status radicle_nif_string_extra_data_decode(
    const radicle_nif* nif,
    const radicle_nif_string_extra_data_list** out_list);
RADICLE_API void radicle_nif_string_extra_data_free(
    const radicle_nif_string_extra_data_list* list);

/* Requires a BSXFlags block: a null argument, a block past the file or any other block type answers RADICLE_STATUS_INVALID_ARGUMENT. */
RADICLE_API radicle_status radicle_nif_read_bsx_flags(const radicle_nif* nif, uint32_t block, uint32_t* out_flags);

RADICLE_API radicle_status radicle_nif_read_file(const char* path, radicle_nif** out_nif);
RADICLE_API radicle_status radicle_nif_file_sha256(const char* path, uint8_t** out_bytes, size_t* out_size);
RADICLE_API radicle_status radicle_nif_verify_file_text(const char* path,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size,
                                                        size_t* out_failed_count);
/* Requires radicle_free_bytes. channel is 0 for the first UV set or 2 for the second; uvs holds u and v per vertex, vertex_count pairs, and must match the shape's vertex count. A refused write answers RADICLE_STATUS_PARSE_ERROR. */
/* Invariant: out_bytes is a new NIF and the input NIF is never written. */
RADICLE_API radicle_status radicle_nif_shape_uv_write(const radicle_nif* nif,
                                                      uint32_t block,
                                                      int32_t channel,
                                                      const float* uvs,
                                                      size_t vertex_count,
                                                      uint8_t** out_bytes,
                                                      size_t* out_size);
/* Requires radicle_free_string_array on out_names and out_failures and radicle_free_bytes on out_fixable. An empty failure means the check passed; fixable is 1 where fix_nif repairs the failure. */
RADICLE_API radicle_status radicle_nif_verify_file_checks(const char* path,
                                                          char*** out_names,
                                                          char*** out_failures,
                                                          uint8_t** out_fixable,
                                                          size_t* out_count);
RADICLE_API radicle_status radicle_nif_import_obj_file(const char* obj_path,
                                                       const char* material,
                                                       int32_t from_blender,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);

/* options_json is NULL or one UTF-8 JSON object: "material", "tex_diffuse", "tex_normal", "collision" ("none", "box", "hull" or "mesh"), "mass" (kilograms, 0 keeps the body static) and "from_blender". Requires out_bytes released with radicle_free_bytes. */
RADICLE_API radicle_status radicle_nif_import_obj_file_options(const char* obj_path,
                                                               const char* options_json,
                                                               uint8_t** out_bytes,
                                                               size_t* out_size);

/* Studio exports: every request_json is one UTF-8 JSON object, every report is UTF-8 JSON (not NUL-terminated).
   Requires every byte and report output released with radicle_free_bytes. File paths in a request are read by Radicle. */
typedef struct radicle_nif_report_output {
  uint8_t* bytes;
  size_t size;
  uint8_t* report;
  size_t report_size;
} radicle_nif_report_output;
typedef struct radicle_nif_gltf_output {
  uint8_t* glb;
  size_t glb_size;
  uint8_t* files;
  size_t files_size;
  uint8_t* report;
  size_t report_size;
} radicle_nif_gltf_output;

RADICLE_API radicle_status radicle_nif_slider_list_json(const radicle_nif* nif,
                                                        const char* request_json,
                                                        uint8_t** out_report,
                                                        size_t* out_report_size);
RADICLE_API radicle_status radicle_nif_slider_apply_json(const radicle_nif* nif,
                                                         const char* request_json,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size,
                                                         uint8_t** out_report,
                                                         size_t* out_report_size);
RADICLE_API radicle_status radicle_nif_slider_conform_json(const uint8_t* body,
                                                           size_t body_size,
                                                           const uint8_t* outfit,
                                                           size_t outfit_size,
                                                           const char* request_json,
                                                           radicle_nif_report_output* out);
RADICLE_API radicle_status radicle_slider_presets_list_json(const char* request_json,
                                                            uint8_t** out_report,
                                                            size_t* out_report_size);
RADICLE_API radicle_status radicle_nif_slider_preset_weights_json(const radicle_nif* nif,
                                                                  const char* request_json,
                                                                  uint8_t** out_report,
                                                                  size_t* out_report_size);
/* Invariant: this writes the preset file named by preset_path, keeps its other presets, and refuses a preset name it already holds unless overwrite is true; a file changed during the save is refused. */
RADICLE_API radicle_status radicle_slider_preset_save_json(const char* request_json,
                                                           uint8_t** out_report,
                                                           size_t* out_report_size);
RADICLE_API radicle_status radicle_slider_categories_json(const char* request_json,
                                                          uint8_t** out_report,
                                                          size_t* out_report_size);
/* Invariant: this writes the built NIFs unless dry_run is true and refuses an output equal to another set's output; only a real run refuses an output equal to any listed set's source, or an existing output unless overwrite is true. */
RADICLE_API radicle_status radicle_slider_batch_build_json(const char* request_json,
                                                           uint8_t** out_report,
                                                           size_t* out_report_size);

/* Requires assets to be null or a radicle_assets handle; copy and png (the default) write texture files to out_files, one after another in report order, and the report files list is authoritative for publication in every mode. */
RADICLE_API radicle_status radicle_nif_gltf_export(const radicle_nif* nif,
                                                   const radicle_assets* assets,
                                                   const char* options_json,
                                                   radicle_nif_gltf_output* out);
/* Constraint: an external glTF buffer or image is read only from below options base_dir; a path that leaves it is refused. */
RADICLE_API radicle_status radicle_nif_gltf_import(const uint8_t* gltf,
                                                   size_t gltf_size,
                                                   const uint8_t* skeleton,
                                                   size_t skeleton_size,
                                                   const char* options_json,
                                                   uint8_t** out_bytes,
                                                   size_t* out_size);

/* Requires binary FBX 7.1 or later; out bytes are the NIF and the report holds warnings. */
RADICLE_API radicle_status radicle_nif_fbx_import(const uint8_t* fbx,
                                                  size_t fbx_size,
                                                  const uint8_t* skeleton,
                                                  size_t skeleton_size,
                                                  const char* options_json,
                                                  radicle_nif_report_output* out);
/* Out bytes are a binary FBX 7.4 in NIF units, Z up and +Y forward; the report holds warnings. */
RADICLE_API radicle_status radicle_nif_fbx_export(const radicle_nif* nif, radicle_nif_report_output* out);
/* Turns a static model about the origin keeping every block; options yaw (degrees), drawn_y_up, drop_to_ground; refuses skinned and animated files. */
RADICLE_API radicle_status radicle_nif_turn(const radicle_nif* nif,
                                            const char* options_json,
                                            radicle_nif_report_output* out);

/* Invariant: request {"project", "assignments"?: [{"shape", "triangles": [part index, -1 body, -2 deleted]}], "fbx"?}; without assignments the mesh is cut from the project's parts and deleted boxes; the bytes are the vehicle NIF, or FBX when fbx is true, and the report holds warnings and, for a NIF, the fitted project and new node names. */
RADICLE_API radicle_status radicle_nif_vehicle_export(const radicle_nif* nif,
                                                      const char* request_json,
                                                      radicle_nif_report_output* out);
/* The vehicle JSON calls require radicle_free_bytes. Save: {"project", "catalog"?, "mounts"?} (file texts) answers {key, catalog, mounts or null, warnings} and writes nothing. */
RADICLE_API radicle_status radicle_vehicle_save_json(const char* request_json, uint8_t** out_json, size_t* out_size);
/* {"nif_path"} answers {matches: [{path, key, editor_id}]}; {"catalog", "key", "mounts"?} (file texts) answers {project}. */
RADICLE_API radicle_status radicle_vehicle_open_json(const char* request_json, uint8_t** out_json, size_t* out_size);
/* {"project", "nif", "chairs", "chair", "plugin"} (paths, and the chair's EditorID) writes the plugin and answers {form_id, record}. */
RADICLE_API radicle_status radicle_vehicle_plugin_json(const char* request_json, uint8_t** out_json, size_t* out_size);

RADICLE_API radicle_status radicle_nif_shape_op_json(const radicle_nif* nif,
                                                     const char* request_json,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size,
                                                     uint8_t** out_report,
                                                     size_t* out_report_size);
RADICLE_API radicle_status radicle_nif_block_op_json(const radicle_nif* nif,
                                                     const char* request_json,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size,
                                                     uint8_t** out_report,
                                                     size_t* out_report_size);
/* Requires check to be null or empty for every fixable check, else one check name. */
RADICLE_API radicle_status radicle_nif_fix(const radicle_nif* nif,
                                           const char* check,
                                           uint8_t** out_bytes,
                                           size_t* out_size);
RADICLE_API radicle_status radicle_nif_vertex_color_json(const radicle_nif* nif,
                                                         const char* request_json,
                                                         uint8_t** out_bytes,
                                                         size_t* out_size);
RADICLE_API radicle_status radicle_nif_connect_points_apply_json(const radicle_nif* nif,
                                                                 const char* edits_json,
                                                                 uint8_t** out_bytes,
                                                                 size_t* out_size);
RADICLE_API radicle_status radicle_nif_pose_list_json(const radicle_nif* nif,
                                                      const char* request_json,
                                                      uint8_t** out_report,
                                                      size_t* out_report_size);
/* Requires assets only when the request names a data-relative material instead of material_file. */
RADICLE_API radicle_status radicle_nif_material_link_json(const radicle_nif* nif,
                                                          const radicle_assets* assets,
                                                          const char* request_json,
                                                          uint8_t** out_report,
                                                          size_t* out_report_size);
RADICLE_API radicle_status radicle_nif_collision_set(const radicle_nif* nif,
                                                     const char* node_name,
                                                     const uint8_t* packfile,
                                                     size_t packfile_size,
                                                     uint32_t body_id,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size);
/* Sets the node's collision to a body generated from the shapes under it. kind is "box", "hull" or "mesh"; mass_kg 0 is
   static, and a mesh is static only. */
RADICLE_API radicle_status radicle_nif_collision_generate(const radicle_nif* nif,
                                                          const char* node_name,
                                                          const char* kind,
                                                          float mass_kg,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);
RADICLE_API radicle_status radicle_nif_collision_remove(const radicle_nif* nif,
                                                        const char* node_name,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size);

/* Inputs of the scope aligner and weapon fit calls. weapon is the reference mesh and attachment the mesh being moved;
   skeleton, clip, body and base_clip (the pose an additive clip is layered on) are optional and pass null with size 0. */
typedef struct radicle_nif_weapon_files {
  const uint8_t* weapon;
  size_t weapon_size;
  const uint8_t* attachment;
  size_t attachment_size;
  const uint8_t* skeleton;
  size_t skeleton_size;
  const uint8_t* clip;
  size_t clip_size;
  const uint8_t* body;
  size_t body_size;
  const uint8_t* base_clip;
  size_t base_clip_size;
} radicle_nif_weapon_files;

/* Requires radicle_free_bytes. request_json is {"data_dir", "mo2_instance", "profile", "plugin", "weapon": editor ID}; the
   reply lists the animation clips the race animation blocks give a weapon with those keywords. */
RADICLE_API radicle_status radicle_nif_weapon_clips_json(const char* request_json, uint8_t** out_json, size_t* out_size);
/* Requires radicle_free_bytes. request_json is {"data_dir", "mo2_instance", "profile", "path"}; loose files beat archives. */
RADICLE_API radicle_status radicle_nif_weapon_clip_read(const char* request_json, uint8_t** out_bytes, size_t* out_size);
/* Requires radicle_free_bytes. request_json is {"mode": "scope" | "fit" | "propose" | "clipping", ...}; the reply is UTF-8 JSON. */
RADICLE_API radicle_status radicle_nif_weapon_json(const radicle_nif_weapon_files* files,
                                                   const char* request_json,
                                                   uint8_t** out_json,
                                                   size_t* out_size);

/* Requires radicle_free_bytes for both outputs. request_json mode is "scope" or "fit"; out_bytes is the edited attachment
   NIF and out_report UTF-8 JSON. No input is written. */
RADICLE_API radicle_status radicle_nif_weapon_write(const radicle_nif_weapon_files* files,
                                                    const char* request_json,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size,
                                                    uint8_t** out_report,
                                                    size_t* out_report_size);

/* Requires radicle_free_bytes for both outputs. request_json is the weapon fit request plus optional "base_name" and
   "new_name"; out_png is a sheet comparing weapon with the fitted attachment and out_report UTF-8 JSON. */
RADICLE_API radicle_status radicle_nif_weapon_sheet(const radicle_nif_weapon_files* files,
                                                    const char* request_json,
                                                    uint8_t** out_png,
                                                    size_t* out_size,
                                                    uint8_t** out_report,
                                                    size_t* out_report_size);

#ifdef __cplusplus
}
#endif
