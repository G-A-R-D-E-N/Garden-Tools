use std::ffi::{c_char, c_void};
use std::ptr;

use libloading::Library;

use crate::assets_raw::RadicleNif;
use crate::cells_raw::RadicleFormKey;
use crate::raw::RadicleEnv;
use crate::try_load_sym;

#[repr(C)]
pub struct RadicleCellView {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleMeshOptions {
    pub units_per_metre: f32,
    pub flags: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleMeshPart {
    pub name: *const c_char,
    pub block: u32,
    pub vertex_count: usize,
    pub index_count: usize,
    pub positions: *const f32,
    pub normals: *const f32,
    pub tangents: *const f32,
    pub uv0: *const f32,
    pub uv1: *const f32,
    pub colors: *const f32,
    pub indices: *const u32,
    pub bounds_min: [f32; 3],
    pub bounds_max: [f32; 3],
    pub bounds_center: [f32; 3],
    pub bounds_radius: f32,
    pub material: i32,
    pub skin: *const c_void,
    pub warning: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleMesh {
    pub parts: *const RadicleMeshPart,
    pub part_count: usize,
    pub materials: *const c_void,
    pub material_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBaseObjectInfo {
    pub key: RadicleFormKey,
    pub signature: [c_char; 5],
    pub editor_id: *const c_char,
    pub type_name: *const c_char,
    pub model_path: *const c_char,
    pub editor_marker: i32,
    pub has_decal: i32,
    pub decal_diffuse: *const c_char,
    pub has_decal_width: i32,
    pub decal_width: f32,
    pub has_decal_height: i32,
    pub decal_height: f32,
    pub scol_parts: *const c_void,
    pub scol_part_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleCellReference {
    pub key: RadicleFormKey,
    pub record_type: *const c_char,
    pub editor_id: *const c_char,
    pub has_base: i32,
    pub base: RadicleFormKey,
    pub base_info: *const RadicleBaseObjectInfo,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub scale: f32,
    pub persistent: i32,
    pub initially_disabled: i32,
    pub winning_plugin: usize,
}

impl Default for RadicleCellReference {
    fn default() -> Self {
        Self {
            key: RadicleFormKey::default(),
            record_type: ptr::null(),
            editor_id: ptr::null(),
            has_base: 0,
            base: RadicleFormKey::default(),
            base_info: ptr::null(),
            position: [0.0; 3],
            rotation: [0.0; 3],
            scale: 1.0,
            persistent: 0,
            initially_disabled: 0,
            winning_plugin: 0,
        }
    }
}

pub(crate) type FnDdsInfo = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_format: *mut u32,
    out_mip_count: *mut u32,
    out_width: *mut u32,
    out_height: *mut u32,
    out_payload_size: *mut u64,
    out_bc5: *mut i32,
) -> i32;

pub(crate) type FnDdsDecodeRgba = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    mip: u32,
    reconstruct_z: u8,
    out_rgba: *mut *mut u8,
    out_width: *mut u32,
    out_height: *mut u32,
) -> i32;

pub(crate) type FnPngEncodeRgba = unsafe extern "C" fn(
    rgba: *const u8,
    rgba_size: usize,
    width: u32,
    height: u32,
    out_png: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnNifRead =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_nif: *mut *mut RadicleNif) -> i32;
pub(crate) type FnNifDestroy = unsafe extern "C" fn(nif: *mut RadicleNif);

pub(crate) type FnNifMeshRead = unsafe extern "C" fn(
    nif: *const RadicleNif,
    options: *const RadicleMeshOptions,
    out_mesh: *mut *mut RadicleMesh,
) -> i32;
pub(crate) type FnNifMeshFree = unsafe extern "C" fn(mesh: *mut RadicleMesh);

pub(crate) type FnEnvCellView = unsafe extern "C" fn(
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    out_view: *mut *mut RadicleCellView,
) -> i32;
pub(crate) type FnCellViewReferenceCount =
    unsafe extern "C" fn(view: *const RadicleCellView) -> usize;
pub(crate) type FnCellViewReference = unsafe extern "C" fn(
    view: *const RadicleCellView,
    index: usize,
    out_reference: *mut RadicleCellReference,
) -> i32;
pub(crate) type FnCellViewFree = unsafe extern "C" fn(view: *mut RadicleCellView);

pub(crate) struct DdsFns {
    pub(crate) info: FnDdsInfo,
    pub(crate) decode_rgba: FnDdsDecodeRgba,
    pub(crate) png_encode_rgba: FnPngEncodeRgba,
}

pub(crate) struct NifMeshFns {
    pub(crate) nif_read: FnNifRead,
    pub(crate) nif_destroy: FnNifDestroy,
    pub(crate) mesh_read: FnNifMeshRead,
    pub(crate) mesh_free: FnNifMeshFree,
}

pub(crate) struct CellViewFns {
    pub(crate) env_cell_view: FnEnvCellView,
    pub(crate) reference_count: FnCellViewReferenceCount,
    pub(crate) reference: FnCellViewReference,
    pub(crate) free: FnCellViewFree,
}

pub(crate) struct PreviewFns {
    pub(crate) dds: Option<DdsFns>,
    pub(crate) nif_mesh: Option<NifMeshFns>,
    pub(crate) cell_view: Option<CellViewFns>,
}

impl PreviewFns {
    pub(crate) fn load(library: &Library) -> Self {
        let dds = (|| unsafe {
            Some(DdsFns {
                info: try_load_sym(library, "radicle_dds_info")?,
                decode_rgba: try_load_sym(library, "radicle_dds_decode_rgba")?,
                png_encode_rgba: try_load_sym(library, "radicle_png_encode_rgba")?,
            })
        })();

        let nif_mesh = (|| unsafe {
            Some(NifMeshFns {
                nif_read: try_load_sym(library, "radicle_nif_read")?,
                nif_destroy: try_load_sym(library, "radicle_nif_destroy")?,
                mesh_read: try_load_sym(library, "radicle_nif_mesh_read")?,
                mesh_free: try_load_sym(library, "radicle_nif_mesh_free")?,
            })
        })();

        let cell_view = (|| unsafe {
            Some(CellViewFns {
                env_cell_view: try_load_sym(library, "radicle_env_cell_view")?,
                reference_count: try_load_sym(library, "radicle_cell_view_reference_count")?,
                reference: try_load_sym(library, "radicle_cell_view_reference")?,
                free: try_load_sym(library, "radicle_cell_view_free")?,
            })
        })();

        Self {
            dds,
            nif_mesh,
            cell_view,
        }
    }
}
