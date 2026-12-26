use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

pub(crate) use crate::localization_raw::LocalizationFns;
use crate::localization_raw::{
    RadicleLocalFormKey, RadicleLocalizationResult, RadicleLocalizationTables, RadicleStrings,
};
use crate::{path_to_cstring, EnvHandle, PluginHandle, RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StringSource {
    Normal = 0,
    Dl = 1,
    Il = 2,
}

impl StringSource {
    pub const ALL: [StringSource; 3] = [Self::Normal, Self::Dl, Self::Il];

    pub fn kind(self) -> &'static str {
        match self {
            Self::Normal => "STRINGS",
            Self::Dl => "DLSTRINGS",
            Self::Il => "ILSTRINGS",
        }
    }

    pub fn from_kind(kind: &str) -> Option<Self> {
        Self::ALL
            .into_iter()
            .find(|s| s.kind().eq_ignore_ascii_case(kind.trim()))
    }
}

/// What copying string IDs inside one table did.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum StringCopy {
    Unchanged,
    Changed(Vec<u8>),
    /// The new ID already holds text although there is nothing to copy to it.
    UnrelatedText(u32),
    DifferentText(u32),
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct LocalizationOutcome {
    pub status: &'static str,
    pub converted: usize,
    pub empty_text: usize,
}

pub struct LocalizationTables {
    pub(crate) lib: RadicleLibrary,
    pub(crate) raw: *mut RadicleLocalizationTables,
}

unsafe impl Send for LocalizationTables {}

impl Drop for LocalizationTables {
    fn drop(&mut self) {
        if self.raw.is_null() {
            return;
        }
        if let Some(fns) = self.lib.inner.localization.as_ref() {
            unsafe { (fns.tables_destroy)(self.raw) };
        }
        self.raw = ptr::null_mut();
    }
}

impl LocalizationTables {
    pub fn write(&self, data_dir: &Path, plugin_file_name: &str, language: &str) -> Result<()> {
        let fns = self.lib.localization_fns()?;
        let c_dir = path_to_cstring(data_dir)?;
        let c_plugin = CString::new(plugin_file_name)?;
        let c_language = CString::new(language)?;
        self.lib.check_status(unsafe {
            (fns.tables_write)(
                self.raw,
                c_dir.as_ptr(),
                c_plugin.as_ptr(),
                c_language.as_ptr(),
            )
        })
    }
}

pub struct StringsSnapshot {
    lib: RadicleLibrary,
    raw: *mut RadicleStrings,
}

// Constraint: the tables are read-only after loading, so a cache may hand them to another thread.
unsafe impl Send for StringsSnapshot {}

impl Drop for StringsSnapshot {
    fn drop(&mut self) {
        if self.raw.is_null() {
            return;
        }
        if let Some(fns) = self.lib.inner.localization.as_ref() {
            unsafe { (fns.strings_destroy)(self.raw) };
        }
        self.raw = ptr::null_mut();
    }
}

impl StringsSnapshot {
    pub(crate) fn as_ptr(&self) -> *const RadicleStrings {
        self.raw
    }

    pub fn table_path(&self, plugin_index: usize, source: StringSource) -> Result<Option<String>> {
        let fns = self.lib.localization_fns()?;
        let mut path: *const c_char = ptr::null();
        let status = unsafe {
            (fns.strings_table_path)(self.raw, plugin_index, source as i32, &mut path)
        };
        if crate::RadicleStatus::from_raw(status) == crate::RadicleStatus::NotFound {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        Ok(if path.is_null() {
            None
        } else {
            Some(unsafe { CStr::from_ptr(path) }.to_string_lossy().into_owned())
        })
    }

    pub fn lookup(
        &self,
        plugin_index: usize,
        source: StringSource,
        string_id: u32,
    ) -> Result<Option<String>> {
        let bytes = self.lookup_bytes(plugin_index, source, string_id)?;
        Ok(bytes.map(|bytes| String::from_utf8_lossy(&bytes).into_owned()))
    }

    /// The table's bytes as stored, which need not be UTF-8.
    pub fn lookup_bytes(
        &self,
        plugin_index: usize,
        source: StringSource,
        string_id: u32,
    ) -> Result<Option<Vec<u8>>> {
        let fns = self.lib.localization_fns()?;
        let mut text: *const c_char = ptr::null();
        let mut size: usize = 0;
        let status = unsafe {
            (fns.strings_lookup)(
                self.raw,
                plugin_index,
                source as i32,
                string_id,
                &mut text,
                &mut size,
            )
        };
        if crate::RadicleStatus::from_raw(status) == crate::RadicleStatus::NotFound {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        if text.is_null() {
            return Ok(None);
        }
        let bytes = unsafe { std::slice::from_raw_parts(text.cast::<u8>(), size) };
        Ok(Some(bytes.to_vec()))
    }
}

fn localization_status(raw: i32) -> &'static str {
    match raw {
        0 => "converted",
        1 => "alreadyLocalized",
        2 => "notLocalized",
        3 => "unconvertibleField",
        4 => "unresolvedStringId",
        _ => "unknown",
    }
}

fn localized_value_status(raw: i32) -> &'static str {
    match raw {
        0 => "updated",
        1 => "unchanged",
        2 => "recordMissing",
        3 => "subrecordMissing",
        4 => "fieldNotLocalized",
        5 => "pluginNotLocalized",
        6 => "payloadNotAnId",
        7 => "emptyText",
        8 => "tableKindMismatch",
        _ => "unknown",
    }
}

