use std::ffi::CString;
use std::path::PathBuf;
use std::ptr;

use crate::cells_raw::RadicleFormKey;
use crate::error::{RadicleError, Result};
pub(crate) use crate::maintenance_raw::MaintenanceFns;
pub use crate::maintenance_raw::UndeleteCounts;
use crate::maintenance_raw::RadicleValidateOptions;
use crate::{path_to_cstring, EnvHandle, PluginHandle};

fn need<T: Copy>(func: Option<T>, capability: &'static str) -> Result<T> {
    func.ok_or(RadicleError::UnsupportedCapability { capability })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DeletedCounts {
    pub records: usize,
    pub references: usize,
    pub navmeshes: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct UnusedMastersReport {
    pub masters: Vec<String>,
    pub complete: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct EslEligibility {
    pub native_records: usize,
    pub out_of_range: usize,
    pub capacity: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct VersionStackEntry {
    pub plugin: String,
    pub plugin_index: usize,
    pub role: String,
}

pub fn parse_version_stack_row(row: &str) -> Option<VersionStackEntry> {
    let mut parts = row.splitn(3, '\t');
    let plugin = parts.next()?.trim();
    if plugin.is_empty() {
        return None;
    }
    let plugin_index = parts.next()?.trim().parse::<usize>().ok()?;
    let role = parts.next().unwrap_or("").trim().to_string();
    Some(VersionStackEntry {
        plugin: plugin.to_string(),
        plugin_index,
        role,
    })
}

fn validate_writable_mask_len(mask_len: usize, plugin_count: usize) -> Result<()> {
    if mask_len != plugin_count {
        return Err(RadicleError::Refused {
            code: "InvalidWritableMask",
            detail: format!(
                "writable mask length ({mask_len}) does not match loaded plugin count ({plugin_count})"
            ),
        });
    }
    Ok(())
}

impl PluginHandle {
    pub fn is_localized(&self) -> Result<bool> {
        let func = need(
            self.lib.inner.maintenance.is_localized,
            "radicle_plugin_is_localized",
        )?;
        let mut localized = 0;
        let status = unsafe { func(self.raw, &mut localized) };
        self.lib.check_status(status)?;
        Ok(localized != 0)
    }

    /// Refused references stay deleted; `env` must hold the masters as they are on disk.
    pub fn undelete_deleted_references(
        &mut self,
        env: &EnvHandle,
        skip_if_deleted_navmesh: bool,
    ) -> Result<UndeleteCounts> {
        let func = need(
            self.lib.inner.maintenance.undelete_references,
            "radicle_plugin_undelete_and_disable_references",
        )?;
        let mut counts = UndeleteCounts::default();
        let skip = i32::from(skip_if_deleted_navmesh);
        let status = unsafe { func(self.raw, env.raw, skip, &mut counts) };
        self.lib.check_status(status)?;
        Ok(counts)
    }

    /// One "formKey\tsignature\tpreviousPlugin" row per removed record.
    pub fn remove_identical_to_master(&mut self, env: &EnvHandle) -> Result<Vec<String>> {
        let func = need(
            self.lib.inner.maintenance.remove_identical_to_master,
            "radicle_plugin_remove_identical_to_master",
        )?;
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { func(self.raw, env.raw, &mut out, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(out, count) })
    }
}

impl EnvHandle {
    /// The JSON report: errors, warnings, infos, clean, findings.
    pub fn validate_plugin(
        &self,
        plugin: &str,
        contract_json: Option<&str>,
        script_dirs: &[PathBuf],
    ) -> Result<String> {
        let func = need(
            self.lib.inner.maintenance.validate_plugin,
            "radicle_env_validate_plugin",
        )?;
        let c_plugin = CString::new(plugin)?;
        let contract = contract_json.map(CString::new).transpose()?;
        let dirs = script_dirs
            .iter()
            .map(|dir| path_to_cstring(dir))
            .collect::<Result<Vec<_>>>()?;
        let dir_ptrs: Vec<_> = dirs.iter().map(|dir| dir.as_ptr()).collect();
        let options = RadicleValidateOptions {
            contract_json: contract.as_ref().map_or(ptr::null(), |c| c.as_ptr()),
            minimum_severity: ptr::null(),
            script_dirs: dir_ptrs.as_ptr(),
            script_dir_count: dir_ptrs.len(),
        };
        self.lib.out_string(|out, size| unsafe {
            func(self.raw, c_plugin.as_ptr(), &options, out, size)
        })
    }

    pub fn identical_to_master(&self, plugin: &str, limit: usize) -> Result<Vec<String>> {
        let func = need(
            self.lib.inner.maintenance.identical_to_master,
            "radicle_env_identical_to_master",
        )?;
        let c_plugin = CString::new(plugin)?;
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { func(self.raw, c_plugin.as_ptr(), limit, &mut out, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(out, count) })
    }

    pub fn identical_to_previous_override(&self, plugin: &str, limit: usize) -> Result<Vec<String>> {
        let func = need(
            self.lib.inner.maintenance.identical_to_previous_override,
            "radicle_env_identical_to_previous_override",
        )?;
        let c_plugin = CString::new(plugin)?;
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { func(self.raw, c_plugin.as_ptr(), limit, &mut out, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(out, count) })
    }

    pub fn deleted_counts(&self, plugin: &str) -> Result<DeletedCounts> {
        let func = need(
            self.lib.inner.maintenance.deleted_counts,
            "radicle_env_deleted_counts",
        )?;
        let c_plugin = CString::new(plugin)?;
        let mut records: usize = 0;
        let mut references: usize = 0;
        let mut navmeshes: usize = 0;
        let status = unsafe {
            func(
                self.raw,
                c_plugin.as_ptr(),
                &mut records,
                &mut references,
                &mut navmeshes,
            )
        };
        self.lib.check_status(status)?;
        Ok(DeletedCounts {
            records,
            references,
            navmeshes,
        })
    }

    pub fn unused_masters(&self, plugin: &str) -> Result<UnusedMastersReport> {
        let func = need(
            self.lib.inner.maintenance.unused_masters,
            "radicle_env_unused_masters",
        )?;
        let c_plugin = CString::new(plugin)?;
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let mut complete: i32 = 0;
        let status = unsafe {
            func(
                self.raw,
                c_plugin.as_ptr(),
                &mut out,
                &mut count,
                &mut complete,
            )
        };
        self.lib.check_status(status)?;
        Ok(UnusedMastersReport {
            masters: unsafe { self.lib.take_string_array(out, count) },
            complete: complete != 0,
        })
    }

    pub fn esl_eligibility(&self, plugin: &str) -> Result<EslEligibility> {
        let func = need(
            self.lib.inner.maintenance.esl_eligibility,
            "radicle_env_esl_eligibility",
        )?;
        let c_plugin = CString::new(plugin)?;
        let mut native_records: usize = 0;
        let mut out_of_range: usize = 0;
        let mut capacity: usize = 0;
        let status = unsafe {
            func(
                self.raw,
                c_plugin.as_ptr(),
                &mut native_records,
                &mut out_of_range,
                &mut capacity,
            )
        };
        self.lib.check_status(status)?;
        Ok(EslEligibility {
            native_records,
            out_of_range,
            capacity,
        })
    }

    pub fn find_unreachable_json(&self, plugin: &str) -> Result<String> {
        let func = need(
            self.lib.inner.maintenance.find_unreachable,
            "radicle_env_find_unreachable",
        )?;
        let c_plugin = CString::new(plugin)?;
        self.lib
            .out_string(|out, size| unsafe { func(self.raw, c_plugin.as_ptr(), out, size) })
    }

    pub fn leveled_list_cycles_json(&self) -> Result<String> {
        let func = need(
            self.lib.inner.maintenance.leveled_list_cycles,
            "radicle_env_leveled_list_cycles",
        )?;
        self.lib
            .out_string(|out, size| unsafe { func(self.raw, out, size) })
    }

    pub fn load_order_health_json(&self, writable: Option<&[i32]>) -> Result<String> {
        let func = need(
            self.lib.inner.maintenance.load_order_health,
            "radicle_env_load_order_health",
        )?;
        let ptr = match writable {
            Some(mask) => {
                validate_writable_mask_len(mask.len(), self.plugin_count())?;
                mask.as_ptr()
            }
            None => ptr::null(),
        };
        self.lib
            .out_string(|out, size| unsafe { func(self.raw, ptr, out, size) })
    }

    fn call_record_strings(
        &self,
        func: Option<crate::maintenance_raw::FnEnvRecordStrings>,
        capability: &'static str,
        plugin: &str,
        local_id: u32,
    ) -> Result<Vec<String>> {
        let func = need(func, capability)?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { func(self.raw, key, &mut out, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(out, count) })
    }

    pub fn record_use_info_json(&self, plugin: &str, local_id: u32) -> Result<String> {
        let rows = self.call_record_strings(
            self.lib.inner.maintenance.record_use_info,
            "radicle_env_record_use_info",
            plugin,
            local_id,
        )?;
        Ok(rows.into_iter().next().unwrap_or_else(|| "[]".to_string()))
    }

    pub fn record_dependencies_json(&self, plugin: &str, local_id: u32) -> Result<String> {
        let rows = self.call_record_strings(
            self.lib.inner.maintenance.record_dependencies,
            "radicle_env_record_dependencies",
            plugin,
            local_id,
        )?;
        Ok(rows.into_iter().next().unwrap_or_else(|| "[]".to_string()))
    }

    pub fn record_history_json(&self, plugin: &str, local_id: u32) -> Result<String> {
        let rows = self.call_record_strings(
            self.lib.inner.maintenance.record_history,
            "radicle_env_record_history",
            plugin,
            local_id,
        )?;
        Ok(rows.into_iter().next().unwrap_or_else(|| "[]".to_string()))
    }

    pub fn version_stack(&self, plugin: &str, local_id: u32) -> Result<Vec<VersionStackEntry>> {
        let rows = self.call_record_strings(
            self.lib.inner.maintenance.version_stack,
            "radicle_env_version_stack",
            plugin,
            local_id,
        )?;
        Ok(rows
            .iter()
            .filter_map(|row| parse_version_stack_row(row))
            .collect())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parse_version_stack_row_splits_tab_columns() {
        let entry = parse_version_stack_row("Base.esm\t0\tmaster").unwrap();
        assert_eq!(entry.plugin, "Base.esm");
        assert_eq!(entry.plugin_index, 0);
        assert_eq!(entry.role, "master");

        let winner = parse_version_stack_row("MyPatch.esp\t42\twinner").unwrap();
        assert_eq!(winner.plugin, "MyPatch.esp");
        assert_eq!(winner.plugin_index, 42);
        assert_eq!(winner.role, "winner");

        assert!(parse_version_stack_row("").is_none());
        assert!(parse_version_stack_row("OnlyName").is_none());
        assert!(parse_version_stack_row("Bad.esp\tnotanumber\toverride").is_none());
    }

    #[test]
    fn validate_writable_mask_len_rejects_mismatch() {
        assert!(validate_writable_mask_len(0, 0).is_ok());
        assert!(validate_writable_mask_len(3, 3).is_ok());
        let err = validate_writable_mask_len(2, 3).unwrap_err();
        match err {
            RadicleError::Refused { code, detail } => {
                assert_eq!(code, "InvalidWritableMask");
                assert!(detail.contains('2') && detail.contains('3'));
            }
            other => panic!("unexpected error variant: {other:?}"),
        }
    }
}
