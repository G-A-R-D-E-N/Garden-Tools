use std::ffi::c_char;

use libloading::Library;

use crate::assets_raw::RadicleBa2;
use crate::raw::RadiclePlugin;
use crate::try_load_sym;

#[repr(C)]
pub struct RadicleBa2Pack {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleBa2Identical {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleBa2Summary {
    pub kind: i32,
    pub version: u32,
    pub has_name_table: i32,
    pub file_size: u64,
    pub entry_count: usize,
    pub chunk_count: usize,
    pub compressed_chunks: usize,
    pub stored_chunks: usize,
    pub shared_chunks: usize,
    pub shared_bytes: u64,
    pub packed_bytes: u64,
    pub unpacked_bytes: u64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2PackFile {
    pub path: *const c_char,
    pub data: *const u8,
    pub size: usize,
    pub compression: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2PackOptions {
    pub kind: i32,
    pub version: u32,
    pub compress: i32,
    pub share_data: i32,
    pub split_bytes: u64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2Edit {
    pub path: *const c_char,
    pub data: *const u8,
    pub size: usize,
    pub remove: i32,
    pub compression: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2PackPart {
    pub bytes: *const u8,
    pub size: usize,
    pub file_count: usize,
    pub shared_chunks: usize,
    pub shared_bytes: u64,
}

impl Default for RadicleBa2PackPart {
    fn default() -> Self {
        Self {
            bytes: std::ptr::null(),
            size: 0,
            file_count: 0,
            shared_chunks: 0,
            shared_bytes: 0,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2IdenticalGroup {
    pub size: u64,
    pub entries: *const usize,
    pub entry_count: usize,
}

impl Default for RadicleBa2IdenticalGroup {
    fn default() -> Self {
        Self {
            size: 0,
            entries: std::ptr::null(),
            entry_count: 0,
        }
    }
}

pub(crate) type FnBa2RewriteVersion = unsafe extern "C" fn(
    source_path: *const c_char,
    output_path: *const c_char,
    version: u32,
    overwrite: i32,
    out_from_version: *mut u32,
    out_entry_count: *mut usize,
    out_bytes_written: *mut usize,
) -> i32;
pub(crate) type FnBa2PackFiles = unsafe extern "C" fn(
    files: *const RadicleBa2PackFile,
    file_count: usize,
    options: *const RadicleBa2PackOptions,
    out_pack: *mut *mut RadicleBa2Pack,
) -> i32;
pub(crate) type FnBa2Repack = unsafe extern "C" fn(
    source_path: *const c_char,
    edits: *const RadicleBa2Edit,
    edit_count: usize,
    options: *const RadicleBa2PackOptions,
    out_pack: *mut *mut RadicleBa2Pack,
) -> i32;
pub(crate) type FnBa2PackPartCount = unsafe extern "C" fn(pack: *const RadicleBa2Pack) -> usize;
pub(crate) type FnBa2PackGetPart = unsafe extern "C" fn(
    pack: *const RadicleBa2Pack,
    index: usize,
    out_part: *mut RadicleBa2PackPart,
) -> i32;
pub(crate) type FnBa2PackDestroy = unsafe extern "C" fn(pack: *mut RadicleBa2Pack);
pub(crate) type FnBa2PathShouldCompress =
    unsafe extern "C" fn(path: *const c_char, out_compress: *mut i32) -> i32;
pub(crate) type FnBa2GetSummary =
    unsafe extern "C" fn(ba2: *const RadicleBa2, out_summary: *mut RadicleBa2Summary) -> i32;
pub(crate) type FnBa2FindIdentical =
    unsafe extern "C" fn(ba2: *const RadicleBa2, out_groups: *mut *mut RadicleBa2Identical) -> i32;
pub(crate) type FnBa2IdenticalCount =
    unsafe extern "C" fn(groups: *const RadicleBa2Identical) -> usize;
pub(crate) type FnBa2IdenticalGet = unsafe extern "C" fn(
    groups: *const RadicleBa2Identical,
    index: usize,
    out_group: *mut RadicleBa2IdenticalGroup,
) -> i32;
pub(crate) type FnBa2IdenticalDestroy = unsafe extern "C" fn(groups: *mut RadicleBa2Identical);
pub(crate) type FnArchiveCheckIntegrity = unsafe extern "C" fn(
    archive_paths: *const *const c_char,
    archive_count: usize,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub(crate) type FnAssetOptimizeFolder = unsafe extern "C" fn(
    request_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnAssetPbrUpgrade = unsafe extern "C" fn(
    request_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnAssetCollectPlugin = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    request_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) struct ArchiveFns {
    pub(crate) optimize_folder: Option<FnAssetOptimizeFolder>,
    pub(crate) pbr_upgrade: Option<FnAssetPbrUpgrade>,
    pub(crate) collect_plugin: Option<FnAssetCollectPlugin>,
    pub(crate) rewrite_version: FnBa2RewriteVersion,
    pub(crate) pack_files: FnBa2PackFiles,
    pub(crate) repack: FnBa2Repack,
    pub(crate) pack_part_count: FnBa2PackPartCount,
    pub(crate) pack_get_part: FnBa2PackGetPart,
    pub(crate) pack_destroy: FnBa2PackDestroy,
    pub(crate) path_should_compress: FnBa2PathShouldCompress,
    pub(crate) get_summary: FnBa2GetSummary,
    pub(crate) find_identical: FnBa2FindIdentical,
    pub(crate) identical_count: FnBa2IdenticalCount,
    pub(crate) identical_get: FnBa2IdenticalGet,
    pub(crate) identical_destroy: FnBa2IdenticalDestroy,
    pub(crate) check_integrity: Option<FnArchiveCheckIntegrity>,
}

impl ArchiveFns {
    pub(crate) fn load(lib: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                rewrite_version: try_load_sym(lib, "radicle_ba2_rewrite_version")?,
                pack_files: try_load_sym(lib, "radicle_ba2_pack_files")?,
                repack: try_load_sym(lib, "radicle_ba2_repack")?,
                pack_part_count: try_load_sym(lib, "radicle_ba2_pack_part_count")?,
                pack_get_part: try_load_sym(lib, "radicle_ba2_pack_get_part")?,
                pack_destroy: try_load_sym(lib, "radicle_ba2_pack_destroy")?,
                path_should_compress: try_load_sym(lib, "radicle_ba2_path_should_compress")?,
                get_summary: try_load_sym(lib, "radicle_ba2_get_summary")?,
                find_identical: try_load_sym(lib, "radicle_ba2_find_identical")?,
                identical_count: try_load_sym(lib, "radicle_ba2_identical_count")?,
                identical_get: try_load_sym(lib, "radicle_ba2_identical_get")?,
                identical_destroy: try_load_sym(lib, "radicle_ba2_identical_destroy")?,
                check_integrity: try_load_sym(lib, "radicle_archive_check_integrity"),
                optimize_folder: try_load_sym(lib, "radicle_asset_optimize_folder"),
                collect_plugin: try_load_sym(lib, "radicle_asset_collect_plugin"),
                pbr_upgrade: try_load_sym(lib, "radicle_asset_pbr_upgrade"),
            })
        }
    }
}
