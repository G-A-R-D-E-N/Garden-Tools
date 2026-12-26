use std::ffi::c_char;
use std::ptr;

use super::NifDoc;
use crate::error::{RadicleError, Result};
use crate::ffi_util::{invalid, take_vec};
use crate::nif_raw::{NifSkinFns, RadicleNifSkinReportInfo};
use crate::RadicleLibrary;

#[derive(Debug, Clone, Copy)]
pub struct SkinBrushParams<'a> {
    pub positions: &'a [f32],
    pub triangles: &'a [u16],
    pub bones: &'a [u8],
    pub weights: &'a [f32],
    pub mode: u32,
    pub falloff: u32,
    pub center: [f32; 3],
    pub radius: f32,
    pub strength: f32,
    pub bone: u32,
    pub target: f32,
    pub locked_bones: &'a [u8],
}

#[derive(Debug, Clone, PartialEq)]
pub struct SkinBrushResult {
    pub bones: Vec<u8>,
    pub weights: Vec<f32>,
    pub in_reach: usize,
    pub changed: usize,
    pub skipped: usize,
    pub max_weight_change: f32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct SkinTransferResult {
    pub bytes: Vec<u8>,
    pub transferred: usize,
    pub out_of_reach: usize,
    pub unmapped: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifSkinFinding {
    pub is_error: bool,
    pub where_: String,
    pub what: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifSkinReport {
    pub block: u32,
    pub bones: usize,
    pub bind_transforms: usize,
    pub used_bones: usize,
    pub errors: usize,
    pub warnings: usize,
    pub findings: Vec<NifSkinFinding>,
}

impl RadicleLibrary {
    fn nif_skin(&self) -> Result<&NifSkinFns> {
        self.nif_api()?.skin.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_skin_tools",
        })
    }

    pub fn nif_skin_brush(&self, p: &SkinBrushParams<'_>) -> Result<SkinBrushResult> {
        let skin = self.nif_skin()?;
        let vertices = p.positions.len() / 3;
        if p.positions.len() != vertices * 3 || p.bones.len() != vertices * 4 || p.weights.len() != vertices * 4 {
            return Err(invalid("positions need 3 floats, bones and weights 4 entries per vertex"));
        }
        if p.triangles.len() % 3 != 0 || p.triangles.iter().any(|&i| usize::from(i) >= vertices) {
            return Err(invalid("triangles must be whole triples of vertex indices"));
        }
        let mut out_bones: *mut u8 = ptr::null_mut();
        let mut out_weights: *mut f32 = ptr::null_mut();
        let (mut count, mut in_reach, mut changed, mut skipped) = (0usize, 0usize, 0usize, 0usize);
        let mut max_change = 0.0f32;
        let status = unsafe {
            (skin.brush)(
                p.positions.as_ptr(),
                vertices,
                p.triangles.as_ptr(),
                p.triangles.len(),
                p.bones.as_ptr(),
                p.weights.as_ptr(),
                p.mode,
                p.falloff,
                p.center[0],
                p.center[1],
                p.center[2],
                p.radius,
                p.strength,
                p.bone,
                p.target,
                p.locked_bones.as_ptr(),
                p.locked_bones.len(),
                &mut out_bones,
                &mut out_weights,
                &mut count,
                &mut in_reach,
                &mut changed,
                &mut skipped,
                &mut max_change,
            )
        };
        let free_floats = self.nif_api()?.core.free_floats;
        if let Err(err) = self.check_status(status) {
            unsafe {
                self.free_bytes_raw(out_bones);
                if !out_weights.is_null() {
                    free_floats(out_weights);
                }
            }
            return Err(err);
        }
        Ok(SkinBrushResult {
            bones: unsafe { self.take_bytes(out_bones, count) },
            weights: unsafe { take_vec(out_weights, count, free_floats) },
            in_reach,
            changed,
            skipped,
            max_weight_change: max_change,
        })
    }

    pub fn nif_skin_transfer(
        &self,
        source: &[u8],
        source_block: u32,
        target: &[u8],
        target_block: u32,
        method: u32,
        max_distance: f32,
    ) -> Result<SkinTransferResult> {
        let skin = self.nif_skin()?;
        let (mut transferred, mut out_of_reach, mut unmapped) = (0usize, 0usize, 0usize);
        let bytes = self.out_bytes(|b, n| unsafe {
            (skin.transfer)(
                source.as_ptr(),
                source.len(),
                source_block,
                target.as_ptr(),
                target.len(),
                target_block,
                method,
                max_distance,
                b,
                n,
                &mut transferred,
                &mut out_of_reach,
                &mut unmapped,
            )
        })?;
        Ok(SkinTransferResult {
            bytes,
            transferred,
            out_of_reach,
            unmapped,
        })
    }
}

impl NifDoc {
    pub fn skin_read(&self, block: u32) -> Result<(Vec<u8>, Vec<f32>)> {
        let skin = self.lib.nif_skin()?;
        let free_floats = self.core().free_floats;
        let mut bones: *mut u8 = ptr::null_mut();
        let mut weights: *mut f32 = ptr::null_mut();
        let mut count = 0usize;
        let status = unsafe { (skin.read)(self.raw, block, &mut bones, &mut weights, &mut count) };
        if let Err(err) = self.st(status) {
            unsafe {
                self.lib.free_bytes_raw(bones);
                if !weights.is_null() {
                    free_floats(weights);
                }
            }
            return Err(err);
        }
        Ok((unsafe { self.lib.take_bytes(bones, count * 4) }, unsafe {
            take_vec(weights, count * 4, free_floats)
        }))
    }

