use std::ffi::{c_char, CString};
use std::path::Path;
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::{path_to_cstring, RadicleLibrary, RadicleOfficialTable};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LoadOrderAssembly {
    pub rows: Vec<String>,
    pub findings: Vec<String>,
    pub failed: bool,
}

impl RadicleLibrary {
    pub fn official_plugins(&self, table: RadicleOfficialTable) -> Result<Vec<String>> {
        let func = self
            .inner
            .load_order
            .as_ref()
            .and_then(|fns| fns.official_plugins)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_official_plugins",
            })?;
        let mut out_names: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(table, &mut out_names, &mut out_count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_names, out_count) })
    }

    pub fn ccc_read(&self, path: &Path) -> Result<Vec<String>> {
        let func = self
            .inner
            .load_order
            .as_ref()
            .and_then(|fns| fns.ccc_read)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_ccc_read",
            })?;
        let c_path = path_to_cstring(path)?;
        let mut out_names: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(c_path.as_ptr(), &mut out_names, &mut out_count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_names, out_count) })
    }

    pub fn mo2_instance_read(&self, instance_dir: &Path) -> Result<Vec<String>> {
        let fns = self
            .inner
            .load_order
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_loadorder",
            })?;
        let c_dir = path_to_cstring(instance_dir)?;
        let mut out_fields: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status =
            unsafe { (fns.mo2_instance_read)(c_dir.as_ptr(), &mut out_fields, &mut out_count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_fields, out_count) })
    }

    pub fn mo2_profile_read(
        &self,
        instance_dir: &Path,
        profile: Option<&str>,
    ) -> Result<(Vec<String>, Vec<String>)> {
        let fns = self
            .inner
            .load_order
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_loadorder",
            })?;
        let c_dir = path_to_cstring(instance_dir)?;
        let c_profile = profile.map(CString::new).transpose()?;
        let profile_ptr = c_profile.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_mods: *mut *mut c_char = ptr::null_mut();
        let mut out_mod_count: usize = 0;
        let mut out_plugins: *mut *mut c_char = ptr::null_mut();
        let mut out_plugin_count: usize = 0;
        let status = unsafe {
            (fns.mo2_profile_read)(
                c_dir.as_ptr(),
                profile_ptr,
                &mut out_mods,
                &mut out_mod_count,
                &mut out_plugins,
                &mut out_plugin_count,
            )
        };
        self.check_status(status)?;
        let mods = unsafe { self.take_string_array(out_mods, out_mod_count) };
        let plugins = unsafe { self.take_string_array(out_plugins, out_plugin_count) };
        Ok((mods, plugins))
    }

    pub fn mo2_plugin_paths(
        &self,
        instance_dir: &Path,
        profile: Option<&str>,
    ) -> Result<Vec<String>> {
        let fns = self
            .inner
            .load_order
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_loadorder",
            })?;
        let c_dir = path_to_cstring(instance_dir)?;
        let c_profile = profile.map(CString::new).transpose()?;
        let profile_ptr = c_profile.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_rows: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            (fns.mo2_plugin_paths)(c_dir.as_ptr(), profile_ptr, &mut out_rows, &mut out_count)
        };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_rows, out_count) })
    }

    /// Full paths of the plugins the profile loads, in load order.
    pub fn mo2_active_plugin_paths(
        &self,
        instance_dir: &Path,
        profile: Option<&str>,
        table: RadicleOfficialTable,
    ) -> Result<Vec<String>> {
        let func = self
            .inner
            .load_order
            .as_ref()
            .and_then(|fns| fns.mo2_active_plugin_paths)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_mo2_active_plugin_paths",
            })?;
        let c_dir = path_to_cstring(instance_dir)?;
        let c_profile = profile.map(CString::new).transpose()?;
        let profile_ptr = c_profile.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_paths: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(c_dir.as_ptr(), profile_ptr, table, &mut out_paths, &mut out_count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_paths, out_count) })
    }

    pub fn mo2_asset_roots(
        &self,
        instance_dir: &Path,
        profile: Option<&str>,
    ) -> Result<Vec<String>> {
        let fns = self
            .inner
            .load_order
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_loadorder",
            })?;
        let c_dir = path_to_cstring(instance_dir)?;
        let c_profile = profile.map(CString::new).transpose()?;
        let profile_ptr = c_profile.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_roots: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            (fns.mo2_asset_roots)(c_dir.as_ptr(), profile_ptr, &mut out_roots, &mut out_count)
        };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_roots, out_count) })
    }

    pub fn load_order_assemble(
        &self,
        data_dir: &Path,
        plugin_list_path: Option<&Path>,
        ccc_path: Option<&Path>,
        table: RadicleOfficialTable,
    ) -> Result<LoadOrderAssembly> {
        let fns = self
            .inner
            .load_order
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_loadorder",
            })?;
        let c_data = path_to_cstring(data_dir)?;
        let c_list = plugin_list_path.map(path_to_cstring).transpose()?;
        let c_ccc = ccc_path.map(path_to_cstring).transpose()?;
        let mut out_rows: *mut *mut c_char = ptr::null_mut();
        let mut out_row_count: usize = 0;
        let mut out_findings: *mut *mut c_char = ptr::null_mut();
        let mut out_finding_count: usize = 0;
        let mut out_failed: i32 = 0;
        let status = unsafe {
            (fns.assemble)(
                c_data.as_ptr(),
                c_list.as_ref().map_or(ptr::null(), |s| s.as_ptr()),
                c_ccc.as_ref().map_or(ptr::null(), |s| s.as_ptr()),
                table,
                &mut out_rows,
                &mut out_row_count,
                &mut out_findings,
                &mut out_finding_count,
                &mut out_failed,
            )
        };
        self.check_status(status)?;
        let rows = unsafe { self.take_string_array(out_rows, out_row_count) };
        let findings = unsafe { self.take_string_array(out_findings, out_finding_count) };
        Ok(LoadOrderAssembly {
            rows,
            findings,
            failed: out_failed != 0,
        })
    }
}
