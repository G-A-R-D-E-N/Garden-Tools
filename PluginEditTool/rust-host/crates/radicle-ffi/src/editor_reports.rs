use std::ffi::{c_char, CString};
use std::path::Path;

use crate::error::Result;
use crate::raw;
use crate::{path_to_cstring, EnvHandle, PluginHandle, RadicleLibrary};

type EditorReportFn = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *mut raw::RadiclePlugin,
    *const c_char,
    *const c_char,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl RadicleLibrary {
    /// Reply is `{"result":..}` or `{"error":{"code","message"}}`; `method` is the host method name.
    pub fn editor_report(
        &self,
        env: Option<&EnvHandle>,
        patch: Option<&mut PluginHandle>,
        data_dir: Option<&Path>,
        method: &str,
        args_json: &str,
    ) -> Result<String> {
        let func: EditorReportFn = self.symbol("radicle_editor_report")?;
        let data_dir = data_dir.map(path_to_cstring).transpose()?;
        let method = CString::new(method)?;
        let args_json = CString::new(args_json)?;
        let env = env.map_or(std::ptr::null(), |env| env.raw.cast_const());
        let patch = patch.map_or(std::ptr::null_mut(), |patch| patch.raw);
        self.out_string(|bytes, size| unsafe {
            func(
                env,
                patch,
                data_dir.as_ref().map_or(std::ptr::null(), |dir| dir.as_ptr()),
                method.as_ptr(),
                args_json.as_ptr(),
                bytes,
                size,
            )
        })
    }
}
