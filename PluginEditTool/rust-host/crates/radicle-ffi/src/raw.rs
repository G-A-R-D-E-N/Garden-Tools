
use std::ffi::c_char;

use crate::cells_raw::RadicleFormKey;

pub const RADICLE_ABI_MAJOR: u32 = 7;
pub const RADICLE_ABI_MINOR: u32 = 831;
pub const RADICLE_ABI_VERSION: u32 = RADICLE_ABI_MAJOR * 100_000 + RADICLE_ABI_MINOR;

#[repr(C)]
pub struct RadiclePlugin {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleEnv {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleStatus {
    Ok = 0,
    InvalidArgument = 1,
    IoError = 2,
    ParseError = 3,
    NotFound = 4,
    OutOfMemory = 5,
    Cancelled = 6,
    InternalError = 255,
}

impl RadicleStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Ok,
            1 => Self::InvalidArgument,
            2 => Self::IoError,
            3 => Self::ParseError,
            4 => Self::NotFound,
            5 => Self::OutOfMemory,
            6 => Self::Cancelled,
            _ => Self::InternalError,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadiclePluginKind {
    Full = 0,
    Light = 1,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleOfficialTable {
    OgNg = 0,
    Ae = 1,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleMasterDescriptor {
    pub filename: *const c_char,
    pub kind: RadiclePluginKind,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleEnvPluginInfo {
    pub filename: *const c_char,
    pub path: *const c_char,
    pub kind: RadiclePluginKind,
    pub master_flag: i32,
    pub localized: i32,
    pub master_count: usize,
    pub unresolved_master_count: usize,
}

impl Default for RadicleEnvPluginInfo {
    fn default() -> Self {
        Self {
            filename: std::ptr::null(),
            path: std::ptr::null(),
            kind: RadiclePluginKind::Full,
            master_flag: 0,
            localized: 0,
            master_count: 0,
            unresolved_master_count: 0,
        }
    }
}

pub type FnAbiVersion = unsafe extern "C" fn() -> u32;
pub type FnAbiMajor = unsafe extern "C" fn() -> u32;
pub type FnAbiMinor = unsafe extern "C" fn() -> u32;
pub type FnPluginReadFile =
    unsafe extern "C" fn(path: *const c_char, out_plugin: *mut *mut RadiclePlugin) -> i32;
pub type FnPluginDestroy = unsafe extern "C" fn(plugin: *mut RadiclePlugin);
pub type FnPluginWriteFile =
    unsafe extern "C" fn(plugin: *const RadiclePlugin, path: *const c_char) -> i32;
pub type FnPluginWriteBytes = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub type FnFreeBytes = unsafe extern "C" fn(bytes: *mut u8);
pub type FnAllocBytes = unsafe extern "C" fn(size: usize) -> *mut u8;
pub type FnPluginMasters = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnPluginAddMaster = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    filename: *const c_char,
    kind: RadiclePluginKind,
) -> i32;
pub type FnPluginSetStr =
    unsafe extern "C" fn(plugin: *mut RadiclePlugin, value: *const c_char) -> i32;
pub type FnPluginSetFlag = unsafe extern "C" fn(plugin: *mut RadiclePlugin, flag: i32) -> i32;
pub type FnPluginCollectStrings = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnFreeStringArray = unsafe extern "C" fn(strings: *mut *mut c_char, count: usize);
pub type FnLastError = unsafe extern "C" fn() -> *const c_char;

pub type FnEnvLoadCancellable = unsafe extern "C" fn(
    paths: *const *const c_char,
    count: usize,
    cancel: *mut i32,
    out_env: *mut *mut RadicleEnv,
) -> i32;
pub type FnEnvDestroy = unsafe extern "C" fn(env: *mut RadicleEnv);
pub type FnEnvPluginCount = unsafe extern "C" fn(env: *const RadicleEnv) -> usize;
pub type FnEnvGetPluginInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    index: usize,
    out_info: *mut RadicleEnvPluginInfo,
) -> i32;
pub type FnEnvCheckErrors = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    limit: usize,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub type FnOfficialPlugins = unsafe extern "C" fn(
    table: RadicleOfficialTable,
    out_names: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnCccRead = unsafe extern "C" fn(
    path: *const c_char,
    out_names: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnLoadOrderAssemble = unsafe extern "C" fn(
    data_dir: *const c_char,
    plugin_list_path: *const c_char,
    ccc_path: *const c_char,
    table: RadicleOfficialTable,
    out_rows: *mut *mut *mut c_char,
    out_row_count: *mut usize,
    out_findings: *mut *mut *mut c_char,
    out_finding_count: *mut usize,
    out_failed: *mut i32,
) -> i32;
pub type FnMo2InstanceRead = unsafe extern "C" fn(
    instance_dir: *const c_char,
    out_fields: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnMo2ProfileRead = unsafe extern "C" fn(
    instance_dir: *const c_char,
    profile: *const c_char,
    out_mod_rows: *mut *mut *mut c_char,
    out_mod_count: *mut usize,
    out_plugin_rows: *mut *mut *mut c_char,
    out_plugin_count: *mut usize,
) -> i32;
pub type FnMo2PluginPaths = unsafe extern "C" fn(
    instance_dir: *const c_char,
    profile: *const c_char,
    out_rows: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnMo2ActivePluginPaths = unsafe extern "C" fn(
    instance_dir: *const c_char,
    profile: *const c_char,
    table: RadicleOfficialTable,
    out_paths: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
pub type FnMo2AssetRoots = unsafe extern "C" fn(
    instance_dir: *const c_char,
    profile: *const c_char,
    out_roots: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
#[repr(C)]
pub struct RadiclePlaceAssetRequest {
    pub base: RadicleFormKey,
    pub cell: RadicleFormKey,
    pub worldspace: RadicleFormKey,
    pub grid_x: i32,
    pub grid_y: i32,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub has_scale: i32,
    pub scale: f32,
    pub persistent: i32,
}
pub type FnPluginPlaceAsset = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    request: *const RadiclePlaceAssetRequest,
    out_key: *mut RadicleFormKey,
) -> i32;
pub type FnEnvDialogueDefaultPriority =
    unsafe extern "C" fn(env: *const RadicleEnv, out_priority: *mut f32) -> i32;
