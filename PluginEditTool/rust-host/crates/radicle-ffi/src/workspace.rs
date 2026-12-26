use std::ffi::{c_char, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::raw::{RadiclePlugin, RadicleStatus};
use crate::workspace_raw::{
    FnHistoryCount, FnHistoryCreate, FnHistoryDestroy, FnHistoryRecord, FnHistoryRedo,
    FnHistoryRevision, FnHistoryUndo, FnPluginApplyRecordJson, FnPluginCleanUnusedMasters,
    FnPluginMakeEmpty, FnPluginSetRecordField, RadicleEditHistory, RadicleFormKey,
};
use crate::{try_load_sym, PluginHandle, RadicleLibrary};

pub(crate) struct WorkspaceFns {
    history_create: Option<FnHistoryCreate>,
    history_destroy: Option<FnHistoryDestroy>,
    history_record: Option<FnHistoryRecord>,
    history_undo: Option<FnHistoryUndo>,
    history_redo: Option<FnHistoryRedo>,
    history_undo_count: Option<FnHistoryCount>,
    history_redo_count: Option<FnHistoryCount>,
    history_revision: Option<FnHistoryRevision>,
    plugin_apply_record_json: Option<FnPluginApplyRecordJson>,
    plugin_set_record_field: Option<FnPluginSetRecordField>,
    plugin_set_record_field_create: Option<FnPluginSetRecordField>,
    plugin_make_empty: Option<FnPluginMakeEmpty>,
    plugin_clean_unused_masters: Option<FnPluginCleanUnusedMasters>,
}

impl WorkspaceFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                history_create: try_load_sym(library, "radicle_plugin_history_create"),
                history_destroy: try_load_sym(library, "radicle_plugin_history_destroy"),
                history_record: try_load_sym(library, "radicle_plugin_history_record"),
                history_undo: try_load_sym(library, "radicle_plugin_history_undo"),
                history_redo: try_load_sym(library, "radicle_plugin_history_redo"),
                history_undo_count: try_load_sym(library, "radicle_plugin_history_undo_count"),
                history_redo_count: try_load_sym(library, "radicle_plugin_history_redo_count"),
                history_revision: try_load_sym(library, "radicle_plugin_history_revision"),
                plugin_apply_record_json: try_load_sym(library, "radicle_plugin_apply_record_json"),
                plugin_set_record_field: try_load_sym(library, "radicle_plugin_set_record_field"),
                plugin_set_record_field_create: try_load_sym(library, "radicle_plugin_set_record_field_create"),
                plugin_make_empty: try_load_sym(library, "radicle_plugin_make_empty"),
                plugin_clean_unused_masters: try_load_sym(
                    library,
                    "radicle_plugin_clean_unused_masters",
                ),
            }
        }
    }

    pub(crate) fn supports_history(&self) -> bool {
        self.history_create.is_some()
            && self.history_destroy.is_some()
            && self.history_record.is_some()
            && self.history_undo.is_some()
            && self.history_redo.is_some()
            && self.history_undo_count.is_some()
            && self.history_redo_count.is_some()
            && self.history_revision.is_some()
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CleanMastersStatus {
    Cleaned,
    NothingUnused,
    IncompleteUsage,
    Unknown(i32),
}

impl CleanMastersStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Cleaned,
            1 => Self::NothingUnused,
            2 => Self::IncompleteUsage,
            other => Self::Unknown(other),
        }
    }

    pub fn as_str(self) -> &'static str {
        match self {
            Self::Cleaned => "cleaned",
            Self::NothingUnused => "nothing_unused",
            Self::IncompleteUsage => "incomplete_usage",
            Self::Unknown(_) => "unknown",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CleanMastersResult {
    pub status: CleanMastersStatus,
    pub removed: Vec<String>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct FormKeyRef<'a> {
    pub plugin: &'a str,
    pub local_id: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ApplyRecordJsonResult {
    pub results: Vec<String>,
}

pub struct EditHistoryHandle {
    lib: RadicleLibrary,
    raw: *mut RadicleEditHistory,
}

unsafe impl Send for EditHistoryHandle {}

impl EditHistoryHandle {
    pub fn record(&mut self, before: &PluginHandle) -> Result<()> {
        let f = self
            .lib
            .inner
            .workspace
            .history_record
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_record",
            })?;
        let status = unsafe { f(self.raw, before.raw) };
        self.lib.check_status(status)
    }

    pub fn undo(&mut self, patch: &mut PluginHandle) -> Result<()> {
        let f = self
            .lib
            .inner
            .workspace
            .history_undo
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_undo",
            })?;
        let status = unsafe { f(self.raw, patch.raw) };
        self.lib.check_status(status)
    }

    pub fn redo(&mut self, patch: &mut PluginHandle) -> Result<()> {
        let f = self
            .lib
            .inner
            .workspace
            .history_redo
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_redo",
            })?;
        let status = unsafe { f(self.raw, patch.raw) };
        self.lib.check_status(status)
    }

    pub fn undo_count(&self) -> Result<usize> {
        let f = self
            .lib
            .inner
            .workspace
            .history_undo_count
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_undo_count",
            })?;
        let mut count: usize = 0;
        let status = unsafe { f(self.raw, &mut count) };
        self.lib.check_status(status)?;
        Ok(count)
    }

    pub fn redo_count(&self) -> Result<usize> {
        let f = self
            .lib
            .inner
            .workspace
            .history_redo_count
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_redo_count",
            })?;
        let mut count: usize = 0;
        let status = unsafe { f(self.raw, &mut count) };
        self.lib.check_status(status)?;
        Ok(count)
    }

    pub fn revision(&self) -> Result<u64> {
        let f = self
            .lib
            .inner
            .workspace
            .history_revision
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_revision",
            })?;
        let mut rev: u64 = 0;
        let status = unsafe { f(self.raw, &mut rev) };
        self.lib.check_status(status)?;
        Ok(rev)
    }
}

