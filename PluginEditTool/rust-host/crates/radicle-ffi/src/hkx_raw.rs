use crate::assets_raw::{RadicleHkx, RadicleHkxAnimationHeader, RadicleHkxMotionHeader};
use crate::sym_table::sym_table;

type Hkx = *const RadicleHkx;
type OutBytes = *mut *mut u8;
type OutFloats = *mut *mut f32;
type OutIndices = *mut *mut i16;
type OutSize = *mut usize;
type Status = i32;

type FnBytes = unsafe extern "C" fn(Hkx, OutBytes, OutSize) -> Status;
type FnCount = unsafe extern "C" fn(Hkx, OutSize) -> Status;
type FnIndexBytes = unsafe extern "C" fn(Hkx, usize, OutBytes, OutSize) -> Status;
type FnIndexFloats = unsafe extern "C" fn(Hkx, usize, OutFloats, OutSize) -> Status;
type FnFloats = unsafe extern "C" fn(Hkx, OutFloats, OutSize) -> Status;
type FnIndices = unsafe extern "C" fn(Hkx, OutIndices, OutSize) -> Status;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxQsTransform {
    pub translation: [f32; 3],
    pub rotation: [f32; 4],
    pub scale: [f32; 3],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxTrackFlags {
    pub translation_animated: [u8; 3],
    pub rotation_animated: u8,
    pub scale_animated: [u8; 3],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBindingHeader {
    pub has_animation_offset: i32,
    pub animation_offset: usize,
    pub blend_hint: i32,
}

#[repr(C)]
pub struct RadicleHkxPlainClip {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleHkxClipRoles {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleHkxProjectChain {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleAssetStack {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxPlainClipInfo {
    pub length: f32,
    pub rate: f32,
    pub looping: i32,
    pub key_count: usize,
    pub track_count: usize,
    pub event_count: usize,
    pub root_motion_kind: i32,
    pub root_net_translation: [f32; 3],
    pub root_net_yaw: f32,
    pub root_mean_planar_speed: f32,
    pub root_mean_turn_rate: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxClipRoleInfo {
    pub looping: i32,
    pub playback_speed: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxChainLinkInfo {
    pub exists: i32,
    pub blocked: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorSummary {
    pub root_node: i32,
    pub event_count: usize,
    pub variable_count: usize,
    pub node_count: usize,
    pub state_machine_count: usize,
    pub state_count: usize,
    pub transition_count: usize,
    pub blender_count: usize,
    pub blend_child_count: usize,
    pub clip_count: usize,
    pub binding_count: usize,
    pub diagnostic_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorEventInfo {
    pub flags: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorVariableInfo {
    pub r#type: i32,
    pub role: i32,
    pub role_flags: u32,
    pub word: u32,
    pub int_value: i32,
    pub real_value: f32,
    pub has_vector: i32,
    pub vector: [f32; 4],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorNodeInfo {
    pub object: usize,
    pub kind: i32,
    pub kind_index: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorStateMachineInfo {
    pub node: usize,
    pub start_state_id: i32,
    pub change_event_id: i32,
    pub return_to_previous_event_id: i32,
    pub random_transition_event_id: i32,
    pub next_higher_event_id: i32,
    pub next_lower_event_id: i32,
    pub sync_variable_index: i32,
    pub start_state_mode: i32,
    pub self_transition_mode: i32,
    pub first_state: usize,
    pub state_count: usize,
    pub first_wildcard: usize,
    pub wildcard_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorStateInfo {
    pub state_machine: usize,
    pub state_id: i32,
    pub probability: f32,
    pub enable: i32,
    pub generator_node: i32,
    pub first_transition: usize,
    pub transition_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorTransitionInfo {
    pub state_machine: usize,
    pub state: i32,
    pub event_id: i32,
    pub to_state_id: i32,
    pub from_nested_state_id: i32,
    pub to_nested_state_id: i32,
    pub priority: i32,
    pub flags: u32,
    pub trigger_enter_event_id: i32,
    pub trigger_exit_event_id: i32,
    pub trigger_enter_time: f32,
    pub trigger_exit_time: f32,
    pub initiate_enter_event_id: i32,
    pub initiate_exit_event_id: i32,
    pub initiate_enter_time: f32,
    pub initiate_exit_time: f32,
    pub effect_node: i32,
    pub condition_kind: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorBlenderInfo {
    pub node: usize,
    pub blend_parameter: f32,
    pub min_cyclic_blend_parameter: f32,
    pub max_cyclic_blend_parameter: f32,
    pub index_of_sync_master_child: i32,
    pub flags: i32,
    pub parametric: i32,
    pub subtract_last_child: i32,
    pub blend_parameter_variable: i32,
    pub resolved: i32,
    pub first_child: usize,
    pub child_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorBlendChildInfo {
    pub blender: usize,
    pub generator_node: i32,
    pub weight: f32,
    pub world_from_model_weight: f32,
    pub has_bone_weights: i32,
    pub weight_variable: i32,
    pub contribution: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorClipInfo {
    pub node: usize,
    pub mode: i32,
    pub flags: u32,
    pub start_time: f32,
    pub playback_speed: f32,
    pub crop_start: f32,
    pub crop_end: f32,
    pub enforced_duration: f32,
    pub trigger_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorClipTriggerInfo {
    pub local_time: f32,
    pub event_id: i32,
    pub relative_to_end_of_clip: i32,
    pub acyclic: i32,
    pub is_annotation: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorEffectInfo {
    pub node: usize,
    pub duration: f32,
    pub start_fraction: f32,
    pub flags: u32,
    pub end_mode: i32,
    pub blend_curve: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorSequenceInfo {
    pub node: usize,
    pub blend_mode_function: i32,
    pub percent: f32,
    pub use_time_percentage: i32,
    pub time_percent: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorNotifyInfo {
    pub state: usize,
    pub exit: i32,
    pub event_id: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorBindingInfo {
    pub owner_kind: i32,
    pub owner_index: usize,
    pub variable_index: i32,
    pub bit_index: i32,
    pub binding_type: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxBehaviorEdgeInfo {
    pub parent: usize,
    pub child: i32,
    pub role: i32,
    pub slot: i32,
    pub weight: f32,
    pub has_bone_weights: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxIkSummary {
    pub foot_ik_driver_count: usize,
    pub foot_ik_leg_count: usize,
    pub foot_ik_controls_count: usize,
    pub foot_ik_control_leg_count: usize,
    pub look_at_count: usize,
    pub bs_look_at_count: usize,
    pub bs_look_at_bone_count: usize,
    pub hand_ik_driver_count: usize,
    pub hand_ik_hand_count: usize,
    pub hand_ik_controls_count: usize,
    pub hand_ik_control_hand_count: usize,
}

sym_table!(HkxCoreFns {
    read: unsafe extern "C" fn(*const u8, usize, *mut *mut RadicleHkx) -> Status = "radicle_hkx_read",
    read_file: unsafe extern "C" fn(*const std::ffi::c_char, *mut *mut RadicleHkx) -> Status = "radicle_hkx_read_file",
    destroy: unsafe extern "C" fn(*mut RadicleHkx) = "radicle_hkx_destroy",
    free_floats: unsafe extern "C" fn(*mut f32) = "radicle_free_floats",
    free_indices: unsafe extern "C" fn(*mut i16) = "radicle_hkx_free_indices",
    skeleton_name: FnBytes = "radicle_hkx_skeleton_name",
    bone_count: FnCount = "radicle_hkx_skeleton_bone_count",
    bone_name: FnIndexBytes = "radicle_hkx_skeleton_bone_name",
    bone_parent: unsafe extern "C" fn(Hkx, usize, *mut i16) -> Status = "radicle_hkx_skeleton_bone_parent",
    bone_pose: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxQsTransform) -> Status = "radicle_hkx_skeleton_bone_pose",
    lock_translation: unsafe extern "C" fn(Hkx, usize, *mut i32) -> Status = "radicle_hkx_skeleton_bone_lock_translation",
    reference_floats: FnFloats = "radicle_hkx_skeleton_reference_floats",
    float_slot_count: FnCount = "radicle_hkx_skeleton_float_slot_count",
    float_slot: unsafe extern "C" fn(Hkx, usize, *mut i32, OutBytes, OutSize) -> Status = "radicle_hkx_skeleton_float_slot",
    local_frame_count: FnCount = "radicle_hkx_skeleton_local_frame_count",
    local_frame: unsafe extern "C" fn(Hkx, usize, *mut i16, *mut i32) -> Status = "radicle_hkx_skeleton_local_frame",
    partition_count: FnCount = "radicle_hkx_skeleton_partition_count",
    partition: unsafe extern "C" fn(Hkx, usize, *mut i32, OutBytes, OutSize, *mut i16, *mut i16) -> Status = "radicle_hkx_skeleton_partition",
    animation_header: unsafe extern "C" fn(Hkx, *mut RadicleHkxAnimationHeader) -> Status = "radicle_hkx_read_animation_header",
    animation_class_name: FnBytes = "radicle_hkx_animation_class_name",
    track_translations: FnIndexFloats = "radicle_hkx_animation_track_translations",
    track_rotations: FnIndexFloats = "radicle_hkx_animation_track_rotations",
    track_scales: FnIndexFloats = "radicle_hkx_animation_track_scales",
    track_flags: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxTrackFlags) -> Status = "radicle_hkx_animation_track_flags",
    annotation_track_name: FnIndexBytes = "radicle_hkx_animation_annotation_track_name",
    annotation_count: unsafe extern "C" fn(Hkx, usize, OutSize) -> Status = "radicle_hkx_animation_annotation_count",
    annotation_time: unsafe extern "C" fn(Hkx, usize, usize, *mut f32) -> Status = "radicle_hkx_animation_annotation_time",
    annotation_text: unsafe extern "C" fn(Hkx, usize, usize, OutBytes, OutSize) -> Status = "radicle_hkx_animation_annotation_text",
    float_tracks: FnFloats = "radicle_hkx_animation_float_tracks",
    motion_header: unsafe extern "C" fn(Hkx, *mut RadicleHkxMotionHeader) -> Status = "radicle_hkx_read_motion_header",
    motion_samples: FnFloats = "radicle_hkx_motion_samples",
    binding_header: unsafe extern "C" fn(Hkx, *mut RadicleHkxBindingHeader) -> Status = "radicle_hkx_read_binding_header",
    binding_original_skeleton: FnBytes = "radicle_hkx_binding_original_skeleton_name",
    binding_track_to_bone: FnIndices = "radicle_hkx_binding_transform_track_to_bone",
    binding_float_track_to_slot: FnIndices = "radicle_hkx_binding_float_track_to_float_slot",
    binding_partitions: FnIndices = "radicle_hkx_binding_partitions",
    project_character_count: FnCount = "radicle_hkx_project_character_count",
    project_character_name: FnIndexBytes = "radicle_hkx_project_character_name",
    character_behavior_name: FnBytes = "radicle_hkx_character_behavior_name",
    character_rig_name: FnBytes = "radicle_hkx_character_rig_name",
    character_animation_count: FnCount = "radicle_hkx_character_animation_count",
    character_animation_name: FnIndexBytes = "radicle_hkx_character_animation_name",
});

sym_table!(HkxPlainFns {
    skeleton_rest: FnFloats = "radicle_hkx_plain_skeleton_rest",
    clip_sample: unsafe extern "C" fn(Hkx, Hkx, f32, i32, *mut *mut RadicleHkxPlainClip) -> Status = "radicle_hkx_plain_clip_sample",
    clip_destroy: unsafe extern "C" fn(*mut RadicleHkxPlainClip) = "radicle_hkx_plain_clip_destroy",
    clip_read_info: unsafe extern "C" fn(*const RadicleHkxPlainClip, *mut RadicleHkxPlainClipInfo) -> Status = "radicle_hkx_plain_clip_read_info",
    clip_track_bone: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, *mut i32) -> Status = "radicle_hkx_plain_clip_track_bone",
    clip_track_translations: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, OutFloats, OutSize) -> Status = "radicle_hkx_plain_clip_track_translations",
    clip_track_rotations: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, OutFloats, OutSize) -> Status = "radicle_hkx_plain_clip_track_rotations",
    clip_track_scales: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, OutFloats, OutSize) -> Status = "radicle_hkx_plain_clip_track_scales",
    clip_event_time: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, *mut f32) -> Status = "radicle_hkx_plain_clip_event_time",
    clip_event_name: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, OutBytes, OutSize) -> Status = "radicle_hkx_plain_clip_event_name",
    clip_root_motion: unsafe extern "C" fn(*const RadicleHkxPlainClip, OutFloats, OutSize) -> Status = "radicle_hkx_plain_clip_root_motion",
    roles_read: unsafe extern "C" fn(Hkx, *const std::ffi::c_char, *const std::ffi::c_char, *mut *mut RadicleHkxClipRoles) -> Status = "radicle_hkx_clip_roles_read",
    roles_destroy: unsafe extern "C" fn(*mut RadicleHkxClipRoles) = "radicle_hkx_clip_roles_destroy",
    roles_count: unsafe extern "C" fn(*const RadicleHkxClipRoles, OutSize) -> Status = "radicle_hkx_clip_roles_count",
    role_name: unsafe extern "C" fn(*const RadicleHkxClipRoles, usize, OutBytes, OutSize) -> Status = "radicle_hkx_clip_role_name",
    role_entry: unsafe extern "C" fn(*const RadicleHkxClipRoles, usize, OutBytes, OutSize) -> Status = "radicle_hkx_clip_role_entry",
    role_info: unsafe extern "C" fn(*const RadicleHkxClipRoles, usize, *mut RadicleHkxClipRoleInfo) -> Status = "radicle_hkx_clip_role_read_info",
});

type Chain = *const RadicleHkxProjectChain;

sym_table!(HkxChainFns {
    resolve: unsafe extern "C" fn(*const RadicleAssetStack, *const std::ffi::c_char, *mut *mut RadicleHkxProjectChain) -> Status = "radicle_hkx_project_chain_resolve",
    destroy: unsafe extern "C" fn(*mut RadicleHkxProjectChain) = "radicle_hkx_project_chain_destroy",
    root: unsafe extern "C" fn(Chain, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_root",
    animation_root: unsafe extern "C" fn(Chain, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_animation_root",
    link_count: unsafe extern "C" fn(Chain, OutSize) -> Status = "radicle_hkx_project_chain_link_count",
    link_info: unsafe extern "C" fn(Chain, usize, *mut RadicleHkxChainLinkInfo) -> Status = "radicle_hkx_project_chain_link_read_info",
    link_text: unsafe extern "C" fn(Chain, usize, i32, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_link_text",
    animation_count: unsafe extern "C" fn(Chain, OutSize) -> Status = "radicle_hkx_project_chain_animation_count",
    animation_info: unsafe extern "C" fn(Chain, usize, *mut RadicleHkxChainLinkInfo) -> Status = "radicle_hkx_project_chain_animation_read_info",
    animation_text: unsafe extern "C" fn(Chain, usize, i32, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_animation_text",
    problem_count: unsafe extern "C" fn(Chain, OutSize) -> Status = "radicle_hkx_project_chain_problem_count",
    problem: unsafe extern "C" fn(Chain, usize, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_problem",
    warning_count: unsafe extern "C" fn(Chain, OutSize) -> Status = "radicle_hkx_project_chain_warning_count",
    warning: unsafe extern "C" fn(Chain, usize, OutBytes, OutSize) -> Status = "radicle_hkx_project_chain_warning",
});

sym_table!(HkxBehaviorFns {
    summary: unsafe extern "C" fn(Hkx, *mut RadicleHkxBehaviorSummary) -> Status = "radicle_hkx_behavior_read_summary",
    graph_name: FnBytes = "radicle_hkx_behavior_graph_name",
    diagnostic: FnIndexBytes = "radicle_hkx_behavior_diagnostic",
    event_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorEventInfo) -> Status = "radicle_hkx_behavior_event_read_info",
    event_name: FnIndexBytes = "radicle_hkx_behavior_event_name",
    variable_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorVariableInfo) -> Status = "radicle_hkx_behavior_variable_read_info",
    variable_name: FnIndexBytes = "radicle_hkx_behavior_variable_name",
    node_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorNodeInfo) -> Status = "radicle_hkx_behavior_node_read_info",
    node_name: FnIndexBytes = "radicle_hkx_behavior_node_name",
    node_class: FnIndexBytes = "radicle_hkx_behavior_node_class",
    state_machine_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorStateMachineInfo) -> Status = "radicle_hkx_behavior_state_machine_read_info",
    state_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorStateInfo) -> Status = "radicle_hkx_behavior_state_read_info",
    state_name: FnIndexBytes = "radicle_hkx_behavior_state_name",
    notify_count: FnCount = "radicle_hkx_behavior_notify_count",
    notify_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorNotifyInfo) -> Status = "radicle_hkx_behavior_notify_read_info",
    notify_payload: FnIndexBytes = "radicle_hkx_behavior_notify_payload",
    transition_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorTransitionInfo) -> Status = "radicle_hkx_behavior_transition_read_info",
    transition_condition: FnIndexBytes = "radicle_hkx_behavior_transition_condition",
    transition_condition_class: FnIndexBytes = "radicle_hkx_behavior_transition_condition_class",
    blender_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorBlenderInfo) -> Status = "radicle_hkx_behavior_blender_read_info",
    blend_child_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorBlendChildInfo) -> Status = "radicle_hkx_behavior_blend_child_read_info",
    clip_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorClipInfo) -> Status = "radicle_hkx_behavior_clip_read_info",
    clip_animation: FnIndexBytes = "radicle_hkx_behavior_clip_animation",
    clip_bundle: FnIndexBytes = "radicle_hkx_behavior_clip_bundle",
    clip_trigger_info: unsafe extern "C" fn(Hkx, usize, usize, *mut RadicleHkxBehaviorClipTriggerInfo) -> Status = "radicle_hkx_behavior_clip_trigger_read_info",
    effect_count: FnCount = "radicle_hkx_behavior_effect_count",
    effect_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorEffectInfo) -> Status = "radicle_hkx_behavior_effect_read_info",
    binding_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorBindingInfo) -> Status = "radicle_hkx_behavior_binding_read_info",
    binding_member_path: FnIndexBytes = "radicle_hkx_behavior_binding_member_path",
    edge_count: FnCount = "radicle_hkx_behavior_edge_count",
    edge_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorEdgeInfo) -> Status = "radicle_hkx_behavior_edge_read_info",
    sequence_count: FnCount = "radicle_hkx_behavior_sequence_count",
    sequence_info: unsafe extern "C" fn(Hkx, usize, *mut RadicleHkxBehaviorSequenceInfo) -> Status = "radicle_hkx_behavior_sequence_read_info",
    sequence_name: FnIndexBytes = "radicle_hkx_behavior_sequence_name",
    ik_summary: unsafe extern "C" fn(Hkx, *mut RadicleHkxIkSummary) -> Status = "radicle_hkx_ik_read_summary",
});

sym_table!(AssetStackFns {
    open_roots: unsafe extern "C" fn(*const *const std::ffi::c_char, usize, *const *const std::ffi::c_char, usize, *mut *mut RadicleAssetStack) -> Status = "radicle_assets_open_roots",
    destroy: unsafe extern "C" fn(*mut RadicleAssetStack) = "radicle_assets_destroy",
    locate: unsafe extern "C" fn(*const RadicleAssetStack, *const std::ffi::c_char, *mut RadicleAssetLocation) -> Status = "radicle_assets_locate",
    locate_loose: unsafe extern "C" fn(*const RadicleAssetStack, *const std::ffi::c_char, OutBytes, OutSize, *mut u64, *mut i64) -> Status = "radicle_assets_locate_loose",
    read: unsafe extern "C" fn(*const RadicleAssetStack, *const std::ffi::c_char, OutBytes, OutSize, *mut RadicleAssetLocation) -> Status = "radicle_assets_read",
});

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleAssetLocation {
    pub origin: i32,
    pub archive_index: usize,
    pub entry_index: usize,
}

pub(crate) struct HkxFns {
    pub(crate) core: HkxCoreFns,
    pub(crate) plain: Option<HkxPlainFns>,
    pub(crate) chain: Option<HkxChainFns>,
    pub(crate) behavior: Option<HkxBehaviorFns>,
    pub(crate) stack: Option<AssetStackFns>,
    pub(crate) pose: Option<crate::hkx::HkxPoseFns>,
}

impl HkxFns {
    pub(crate) fn load(library: &libloading::Library) -> Option<Self> {
        Some(Self {
            core: HkxCoreFns::load(library)?,
            plain: HkxPlainFns::load(library),
            chain: HkxChainFns::load(library),
            behavior: HkxBehaviorFns::load(library),
            stack: AssetStackFns::load(library),
            pose: crate::hkx::HkxPoseFns::load(library),
        })
    }
}
