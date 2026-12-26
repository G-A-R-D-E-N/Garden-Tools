use std::ffi::CString;
use std::path::Path;
use std::ptr;

use crate::assets_raw::{RadicleHkx, RadicleHkxAnimationHeader, RadicleHkxMotionHeader};
use crate::error::{RadicleError, Result};
use crate::hkx_raw::*;
use crate::ffi_util::{not_found_as_default, within_item_limit};
use crate::{path_to_cstring, RadicleLibrary, RadicleStatus};

pub(crate) use crate::hkx_raw::HkxFns;
pub(crate) use race::RaceFns;

mod asset_stack;
mod pose;
mod race;

pub use asset_stack::{AssetLocation, AssetStack, HkxChainLink, HkxProjectChain};
pub(crate) use pose::HkxPoseFns;
pub use pose::{HkxBoneMotion, HkxClipPose, HkxMotionQuery};
pub use race::RaceSubgraph;

#[derive(Debug, Clone, PartialEq)]
pub struct HkxFloatSlot {
    pub name: Option<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxPartition {
    pub name: Option<String>,
    pub start_bone: i16,
    pub bone_count: i16,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxAnnotationTrack {
    pub name: String,
    pub annotations: Vec<(f32, String)>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxClipEvent {
    pub time: f32,
    pub name: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxClipRole {
    pub name: String,
    pub entry: String,
    pub looping: bool,
    pub playback_speed: f32,
}

impl RadicleLibrary {
    pub(crate) fn hkx_api(&self) -> Result<&HkxFns> {
        self.inner.hkx_doc.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_hkx",
        })
    }

    pub fn supports_hkx_doc(&self) -> bool {
        self.inner.hkx_doc.is_some()
    }

    pub fn hkx_open(&self, bytes: &[u8]) -> Result<HkxDoc> {
        let fns = self.hkx_api()?;
        let mut raw: *mut RadicleHkx = ptr::null_mut();
        self.check_status(unsafe { (fns.core.read)(bytes.as_ptr(), bytes.len(), &mut raw) })?;
        Ok(HkxDoc {
            lib: self.clone(),
            raw,
        })
    }

    pub fn hkx_open_file(&self, path: &Path) -> Result<HkxDoc> {
        let fns = self.hkx_api()?;
        let c_path = path_to_cstring(path)?;
        let mut raw: *mut RadicleHkx = ptr::null_mut();
        self.check_status(unsafe { (fns.core.read_file)(c_path.as_ptr(), &mut raw) })?;
        Ok(HkxDoc {
            lib: self.clone(),
            raw,
        })
    }

    pub fn hkx_plain_clip_sample(
        &self,
        skeleton: &HkxDoc,
        clip: &HkxDoc,
        rate: f32,
        looping: bool,
    ) -> Result<PlainClip> {
        let plain = self.hkx_plain()?;
        self.ensure_same_library(&skeleton.lib)?;
        self.ensure_same_library(&clip.lib)?;
        let mut raw = ptr::null_mut();
        self.check_status(unsafe {
            (plain.clip_sample)(skeleton.raw, clip.raw, rate, i32::from(looping), &mut raw)
        })?;
        Ok(PlainClip {
            lib: self.clone(),
            raw,
        })
    }

    fn hkx_plain(&self) -> Result<&HkxPlainFns> {
        self.hkx_api()?.plain.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_hkx_plain",
        })
    }

    pub fn hkx_clip_roles(
        &self,
        behavior: &HkxDoc,
        animation_root: Option<&str>,
        directory: Option<&str>,
    ) -> Result<Vec<HkxClipRole>> {
        let plain = self.hkx_plain()?;
        self.ensure_same_library(&behavior.lib)?;
        let root_c = animation_root.map(CString::new).transpose()?;
        let dir_c = directory.map(CString::new).transpose()?;
        let mut raw = ptr::null_mut();
        self.check_status(unsafe {
            (plain.roles_read)(
                behavior.raw,
                root_c.as_ref().map_or(ptr::null(), |c| c.as_ptr()),
                dir_c.as_ref().map_or(ptr::null(), |c| c.as_ptr()),
                &mut raw,
            )
        })?;
        let guard = RolesGuard {
            raw,
            destroy: plain.roles_destroy,
        };
        let mut count = 0usize;
        self.check_status(unsafe { (plain.roles_count)(guard.raw, &mut count) })?;
        let mut out = Vec::new();
        for i in 0..within_item_limit(count)? {
            let mut info = RadicleHkxClipRoleInfo::default();
            self.check_status(unsafe { (plain.role_info)(guard.raw, i, &mut info) })?;
            out.push(HkxClipRole {
                name: self.out_string(|b, n| unsafe { (plain.role_name)(guard.raw, i, b, n) })?,
                entry: self.out_string(|b, n| unsafe { (plain.role_entry)(guard.raw, i, b, n) })?,
                looping: info.looping != 0,
                playback_speed: info.playback_speed,
            });
        }
        Ok(out)
    }
}

