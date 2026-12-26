use std::path::{Path, PathBuf};

use radicle_ffi::plugin_edit::{DeleteStatus, FlagsStatus, FurnitureMarker, ListKind};
use radicle_ffi::{EnvHandle, PluginHandle};
use serde_json::{json, Value};

use crate::plugin_save_guard::{refuse_game_data_write, refuse_official_plugin};
use crate::records_target::parse_local_id;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_session::{normalize_session_key, parse_form_key};
use crate::workspace_target::WorkspaceTarget;

fn usize_arg(args: &[Value], index: usize) -> Option<usize> {
    args.get(index)
        .and_then(Value::as_u64)
        .and_then(|v| usize::try_from(v).ok())
}

fn index_arg_or_zero(args: &[Value], index: usize) -> Result<usize, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(0),
        Some(_) => usize_arg(args, index)
            .ok_or_else(|| RpcError::new("InvalidArgument", "Index must be a non-negative integer")),
    }
}

fn typed_string_arg(args: &[Value], index: usize, what: &str) -> Result<String, RpcError> {
    args.get(index)
        .and_then(Value::as_str)
        .map(str::to_string)
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("{what} must be a string")))
}

fn typed_bool_arg(args: &[Value], index: usize, what: &str) -> Result<bool, RpcError> {
    args.get(index)
        .and_then(Value::as_bool)
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("{what} must be a boolean")))
}

pub(crate) fn require(value: &str, kind: &str, what: &str) -> Result<(), RpcError> {
    if value.trim().is_empty() {
        return Err(RpcError::new(kind, format!("{what} is empty")));
    }
    Ok(())
}

pub(crate) fn format_key(plugin: &str, local_id: u32) -> Value {
    Value::String(format!("{local_id:06X}:{plugin}"))
}

fn marker_float(row: &Value, key: &str) -> Result<f32, String> {
    let Some(value) = row.get(key) else { return Ok(0.0) };
    let number = value.as_f64().map(|v| v as f32).filter(|v| v.is_finite());
    number.ok_or_else(|| format!("{key} must be a finite number"))
}

fn marker_from_json(row: &Value) -> Result<FurnitureMarker, String> {
    if !row.is_object() {
        return Err("every marker must be an object".into());
    }
    let enabled = match row.get("enabled") {
        None => true,
        Some(value) => value.as_bool().ok_or("enabled must be a boolean")?,
    };
    let entry_types = match row.get("entryTypes") {
        None => u8::MAX,
        Some(value) => value
            .as_u64()
            .and_then(|v| u8::try_from(v).ok())
            .ok_or("entryTypes must be an integer from 0 to 255")?,
    };
    let offsets_rotation = [
        marker_float(row, "offsetX")?,
        marker_float(row, "offsetY")?,
        marker_float(row, "offsetZ")?,
        marker_float(row, "rotationZ")?,
    ];
    Ok(FurnitureMarker { enabled, offsets_rotation, entry_types })
}

// Constraint: a missing or blank argument means one default marker; an empty array removes every marker.
fn furniture_markers(argument: Option<&Value>) -> Result<Vec<FurnitureMarker>, RpcError> {
    let invalid = |message: String| RpcError::new("InvalidFurnitureMarkers", message);
    let parsed = match argument {
        None | Some(Value::Null) => json!([{}]),
        Some(Value::String(text)) if text.trim().is_empty() => json!([{}]),
        Some(Value::String(text)) => serde_json::from_str(text).map_err(|e| invalid(e.to_string()))?,
        Some(other) => other.clone(),
    };
    let rows = parsed.as_array().ok_or_else(|| invalid("markers must be a JSON array".into()))?;
    rows.iter().map(|row| marker_from_json(row).map_err(invalid)).collect()
}

fn editor_id_from_payload(payload: &Value) -> Option<String> {
    let object = match payload {
        Value::String(text) => serde_json::from_str::<Value>(text).ok()?,
        other => other.clone(),
    };
    ["editorId", "EditorID", "editorID", "EditorId"]
        .iter()
        .find_map(|key| object.get(*key).and_then(Value::as_str))
        .map(str::to_string)
}

