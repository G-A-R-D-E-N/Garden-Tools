use std::ffi::{c_char, CString};

use crate::{RadicleLibrary, Result};

type FnRequest = unsafe extern "C" fn(*const c_char, *mut *mut u8, *mut usize) -> i32;

impl RadicleLibrary {
    fn hkx_request(&self, export: &'static str, request: &str) -> Result<String> {
        let call: FnRequest = self.symbol(export)?;
        let request = CString::new(request)?;
        self.out_string(|out, size| unsafe { call(request.as_ptr(), out, size) })
    }

    pub fn hkx_subgraph_manifest(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_subgraph_manifest", request)
    }

    pub fn hkx_subgraph_sweep(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_subgraph_sweep", request)
    }

    pub fn hkx_subgraph_diff(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_subgraph_diff", request)
    }

    pub fn hkx_crash_subgraph(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_crash_subgraph", request)
    }

    pub fn hkx_modlist_scan(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_modlist_scan", request)
    }

    pub fn hkx_animation_index(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_animation_index", request)
    }

    pub fn hkx_animation_extract(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_animation_extract", request)
    }

    pub fn hkx_character_check(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_character_check", request)
    }

    pub fn hkx_character_save_plan(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_character_save_plan", request)
    }

    pub fn hkx_character_save(&self, request: &str) -> Result<String> {
        self.hkx_request("radicle_hkx_character_save", request)
    }
}
