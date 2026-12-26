use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

use crate::error::Result;
use crate::raw;
use crate::{PluginHandle, RadicleLibrary};

type Out = *mut *mut u8;
type ExportYamlFn = unsafe extern "C" fn(*mut raw::RadiclePlugin, *const c_char, i32, *mut *mut c_char) -> i32;
type ValidateSourceFn = unsafe extern "C" fn(*const c_char, *const *const c_char, usize, usize, Out, *mut usize) -> i32;
type ModProjectFn = unsafe extern "C" fn(*const c_char, Out, *mut usize) -> i32;
type FreeTextFn = unsafe extern "C" fn(*mut c_char);

impl PluginHandle {
    /// Returns the folder Radicle wrote; the plugin is not changed.
    pub fn export_yaml(&self, parent_dir: &Path, schema_labels: bool) -> Result<String> {
        let func: ExportYamlFn = self.lib.symbol("radicle_plugin_export_yaml")?;
        let free: FreeTextFn = self.lib.symbol("radicle_free_text")?;
        let parent = crate::path_to_cstring(parent_dir)?;
        let mut out: *mut c_char = ptr::null_mut();
        let status = unsafe { func(self.raw, parent.as_ptr(), i32::from(schema_labels), &mut out) };
        self.lib.check_status(status)?;
        if out.is_null() {
            return Ok(String::new());
        }
        let written = unsafe { CStr::from_ptr(out) }.to_string_lossy().into_owned();
        unsafe { free(out) };
        Ok(written)
    }
}

impl RadicleLibrary {
    /// Masters are read from the first of `master_dirs` that holds them; `limit` 0 is unlimited.
    pub fn validate_plugin_source(&self, source_dir: &Path, master_dirs: &[&Path], limit: usize) -> Result<String> {
        let func: ValidateSourceFn = self.symbol("radicle_validate_plugin_source")?;
        let source = crate::path_to_cstring(source_dir)?;
        let dirs = master_dirs
            .iter()
            .map(|dir| crate::path_to_cstring(dir))
            .collect::<Result<Vec<CString>>>()?;
        let pointers: Vec<*const c_char> = dirs.iter().map(|dir| dir.as_ptr()).collect();
        self.out_string(|bytes, size| unsafe {
            func(source.as_ptr(), pointers.as_ptr(), pointers.len(), limit, bytes, size)
        })
    }

    pub fn mod_project_run(&self, request_json: &str) -> Result<String> {
        let func: ModProjectFn = self.symbol("radicle_mod_project_run")?;
        let request = CString::new(request_json)?;
        self.out_string(|bytes, size| unsafe { func(request.as_ptr(), bytes, size) })
    }
}
