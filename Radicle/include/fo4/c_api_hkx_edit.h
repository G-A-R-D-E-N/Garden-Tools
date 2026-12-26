#pragma once

#include "fo4/c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Invariant: every export here takes a packfile as bytes and size, never writes the input, and releases out_bytes with radicle_free_bytes; a refusal is RADICLE_STATUS_INVALID_ARGUMENT (or PARSE_ERROR for a file that is not a readable packfile) with the reason in radicle_last_error and empty outputs. A JSON argument that is not valid JSON of the documented shape is RADICLE_STATUS_INVALID_ARGUMENT. Disk, backups and overwrite policy belong to the caller. */

/* Requires a skeleton packfile and a JSON array of {"kind": rename|reparent|remove|set_pose|set_lock, "bone": index, "name", "parent", "translation"[3], "rotation"[4], "scale"[3], "locked"} edits applied in order. out_changed is 0 and out_bytes is empty when the edits change nothing. */
RADICLE_API radicle_status radicle_hkx_skeleton_edit(const uint8_t* bytes,
                                                     size_t size,
                                                     const char* edits_json,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size,
                                                     int32_t* out_changed);

/* Requires a skeleton packfile; edits_json may be NULL or an empty array, which describes the file as stored. out_json is {name, bone_count, has_reference_pose, roots, bones:[{index, name, parent, depth, children, opposite, lock, translation, rotation, scale}], diagnostics, changed, saveable, save_refusal, edit_count} after the edits, with the refusal of the edit list in radicle_last_error when one edit is refused. Released with radicle_free_bytes. */
RADICLE_API radicle_status radicle_hkx_skeleton_preview_json(const uint8_t* bytes,
                                                             size_t size,
                                                             const char* edits_json,
                                                             uint8_t** out_json,
                                                             size_t* out_size);

/* Requires a packfile that holds at least one hkaSkeletonMapper; out_json is {mapper_count, recompute, source_sha256 (of bytes), mappers:[{object_index, skeleton_a:{name, bone_count}, skeleton_b, mapping_type, keep_unmapped_local, unmapped_bones, extracted_motion, rows, chains, row_total, chain_total}]}. recompute adds the transform the rig implies and its distance from the stored one to every simple row. */
RADICLE_API radicle_status radicle_hkx_mappers_json(const uint8_t* bytes,
                                                    size_t size,
                                                    int32_t recompute,
                                                    uint8_t** out_json,
                                                    size_t* out_size);

/* Requires a JSON array of mapper edits for mapper number mapper_index, applied in order: {"kind": set_row_bones|insert_row|insert_row_with_transform|set_row_transform|set_row_pose|remove_row|recompute_row|set_chain_bones|set_chain_transforms|set_mapping_type|set_keep_unmapped_local|build_rows, "row", "bone_a", "bone_b", "start_bone_a", "start_bone_b", "end_bone_a", "end_bone_b", "transform", "start_transform", "end_transform", "mapping_type", "value", "pairs", "allow_duplicate_pair"}. Chain rows are edited in place only. */
RADICLE_API radicle_status radicle_hkx_mapper_edit(const uint8_t* bytes,
                                                   size_t size,
                                                   size_t mapper_index,
                                                   const char* edits_json,
                                                   uint8_t** out_bytes,
                                                   size_t* out_size);

/* Requires a Fallout 4 ragdoll packfile; a file with no usable ragdoll still answers RADICLE_STATUS_OK with "loaded" false and the load report. out_json is {loaded, read_status, status, headline, hint, findings, class_counts, shapes, bodies, constraints, bone_bindings, capsules, materials, skeleton, animation_skeleton, validation}. */
RADICLE_API radicle_status radicle_hkx_ragdoll_json(const uint8_t* bytes,
                                                    size_t size,
                                                    uint8_t** out_json,
                                                    size_t* out_size);

/* Requires a JSON object {"bodies":[{body, position, rotation, center_of_mass, mass}], "constraints":[{constraint, body_a, body_b, twist_min, twist_max, cone_max, hinge_min, hinge_max, plane_min, plane_max, friction, frame_a, frame_b}], "bone_map":[{bone, body}], "shapes":[{shape, a, b, radius}], "materials":[{material, dynamic_friction, static_friction, restitution, allow_shared}]}. The result has the source's size and is re-read against the edits before it is returned. */
RADICLE_API radicle_status radicle_hkx_ragdoll_edit(const uint8_t* bytes,
                                                    size_t size,
                                                    const char* edits_json,
                                                    uint8_t** out_bytes,
                                                    size_t* out_size);

