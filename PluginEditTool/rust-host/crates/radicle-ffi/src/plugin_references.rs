use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::raw;
use crate::{EnvHandle, PluginHandle};

type Out = *mut *mut u8;
type Env = *const raw::RadicleEnv;
type Plugin = *mut raw::RadiclePlugin;
type RepointFn = unsafe extern "C" fn(
    Plugin,
    Env,
    *const c_char,
    *const c_char,
    *const c_char,
    usize,
    Out,
    *mut usize,
) -> i32;
type RepointListFn =
    unsafe extern "C" fn(Plugin, Env, *const c_char, *const c_char, usize, Out, *mut usize) -> i32;
type WrapperFn = unsafe extern "C" fn(
    Plugin,
    *const raw::RadiclePlugin,
    *const c_char,
    *const c_char,
    Out,
    *mut usize,
) -> i32;

impl EnvHandle {
    /// A `None` patch previews without writing.
    pub fn repoint_referencing_records(
        &self,
        patch: Option<&mut PluginHandle>,
        patch_name: &str,
        from: &str,
        to: &str,
        cap: usize,
    ) -> Result<String> {
        let func: RepointFn = self.lib.symbol("radicle_plugin_repoint_referencing_records")?;
        let patch = patch.map_or(ptr::null_mut(), |plugin| plugin.raw);
        let (name, from, to) = (CString::new(patch_name)?, CString::new(from)?, CString::new(to)?);
        self.lib.out_string(|bytes, size| unsafe {
            func(patch, self.raw, name.as_ptr(), from.as_ptr(), to.as_ptr(), cap, bytes, size)
        })
    }

    pub fn repoint_referencing_list(
        &self,
        patch: Option<&mut PluginHandle>,
        patch_name: &str,
        list: &str,
        cap: usize,
    ) -> Result<String> {
        let func: RepointListFn = self.lib.symbol("radicle_plugin_repoint_referencing_list")?;
        let patch = patch.map_or(ptr::null_mut(), |plugin| plugin.raw);
        let (name, list) = (CString::new(patch_name)?, CString::new(list)?);
        self.lib.out_string(|bytes, size| unsafe {
            func(patch, self.raw, name.as_ptr(), list.as_ptr(), cap, bytes, size)
        })
    }
}

impl PluginHandle {
    pub fn copy_record_as_wrapper(
        &mut self,
        source: &PluginHandle,
        form_key: &str,
        editor_id: &str,
    ) -> Result<String> {
        let func: WrapperFn = self.lib.symbol("radicle_plugin_copy_record_as_wrapper")?;
        let (key, id) = (CString::new(form_key)?, CString::new(editor_id)?);
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, source.raw, key.as_ptr(), id.as_ptr(), bytes, size)
        })
    }
}