impl RadicleLibrary {
    fn localization_fns(&self) -> Result<&LocalizationFns> {
        self.inner
            .localization
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_localization",
            })
    }

    pub fn localization_tables_create(&self) -> Result<LocalizationTables> {
        let fns = self.localization_fns()?;
        let mut raw: *mut RadicleLocalizationTables = ptr::null_mut();
        self.check_status(unsafe { (fns.tables_create)(&mut raw) })?;
        Ok(LocalizationTables {
            lib: self.clone(),
            raw,
        })
    }

    pub fn localization_tables_load(
        &self,
        data_dir: &Path,
        plugin_file_name: &str,
        language: &str,
    ) -> Result<LocalizationTables> {
        let fns = self.localization_fns()?;
        let c_dir = path_to_cstring(data_dir)?;
        let c_plugin = CString::new(plugin_file_name)?;
        let c_language = CString::new(language)?;
        let mut raw: *mut RadicleLocalizationTables = ptr::null_mut();
        self.check_status(unsafe {
            (fns.tables_load)(c_dir.as_ptr(), c_plugin.as_ptr(), c_language.as_ptr(), &mut raw)
        })?;
        Ok(LocalizationTables {
            lib: self.clone(),
            raw,
        })
    }

    pub fn strings_snapshot(
        &self,
        env: &EnvHandle,
        strings_dir: &Path,
        language: &str,
    ) -> Result<StringsSnapshot> {
        let fns = self.localization_fns()?;
        let c_dir = path_to_cstring(strings_dir)?;
        let c_language = CString::new(language)?;
        let mut raw: *mut RadicleStrings = ptr::null_mut();
        self.check_status(unsafe {
            (fns.strings_load)(
                env.raw,
                c_dir.as_ptr(),
                c_language.as_ptr(),
                ptr::null(),
                &mut raw,
            )
        })?;
        Ok(StringsSnapshot {
            lib: self.clone(),
            raw,
        })
    }

    /// Tables for every localized plugin of `env`, loose over the asset roots first, then from their archives.
    pub fn strings_snapshot_from_assets(
        &self,
        env: &EnvHandle,
        language: &str,
        assets: &crate::hkx::AssetStack,
    ) -> Result<StringsSnapshot> {
        let load = self.localization_fns()?.strings_load_from_assets.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_strings_load_from_assets",
        })?;
        let c_language = CString::new(language)?;
        let mut raw: *mut RadicleStrings = ptr::null_mut();
        self.check_status(unsafe {
            load(env.raw, c_language.as_ptr(), assets.as_ptr().cast(), &mut raw)
        })?;
        Ok(StringsSnapshot {
            lib: self.clone(),
            raw,
        })
    }

    pub fn string_table_entries_json(
        &self,
        path: &Path,
        source: StringSource,
        filter: Option<&str>,
        offset: usize,
        limit: usize,
    ) -> Result<String> {
        let fns = self.localization_fns()?;
        let entries_fn = fns.table_entries_json.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_string_table_entries_json",
        })?;
        let free_text = fns.free_text.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_free_text",
        })?;
        let c_path = path_to_cstring(path)?;
        let c_filter = filter.map(CString::new).transpose()?;
        let filter_ptr = c_filter.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe {
            entries_fn(c_path.as_ptr(), source as i32, filter_ptr, offset, limit, &mut out_json)
        })?;
        if out_json.is_null() {
            return Err(RadicleError::Api {
                status: crate::RadicleStatus::InternalError,
                detail: "radicle_string_table_entries_json returned NULL".to_string(),
            });
        }
        let text = unsafe { CStr::from_ptr(out_json) }.to_string_lossy().into_owned();
        unsafe { free_text(out_json) };
        Ok(text)
    }

    pub fn string_table_bytes_entries_json(
        &self,
        bytes: &[u8],
        source: StringSource,
        filter: Option<&str>,
        offset: usize,
        limit: usize,
    ) -> Result<String> {
        let fns = self.localization_fns()?;
        let entries_fn = fns
            .table_bytes_entries_json
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_string_table_bytes_entries_json",
            })?;
        let free_text = fns.free_text.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_free_text",
        })?;
        let c_filter = filter.map(CString::new).transpose()?;
        let filter_ptr = c_filter.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe {
            entries_fn(
                bytes.as_ptr(),
                bytes.len(),
                source as i32,
                filter_ptr,
                offset,
                limit,
                &mut out_json,
            )
        })?;
        if out_json.is_null() {
            return Err(RadicleError::Api {
                status: crate::RadicleStatus::InternalError,
                detail: "radicle_string_table_bytes_entries_json returned NULL".to_string(),
            });
        }
        let text = unsafe { CStr::from_ptr(out_json) }.to_string_lossy().into_owned();
        unsafe { free_text(out_json) };
        Ok(text)
    }
}

