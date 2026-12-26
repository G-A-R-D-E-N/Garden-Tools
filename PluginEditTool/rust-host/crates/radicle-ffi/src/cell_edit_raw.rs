use std::ffi::c_char;

use libloading::Library;

use crate::cell_read_raw::{RadicleLandBlend, RadicleLandHeights, RadicleLandPaint};
use crate::cells_raw::{RadicleByteColor, RadicleFormKey};
use crate::hkx_raw::RadicleAssetStack;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::try_load_sym;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleLinkedReferenceEdit {
    pub keyword: RadicleFormKey,
    pub reference: RadicleFormKey,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadiclePlacedEdit {
    pub has_transform: i32,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub has_scale: i32,
    pub has_scale_value: i32,
    pub scale: f32,
    pub has_editor_id: i32,
    pub editor_id: *const c_char,
    pub has_record_flags: i32,
    pub record_flags: u32,
    pub has_comments: i32,
    pub comments: *const c_char,
    pub has_location_reference: i32,
    pub location_reference: RadicleFormKey,
    pub has_ownership: i32,
    pub owner: RadicleFormKey,
    pub no_crime: i32,
    pub has_faction_rank: i32,
    pub faction_rank: i32,
    pub has_enable_parent: i32,
    pub enable_parent: RadicleFormKey,
    pub enable_parent_flags: u8,
    pub has_linked_references: i32,
    pub linked_references: *const RadicleLinkedReferenceEdit,
    pub linked_reference_count: usize,
    pub has_teleport: i32,
    pub teleport_door: RadicleFormKey,
    pub teleport_position: [f32; 3],
    pub teleport_rotation: [f32; 3],
    pub has_primitive: i32,
    pub primitive_bounds: [f32; 3],
    pub primitive_type: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadiclePlacedEditResult {
    pub status: i32,
    pub copied_from: *const c_char,
    pub relocated: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct RadicleDuplicateOptions {
    pub offset_position: [f32; 3],
    pub offset_rotation: [f32; 3],
    pub keep_editor_id: i32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleCellLightingEdit {
    pub has_ambient: i32,
    pub ambient: RadicleByteColor,
    pub has_directional: i32,
    pub directional: RadicleByteColor,
    pub has_fog_near_color: i32,
    pub fog_near_color: RadicleByteColor,
    pub has_fog_near: i32,
    pub fog_near: f32,
    pub has_fog_far: i32,
    pub fog_far: f32,
    pub has_directional_rotation_xy: i32,
    pub directional_rotation_xy: i32,
    pub has_directional_rotation_z: i32,
    pub directional_rotation_z: i32,
    pub has_directional_fade: i32,
    pub directional_fade: f32,
    pub has_fog_clip_distance: i32,
    pub fog_clip_distance: f32,
    pub has_fog_power: i32,
    pub fog_power: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleCellEdit {
    pub has_flags: i32,
    pub flags: u16,
    pub has_lighting: i32,
    pub lighting: RadicleCellLightingEdit,
    pub has_lighting_template: i32,
    pub lighting_template: RadicleFormKey,
    pub has_water_height: i32,
    pub water_height: f32,
    pub has_water: i32,
    pub water: RadicleFormKey,
    pub has_image_space: i32,
    pub image_space: RadicleFormKey,
    pub has_encounter_zone: i32,
    pub encounter_zone: RadicleFormKey,
    pub has_location: i32,
    pub location: RadicleFormKey,
    pub has_acoustic_space: i32,
    pub acoustic_space: RadicleFormKey,
    pub has_music_type: i32,
    pub music_type: RadicleFormKey,
    pub has_sky_weather_region: i32,
    pub sky_weather_region: RadicleFormKey,
    pub has_god_rays: i32,
    pub god_rays: RadicleFormKey,
    pub has_lock_list: i32,
    pub lock_list: RadicleFormKey,
    pub has_owner: i32,
    pub owner: RadicleFormKey,
    pub has_owner_rank: i32,
    pub owner_rank: i32,
    pub has_regions: i32,
    pub regions: *const RadicleFormKey,
    pub region_count: usize,
}

macro_rules! zeroed_default {
    ($($ty:ty),*) => {$(
        impl Default for $ty {
            fn default() -> Self {
                unsafe { std::mem::zeroed() }
            }
        }
    )*};
}
zeroed_default!(
    RadicleLinkedReferenceEdit,
    RadiclePlacedEdit,
    RadiclePlacedEditResult,
    RadicleCellLightingEdit,
    RadicleCellEdit
);

pub(crate) type FnEditPlacedReference = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    reference: RadicleFormKey,
    edit: *const RadiclePlacedEdit,
    out_result: *mut RadiclePlacedEditResult,
) -> i32;
pub(crate) type FnEditPlacedReferenceJson = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    reference: RadicleFormKey,
    edit: *const RadiclePlacedEdit,
    extras_json: *const c_char,
    out_result: *mut RadiclePlacedEditResult,
) -> i32;
pub(crate) type FnDeleteCell = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_references: *mut usize,
    out_navmeshes: *mut usize,
) -> i32;
pub(crate) type FnEnvFromPlugin =
    unsafe extern "C" fn(plugin: *const RadiclePlugin, out_env: *mut *mut RadicleEnv) -> i32;
pub(crate) type FnEditNavmesh = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    assets: *const RadicleAssetStack,
    op: *const c_char,
    cell: RadicleFormKey,
    navmesh: RadicleFormKey,
    params_json: *const c_char,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub(crate) type FnDuplicatePlacedReference = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    reference: RadicleFormKey,
    options: *const RadicleDuplicateOptions,
    out_status: *mut i32,
    out_new: *mut RadicleFormKey,
) -> i32;
pub(crate) type FnPatchEnvKeyStatus = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnEditCell = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    edit: *const RadicleCellEdit,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnSetCellEditorId = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    editor_id: *const c_char,
    out_status: *mut i32,
) -> i32;
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub(crate) struct RadicleCellMoveResult {
    pub(crate) status: i32,
    pub(crate) relocated: i32,
    pub(crate) incoming_teleports_updated: usize,
    pub(crate) navmesh_links_updated: i32,
}
pub(crate) type FnMoveCellToGrid = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    x: i32,
    y: i32,
    out_result: *mut RadicleCellMoveResult,
) -> i32;
pub(crate) type FnSetPlacedPersistent = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    reference: RadicleFormKey,
    persistent: i32,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnCreateInteriorCell = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    editor_id: *const c_char,
    out_key: *mut RadicleFormKey,
) -> i32;
#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub(crate) struct RadicleExteriorCellCreation {
    pub(crate) worldspace: RadicleFormKey,
    pub(crate) x: i32,
    pub(crate) y: i32,
    pub(crate) editor_id: *const c_char,
    pub(crate) flags: u16,
}

