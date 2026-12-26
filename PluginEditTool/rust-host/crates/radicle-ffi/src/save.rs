use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

use crate::raw::RadiclePluginKind;
use crate::save_raw::{
    RadicleSaveCleanOptions, RadicleSaveCleanReport, RadicleSaveGlobalEdit, RadicleSaveHeader,
    RadicleSaveHeaderInfo, RadicleSaveHealth,
};
pub(crate) use crate::save_raw::SaveFns;
use crate::{path_to_cstring, RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, PartialEq)]
pub struct SaveHeaderSummary {
    pub version: u32,
    pub save_number: u32,
    pub player_name: String,
    pub level: u32,
    pub location: String,
    pub playtime: String,
    pub race: String,
    pub sex: u16,
    pub current_xp: f32,
    pub required_xp: f32,
    pub filetime: u64,
    pub screenshot_width: u32,
    pub screenshot_height: u32,
    pub screenshot_bytes: usize,
    pub form_version: u8,
    pub game_version: String,
    pub plugins: Vec<String>,
    pub light_plugins: Vec<String>,
}

/// `comparable` is false when the load order is not the one the save was made with; both lists are then empty.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct SavePluginCheck {
    pub comparable: bool,
    pub missing_plugins: Vec<String>,
    pub missing_light_plugins: Vec<String>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SaveHealth {
    pub save_version: u32,
    pub save_number: u32,
    pub player_level: u32,
    pub string_table_count: u32,
    pub string_table_cap: u32,
    pub string_table_usage_ratio: f64,
    pub string_table_bloated: bool,
    pub plugin_count: u32,
    pub light_plugin_count: u32,
    pub missing_plugin_count: u32,
    pub missing_light_plugin_count: u32,
    pub script_def_count: u32,
    pub script_instance_count: u32,
    pub unattached_instance_count: u32,
    pub undefined_element_count: u32,
    pub active_thread_count: u32,
    pub change_form_count: u32,
    pub orphan_change_form_count: u32,
    pub global_variable_count: u32,
    pub f4se_status: &'static str,
    pub f4se_version: u32,
    pub f4se_runtime_version: u32,
    pub f4se_plugin_count: u32,
    pub f4se_chunk_count: u32,
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct SaveCleanRequest {
    pub purge_unattached_instances: bool,
    pub purge_undefined_elements: bool,
    pub purge_orphan_change_forms: bool,
    pub terminate_thread_ids: Vec<u32>,
    pub active_plugins: Vec<String>,
    pub global_edits: Vec<(u32, f32)>,
    pub create_backup: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SaveCleanOutcome {
    pub dry_run: bool,
    pub removed_unattached_instances: u32,
    pub removed_undefined_elements: u32,
    pub terminated_threads: u32,
    pub removed_orphan_change_forms: u32,
    pub edited_globals: u32,
    pub original_size: usize,
    pub cleaned_size: usize,
}

struct HeaderGuard {
    raw: *mut RadicleSaveHeader,
    free: unsafe extern "C" fn(*mut RadicleSaveHeader),
}

impl Drop for HeaderGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.free)(self.raw) };
        }
    }
}

fn lossy(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(ptr) }.to_string_lossy().into_owned()
    }
}

struct CleanOptionsStorage {
    _plugins: Vec<CString>,
    plugin_ptrs: Vec<*const c_char>,
    threads: Vec<u32>,
    edits: Vec<RadicleSaveGlobalEdit>,
    request: SaveCleanRequest,
}

