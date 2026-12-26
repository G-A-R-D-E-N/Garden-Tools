use std::ffi::{c_char, CString};
use std::path::Path;
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::hkx::AssetStack;
use crate::nif::NifDoc;
use crate::nif_raw::{
    FnRequestBytes, FnRequestOnly, FnRequestPair, NifFbxTurnFns, NifStudioFns, RadicleNifGltfOutput,
    RadicleNifReportOutput,
};
use crate::{path_to_cstring, RadicleLibrary};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifCheck {
    pub name: String,
    pub failure: String,
    pub fixable: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifGltfExport {
    pub glb: Vec<u8>,
    /// Companion textures as (path relative to the .glb folder, bytes).
    pub files: Vec<(String, Vec<u8>)>,
    pub warnings: Vec<String>,
}

fn split_gltf_files(glb: Vec<u8>, packed: &[u8], report: &[u8]) -> Result<NifGltfExport> {
    let bad = || RadicleError::Refused {
        code: "NifExportFailed",
        detail: "the glTF export report does not match its files".to_string(),
    };
    let report: serde_json::Value = serde_json::from_slice(report).map_err(|_| bad())?;
    let mut rest = packed;
    let mut files = Vec::new();
    for entry in report["files"].as_array().ok_or_else(bad)? {
        let path = entry["path"].as_str().ok_or_else(bad)?;
        let size = entry["size"].as_u64().and_then(|n| usize::try_from(n).ok()).ok_or_else(bad)?;
        if size > rest.len() {
            return Err(bad());
        }
        let (bytes, tail) = rest.split_at(size);
        files.push((path.to_string(), bytes.to_vec()));
        rest = tail;
    }
    let warnings = report["warnings"]
        .as_array()
        .ok_or_else(bad)?
        .iter()
        .filter_map(|w| w.as_str().map(str::to_string))
        .collect();
    Ok(NifGltfExport { glb, files, warnings })
}

impl RadicleLibrary {
    fn nif_studio(&self) -> Result<&NifStudioFns> {
        self.nif_api()?.studio.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_studio",
        })
    }

    fn nif_fbx_turn(&self) -> Result<&NifFbxTurnFns> {
        self.nif_api()?.fbx_turn.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_fbx_turn",
        })
    }

    pub(crate) fn out_pair(
        &self,
        call: impl FnOnce(*mut *mut u8, *mut usize, *mut *mut u8, *mut usize) -> i32,
    ) -> Result<(Vec<u8>, String)> {
        let (mut bytes, mut report) = (ptr::null_mut(), ptr::null_mut());
        let (mut size, mut report_size) = (0usize, 0usize);
        let status = call(&mut bytes, &mut size, &mut report, &mut report_size);
        let checked = self.check_status(status);
        let bytes = unsafe { self.take_bytes(bytes, size) };
        let report = unsafe { self.take_bytes(report, report_size) };
        checked?;
        Ok((bytes, String::from_utf8_lossy(&report).into_owned()))
    }

    pub(crate) fn out_report_struct(&self, call: impl FnOnce(*mut RadicleNifReportOutput) -> i32) -> Result<(Vec<u8>, String)> {
        self.out_pair(|bytes, size, report, report_size| {
            let mut out = RadicleNifReportOutput {
                bytes: ptr::null_mut(),
                size: 0,
                report: ptr::null_mut(),
                report_size: 0,
            };
            let status = call(&mut out);
            unsafe {
                *bytes = out.bytes;
                *size = out.size;
                *report = out.report;
                *report_size = out.report_size;
            }
            status
        })
    }

    /// Returns the NIF bytes and the JSON report of an FBX import.
    pub fn nif_fbx_import(&self, fbx: &[u8], skeleton: &[u8], options: &str) -> Result<(Vec<u8>, String)> {
        let call = self.nif_fbx_turn()?.fbx_import;
        let options = CString::new(options)?;
        let skeleton_ptr = if skeleton.is_empty() { ptr::null() } else { skeleton.as_ptr() };
        self.out_report_struct(|out| unsafe {
            call(fbx.as_ptr(), fbx.len(), skeleton_ptr, skeleton.len(), options.as_ptr(), out)
        })
    }

    pub(crate) fn request_report(&self, call: FnRequestOnly, request: &str) -> Result<String> {
        let request = CString::new(request)?;
        self.out_string(|b, n| unsafe { call(request.as_ptr(), b, n) })
    }

    pub fn nif_file_sha256(&self, path: &Path) -> Result<String> {
        let call = self.nif_studio()?.file_sha256;
        let path = path_to_cstring(path)?;
        self.out_string(|b, n| unsafe { call(path.as_ptr(), b, n) })
    }

    pub fn nif_verify_file_checks(&self, path: &Path) -> Result<Vec<NifCheck>> {
        let call = self.nif_studio()?.verify_file_checks;
        let path = path_to_cstring(path)?;
        let mut names: *mut *mut c_char = ptr::null_mut();
        let mut failures: *mut *mut c_char = ptr::null_mut();
        let mut fixable: *mut u8 = ptr::null_mut();
        let mut count = 0usize;
        let status = unsafe { call(path.as_ptr(), &mut names, &mut failures, &mut fixable, &mut count) };
        let checked = self.check_status(status);
        let names = unsafe { self.take_string_array(names, count) };
        let failures = unsafe { self.take_string_array(failures, count) };
        let fixable = unsafe { self.take_bytes(fixable, count) };
        checked?;
        Ok(names
            .into_iter()
            .zip(failures)
            .zip(fixable)
            .map(|((name, failure), fixable)| NifCheck { name, failure, fixable: fixable != 0 })
            .collect())
    }

    pub fn nif_gltf_import(&self, gltf: &[u8], skeleton: &[u8], options: &str) -> Result<Vec<u8>> {
        let call = self.nif_studio()?.gltf_import;
        let options = CString::new(options)?;
        let skeleton_ptr = if skeleton.is_empty() { ptr::null() } else { skeleton.as_ptr() };
        self.out_bytes(|b, n| unsafe {
            call(gltf.as_ptr(), gltf.len(), skeleton_ptr, skeleton.len(), options.as_ptr(), b, n)
        })
    }

    pub fn nif_slider_conform(&self, body: &[u8], outfit: &[u8], request: &str) -> Result<(Vec<u8>, String)> {
        let call = self.nif_studio()?.slider_conform;
        let request = CString::new(request)?;
        self.out_report_struct(|out| unsafe {
            call(body.as_ptr(), body.len(), outfit.as_ptr(), outfit.len(), request.as_ptr(), out)
        })
    }

    pub fn nif_slider_presets_list(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_studio()?.slider_presets_list, request)
    }

    pub fn nif_slider_preset_save(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_studio()?.slider_preset_save, request)
    }

    pub fn nif_slider_categories(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_studio()?.slider_categories, request)
    }

    pub fn nif_slider_batch_build(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_studio()?.slider_batch_build, request)
    }
}

