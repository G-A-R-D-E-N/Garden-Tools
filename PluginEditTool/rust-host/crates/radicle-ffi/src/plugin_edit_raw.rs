use std::ffi::c_char;

use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::records::RadicleRecord;
use crate::workspace_raw::RadicleFormKey;

pub type FnCreateRecord = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    signature: *const c_char,
    editor_id: *const c_char,
    out_key: *mut RadicleFormKey,
) -> i32;

pub type FnDeleteLocalRecord = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    out_status: *mut i32,
) -> i32;

pub type FnRenumberRecord =
    unsafe extern "C" fn(plugin: *mut RadiclePlugin, key: RadicleFormKey, new_local_id: u32) -> i32;

pub type FnRenumberFormId = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    new_local_id: u32,
    repoint_links: i32,
    out_key: *mut RadicleFormKey,
) -> i32;

pub type FnSetRecordText = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    index: usize,
    text: *const c_char,
) -> i32;

pub type FnSetRecordEditorId = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    editor_id: *const c_char,
) -> i32;

pub type FnSetRecordFormLink = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    index: usize,
    target: *const RadicleFormKey,
) -> i32;

pub type FnSetRecordFlags = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    flags: u32,
    out_status: *mut i32,
) -> i32;

pub type FnSetFurnitureMarkers = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    offsets_rotation: *const f32,
    enabled: *const u8,
    entry_types: *const u8,
    count: usize,
) -> i32;

pub type FnSetRecordFlag = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    value: i32,
    out_changed: *mut i32,
) -> i32;

pub type FnGetRecordFlag = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    out_value: *mut i32,
) -> i32;

pub type FnEnvGetRecordFlag = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    path: *const c_char,
    out_value: *mut i32,
) -> i32;

pub type FnListSize = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    out_size: *mut usize,
) -> i32;

pub type FnListInsert = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    at: usize,
    target: *const RadicleFormKey,
) -> i32;

pub type FnListRemove = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    at: usize,
) -> i32;

pub type FnStringsLoadAssets = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    strings_dir: *const c_char,
    language: *const c_char,
    assets: *const crate::hkx_raw::RadicleAssetStack,
) -> i32;
pub type FnCopyRecord = unsafe extern "C" fn(
    destination: *mut RadiclePlugin,
    source: *const RadiclePlugin,
    record: RadicleFormKey,
    overwrite: i32,
    out_status: *mut i32,
) -> i32;

pub type FnDeepCopyLinks = unsafe extern "C" fn(
    source: *const RadiclePlugin,
    record: RadicleFormKey,
    out_keys: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub type FnCopyRecordAsNew = unsafe extern "C" fn(
    destination: *mut RadiclePlugin,
    source: *const RadiclePlugin,
    record: RadicleFormKey,
    editor_id: *const c_char,
    remove_prefix: *const c_char,
    remove_suffix: *const c_char,
    prefix: *const c_char,
    suffix: *const c_char,
    out_key: *mut RadicleFormKey,
) -> i32;

pub type FnSubrecordAdd = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    signature: *const c_char,
) -> i32;

pub type FnSubrecordRemove = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    signature: *const c_char,
    occurrence: usize,
) -> i32;

pub type FnPolicyName = unsafe extern "C" fn(name: *const c_char) -> i32;
