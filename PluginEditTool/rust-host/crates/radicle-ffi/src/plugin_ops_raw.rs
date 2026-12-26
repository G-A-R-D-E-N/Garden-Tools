use std::ffi::c_char;

use crate::raw::{RadicleEnv, RadicleMasterDescriptor, RadiclePlugin};

pub type FnSetLightFlag = unsafe extern "C" fn(plugin: *mut RadiclePlugin, light: i32) -> i32;

pub type FnSortMasters =
    unsafe extern "C" fn(plugin: *mut RadiclePlugin, env: *const RadicleEnv) -> i32;

pub type FnRemapMasters = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    masters: *const RadicleMasterDescriptor,
    master_count: usize,
) -> i32;

pub type FnCompactToEslDetailed = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    out_status: *mut i32,
    out_remapped: *mut usize,
    out_next_form_id: *mut u32,
    out_blockers: *mut *mut *mut c_char,
    out_blocker_count: *mut usize,
) -> i32;

pub type FnPluginRecalculateObjectBounds = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    request_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnEnvVwdFromMeshes = unsafe extern "C" fn(
    env: *const RadicleEnv,
    target: *mut RadiclePlugin,
    request_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnEnvCompareRecord = unsafe extern "C" fn(
    env: *const RadicleEnv,
    before_plugin: *const c_char,
    after_plugin: *const c_char,
    form_key: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnEnvDiffPlugins = unsafe extern "C" fn(
    env: *const RadicleEnv,
    before_plugin: *const c_char,
    after_plugin: *const c_char,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct RadicleFlagRow {
    pub bit: u32,
    pub name: *const c_char,
}

pub type FnRecordFlagTable = unsafe extern "C" fn(
    signature: *const c_char,
    out_rows: *mut *const RadicleFlagRow,
    out_count: *mut usize,
) -> i32;