impl NifDoc {
    /// Returns the binary FBX and the JSON report of the export.
    pub fn turn(&self, options: &str) -> Result<(Vec<u8>, String)> {
        let call = self.lib.nif_fbx_turn()?.turn;
        let options = CString::new(options)?;
        self.lib.out_report_struct(|out| unsafe { call(self.raw, options.as_ptr(), out) })
    }

    pub fn export_fbx(&self) -> Result<(Vec<u8>, String)> {
        let call = self.lib.nif_fbx_turn()?.fbx_export;
        self.lib.out_report_struct(|out| unsafe { call(self.raw, out) })
    }

    pub fn export_gltf(&self, assets: Option<&AssetStack>, options: &str) -> Result<NifGltfExport> {
        let call = self.lib.nif_studio()?.gltf_export;
        let options = CString::new(options)?;
        let assets = assets.map_or(ptr::null(), AssetStack::as_ptr);
        let mut out = RadicleNifGltfOutput {
            glb: ptr::null_mut(),
            glb_size: 0,
            files: ptr::null_mut(),
            files_size: 0,
            report: ptr::null_mut(),
            report_size: 0,
        };
        let status = unsafe { call(self.raw, assets, options.as_ptr(), &mut out) };
        let checked = self.lib.check_status(status);
        let glb = unsafe { self.lib.take_bytes(out.glb, out.glb_size) };
        let files = unsafe { self.lib.take_bytes(out.files, out.files_size) };
        let report = unsafe { self.lib.take_bytes(out.report, out.report_size) };
        checked?;
        split_gltf_files(glb, &files, &report)
    }