pub(crate) type FnCreateExteriorCell = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    creation: *const RadicleExteriorCellCreation,
    out_key: *mut RadicleFormKey,
) -> i32;
pub(crate) type FnPlaceReference = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    base: RadicleFormKey,
    position: *const f32,
    rotation: *const f32,
    persistent: i32,
    initially_disabled: i32,
    has_scale: i32,
    scale: f32,
    editor_id: *const c_char,
    out_key: *mut RadicleFormKey,
) -> i32;
pub(crate) type FnPluginRecordScalarText = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    index: usize,
    out_text: *mut *mut c_char,
) -> i32;
pub(crate) type FnFreeText = unsafe extern "C" fn(text: *mut c_char);

#[repr(C)]
pub struct RadiclePatchLand {
    pub land: RadicleFormKey,
    pub heights: RadicleLandHeights,
    pub paint: RadicleLandPaint,
    pub blend: RadicleLandBlend,
    pub internal: *mut std::ffi::c_void,
}

pub(crate) type FnCellLand = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_land: *mut *mut RadiclePatchLand,
) -> i32;

pub(crate) type FnFreePatchLand = unsafe extern "C" fn(land: *mut RadiclePatchLand);

pub(crate) type FnSetCellLandHeights = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    heights: *const f32,
    count: usize,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnSetWorldProperties = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    world: RadicleFormKey,
    changes_json: *const c_char,
    out_status: *mut i32,
    out_copied_from: *mut *const c_char,
) -> i32;
pub(crate) type FnPlanSettlementBlueprint = unsafe extern "C" fn(
    env: *const RadicleEnv,
    blueprint_path: *const c_char,
    has_cell: i32,
    cell: RadicleFormKey,
    out_report_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnApplySettlementBlueprint = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    blueprint_path: *const c_char,
    has_cell: i32,
    cell: RadicleFormKey,
    out_report_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnSetCellLandPaint = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    paint: *const RadicleLandPaint,
    out_status: *mut i32,
) -> i32;

