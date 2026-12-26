use std::ffi::{c_char, CStr, CString};
use std::ptr;

use libloading::Library;

use crate::env_nav_raw::*;
use crate::error::{RadicleError, Result};
use crate::records::{RadicleFormKey, RadicleRecord, RecordInfo};
use crate::{try_load_sym, EnvHandle, RadicleLibrary};

pub(crate) struct EnvNavFns {
    plugin_records: Option<FnEnvPluginRecords>,
    topic_children: Option<FnRecordTopicChildren>,
    get_container: Option<FnRecordGetContainer>,
    plugin_master: Option<FnEnvPluginMaster>,
    schema_signatures: Option<FnSchemaRecordSignatures>,
    schema_signatures_free: Option<FnSchemaRecordSignaturesFree>,
}

impl EnvNavFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                plugin_records: try_load_sym(library, "radicle_env_plugin_records"),
                topic_children: try_load_sym(library, "radicle_record_topic_children"),
                get_container: try_load_sym(library, "radicle_record_get_container"),
                plugin_master: try_load_sym(library, "radicle_env_plugin_master"),
                schema_signatures: try_load_sym(library, "radicle_schema_record_signatures"),
                schema_signatures_free: try_load_sym(
                    library,
                    "radicle_schema_record_signatures_free",
                ),
            }
        }
    }
}

fn unsupported(capability: &'static str) -> RadicleError {
    RadicleError::UnsupportedCapability { capability }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordContainer {
    pub group_type: i32,
    pub worldspace: Option<(String, u32)>,
    pub cell: Option<(String, u32)>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PluginMaster {
    pub filename: String,
    pub resolved: bool,
}

unsafe fn key_opt(key: &RadicleFormKey) -> Option<(String, u32)> {
    if key.plugin.is_null() {
        return None;
    }
    Some((
        CStr::from_ptr(key.plugin).to_string_lossy().into_owned(),
        key.local_id,
    ))
}

impl EnvHandle {
    fn read_record_array(
        &self,
        func: impl FnOnce(*mut *mut *const RadicleRecord, *mut usize) -> i32,
    ) -> Result<Vec<RecordInfo>> {
        let free = self
            .lib
            .inner
            .records
            .free_record_array
            .ok_or(unsupported("radicle_free_record_array"))?;
        let mut out: *mut *const RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = func(&mut out, &mut count);
        self.lib.check_status(status)?;
        let result = if out.is_null() || count == 0 {
            Ok(Vec::new())
        } else {
            unsafe { std::slice::from_raw_parts(out, count) }
                .iter()
                .map(|&record| self.read_record_info(record))
                .collect()
        };
        if !out.is_null() {
            unsafe { free(out) };
        }
        result
    }

    pub fn plugin_records(&self, plugin_index: usize) -> Result<Vec<RecordInfo>> {
        let func = self
            .lib
            .inner
            .env_nav
            .plugin_records
            .ok_or(unsupported("radicle_env_plugin_records"))?;
        self.read_record_array(|out, count| unsafe { func(self.raw, plugin_index, out, count) })
    }

    pub fn record_versions(&self, plugin: &str, local_id: u32) -> Result<Vec<RecordInfo>> {
        let func = self
            .lib
            .inner
            .records
            .env_versions
            .ok_or(unsupported("radicle_env_versions"))?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        self.read_record_array(|out, count| unsafe { func(self.raw, key, out, count) })
    }

    pub fn record_container(&self, plugin: &str, local_id: u32) -> Result<RecordContainer> {
        let func = self
            .lib
            .inner
            .env_nav
            .get_container
            .ok_or(unsupported("radicle_record_get_container"))?;
        let record = self.winner_record(plugin, local_id)?;
        let mut group_type: i32 = 0;
        let mut worldspace = RadicleFormKey {
            plugin: ptr::null(),
            local_id: 0,
        };
        let mut cell = worldspace;
        let status =
            unsafe { func(self.raw, record, &mut group_type, &mut worldspace, &mut cell) };
        self.lib.check_status(status)?;
        Ok(RecordContainer {
            group_type,
            worldspace: unsafe { key_opt(&worldspace) },
            cell: unsafe { key_opt(&cell) },
        })
    }

    pub fn topic_children(&self, plugin: &str, local_id: u32) -> Result<Vec<RecordInfo>> {
        let func = self
            .lib
            .inner
            .env_nav
            .topic_children
            .ok_or(unsupported("radicle_record_topic_children"))?;
        let record = self.winner_record(plugin, local_id)?;
        self.read_record_array(|out, count| unsafe { func(self.raw, record, out, count) })
    }

    pub fn plugin_master(&self, plugin_index: usize, master_index: usize) -> Result<PluginMaster> {
        let func = self
            .lib
            .inner
            .env_nav
            .plugin_master
            .ok_or(unsupported("radicle_env_plugin_master"))?;
        let mut filename: *const c_char = ptr::null();
        let mut resolved: i32 = 0;
        let status =
            unsafe { func(self.raw, plugin_index, master_index, &mut filename, &mut resolved) };
        self.lib.check_status(status)?;
        let filename = if filename.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(filename) }.to_string_lossy().into_owned()
        };
        Ok(PluginMaster {
            filename,
            resolved: resolved != 0,
        })
    }
}

impl RadicleLibrary {
    pub fn schema_record_signatures(&self) -> Result<Vec<String>> {
        let nav = &self.inner.env_nav;
        let func = nav
            .schema_signatures
            .ok_or(unsupported("radicle_schema_record_signatures"))?;
        let free = nav
            .schema_signatures_free
            .ok_or(unsupported("radicle_schema_record_signatures_free"))?;
        let mut out: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { func(&mut out, &mut count) };
        self.check_status(status)?;
        let mut rows = Vec::with_capacity(count);
        if !out.is_null() {
            for item in unsafe { std::slice::from_raw_parts(out, count) } {
                if !item.is_null() {
                    rows.push(unsafe { CStr::from_ptr(*item) }.to_string_lossy().into_owned());
                }
            }
            unsafe { free(out) };
        }
        Ok(rows)
    }
}
