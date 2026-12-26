use std::ffi::{c_char, CStr, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::localization::StringsSnapshot;
use crate::localization_raw::RadicleStrings;
use crate::raw::RadicleEnv;
use crate::{try_load_sym, EnvHandle, RadicleLibrary};

#[repr(C)]
pub struct RadicleRecord {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleFormKey {
    pub plugin: *const c_char,
    pub local_id: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleNameKind {
    Absent = 0,
    Inline = 1,
    StringId = 2,
    Malformed = 3,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleRecordInfo {
    pub owner_plugin: *const c_char,
    pub local_id: u32,
    pub signature: [c_char; 5],
    pub plugin_index: usize,
    pub record_flags: u32,
    pub deleted: i32,
    pub editor_id: *const c_char,
    pub name_kind: RadicleNameKind,
    pub name_text: *const c_char,
    pub name_string_id: u32,
    pub model_path: *const c_char,
    pub has_bounds: i32,
    pub bounds_min: [i16; 3],
    pub bounds_max: [i16; 3],
}

impl Default for RadicleRecordInfo {
    fn default() -> Self {
        Self {
            owner_plugin: ptr::null(),
            local_id: 0,
            signature: [0; 5],
            plugin_index: 0,
            record_flags: 0,
            deleted: 0,
            editor_id: ptr::null(),
            name_kind: RadicleNameKind::Absent,
            name_text: ptr::null(),
            name_string_id: 0,
            model_path: ptr::null(),
            has_bounds: 0,
            bounds_min: [0; 3],
            bounds_max: [0; 3],
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleReferenceHit {
    pub record: RadicleFormKey,
    pub plugin_index: usize,
    pub subrecord: [c_char; 5],
    pub offset: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleRecordSearch {
    pub text: *const c_char,
    pub form_id: *const c_char,
    pub signatures: *const *const c_char,
    pub signature_count: usize,
    pub editor_id: *const c_char,
    pub editor_id_pattern: *const c_char,
    pub display_name: *const c_char,
    pub field_value: *const c_char,
    pub conflict_category_mask: u32,
    pub limit: usize,
}

pub type FnEnvSearchRecords = unsafe extern "C" fn(
    env: *const RadicleEnv,
    query: *const RadicleRecordSearch,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
    out_truncated: *mut i32,
) -> i32;

pub(crate) type FnEnvSearchRecordsWithStrings = unsafe extern "C" fn(
    env: *const RadicleEnv,
    query: *const RadicleRecordSearch,
    strings: *const RadicleStrings,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
    out_truncated: *mut i32,
) -> i32;

pub type FnEnvRecordJson = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin: *const c_char,
    form_key: *const c_char,
    include_raw: i32,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub type FnEnvClassifyConflicts = unsafe extern "C" fn(
    env: *const RadicleEnv,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub type FnSchemaTablesJson = unsafe extern "C" fn(out_json: *mut *const c_char) -> i32;

pub type FnEnvWinner = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_record: *mut *const RadicleRecord,
) -> i32;

pub type FnEnvVersions = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;

pub type FnFreeRecordArray = unsafe extern "C" fn(records: *mut *const RadicleRecord);

pub type FnEnvFindPlugin = unsafe extern "C" fn(
    env: *const RadicleEnv,
    filename: *const c_char,
    out_index: *mut usize,
) -> i32;

pub type FnEnvFindEditorId = unsafe extern "C" fn(
    env: *const RadicleEnv,
    editor_id: *const c_char,
    signature: *const c_char,
    out_record: *mut *const RadicleRecord,
) -> i32;

pub type FnEnvReferencedBy = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_hits: *mut *mut RadicleReferenceHit,
    out_count: *mut usize,
) -> i32;

pub type FnEnvReferencesFrom = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_hits: *mut *mut RadicleReferenceHit,
    out_count: *mut usize,
) -> i32;

pub type FnFreeReferenceHits = unsafe extern "C" fn(hits: *mut RadicleReferenceHit);

pub type FnRecordGetInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleRecordInfo,
) -> i32;

pub(crate) struct RecordsFns {
    pub search_records: Option<FnEnvSearchRecords>,
    pub search_records_with_strings: Option<FnEnvSearchRecordsWithStrings>,
    pub filter_records: Option<crate::records_filter::FnEnvFilterRecords>,
    pub record_json: Option<FnEnvRecordJson>,
    pub classify_conflicts: Option<FnEnvClassifyConflicts>,
    pub schema_tables_json: Option<FnSchemaTablesJson>,
    pub env_winner: Option<FnEnvWinner>,
    pub env_versions: Option<FnEnvVersions>,
    pub free_record_array: Option<FnFreeRecordArray>,
    pub env_find_plugin: Option<FnEnvFindPlugin>,
    pub env_find_editor_id: Option<FnEnvFindEditorId>,
    pub env_referenced_by: Option<FnEnvReferencedBy>,
    pub env_references_from: Option<FnEnvReferencesFrom>,
    pub free_reference_hits: Option<FnFreeReferenceHits>,
    pub record_get_info: Option<FnRecordGetInfo>,
}

impl RecordsFns {
    pub(crate) unsafe fn load(library: &Library) -> Self {
        Self {
            search_records: try_load_sym(library, "radicle_env_search_records"),
            search_records_with_strings: try_load_sym(library, "radicle_env_search_records_with_strings"),
            filter_records: try_load_sym(library, "radicle_env_filter_records"),
            record_json: try_load_sym(library, "radicle_env_record_json"),
            classify_conflicts: try_load_sym(library, "radicle_env_classify_conflicts"),
            schema_tables_json: try_load_sym(library, "radicle_schema_tables_json"),
            env_winner: try_load_sym(library, "radicle_env_winner"),
            env_versions: try_load_sym(library, "radicle_env_versions"),
            free_record_array: try_load_sym(library, "radicle_free_record_array"),
            env_find_plugin: try_load_sym(library, "radicle_env_find_plugin"),
            env_find_editor_id: try_load_sym(library, "radicle_env_find_editor_id"),
            env_referenced_by: try_load_sym(library, "radicle_env_referenced_by"),
            env_references_from: try_load_sym(library, "radicle_env_references_from"),
            free_reference_hits: try_load_sym(library, "radicle_free_reference_hits"),
            record_get_info: try_load_sym(library, "radicle_record_get_info"),
        }
    }

    pub(crate) fn has_any(&self) -> bool {
        self.search_records.is_some()
            || self.record_json.is_some()
            || self.classify_conflicts.is_some()
            || self.schema_tables_json.is_some()
            || self.env_winner.is_some()
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct RecordSearchQuery {
    pub text: Option<String>,
    pub form_id: Option<String>,
    pub signatures: Vec<String>,
    pub editor_id: Option<String>,
    pub editor_id_pattern: Option<String>,
    pub display_name: Option<String>,
    pub field_value: Option<String>,
    pub conflict_category_mask: u32,
    pub limit: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordSearchHit {
    pub form_key: String,
    pub signature: String,
    pub plugin_index: usize,
    pub editor_id: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordSearchResult {
    pub hits: Vec<RecordSearchHit>,
    pub truncated: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordInfo {
    pub owner_plugin: String,
    pub local_id: u32,
    pub signature: String,
    pub plugin_index: usize,
    pub record_flags: u32,
    pub deleted: bool,
    pub editor_id: Option<String>,
    pub name_kind: RadicleNameKind,
    pub name_text: Option<String>,
    pub name_string_id: u32,
    pub model_path: Option<String>,
    pub has_bounds: bool,
    pub bounds_min: [i16; 3],
    pub bounds_max: [i16; 3],
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReferenceHit {
    pub plugin: String,
    pub local_id: u32,
    pub plugin_index: usize,
    pub subrecord: String,
    pub offset: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ConflictRow {
    pub record: String,
    pub level: String,
    pub path: String,
    pub category: String,
    pub roles: Vec<String>,
}

unsafe fn cstr_opt(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    Some(CStr::from_ptr(ptr).to_string_lossy().into_owned())
}

fn fixed_sig_to_string(buf: &[c_char; 5]) -> String {
    let bytes: Vec<u8> = buf
        .iter()
        .take_while(|&&c| c != 0)
        .map(|&c| c as u8)
        .collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

pub fn parse_search_row(row: &str) -> Option<RecordSearchHit> {
    let mut parts = row.splitn(4, '\t');
    let form_key = parts.next()?.trim().to_string();
    if form_key.is_empty() {
        return None;
    }
    let signature = parts.next().unwrap_or("").trim().to_string();
    let plugin_index = parts
        .next()
        .unwrap_or("0")
        .trim()
        .parse::<usize>()
        .unwrap_or(0);
    let editor_id = parts.next().unwrap_or("").trim().to_string();
    Some(RecordSearchHit {
        form_key,
        signature,
        plugin_index,
        editor_id,
    })
}

pub fn parse_conflict_row(row: &str) -> Option<ConflictRow> {
    let mut parts = row.splitn(5, '\t');
    let record = parts.next()?.trim().to_string();
    if record.is_empty() {
        return None;
    }
    let level = parts.next().unwrap_or("").trim().to_string();
    let path = parts.next().unwrap_or("").trim().to_string();
    let category = parts.next().unwrap_or("").trim().to_string();
    let roles_raw = parts.next().unwrap_or("").trim();
    let roles = if roles_raw.is_empty() {
        Vec::new()
    } else {
        roles_raw
            .split(',')
            .map(|item| item.trim().to_string())
            .collect()
    };
    Some(ConflictRow {
        record,
        level,
        path,
        category,
        roles,
    })
}

fn opt_cstring(value: Option<&str>) -> Result<Option<CString>> {
    match value {
        Some(s) if !s.is_empty() => Ok(Some(CString::new(s)?)),
        _ => Ok(None),
    }
}

impl RadicleLibrary {
    pub fn supports_records(&self) -> bool {
        self.inner.records.has_any()
    }

    pub fn schema_tables_json(&self) -> Result<String> {
        let func = self
            .inner
            .records
            .schema_tables_json
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_schema_tables_json",
            })?;
        let mut out_json: *const c_char = ptr::null();
        let status = unsafe { func(&mut out_json) };
        self.check_status(status)?;
        Ok(unsafe { cstr_opt(out_json) }.unwrap_or_else(|| "{}".to_string()))
    }
}

impl EnvHandle {
    pub fn search_records(&self, query: &RecordSearchQuery) -> Result<RecordSearchResult> {
        let func = self
            .lib
            .inner
            .records
            .search_records
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_search_records",
            })?;
        let search = crate::records_filter::RawSearch::new(query)?;

        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let mut out_truncated: i32 = 0;
        let status = unsafe {
            func(
                self.raw,
                &search.raw,
                &mut out_strings,
                &mut out_count,
                &mut out_truncated,
            )
        };
        self.lib.check_status(status)?;
        let rows = unsafe { self.lib.take_string_array(out_strings, out_count) };
        let hits = rows.iter().filter_map(|r| parse_search_row(r)).collect();
        Ok(RecordSearchResult {
            hits,
            truncated: out_truncated != 0,
        })
    }

    /// Like `search_records`, with localized names read from `strings`, which must come from this environment.
    pub fn search_records_with_strings(
        &self,
        query: &RecordSearchQuery,
        strings: &StringsSnapshot,
    ) -> Result<RecordSearchResult> {
        let func = self
            .lib
            .inner
            .records
            .search_records_with_strings
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_search_records_with_strings",
            })?;
        let search = crate::records_filter::RawSearch::new(query)?;

        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let mut out_truncated: i32 = 0;
        let status = unsafe {
            func(
                self.raw,
                &search.raw,
                strings.as_ptr(),
                &mut out_strings,
                &mut out_count,
                &mut out_truncated,
            )
        };
        self.lib.check_status(status)?;
        let rows = unsafe { self.lib.take_string_array(out_strings, out_count) };
        let hits = rows.iter().filter_map(|r| parse_search_row(r)).collect();
        Ok(RecordSearchResult {
            hits,
            truncated: out_truncated != 0,
        })
    }

    pub fn record_json(&self, plugin: &str, form_key: &str, include_raw: bool) -> Result<String> {
        let func = self
            .lib
            .inner
            .records
            .record_json
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_record_json",
            })?;
        let c_plugin = CString::new(plugin)?;
        let c_key = CString::new(form_key)?;
        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            func(
                self.raw,
                c_plugin.as_ptr(),
                c_key.as_ptr(),
                i32::from(include_raw),
                &mut out_strings,
                &mut out_count,
            )
        };
        self.lib.check_status(status)?;
        let items = unsafe { self.lib.take_string_array(out_strings, out_count) };
        Ok(items.into_iter().next().unwrap_or_else(|| "{}".to_string()))
    }

    pub fn classify_conflicts(&self) -> Result<Vec<ConflictRow>> {
        let func = self
            .lib
            .inner
            .records
            .classify_conflicts
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_classify_conflicts",
            })?;
        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(self.raw, &mut out_strings, &mut out_count) };
        self.lib.check_status(status)?;
        let rows = unsafe { self.lib.take_string_array(out_strings, out_count) };
        Ok(rows.iter().filter_map(|r| parse_conflict_row(r)).collect())
    }

    pub(crate) fn read_record_info(&self, record: *const RadicleRecord) -> Result<RecordInfo> {
        let get_info = self
            .lib
            .inner
            .records
            .record_get_info
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_record_get_info",
            })?;
        let mut raw_info = RadicleRecordInfo::default();
        let status = unsafe { get_info(self.raw, record, &mut raw_info) };
        self.lib.check_status(status)?;
        Ok(RecordInfo {
            owner_plugin: unsafe { cstr_opt(raw_info.owner_plugin) }.unwrap_or_default(),
            local_id: raw_info.local_id,
            signature: fixed_sig_to_string(&raw_info.signature),
            plugin_index: raw_info.plugin_index,
            record_flags: raw_info.record_flags,
            deleted: raw_info.deleted != 0,
            editor_id: unsafe { cstr_opt(raw_info.editor_id) },
            name_kind: raw_info.name_kind,
            name_text: unsafe { cstr_opt(raw_info.name_text) },
            name_string_id: raw_info.name_string_id,
            model_path: unsafe { cstr_opt(raw_info.model_path) },
            has_bounds: raw_info.has_bounds != 0,
            bounds_min: raw_info.bounds_min,
            bounds_max: raw_info.bounds_max,
        })
    }

    pub(crate) fn winner_record(&self, plugin: &str, local_id: u32) -> Result<*const RadicleRecord> {
        let winner_fn = self
            .lib
            .inner
            .records
            .env_winner
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_winner",
            })?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut record: *const RadicleRecord = ptr::null();
        let status = unsafe { winner_fn(self.raw, key, &mut record) };
        self.lib.check_status(status)?;
        Ok(record)
    }

    pub fn winner_info(&self, plugin: &str, local_id: u32) -> Result<RecordInfo> {
        self.read_record_info(self.winner_record(plugin, local_id)?)
    }

    pub fn record_info_in_plugin(
        &self,
        owner_plugin: &str,
        local_id: u32,
        version_plugin: &str,
    ) -> Result<RecordInfo> {
        let find_plugin =
            self.lib
                .inner
                .records
                .env_find_plugin
                .ok_or(RadicleError::UnsupportedCapability {
                    capability: "radicle_env_find_plugin",
                })?;
        let versions_fn =
            self.lib
                .inner
                .records
                .env_versions
                .ok_or(RadicleError::UnsupportedCapability {
                    capability: "radicle_env_versions",
                })?;
        let free_arr =
            self.lib
                .inner
                .records
                .free_record_array
                .ok_or(RadicleError::UnsupportedCapability {
                    capability: "radicle_free_record_array",
                })?;

        let c_version = CString::new(version_plugin)?;
        let mut target_index: usize = 0;
        let find_status = unsafe { find_plugin(self.raw, c_version.as_ptr(), &mut target_index) };
        self.lib.check_status(find_status)?;

        let c_owner = CString::new(owner_plugin)?;
        let key = RadicleFormKey {
            plugin: c_owner.as_ptr(),
            local_id,
        };
        let mut out_records: *mut *const RadicleRecord = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { versions_fn(self.raw, key, &mut out_records, &mut out_count) };
        self.lib.check_status(status)?;

        let mut matched: Option<RecordInfo> = None;
        let mut read_err: Option<RadicleError> = None;
        if !out_records.is_null() && out_count > 0 {
            let slice = unsafe { std::slice::from_raw_parts(out_records, out_count) };
            for &rec in slice {
                match self.read_record_info(rec) {
                    Ok(info) if info.plugin_index == target_index => {
                        matched = Some(info);
                        break;
                    }
                    Ok(_) => {}
                    Err(err) => {
                        read_err = Some(err);
                        break;
                    }
                }
            }
        }
        if !out_records.is_null() {
            unsafe { free_arr(out_records) };
        }
        if let Some(err) = read_err {
            return Err(err);
        }
        matched.ok_or_else(|| RadicleError::Api {
            status: crate::raw::RadicleStatus::NotFound,
            detail: format!("record not present in plugin '{version_plugin}'"),
        })
    }

    pub fn find_editor_id_info(
        &self,
        editor_id: &str,
        signature: Option<&str>,
    ) -> Result<RecordInfo> {
        let find_fn = self
            .lib
            .inner
            .records
            .env_find_editor_id
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_find_editor_id",
            })?;
        let c_edid = CString::new(editor_id)?;
        let c_sig = opt_cstring(signature)?;
        let sig_ptr = c_sig.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut record: *const RadicleRecord = ptr::null();
        let status = unsafe { find_fn(self.raw, c_edid.as_ptr(), sig_ptr, &mut record) };
        self.lib.check_status(status)?;
        self.read_record_info(record)
    }

    unsafe fn take_reference_hits(
        &self,
        ptr: *mut RadicleReferenceHit,
        count: usize,
        free_fn: FnFreeReferenceHits,
    ) -> Vec<ReferenceHit> {
        if ptr.is_null() || count == 0 {
            if !ptr.is_null() {
                free_fn(ptr);
            }
            return Vec::new();
        }
        let slice = std::slice::from_raw_parts(ptr, count);
        let mut out = Vec::with_capacity(count);
        for hit in slice {
            out.push(ReferenceHit {
                plugin: cstr_opt(hit.record.plugin).unwrap_or_default(),
                local_id: hit.record.local_id,
                plugin_index: hit.plugin_index,
                subrecord: fixed_sig_to_string(&hit.subrecord),
                offset: hit.offset,
            });
        }
        free_fn(ptr);
        out
    }

    pub fn referenced_by(&self, plugin: &str, local_id: u32) -> Result<Vec<ReferenceHit>> {
        let func = self
            .lib
            .inner
            .records
            .env_referenced_by
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_referenced_by",
            })?;
        let free_fn = self
            .lib
            .inner
            .records
            .free_reference_hits
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_free_reference_hits",
            })?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut out_hits: *mut RadicleReferenceHit = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(self.raw, key, &mut out_hits, &mut out_count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.take_reference_hits(out_hits, out_count, free_fn) })
    }

    pub fn references_from(&self, plugin: &str, local_id: u32) -> Result<Vec<ReferenceHit>> {
        let func = self
            .lib
            .inner
            .records
            .env_references_from
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_references_from",
            })?;
        let free_fn = self
            .lib
            .inner
            .records
            .free_reference_hits
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_free_reference_hits",
            })?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut out_hits: *mut RadicleReferenceHit = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { func(self.raw, key, &mut out_hits, &mut out_count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.take_reference_hits(out_hits, out_count, free_fn) })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_search_rows_cleanly() {
        let key = format!("{:06X}:SampleMaster.esm", 42u32);
        let row = format!("{key}\tWEAP\t0\tSampleWeapon");
        let hit = parse_search_row(&row).unwrap();
        assert_eq!(hit.form_key, key);
        assert_eq!(hit.signature, "WEAP");
        assert_eq!(hit.plugin_index, 0);
        assert_eq!(hit.editor_id, "SampleWeapon");
        assert!(parse_search_row("").is_none());
    }

    #[test]
    fn parses_conflict_rows_cleanly() {
        let key = format!("{:06X}:SampleMaster.esm", 42u32);
        let raw = format!("{key}\tfield\tDATA.damage\tconflict\tmaster,loser,winner");
        let row = parse_conflict_row(&raw).unwrap();
        assert_eq!(row.record, key);
        assert_eq!(row.level, "field");
        assert_eq!(row.path, "DATA.damage");
        assert_eq!(row.category, "conflict");
        assert_eq!(row.roles, vec!["master", "loser", "winner"]);
        assert!(parse_conflict_row("").is_none());
    }

    #[test]
    fn fixed_sig_reads_until_nul() {
        let buf = [b'W' as c_char, b'E' as c_char, b'A' as c_char, b'P' as c_char, 0];
        assert_eq!(fixed_sig_to_string(&buf), "WEAP");
    }
}