#[repr(C)]
#[derive(Default)]
pub(crate) struct RadicleCellDuplicateResult {
    pub(crate) cell: RadicleFormKey,
    pub(crate) references: usize,
    pub(crate) navmeshes_skipped: usize,
}

pub(crate) type FnDuplicateInteriorCell = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    editor_id: *const c_char,
    out_result: *mut RadicleCellDuplicateResult,
) -> i32;
pub(crate) type FnCreateWorldspace = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    editor_id: *const c_char,
    out_worldspace: *mut RadicleFormKey,
    out_persistent_cell: *mut RadicleFormKey,
) -> i32;

#[repr(C)]
pub(crate) struct RadiclePasteItem {
    pub(crate) reference: RadicleFormKey,
    pub(crate) position: [f32; 3],
    pub(crate) rotation: [f32; 3],
}

pub(crate) type FnPastePlacedReferences = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    target_cell: RadicleFormKey,
    items: *const RadiclePasteItem,
    count: usize,
    out_status: *mut i32,
    out_failed_index: *mut usize,
    out_new_references: *mut *mut RadicleFormKey,
) -> i32;
pub(crate) type FnFreeKeyArray = unsafe extern "C" fn(keys: *mut RadicleFormKey);

pub(crate) struct CellEditFns {
    pub(crate) paste_placed_references: Option<FnPastePlacedReferences>,
    pub(crate) free_form_keys: Option<FnFreeKeyArray>,
    pub(crate) edit_placed_reference_json: Option<FnEditPlacedReferenceJson>,
    pub(crate) delete_cell: Option<FnDeleteCell>,
    pub(crate) edit_navmesh: Option<FnEditNavmesh>,
    pub(crate) env_from_plugin: Option<FnEnvFromPlugin>,
    pub(crate) duplicate_interior_cell: Option<FnDuplicateInteriorCell>,
    pub(crate) create_worldspace: Option<FnCreateWorldspace>,
    pub(crate) set_world_properties: Option<FnSetWorldProperties>,
    pub(crate) plan_settlement_blueprint: Option<FnPlanSettlementBlueprint>,
    pub(crate) apply_settlement_blueprint: Option<FnApplySettlementBlueprint>,
    pub(crate) cell_land: Option<FnCellLand>,
    pub(crate) free_patch_land: Option<FnFreePatchLand>,
    pub(crate) set_cell_land_heights: Option<FnSetCellLandHeights>,
    pub(crate) set_cell_land_paint: Option<FnSetCellLandPaint>,
    pub(crate) edit_placed_reference: Option<FnEditPlacedReference>,
    pub(crate) duplicate_placed_reference: Option<FnDuplicatePlacedReference>,
    pub(crate) delete_placed_reference: Option<FnPatchEnvKeyStatus>,
    pub(crate) edit_cell: Option<FnEditCell>,
    pub(crate) set_cell_editor_id: Option<FnSetCellEditorId>,
    pub(crate) move_cell_to_grid: Option<FnMoveCellToGrid>,
    pub(crate) set_placed_persistent: Option<FnSetPlacedPersistent>,
    pub(crate) create_interior_cell: Option<FnCreateInteriorCell>,
    pub(crate) create_exterior_cell: Option<FnCreateExteriorCell>,
    pub(crate) place_reference: Option<FnPlaceReference>,
    pub(crate) record_scalar_text: Option<FnPluginRecordScalarText>,
    pub(crate) free_text: Option<FnFreeText>,
}

