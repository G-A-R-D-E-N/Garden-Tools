use std::ffi::{c_char, CString};
use std::path::Path;

use crate::{path_to_cstring, RadicleLibrary, Result};

type FnObjects = unsafe extern "C" fn(*const u8, usize, *const c_char, i32, usize, *mut *mut u8, *mut usize) -> i32;
type FnIndexed = unsafe extern "C" fn(*const u8, usize, usize, usize, *mut *mut u8, *mut usize) -> i32;
type FnBytes = unsafe extern "C" fn(*const u8, usize, *mut *mut u8, *mut usize) -> i32;
type FnCapped = unsafe extern "C" fn(*const u8, usize, usize, *mut *mut u8, *mut usize) -> i32;
type FnSearch = unsafe extern "C" fn(*const c_char, *const c_char, usize, *mut *mut u8, *mut usize) -> i32;
type FnAudit = unsafe extern "C" fn(*const u8, usize, *const c_char, usize, *mut *mut u8, *mut usize) -> i32;

impl RadicleLibrary {
    pub fn hkx_inspect_objects(&self, bytes: &[u8], class_prefix: &str, known_layout_only: bool, limit: usize) -> Result<String> {
        let inspect: FnObjects = self.symbol("radicle_hkx_inspect_objects")?;
        let prefix = CString::new(class_prefix)?;
        self.out_string(|out, size| unsafe {
            inspect(bytes.as_ptr(), bytes.len(), prefix.as_ptr(), i32::from(known_layout_only), limit, out, size)
        })
    }

    pub fn hkx_inspect_object(&self, bytes: &[u8], object: usize, limit: usize) -> Result<String> {
        let inspect: FnIndexed = self.symbol("radicle_hkx_inspect_object")?;
        self.out_string(|out, size| unsafe { inspect(bytes.as_ptr(), bytes.len(), object, limit, out, size) })
    }

    pub fn hkx_object_tree(&self, bytes: &[u8], depth: usize, limit: usize) -> Result<String> {
        let tree: FnIndexed = self.symbol("radicle_hkx_object_tree")?;
        self.out_string(|out, size| unsafe { tree(bytes.as_ptr(), bytes.len(), depth, limit, out, size) })
    }

    pub fn hkx_packfile_diagnostics(&self, bytes: &[u8]) -> Result<String> {
        let diagnose: FnBytes = self.symbol("radicle_hkx_packfile_diagnostics")?;
        self.out_string(|out, size| unsafe { diagnose(bytes.as_ptr(), bytes.len(), out, size) })
    }

    pub fn hkx_repack_check(&self, bytes: &[u8]) -> Result<String> {
        let check: FnBytes = self.symbol("radicle_hkx_repack_check")?;
        self.out_string(|out, size| unsafe { check(bytes.as_ptr(), bytes.len(), out, size) })
    }

    pub fn hkx_symbol_usage(&self, bytes: &[u8], limit: usize) -> Result<String> {
        let usage: FnCapped = self.symbol("radicle_hkx_symbol_usage")?;
        self.out_string(|out, size| unsafe { usage(bytes.as_ptr(), bytes.len(), limit, out, size) })
    }

    pub fn hkx_search(&self, target: &Path, query: &str, limit: usize) -> Result<String> {
        let search: FnSearch = self.symbol("radicle_hkx_search")?;
        let target = path_to_cstring(target)?;
        let query = CString::new(query)?;
        self.out_string(|out, size| unsafe { search(target.as_ptr(), query.as_ptr(), limit, out, size) })
    }

    pub fn hkx_audit_channels(&self, skeleton: &[u8], animations: &Path, limit: usize) -> Result<String> {
        let audit: FnAudit = self.symbol("radicle_hkx_audit_channels")?;
        let animations = path_to_cstring(animations)?;
        self.out_string(|out, size| unsafe {
            audit(skeleton.as_ptr(), skeleton.len(), animations.as_ptr(), limit, out, size)
        })
    }
}