    fn request_bytes(&self, call: FnRequestBytes, request: &str) -> Result<Vec<u8>> {
        let request = CString::new(request)?;
        self.lib.out_bytes(|b, n| unsafe { call(self.raw, request.as_ptr(), b, n) })
    }

    pub(crate) fn request_text(&self, call: FnRequestBytes, request: &str) -> Result<String> {
        self.request_bytes(call, request)
            .map(|b| String::from_utf8_lossy(&b).into_owned())
    }

    fn request_pair(&self, call: FnRequestPair, request: &str) -> Result<(Vec<u8>, String)> {
        let request = CString::new(request)?;
        self.lib
            .out_pair(|b, n, r, rn| unsafe { call(self.raw, request.as_ptr(), b, n, r, rn) })
    }

    pub fn fix(&self, check: &str) -> Result<Vec<u8>> {
        self.request_bytes(self.lib.nif_studio()?.fix, check)
    }

    pub fn shape_op(&self, request: &str) -> Result<(Vec<u8>, String)> {
        self.request_pair(self.lib.nif_studio()?.shape_op, request)
    }

    pub fn block_op(&self, request: &str) -> Result<(Vec<u8>, String)> {
        self.request_pair(self.lib.nif_studio()?.block_op, request)
    }

    pub fn vertex_color(&self, request: &str) -> Result<Vec<u8>> {
        self.request_bytes(self.lib.nif_studio()?.vertex_color, request)
    }

    pub fn apply_connect_points(&self, edits: &str) -> Result<Vec<u8>> {
        self.request_bytes(self.lib.nif_studio()?.connect_points_apply, edits)
    }

    pub fn collision_bytes(&self, index: usize) -> Result<Vec<u8>> {
        let call = self.lib.nif_studio()?.collision_bytes;
        self.lib.out_bytes(|b, n| unsafe { call(self.raw, index, b, n) })
    }

    pub fn collision_set(&self, node: &str, packfile: &[u8], body_id: u32) -> Result<Vec<u8>> {
        let call = self.lib.nif_studio()?.collision_set;
        let node = CString::new(node)?;
        self.lib.out_bytes(|b, n| unsafe {
            call(self.raw, node.as_ptr(), packfile.as_ptr(), packfile.len(), body_id, b, n)
        })
    }

    pub fn collision_generate(&self, node: &str, kind: &str, mass_kg: f32) -> Result<Vec<u8>> {
        let call = self.lib.nif_studio()?.collision_generate;
        let node = CString::new(node)?;
        let kind = CString::new(kind)?;
        self.lib.out_bytes(|b, n| unsafe { call(self.raw, node.as_ptr(), kind.as_ptr(), mass_kg, b, n) })
    }

    pub fn collision_remove(&self, node: &str) -> Result<Vec<u8>> {
        self.request_bytes(self.lib.nif_studio()?.collision_remove, node)
    }

    pub fn pose_list(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_studio()?.pose_list, request)
    }

    // Constraint: no assets handle is passed, so the request must carry material_file.
    pub fn material_link(&self, request: &str) -> Result<String> {
        let call = self.lib.nif_studio()?.material_link;
        let request = CString::new(request)?;
        self.lib
            .out_string(|b, n| unsafe { call(self.raw, ptr::null(), request.as_ptr(), b, n) })
    }

    pub fn slider_list(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_studio()?.slider_list, request)
    }

    pub fn slider_apply(&self, request: &str) -> Result<(Vec<u8>, String)> {
        self.request_pair(self.lib.nif_studio()?.slider_apply, request)
    }

    pub fn slider_preset_weights(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_studio()?.slider_preset_weights, request)
    }
}

#[cfg(test)]
mod gltf_tests {
    use super::split_gltf_files;

    #[test]
    fn packed_files_split_by_the_reported_sizes_and_reject_overruns() {
        let report = br#"{"files":[{"path":"a.png","size":2},{"path":"b.png","size":1}],"warnings":["w"]}"#;
        let made = split_gltf_files(vec![9], &[1, 2, 3], report).unwrap();
        assert_eq!(made.files, vec![("a.png".to_string(), vec![1, 2]), ("b.png".to_string(), vec![3])]);
        assert_eq!(made.warnings, vec!["w".to_string()]);
        assert!(split_gltf_files(Vec::new(), &[1], report).is_err());
    }
}
