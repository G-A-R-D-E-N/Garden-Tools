#!/usr/bin/env python3
"""Fail when a Radicle C ABI export is neither routed through an exception guard nor trivially no-throw."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCES = sorted((ROOT / "Radicle" / "src" / "c_api").rglob("*.cpp"))
CATCH_ALL = "catch (...)"
MIN_EXPORTS = 1500
GUARD_SEEDS = frozenset({"guard_exceptions", "guard_io_exceptions", "guarded"})
NOTHROW_CALLS = frozenset({"clear_error", "fail", "free", "malloc", "size", "c_str", "all_present", "zero_outs"})
# Constraint: these exports predate the check (BT-29); remove an entry once it routes through a guard helper.
ALLOWLIST = frozenset({
    "radicle_asset_list_get",
    "radicle_assets_archive_count",
    "radicle_assets_get_archive",
    "radicle_assets_root_count",
    "radicle_ba2_close",
    "radicle_ba2_get_entry",
    "radicle_ba2_get_info",
    "radicle_ba2_identical_get",
    "radicle_ba2_pack_get_part",
    "radicle_barter_evaluate_prices",
    "radicle_bk2_container_get_info",
    "radicle_bk2_decoder_get_info",
    "radicle_ccc_read",
    "radicle_climate_moon_phase",
    "radicle_climate_volatility_hold_hours",
    "radicle_collision_names_layer",
    "radicle_collision_names_layer_collides_with",
    "radicle_collision_names_material",
    "radicle_collision_plain_body_owner",
    "radicle_collision_plain_read_body",
    "radicle_collision_plain_read_shape",
    "radicle_collision_plain_shape_indices",
    "radicle_collision_plain_shape_points",
    "radicle_collision_plain_shape_triangle_materials",
    "radicle_companion_affinity_classify",
    "radicle_condition_function_id",
    "radicle_condition_function_info",
    "radicle_dds_decode_rgba",
    "radicle_dds_decode_rgba_face",
    "radicle_default_object_manager_lookup",
    "radicle_effect_record_field",
    "radicle_effect_record_link",
    "radicle_effect_record_text",
    "radicle_enable_parent_flag_table",
    "radicle_env_find_plugin",
    "radicle_env_get_plugin_info",
    "radicle_env_plugin_count",
    "radicle_env_plugin_master",
    "radicle_exterior_cell_coordinate_valid",
    "radicle_free_destructible_group",
    "radicle_free_quest_properties",
    "radicle_hkx_animation_annotation_count",
    "radicle_hkx_animation_annotation_text",
    "radicle_hkx_animation_annotation_time",
    "radicle_hkx_animation_annotation_track_name",
    "radicle_hkx_animation_class_name",
    "radicle_hkx_animation_float_tracks",
    "radicle_hkx_animation_track_flags",
    "radicle_hkx_binding_float_track_to_float_slot",
    "radicle_hkx_binding_original_skeleton_name",
    "radicle_hkx_binding_partitions",
    "radicle_hkx_binding_transform_track_to_bone",
    "radicle_hkx_character_animation_count",
    "radicle_hkx_character_animation_name",
    "radicle_hkx_character_behavior_name",
    "radicle_hkx_character_rig_name",
    "radicle_hkx_clip_role_entry",
    "radicle_hkx_clip_role_name",
    "radicle_hkx_clip_role_read_info",
    "radicle_hkx_plain_clip_event_name",
    "radicle_hkx_plain_clip_event_time",
    "radicle_hkx_plain_clip_track_bone",
    "radicle_hkx_project_chain_animation_read_info",
    "radicle_hkx_project_chain_animation_text",
    "radicle_hkx_project_chain_link_read_info",
    "radicle_hkx_project_chain_link_text",
    "radicle_hkx_project_chain_problem",
    "radicle_hkx_project_chain_root",
    "radicle_hkx_project_chain_warning",
    "radicle_hkx_project_character_count",
    "radicle_hkx_project_character_name",
    "radicle_hkx_read_animation_header",
    "radicle_hkx_read_binding_header",
    "radicle_hkx_read_motion_header",
    "radicle_hkx_scalar_list_read_info",
    "radicle_hkx_scalar_list_text",
    "radicle_hkx_skeleton_bone_count",
    "radicle_hkx_skeleton_bone_lock_translation",
    "radicle_hkx_skeleton_bone_name",
    "radicle_hkx_skeleton_bone_parent",
    "radicle_hkx_skeleton_bone_pose",
    "radicle_hkx_skeleton_float_slot",
    "radicle_hkx_skeleton_float_slot_count",
    "radicle_hkx_skeleton_local_frame",
    "radicle_hkx_skeleton_local_frame_count",
    "radicle_hkx_skeleton_name",
    "radicle_hkx_skeleton_partition",
    "radicle_hkx_skeleton_partition_count",
    "radicle_hkx_skeleton_reference_floats",
    "radicle_imad_eval_color",
    "radicle_imad_eval_scalar",
    "radicle_impact_data_set_find_impact",
    "radicle_ini_entry_count",
    "radicle_ini_section_count",
    "radicle_land_blend_weight_at",
    "radicle_land_height_at",
    "radicle_light_describe_flags",
    "radicle_load_order_assemble",
    "radicle_lockpick_evaluate_difficulty",
    "radicle_material_file_field_type",
    "radicle_material_file_get_color3",
    "radicle_material_file_version",
    "radicle_mo2_asset_roots",
    "radicle_mo2_instance_read",
    "radicle_mo2_plugin_paths",
    "radicle_mo2_profile_read",
    "radicle_movie_close",
    "radicle_movie_frame_error",
    "radicle_navmesh_edge_link_usable",
    "radicle_navmesh_triangle_edge_is_extra",
    "radicle_nif_anim_controlled_count",
    "radicle_nif_anim_read_controlled",
    "radicle_nif_anim_read_manager",
    "radicle_nif_anim_read_sequence",
    "radicle_nif_collision_block",
    "radicle_nif_collision_body_id",
    "radicle_nif_collision_bytes",
    "radicle_nif_collision_flags",
    "radicle_nif_collision_owner_block",
    "radicle_nif_collision_owner_count",
    "radicle_nif_collision_owner_read",
    "radicle_nif_collision_system_ref",
    "radicle_nif_collision_target_block",
    "radicle_nif_collision_target_node",
    "radicle_nif_collision_type",
    "radicle_nif_node_block",
    "radicle_nif_node_children",
    "radicle_nif_node_count",
    "radicle_nif_node_for_block",
    "radicle_nif_node_name",
    "radicle_nif_node_parent",
    "radicle_nif_node_transform",
    "radicle_nif_node_type",
    "radicle_nif_node_value",
    "radicle_nif_particles_block",
    "radicle_nif_particles_field",
    "radicle_nif_shader_flag_count",
    "radicle_nif_shader_flag_name",
    "radicle_nif_shape_bitangents",
    "radicle_nif_shape_block",
    "radicle_nif_shape_bone_count",
    "radicle_nif_shape_bone_indices",
    "radicle_nif_shape_bone_name",
    "radicle_nif_shape_bone_transform",
    "radicle_nif_shape_colors",
    "radicle_nif_shape_material",
    "radicle_nif_shape_name",
    "radicle_nif_shape_normals",
    "radicle_nif_shape_parent_node",
    "radicle_nif_shape_positions",
    "radicle_nif_shape_refs",
    "radicle_nif_shape_skinned",
    "radicle_nif_shape_tangents",
    "radicle_nif_shape_texture",
    "radicle_nif_shape_texture_count",
    "radicle_nif_shape_triangles",
    "radicle_nif_shape_uvs",
    "radicle_nif_shape_vertex_count",
    "radicle_nif_shape_warning",
    "radicle_nif_shape_weights",
    "radicle_nif_skin_scan",
    "radicle_official_plugins",
    "radicle_package_location_type_name",
    "radicle_package_procedure_name",
    "radicle_package_target_type_name",
    "radicle_papyrus_lifecycle_get_counters",
    "radicle_papyrus_lifecycle_handle",
    "radicle_papyrus_line_column_to_offset",
    "radicle_papyrus_native_call_self",
    "radicle_papyrus_quest_startup_result_destroy",
    "radicle_papyrus_runtime_detach",
    "radicle_papyrus_runtime_failure",
    "radicle_papyrus_runtime_get_property",
    "radicle_papyrus_runtime_get_variable",
    "radicle_papyrus_runtime_instance_state",
    "radicle_papyrus_runtime_lifecycle",
    "radicle_papyrus_runtime_set_diagnostics_enabled",
    "radicle_papyrus_runtime_unregister",
    "radicle_papyrus_value_array_get",
    "radicle_papyrus_value_bool",
    "radicle_papyrus_value_float",
    "radicle_papyrus_value_int",
    "radicle_papyrus_value_none",
    "radicle_papyrus_value_object",
    "radicle_papyrus_value_struct_get",
    "radicle_papyrus_value_struct_set",
    "radicle_parse_reference_remap_list",
    "radicle_pex_call_operand_role",
    "radicle_pex_callgraph_call",
    "radicle_pex_callgraph_unresolved",
    "radicle_pex_chain_report_get",
    "radicle_placed_ref_flag_table",
    "radicle_plugin_add_master_detailed",
    "radicle_plugin_clean_unused_masters",
    "radicle_plugin_compact_to_esl_detailed",
    "radicle_plugin_create_delta_patch",
    "radicle_plugin_delete_local_record",
    "radicle_plugin_history_redo_count",
    "radicle_plugin_history_revision",
    "radicle_plugin_history_undo_count",
    "radicle_plugin_list_read",
    "radicle_plugin_mark_override_deleted",
    "radicle_plugin_set_hedr_next_form_id",
    "radicle_plugin_set_record_flags",
    "radicle_plugin_undelete_and_disable_reference",
    "radicle_previs_issue_name",
    "radicle_previs_report_cell",
    "radicle_previs_report_issue",
    "radicle_previs_report_outdated_issue",
    "radicle_previs_report_problem",
    "radicle_previs_report_skip",
    "radicle_previs_report_summary",
    "radicle_quest_runtime_properties",
    "radicle_quest_runtime_rows",
    "radicle_radio_signal_strength",
    "radicle_record_flag_table",
    "radicle_record_payload_info",
    "radicle_runtime_snapshot_drawn_at",
    "radicle_runtime_snapshot_entry_at",
    "radicle_runtime_snapshot_entry_extra_at",
    "radicle_runtime_snapshot_hash",
    "radicle_save_header_get_info",
    "radicle_scene_action_type_name",
    "radicle_schedule_window",
    "radicle_script_set_get",
    "radicle_seq_entry_form_id",
    "radicle_sound_big_rumble_send",
    "radicle_sound_frequency_factor",
    "radicle_sound_is_looping",
    "radicle_sound_sidechain_send",
    "radicle_sound_small_rumble_send",
    "radicle_speech_check_evaluate",
    "radicle_string_source_for",
    "radicle_strings_lookup",
    "radicle_strings_table_path",
    "radicle_swf_abc_call_at",
    "radicle_swf_abc_class_at",
    "radicle_swf_abc_class_count",
    "radicle_swf_abc_class_interface",
    "radicle_swf_abc_class_method",
    "radicle_swf_abc_function_at",
    "radicle_swf_abc_function_count",
    "radicle_swf_abc_info_at",
    "radicle_swf_abc_method_at",
    "radicle_swf_abc_method_count",
    "radicle_swf_abc_multiname_at",
    "radicle_swf_abc_script_at",
    "radicle_swf_abc_script_count",
    "radicle_swf_as3_issue_at",
    "radicle_swf_bitmap_at",
    "radicle_swf_font_advance_at",
    "radicle_swf_font_glyph_at",
    "radicle_swf_font_glyph_count",
    "radicle_swf_font_glyph_record_at",
    "radicle_swf_font_kerning_at",
    "radicle_swf_font_metrics_at",
    "radicle_swf_frames_instance_at",
    "radicle_swf_frames_instance_count",
    "radicle_swf_frames_instance_effects",
    "radicle_swf_frames_instance_filter_at",
    "radicle_swf_frames_timeline_at",
    "radicle_swf_frames_timeline_count",
    "radicle_swf_get_info",
    "radicle_swf_history_redo_count",
    "radicle_swf_history_revision",
    "radicle_swf_history_undo_count",
    "radicle_swf_jpeg_at",
    "radicle_swf_jpeg_tables_at",
    "radicle_swf_layout_font_at",
    "radicle_swf_layout_font_code_at",
    "radicle_swf_layout_get_info",
    "radicle_swf_layout_row_at",
    "radicle_swf_layout_state_at",
    "radicle_swf_morph_at",
    "radicle_swf_morph_end_record_at",
    "radicle_swf_morph_fill_at",
    "radicle_swf_morph_fill_stop_at",
    "radicle_swf_morph_frame_count",
    "radicle_swf_morph_frame_record_at",
    "radicle_swf_morph_line_at",
    "radicle_swf_morph_line_fill_at",
    "radicle_swf_morph_line_fill_stop_at",
    "radicle_swf_morph_start_record_at",
    "radicle_swf_shape_at",
    "radicle_swf_shape_fill_at",
    "radicle_swf_shape_fill_stop_at",
    "radicle_swf_shape_line_at",
    "radicle_swf_shape_line_fill_at",
    "radicle_swf_shape_line_fill_stop_at",
    "radicle_swf_shape_record_at",
    "radicle_swf_sound_at",
    "radicle_swf_start_sound_at",
    "radicle_swf_tag_at",
    "radicle_swf_tag_payload",
    "radicle_vats_compute_ap_cost",
    "radicle_vats_compute_crit_fill",
    "radicle_vats_compute_hit_chance",
    "radicle_vats_compute_limb_damage",
    "radicle_vmad_node_child",
    "radicle_vmad_node_child_node",
    "radicle_vmad_scripts_element",
    "radicle_vocab_name",
    "radicle_weather_transition_hours",
})

TOKENS = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', re.S)
HEAD = re.compile(r'\b(\w+)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?\{')
CALL = re.compile(r'\b([A-Za-z_][\w:]*)\s*\(')
CATCH_ALL_BLOCK = re.compile(r'\bcatch\s*\(\s*\.\.\.\s*\)')
DEFINITION_CONTEXT = re.compile(r'(?:\b(?!(?:return|throw|new|delete|else|case|co_return)\b)\w+|[*&>])\s*$')
NOT_FUNCTIONS = frozenset({"if", "for", "while", "switch", "catch", "return", "sizeof", "decltype", "constexpr"})


def blank(text):
    def repl(match):
        token = match.group(0)
        if token.startswith(("//", "/*")):
            return re.sub(r"[^\n]", " ", token)
        return token[0] + re.sub(r"[^\n]", " ", token[1:-1]) + token[-1]

    return TOKENS.sub(repl, text)


def body_end(code, open_at):
    depth = 0
    for index in range(open_at, len(code)):
        if code[index] == "{":
            depth += 1
        elif code[index] == "}":
            depth -= 1
            if depth == 0:
                return index
    return len(code) - 1


def calls(body):
    names = {name.rsplit("::", 1)[-1] for name in CALL.findall(body)} - NOT_FUNCTIONS
    if CATCH_ALL_BLOCK.search(body):
        names.add(CATCH_ALL)
    return names


def definitions(raw):
    code = blank(raw)
    found = []
    for match in HEAD.finditer(code):
        name = match.group(1)
        if name in NOT_FUNCTIONS or not DEFINITION_CONTEXT.search(code[max(0, match.start(1) - 200):match.start(1)]):
            continue
        end = body_end(code, match.end() - 1)
        found.append((name, raw.count("\n", 0, match.start(1)) + 1, calls(code[match.end():end])))
    return found


def guard_helpers(defs):
    helpers = set(GUARD_SEEDS)
    grew = True
    while grew:
        grew = False
        for name, _, body_calls in defs:
            if name in helpers or name.startswith("radicle_") or not body_calls & helpers:
                continue
            helpers.add(name)
            grew = True
    return helpers


def unguarded_exports():
    per_file = [(path.relative_to(ROOT).as_posix(), definitions(path.read_text(encoding="utf-8", errors="replace")))
                for path in SOURCES]
    helpers = guard_helpers([definition for _, defs in per_file for definition in defs])
    found = []
    exports = []
    for path, defs in per_file:
        for name, line, body_calls in defs:
            if not name.startswith("radicle_"):
                continue
            exports.append(name)
            if body_calls & helpers or CATCH_ALL in body_calls or body_calls <= NOTHROW_CALLS:
                continue
            found.append((path, line, name))
    return exports, found


def main():
    exports, found = unguarded_exports()
    if len(exports) < MIN_EXPORTS:
        sys.exit(f"::error::only {len(exports)} C ABI exports parsed, expected at least {MIN_EXPORTS}; "
                 "the definition parser is broken")
    unlisted = [entry for entry in found if entry[2] not in ALLOWLIST]
    unguarded_names = {name for _, _, name in found}
    stale = sorted(ALLOWLIST - unguarded_names)
    for path, line, name in unlisted:
        print(f"::error::C ABI export is not exception-guarded: {path}:{line}: {name}")
    for name in stale:
        print(f"::error::allowlisted C ABI export is guarded or gone, remove it from ALLOWLIST: {name}")
    print(f"c api exports: {len(exports)}, unguarded: {len(found)}, "
          f"unlisted unguarded: {len(unlisted)}, stale allowlist entries: {len(stale)}")
    return 1 if unlisted or stale else 0


if __name__ == "__main__":
    sys.exit(main())