    pub fn skin_write(&self, block: u32, bones: &[u8], weights: &[f32]) -> Result<Vec<u8>> {
        let skin = self.lib.nif_skin()?;
        let vertices = bones.len() / 4;
        if bones.len() != vertices * 4 || weights.len() != bones.len() {
            return Err(invalid("bones and weights need 4 entries per vertex"));
        }
        self.lib.out_bytes(|b, n| unsafe {
            (skin.write)(self.raw, block, bones.as_ptr(), weights.as_ptr(), vertices, b, n)
        })
    }

    pub fn skin_validate(&self, block: u32) -> Result<NifSkinReport> {
        let skin = self.lib.nif_skin()?;
        let mut info = RadicleNifSkinReportInfo::default();
        let mut levels_ptr: *mut u8 = ptr::null_mut();
        let mut count = 0usize;
        let mut where_ptr: *mut *mut c_char = ptr::null_mut();
        let mut what_ptr: *mut *mut c_char = ptr::null_mut();
        let status = unsafe {
            (skin.validate)(
                self.raw,
                block,
                &mut info,
                &mut levels_ptr,
                &mut count,
                &mut where_ptr,
                &mut what_ptr,
            )
        };
        if let Err(err) = self.st(status) {
            unsafe {
                self.lib.free_bytes_raw(levels_ptr);
                let _ = self.lib.take_string_array(where_ptr, count);
                let _ = self.lib.take_string_array(what_ptr, count);
            }
            return Err(err);
        }
        let levels = unsafe { self.lib.take_bytes(levels_ptr, count) };
        let wheres = unsafe { self.lib.take_string_array(where_ptr, count) };
        let whats = unsafe { self.lib.take_string_array(what_ptr, count) };
        let findings = levels
            .into_iter()
            .zip(wheres)
            .zip(whats)
            .map(|((level, where_), what)| NifSkinFinding {
                is_error: level == 0,
                where_,
                what,
            })
            .collect();
        Ok(NifSkinReport {
            block: info.block,
            bones: info.bones,
            bind_transforms: info.bind_transforms,
            used_bones: info.used_bones,
            errors: info.errors,
            warnings: info.warnings,
            findings,
        })
    }
}
