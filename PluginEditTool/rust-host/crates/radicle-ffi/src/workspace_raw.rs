use std::ffi::c_char;

use crate::raw::RadiclePlugin;

#[repr(C)]
pub struct RadicleEditHistory {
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
            plugin: std::ptr::null(),
            local_id: 0,
        }
    }
}

pub type FnHistoryCreate =
    unsafe extern "C" fn(out_history: *mut *mut RadicleEditHistory) -> i32;
pub type FnHistoryDestroy = unsafe extern "C" fn(history: *mut RadicleEditHistory);
pub type FnHistoryRecord =
    unsafe extern "C" fn(history: *mut RadicleEditHistory, before: *const RadiclePlugin) -> i32;
pub type FnHistoryUndo =
    unsafe extern "C" fn(history: *mut RadicleEditHistory, patch: *mut RadiclePlugin) -> i32;
pub type FnHistoryRedo =
    unsafe extern "C" fn(history: *mut RadicleEditHistory, patch: *mut RadiclePlugin) -> i32;
pub type FnHistoryCount =
    unsafe extern "C" fn(history: *const RadicleEditHistory, out_count: *mut usize) -> i32;
pub type FnHistoryRevision =
    unsafe extern "C" fn(history: *const RadicleEditHistory, out_revision: *mut u64) -> i32;

pub type FnPluginApplyRecordJson = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    form_key: RadicleFormKey,
    json_utf8: *const c_char,
    options: u32,
    out_results: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub type FnPluginSetRecordField = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    key: RadicleFormKey,
    path: *const c_char,
    index: usize,
    text: *const c_char,
) -> i32;

pub type FnPluginMakeEmpty =
    unsafe extern "C" fn(filename: *const c_char, out_plugin: *mut *mut RadiclePlugin) -> i32;

pub type FnPluginCleanUnusedMasters = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    out_status: *mut i32,
    out_removed: *mut *mut *mut c_char,
    out_removed_count: *mut usize,
) -> i32;
