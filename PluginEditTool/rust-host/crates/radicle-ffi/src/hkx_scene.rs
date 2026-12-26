use std::ffi::{c_char, CString};
use std::path::Path;

use crate::{path_to_cstring, RadicleLibrary, Result};

type FnRead = unsafe extern "C" fn(*const u8, usize, *mut *mut u8, *mut usize) -> i32;
type FnText = unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnSkeletonEdit = unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize, *mut i32) -> i32;
type FnPair = unsafe extern "C" fn(
    *const u8,
    usize,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnRiggedPair = unsafe extern "C" fn(
    *const u8,
    usize,
    *const u8,
    usize,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnGltfSave = unsafe extern "C" fn(
    *const u8,
    usize,
    *const u8,
    usize,
    *const c_char,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl RadicleLibrary {
    fn hkx_read(&self, symbol: &'static str, bytes: &[u8]) -> Result<String> {
        let read: FnRead = self.symbol(symbol)?;
        self.out_string(|out, size| unsafe { read(bytes.as_ptr(), bytes.len(), out, size) })
    }

    fn hkx_with_text(&self, symbol: &'static str, bytes: &[u8], text: &str) -> Result<Vec<u8>> {
        let call: FnText = self.symbol(symbol)?;
        let text = CString::new(text)?;
        self.out_bytes(|out, size| unsafe { call(bytes.as_ptr(), bytes.len(), text.as_ptr(), out, size) })
    }

    fn hkx_with_report(&self, symbol: &'static str, bytes: &[u8], text: &str) -> Result<(Vec<u8>, String)> {
        let call: FnPair = self.symbol(symbol)?;
        let text = CString::new(text)?;
        self.out_pair(|out, size, report, report_size| unsafe {
            call(bytes.as_ptr(), bytes.len(), text.as_ptr(), out, size, report, report_size)
        })
    }

    fn hkx_rigged_report(
        &self,
        symbol: &'static str,
        bytes: &[u8],
        skeleton: &[u8],
        text: &str,
    ) -> Result<(Vec<u8>, String)> {
        let call: FnRiggedPair = self.symbol(symbol)?;
        let text = CString::new(text)?;
        self.out_pair(|out, size, report, report_size| unsafe {
            call(
                bytes.as_ptr(),
                bytes.len(),
                skeleton.as_ptr(),
                skeleton.len(),
                text.as_ptr(),
                out,
                size,
                report,
                report_size,
            )
        })
    }

    pub fn hkx_scene(&self, bytes: &[u8]) -> Result<String> {
        self.hkx_read("radicle_hkx_scene_json", bytes)
    }

    pub fn hkx_ragdoll(&self, bytes: &[u8]) -> Result<String> {
        self.hkx_read("radicle_hkx_ragdoll_json", bytes)
    }

    pub fn hkx_ragdoll_preview(&self, bytes: &[u8], options: &str) -> Result<String> {
        self.hkx_with_text("radicle_hkx_ragdoll_preview_json", bytes, options)
            .map(|b| String::from_utf8_lossy(&b).into_owned())
    }

    pub fn hkx_ragdoll_edit(&self, bytes: &[u8], edits: &str) -> Result<Vec<u8>> {
        self.hkx_with_text("radicle_hkx_ragdoll_edit", bytes, edits)
    }

    pub fn hkx_skeleton_preview(&self, bytes: &[u8], edits: &str) -> Result<String> {
        self.hkx_with_text("radicle_hkx_skeleton_preview_json", bytes, edits)
            .map(|b| String::from_utf8_lossy(&b).into_owned())
    }

    /// Empty when the edits change nothing.
    pub fn hkx_skeleton_edit(&self, bytes: &[u8], edits: &str) -> Result<Vec<u8>> {
        let edit: FnSkeletonEdit = self.symbol("radicle_hkx_skeleton_edit")?;
        let edits = CString::new(edits)?;
        let mut changed = 0i32;
        self.out_bytes(|out, size| unsafe { edit(bytes.as_ptr(), bytes.len(), edits.as_ptr(), out, size, &mut changed) })
    }

    pub fn hkx_clip_edit(&self, bytes: &[u8], request: &str) -> Result<(Vec<u8>, String)> {
        self.hkx_with_report("radicle_hkx_clip_edit", bytes, request)
    }

    pub fn hkx_clip_edit_rigged(&self, bytes: &[u8], skeleton: &[u8], request: &str) -> Result<(Vec<u8>, String)> {
        self.hkx_rigged_report("radicle_hkx_clip_edit_rigged", bytes, skeleton, request)
    }

    pub fn hkx_convert(&self, bytes: &[u8], options: &str) -> Result<(Vec<u8>, String)> {
        self.hkx_with_report("radicle_hkx_convert", bytes, options)
    }

    /// The bytes are empty when the report refuses the export.
    pub fn hkx_gltf_export(&self, clip: &[u8], skeleton: &[u8], options: &str) -> Result<(Vec<u8>, String)> {
        self.hkx_rigged_report("radicle_hkx_gltf_export", clip, skeleton, options)
    }

    pub fn hkx_gltf_save(&self, template: &[u8], skeleton: &[u8], gltf: &Path, options: &str) -> Result<(Vec<u8>, String)> {
        let save: FnGltfSave = self.symbol("radicle_hkx_gltf_save")?;
        let gltf = path_to_cstring(gltf)?;
        let options = CString::new(options)?;
        self.out_pair(|out, size, report, report_size| unsafe {
            save(
                template.as_ptr(),
                template.len(),
                skeleton.as_ptr(),
                skeleton.len(),
                gltf.as_ptr(),
                options.as_ptr(),
                out,
                size,
                report,
                report_size,
            )
        })
    }
}