struct RolesGuard {
    raw: *mut RadicleHkxClipRoles,
    destroy: unsafe extern "C" fn(*mut RadicleHkxClipRoles),
}

impl Drop for RolesGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

pub struct HkxDoc {
    lib: RadicleLibrary,
    raw: *mut RadicleHkx,
}

impl Drop for HkxDoc {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Ok(fns) = self.lib.hkx_api() {
                unsafe { (fns.core.destroy)(self.raw) };
            }
        }
    }
}

type IndexBytesFn = unsafe extern "C" fn(*const RadicleHkx, usize, *mut *mut u8, *mut usize) -> i32;
type BytesFn = unsafe extern "C" fn(*const RadicleHkx, *mut *mut u8, *mut usize) -> i32;
type FloatsFn = unsafe extern "C" fn(*const RadicleHkx, *mut *mut f32, *mut usize) -> i32;
type IndexFloatsFn = unsafe extern "C" fn(*const RadicleHkx, usize, *mut *mut f32, *mut usize) -> i32;
type IndicesFn = unsafe extern "C" fn(*const RadicleHkx, *mut *mut i16, *mut usize) -> i32;
type CountFn = unsafe extern "C" fn(*const RadicleHkx, *mut usize) -> i32;

impl HkxDoc {
    fn core(&self) -> &HkxCoreFns {
        &self.lib.hkx_api().expect("HkxDoc exists only with HKX symbols").core
    }

