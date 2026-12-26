use std::ffi::c_char;
use std::ptr;

use libloading::Library;

use crate::raw::RadiclePluginKind;
use crate::try_load_sym;

#[repr(C)]
pub struct RadicleSaveHeader {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSaveHeaderInfo {
    pub version: u32,
    pub save_number: u32,
    pub player_name: *const c_char,
    pub level: u32,
    pub location: *const c_char,
    pub playtime: *const c_char,
    pub race: *const c_char,
    pub sex: u16,
    pub current_xp: f32,
    pub required_xp: f32,
    pub filetime: u64,
    pub screenshot_width: u32,
    pub screenshot_height: u32,
    pub screenshot: *const u8,
    pub screenshot_size: usize,
    pub form_version: u8,
    pub game_version: *const c_char,
    pub plugin_count: usize,
    pub light_plugin_count: usize,
}

impl Default for RadicleSaveHeaderInfo {
    fn default() -> Self {
        Self {
            version: 0,
            save_number: 0,
            player_name: ptr::null(),
            level: 0,
            location: ptr::null(),
            playtime: ptr::null(),
            race: ptr::null(),
            sex: 0,
            current_xp: 0.0,
            required_xp: 0.0,
            filetime: 0,
            screenshot_width: 0,
            screenshot_height: 0,
            screenshot: ptr::null(),
            screenshot_size: 0,
            form_version: 0,
            game_version: ptr::null(),
            plugin_count: 0,
            light_plugin_count: 0,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSaveHealth {
    pub save_version: u32,
    pub save_number: u32,
    pub player_level: u32,
    pub string_table_count: u32,
    pub string_table_cap: u32,
    pub string_table_usage_ratio: f64,
    pub string_table_bloated: i32,
    pub plugin_count: u32,
    pub light_plugin_count: u32,
    pub missing_plugin_count: u32,
    pub missing_light_plugin_count: u32,
    pub script_def_count: u32,
    pub script_instance_count: u32,
    pub unattached_instance_count: u32,
    pub undefined_element_count: u32,
    pub active_thread_count: u32,
    pub change_form_count: u32,
    pub orphan_change_form_count: u32,
    pub global_variable_count: u32,
    pub f4se_status: i32,
    pub f4se_version: u32,
    pub f4se_runtime_version: u32,
    pub f4se_plugin_count: u32,
    pub f4se_chunk_count: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSaveGlobalEdit {
    pub form_id: u32,
    pub value: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSaveCleanOptions {
    pub purge_unattached_instances: i32,
    pub purge_undefined_elements: i32,
    pub purge_orphan_change_forms: i32,
    pub terminate_thread_ids: *const u32,
    pub terminate_thread_count: usize,
    pub active_plugins: *const *const c_char,
    pub active_plugin_count: usize,
    pub global_edits: *const RadicleSaveGlobalEdit,
    pub global_edit_count: usize,
    pub create_backup: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSaveCleanReport {
    pub dry_run: i32,
    pub removed_unattached_instances: u32,
    pub removed_undefined_elements: u32,
    pub terminated_threads: u32,
    pub removed_orphan_change_forms: u32,
    pub edited_globals: u32,
    pub original_size: usize,
    pub cleaned_size: usize,
}

pub(crate) type FnSaveHeaderParse = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out: *mut *mut RadicleSaveHeader,
) -> i32;
pub(crate) type FnSaveHeaderGetInfo = unsafe extern "C" fn(
    header: *const RadicleSaveHeader,
    out_info: *mut RadicleSaveHeaderInfo,
) -> i32;
pub(crate) type FnSaveHeaderPlugin = unsafe extern "C" fn(
    header: *const RadicleSaveHeader,
    kind: RadiclePluginKind,
    index: usize,
    out_name: *mut *const c_char,
) -> i32;
pub(crate) type FnSaveHeaderFree = unsafe extern "C" fn(header: *mut RadicleSaveHeader);
pub(crate) type FnSaveAnalyzeFile = unsafe extern "C" fn(
    fos_path: *const c_char,
    active_plugins: *const *const c_char,
    active_plugin_count: usize,
    out_health: *mut RadicleSaveHealth,
) -> i32;
pub(crate) type FnSaveMissingPlugins = unsafe extern "C" fn(
    fos_bytes: *const u8,
    fos_size: usize,
    active_plugins: *const *const c_char,
    active_plugin_count: usize,
    out_comparable: *mut i32,
    out_full_names: *mut *mut *mut c_char,
    out_full_count: *mut usize,
    out_light_names: *mut *mut *mut c_char,
    out_light_count: *mut usize,
) -> i32;
pub(crate) type FnSavePreviewClean = unsafe extern "C" fn(
    fos_bytes: *const u8,
    fos_size: usize,
    options: *const RadicleSaveCleanOptions,
    out_report: *mut RadicleSaveCleanReport,
) -> i32;
pub(crate) type FnSaveApplyCleanFile = unsafe extern "C" fn(
    fos_path: *const c_char,
    checked_bytes: *const u8,
    checked_size: usize,
    output_path: *const c_char,
    options: *const RadicleSaveCleanOptions,
    out_report: *mut RadicleSaveCleanReport,
) -> i32;

pub(crate) struct SaveFns {
    pub(crate) header_parse: FnSaveHeaderParse,
    pub(crate) header_get_info: FnSaveHeaderGetInfo,
    pub(crate) header_plugin: FnSaveHeaderPlugin,
    pub(crate) header_free: FnSaveHeaderFree,
    pub(crate) analyze_file: FnSaveAnalyzeFile,
    pub(crate) missing_plugins: FnSaveMissingPlugins,
    pub(crate) preview_clean: FnSavePreviewClean,
    pub(crate) apply_clean_file: Option<FnSaveApplyCleanFile>,
}

impl SaveFns {
    pub(crate) fn load(lib: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                header_parse: try_load_sym(lib, "radicle_save_header_parse")?,
                header_get_info: try_load_sym(lib, "radicle_save_header_get_info")?,
                header_plugin: try_load_sym(lib, "radicle_save_header_plugin")?,
                header_free: try_load_sym(lib, "radicle_save_header_free")?,
                analyze_file: try_load_sym(lib, "radicle_save_analyze_file")?,
                missing_plugins: try_load_sym(lib, "radicle_save_missing_plugins")?,
                preview_clean: try_load_sym(lib, "radicle_save_preview_clean")?,
                apply_clean_file: try_load_sym(lib, "radicle_save_apply_checked_clean_file"),
            })
        }
    }
}
