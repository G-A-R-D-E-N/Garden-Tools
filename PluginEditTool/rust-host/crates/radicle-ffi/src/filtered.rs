use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::{raw, EnvHandle};

type SearchFn = unsafe extern "C" fn(*const raw::RadicleEnv, *const c_char, *const c_char, *mut *mut u8, *mut usize) -> i32;
type CheckFn = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *const c_char,
    *const c_char,
    *const c_char,
    usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl EnvHandle {
    /// `args_json` is the positional classic SearchRecords argument array.
    pub fn search_records_filtered(&self, args_json: &str, strings_dir: Option<&str>) -> Result<String> {
        let f: SearchFn = self.lib.symbol("radicle_env_search_records_filtered")?;
        let args = CString::new(args_json)?;
        let dir = strings_dir.map(CString::new).transpose()?;
        let dir = dir.as_ref().map_or(ptr::null(), |d| d.as_ptr());
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { f(self.raw, args.as_ptr(), dir, &mut out, &mut size) };
        self.lib.check_status(status)?;
        Ok(String::from_utf8_lossy(&unsafe { self.lib.take_bytes(out, size) }).into_owned())
    }

    pub fn check_errors_scoped(&self, plugin: &str, form_key: &str, signature: &str, limit: usize) -> Result<String> {
        let f: CheckFn = self.lib.symbol("radicle_env_check_errors_scoped")?;
        let (plugin, form_key, signature) = (CString::new(plugin)?, CString::new(form_key)?, CString::new(signature)?);
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            f(self.raw, plugin.as_ptr(), form_key.as_ptr(), signature.as_ptr(), limit, &mut out, &mut size)
        };
        self.lib.check_status(status)?;
        Ok(String::from_utf8_lossy(&unsafe { self.lib.take_bytes(out, size) }).into_owned())
    }
}