/* Requires a ragdoll packfile and an options object (NULL is {}): {gravity, ground, ground_z, body_collision, steps (0 to 2400, default 120), frames (1 to 240), limit_overrides:[{constraint, twist_min, twist_max, cone_max, hinge_min, hinge_max}], impulses:[{body, linear[3], angular[3]}], pose:[{position[3], rotation[4]}]}. The simulation is private and one-shot: out_json is {previewed, steps, step_seconds, frames:[{step, bodies}], bodies, constraints}. */
RADICLE_API radicle_status radicle_hkx_ragdoll_preview_json(const uint8_t* bytes,
                                                            size_t size,
                                                            const char* options_json,
                                                            uint8_t** out_json,
                                                            size_t* out_size);

/* Requires a clip packfile and a JSON object request {"ops": [...], "spline", "max_position_error", "max_rotation_error", "max_scale_error"}. "ops" is a non-empty list applied in order: {"op": trim|retime|loop|set_key|copy_pose|insert_frames|delete_frames|move_frames|add_annotation|edit_annotation|remove_annotation, ...}; the limits and spline sit beside it, and spline defaults to the source clip's own encoding. out_report is {frame_count, duration, track_count, motion, annotation_tracks, ops, bytes, spline, report, save_report} and the saved clip is read back before it is returned. */
RADICLE_API radicle_status radicle_hkx_clip_edit(const uint8_t* bytes,
                                                 size_t size,
                                                 const char* request_json,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size,
                                                 uint8_t** out_report,
                                                 size_t* out_report_size);

/* radicle_hkx_clip_edit with the clip's skeleton packfile, which the {"op": "mirror_pose", "from", "to"} op requires;
 * out_report.report then also carries mirrored_pairs, mirror_unwritten (bones with no track) and mirror_ambiguous. */
RADICLE_API radicle_status radicle_hkx_clip_edit_rigged(const uint8_t* bytes, size_t size,
                                                        const uint8_t* skeleton_bytes, size_t skeleton_size,
                                                        const char* request_json, uint8_t** out_bytes, size_t* out_size,
                                                        uint8_t** out_report, size_t* out_report_size);

/* Requires a behaviour packfile and a JSON array of edits applied in order, each {"kind": set_transition|add_transition|remove_transition|add_event|rename_event|set_event_flags|remove_event|add_variable|remove_variable|set_clip_animation|rename_variable|set_start_state|add_state|remove_state|set_binding|add_binding|remove_binding|set_generator_field|add_blend_child|remove_blend_child|add_selector_child|remove_selector_child|remove_subtree|add_clip|add_blender|add_selector|add_modifier, ...}. out_report is {ok, applied, size, before, after} with the validation of the source and of the result; a refusal is "edit N: reason" and the result is refused when any validation code has more errors than the source. */
RADICLE_API radicle_status radicle_hkx_behavior_edit(const uint8_t* bytes,
                                                     size_t size,
                                                     const char* edits_json,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size,
                                                     uint8_t** out_report,
                                                     size_t* out_report_size);

/* Requires a behaviour packfile. out_json is UTF-8 JSON {"graph_name","root_node","events","variables","nodes","state_machines","states","transitions","clips","blenders","blend_children","edges","bindings","validation"} with every row of every table; validation is the radicle_hkx_behavior_validate report. */
RADICLE_API radicle_status radicle_hkx_behavior_authoring_json(const uint8_t* bytes,
                                                               size_t size,
                                                               uint8_t** out_json,
                                                               size_t* out_size);
/* Requires a packfile. out_json is {object_count, has_root, variants:[{name, declared_class, class_name, object, signature, layout_known}], scene_objects:[{class_name, object, signature, size, layout_known}], unknown_classes, diagnostics, metadata:{decoded, reason}}. */
RADICLE_API radicle_status radicle_hkx_scene_json(const uint8_t* bytes,
                                                  size_t size,
                                                  uint8_t** out_json,
                                                  size_t* out_size);

/* Requires a template clip packfile, a skeleton packfile, a .glb or .gltf path whose external buffers stay in its folder, and options_json NULL or {"animation", "skin", "replace_annotations", "replace_motion", "add_tracks"}. Success is {"ok":true,"report":{...}} with the new packfile in out_bytes; a refused import or save still answers RADICLE_STATUS_OK with empty out_bytes and {"ok":false,"error":"HkxGltfImport"|"HkxGltfSave","message"}. */
RADICLE_API radicle_status radicle_hkx_gltf_save(const uint8_t* template_bytes,
                                                 size_t template_size,
                                                 const uint8_t* skeleton_bytes,
                                                 size_t skeleton_size,
                                                 const char* gltf_path,
                                                 const char* options_json,
                                                 uint8_t** out_bytes,
                                                 size_t* out_size,
                                                 uint8_t** out_report,
                                                 size_t* out_report_size);