    fn behavior(&self) -> Result<&HkxBehaviorFns> {
        self.lib
            .hkx_api()?
            .behavior
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_hkx_behavior",
            })
    }

    fn st(&self, status: i32) -> Result<()> {
        self.lib.check_status(status)
    }

    fn string(&self, call: BytesFn) -> Result<String> {
        self.lib.out_string(|b, n| unsafe { call(self.raw, b, n) })
    }

    fn optional_string(&self, call: BytesFn) -> Result<Option<String>> {
        match self.string(call) {
            Ok(s) => Ok(Some(s)),
            Err(RadicleError::Api {
                status: RadicleStatus::NotFound,
                ..
            }) => Ok(None),
            Err(err) => Err(err),
        }
    }

    fn indexed_string(&self, call: IndexBytesFn, index: usize) -> Result<String> {
        self.lib.out_string(|b, n| unsafe { call(self.raw, index, b, n) })
    }

    fn count(&self, call: CountFn) -> Result<usize> {
        let mut n = 0usize;
        self.st(unsafe { call(self.raw, &mut n) })?;
        Ok(n)
    }

    fn optional_count(&self, call: CountFn) -> Result<usize> {
        not_found_as_default(self.count(call))
    }

    fn floats(&self, call: FloatsFn) -> Result<Vec<f32>> {
        self.lib
            .out_vec(self.core().free_floats, |p, n| unsafe { call(self.raw, p, n) })
    }

    fn index_floats(&self, call: IndexFloatsFn, index: usize) -> Result<Vec<f32>> {
        self.lib
            .out_vec(self.core().free_floats, |p, n| unsafe { call(self.raw, index, p, n) })
    }

    fn indices(&self, call: IndicesFn) -> Result<Vec<i16>> {
        not_found_as_default(
            self.lib
                .out_vec(self.core().free_indices, |p, n| unsafe { call(self.raw, p, n) }),
        )
    }

    pub fn skeleton_name(&self) -> Result<Option<String>> {
        self.optional_string(self.core().skeleton_name)
    }

    pub fn bone_count(&self) -> Result<usize> {
        self.optional_count(self.core().bone_count)
    }

    pub fn bone_name(&self, i: usize) -> Result<String> {
        self.indexed_string(self.core().bone_name, i)
    }

    pub fn bone_parent(&self, i: usize) -> Result<i16> {
        let mut parent = -1i16;
        self.st(unsafe { (self.core().bone_parent)(self.raw, i, &mut parent) })?;
        Ok(parent)
    }

    pub fn bone_pose(&self, i: usize) -> Result<RadicleHkxQsTransform> {
        let mut pose = RadicleHkxQsTransform::default();
        self.st(unsafe { (self.core().bone_pose)(self.raw, i, &mut pose) })?;
        Ok(pose)
    }

    pub fn bone_lock_translation(&self, i: usize) -> Result<bool> {
        let mut locked = 0i32;
        self.st(unsafe { (self.core().lock_translation)(self.raw, i, &mut locked) })?;
        Ok(locked != 0)
    }

    pub fn skeleton_rest(&self) -> Result<Vec<f32>> {
        let plain = self.lib.hkx_plain()?;
        self.floats(plain.skeleton_rest)
    }

    pub fn reference_floats(&self) -> Result<Vec<f32>> {
        not_found_as_default(self.floats(self.core().reference_floats))
    }

    pub fn float_slots(&self) -> Result<Vec<HkxFloatSlot>> {
        let core = self.core();
        let count = self.optional_count(core.float_slot_count)?;
        let mut out = Vec::new();
        for i in 0..within_item_limit(count)? {
            let mut named = 0i32;
            let name = self.lib.out_bytes(|b, n| unsafe { (core.float_slot)(self.raw, i, &mut named, b, n) })?;
            out.push(HkxFloatSlot {
                name: (named != 0).then(|| String::from_utf8_lossy(&name).into_owned()),
            });
        }
        Ok(out)
    }

    pub fn local_frames(&self) -> Result<Vec<(i16, bool)>> {
        let core = self.core();
        let count = self.optional_count(core.local_frame_count)?;
        let mut out = Vec::new();
        for i in 0..within_item_limit(count)? {
            let (mut bone, mut has) = (0i16, 0i32);
            self.st(unsafe { (core.local_frame)(self.raw, i, &mut bone, &mut has) })?;
            out.push((bone, has != 0));
        }
        Ok(out)
    }

    pub fn partitions(&self) -> Result<Vec<HkxPartition>> {
        let core = self.core();
        let count = self.optional_count(core.partition_count)?;
        let mut out = Vec::new();
        for i in 0..within_item_limit(count)? {
            let (mut named, mut start, mut bones) = (0i32, 0i16, 0i16);
            let name = self.lib.out_bytes(|b, n| unsafe {
                (core.partition)(self.raw, i, &mut named, b, n, &mut start, &mut bones)
            })?;
            out.push(HkxPartition {
                name: (named != 0).then(|| String::from_utf8_lossy(&name).into_owned()),
                start_bone: start,
                bone_count: bones,
            });
        }
        Ok(out)
    }

    pub fn animation_header(&self) -> Result<RadicleHkxAnimationHeader> {
        let mut header = RadicleHkxAnimationHeader::default();
        self.st(unsafe { (self.core().animation_header)(self.raw, &mut header) })?;
        Ok(header)
    }

    pub fn animation_class_name(&self) -> Result<Option<String>> {
        self.optional_string(self.core().animation_class_name)
    }

    pub fn track_translations(&self, track: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().track_translations, track)
    }

    pub fn track_rotations(&self, track: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().track_rotations, track)
    }

    pub fn track_scales(&self, track: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().track_scales, track)
    }

    pub fn track_flags(&self, track: usize) -> Result<RadicleHkxTrackFlags> {
        let mut flags = RadicleHkxTrackFlags::default();
        self.st(unsafe { (self.core().track_flags)(self.raw, track, &mut flags) })?;
        Ok(flags)
    }

    pub fn float_tracks(&self) -> Result<Vec<f32>> {
        not_found_as_default(self.floats(self.core().float_tracks))
    }

    pub fn annotation_tracks(&self, track_count: usize) -> Result<Vec<HkxAnnotationTrack>> {
        let core = self.core();
        let mut out = Vec::new();
        for track in 0..within_item_limit(track_count)? {
            let name = self.indexed_string(core.annotation_track_name, track)?;
            let mut count = 0usize;
            self.st(unsafe { (core.annotation_count)(self.raw, track, &mut count) })?;
            let mut annotations = Vec::new();
            for index in 0..within_item_limit(count)? {
                let mut time = 0.0f32;
                self.st(unsafe { (core.annotation_time)(self.raw, track, index, &mut time) })?;
                let text = self
                    .lib
                    .out_string(|b, n| unsafe { (core.annotation_text)(self.raw, track, index, b, n) })?;
                annotations.push((time, text));
            }
            out.push(HkxAnnotationTrack { name, annotations });
        }
        Ok(out)
    }

    pub fn motion_header(&self) -> Result<RadicleHkxMotionHeader> {
        let mut header = RadicleHkxMotionHeader::default();
        self.st(unsafe { (self.core().motion_header)(self.raw, &mut header) })?;
        Ok(header)
    }

    pub fn motion_samples(&self) -> Result<Vec<f32>> {
        not_found_as_default(self.floats(self.core().motion_samples))
    }

    pub fn binding_header(&self) -> Result<RadicleHkxBindingHeader> {
        let mut header = RadicleHkxBindingHeader::default();
        self.st(unsafe { (self.core().binding_header)(self.raw, &mut header) })?;
        Ok(header)
    }

    pub fn binding_original_skeleton(&self) -> Result<Option<String>> {
        self.optional_string(self.core().binding_original_skeleton)
    }

    pub fn binding_track_to_bone(&self) -> Result<Vec<i16>> {
        self.indices(self.core().binding_track_to_bone)
    }

    pub fn binding_float_track_to_slot(&self) -> Result<Vec<i16>> {
        self.indices(self.core().binding_float_track_to_slot)
    }

    pub fn binding_partitions(&self) -> Result<Vec<i16>> {
        self.indices(self.core().binding_partitions)
    }

    pub fn project_characters(&self) -> Result<Vec<String>> {
        let core = self.core();
        let count = self.optional_count(core.project_character_count)?;
        (0..within_item_limit(count)?)
            .map(|i| self.indexed_string(core.project_character_name, i))
            .collect()
    }

    pub fn character_behavior_name(&self) -> Result<Option<String>> {
        self.optional_string(self.core().character_behavior_name)
    }

    pub fn character_rig_name(&self) -> Result<Option<String>> {
        self.optional_string(self.core().character_rig_name)
    }

    pub fn character_animations(&self) -> Result<Vec<String>> {
        let core = self.core();
        let count = self.optional_count(core.character_animation_count)?;
        (0..within_item_limit(count)?)
            .map(|i| self.indexed_string(core.character_animation_name, i))
            .collect()
    }

    pub fn behavior_summary(&self) -> Result<RadicleHkxBehaviorSummary> {
        let mut summary = RadicleHkxBehaviorSummary::default();
        self.st(unsafe { (self.behavior()?.summary)(self.raw, &mut summary) })?;
        Ok(summary)
    }

    pub fn behavior_graph_name(&self) -> Result<Option<String>> {
        self.optional_string(self.behavior()?.graph_name)
    }

    pub fn behavior_ik_summary(&self) -> Result<RadicleHkxIkSummary> {
        let mut summary = RadicleHkxIkSummary::default();
        self.st(unsafe { (self.behavior()?.ik_summary)(self.raw, &mut summary) })?;
        Ok(summary)
    }

    pub fn behavior_notify_count(&self) -> Result<usize> {
        self.optional_count(self.behavior()?.notify_count)
    }

    pub fn behavior_effect_count(&self) -> Result<usize> {
        self.optional_count(self.behavior()?.effect_count)
    }

    pub fn behavior_edge_count(&self) -> Result<usize> {
        self.optional_count(self.behavior()?.edge_count)
    }

    pub fn behavior_sequence_count(&self) -> Result<usize> {
        self.optional_count(self.behavior()?.sequence_count)
    }

    pub fn behavior_clip_trigger(
        &self,
        clip: usize,
        trigger: usize,
    ) -> Result<RadicleHkxBehaviorClipTriggerInfo> {
        let mut out = RadicleHkxBehaviorClipTriggerInfo::default();
        self.st(unsafe { (self.behavior()?.clip_trigger_info)(self.raw, clip, trigger, &mut out) })?;
        Ok(out)
    }
}