pub(crate) use crate::master_link::{add_master, write_link};

pub(crate) type OpResult = Option<Result<Value, RpcError>>;

impl WorkspaceTarget {
    pub(crate) fn invoke_record_op(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        self.lifecycle_op(method, args)
            .or_else(|| self.copy_op(method, args))
            .or_else(|| self.list_op(method, args))
            .or_else(|| self.field_op(method, args))
            .or_else(|| self.element_op(method, args))
            .unwrap_or_else(|| self.invoke_plugin_op(method, args))
    }

    fn lifecycle_op(&self, method: &str, args: &[Value]) -> OpResult {
        Some(match method {
            "CreateRecord" => self.create_record(args),
            "DeleteRecord" => self.delete_record(args),
            "RenumberRecord" => self.renumber_record(args),
            "RenumberFormId" => self.renumber_form_id(args),
            "ClosePlugin" => self.close_plugin(args),
            _ => return None,
        })
    }

    fn list_op(&self, method: &str, args: &[Value]) -> OpResult {
        Some(match method {
            "InsertFormLinkListElement" => self.insert_list_element(args, ListKind::FormLink),
            "RemoveFormLinkListElement" => self.remove_list_element(args, ListKind::FormLink),
            "AddListItem" => self.add_list_item(args),
            "AddSubrecord" => self.add_subrecord(args),
            "RemoveSubrecord" => self.remove_subrecord(args),
            _ => return None,
        })
    }

    fn field_op(&self, method: &str, args: &[Value]) -> OpResult {
        Some(match method {
            "SetRecordString" => self.set_record_string(args),
            "SetRecordEditorId" => self.set_record_editor_id(args),
            "SetRecordFormLink" => self.set_record_formlink(args),
            "SetRecordFlag" => self.set_record_flag(args),
            "SetRecordFlags" => self.set_record_flags(args),
            "SetFurnitureMarkers" => self.set_furniture_markers(args),
            "GetRecordFlag" => self.get_record_flag(args),
            "GetEditStamp" => self.get_edit_stamp(args),
            _ => return None,
        })
    }