/* Requires two skeleton packfiles, a clip packfile made for the source skeleton (NULL when previewing), a calibration pose clip for each skeleton or neither (both NULL), and options_json NULL or {"bone_map":[{"source","target"}], "match_names", "preview", "feet":[{"root","middle","end"}], "grips":[{"root","middle","end","anchor","hold_within","release_beyond"}]}; limb names are target bones and the two grip distances come together or not at all. PC and PS4 inputs are read; the output is PC. out_report is {ok, status, message, source_skeleton, target_skeleton, source_bones, target_bones, mapped, unmatched_source, unmatched_target, clips, frames, tracks, scale, additive, converted_from_ps4, limbs_skipped, unreached, readback_position, readback_rotation}. out_bytes holds the retargeted packfile only when ok is true and preview is not set; a refusal still answers RADICLE_STATUS_OK. */
RADICLE_API radicle_status radicle_hkx_retarget(const uint8_t* clip_bytes,
                                                size_t clip_size,
                                                const uint8_t* source_skeleton_bytes,
                                                size_t source_skeleton_size,
                                                const uint8_t* target_skeleton_bytes,
                                                size_t target_skeleton_size,
                                                const uint8_t* source_pose_bytes,
                                                size_t source_pose_size,
                                                const uint8_t* target_pose_bytes,
                                                size_t target_pose_size,
                                                const char* options_json,
                                                uint8_t** out_bytes,
                                                size_t* out_size,
                                                uint8_t** out_report,
                                                size_t* out_report_size);

/* Requires a packfile holding one non-additive clip and its binding, the skeleton packfile it plays on (exactly one
 * root bone), and options_json NULL or {"name"}. Success is {"ok":true,"report":{...}} with a binary glTF 2.0 (.glb) in
 * out_bytes; a refused export still answers RADICLE_STATUS_OK with empty out_bytes and
 * {"ok":false,"error":"HkxGltfExport","message"}. */
RADICLE_API radicle_status radicle_hkx_gltf_export(const uint8_t* clip_bytes, size_t clip_size,
                                                   const uint8_t* skeleton_bytes, size_t skeleton_size,
                                                   const char* options_json, uint8_t** out_bytes, size_t* out_size,
                                                   uint8_t** out_report, size_t* out_report_size);

/* Requires a behaviour packfile. out_report is UTF-8 JSON {"errors","warnings","issue_total","issues":[{"severity","code","table","index","message"}]} with at most 2000 issues. */
RADICLE_API radicle_status radicle_hkx_behavior_validate(const uint8_t* bytes,
                                                         size_t size,
                                                         uint8_t** out_report,
                                                         size_t* out_report_size);

/* Requires a packfile and options_json NULL or an object {"target_version": text, "pointer_size": 0|4|8, "layout": "pc"|"ps4"}. A missing or empty target_version keeps the file's own Havok version and pointer_size 0 converts by version, while 4 or 8 re-lays the file out at that pointer width and never changes the version. layout rewrites an 8-byte hk_2014.1.0-r1 file with the PC or PS4 member layout, cannot be combined with pointer_size, and returns a file already in that layout unchanged. A conversion that is refused still answers RADICLE_STATUS_OK: out_bytes is empty and out_report is {ok, status, reason, source_version, target_version, same_version, evidence, objects, changed_total, changes, diagnostics, relaid_out, round_trip_checked, ...}. */
RADICLE_API radicle_status radicle_hkx_convert(const uint8_t* bytes,
                                               size_t size,
                                               const char* options_json,
                                               uint8_t** out_bytes,
                                               size_t* out_size,
                                               uint8_t** out_report,
                                               size_t* out_report_size);

/* Requires at least the first 96 bytes; the version text is e.g. hk_2014.1.0-r1, and a file with none is RADICLE_STATUS_NOT_FOUND. */
RADICLE_API radicle_status radicle_hkx_probe_version(const uint8_t* bytes,
                                                     size_t size,
                                                     uint8_t** out_bytes,
                                                     size_t* out_size);

#ifdef __cplusplus
}
#endif
