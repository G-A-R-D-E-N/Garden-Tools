use std::ffi::{c_char, c_void};
use std::ptr;

use crate::raw::RadicleEnv;

#[repr(C)]
pub struct RadicleRecord {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleFormKey {
    pub plugin: *const c_char,
    pub local_id: u32,
}

impl Default for RadicleFormKey {
    fn default() -> Self {
        Self {
            plugin: ptr::null(),
            local_id: 0,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleRecordInfo {
    pub owner_plugin: *const c_char,
    pub local_id: u32,
    pub signature: [c_char; 5],
    pub plugin_index: usize,
    pub record_flags: u32,
    pub deleted: i32,
    pub editor_id: *const c_char,
    pub name_kind: i32,
    pub name_text: *const c_char,
    pub name_string_id: u32,
    pub model_path: *const c_char,
    pub has_bounds: i32,
    pub bounds_min: [i16; 3],
    pub bounds_max: [i16; 3],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleByteColor {
    pub red: u8,
    pub green: u8,
    pub blue: u8,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleCellLighting {
    pub ambient: RadicleByteColor,
    pub directional: RadicleByteColor,
    pub fog_near_color: RadicleByteColor,
    pub fog_near: f32,
    pub fog_far: f32,
    pub directional_rotation_xy: i32,
    pub directional_rotation_z: i32,
    pub directional_fade: f32,
    pub fog_clip_distance: f32,
    pub fog_power: f32,
    pub has_fog_far_color: i32,
    pub fog_far_color: RadicleByteColor,
    pub has_fog_max: i32,
    pub fog_max: f32,
    pub has_light_fade: i32,
    pub light_fade_begin: f32,
    pub light_fade_end: f32,
    pub has_inherits: i32,
    pub inherits: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleCellLightingTail {
    pub has_near_height: i32,
    pub near_height_mid: f32,
    pub near_height_range: f32,
    pub has_high_fog_colors: i32,
    pub fog_color_high_near: RadicleByteColor,
    pub fog_color_high_far: RadicleByteColor,
    pub has_high_density_scale: i32,
    pub high_density_scale: f32,
    pub has_fog_scales: i32,
    pub fog_near_scale: f32,
    pub fog_far_scale: f32,
    pub fog_high_near_scale: f32,
    pub fog_high_far_scale: f32,
    pub has_far_height: i32,
    pub far_height_mid: f32,
    pub far_height_range: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleCellInfo {
    pub has_flags: i32,
    pub flags: u16,
    pub has_grid: i32,
    pub grid_x: i32,
    pub grid_y: i32,
    pub has_land_flags: i32,
    pub land_flags: u8,
    pub has_lighting: i32,
    pub lighting: RadicleCellLighting,
    pub lighting_template: RadicleFormKey,
    pub has_water_height: i32,
    pub water_height: f32,
    pub image_space: RadicleFormKey,
    pub encounter_zone: RadicleFormKey,
    pub location: RadicleFormKey,
    pub worldspace: RadicleFormKey,
    pub water: RadicleFormKey,
    pub lighting_tail: RadicleCellLightingTail,
    pub has_previs_timestamp: i32,
    pub previs_timestamp: u16,
    pub has_precombined_timestamp: i32,
    pub precombined_timestamp: u16,
    pub acoustic_space: RadicleFormKey,
    pub music_type: RadicleFormKey,
    pub sky_weather_region: RadicleFormKey,
    pub god_rays: RadicleFormKey,
    pub lock_list: RadicleFormKey,
    pub owner: RadicleFormKey,
    pub has_owner_rank: i32,
    pub owner_rank: i32,
    pub has_exterior_lod: i32,
    pub exterior_lod_worldspace: RadicleFormKey,
    pub exterior_lod_offset: [f32; 3],
    pub has_water_current_count: i32,
    pub water_current_count: u32,
    pub water_environment_map: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleExteriorCellLayout {
    pub cell_x: i32,
    pub cell_y: i32,
    pub block_x: i32,
    pub block_y: i32,
    pub subblock_x: i32,
    pub subblock_y: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNavmeshVertex {
    pub x: f32,
    pub y: f32,
    pub z: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNavmeshParent {
    pub crc: u32,
    pub world: RadicleFormKey,
    pub cell: RadicleFormKey,
    pub grid_y: i16,
    pub grid_x: i16,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNavmeshTriangle {
    pub vertices: [u16; 3],
    pub edges: [i16; 3],
    pub clearance: f32,
    pub traversal: u8,
    pub flags: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleNavmeshEdgeLink {
    pub link_type: u32,
    pub navmesh: RadicleFormKey,
    pub triangle: i16,
    pub edge: u8,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleNavmeshDoorLink {
    pub triangle: i16,
    pub crc: u32,
    pub door: RadicleFormKey,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleNavmeshPrecut {
    pub reference: RadicleFormKey,
    pub triangles: *const u16,
    pub triangle_count: usize,
}

#[repr(C)]
pub struct RadicleNavmesh {
    pub has_geometry: i32,
    pub version: u32,
    pub parent: RadicleNavmeshParent,
    pub vertices: *const RadicleNavmeshVertex,
    pub vertex_count: usize,
    pub triangles: *const RadicleNavmeshTriangle,
    pub triangle_count: usize,
    pub edges: *const RadicleNavmeshEdgeLink,
    pub edge_count: usize,
    pub doors: *const RadicleNavmeshDoorLink,
    pub door_count: usize,
    pub opaque_tail: *const u8,
    pub opaque_tail_size: usize,
    pub precut: *const RadicleNavmeshPrecut,
    pub precut_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleNaviDoorLink {
    pub crc: u32,
    pub door: RadicleFormKey,
}

#[repr(C)]
pub struct RadicleNavmeshInfo {
    pub navmesh: RadicleFormKey,
    pub flags: u32,
    pub location: RadicleNavmeshVertex,
    pub preferred: f32,
    pub edges: *const RadicleFormKey,
    pub edge_count: usize,
    pub preferred_edges: *const RadicleFormKey,
    pub preferred_edge_count: usize,
    pub doors: *const RadicleNaviDoorLink,
    pub door_count: usize,
    pub has_island: i32,
    pub island: *const u8,
    pub island_size: usize,
    pub parent: RadicleNavmeshParent,
}

#[repr(C)]
pub struct RadicleNavi {
    pub infos: *const RadicleNavmeshInfo,
    pub info_count: usize,
    pub internal: *mut c_void,
}

pub(crate) type FnEnvWinnersOf = unsafe extern "C" fn(
    env: *const RadicleEnv,
    signature: *const c_char,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;
pub(crate) type FnEnvWinner = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_record: *mut *const RadicleRecord,
) -> i32;
pub(crate) type FnFreeRecordArray = unsafe extern "C" fn(records: *mut *const RadicleRecord);
pub(crate) type FnRecordGetInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleRecordInfo,
) -> i32;
pub(crate) type FnCellGetInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleCellInfo,
) -> i32;
pub(crate) type FnCellGetFormKeys = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_keys: *mut *mut RadicleFormKey,
    out_count: *mut usize,
) -> i32;
pub(crate) type FnFreeFormKeys = unsafe extern "C" fn(keys: *mut RadicleFormKey);
pub(crate) type FnEnvFindCellAtGrid = unsafe extern "C" fn(
    env: *const RadicleEnv,
    world: RadicleFormKey,
    x: i32,
    y: i32,
    out_key: *mut RadicleFormKey,
) -> i32;
pub(crate) type FnExteriorCellLayoutFor = unsafe extern "C" fn(
    x: i32,
    y: i32,
    out_layout: *mut RadicleExteriorCellLayout,
) -> i32;
pub(crate) type FnNavmeshDecode = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_navmesh: *mut *const RadicleNavmesh,
) -> i32;
pub(crate) type FnNavmeshFree = unsafe extern "C" fn(navmesh: *const RadicleNavmesh);
pub(crate) type FnNaviDecode = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_navi: *mut *const RadicleNavi,
) -> i32;
pub(crate) type FnNaviFree = unsafe extern "C" fn(navi: *const RadicleNavi);
pub(crate) type FnEnvCellNavmeshes = unsafe extern "C" fn(
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;