    pub(crate) fn resolve_plugin_path(&self, name_or_path: &str) -> Result<PathBuf, RpcError> {
        let trimmed = name_or_path.trim();
        require(trimmed, "PluginMissing", "Plugin name")?;
        if trimmed.contains(['/', '\\']) {
            return self.validate_path_in_roots(trimmed);
        }
        let from_env = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            guard
                .plugins
                .iter()
                .find(|info| info.filename.eq_ignore_ascii_case(trimmed))
                .map(|info| info.path.clone())
        };
        if let Some(path) = from_env {
            return self.validate_path_in_roots(&path);
        }
        let open: Vec<PathBuf> = self
            .sessions
            .lock()
            .expect("workspace sessions lock poisoned")
            .values()
            .filter(|session| {
                Self::plugin_filename(&session.canonical_path).eq_ignore_ascii_case(trimmed)
            })
            .map(|session| session.canonical_path.clone())
            .collect();
        // Constraint: the sessions lock is released above because the guard locks env_state.
        match open.as_slice() {
            [path] => self.validate_path_in_roots(&path.to_string_lossy()),
            [] => Err(RpcError::new("PluginNotLoaded", format!("Plugin is not loaded: {trimmed}"))),
            _ => Err(RpcError::new(
                "AmbiguousPlugin",
                format!("More than one open plugin is named {trimmed}; pass the full path"),
            )),
        }
    }

    /// Read before the edit: env_state is locked before sessions, never after.
    pub(crate) fn link_master(&self, plugin_arg: &str, owner: &str) -> Option<String> {
        let name = Path::new(plugin_arg.trim()).file_name()?.to_str()?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let at = |wanted: &str| guard.plugins.iter().position(|p| p.filename.eq_ignore_ascii_case(wanted));
        let owner_at = at(owner)?;
        // Constraint: a master loads before the plugin that declares it, which also rules out the plugin itself.
        if at(name).is_some_and(|own| own <= owner_at) {
            return None;
        }
        Some(guard.plugins[owner_at].filename.clone())
    }

    /// `edit_plugin` for a link write, which may add the target's master.
    // Constraint: the path is resolved before env_state is locked, and the guard is held over the edit.
    pub(crate) fn edit_link(
        &self,
        plugin_arg: &str,
        err_kind: &str,
        may_add_master: bool,
        mutate: impl FnOnce(&mut PluginHandle, Option<&EnvHandle>) -> Result<(), String>,
    ) -> Result<Value, RpcError> {
        let path = self.resolve_plugin_path(plugin_arg)?;
        let lib = self.require_library()?;
        let data_dirs = self.game_data_dirs();
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let merged = if may_add_master && guard.env.is_some() {
            self.session_load_order(lib, &guard, &Self::plugin_filename(&path), false).ok().flatten()
        } else {
            None
        };
        let env = merged.as_ref().or(guard.env.as_ref());
        let (_, status) = self.edit_plugin_at_in(&data_dirs, &path, err_kind, |plugin| {
            mutate(plugin, env)?;
            Ok(((), true))
        })?;
        Ok(status)
    }

    pub(crate) fn plugin_filename(path: &Path) -> String {
        path.file_name()
            .and_then(|name| name.to_str())
            .unwrap_or_default()
            .to_string()
    }

    pub(crate) fn edit_plugin<T>(
        &self,
        plugin_arg: &str,
        err_kind: &str,
        mutate: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<(T, Value), RpcError> {
        let path = self.resolve_plugin_path(plugin_arg)?;
        self.edit_plugin_at(&path, err_kind, mutate)
    }

    pub(crate) fn preflight_plugin_edit(
        &self,
        path: &Path,
        err_kind: &str,
    ) -> Result<(&radicle_ffi::RadicleLibrary, String), RpcError> {
        self.preflight_plugin_change(path, err_kind, false)
    }

    /// Every plugin edit and save passes here; `allow_override` lifts only the game Data refusal.
    // Constraint: reads env_state, so call it before locking env_state or sessions.
    pub(crate) fn preflight_plugin_change(
        &self,
        path: &Path,
        err_kind: &str,
        allow_override: bool,
    ) -> Result<(&radicle_ffi::RadicleLibrary, String), RpcError> {
        let data_dirs = if allow_override { Vec::new() } else { self.game_data_dirs() };
        self.preflight_plugin_edit_in(&data_dirs, path, err_kind)
    }

    pub(crate) fn preflight_plugin_edit_in(
        &self,
        data_dirs: &[PathBuf],
        path: &Path,
        err_kind: &str,
    ) -> Result<(&radicle_ffi::RadicleLibrary, String), RpcError> {
        let filename = Self::plugin_filename(path);
        let lib = self.require_library()?;
        if !lib.supports_workspace_edit() {
            return Err(RpcError::new(
                "HistoryUnavailable",
                "Radicle edit history is not available; refusing to edit without undo support",
            ));
        }
        refuse_official_plugin(lib, &filename, err_kind)?;
        refuse_game_data_write(path, data_dirs)?;
        Ok((lib, filename))
    }

    pub(crate) fn edit_plugin_at<T>(
        &self,
        path: &Path,
        err_kind: &str,
        mutate: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<(T, Value), RpcError> {
        self.edit_plugin_at_in(&self.game_data_dirs(), path, err_kind, mutate)
    }

    // Constraint: a caller holding env_state reads `data_dirs` before taking that lock.
    pub(crate) fn edit_plugin_at_in<T>(
        &self,
        data_dirs: &[PathBuf],
        path: &Path,
        err_kind: &str,
        mutate: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<(T, Value), RpcError> {
        self.edit_plugin_stamped(data_dirs, path, err_kind, "", false, mutate)
    }

    pub(crate) fn edit_cell_plugin_at<T>(
        &self,
        path: &Path,
        err_kind: &str,
        mutate: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<(T, Value), RpcError> {
        self.edit_plugin_stamped(&self.game_data_dirs(), path, err_kind, "", true, mutate)
    }

    // Constraint: the stamp check and the write share one sessions lock; an empty stamp skips the check.
    fn edit_plugin_stamped<T>(
        &self,
        data_dirs: &[PathBuf],
        path: &Path,
        err_kind: &str,
        stamp: &str,
        cell_write: bool,
        mutate: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<(T, Value), RpcError> {
        let (lib, filename) = self.preflight_plugin_edit_in(data_dirs, path, err_kind)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.ensure_session_open(&mut sessions, path)?;
        if !stamp.is_empty() && stamp != session.edit_stamp() {
            return Err(RpcError::new(
                "PluginChanged",
                format!("{filename} changed after it was read; nothing was written"),
            ));
        }
        let value = session.run_transactional(lib, err_kind, mutate)?;
        session.cell_patch |= cell_write;
        let mut status = session.status_json()?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
            obj.insert("plugin".to_string(), Value::String(filename));
        }
        Ok((value, status))
    }

    fn create_record(&self, args: &[Value]) -> Result<Value, RpcError> {
        let signature = string_arg(args, 1).trim();
        if signature.len() != 4 {
            return Err(RpcError::new(
                "InvalidRecordSignature",
                "Record signature must contain exactly four characters",
            ));
        }
        let editor_id = args.get(2).and_then(editor_id_from_payload).unwrap_or_default();
        if signature.eq_ignore_ascii_case("CELL") {
            let payload = args.get(2).unwrap_or(&Value::Null);
            if let Some(reply) = self.exterior_cell_op(string_arg(args, 0), payload, &editor_id) {
                return reply;
            }
        }
        let (key, mut status) =
            self.edit_plugin(string_arg(args, 0), "RecordCreateFailed", |plugin| {
                let key = plugin
                    .create_record(signature, &editor_id)
                    .map_err(|e| e.to_string())?;
                Ok((key, true))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), format_key(&key.plugin, key.local_id));
            obj.insert("signature".to_string(), Value::String(signature.to_string()));
        }
        Ok(status)
    }

    fn delete_record(&self, args: &[Value]) -> Result<Value, RpcError> {
        let form_key = string_arg(args, 1).trim();
        require(form_key, "FormKeyMissing", "Record FormKey")?;
        let (local_id, owner) = parse_form_key(form_key)?;
        let (_, mut status) =
            self.edit_plugin(string_arg(args, 0), "RecordDeleteFailed", |plugin| {
                let outcome = plugin
                    .delete_local_record(&owner, local_id)
                    .map_err(|e| e.to_string())?;
                match outcome {
                    DeleteStatus::Deleted => Ok(((), true)),
                    DeleteStatus::RecordMissing => Err(format!("Record is not present: {form_key}")),
                    DeleteStatus::NotLocal => {
                        Err(format!("Only records owned by the target plugin can be deleted: {form_key}"))
                    }
                    DeleteStatus::Referenced => {
                        Err(format!("Record is still referenced: {form_key}"))
                    }
                    DeleteStatus::Unknown(code) => Err(format!("unknown delete status {code}")),
                }
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("deleted".to_string(), Value::String(form_key.to_string()));
        }
        Ok(status)
    }

    fn renumber_record(&self, args: &[Value]) -> Result<Value, RpcError> {
        let old_key = string_arg(args, 1).trim();
        let new_key = string_arg(args, 2).trim();
        if old_key.is_empty() || new_key.is_empty() {
            return Err(RpcError::new(
                "FormKeyMissing",
                "Old and new record FormKeys are required",
            ));
        }
        let (old_id, old_owner) = parse_form_key(old_key)?;
        let (new_id, new_owner) = parse_form_key(new_key)?;
        if !old_owner.eq_ignore_ascii_case(&new_owner) {
            return Err(RpcError::new(
                "RecordNotLocal",
                "Renumbering requires both FormKeys to be owned by the same plugin",
            ));
        }
        let (_, mut status) =
            self.edit_plugin(string_arg(args, 0), "RecordRenumberFailed", |plugin| {
                plugin
                    .renumber_record(&old_owner, old_id, new_id)
                    .map_err(|e| e.to_string())?;
                Ok(((), old_id != new_id))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), Value::String(new_key.to_string()));
        }
        Ok(status)
    }

    fn renumber_form_id(&self, args: &[Value]) -> Result<Value, RpcError> {
        let form_key = string_arg(args, 1).trim();
        require(form_key, "FormKeyMissing", "Record FormKey")?;
        let (local_id, owner) = parse_form_key(form_key)?;
        let new_id = parse_local_id(args.get(2).unwrap_or(&Value::Null))?;
        let repoint = args.get(3).and_then(Value::as_bool).unwrap_or(true);
        let (key, mut status) =
            self.edit_plugin(string_arg(args, 0), "RecordRenumberFailed", |plugin| {
                let key = plugin
                    .renumber_form_id(&owner, local_id, new_id, repoint)
                    .map_err(|e| e.to_string())?;
                let changed = key.local_id != local_id || !key.plugin.eq_ignore_ascii_case(&owner);
                Ok((key, changed))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), format_key(&key.plugin, key.local_id));
        }
        Ok(status)
    }

    fn insert_list_element(&self, args: &[Value], kind: ListKind) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "List path")?;
        let at = usize_arg(args, 3)
            .ok_or_else(|| RpcError::new("InvalidArgument", "A list index is required"))?;
        let (target_id, target_owner) = parse_form_key(string_arg(args, 4))?;
        let master = self.link_master(string_arg(args, 0), &target_owner);
        self.edit_link(string_arg(args, 0), "ListInsertFailed", master.is_some(), |plugin, env| {
            write_link(plugin, env, master.as_deref(), |plugin| {
                plugin.list_insert(kind, &owner, local_id, path, at, (&target_owner, target_id))
            })
        })
    }

    fn remove_list_element(&self, args: &[Value], kind: ListKind) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "List path")?;
        let at = usize_arg(args, 3)
            .ok_or_else(|| RpcError::new("InvalidArgument", "A list index is required"))?;
        let target = self.resolve_plugin_path(string_arg(args, 0))?;
        let stamp = string_arg(args, 4);
        let (_, status) = self.edit_plugin_stamped(&self.game_data_dirs(), &target, "ListRemoveFailed", stamp, false, |plugin| {
            plugin
                .list_remove(kind, &owner, local_id, path, at)
                .map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        Ok(status)
    }

    fn set_furniture_markers(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let markers = furniture_markers(args.get(2))?;
        let (_, status) = self.edit_plugin(string_arg(args, 0), "FurnitureMarkersWriteFailed", |plugin| {
            plugin
                .set_furniture_markers(&owner, local_id, &markers)
                .map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        Ok(status)
    }

    fn add_list_item(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "List path")?;
        let (target_id, target_owner) = parse_form_key(string_arg(args, 3))?;
        let master = self.link_master(string_arg(args, 0), &target_owner);
        self.edit_link(string_arg(args, 0), "ListInsertFailed", master.is_some(), |plugin, env| {
            let at = plugin
                .list_size(ListKind::Typed, &owner, local_id, path)
                .map_err(|e| e.to_string())?;
            write_link(plugin, env, master.as_deref(), |plugin| {
                plugin.list_insert(ListKind::Typed, &owner, local_id, path, at, (&target_owner, target_id))
            })
        })
    }

    fn set_record_string(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "Field path")?;
        let text = typed_string_arg(args, 3, "Text")?;
        let index = index_arg_or_zero(args, 4)?;
        let (_, status) =
            self.edit_plugin(string_arg(args, 0), "SetRecordStringFailed", |plugin| {
                plugin
                    .set_record_string(&owner, local_id, path, index, &text)
                    .map_err(|e| e.to_string())?;
                Ok(((), true))
            })?;
        Ok(status)
    }

    fn set_record_editor_id(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let editor_id = typed_string_arg(args, 2, "Editor ID")?;
        require(&editor_id, "InvalidArgument", "Editor ID")?;
        let (_, status) =
            self.edit_plugin(string_arg(args, 0), "SetRecordEditorIdFailed", |plugin| {
                plugin
                    .set_record_editor_id(&owner, local_id, &editor_id)
                    .map_err(|e| e.to_string())?;
                Ok(((), true))
            })?;
        Ok(status)
    }

    fn set_record_formlink(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "Field path")?;
        let target_text = string_arg(args, 3).trim();
        let target = if target_text.is_empty() {
            None
        } else {
            Some(parse_form_key(target_text)?)
        };
        let index = index_arg_or_zero(args, 4)?;
        let master = target
            .as_ref()
            .and_then(|(_, name)| self.link_master(string_arg(args, 0), name));
        self.edit_link(string_arg(args, 0), "SetRecordFormLinkFailed", master.is_some(), |plugin, env| {
            let target_ref = target.as_ref().map(|(id, name)| (name.as_str(), *id));
            write_link(plugin, env, master.as_deref(), |plugin| {
                plugin.set_record_formlink(&owner, local_id, path, index, target_ref)
            })
        })
    }

    fn set_record_flag(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "Flag path")?;
        let value = typed_bool_arg(args, 3, "Flag value")?;
        let (changed, mut status) =
            self.edit_plugin(string_arg(args, 0), "SetRecordFlagFailed", |plugin| {
                let changed = plugin
                    .set_record_flag(&owner, local_id, path, value)
                    .map_err(|e| e.to_string())?;
                Ok((changed, changed))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("changed".to_string(), Value::Bool(changed));
        }
        Ok(status)
    }

    fn set_record_flags(&self, args: &[Value]) -> Result<Value, RpcError> {
        let form_key = string_arg(args, 1).trim();
        let (local_id, owner) = parse_form_key(form_key)?;
        let flags = args
            .get(2)
            .and_then(Value::as_u64)
            .and_then(|v| u32::try_from(v).ok())
            .ok_or_else(|| RpcError::new("InvalidArgument", "A 32-bit flags word is required"))?;
        let target = self.resolve_plugin_path(string_arg(args, 0))?;
        let stamp = string_arg(args, 3);
        let (outcome, mut status) =
            self.edit_plugin_stamped(&self.game_data_dirs(), &target, "SetRecordFlagsFailed", stamp, false, |plugin| {
                let outcome = plugin
                    .set_record_flags(&owner, local_id, flags)
                    .map_err(|e| e.to_string())?;
                match outcome {
                    FlagsStatus::Changed | FlagsStatus::Unchanged => {
                        Ok((outcome, outcome == FlagsStatus::Changed))
                    }
                    FlagsStatus::RecordMissing => Err(format!("Record is not present: {form_key}")),
                    FlagsStatus::HeaderRecord => {
                        Err(format!("Header record flags cannot be changed: {form_key}"))
                    }
                    FlagsStatus::DeletedBit => {
                        Err(format!("Refusing to change the deleted flag: {form_key}"))
                    }
                    FlagsStatus::TargetCellMissing => {
                        Err(format!("Target cell is missing for record: {form_key}"))
                    }
                    FlagsStatus::Unknown(code) => Err(format!("unknown flags status {code}")),
                }
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("flagsStatus".to_string(), Value::String(format!("{outcome:?}")));
        }
        Ok(status)
    }

    fn get_record_flag(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let path = string_arg(args, 2).trim();
        require(path, "InvalidArgument", "Flag path")?;
        let resolved = self.resolve_plugin_path(string_arg(args, 0))?;
        let key = normalize_session_key(&resolved);
        let lib = self.require_library()?;
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let value = match sessions.get(&key) {
            Some(session) => session.plugin.get_record_flag(&owner, local_id, path),
            None => lib
                .read_plugin(&resolved)
                .and_then(|plugin| plugin.get_record_flag(&owner, local_id, path)),
        }
        .map_err(|e| RpcError::new("GetRecordFlagFailed", e.to_string()))?;
        Ok(json!({ "formKey": string_arg(args, 1).trim(), "path": path, "set": value }))
    }

    fn get_edit_stamp(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.resolve_plugin_path(string_arg(args, 0))?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        Ok(Value::from(self.ensure_session_open(&mut sessions, &path)?.edit_stamp()))
    }

    fn add_subrecord(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let signature = string_arg(args, 2).trim();
        require(signature, "InvalidArgument", "Subrecord signature")?;
        let (_, status) = self.edit_plugin(string_arg(args, 0), "AddSubrecordFailed", |plugin| {
            plugin
                .add_subrecord(&owner, local_id, signature)
                .map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        Ok(status)
    }

    fn remove_subrecord(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(string_arg(args, 1))?;
        let signature = string_arg(args, 2).trim();
        require(signature, "InvalidArgument", "Subrecord signature")?;
        let occurrence = index_arg_or_zero(args, 3)?;
        let (_, status) =
            self.edit_plugin(string_arg(args, 0), "RemoveSubrecordFailed", |plugin| {
                plugin
                    .remove_subrecord(&owner, local_id, signature, occurrence)
                    .map_err(|e| e.to_string())?;
                Ok(((), true))
            })?;
        Ok(status)
    }

    fn close_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.resolve_plugin_path(string_arg(args, 0))?;
        let discard = bool_arg(args, 1);
        let key = normalize_session_key(&path);
        let filename = Self::plugin_filename(&path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        for (_, other) in sessions.iter().filter(|(other_key, _)| **other_key != key) {
            let masters = other
                .plugin
                .masters()
                .map_err(|e| RpcError::new("ClosePluginFailed", e.to_string()))?;
            if masters.iter().any(|master| master.eq_ignore_ascii_case(&filename)) {
                return Err(RpcError::new(
                    "PluginIsMaster",
                    format!(
                        "{filename} is a master of loaded plugin {}; close that plugin first",
                        Self::plugin_filename(&other.canonical_path)
                    ),
                ));
            }
        }
        let dirty = sessions
            .get(&key)
            .is_some_and(|session| session.dirty_tracker.is_dirty());
        if dirty && !discard {
            return Err(RpcError::new(
                "PluginDirty",
                "Plugin has unsaved edits; save it or pass discard=true",
            ));
        }
        let has_unsaved_strings = sessions
            .get(&key)
            .is_some_and(|session| !session.unsaved_string_languages.is_empty());
        if has_unsaved_strings && !discard {
            return Err(RpcError::new(
                "UnsavedStringTables",
                "Plugin has unsaved staged string tables; save them with SaveStringTables, discard them with DiscardStringEdits, or pass discard=true",
            ));
        }
        let had_session = if discard {
            self.sessions.discard(&mut sessions, &key)?
        } else {
            sessions.remove(&key).is_some()
        };
        // Constraint: env_state is locked before sessions, so the sessions lock ends here.
        drop(sessions);
        let (hidden, listed) = self.hide_from_tree(&key, &filename);
        Ok(json!({
            "ok": true,
            "path": path.to_string_lossy(),
            "closed": had_session || hidden,
            "listed": listed,
        }))
    }

    /// Drops a load-order plugin from the Records tree unless a listed one needs it; answers (dropped, still listed).
    fn hide_from_tree(&self, key: &str, filename: &str) -> (bool, bool) {
        let mut saved = self.runtime.env_state.write().expect("env_state lock poisoned");
        let loaded = saved.plugins.iter().any(|p| normalize_session_key(Path::new(&p.path)) == key);
        if !loaded || saved.is_closed(filename) {
            return (false, false);
        }
        if listed_dependent(&saved, filename) {
            return (false, true);
        }
        saved.closed.insert(filename.to_ascii_lowercase());
        (true, false)
    }
}

fn listed_dependent(saved: &LoadedEnvironmentState, filename: &str) -> bool {
    let Some(env) = saved.env.as_ref() else {
        return false;
    };
    saved.plugins.iter().enumerate().any(|(index, info)| {
        !saved.is_closed(&info.filename)
            && (0..info.master_count).any(|master| {
                env.plugin_master(index, master)
                    .is_ok_and(|m| m.filename.eq_ignore_ascii_case(filename))
            })
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    fn key(local_id: u32, plugin: &str) -> Value {
        format_key(plugin, local_id)
    }

    fn target() -> WorkspaceTarget {
        WorkspaceTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn payload_editor_id_accepts_objects_and_json_strings() {
        assert_eq!(
            editor_id_from_payload(&json!({"editorId": "MyForm"})),
            Some("MyForm".to_string())
        );
        assert_eq!(
            editor_id_from_payload(&json!("{\"EditorID\":\"Quoted\"}")),
            Some("Quoted".to_string())
        );
        assert_eq!(editor_id_from_payload(&json!({})), None);
    }

    #[test]
    fn record_ops_validate_arguments_before_touching_radicle() {
        let target = target();
        let bad_sig = target
            .invoke("CreateRecord", &[json!("Mod.esp"), json!("WE"), json!({})])
            .unwrap_err();
        assert_eq!(bad_sig.kind, "InvalidRecordSignature");
        let missing_key = target
            .invoke("DeleteRecord", &[json!("Mod.esp"), json!("")])
            .unwrap_err();
        assert_eq!(missing_key.kind, "FormKeyMissing");
        let bad_key = target
            .invoke("DeleteRecord", &[json!("Mod.esp"), json!("zz")])
            .unwrap_err();
        assert_eq!(bad_key.kind, "InvalidFormKey");
        let cross_owner = target
            .invoke(
                "RenumberRecord",
                &[json!("Mod.esp"), key(0x800, "A.esp"), key(0x801, "B.esp")],
            )
            .unwrap_err();
        assert_eq!(cross_owner.kind, "RecordNotLocal");
    }

    #[test]
    fn typed_args_reject_wrong_types_and_bad_indexes() {
        assert_eq!(index_arg_or_zero(&[], 0).unwrap(), 0);
        assert_eq!(index_arg_or_zero(&[Value::Null], 0).unwrap(), 0);
        assert_eq!(index_arg_or_zero(&[json!(3)], 0).unwrap(), 3);
        assert_eq!(index_arg_or_zero(&[json!(-1)], 0).unwrap_err().kind, "InvalidArgument");
        assert_eq!(index_arg_or_zero(&[json!("1")], 0).unwrap_err().kind, "InvalidArgument");
        assert!(typed_bool_arg(&[json!("true")], 0, "Flag").is_err());
        assert!(typed_bool_arg(&[json!(true)], 0, "Flag").unwrap());
        assert!(typed_string_arg(&[json!(5)], 0, "Text").is_err());
        assert_eq!(typed_string_arg(&[json!("")], 0, "Text").unwrap(), "");
    }

    #[test]
    fn record_ops_without_a_loaded_plugin_report_plugin_not_loaded() {
        let target = target();
        let err = target
            .invoke("DeleteRecord", &[json!("Mod.esp"), key(0x800, "Mod.esp")])
            .unwrap_err();
        assert_eq!(err.kind, "PluginNotLoaded");
        let missing_plugin = target
            .invoke("DeleteRecord", &[json!(""), key(0x800, "Mod.esp")])
            .unwrap_err();
        assert_eq!(missing_plugin.kind, "PluginMissing");
        assert_eq!(target.invoke("NoSuchOp", &[]).unwrap_err().kind, "UnknownMethod");
    }
}

#[cfg(test)]
mod furniture_marker_tests {
    use super::*;

    #[test]
    fn marker_json_defaults_omitted_fields_and_refuses_bad_values() {
        let rows = furniture_markers(Some(&json!(r#"[{"offsetX":4,"enabled":false},{}]"#))).unwrap();
        assert_eq!(rows[0], FurnitureMarker { enabled: false, offsets_rotation: [4.0, 0.0, 0.0, 0.0], entry_types: 255 });
        assert!(rows[1].enabled);
        assert!(furniture_markers(Some(&json!("[]"))).unwrap().is_empty());
        assert_eq!(furniture_markers(Some(&json!(""))).unwrap().len(), 1);
        for bad in [r#"{}"#, r#"[1]"#, r#"[{"entryTypes":256}]"#, r#"[{"offsetZ":"1"}]"#, "["] {
            assert!(furniture_markers(Some(&json!(bad))).is_err(), "{bad}");
        }
    }
}
