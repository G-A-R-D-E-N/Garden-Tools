use std::ffi::c_char;

use libloading::Library;

use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::try_load_sym;

#[repr(C)]
pub struct RadicleLocalizationTables {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleStrings {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleLocalFormKey {
    pub plugin: *const c_char,
    pub local_id: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleLocalizationResult {
    pub status: i32,
    pub converted: usize,
    pub empty_text: usize,
}

pub(crate) type FnTablesCreate =
    unsafe extern "C" fn(out_tables: *mut *mut RadicleLocalizationTables) -> i32;
pub(crate) type FnTablesLoad = unsafe extern "C" fn(
    data_dir: *const c_char,
    plugin_file_name: *const c_char,
    language: *const c_char,
    out_tables: *mut *mut RadicleLocalizationTables,
) -> i32;
pub(crate) type FnTablesWrite = unsafe extern "C" fn(
    tables: *const RadicleLocalizationTables,
    data_dir: *const c_char,
    plugin_file_name: *const c_char,
    language: *const c_char,
) -> i32;
pub(crate) type FnTablesDestroy = unsafe extern "C" fn(tables: *mut RadicleLocalizationTables);
pub(crate) type FnPluginLocalize = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    tables: *mut RadicleLocalizationTables,
    out_result: *mut RadicleLocalizationResult,
) -> i32;
pub(crate) type FnPluginSetLocalizedString = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleLocalFormKey,
    subrecord_signature: *const c_char,
    index: usize,
    text: *const c_char,
    tables: *mut RadicleLocalizationTables,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnPluginLocalizedStringId = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    record: RadicleLocalFormKey,
    subrecord_signature: *const c_char,
    index: usize,
    out_found: *mut i32,
    out_id: *mut u32,
    out_source: *mut i32,
) -> i32;
pub(crate) type FnStringTableBytesIds = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    source: i32,
    out_ids: *mut u32,
    capacity: usize,
    out_count: *mut usize,
) -> i32;
pub(crate) type FnStringTableBytesCopyIds = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    source: i32,
    old_ids: *const u32,
    new_ids: *const u32,
    count: usize,
    out_status: *mut i32,
    out_conflict_id: *mut u32,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnStringsLoadWithAssets = unsafe extern "C" fn(
    env: *const RadicleEnv,
    strings_dir: *const c_char,
    language: *const c_char,
    assets: *const std::ffi::c_void,
    out_strings: *mut *mut RadicleStrings,
) -> i32;
pub(crate) type FnStringsLoadFromAssets = unsafe extern "C" fn(
    env: *const RadicleEnv,
    language: *const c_char,
    assets: *const std::ffi::c_void,
    out_strings: *mut *mut RadicleStrings,
) -> i32;
pub(crate) type FnStringsDestroy = unsafe extern "C" fn(strings: *mut RadicleStrings);
pub(crate) type FnStringsTablePath = unsafe extern "C" fn(
    strings: *const RadicleStrings,
    plugin_index: usize,
    source: i32,
    out_path: *mut *const c_char,
) -> i32;
pub(crate) type FnStringsLookup = unsafe extern "C" fn(
    strings: *const RadicleStrings,
    plugin_index: usize,
    source: i32,
    string_id: u32,
    out_text: *mut *const c_char,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnStringTableEntriesJson = unsafe extern "C" fn(
    path: *const c_char,
    source: i32,
    filter: *const c_char,
    offset: usize,
    limit: usize,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnStringTableBytesEntriesJson = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    source: i32,
    filter: *const c_char,
    offset: usize,
    limit: usize,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnFreeText = unsafe extern "C" fn(text: *mut c_char);

pub(crate) struct LocalizationFns {
    pub(crate) tables_create: FnTablesCreate,
    pub(crate) tables_load: FnTablesLoad,
    pub(crate) tables_write: FnTablesWrite,
    pub(crate) tables_destroy: FnTablesDestroy,
    pub(crate) localize: FnPluginLocalize,
    pub(crate) delocalize: FnPluginLocalize,
    pub(crate) set_localized_string: FnPluginSetLocalizedString,
    pub(crate) localized_string_id: FnPluginLocalizedStringId,
    pub(crate) table_bytes_ids: FnStringTableBytesIds,
    pub(crate) table_bytes_copy_ids: FnStringTableBytesCopyIds,
    pub(crate) strings_load: FnStringsLoadWithAssets,
    pub(crate) strings_load_from_assets: Option<FnStringsLoadFromAssets>,
    pub(crate) strings_destroy: FnStringsDestroy,
    pub(crate) strings_table_path: FnStringsTablePath,
    pub(crate) strings_lookup: FnStringsLookup,
    pub(crate) table_entries_json: Option<FnStringTableEntriesJson>,
    pub(crate) table_bytes_entries_json: Option<FnStringTableBytesEntriesJson>,
    pub(crate) free_text: Option<FnFreeText>,
}

impl LocalizationFns {
    pub(crate) fn load(lib: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                tables_create: try_load_sym(lib, "radicle_localization_tables_create")?,
                tables_load: try_load_sym(lib, "radicle_localization_tables_load")?,
                tables_write: try_load_sym(lib, "radicle_localization_tables_write")?,
                tables_destroy: try_load_sym(lib, "radicle_localization_tables_destroy")?,
                localize: try_load_sym(lib, "radicle_plugin_localize")?,
                delocalize: try_load_sym(lib, "radicle_plugin_delocalize")?,
                set_localized_string: try_load_sym(lib, "radicle_plugin_set_localized_string")?,
                localized_string_id: try_load_sym(lib, "radicle_plugin_localized_string_id")?,
                table_bytes_ids: try_load_sym(lib, "radicle_string_table_bytes_ids")?,
                table_bytes_copy_ids: try_load_sym(lib, "radicle_string_table_bytes_copy_ids")?,
                strings_load: try_load_sym(lib, "radicle_strings_load_with_assets")?,
                strings_load_from_assets: try_load_sym(lib, "radicle_strings_load_from_assets"),
                strings_destroy: try_load_sym(lib, "radicle_strings_destroy")?,
                strings_table_path: try_load_sym(lib, "radicle_strings_table_path")?,
                strings_lookup: try_load_sym(lib, "radicle_strings_lookup")?,
                table_entries_json: try_load_sym(lib, "radicle_string_table_entries_json"),
                table_bytes_entries_json: try_load_sym(
                    lib,
                    "radicle_string_table_bytes_entries_json",
                ),
                free_text: try_load_sym(lib, "radicle_free_text"),
            })
        }
    }
}
