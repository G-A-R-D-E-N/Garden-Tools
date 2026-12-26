//! Owned plugin and environment handles over the Radicle C ABI.

use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;
use std::sync::atomic::{AtomicU64, Ordering};

use crate::{path_to_cstring, raw, EnvPluginInfo, RadicleError, RadicleLibrary, RadiclePluginKind, Result};

pub struct PluginHandle {
    pub(crate) lib: RadicleLibrary,
    pub(crate) raw: *mut raw::RadiclePlugin,
}

unsafe impl Send for PluginHandle {}

impl PluginHandle {
    pub fn masters(&self) -> Result<Vec<String>> {
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { (self.lib.inner.core.plugin_masters)(self.raw, &mut ptr, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(ptr, count) })
    }

    pub fn add_master(&mut self, filename: &str, kind: RadiclePluginKind) -> Result<()> {
        let c_name = CString::new(filename)?;
        let status = unsafe { (self.lib.inner.core.plugin_add_master)(self.raw, c_name.as_ptr(), kind) };
        self.lib.check_status(status)
    }

    pub fn set_author(&mut self, author: &str) -> Result<()> {
        let c_author = CString::new(author)?;
        let status = unsafe { (self.lib.inner.core.plugin_set_author)(self.raw, c_author.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn set_description(&mut self, description: &str) -> Result<()> {
        let c_desc = CString::new(description)?;
        let status =
            unsafe { (self.lib.inner.core.plugin_set_description)(self.raw, c_desc.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn set_master_flag(&mut self, master: bool) -> Result<()> {
        let status =
            unsafe { (self.lib.inner.core.plugin_set_master_flag)(self.raw, i32::from(master)) };
        self.lib.check_status(status)
    }

    pub fn set_localized_flag(&mut self, localized: bool) -> Result<()> {
        let status = unsafe {
            (self.lib.inner.core.plugin_set_localized_flag)(self.raw, i32::from(localized))
        };
        self.lib.check_status(status)
    }

    pub fn collect_form_keys(&self) -> Result<Vec<String>> {
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { (self.lib.inner.core.plugin_collect_form_keys)(self.raw, &mut ptr, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(ptr, count) })
    }

    pub fn collect_form_links(&self) -> Result<Vec<String>> {
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe {
            (self.lib.inner.core.plugin_collect_form_links)(self.raw, &mut ptr, &mut count)
        };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(ptr, count) })
    }

    pub fn write_file(&self, path: &Path) -> Result<()> {
        let c_path = path_to_cstring(path)?;
        let status = unsafe { (self.lib.inner.core.plugin_write_file)(self.raw, c_path.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn write_bytes(&self) -> Result<Vec<u8>> {
        let mut out_ptr: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        let status =
            unsafe { (self.lib.inner.core.plugin_write_bytes)(self.raw, &mut out_ptr, &mut out_size) };
        self.lib.check_status(status)?;
        if out_ptr.is_null() || out_size == 0 {
            if !out_ptr.is_null() {
                unsafe { (self.lib.inner.core.free_bytes)(out_ptr) };
            }
            return Ok(Vec::new());
        }
        let bytes = unsafe { std::slice::from_raw_parts(out_ptr, out_size) }.to_vec();
        unsafe { (self.lib.inner.core.free_bytes)(out_ptr) };
        Ok(bytes)
    }
}

impl Drop for PluginHandle {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.lib.inner.core.plugin_destroy)(self.raw) };
            self.raw = ptr::null_mut();
        }
    }
}

pub struct EnvHandle {
    pub(crate) lib: RadicleLibrary,
    pub(crate) raw: *mut raw::RadicleEnv,
    pub(crate) instance: u64,
}

pub(crate) fn next_env_instance() -> u64 {
    static NEXT: AtomicU64 = AtomicU64::new(1);
    NEXT.fetch_add(1, Ordering::Relaxed)
}

unsafe impl Send for EnvHandle {}
unsafe impl Sync for EnvHandle {}

impl EnvHandle {
    /// Unique per built environment, so a cache can tell a reload from the view it was filled from.
    pub fn instance_id(&self) -> u64 {
        self.instance
    }

    pub fn plugin_count(&self) -> usize {
        let Some(env_fns) = self.lib.inner.env.as_ref() else {
            return 0;
        };
        unsafe { (env_fns.env_plugin_count)(self.raw) }
    }

    pub fn plugin_info(&self, index: usize) -> Result<EnvPluginInfo> {
        let env_fns = self
            .lib
            .inner
            .env
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_env",
            })?;
        let mut info = raw::RadicleEnvPluginInfo::default();
        let status = unsafe { (env_fns.env_get_plugin_info)(self.raw, index, &mut info) };
        self.lib.check_status(status)?;
        let filename = if info.filename.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(info.filename) }
                .to_string_lossy()
                .into_owned()
        };
        let path = if info.path.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(info.path) }
                .to_string_lossy()
                .into_owned()
        };
        Ok(EnvPluginInfo {
            filename,
            path,
            kind: info.kind,
            master_flag: info.master_flag != 0,
            localized: info.localized != 0,
            master_count: info.master_count,
            unresolved_master_count: info.unresolved_master_count,
        })
    }

    pub fn all_plugins(&self) -> Result<Vec<EnvPluginInfo>> {
        let count = self.plugin_count();
        let mut out = Vec::with_capacity(count);
        for index in 0..count {
            out.push(self.plugin_info(index)?);
        }
        Ok(out)
    }

    pub fn check_errors(&self, plugin: Option<&str>, limit: usize) -> Result<Vec<String>> {
        let env_fns = self
            .lib
            .inner
            .env
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_env",
            })?;
        let c_plugin = plugin.map(CString::new).transpose()?;
        let plugin_ptr = c_plugin.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { (env_fns.env_check_errors)(self.raw, plugin_ptr, limit, &mut ptr, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(ptr, count) })
    }
}

impl Drop for EnvHandle {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Some(env_fns) = self.lib.inner.env.as_ref() {
                unsafe { (env_fns.env_destroy)(self.raw) };
            }
            self.raw = ptr::null_mut();
        }
    }
}
