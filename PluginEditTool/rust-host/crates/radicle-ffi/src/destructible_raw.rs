use std::ffi::c_char;

use libloading::Library;

use crate::cells_raw::RadicleFormKey;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::try_load_sym;

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct RadicleDestructibleMember {
    pub signature: [c_char; 5],
    pub data: *const u8,
    pub size: usize,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct RadicleDestructibleResistance {
    pub damage_type: RadicleFormKey,
    pub value: u32,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct RadicleDestructibleStage {
    pub members: *const RadicleDestructibleMember,
    pub member_count: usize,
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub(crate) struct RadicleDestructibleHeader {
    pub health: i32,
    pub stage_count: u8,
    pub flags: u8,
}

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct RadicleDestructibleGroup {
    pub header: RadicleDestructibleHeader,
    pub resistances: *const RadicleDestructibleResistance,
    pub resistance_count: usize,
    pub stages: *const RadicleDestructibleStage,
    pub stage_count: usize,
}

impl Default for RadicleDestructibleGroup {
    fn default() -> Self {
        Self {
            header: RadicleDestructibleHeader::default(),
            resistances: std::ptr::null(),
            resistance_count: 0,
            stages: std::ptr::null(),
            stage_count: 0,
        }
    }
}

pub(crate) type FnDestructibleGroupRead = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    record: RadicleFormKey,
    out_group: *mut RadicleDestructibleGroup,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleGroupFree = unsafe extern "C" fn(group: *mut RadicleDestructibleGroup);
pub(crate) type FnDestructibleRecordOp = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleStageOp = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    index: usize,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleMemberOp = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    stage_index: usize,
    member: *const c_char,
    out_status: *mut i32,
) -> i32;

pub(crate) type FnDestructibleSetHeader = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    health: i64,
    flags: i64,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleSetStageValue = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    stage_index: usize,
    field: i32,
    value: i64,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleStageValueText = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    record: RadicleFormKey,
    stage_index: usize,
    field: i32,
    out_text: *mut *mut c_char,
) -> i32;
pub(crate) type FnDestructibleFreeText = unsafe extern "C" fn(text: *mut c_char);
pub(crate) type FnDestructibleSetResistanceValue = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    record: RadicleFormKey,
    index: usize,
    value: i64,
    out_status: *mut i32,
) -> i32;
pub(crate) type FnDestructibleSetDamageType = unsafe extern "C" fn(
    plugin: *mut RadiclePlugin,
    env: *const RadicleEnv,
    record: RadicleFormKey,
    index: usize,
    damage_type: *const c_char,
    out_status: *mut i32,
) -> i32;

#[derive(Clone, Copy)]
pub(crate) struct DestructibleFns {
    pub group_read: FnDestructibleGroupRead,
    pub group_free: FnDestructibleGroupFree,
    pub insert_header: FnDestructibleRecordOp,
    pub remove_header: FnDestructibleRecordOp,
    pub insert_stage: FnDestructibleStageOp,
    pub remove_stage: FnDestructibleStageOp,
    pub insert_member: FnDestructibleMemberOp,
    pub remove_member: FnDestructibleMemberOp,
    pub set_header: FnDestructibleSetHeader,
    pub set_stage_value: FnDestructibleSetStageValue,
    pub set_resistance_value: FnDestructibleSetResistanceValue,
    pub set_damage_type: FnDestructibleSetDamageType,
    pub stage_value_text: FnDestructibleStageValueText,
    pub free_text: FnDestructibleFreeText,
}

impl DestructibleFns {
    pub(crate) fn load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                group_read: try_load_sym(library, "radicle_plugin_destructible_group_read")?,
                group_free: try_load_sym(library, "radicle_free_destructible_group")?,
                insert_header: try_load_sym(library, "radicle_plugin_insert_destructible_header")?,
                remove_header: try_load_sym(library, "radicle_plugin_remove_destructible_header")?,
                insert_stage: try_load_sym(library, "radicle_plugin_insert_destructible_stage")?,
                remove_stage: try_load_sym(library, "radicle_plugin_remove_destructible_stage")?,
                insert_member: try_load_sym(library, "radicle_plugin_insert_destructible_stage_member")?,
                remove_member: try_load_sym(library, "radicle_plugin_remove_destructible_stage_member")?,
                set_header: try_load_sym(library, "radicle_plugin_destructible_set_header")?,
                set_stage_value: try_load_sym(library, "radicle_plugin_destructible_set_stage_value")?,
                set_resistance_value: try_load_sym(library, "radicle_plugin_destructible_set_resistance_value")?,
                set_damage_type: try_load_sym(library, "radicle_plugin_destructible_set_resistance_damage_type_in_env")?,
                stage_value_text: try_load_sym(library, "radicle_plugin_destructible_stage_value_text")?,
                free_text: try_load_sym(library, "radicle_free_text")?,
            })
        }
    }
}