macro_rules! behavior_info {
    ($($name:ident => $field:ident : $ty:ty),* $(,)?) => {
        impl HkxDoc {
            $(pub fn $name(&self, index: usize) -> Result<$ty> {
                let f = self.behavior()?;
                let mut out = <$ty>::default();
                self.st(unsafe { (f.$field)(self.raw, index, &mut out) })?;
                Ok(out)
            })*
        }
    };
}

macro_rules! behavior_text {
    ($($name:ident => $field:ident),* $(,)?) => {
        impl HkxDoc {
            $(pub fn $name(&self, index: usize) -> Result<String> {
                let f = self.behavior()?;
                self.indexed_string(f.$field, index)
            })*
        }
    };
}

behavior_info! {
    behavior_event_info => event_info: RadicleHkxBehaviorEventInfo,
    behavior_variable_info => variable_info: RadicleHkxBehaviorVariableInfo,
    behavior_node_info => node_info: RadicleHkxBehaviorNodeInfo,
    behavior_state_machine_info => state_machine_info: RadicleHkxBehaviorStateMachineInfo,
    behavior_state_info => state_info: RadicleHkxBehaviorStateInfo,
    behavior_notify_info => notify_info: RadicleHkxBehaviorNotifyInfo,
    behavior_transition_info => transition_info: RadicleHkxBehaviorTransitionInfo,
    behavior_blender_info => blender_info: RadicleHkxBehaviorBlenderInfo,
    behavior_blend_child_info => blend_child_info: RadicleHkxBehaviorBlendChildInfo,
    behavior_clip_info => clip_info: RadicleHkxBehaviorClipInfo,
    behavior_effect_info => effect_info: RadicleHkxBehaviorEffectInfo,
    behavior_binding_info => binding_info: RadicleHkxBehaviorBindingInfo,
    behavior_edge_info => edge_info: RadicleHkxBehaviorEdgeInfo,
    behavior_sequence_info => sequence_info: RadicleHkxBehaviorSequenceInfo,
}

