use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::raw::RadicleEnv;
use crate::records::{parse_search_row, RadicleRecordSearch, RecordSearchQuery, RecordSearchResult};
use crate::EnvHandle;

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleRecordFilter {
    pub search: RadicleRecordSearch,
    pub conflict_roles: *const *const c_char,
    pub conflict_role_count: usize,
    pub plugins: *const *const c_char,
    pub plugin_count: usize,
    pub base_signatures: *const *const c_char,
    pub base_signature_count: usize,
    pub offset: usize,
    pub text_is_regex: i32,
    pub deleted: i32,
    pub itm: i32,
    pub persistent: i32,
    pub initially_disabled: i32,
    pub visible_when_distant: i32,
    pub injected: i32,
}

pub type FnEnvFilterRecords = unsafe extern "C" fn(
    env: *const RadicleEnv,
    filter: *const RadicleRecordFilter,
    strings: *const std::ffi::c_void,
    out_strings: *mut *mut *mut c_char,
    out_count: *mut usize,
    out_truncated: *mut i32,
) -> i32;

/// Criteria the plain record search has no field for.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct RecordFilter {
    pub query: RecordSearchQuery,
    pub conflict_roles: Vec<String>,
    pub plugins: Vec<String>,
    pub base_signatures: Vec<String>,
    pub offset: usize,
    pub text_is_regex: bool,
    pub deleted: bool,
    pub itm: bool,
    pub persistent: bool,
    pub initially_disabled: bool,
    pub visible_when_distant: bool,
    pub injected: bool,
}

/// A C string array; `pointers` borrows `_owned`, whose heap buffers do not move with the struct.
pub(crate) struct CStrings {
    _owned: Vec<CString>,
    pointers: Vec<*const c_char>,
}

impl CStrings {
    fn new(values: &[String]) -> Result<Self> {
        let owned: Vec<CString> = values
            .iter()
            .map(|s| s.trim())
            .filter(|s| !s.is_empty())
            .map(|s| CString::new(s).map_err(RadicleError::from))
            .collect::<Result<_>>()?;
        let pointers = owned.iter().map(|s| s.as_ptr()).collect();
        Ok(Self { _owned: owned, pointers })
    }

    fn as_ptr(&self) -> *const *const c_char {
        if self.pointers.is_empty() {
            ptr::null()
        } else {
            self.pointers.as_ptr()
        }
    }

    fn len(&self) -> usize {
        self.pointers.len()
    }
}

/// `raw` borrows the other fields.
pub(crate) struct RawSearch {
    pub(crate) raw: RadicleRecordSearch,
    _text: [Option<CString>; 6],
    _signatures: CStrings,
}

impl RawSearch {
    pub(crate) fn new(query: &RecordSearchQuery) -> Result<Self> {
        let owned = |value: &Option<String>| -> Result<Option<CString>> {
            match value.as_deref() {
                Some(s) if !s.is_empty() => Ok(Some(CString::new(s)?)),
                _ => Ok(None),
            }
        };
        let text = [
            owned(&query.text)?,
            owned(&query.form_id)?,
            owned(&query.editor_id)?,
            owned(&query.editor_id_pattern)?,
            owned(&query.display_name)?,
            owned(&query.field_value)?,
        ];
        let signatures = CStrings::new(&query.signatures)?;
        let pointer = |s: &Option<CString>| s.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let raw = RadicleRecordSearch {
            text: pointer(&text[0]),
            form_id: pointer(&text[1]),
            signatures: signatures.as_ptr(),
            signature_count: signatures.len(),
            editor_id: pointer(&text[2]),
            editor_id_pattern: pointer(&text[3]),
            display_name: pointer(&text[4]),
            field_value: pointer(&text[5]),
            conflict_category_mask: query.conflict_category_mask,
            limit: query.limit,
        };
        Ok(Self { raw, _text: text, _signatures: signatures })
    }
}

impl EnvHandle {
    pub fn filter_records(&self, filter: &RecordFilter) -> Result<RecordSearchResult> {
        let func = self
            .lib
            .inner
            .records
            .filter_records
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_filter_records",
            })?;
        let search = RawSearch::new(&filter.query)?;
        let roles = CStrings::new(&filter.conflict_roles)?;
        let plugins = CStrings::new(&filter.plugins)?;
        let bases = CStrings::new(&filter.base_signatures)?;
        let raw = RadicleRecordFilter {
            search: search.raw,
            conflict_roles: roles.as_ptr(),
            conflict_role_count: roles.len(),
            plugins: plugins.as_ptr(),
            plugin_count: plugins.len(),
            base_signatures: bases.as_ptr(),
            base_signature_count: bases.len(),
            offset: filter.offset,
            text_is_regex: i32::from(filter.text_is_regex),
            deleted: i32::from(filter.deleted),
            itm: i32::from(filter.itm),
            persistent: i32::from(filter.persistent),
            initially_disabled: i32::from(filter.initially_disabled),
            visible_when_distant: i32::from(filter.visible_when_distant),
            injected: i32::from(filter.injected),
        };
        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let mut out_truncated: i32 = 0;
        let status = unsafe {
            func(self.raw, &raw, ptr::null(), &mut out_strings, &mut out_count, &mut out_truncated)
        };
        self.lib.check_status(status)?;
        let rows = unsafe { self.lib.take_string_array(out_strings, out_count) };
        Ok(RecordSearchResult {
            hits: rows.iter().filter_map(|r| parse_search_row(r)).collect(),
            truncated: out_truncated != 0,
        })
    }
}