impl CleanOptionsStorage {
    fn new(request: &SaveCleanRequest) -> Result<Self> {
        let plugins: Vec<CString> = request
            .active_plugins
            .iter()
            .map(|p| CString::new(p.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let plugin_ptrs = plugins.iter().map(|p| p.as_ptr()).collect();
        Ok(Self {
            _plugins: plugins,
            plugin_ptrs,
            threads: request.terminate_thread_ids.clone(),
            edits: request
                .global_edits
                .iter()
                .map(|&(form_id, value)| RadicleSaveGlobalEdit { form_id, value })
                .collect(),
            request: request.clone(),
        })
    }

    fn raw(&self) -> RadicleSaveCleanOptions {
        RadicleSaveCleanOptions {
            purge_unattached_instances: i32::from(self.request.purge_unattached_instances),
            purge_undefined_elements: i32::from(self.request.purge_undefined_elements),
            purge_orphan_change_forms: i32::from(self.request.purge_orphan_change_forms),
            terminate_thread_ids: self.threads.as_ptr(),
            terminate_thread_count: self.threads.len(),
            active_plugins: self.plugin_ptrs.as_ptr(),
            active_plugin_count: self.plugin_ptrs.len(),
            global_edits: self.edits.as_ptr(),
            global_edit_count: self.edits.len(),
            create_backup: i32::from(self.request.create_backup),
        }
    }
}

fn outcome(report: &RadicleSaveCleanReport) -> SaveCleanOutcome {
    SaveCleanOutcome {
        dry_run: report.dry_run != 0,
        removed_unattached_instances: report.removed_unattached_instances,
        removed_undefined_elements: report.removed_undefined_elements,
        terminated_threads: report.terminated_threads,
        removed_orphan_change_forms: report.removed_orphan_change_forms,
        edited_globals: report.edited_globals,
        original_size: report.original_size,
        cleaned_size: report.cleaned_size,
    }
}

impl RadicleLibrary {
    fn save_fns(&self) -> Result<&SaveFns> {
        self.inner
            .save
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_save",
            })
    }

    pub fn save_header(&self, bytes: &[u8]) -> Result<SaveHeaderSummary> {
        let fns = self.save_fns()?;
        let mut raw: *mut RadicleSaveHeader = ptr::null_mut();
        self.check_status(unsafe { (fns.header_parse)(bytes.as_ptr(), bytes.len(), &mut raw) })?;
        let guard = HeaderGuard {
            raw,
            free: fns.header_free,
        };
        let mut info = RadicleSaveHeaderInfo::default();
        self.check_status(unsafe { (fns.header_get_info)(guard.raw, &mut info) })?;
        let names = |kind: RadiclePluginKind, count: usize| -> Result<Vec<String>> {
            let mut out = Vec::with_capacity(count);
            for index in 0..count {
                let mut name: *const c_char = ptr::null();
                self.check_status(unsafe {
                    (fns.header_plugin)(guard.raw, kind, index, &mut name)
                })?;
                out.push(lossy(name));
            }
            Ok(out)
        };
        let plugins = names(RadiclePluginKind::Full, info.plugin_count)?;
        let light_plugins = names(RadiclePluginKind::Light, info.light_plugin_count)?;
        Ok(SaveHeaderSummary {
            version: info.version,
            save_number: info.save_number,
            player_name: lossy(info.player_name),
            level: info.level,
            location: lossy(info.location),
            playtime: lossy(info.playtime),
            race: lossy(info.race),
            sex: info.sex,
            current_xp: info.current_xp,
            required_xp: info.required_xp,
            filetime: info.filetime,
            screenshot_width: info.screenshot_width,
            screenshot_height: info.screenshot_height,
            screenshot_bytes: info.screenshot_size,
            form_version: info.form_version,
            game_version: lossy(info.game_version),
            plugins,
            light_plugins,
        })
    }

