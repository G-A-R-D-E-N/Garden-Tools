use std::ffi::c_char;

use crate::raw::RadicleEnv;
use crate::records::{RadicleFormKey, RadicleRecord};

pub type FnEnvPluginRecords = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin_index: usize,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;

pub type FnRecordTopicChildren = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;

pub type FnRecordGetContainer = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_group_type: *mut i32,
    out_worldspace: *mut RadicleFormKey,
    out_cell: *mut RadicleFormKey,
) -> i32;

pub type FnEnvPluginMaster = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin_index: usize,
    master_index: usize,
    out_filename: *mut *const c_char,
    out_resolved: *mut i32,
) -> i32;

pub type FnSchemaRecordSignatures =
    unsafe extern "C" fn(out_signatures: *mut *mut *mut c_char, out_count: *mut usize) -> i32;

pub type FnSchemaRecordSignaturesFree = unsafe extern "C" fn(signatures: *mut *mut c_char);
