#![allow(dead_code)]

use std::ffi::{c_char, c_void};

use libloading::Library;

use crate::cell_read_raw::FnFreeText;
use crate::cells_raw::RadicleFormKey;
use crate::raw::RadicleEnv;
use crate::try_load_sym;

#[repr(C)]
pub(crate) struct RadicleBatchSelection {
    pub scope: i32,
    pub references: *const RadicleFormKey,
    pub reference_count: usize,
    pub cell: RadicleFormKey,
    pub has_match_base: i32,
    pub match_base: RadicleFormKey,
}

#[repr(C)]
pub(crate) struct RadicleCleanupOptions {
    pub mode: i32,
    pub has_max_count: i32,
    pub max_count: usize,
    pub by_model: i32,
}

#[repr(C)]
#[derive(Default)]
pub(crate) struct RadicleHeightmapOptions {
    pub has_min_x: i32,
    pub min_x: i32,
    pub has_min_y: i32,
    pub min_y: i32,
    pub has_max_x: i32,
    pub max_x: i32,
    pub has_max_y: i32,
    pub max_y: i32,
    pub has_offset: i32,
    pub offset: f32,
    pub has_scale: i32,
    pub scale: f32,
    pub format: i32,
    pub raw_width: u32,
}

#[repr(C)]
pub(crate) struct RadicleWorkshopSetup {
    pub workbench: RadicleFormKey,
    pub primitive_keyword: RadicleFormKey,
    pub has_primitive: i32,
    pub primitive: RadicleFormKey,
    pub has_location: i32,
    pub location: RadicleFormKey,
    pub has_primitive_base: i32,
    pub primitive_base: RadicleFormKey,
    pub has_primitive_size: i32,
    pub primitive_size: [f32; 3],
}

#[repr(C)]
pub(crate) struct RadicleTerrainLayer {
    pub diffuse: *const c_char,
    pub weights: *const f32,
    pub weight_count: usize,
}

#[repr(C)]
pub(crate) struct RadicleCellTerrain {
    pub cell: RadicleFormKey,
    pub grid_x: i32,
    pub grid_y: i32,
    pub height_base: f32,
    pub heights: *const f32,
    pub height_count: usize,
    pub colors: *const u8,
    pub color_count: usize,
    pub layers: *const RadicleTerrainLayer,
    pub layer_count: usize,
}

#[repr(C)]
pub(crate) struct RadicleWorldTerrain {
    pub cells: *const RadicleCellTerrain,
    pub cell_count: usize,
    pub malformed_cells: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub(crate) struct RadicleDistantLand {
    pub side: i32,
    pub heights: *const f32,
    pub height_count: usize,
    pub colors: *const u8,
    pub color_count: usize,
    pub land_cells: usize,
    pub malformed_cells: usize,
    pub texture: *const c_char,
    pub internal: *mut c_void,
}

type Env = *const RadicleEnv;
type Json = *mut *mut c_char;

pub(crate) type FnKeyJson = unsafe extern "C" fn(Env, RadicleFormKey, Json) -> i32;
type FnAuditNavmeshes = unsafe extern "C" fn(Env, RadicleFormKey, i32, Json) -> i32;
type FnPlanCleanup = unsafe extern "C" fn(Env, RadicleFormKey, *const RadicleCleanupOptions, Json) -> i32;
type FnCollectTargets = unsafe extern "C" fn(
    Env,
    *const RadicleBatchSelection,
    *mut *mut RadicleFormKey,
    *mut usize,
    *mut usize,
) -> i32;
type FnPlanCollection = unsafe extern "C" fn(Env, *const c_char, Json) -> i32;
type FnWorkshopContext = unsafe extern "C" fn(Env, i32, RadicleFormKey, Json) -> i32;
type FnValidateWorkshop = unsafe extern "C" fn(Env, *const RadicleWorkshopSetup, Json) -> i32;
type FnWorldTerrain =
    unsafe extern "C" fn(Env, RadicleFormKey, i32, i32, i32, i32, *mut *mut RadicleWorldTerrain) -> i32;
type FnWorldTerrainFree = unsafe extern "C" fn(*mut RadicleWorldTerrain);
type FnExportHeightmap = unsafe extern "C" fn(
    Env,
    RadicleFormKey,
    *const c_char,
    *const RadicleHeightmapOptions,
    Json,
) -> i32;
type FnDistantLand =
    unsafe extern "C" fn(Env, RadicleFormKey, i32, i32, i32, *mut *mut RadicleDistantLand) -> i32;
type FnDistantLandFree = unsafe extern "C" fn(*mut RadicleDistantLand);
type FnFreeFormKeys = unsafe extern "C" fn(*mut RadicleFormKey);
type FnBatchTargetLimit = unsafe extern "C" fn() -> usize;

pub(crate) struct CellToolsFns {
    pub reference_relations: Option<FnKeyJson>,
    pub check_navmesh: Option<FnKeyJson>,
    pub audit_navmeshes: Option<FnAuditNavmeshes>,
    pub plan_cell_cleanup: Option<FnPlanCleanup>,
    pub world_regions: Option<FnKeyJson>,
    pub collect_batch_targets: Option<FnCollectTargets>,
    pub plan_collection: Option<FnPlanCollection>,
    pub workshop_context: Option<FnWorkshopContext>,
    pub validate_workshop: Option<FnValidateWorkshop>,
    pub world_terrain: Option<FnWorldTerrain>,
    pub world_terrain_free: Option<FnWorldTerrainFree>,
    pub export_heightmap: Option<FnExportHeightmap>,
    pub distant_land: Option<FnDistantLand>,
    pub distant_land_free: Option<FnDistantLandFree>,
    pub free_text: Option<FnFreeText>,
    pub free_form_keys: Option<FnFreeFormKeys>,
    pub batch_target_limit: Option<FnBatchTargetLimit>,
}

impl CellToolsFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                reference_relations: try_load_sym(library, "radicle_env_reference_relations"),
                check_navmesh: try_load_sym(library, "radicle_env_check_navmesh"),
                audit_navmeshes: try_load_sym(library, "radicle_env_audit_navmeshes"),
                plan_cell_cleanup: try_load_sym(library, "radicle_env_plan_cell_cleanup"),
                world_regions: try_load_sym(library, "radicle_env_world_regions_json"),
                collect_batch_targets: try_load_sym(library, "radicle_env_collect_batch_targets"),
                plan_collection: try_load_sym(library, "radicle_env_plan_collection"),
                workshop_context: try_load_sym(library, "radicle_env_workshop_context"),
                validate_workshop: try_load_sym(library, "radicle_env_validate_workshop_setup"),
                world_terrain: try_load_sym(library, "radicle_env_world_terrain"),
                world_terrain_free: try_load_sym(library, "radicle_world_terrain_free"),
                export_heightmap: try_load_sym(library, "radicle_env_export_world_heightmap"),
                distant_land: try_load_sym(library, "radicle_env_distant_land"),
                distant_land_free: try_load_sym(library, "radicle_distant_land_free"),
                free_text: try_load_sym(library, "radicle_free_text"),
                free_form_keys: try_load_sym(library, "radicle_free_form_keys"),
                batch_target_limit: try_load_sym(library, "radicle_batch_target_limit"),
            }
        }
    }
}
