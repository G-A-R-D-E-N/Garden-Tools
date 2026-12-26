use std::ffi::c_char;

use libloading::Library;

use crate::cells_raw::RadicleFormKey;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::try_load_sym;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct UndeleteCounts {
    pub undeleted: usize,
    pub injected: usize,
    pub incomplete: usize,
    pub undecodable: usize,
    pub non_reference: usize,
    pub navmeshes: usize,
}

#[repr(C)]
pub(crate) struct RadicleValidateOptions {
    pub contract_json: *const c_char,
    pub minimum_severity: *const c_char,
    pub script_dirs: *const *const c_char,
    pub script_dir_count: usize,
}

pub(crate) type FnEnvValidatePlugin = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    options: *const RadicleValidateOptions,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnEnvIdenticalToMaster = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    limit: usize,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub(crate) type FnEnvDeletedCounts = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    out_records: *mut usize,
    out_references: *mut usize,
    out_navmeshes: *mut usize,
) -> i32;

pub(crate) type FnEnvUnusedMasters = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
    out_complete: *mut i32,
) -> i32;

pub(crate) type FnEnvEslEligibility = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    out_native_records: *mut usize,
    out_out_of_range: *mut usize,
    out_capacity: *mut usize,
) -> i32;

pub(crate) type FnEnvFindUnreachable = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnEnvLeveledListCycles = unsafe extern "C" fn(
    env: *const RadicleEnv,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnEnvLoadOrderHealth = unsafe extern "C" fn(
    env: *const RadicleEnv,
    writable: *const i32,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnEnvRecordStrings = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub(crate) type FnPluginRemoveIdentical = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    env: *const RadicleEnv,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub(crate) type FnPluginIsLocalized =
    unsafe extern "C" fn(plugin: *const RadiclePlugin, out_localized: *mut i32) -> i32;

pub(crate) type FnPluginUndeleteReferences = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    env: *const RadicleEnv,
    skip_if_deleted_navmesh: i32,
    out_counts: *mut UndeleteCounts,
) -> i32;

pub(crate) struct MaintenanceFns {
    pub(crate) remove_identical_to_master: Option<FnPluginRemoveIdentical>,
    pub(crate) undelete_references: Option<FnPluginUndeleteReferences>,
    pub(crate) is_localized: Option<FnPluginIsLocalized>,
    pub(crate) identical_to_master: Option<FnEnvIdenticalToMaster>,
    pub(crate) deleted_counts: Option<FnEnvDeletedCounts>,
    pub(crate) unused_masters: Option<FnEnvUnusedMasters>,
    pub(crate) esl_eligibility: Option<FnEnvEslEligibility>,
    pub(crate) find_unreachable: Option<FnEnvFindUnreachable>,
    pub(crate) leveled_list_cycles: Option<FnEnvLeveledListCycles>,
    pub(crate) identical_to_previous_override: Option<FnEnvIdenticalToMaster>,
    pub(crate) load_order_health: Option<FnEnvLoadOrderHealth>,
    pub(crate) record_use_info: Option<FnEnvRecordStrings>,
    pub(crate) record_dependencies: Option<FnEnvRecordStrings>,
    pub(crate) record_history: Option<FnEnvRecordStrings>,
    pub(crate) version_stack: Option<FnEnvRecordStrings>,
    pub(crate) validate_plugin: Option<FnEnvValidatePlugin>,
}

impl MaintenanceFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                remove_identical_to_master: try_load_sym(
                    library,
                    "radicle_plugin_remove_identical_to_master",
                ),
                undelete_references: try_load_sym(
                    library,
                    "radicle_plugin_undelete_and_disable_references",
                ),
                is_localized: try_load_sym(library, "radicle_plugin_is_localized"),
                identical_to_master: try_load_sym(library, "radicle_env_identical_to_master"),
                deleted_counts: try_load_sym(library, "radicle_env_deleted_counts"),
                unused_masters: try_load_sym(library, "radicle_env_unused_masters"),
                esl_eligibility: try_load_sym(library, "radicle_env_esl_eligibility"),
                find_unreachable: try_load_sym(library, "radicle_env_find_unreachable"),
                leveled_list_cycles: try_load_sym(library, "radicle_env_leveled_list_cycles"),
                identical_to_previous_override: try_load_sym(
                    library,
                    "radicle_env_identical_to_previous_override",
                ),
                load_order_health: try_load_sym(library, "radicle_env_load_order_health"),
                record_use_info: try_load_sym(library, "radicle_env_record_use_info"),
                record_dependencies: try_load_sym(library, "radicle_env_record_dependencies"),
                record_history: try_load_sym(library, "radicle_env_record_history"),
                version_stack: try_load_sym(library, "radicle_env_version_stack"),
                validate_plugin: try_load_sym(library, "radicle_env_validate_plugin"),
            }
        }
    }
}
