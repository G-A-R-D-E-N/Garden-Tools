//! Typed record reads and edits of the FO4IDE editors over the Radicle C ABI.

use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::{raw, EnvHandle, PluginHandle};

type FnEnvTypedReadJson = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *const raw::RadicleEnv,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl EnvHandle {
    /// `base` is the saved load order, whose plugin folders hold the string tables.
    pub fn typed_read_json(&self, base: &EnvHandle, request: &str) -> Result<String> {
        let read: FnEnvTypedReadJson = self.lib.symbol("radicle_env_typed_read_json")?;
        let request = CString::new(request)?;
        self.lib
            .out_string(|bytes, size| unsafe { read(self.raw, base.raw, request.as_ptr(), bytes, size) })
    }
}

type FnPluginTypedEditJson = unsafe extern "C" fn(
    *mut raw::RadiclePlugin,
    *const raw::RadicleEnv,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl PluginHandle {
    /// `env` is the load order that holds this plugin; a refusal is part of the reply text.
    pub fn typed_edit_json(&mut self, env: &EnvHandle, request: &str) -> Result<String> {
        let edit: FnPluginTypedEditJson = self.lib.symbol("radicle_plugin_typed_edit_json")?;
        let request = CString::new(request)?;
        self.lib
            .out_string(|bytes, size| unsafe { edit(self.raw, env.raw, request.as_ptr(), bytes, size) })
    }
}