impl RadicleLibrary {
    /// The IDs of one table file's bytes, from any table whose offsets stay inside its data.
    pub fn string_table_ids(&self, bytes: &[u8], source: StringSource) -> Result<Vec<u32>> {
        let fns = self.localization_fns()?;
        let mut ids = vec![0u32; bytes.len() / 8];
        let mut count = 0usize;
        self.check_status(unsafe {
            (fns.table_bytes_ids)(
                bytes.as_ptr(),
                bytes.len(),
                source as i32,
                ids.as_mut_ptr(),
                ids.len(),
                &mut count,
            )
        })?;
        ids.truncate(count);
        Ok(ids)
    }

    /// Copies the text at each `(old, new)` pair's old ID to its new ID.
    pub fn string_table_copy_ids(
        &self,
        bytes: &[u8],
        source: StringSource,
        copies: &[(u32, u32)],
    ) -> Result<StringCopy> {
        let fns = self.localization_fns()?;
        let (old_ids, new_ids): (Vec<u32>, Vec<u32>) = copies.iter().copied().unzip();
        let (mut status, mut conflict_id) = (0i32, 0u32);
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        self.check_status(unsafe {
            (fns.table_bytes_copy_ids)(
                bytes.as_ptr(),
                bytes.len(),
                source as i32,
                old_ids.as_ptr(),
                new_ids.as_ptr(),
                copies.len(),
                &mut status,
                &mut conflict_id,
                &mut out,
                &mut size,
            )
        })?;
        match status {
            0 => Ok(StringCopy::Unchanged),
            1 => Ok(StringCopy::Changed(unsafe { self.take_bytes(out, size) })),
            2 => Ok(StringCopy::UnrelatedText(conflict_id)),
            3 => Ok(StringCopy::DifferentText(conflict_id)),
            other => Err(RadicleError::Api {
                status: crate::RadicleStatus::InternalError,
                detail: format!("radicle_string_table_bytes_copy_ids returned status {other}"),
            }),
        }
    }
}

impl PluginHandle {
    /// The string ID held by the `index`th `subrecord_signature` of a record, and the table it reads.
    pub fn localized_string_id(
        &self,
        plugin_name: &str,
        local_id: u32,
        subrecord_signature: &str,
        index: usize,
    ) -> Result<Option<(u32, StringSource)>> {
        let fns = self.lib.localization_fns()?;
        let c_plugin = CString::new(plugin_name)?;
        let c_sig = CString::new(subrecord_signature)?;
        let key = RadicleLocalFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let (mut found, mut id, mut source) = (0i32, 0u32, 0i32);
        self.lib.check_status(unsafe {
            (fns.localized_string_id)(
                self.raw,
                key,
                c_sig.as_ptr(),
                index,
                &mut found,
                &mut id,
                &mut source,
            )
        })?;
        let table = StringSource::ALL.into_iter().find(|s| *s as i32 == source);
        Ok(table.filter(|_| found != 0).map(|table| (id, table)))
    }

