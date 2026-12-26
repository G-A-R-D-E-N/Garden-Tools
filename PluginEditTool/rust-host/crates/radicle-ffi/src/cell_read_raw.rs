use std::ffi::{c_char, c_void};

use libloading::Library;

use crate::cells_raw::{RadicleFormKey, RadicleNavmeshTriangle, RadicleRecord};
use crate::papyrus_raw::{RadicleScriptElement, RadicleScriptStruct};
use crate::preview_raw::RadicleCellView;
use crate::raw::RadicleEnv;
use crate::try_load_sym;

pub(crate) const LAND_GRID: usize = 33;
pub(crate) const LAND_VERTICES: usize = LAND_GRID * LAND_GRID;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleLandHeights {
    pub has_heights: i32,
    pub base: f32,
    pub heights: [f32; LAND_VERTICES],
}

impl Default for RadicleLandHeights {
    fn default() -> Self {
        Self {
            has_heights: 0,
            base: 0.0,
            heights: [0.0; LAND_VERTICES],
        }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleLandBlendLayer {
    pub texture: RadicleFormKey,
    pub weights: *const f32,
}

#[repr(C)]
pub struct RadicleLandBlend {
    pub base: [RadicleFormKey; 4],
    pub layers: *const RadicleLandBlendLayer,
    pub layer_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleLandPaintLayer {
    pub is_base: i32,
    pub texture: RadicleFormKey,
    pub quadrant: u8,
    pub layer: u16,
    pub alpha: *const f32,
    pub alpha_count: usize,
}

#[repr(C)]
pub struct RadicleLandPaint {
    pub has_flags: i32,
    pub flags: u32,
    pub colors: *const u8,
    pub color_count: usize,
    pub layers: *const RadicleLandPaintLayer,
    pub layer_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct RadicleWorldspaceInfo {
    pub parent: RadicleFormKey,
    pub has_parent_flags: i32,
    pub parent_flags: u16,
    pub climate: RadicleFormKey,
    pub water: RadicleFormKey,
    pub lighting_template: RadicleFormKey,
    pub has_land_defaults: i32,
    pub default_land_height: f32,
    pub default_water_height: f32,
    pub has_bounds_min: i32,
    pub bounds_min: [f32; 2],
    pub has_bounds_max: i32,
    pub bounds_max: [f32; 2],
    pub has_flags: i32,
    pub flags: u8,
    pub lod_water: RadicleFormKey,
    pub has_lod_water_height: i32,
    pub lod_water_height: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleCellSummary {
    pub key: RadicleFormKey,
    pub editor_id: *const c_char,
    pub name_kind: i32,
    pub name_text: *const c_char,
    pub name_string_id: u32,
    pub interior: i32,
    pub has_grid: i32,
    pub grid_x: i32,
    pub grid_y: i32,
    pub has_worldspace: i32,
    pub worldspace: RadicleFormKey,
    pub winning_plugin: usize,
    pub localized: i32,
}

impl Default for RadicleCellSummary {
    fn default() -> Self {
        unsafe { std::mem::zeroed() }
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleLinkedRef {
    pub keyword: RadicleFormKey,
    pub reference: RadicleFormKey,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleActivateParent {
    pub reference: RadicleFormKey,
    pub delay: f32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadiclePortal {
    pub origin: RadicleFormKey,
    pub destination: RadicleFormKey,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleTopicRef {
    pub topic_type: u32,
    pub topic: RadicleFormKey,
    pub subtype: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadiclePatrol {
    pub idle_time: f32,
    pub idle: RadicleFormKey,
    pub topic: RadicleFormKey,
    pub topics: *const RadicleTopicRef,
    pub topic_count: usize,
}

#[repr(C)]
pub struct RadiclePlacedRef {
    pub signature: [c_char; 5],
    pub base: RadicleFormKey,
    pub has_placement: i32,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub has_scale: i32,
    pub scale: f32,
    pub layer: RadicleFormKey,
    pub encounter_zone: RadicleFormKey,
    pub location_reference: RadicleFormKey,
    pub attach_ref: RadicleFormKey,
    pub location_ref_types: *const RadicleFormKey,
    pub location_ref_type_count: usize,
    pub has_enable_parent: i32,
    pub enable_parent: RadicleFormKey,
    pub has_enable_parent_flags: i32,
    pub enable_parent_flags: u8,
    pub has_ownership: i32,
    pub owner: RadicleFormKey,
    pub has_no_crime: i32,
    pub no_crime: i32,
    pub has_faction_rank: i32,
    pub faction_rank: i32,
    pub linked_refs: *const RadicleLinkedRef,
    pub linked_ref_count: usize,
    pub has_activate_parent_flags: i32,
    pub activate_parent_flags: u8,
    pub activate_parents: *const RadicleActivateParent,
    pub activate_parent_count: usize,
    pub comments: *const c_char,
    pub ignored_by_sandbox: i32,
    pub open_by_default: i32,
    pub has_map_marker: i32,
    pub has_map_marker_flags: i32,
    pub map_marker_flags: u8,
    pub map_marker_name_kind: i32,
    pub map_marker_name_text: *const c_char,
    pub map_marker_name_string_id: u32,
    pub has_map_marker_type: i32,
    pub map_marker_type: u8,
    pub has_teleport: i32,
    pub teleport_door: RadicleFormKey,
    pub teleport_position: [f32; 3],
    pub teleport_rotation: [f32; 3],
    pub teleport_flags: u32,
    pub teleport_transition_interior: RadicleFormKey,
    pub has_primitive: i32,
    pub primitive_bounds: [f32; 3],
    pub primitive_color: [f32; 4],
    pub primitive_type: u32,
    pub has_spline: i32,
    pub spline_slack: f32,
    pub spline_thickness: f32,
    pub spline_half_extents: [f32; 3],
    pub has_spline_wind_detached_end: i32,
    pub spline_wind_detached_end: i32,
    pub portals: *const RadiclePortal,
    pub portal_count: usize,
    pub has_room_portal: i32,
    pub room_portal_size: [f32; 2],
    pub room_portal_position: [f32; 3],
    pub room_portal_rotation: [f32; 4],
    pub has_room: i32,
    pub room_linked_room_count: u8,
    pub room_flags: u8,
    pub room_lighting_template: RadicleFormKey,
    pub room_image_space: RadicleFormKey,
    pub linked_rooms: *const RadicleFormKey,
    pub linked_room_count: usize,
    pub patrols: *const RadiclePatrol,
    pub patrol_count: usize,
    pub has_count: i32,
    pub count: i32,
    pub has_level_modifier: i32,
    pub level_modifier: i32,
    pub has_scripts: i32,
    pub script_version: i16,
    pub script_object_format: i16,
    pub scripts_unsupported: i32,
    pub scripts: *const RadicleScript,
    pub script_count: usize,
    pub internal: *mut c_void,
    pub has_emittance: i32,
    pub emittance: RadicleFormKey,
    pub has_radius: i32,
    pub radius: f32,
    pub has_light_data: i32,
    pub light_fov: f32,
    pub light_fade: f32,
    pub light_end_distance_cap: f32,
    pub light_shadow_depth_bias: f32,
    pub has_light_near_clip: i32,
    pub light_near_clip: f32,
    pub has_light_volumetric_intensity: i32,
    pub light_volumetric_intensity: f32,
    pub multi_bound_primitive: i32,
    pub linked_ref_transient: i32,
    pub room_link_flags: u16,
    pub has_lock: i32,
    pub lock_level: u8,
    pub lock_key: RadicleFormKey,
    pub lock_flags: u8,
}

#[repr(C)]
pub struct RadicleScriptProperty {
    pub name: *const c_char,
    pub r#type: u8,
    pub flags: u8,
    pub object: RadicleFormKey,
    pub has_alias: i32,
    pub alias: i16,
    pub text: *const c_char,
    pub text_size: usize,
    pub has_integer: i32,
    pub integer: i32,
    pub has_real: i32,
    pub real: f32,
    pub has_boolean: i32,
    pub boolean: i32,
    pub has_element_count: i32,
    pub element_count: u32,
    pub has_elements: i32,
    pub elements: *const RadicleScriptElement,
    pub element_value_count: usize,
    pub has_structs: u8,
    pub structs: *const RadicleScriptStruct,
    pub struct_count: usize,
}

#[repr(C)]
pub struct RadicleScript {
    pub name: *const c_char,
    pub flags: u8,
    pub properties: *const RadicleScriptProperty,
    pub property_count: usize,
}

pub(crate) type FnResolveId = unsafe extern "C" fn(
    env: *const RadicleEnv,
    id: *const c_char,
    out_key: *mut RadicleFormKey,
) -> i32;
pub(crate) type FnCellLandscape = unsafe extern "C" fn(
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_record: *mut *const RadicleRecord,
) -> i32;
pub(crate) type FnLandscapeHeights = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_heights: *mut RadicleLandHeights,
) -> i32;
pub(crate) type FnLandscapeBlend = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_blend: *mut *mut RadicleLandBlend,
) -> i32;
pub(crate) type FnBlendWeightAt = unsafe extern "C" fn(
    layer: *const RadicleLandBlendLayer,
    row: i32,
    column: i32,
    out_weight: *mut f32,
) -> i32;
pub(crate) type FnLandscapeBlendFree = unsafe extern "C" fn(blend: *mut RadicleLandBlend);
pub(crate) type FnLandscapePaint = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_paint: *mut *mut RadicleLandPaint,
) -> i32;
pub(crate) type FnLandscapePaintFree = unsafe extern "C" fn(paint: *mut RadicleLandPaint);
pub(crate) type FnTextureDiffuse = unsafe extern "C" fn(
    env: *const RadicleEnv,
    texture: RadicleFormKey,
    out_path: *mut *const c_char,
) -> i32;
pub(crate) type FnWorldspaceInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleWorldspaceInfo,
) -> i32;
pub(crate) type FnCellViewSummary =
    unsafe extern "C" fn(view: *const RadicleCellView, out_summary: *mut RadicleCellSummary) -> i32;
pub(crate) type FnPlacedRefDecode = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_ref: *mut *mut RadiclePlacedRef,
) -> i32;
pub(crate) type FnPlacedRefFree = unsafe extern "C" fn(placed: *mut RadiclePlacedRef);
pub(crate) type FnEdgeIsExtra = unsafe extern "C" fn(
    triangle: *const RadicleNavmeshTriangle,
    edge: usize,
    out_is_extra: *mut i32,
) -> i32;
pub(crate) type FnCellSkyJson = unsafe extern "C" fn(
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnFreeText = unsafe extern "C" fn(text: *mut c_char);

#[repr(C)]
pub(crate) struct RadiclePlacedRefFlagRow {
    pub(crate) bit: u32,
    pub(crate) name: *const c_char,
}

pub(crate) type FnPlacedRefFlagTable = unsafe extern "C" fn(
    placed_signature: *const c_char,
    base_signature: *const c_char,
    out_rows: *mut *const RadiclePlacedRefFlagRow,
    out_count: *mut usize,
) -> i32;

pub(crate) struct CellReadFns {
    pub(crate) placed_ref_flag_table: Option<FnPlacedRefFlagTable>,
    pub(crate) resolve_cell: Option<FnResolveId>,
    pub(crate) resolve_worldspace: Option<FnResolveId>,
    pub(crate) cell_landscape: Option<FnCellLandscape>,
    pub(crate) landscape_heights: Option<FnLandscapeHeights>,
    pub(crate) landscape_blend: Option<FnLandscapeBlend>,
    pub(crate) landscape_blend_free: Option<FnLandscapeBlendFree>,
    pub(crate) blend_weight_at: Option<FnBlendWeightAt>,
    pub(crate) landscape_paint: Option<FnLandscapePaint>,
    pub(crate) landscape_paint_free: Option<FnLandscapePaintFree>,
    pub(crate) texture_diffuse: Option<FnTextureDiffuse>,
    pub(crate) worldspace_info: Option<FnWorldspaceInfo>,
    pub(crate) cell_view_summary: Option<FnCellViewSummary>,
    pub(crate) placed_ref_decode: Option<FnPlacedRefDecode>,
    pub(crate) placed_ref_free: Option<FnPlacedRefFree>,
    pub(crate) edge_is_extra: Option<FnEdgeIsExtra>,
    pub(crate) cell_sky_json: Option<FnCellSkyJson>,
    pub(crate) free_text: Option<FnFreeText>,
}

impl CellReadFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                placed_ref_flag_table: try_load_sym(library, "radicle_placed_ref_flag_table"),
                resolve_cell: try_load_sym(library, "radicle_env_resolve_cell"),
                resolve_worldspace: try_load_sym(library, "radicle_env_resolve_worldspace"),
                cell_landscape: try_load_sym(library, "radicle_env_cell_landscape"),
                landscape_heights: try_load_sym(library, "radicle_landscape_heights"),
                landscape_blend: try_load_sym(library, "radicle_landscape_blend"),
                landscape_blend_free: try_load_sym(library, "radicle_landscape_blend_free"),
                blend_weight_at: try_load_sym(library, "radicle_land_blend_weight_at"),
                landscape_paint: try_load_sym(library, "radicle_landscape_paint"),
                landscape_paint_free: try_load_sym(library, "radicle_landscape_paint_free"),
                texture_diffuse: try_load_sym(library, "radicle_env_landscape_texture_diffuse"),
                worldspace_info: try_load_sym(library, "radicle_worldspace_get_info"),
                cell_view_summary: try_load_sym(library, "radicle_cell_view_summary"),
                placed_ref_decode: try_load_sym(library, "radicle_placed_ref_decode"),
                placed_ref_free: try_load_sym(library, "radicle_placed_ref_free"),
                edge_is_extra: try_load_sym(library, "radicle_navmesh_triangle_edge_is_extra"),
                cell_sky_json: try_load_sym(library, "radicle_env_cell_sky_json"),
                free_text: try_load_sym(library, "radicle_free_text"),
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::size_of;

    #[test]
    fn land_heights_holds_the_literal_grid() {
        assert_eq!(LAND_VERTICES, 1089);
        assert_eq!(size_of::<RadicleLandHeights>(), 8 + 4 * LAND_VERTICES);
    }

    #[cfg(target_pointer_width = "64")]
    #[test]
    fn rust_allocated_structs_match_the_c_layout() {
        assert_eq!(size_of::<RadicleFormKey>(), 16);
        assert_eq!(size_of::<RadicleCellSummary>(), 96);
        assert_eq!(size_of::<RadicleWorldspaceInfo>(), 144);
    }
}
