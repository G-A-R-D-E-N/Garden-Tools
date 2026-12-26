use std::ffi::{CStr, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::plugin_ops_raw::*;
use crate::raw::RadicleMasterDescriptor;
use crate::{try_load_sym, EnvHandle, PluginHandle, RadiclePluginKind, RadicleLibrary};

pub(crate) struct PluginOpsFns {
    set_light_flag: Option<FnSetLightFlag>,
    sort_masters: Option<FnSortMasters>,
    remap_masters: Option<FnRemapMasters>,
    compact_to_esl: Option<FnCompactToEslDetailed>,
    diff_plugins: Option<FnEnvDiffPlugins>,
    compare_record: Option<FnEnvCompareRecord>,
    vwd_from_meshes: Option<FnEnvVwdFromMeshes>,
    recalculate_object_bounds: Option<FnPluginRecalculateObjectBounds>,
    record_flag_table: Option<FnRecordFlagTable>,
}

impl PluginOpsFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                set_light_flag: try_load_sym(library, "radicle_plugin_set_light_flag"),
                sort_masters: try_load_sym(library, "radicle_plugin_sort_masters"),
                remap_masters: try_load_sym(library, "radicle_plugin_remap_masters"),
                compact_to_esl: try_load_sym(library, "radicle_plugin_compact_to_esl_detailed"),
                diff_plugins: try_load_sym(library, "radicle_env_diff_plugins"),
                compare_record: try_load_sym(library, "radicle_env_compare_record"),
                vwd_from_meshes: try_load_sym(library, "radicle_env_vwd_from_meshes"),
                recalculate_object_bounds: try_load_sym(library, "radicle_plugin_recalculate_object_bounds"),
                record_flag_table: try_load_sym(library, "radicle_record_flag_table"),
            }
        }
    }
}

fn need<T: Copy>(func: Option<T>, capability: &'static str) -> Result<T> {
    func.ok_or(RadicleError::UnsupportedCapability { capability })
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum EslStatus {
    Compacted,
    AlreadyCompatible,
    CapacityExceeded,
    BlockedNestedRecords,
    RekeyFailed,
    Unknown(i32),
}

impl EslStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Compacted,
            1 => Self::AlreadyCompatible,
            2 => Self::CapacityExceeded,
            3 => Self::BlockedNestedRecords,
            4 => Self::RekeyFailed,
            other => Self::Unknown(other),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EslCompaction {
    pub status: EslStatus,
    pub remapped: usize,
    pub next_form_id: u32,
    pub blockers: Vec<EslBlocker>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EslBlocker {
    pub form_key: String,
    pub signature: String,
    pub nested: bool,
}

pub fn parse_blocker_row(row: &str) -> Option<EslBlocker> {
    let mut parts = row.splitn(3, '\t');
    let form_key = parts.next()?.trim();
    if form_key.is_empty() {
        return None;
    }
    Some(EslBlocker {
        form_key: form_key.to_string(),
        signature: parts.next().unwrap_or("").trim().to_string(),
        nested: parts.next().unwrap_or("0").trim() == "1",
    })
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PluginDiffRow {
    pub form_key: String,
    pub change: String,
    pub signature: String,
    pub header_changed: bool,
    pub placement_changed: bool,
    pub subrecords: Vec<String>,
}

pub fn parse_diff_row(row: &str) -> Option<PluginDiffRow> {
    let mut parts = row.splitn(6, '\t');
    let form_key = parts.next()?.trim();
    if form_key.is_empty() {
        return None;
    }
    let change = parts.next().unwrap_or("").trim().to_string();
    let signature = parts.next().unwrap_or("").trim().to_string();
    let header_changed = parts.next().unwrap_or("0").trim() == "1";
    let placement_changed = parts.next().unwrap_or("0").trim() == "1";
    let subrecords = parts
        .next()
        .unwrap_or("")
        .split(',')
        .map(str::trim)
        .filter(|item| !item.is_empty())
        .map(str::to_string)
        .collect();
    Some(PluginDiffRow {
        form_key: form_key.to_string(),
        change,
        signature,
        header_changed,
        placement_changed,
        subrecords,
    })
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FlagRow {
    pub bit: u32,
    pub name: String,
}

impl RadicleLibrary {
    pub fn record_flag_table(&self, signature: &str) -> Result<Vec<FlagRow>> {
        let func = need(
            self.inner.plugin_ops.record_flag_table,
            "radicle_record_flag_table",
        )?;
        let c_signature = CString::new(signature)?;
        let mut rows: *const RadicleFlagRow = ptr::null();
        let mut count: usize = 0;
        let status = unsafe { func(c_signature.as_ptr(), &mut rows, &mut count) };
        self.check_status(status)?;
        if rows.is_null() || count == 0 {
            return Ok(Vec::new());
        }
        Ok(unsafe { std::slice::from_raw_parts(rows, count) }
            .iter()
            .map(|row| FlagRow {
                bit: row.bit,
                name: if row.name.is_null() {
                    String::new()
                } else {
                    unsafe { CStr::from_ptr(row.name) }.to_string_lossy().into_owned()
                },
            })
            .collect())
    }
}

impl EnvHandle {
    pub fn vwd_from_meshes(
        &self,
        target: Option<&mut PluginHandle>,
        request_json: &str,
    ) -> Result<String> {
        let func = need(self.lib.inner.plugin_ops.vwd_from_meshes, "radicle_env_vwd_from_meshes")?;
        let c_request = CString::new(request_json)?;
        let target = target.map_or(ptr::null_mut(), |plugin| plugin.raw);
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, target, c_request.as_ptr(), bytes, size)
        })
    }

    pub fn compare_record(&self, before: &str, after: &str, form_key: &str) -> Result<String> {
        let func = need(self.lib.inner.plugin_ops.compare_record, "radicle_env_compare_record")?;
        let c_before = CString::new(before)?;
        let c_after = CString::new(after)?;
        let c_key = CString::new(form_key)?;
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, c_before.as_ptr(), c_after.as_ptr(), c_key.as_ptr(), bytes, size)
        })
    }

    pub fn diff_plugins(&self, before: &str, after: &str) -> Result<Vec<PluginDiffRow>> {
        let func = need(self.lib.inner.plugin_ops.diff_plugins, "radicle_env_diff_plugins")?;
        let c_before = CString::new(before)?;
        let c_after = CString::new(after)?;
        let mut out = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { func(self.raw, c_before.as_ptr(), c_after.as_ptr(), &mut out, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(out, count) }
            .iter()
            .filter_map(|row| parse_diff_row(row))
            .collect())
    }
}