    pub fn localize(&mut self, tables: &mut LocalizationTables) -> Result<LocalizationOutcome> {
        let fns = self.lib.localization_fns()?;
        let mut result = RadicleLocalizationResult::default();
        self.lib
            .check_status(unsafe { (fns.localize)(self.raw, tables.raw, &mut result) })?;
        Ok(LocalizationOutcome {
            status: localization_status(result.status),
            converted: result.converted,
            empty_text: result.empty_text,
        })
    }

    pub fn delocalize(&mut self, tables: &mut LocalizationTables) -> Result<LocalizationOutcome> {
        let fns = self.lib.localization_fns()?;
        let mut result = RadicleLocalizationResult::default();
        self.lib
            .check_status(unsafe { (fns.delocalize)(self.raw, tables.raw, &mut result) })?;
        Ok(LocalizationOutcome {
            status: localization_status(result.status),
            converted: result.converted,
            empty_text: result.empty_text,
        })
    }

    pub fn set_localized_string(
        &mut self,
        plugin_name: &str,
        local_id: u32,
        subrecord_signature: &str,
        index: usize,
        text: &str,
        tables: &mut LocalizationTables,
    ) -> Result<&'static str> {
        let fns = self.lib.localization_fns()?;
        let c_plugin = CString::new(plugin_name)?;
        let c_sig = CString::new(subrecord_signature)?;
        let c_text = CString::new(text)?;
        let key = RadicleLocalFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut status: i32 = 0;
        self.lib.check_status(unsafe {
            (fns.set_localized_string)(
                self.raw,
                key,
                c_sig.as_ptr(),
                index,
                c_text.as_ptr(),
                tables.raw,
                &mut status,
            )
        })?;
        Ok(localized_value_status(status))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn string_source_kind_round_trips_case_insensitively() {
        for source in StringSource::ALL {
            assert_eq!(StringSource::from_kind(source.kind()), Some(source));
        }
        assert_eq!(StringSource::from_kind(" dlstrings "), Some(StringSource::Dl));
        assert_eq!(StringSource::from_kind("nope"), None);
    }

    #[test]
    #[ignore = "needs RADICLE_DLL_PATH"]
    fn string_table_entries_round_trip_with_live_dll() {
        let dll_path = std::env::var("RADICLE_DLL_PATH").expect("RADICLE_DLL_PATH is not set");
        let lib = RadicleLibrary::load(dll_path).expect("RADICLE_DLL_PATH must load");

        // Minimal valid .STRINGS binary fixture: 2 entries (id=1 "Alpha Blade", id=2 "Beta Helm").
        let data = b"Alpha Blade\0Beta Helm\0";
        let mut bytes = Vec::new();
        bytes.extend_from_slice(&2u32.to_le_bytes());
        bytes.extend_from_slice(&(data.len() as u32).to_le_bytes());
        bytes.extend_from_slice(&1u32.to_le_bytes());
        bytes.extend_from_slice(&0u32.to_le_bytes());
        bytes.extend_from_slice(&2u32.to_le_bytes());
        bytes.extend_from_slice(&12u32.to_le_bytes());
        bytes.extend_from_slice(data);

        let all = lib
            .string_table_bytes_entries_json(&bytes, StringSource::Normal, None, 0, 0)
            .expect("bytes enumeration should succeed");
        assert!(all.contains("\"total\":2") && all.contains("Alpha Blade") && all.contains("Beta Helm"));

        let filtered = lib
            .string_table_bytes_entries_json(&bytes, StringSource::Normal, Some("alpha"), 0, 1)
            .expect("filtered enumeration should succeed");
        assert!(filtered.contains("\"total\":1") && filtered.contains("\"returned\":1"));

        let tmp = std::env::temp_dir().join(format!("radicle_ffi_strings_test_{}.STRINGS", std::process::id()));
        std::fs::write(&tmp, &bytes).expect("write temp fixture");
        let from_file = lib.string_table_entries_json(&tmp, StringSource::Normal, None, 0, 0);
        let _ = std::fs::remove_file(&tmp);
        let from_file = from_file.expect("file enumeration should succeed");
        assert!(from_file.contains("\"total\":2"));

        let err = lib.string_table_bytes_entries_json(&[1, 0, 0, 0], StringSource::Normal, None, 0, 0);
        assert!(err.is_err(), "truncated .STRINGS input must return an error");
    }
}
