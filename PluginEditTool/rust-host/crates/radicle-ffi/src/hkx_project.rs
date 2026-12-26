use std::ffi::{c_char, CString};
use std::path::Path;

use crate::{path_to_cstring, RadicleLibrary, Result};

type FnValidate = unsafe extern "C" fn(*const u8, usize, *mut *mut u8, *mut usize) -> i32;
type FnSubgraph = unsafe extern "C" fn(*const c_char, u32, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnCheck = unsafe extern "C" fn(
    *const c_char,
    *const c_char,
    *const c_char,
    *const c_char,
    usize,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnIndex = unsafe extern "C" fn(*const c_char, *const c_char, usize, *mut *mut u8, *mut usize) -> i32;

fn optional_path(path: Option<&Path>) -> Result<CString> {
    Ok(path.map(path_to_cstring).transpose()?.unwrap_or_default())
}

impl RadicleLibrary {
    /// `radicle_hkx_behavior_validate`: the report shape is documented in `c_api_hkx_edit.h`.
    pub fn hkx_behavior_validate(&self, bytes: &[u8]) -> Result<String> {
        let validate: FnValidate = self.symbol("radicle_hkx_behavior_validate")?;
        self.out_string(|out, size| unsafe { validate(bytes.as_ptr(), bytes.len(), out, size) })
    }

    /// `radicle_hkx_race_subgraph`: the reply shape is documented in `c_api_hkx.h`.
    pub fn hkx_race_subgraph(&self, plugin: &Path, form_id: u32, data_dir: Option<&Path>) -> Result<String> {
        let read: FnSubgraph = self.symbol("radicle_hkx_race_subgraph")?;
        let plugin = path_to_cstring(plugin)?;
        let data = optional_path(data_dir)?;
        self.out_string(|out, size| unsafe { read(plugin.as_ptr(), form_id, data.as_ptr(), out, size) })
    }

    /// `radicle_hkx_project_check`: the reply shape is documented in `c_api_hkx.h`.
    pub fn hkx_project_check(
        &self,
        project: &str,
        data_dir: Option<&Path>,
        mo2_instance: Option<&Path>,
        profile: &str,
        file_limit: usize,
        format: &str,
    ) -> Result<String> {
        let check: FnCheck = self.symbol("radicle_hkx_project_check")?;
        let project = CString::new(project)?;
        let data = optional_path(data_dir)?;
        let mo2 = optional_path(mo2_instance)?;
        let profile = CString::new(profile)?;
        let format = CString::new(format)?;
        self.out_string(|out, size| unsafe {
            check(
                project.as_ptr(),
                data.as_ptr(),
                mo2.as_ptr(),
                profile.as_ptr(),
                file_limit,
                format.as_ptr(),
                out,
                size,
            )
        })
    }

    /// `radicle_hkx_project_index`: the reply shape is documented in `c_api_hkx.h`.
    pub fn hkx_project_index(&self, root: &Path, query: &str, limit: usize) -> Result<String> {
        let index: FnIndex = self.symbol("radicle_hkx_project_index")?;
        let root = path_to_cstring(root)?;
        let query = CString::new(query)?;
        self.out_string(|out, size| unsafe { index(root.as_ptr(), query.as_ptr(), limit, out, size) })
    }
}
