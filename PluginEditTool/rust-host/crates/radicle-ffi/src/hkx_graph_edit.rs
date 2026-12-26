use std::ffi::{c_char, CString};
use std::ptr;

use crate::{RadicleLibrary, Result};

type FnRead = unsafe extern "C" fn(*const u8, usize, *mut *mut u8, *mut usize) -> i32;
type FnMappers = unsafe extern "C" fn(*const u8, usize, i32, *mut *mut u8, *mut usize) -> i32;
type FnMapperEdit = unsafe extern "C" fn(*const u8, usize, usize, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnBehaviorEdit =
    unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize, *mut *mut u8, *mut usize) -> i32;

impl RadicleLibrary {
    /// `radicle_hkx_behavior_authoring_json`: the reply shape is documented in `c_api_hkx_edit.h`.
    pub fn hkx_behavior_authoring(&self, bytes: &[u8]) -> Result<String> {
        let read: FnRead = self.symbol("radicle_hkx_behavior_authoring_json")?;
        self.out_string(|out, size| unsafe { read(bytes.as_ptr(), bytes.len(), out, size) })
    }

    /// `radicle_hkx_behavior_edit`: the edited packfile and the JSON report.
    pub fn hkx_behavior_edit(&self, bytes: &[u8], edits_json: &str) -> Result<(Vec<u8>, String)> {
        let edit: FnBehaviorEdit = self.symbol("radicle_hkx_behavior_edit")?;
        let edits = CString::new(edits_json)?;
        let mut report = ptr::null_mut();
        let mut report_size = 0usize;
        let edited = self.out_bytes(|out, size| unsafe {
            edit(bytes.as_ptr(), bytes.len(), edits.as_ptr(), out, size, &mut report, &mut report_size)
        });
        // Invariant: the report is released on both paths.
        let report = unsafe { self.take_bytes(report, report_size) };
        Ok((edited?, String::from_utf8_lossy(&report).into_owned()))
    }

    /// `radicle_hkx_mappers_json`: the reply shape is documented in `c_api_hkx_edit.h`.
    pub fn hkx_mappers(&self, bytes: &[u8], recompute: bool) -> Result<String> {
        let read: FnMappers = self.symbol("radicle_hkx_mappers_json")?;
        self.out_string(|out, size| unsafe { read(bytes.as_ptr(), bytes.len(), i32::from(recompute), out, size) })
    }

    /// `radicle_hkx_mapper_edit`: the edited packfile.
    pub fn hkx_mapper_edit(&self, bytes: &[u8], mapper: usize, edits_json: &str) -> Result<Vec<u8>> {
        let edit: FnMapperEdit = self.symbol("radicle_hkx_mapper_edit")?;
        let edits = CString::new(edits_json)?;
        self.out_bytes(|out, size| unsafe { edit(bytes.as_ptr(), bytes.len(), mapper, edits.as_ptr(), out, size) })
    }
}