behavior_text! {
    behavior_diagnostic => diagnostic,
    behavior_event_name => event_name,
    behavior_variable_name => variable_name,
    behavior_node_name => node_name,
    behavior_node_class => node_class,
    behavior_state_name => state_name,
    behavior_notify_payload => notify_payload,
    behavior_transition_condition => transition_condition,
    behavior_transition_condition_class => transition_condition_class,
    behavior_clip_animation => clip_animation,
    behavior_clip_bundle => clip_bundle,
    behavior_binding_member_path => binding_member_path,
    behavior_sequence_name => sequence_name,
}

pub struct PlainClip {
    lib: RadicleLibrary,
    raw: *mut RadicleHkxPlainClip,
}

impl Drop for PlainClip {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Ok(plain) = self.lib.hkx_plain() {
                unsafe { (plain.clip_destroy)(self.raw) };
            }
        }
    }
}

impl PlainClip {
    fn plain(&self) -> &HkxPlainFns {
        self.lib.hkx_plain().expect("PlainClip exists only with plain symbols")
    }

    pub fn info(&self) -> Result<RadicleHkxPlainClipInfo> {
        let mut info = RadicleHkxPlainClipInfo::default();
        self.lib
            .check_status(unsafe { (self.plain().clip_read_info)(self.raw, &mut info) })?;
        Ok(info)
    }

    pub fn track_bone(&self, track: usize) -> Result<i32> {
        let mut bone = 0i32;
        self.lib
            .check_status(unsafe { (self.plain().clip_track_bone)(self.raw, track, &mut bone) })?;
        Ok(bone)
    }

    fn track_floats(
        &self,
        call: unsafe extern "C" fn(*const RadicleHkxPlainClip, usize, *mut *mut f32, *mut usize) -> i32,
        track: usize,
    ) -> Result<Vec<f32>> {
        let free = self.lib.hkx_api()?.core.free_floats;
        self.lib.out_vec(free, |p, n| unsafe { call(self.raw, track, p, n) })
    }

    pub fn translations(&self, track: usize) -> Result<Vec<f32>> {
        self.track_floats(self.plain().clip_track_translations, track)
    }

    pub fn rotations(&self, track: usize) -> Result<Vec<f32>> {
        self.track_floats(self.plain().clip_track_rotations, track)
    }

    pub fn scales(&self, track: usize) -> Result<Vec<f32>> {
        self.track_floats(self.plain().clip_track_scales, track)
    }

    pub fn events(&self, count: usize) -> Result<Vec<HkxClipEvent>> {
        let plain = self.plain();
        (0..within_item_limit(count)?)
            .map(|i| {
                let mut time = 0.0f32;
                self.lib
                    .check_status(unsafe { (plain.clip_event_time)(self.raw, i, &mut time) })?;
                let name = self
                    .lib
                    .out_string(|b, n| unsafe { (plain.clip_event_name)(self.raw, i, b, n) })?;
                Ok(HkxClipEvent { time, name })
            })
            .collect()
    }

    pub fn root_motion(&self) -> Result<Vec<f32>> {
        let free = self.lib.hkx_api()?.core.free_floats;
        not_found_as_default(
            self.lib
                .out_vec(free, |p, n| unsafe { (self.plain().clip_root_motion)(self.raw, p, n) }),
        )
    }
}