impl CellEditFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                paste_placed_references: try_load_sym(library, "radicle_plugin_paste_placed_references"),
                free_form_keys: try_load_sym(library, "radicle_free_form_keys"),
                edit_placed_reference_json: try_load_sym(library, "radicle_plugin_edit_placed_reference_json"),
                delete_cell: try_load_sym(library, "radicle_plugin_delete_cell"),
                edit_navmesh: try_load_sym(library, "radicle_plugin_edit_navmesh"),
                env_from_plugin: try_load_sym(library, "radicle_env_from_plugin"),
                duplicate_interior_cell: try_load_sym(library, "radicle_plugin_duplicate_interior_cell"),
                create_worldspace: try_load_sym(library, "radicle_plugin_create_worldspace"),
                set_world_properties: try_load_sym(library, "radicle_plugin_set_world_properties"),
                plan_settlement_blueprint: try_load_sym(library, "radicle_env_plan_settlement_blueprint"),
                apply_settlement_blueprint: try_load_sym(library, "radicle_plugin_apply_settlement_blueprint"),
                cell_land: try_load_sym(library, "radicle_plugin_cell_land"),
                free_patch_land: try_load_sym(library, "radicle_patch_land_free"),
                set_cell_land_heights: try_load_sym(library, "radicle_plugin_set_cell_land_heights"),
                set_cell_land_paint: try_load_sym(library, "radicle_plugin_set_cell_land_paint"),
                edit_placed_reference: try_load_sym(library, "radicle_plugin_edit_placed_reference"),
                duplicate_placed_reference: try_load_sym(
                    library,
                    "radicle_plugin_duplicate_placed_reference",
                ),
                delete_placed_reference: try_load_sym(
                    library,
                    "radicle_plugin_delete_placed_reference",
                ),
                edit_cell: try_load_sym(library, "radicle_plugin_edit_cell"),
                set_cell_editor_id: try_load_sym(library, "radicle_plugin_set_cell_editor_id"),
                move_cell_to_grid: try_load_sym(library, "radicle_plugin_move_cell_to_grid"),
                set_placed_persistent: try_load_sym(library, "radicle_plugin_set_placed_persistent"),
                create_interior_cell: try_load_sym(library, "radicle_plugin_create_interior_cell"),
                create_exterior_cell: try_load_sym(library, "radicle_plugin_create_exterior_cell"),
                place_reference: try_load_sym(library, "radicle_plugin_place_reference"),
                record_scalar_text: try_load_sym(library, "radicle_plugin_record_scalar_text"),
                free_text: try_load_sym(library, "radicle_free_text"),
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::{align_of, size_of};

    #[test]
    fn edit_structs_follow_c_layout_on_64_bit() {
        if size_of::<usize>() != 8 {
            return;
        }
        assert_eq!(size_of::<RadicleFormKey>(), 16);
        assert_eq!(size_of::<RadicleLinkedReferenceEdit>(), 32);
        assert_eq!(size_of::<RadicleDuplicateOptions>(), 28);
        assert_eq!(size_of::<RadiclePlacedEditResult>(), 24);
        assert_eq!(align_of::<RadiclePlacedEdit>(), 8);
        assert_eq!(size_of::<RadicleCellLightingEdit>(), 80);
        // Regression: a result struct that does not match radicle_cell_move_result is written out of bounds.
        assert_eq!(size_of::<RadicleCellMoveResult>(), 24);
    }
}
