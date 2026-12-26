use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::key_of;
use crate::{raw, EnvHandle, PluginHandle};

type Plugin = *mut raw::RadiclePlugin;
type Env = *const raw::RadicleEnv;
type MergeFn = unsafe extern "C" fn(Plugin, Env, *const *const c_char, usize, i32, *mut *mut u8, *mut usize) -> i32;
type DeltaFn = unsafe extern "C" fn(Plugin, Plugin, *mut Plugin, *mut usize, *mut usize, *mut usize) -> i32;
type FlagBitFn = unsafe extern "C" fn(Plugin, Env, RadicleFormKey, u32, i32, *mut i32, *mut i32) -> i32;

impl PluginHandle {
    pub fn merge_plugins(&mut self, env: &EnvHandle, sources: &[String], apply: bool) -> Result<String> {
        let func: MergeFn = self.lib.symbol("radicle_plugin_merge_plugins")?;
        let names = sources
            .iter()
            .map(|name| CString::new(name.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<*const c_char> = names.iter().map(|name| name.as_ptr()).collect();
        let target = self.raw;
        self.lib.out_string(|out, size| unsafe {
            func(target, env.raw, pointers.as_ptr(), pointers.len(), i32::from(apply), out, size)
        })
    }

    pub fn delta_to(&self, newer: &PluginHandle) -> Result<(PluginHandle, [usize; 3])> {
        let func: DeltaFn = self.lib.symbol("radicle_plugin_create_delta_patch")?;
        let mut patch: Plugin = ptr::null_mut();
        let (mut identical, mut deleted, mut skipped) = (0usize, 0usize, 0usize);
        let status =
            unsafe { func(self.raw, newer.raw, &mut patch, &mut identical, &mut deleted, &mut skipped) };
        self.lib.check_status(status)?;
        let patch = PluginHandle { lib: self.lib.clone(), raw: patch };
        Ok((patch, [identical, deleted, skipped]))
    }

    pub fn set_record_flag_bit(&mut self, record: FormKeyRef<'_>, bit: u32) -> Result<bool> {
        let func: FlagBitFn = self.lib.symbol("radicle_plugin_set_record_flag_bit")?;
        let record = key_of(record)?;
        let (mut outcome, mut editable) = (0i32, 0i32);
        let status =
            unsafe { func(self.raw, ptr::null(), record.key, bit, 1, &mut outcome, &mut editable) };
        self.lib.check_status(status)?;
        Ok(outcome == 0 || outcome == 1)
    }
}
