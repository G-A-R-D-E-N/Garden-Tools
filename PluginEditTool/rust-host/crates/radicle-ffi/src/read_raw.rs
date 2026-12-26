use std::ffi::{c_char, c_void};

use crate::papyrus_raw::{RadicleFormKey as Key, RadicleRecord, RadicleRecordInfo};
use crate::raw::RadicleEnv;

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Text {
    pub kind: i32,
    pub text: *const c_char,
    pub string_id: u32,
}

#[repr(C)]
pub struct Condition {
    pub flags_byte: u8,
    pub comparison_raw: u32,
    pub function: u16,
    pub unknown2: u16,
    pub param1: i32,
    pub param2: i32,
    pub run_on: u32,
    pub reference: u32,
    pub unknown3: i32,
    pub parameter1_string: *const c_char,
    pub parameter2_string: *const c_char,
}

#[repr(C)]
pub struct Response {
    pub emotion: Key,
    pub sound: Key,
    pub number: u8,
    pub unknown: u8,
    pub interrupt_percent: u16,
    pub camera_target_alias: i32,
    pub camera_location_alias: i32,
    pub text: Text,
    pub speaker_idle: Key,
    pub listener_idle: Key,
}

#[repr(C)]
pub struct Info {
    pub has_data: i32,
    pub flags: u16,
    pub reset_time_encoded: u16,
    pub has_reset_hours: i32,
    pub reset_hours: f64,
    pub previous_topic: Key,
    pub previous_info: Key,
    pub shared_info: Key,
    pub info_group: Key,
    pub speaker: Key,
    pub start_scene: Key,
    pub prompt: Text,
    pub responses: *const Response,
    pub response_count: usize,
    pub conditions: *const Condition,
    pub condition_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct Phase {
    pub name: *const c_char,
    pub has_editor_width: i32,
    pub editor_width: u32,
    pub has_flags: i32,
    pub flags: u16,
    pub has_quest_stages: i32,
    pub start_quest_stage: i16,
    pub completion_quest_stage: i16,
    pub start_conditions: *const Condition,
    pub start_condition_count: usize,
    pub completion_conditions: *const Condition,
    pub completion_condition_count: usize,
}

#[repr(C)]
pub struct Actor {
    pub alias: i32,
    pub flags: u32,
    pub behavior_flags: u32,
}

#[repr(C)]
pub struct Action {
    pub kind: u16,
    pub name: *const c_char,
    pub has_actor_alias: i32,
    pub actor_alias: i32,
    pub has_index: i32,
    pub index: u32,
    pub has_flags: i32,
    pub flags: u32,
    pub has_start_phase: i32,
    pub start_phase: u32,
    pub has_end_phase: i32,
    pub end_phase: u32,
    pub payload: *const c_void,
    pub payload_count: usize,
}

#[repr(C)]
pub struct Scene {
    pub has_flags: i32,
    pub flags: u32,
    pub parent_quest: Key,
    pub phases: *const Phase,
    pub phase_count: usize,
    pub actors: *const Actor,
    pub actor_count: usize,
    pub actions: *const Action,
    pub action_count: usize,
    pub conditions: *const Condition,
    pub condition_count: usize,
    pub template_scene: Key,
    pub has_last_action_index: i32,
    pub last_action_index: u32,
    pub has_fov_override: i32,
    pub fov_override: f32,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct StartEntry {
    pub scene: Key,
    pub phase_index: u16,
    pub has_phase_name: i32,
    pub phase_name: *const c_char,
    pub conditions: *const Condition,
    pub condition_count: usize,
}

#[repr(C)]
pub struct TargetLink {
    pub slot: i32,
    pub key: Key,
}

#[repr(C)]
pub struct ActionTarget {
    pub kind: u16,
    pub malformed: i32,
    pub end_scene_greeting: i32,
    pub has_max_seconds: i32,
    pub max_seconds: f32,
    pub has_min_seconds: i32,
    pub min_seconds: f32,
    pub has_camera: i32,
    pub camera_fov: f32,
    pub camera_rate: f32,
    pub has_emotion_type: i32,
    pub emotion_type: u32,
    pub has_emotion_value: i32,
    pub emotion_value: u32,
    pub has_quest_stage: i32,
    pub quest_stage: i16,
    pub has_dialogue_target_actor: i32,
    pub dialogue_target_actor: i32,
    pub links: *const TargetLink,
    pub link_count: usize,
    pub head_tracking: *const i32,
    pub head_tracking_count: usize,
    pub packages: *const Key,
    pub package_count: usize,
    pub start_entries: *const StartEntry,
    pub start_entry_count: usize,
}

#[repr(C)]
pub struct SceneTargets {
    pub has_quest_stages: i32,
    pub quest_begin_stage: i16,
    pub quest_end_stage: i16,
    pub actions: *const ActionTarget,
    pub action_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct FragmentCall {
    pub unknown: u8,
    pub script: *const c_char,
    pub function: *const c_char,
}

#[repr(C)]
pub struct PhaseFragment {
    pub phase_index: u32,
    pub phase_flag: u8,
    pub unknown: u8,
    pub script: *const c_char,
    pub function: *const c_char,
}

#[repr(C)]
pub struct SceneFragments {
    pub state: i32,
    pub failure: *const c_char,
    pub version: i32,
    pub flags: u8,
    pub script_name: *const c_char,
    pub has_on_begin: i32,
    pub on_begin: FragmentCall,
    pub has_on_end: i32,
    pub on_end: FragmentCall,
    pub phases: *const PhaseFragment,
    pub phase_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct FragmentRow {
    pub kind: u8,
    pub unknown: u8,
    pub script: *const c_char,
    pub function: *const c_char,
}

#[repr(C)]
pub struct InfoResult {
    pub has_stages: i32,
    pub begin_stage: u16,
    pub end_stage: u16,
    pub has_start_scene_phase: i32,
    pub start_scene_phase: *const c_char,
    pub fragment_state: i32,
    pub fragment_failure: *const c_char,
    pub fragment_version: i32,
    pub fragment_flags: u8,
    pub rows: *const FragmentRow,
    pub row_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct PackFragments {
    pub state: i32,
    pub failure: *const c_char,
    pub version: i32,
    pub flags: u8,
    pub script_name: *const c_char,
    pub rows: *const FragmentRow,
    pub row_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct ResponsePresentation {
    pub number: u8,
    pub has_emotion: u8,
    pub emotion: Key,
    pub emotion_raw: u32,
    pub emotion_editor_id: *const c_char,
    pub interrupt_percent: u16,
    pub has_idle_interrupt_percent: u8,
    pub idle_interrupt_percent: u16,
    pub camera_target_alias: i32,
    pub camera_location_alias: i32,
    pub has_camera_path: u8,
    pub camera_path: Key,
    pub has_speaker_idle: u8,
    pub speaker_idle: Key,
    pub has_listener_idle: u8,
    pub listener_idle: Key,
    pub text: Text,
    pub script_notes: *const c_char,
}

#[repr(C)]
pub struct Presentation {
    pub prompt: Text,
    pub responses: *const ResponsePresentation,
    pub response_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct ProcedureNode {
    pub is_leaf: i32,
    pub name: *const c_char,
    pub condition_count: u32,
    pub child_count: u32,
    pub has_flags: i32,
    pub flags: u32,
    pub opaque_begin: usize,
    pub opaque_end: usize,
    pub children: *const usize,
    pub children_count: usize,
}

#[repr(C)]
pub struct ProcedureTree {
    pub decoded: i32,
    pub region_begin: usize,
    pub region_end: usize,
    pub has_next_input_id: i32,
    pub next_input_id: u8,
    pub inputs: *const c_void,
    pub input_count: usize,
    pub nodes: *const ProcedureNode,
    pub node_count: usize,
    pub internal: *mut c_void,
}

#[repr(C)]
pub struct TreeMeta {
    pub version: u32,
    pub template_package: Key,
    pub resolved_from_template: i32,
}

#[repr(C)]
pub struct FlagOverride {
    pub set_flags: u32,
    pub clear_flags: u32,
    pub set_interrupt_flags: u16,
    pub clear_interrupt_flags: u16,
    pub preferred_speed: u8,
}

#[repr(C)]
pub struct NodeDetail {
    pub branch_type: i32,
    pub has_leaf_flags: i32,
    pub leaf_flags: u32,
    pub has_flag_override: i32,
    pub flag_override: FlagOverride,
    pub input_bindings: *const u8,
    pub input_binding_count: usize,
    pub conditions: *const Condition,
    pub condition_count: usize,
}

#[repr(C)]
pub struct FunctionFacts {
    pub name: *const c_char,
    pub takes_form_param: u8,
    pub first_param_is_quest: u8,
}

pub type FnFindPlugin = unsafe extern "C" fn(*const RadicleEnv, *const c_char, *mut usize) -> i32;
pub type FnPluginRecords =
    unsafe extern "C" fn(*const RadicleEnv, usize, *mut *mut *const RadicleRecord, *mut usize) -> i32;
pub type FnVersions = unsafe extern "C" fn(*const RadicleEnv, Key, *mut *mut *const RadicleRecord, *mut usize) -> i32;
pub type FnFreeRecords = unsafe extern "C" fn(*mut *const RadicleRecord);
pub type FnRecordInfo = unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *mut RadicleRecordInfo) -> i32;
pub type FnTopicChildren =
    unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *mut *mut *const RadicleRecord, *mut usize) -> i32;
pub type FnDecode<T> = unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *mut *const T) -> i32;
pub type FnFree<T> = unsafe extern "C" fn(*const T);
pub type FnProcedureMeta = unsafe extern "C" fn(*const ProcedureTree, *mut TreeMeta) -> i32;
pub type FnProcedureNode = unsafe extern "C" fn(*const ProcedureTree, usize, *mut NodeDetail) -> i32;
pub type FnRuntimeRowsRecord =
    unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *mut *mut *mut c_char, *mut usize) -> i32;
pub type FnActionTypeName = unsafe extern "C" fn(u16) -> *const c_char;
pub type FnPhaseFragmentField = unsafe extern "C" fn(u8) -> *const c_char;
pub type FnActionSecondsField = unsafe extern "C" fn(u16, i32) -> *const c_char;
pub type FnFunctionInfo = unsafe extern "C" fn(u16, *mut FunctionFacts) -> i32;