    pub fn save_missing_plugins(&self, bytes: &[u8], active_plugins: &[String]) -> Result<SavePluginCheck> {
        let fns = self.save_fns()?;
        let c_plugins: Vec<CString> = active_plugins
            .iter()
            .map(|p| CString::new(p.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let ptrs: Vec<*const c_char> = c_plugins.iter().map(|p| p.as_ptr()).collect();
        let mut comparable = 0i32;
        let mut full: *mut *mut c_char = ptr::null_mut();
        let mut full_count = 0usize;
        let mut light: *mut *mut c_char = ptr::null_mut();
        let mut light_count = 0usize;
        self.check_status(unsafe {
            (fns.missing_plugins)(
                bytes.as_ptr(),
                bytes.len(),
                ptrs.as_ptr(),
                ptrs.len(),
                &mut comparable,
                &mut full,
                &mut full_count,
                &mut light,
                &mut light_count,
            )
        })?;
        Ok(SavePluginCheck {
            comparable: comparable != 0,
            missing_plugins: unsafe { self.take_string_array(full, full_count) },
            missing_light_plugins: unsafe { self.take_string_array(light, light_count) },
        })
    }

    pub fn save_analyze_file(&self, path: &Path, active_plugins: &[String]) -> Result<SaveHealth> {
        let fns = self.save_fns()?;
        let c_path = path_to_cstring(path)?;
        let c_plugins: Vec<CString> = active_plugins
            .iter()
            .map(|p| CString::new(p.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let ptrs: Vec<*const c_char> = c_plugins.iter().map(|p| p.as_ptr()).collect();
        let mut health = RadicleSaveHealth::default();
        self.check_status(unsafe {
            (fns.analyze_file)(c_path.as_ptr(), ptrs.as_ptr(), ptrs.len(), &mut health)
        })?;
        Ok(SaveHealth {
            save_version: health.save_version,
            save_number: health.save_number,
            player_level: health.player_level,
            string_table_count: health.string_table_count,
            string_table_cap: health.string_table_cap,
            string_table_usage_ratio: health.string_table_usage_ratio,
            string_table_bloated: health.string_table_bloated != 0,
            plugin_count: health.plugin_count,
            light_plugin_count: health.light_plugin_count,
            missing_plugin_count: health.missing_plugin_count,
            missing_light_plugin_count: health.missing_light_plugin_count,
            script_def_count: health.script_def_count,
            script_instance_count: health.script_instance_count,
            unattached_instance_count: health.unattached_instance_count,
            undefined_element_count: health.undefined_element_count,
            active_thread_count: health.active_thread_count,
            change_form_count: health.change_form_count,
            orphan_change_form_count: health.orphan_change_form_count,
            global_variable_count: health.global_variable_count,
            f4se_status: match health.f4se_status {
                1 => "valid",
                2 => "corrupt",
                _ => "missing",
            },
            f4se_version: health.f4se_version,
            f4se_runtime_version: health.f4se_runtime_version,
            f4se_plugin_count: health.f4se_plugin_count,
            f4se_chunk_count: health.f4se_chunk_count,
        })
    }

    pub fn save_preview_clean(
        &self,
        bytes: &[u8],
        request: &SaveCleanRequest,
    ) -> Result<SaveCleanOutcome> {
        let fns = self.save_fns()?;
        let storage = CleanOptionsStorage::new(request)?;
        let options = storage.raw();
        let mut report = RadicleSaveCleanReport::default();
        self.check_status(unsafe {
            (fns.preview_clean)(bytes.as_ptr(), bytes.len(), &options, &mut report)
        })?;
        Ok(outcome(&report))
    }

    pub fn save_apply_clean_file(
        &self,
        source: &Path,
        checked: &[u8],
        output: &Path,
        request: &SaveCleanRequest,
    ) -> Result<SaveCleanOutcome> {
        let fns = self.save_fns()?;
        let apply_clean_file = fns
            .apply_clean_file
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_save_apply_checked_clean_file",
            })?;
        let c_source = path_to_cstring(source)?;
        let c_output = path_to_cstring(output)?;
        let storage = CleanOptionsStorage::new(request)?;
        let options = storage.raw();
        let mut report = RadicleSaveCleanReport::default();
        self.check_status(unsafe {
            (apply_clean_file)(
                c_source.as_ptr(),
                checked.as_ptr(),
                checked.len(),
                c_output.as_ptr(),
                &options,
                &mut report,
            )
        })?;
        Ok(outcome(&report))
    }
}