impl Drop for EditHistoryHandle {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Some(destroy) = self.lib.inner.workspace.history_destroy {
                unsafe { destroy(self.raw) };
            }
            self.raw = ptr::null_mut();
        }
    }
}

impl RadicleLibrary {
    pub fn supports_workspace_edit(&self) -> bool {
        let ws = &self.inner.workspace;
        ws.supports_history() && ws.plugin_apply_record_json.is_some()
    }

    pub fn create_edit_history(&self) -> Result<EditHistoryHandle> {
        let create = self
            .inner
            .workspace
            .history_create
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_create",
            })?;
        if self.inner.workspace.history_destroy.is_none() {
            return Err(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_history_destroy",
            });
        }
        let mut raw: *mut RadicleEditHistory = ptr::null_mut();
        let status = unsafe { create(&mut raw) };
        self.check_status(status)?;
        if raw.is_null() {
            return Err(RadicleError::Api {
                status: RadicleStatus::InternalError,
                detail: "radicle_plugin_history_create returned null handle".to_string(),
            });
        }
        Ok(EditHistoryHandle {
            lib: self.clone(),
            raw,
        })
    }

    pub fn make_empty_plugin(&self, filename: &str) -> Result<PluginHandle> {
        let f = self
            .inner
            .workspace
            .plugin_make_empty
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_make_empty",
            })?;
        let c_name = CString::new(filename)?;
        let mut raw: *mut RadiclePlugin = ptr::null_mut();
        let status = unsafe { f(c_name.as_ptr(), &mut raw) };
        self.check_status(status)?;
        if raw.is_null() {
            return Err(RadicleError::Api {
                status: RadicleStatus::InternalError,
                detail: "radicle_plugin_make_empty returned null plugin handle".to_string(),
            });
        }
        Ok(PluginHandle {
            lib: self.clone(),
            raw,
        })
    }
}

impl PluginHandle {
    pub fn apply_record_json(
        &mut self,
        owner_plugin: &str,
        local_id: u32,
        json_utf8: &str,
        options: u32,
    ) -> Result<ApplyRecordJsonResult> {
        let f = self
            .lib
            .inner
            .workspace
            .plugin_apply_record_json
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_apply_record_json",
            })?;
        let c_owner = CString::new(owner_plugin)?;
        let c_json = CString::new(json_utf8)?;
        let key = RadicleFormKey {
            plugin: c_owner.as_ptr(),
            local_id,
        };
        let mut out_results: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            f(
                self.raw,
                key,
                c_json.as_ptr(),
                options,
                &mut out_results,
                &mut out_count,
            )
        };
        let rows = unsafe { self.lib.take_string_array(out_results, out_count) };
        if let Err(err) = self.lib.check_status(status) {
            if !rows.is_empty() {
                return Err(RadicleError::Api {
                    status: RadicleStatus::from_raw(status),
                    detail: format!("{err} (field results: {})", rows.join("; ")),
                });
            }
            return Err(err);
        }
        Ok(ApplyRecordJsonResult { results: rows })
    }

    pub fn set_record_field(
        &mut self,
        form_key: FormKeyRef<'_>,
        path: &str,
        index: usize,
        text: &str,
    ) -> Result<()> {
        let workspace = &self.lib.inner.workspace;
        let f = workspace
            .plugin_set_record_field_create
            .or(workspace.plugin_set_record_field)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_set_record_field",
            })?;
        let c_owner = CString::new(form_key.plugin)?;
        let c_path = CString::new(path)?;
        let c_text = CString::new(text)?;
        let key = RadicleFormKey {
            plugin: c_owner.as_ptr(),
            local_id: form_key.local_id,
        };
        let status = unsafe { f(self.raw, key, c_path.as_ptr(), index, c_text.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn clean_unused_masters(&mut self) -> Result<CleanMastersResult> {
        let f = self
            .lib
            .inner
            .workspace
            .plugin_clean_unused_masters
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_plugin_clean_unused_masters",
            })?;
        let mut raw_status: i32 = 0;
        let mut out_removed: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe { f(self.raw, &mut raw_status, &mut out_removed, &mut out_count) };
        let removed = unsafe { self.lib.take_string_array(out_removed, out_count) };
        self.lib.check_status(status)?;
        Ok(CleanMastersResult {
            status: CleanMastersStatus::from_raw(raw_status),
            removed,
        })
    }
}
