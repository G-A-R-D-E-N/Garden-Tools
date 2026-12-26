use std::ffi::{c_char, c_void};

use libloading::Library;

use crate::try_load_sym;

#[repr(C)]
pub(crate) struct RadicleLod {
    _private: [u8; 0],
}

pub(crate) type FnLodProgress = unsafe extern "C" fn(
    user: *mut c_void,
    world: *const c_char,
    kind: *const c_char,
    level: i32,
    x: i32,
    y: i32,
    done: usize,
    total: usize,
);

#[repr(C)]
pub(crate) struct RadicleLodScope {
    pub level_min: i32,
    pub level_max: i32,
    pub progress: Option<FnLodProgress>,
    pub user: *mut c_void,
    pub cancel: *mut i32,
}

pub(crate) type FnLodOpen = unsafe extern "C" fn(
    plugin_paths: *const c_char,
    data_dir: *const c_char,
    archive_paths: *const c_char,
    out_lod: *mut *mut RadicleLod,
) -> i32;
pub(crate) type FnLodDestroy = unsafe extern "C" fn(lod: *mut RadicleLod);
pub(crate) type FnLodOut =
    unsafe extern "C" fn(lod: *const RadicleLod, out: *mut *mut u8, size: *mut usize) -> i32;
pub(crate) type FnLodPlan = unsafe extern "C" fn(
    lod: *const RadicleLod,
    ledger: *const c_char,
    out_plan: *mut *mut u8,
    plan_size: *mut usize,
    out_ledger: *mut *mut u8,
    ledger_size: *mut usize,
    out_commit: *mut *mut u8,
    commit_size: *mut usize,
) -> i32;
pub(crate) type FnLodCommit = unsafe extern "C" fn(
    ledger: *const c_char,
    commit: *const c_char,
    out_ledger: *mut *mut u8,
    ledger_size: *mut usize,
) -> i32;
pub(crate) type FnLodPreview = unsafe extern "C" fn(
    lod: *const RadicleLod,
    world: *const c_char,
    level: i32,
    x: i32,
    y: i32,
    out: *mut *mut u8,
    size: *mut usize,
) -> i32;
pub(crate) type FnLodCandidates = unsafe extern "C" fn(
    lod: *const RadicleLod,
    world: *const c_char,
    level: i32,
    out: *mut *mut u8,
    size: *mut usize,
) -> i32;
pub(crate) type FnLodGenerateScoped = unsafe extern "C" fn(
    lod: *const RadicleLod,
    ledger: *const c_char,
    apply: i32,
    world: *const c_char,
    scope: *const RadicleLodScope,
    out_report: *mut *mut u8,
    report_size: *mut usize,
    out_ledger: *mut *mut u8,
    ledger_size: *mut usize,
) -> i32;
pub(crate) type FnLodVerify = unsafe extern "C" fn(
    lod: *const RadicleLod,
    ledger: *const c_char,
    out: *mut *mut u8,
    size: *mut usize,
) -> i32;
pub(crate) type FnLodVerifyWorld = unsafe extern "C" fn(
    lod: *const RadicleLod,
    world: *const c_char,
    ledger: *const c_char,
    out: *mut *mut u8,
    size: *mut usize,
) -> i32;

#[derive(Clone, Copy)]
pub(crate) struct LodFns {
    pub open: FnLodOpen,
    pub destroy: FnLodDestroy,
    pub worlds: FnLodOut,
    pub plan: FnLodPlan,
    pub commit: FnLodCommit,
    pub preview: FnLodPreview,
    pub preview_object: FnLodPreview,
    pub candidates: FnLodCandidates,
    pub generate_scoped: FnLodGenerateScoped,
    pub verify: FnLodVerify,
    pub verify_world: FnLodVerifyWorld,
}

impl LodFns {
    pub(crate) fn load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                open: try_load_sym(library, "radicle_lod_open")?,
                destroy: try_load_sym(library, "radicle_lod_destroy")?,
                worlds: try_load_sym(library, "radicle_lod_worlds_json")?,
                plan: try_load_sym(library, "radicle_lod_plan_json")?,
                commit: try_load_sym(library, "radicle_lod_commit_json")?,
                preview: try_load_sym(library, "radicle_lod_preview_nif")?,
                preview_object: try_load_sym(library, "radicle_lod_preview_object_nif")?,
                candidates: try_load_sym(library, "radicle_lod_candidates_json")?,
                generate_scoped: try_load_sym(library, "radicle_lod_generate_scoped_json")?,
                verify: try_load_sym(library, "radicle_lod_verify_json")?,
                verify_world: try_load_sym(library, "radicle_lod_verify_world_json")?,
            })
        }
    }
}
