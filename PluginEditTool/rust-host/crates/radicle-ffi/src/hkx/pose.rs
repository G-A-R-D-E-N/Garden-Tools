use std::ffi::c_char;
use std::ptr;

use super::HkxDoc;
use crate::assets_raw::RadicleHkx;
use crate::error::{RadicleError, Result};
use crate::sym_table::sym_table;
use crate::RadicleLibrary;

type Hkx = *const RadicleHkx;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct RawClipPoseInfo {
    duration: f32,
    frame_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HkxMotionQuery {
    pub kind: i32,
    pub previewable: i32,
    pub duration: f32,
    pub up: [f32; 3],
    pub forward: [f32; 3],
    pub sample_count: usize,
    pub origin: [f32; 4],
    pub at: [f32; 4],
    pub net_translation: [f32; 3],
    pub net_turn_radians: f32,
    pub mean_planar_speed: f32,
    pub mean_turn_rate: f32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxClipPose {
    pub duration: f32,
    pub frame_count: usize,
    pub values: Vec<f32>,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HkxBoneMotion {
    pub bone: i32,
    pub track: usize,
    pub frame_count: usize,
    pub duration: f32,
    pub frame_duration: f32,
    pub total: [f32; 3],
    pub distance: f32,
    pub yaw_degrees: f32,
    pub velocity: [f32; 3],
    pub loops: i32,
    pub loop_gap: f32,
}

sym_table!(HkxPoseFns {
    bone_motion_read: unsafe extern "C" fn(Hkx, Hkx, i32, usize, *mut HkxBoneMotion, *mut *mut f32, *mut usize) -> i32 = "radicle_hkx_bone_motion_read",
    clip_pose_at: unsafe extern "C" fn(Hkx, Hkx, f32, i32, *mut *mut f32, *mut usize, *mut RawClipPoseInfo) -> i32 = "radicle_hkx_clip_pose_at",
    motion_query: unsafe extern "C" fn(Hkx, f32, i32, *mut HkxMotionQuery) -> i32 = "radicle_hkx_motion_query",
    motion_path_points: unsafe extern "C" fn(Hkx, usize, *mut *mut f32, *mut usize) -> i32 = "radicle_hkx_motion_path_points",
    motion_second_marks: unsafe extern "C" fn(Hkx, *mut *mut f32, *mut usize) -> i32 = "radicle_hkx_motion_second_marks",
    skeleton_preview_json: unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize) -> i32 = "radicle_hkx_skeleton_preview_json",
});

impl RadicleLibrary {
    fn hkx_pose(&self) -> Result<&HkxPoseFns> {
        self.hkx_api()?.pose.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_hkx_pose",
        })
    }

    /// Every bone as 10 floats (translation, rotation, scale) in the file's axes.
    pub fn hkx_clip_pose_at(&self, skeleton: &HkxDoc, clip: &HkxDoc, time: f32, model_space: bool) -> Result<HkxClipPose> {
        let fns = self.hkx_pose()?;
        self.ensure_same_library(&skeleton.lib)?;
        self.ensure_same_library(&clip.lib)?;
        let mut info = RawClipPoseInfo::default();
        let values = self.out_vec(self.hkx_api()?.core.free_floats, |p, n| unsafe {
            (fns.clip_pose_at)(skeleton.raw, clip.raw, time, i32::from(model_space), p, n, &mut info)
        })?;
        Ok(HkxClipPose { duration: info.duration, frame_count: info.frame_count, values })
    }

    /// One bone's translation track; samples are 7 floats per frame (time, translation, delta).
    pub fn hkx_bone_motion(&self, skeleton: &HkxDoc, clip: &HkxDoc, bone: i32, sample_limit: usize) -> Result<(HkxBoneMotion, Vec<f32>)> {
        let fns = self.hkx_pose()?;
        self.ensure_same_library(&skeleton.lib)?;
        self.ensure_same_library(&clip.lib)?;
        let mut info = HkxBoneMotion::default();
        let samples = self.out_vec(self.hkx_api()?.core.free_floats, |p, n| unsafe {
            (fns.bone_motion_read)(skeleton.raw, clip.raw, bone, sample_limit, &mut info, p, n)
        })?;
        Ok((info, samples))
    }

    /// The stored skeleton as Radicle's JSON document.
    pub fn hkx_skeleton_document(&self, bytes: &[u8]) -> Result<String> {
        let fns = self.hkx_pose()?;
        self.out_string(|b, n| unsafe { (fns.skeleton_preview_json)(bytes.as_ptr(), bytes.len(), ptr::null(), b, n) })
    }
}

impl HkxDoc {
    pub fn motion_query(&self, time: f32, looping: bool) -> Result<HkxMotionQuery> {
        let fns = self.lib.hkx_pose()?;
        let mut info = HkxMotionQuery::default();
        self.st(unsafe { (fns.motion_query)(self.raw, time, i32::from(looping), &mut info) })?;
        Ok(info)
    }

    /// Entries of 4 floats (x, y, z, yaw radians).
    pub fn motion_path_points(&self, max_points: usize) -> Result<Vec<f32>> {
        self.index_floats(self.lib.hkx_pose()?.motion_path_points, max_points)
    }

    /// Entries of 4 floats, one per whole second.
    pub fn motion_second_marks(&self) -> Result<Vec<f32>> {
        self.floats(self.lib.hkx_pose()?.motion_second_marks)
    }
}