impl PluginHandle {
    pub fn recalculate_object_bounds(&mut self, request_json: &str) -> Result<String> {
        let func = need(
            self.lib.inner.plugin_ops.recalculate_object_bounds,
            "radicle_plugin_recalculate_object_bounds",
        )?;
        let c_request = CString::new(request_json)?;
        self.lib.out_string(|bytes, size| unsafe { func(self.raw, c_request.as_ptr(), bytes, size) })
    }

    pub fn set_light_flag(&mut self, light: bool) -> Result<()> {
        let func = need(
            self.lib.inner.plugin_ops.set_light_flag,
            "radicle_plugin_set_light_flag",
        )?;
        let status = unsafe { func(self.raw, i32::from(light)) };
        self.lib.check_status(status)
    }

    pub fn sort_masters(&mut self, env: &EnvHandle) -> Result<()> {
        let func = need(
            self.lib.inner.plugin_ops.sort_masters,
            "radicle_plugin_sort_masters",
        )?;
        let status = unsafe { func(self.raw, env.raw) };
        self.lib.check_status(status)
    }

    pub fn remap_masters(&mut self, masters: &[(String, RadiclePluginKind)]) -> Result<()> {
        let func = need(
            self.lib.inner.plugin_ops.remap_masters,
            "radicle_plugin_remap_masters",
        )?;
        let names = masters
            .iter()
            .map(|(name, _)| CString::new(name.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let descriptors: Vec<RadicleMasterDescriptor> = names
            .iter()
            .zip(masters)
            .map(|(name, (_, kind))| RadicleMasterDescriptor {
                filename: name.as_ptr(),
                kind: *kind,
            })
            .collect();
        let status = unsafe { func(self.raw, descriptors.as_ptr(), descriptors.len()) };
        self.lib.check_status(status)
    }

    pub fn compact_to_esl(&mut self) -> Result<EslCompaction> {
        let func = need(
            self.lib.inner.plugin_ops.compact_to_esl,
            "radicle_plugin_compact_to_esl_detailed",
        )?;
        let mut raw_status: i32 = 1;
        let mut remapped: usize = 0;
        let mut next_form_id: u32 = 0;
        let mut blockers = ptr::null_mut();
        let mut blocker_count: usize = 0;
        let status = unsafe {
            func(
                self.raw,
                &mut raw_status,
                &mut remapped,
                &mut next_form_id,
                &mut blockers,
                &mut blocker_count,
            )
        };
        self.lib.check_status(status)?;
        let rows = unsafe { self.lib.take_string_array(blockers, blocker_count) };
        Ok(EslCompaction {
            status: EslStatus::from_raw(raw_status),
            remapped,
            next_form_id,
            blockers: rows.iter().filter_map(|row| parse_blocker_row(row)).collect(),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn esl_status_codes_follow_the_header_enum() {
        assert_eq!(EslStatus::from_raw(0), EslStatus::Compacted);
        assert_eq!(EslStatus::from_raw(1), EslStatus::AlreadyCompatible);
        assert_eq!(EslStatus::from_raw(2), EslStatus::CapacityExceeded);
        assert_eq!(EslStatus::from_raw(3), EslStatus::BlockedNestedRecords);
        assert_eq!(EslStatus::from_raw(4), EslStatus::RekeyFailed);
        assert_eq!(EslStatus::from_raw(9), EslStatus::Unknown(9));
    }

    #[test]
    fn blocker_rows_split_key_signature_and_nested_flag() {
        let blocker = parse_blocker_row("000800:A.esp\tCELL\t1").unwrap();
        assert_eq!(blocker.form_key, "000800:A.esp");
        assert_eq!(blocker.signature, "CELL");
        assert!(blocker.nested);
        assert!(!parse_blocker_row("000800:A.esp\tREFR\t0").unwrap().nested);
        assert!(parse_blocker_row("").is_none());
    }

    #[test]
    fn diff_rows_split_the_six_tab_columns() {
        let row = parse_diff_row("000800:A.esp\tchanged\tWEAP\t1\t0\tDATA,FULL").unwrap();
        assert_eq!(row.change, "changed");
        assert_eq!(row.signature, "WEAP");
        assert!(row.header_changed);
        assert!(!row.placement_changed);
        assert_eq!(row.subrecords, vec!["DATA", "FULL"]);
        let bare = parse_diff_row("000801:A.esp\tadded\tSTAT\t0\t0\t").unwrap();
        assert!(bare.subrecords.is_empty());
        assert!(parse_diff_row("").is_none());
    }
}
