use std::collections::HashMap;

use radicle_ffi::plugin_ops::{EslCompaction, EslStatus};
use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};
use serde_json::{json, Value};

use crate::plugin_save_guard::plugin_bytes_info;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_target::WorkspaceTarget;

/// Header of an open edit session, which can differ from the loaded environment until saved.
pub(crate) struct StagedHeader {
    pub(crate) masters: Vec<String>,
    pub(crate) info: EnvPluginInfo,
    pub(crate) dirty: bool,
}

fn list_failed(cause: impl std::fmt::Display) -> RpcError {
    RpcError::new("ListMastersFailed", cause.to_string())
}

pub(crate) fn string_list_arg(args: &[Value], index: usize) -> Vec<String> {
    let clean = |items: Vec<String>| -> Vec<String> {
        items
            .into_iter()
            .map(|item| item.trim().to_string())
            .filter(|item| !item.is_empty())
            .collect()
    };
    match args.get(index) {
        Some(Value::Array(items)) => clean(
            items
                .iter()
                .filter_map(Value::as_str)
                .map(str::to_string)
                .collect(),
        ),
        Some(Value::String(text)) => match serde_json::from_str::<Vec<String>>(text) {
            Ok(items) => clean(items),
            Err(_) => clean(
                text.split([',', ';', '\n'])
                    .map(str::to_string)
                    .collect(),
            ),
        },
        _ => Vec::new(),
    }
}

fn required_bool(args: &[Value], index: usize, what: &str) -> Result<bool, RpcError> {
    args.get(index)
        .and_then(Value::as_bool)
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("{what} must be true or false")))
}

fn require_plugin(args: &[Value]) -> Result<&str, RpcError> {
    let plugin = string_arg(args, 0).trim();
    if plugin.is_empty() {
        return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
    }
    Ok(plugin)
}

fn merge_fields(mut status: Value, fields: Vec<(&str, Value)>) -> Value {
    if let Some(obj) = status.as_object_mut() {
        for (key, value) in fields {
            obj.insert(key.to_string(), value);
        }
    }
    status
}

pub(crate) fn master_descriptors(
    order: &[String],
    kinds: &HashMap<String, RadiclePluginKind>,
) -> Result<Vec<(String, RadiclePluginKind)>, RpcError> {
    order
        .iter()
        .map(|name| {
            kinds
                .get(&name.to_ascii_lowercase())
                .map(|kind| (name.clone(), *kind))
                .ok_or_else(|| {
                    RpcError::new(
                        "MasterNotLoaded",
                        format!("Master {name} is not in the loaded environment"),
                    )
                })
        })
        .collect()
}

pub(crate) fn esl_json(result: &EslCompaction) -> Value {
    let status = match result.status {
        EslStatus::Compacted => "compacted",
        EslStatus::AlreadyCompatible => "alreadyCompatible",
        EslStatus::CapacityExceeded => "capacityExceeded",
        EslStatus::BlockedNestedRecords => "blockedNestedRecords",
        EslStatus::RekeyFailed => "rekeyFailed",
        EslStatus::Unknown(_) => "unknown",
    };
    json!({
        "compactStatus": status,
        "compacted": result.status == EslStatus::Compacted,
        "remapped": result.remapped,
        "nextFormId": result.next_form_id,
        "blockers": result.blockers.iter().map(|blocker| json!({
            "formKey": blocker.form_key,
            "signature": blocker.signature,
            "nested": blocker.nested,
        })).collect::<Vec<_>>(),
    })
}

impl WorkspaceTarget {
    // Constraint: resolving the session key locks env_state, so never call this while holding it.
    pub(crate) fn staged_header(&self, plugin: &str) -> Result<Option<StagedHeader>, RpcError> {
        let key = self.session_lookup_key(plugin);
        let (masters, dirty, filename, bytes) = {
            let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            let Some(session) = sessions.get(&key) else {
                return Ok(None);
            };
            (
                session.plugin.masters().map_err(list_failed)?,
                session.dirty_tracker.is_dirty(),
                session.plugin_filename().to_string(),
                session.plugin.write_bytes().map_err(list_failed)?,
            )
        };
        let info = plugin_bytes_info(self.require_library()?, &filename, &bytes).map_err(list_failed)?;
        Ok(Some(StagedHeader { masters, info, dirty }))
    }

    pub(crate) fn invoke_plugin_op(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Reorder" => self.reorder_masters(args),
            "SortMasters" => self.sort_masters(args),
            "SetLight" => self.set_header_flag(args, "light", |plugin, on| plugin.set_light_flag(on)),
            "SetMaster" => self.set_header_flag(args, "master", |plugin, on| plugin.set_master_flag(on)),
            "SetLocalizedFlag" => {
                self.set_header_flag(args, "localized", |plugin, on| plugin.set_localized_flag(on))
            }
            "CompactToEsl" => self.compact_to_esl(args),
            "ResolveConflict" => self.resolve_conflict(args),
            _ => Err(RpcError::unknown_method("workspace", method)),
        }
    }

    fn set_header_flag(
        &self,
        args: &[Value],
        what: &str,
        apply: impl FnOnce(&mut radicle_ffi::PluginHandle, bool) -> radicle_ffi::Result<()>,
    ) -> Result<Value, RpcError> {
        let plugin = require_plugin(args)?;
        let on = required_bool(args, 1, what)?;
        let (_, status) = self.edit_plugin(plugin, "SetPluginFlagFailed", |handle| {
            apply(handle, on).map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        Ok(merge_fields(status, vec![(what, Value::Bool(on))]))
    }

    fn master_kinds(&self) -> Result<HashMap<String, RadiclePluginKind>, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        if guard.env.is_none() {
            return Err(RpcError::new(
                "PluginBackendUnavailable",
                "Load a game or plugins first.",
            ));
        }
        Ok(guard
            .plugins
            .iter()
            .map(|info| (info.filename.to_ascii_lowercase(), info.kind))
            .collect())
    }

    fn reorder_masters(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = require_plugin(args)?;
        let order = string_list_arg(args, 1);
        if order.is_empty() {
            return Err(RpcError::new("InvalidMasterOrder", "Master order is empty"));
        }
        let kinds = self.master_kinds()?;
        let descriptors = master_descriptors(&order, &kinds)?;
        let (_, status) = self.edit_plugin(plugin, "ReorderMastersFailed", |handle| {
            handle.remap_masters(&descriptors).map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        Ok(merge_fields(status, vec![("masters", json!(order))]))
    }

    fn sort_masters(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = require_plugin(args)?;
        let path = self.resolve_plugin_path(plugin)?;
        let (lib, filename) = self.preflight_plugin_edit(&path, "SortMastersFailed")?;
        // Constraint: env_state is locked before sessions, matching with_session.
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard
            .env
            .as_ref()
            .ok_or_else(|| RpcError::new("SortMastersFailed", "Load a game or plugins first."))?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.ensure_session_open(&mut sessions, &path)?;
        session.run_transactional(lib, "SortMastersFailed", |handle| {
            handle.sort_masters(env).map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        let mut status = session.status_json()?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
            obj.insert("plugin".to_string(), Value::String(filename));
        }
        Ok(status)
    }

    fn compact_to_esl(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = require_plugin(args)?;
        let (result, status) = self.edit_plugin(plugin, "CompactToEslFailed", |handle| {
            let before = handle.write_bytes().map_err(|e| e.to_string())?;
            let result = handle.compact_to_esl().map_err(|e| e.to_string())?;
            let changed = result.status == EslStatus::Compacted
                || (result.status == EslStatus::AlreadyCompatible
                    && handle.write_bytes().map_err(|e| e.to_string())? != before);
            Ok((result, changed))
        })?;
        let ok = matches!(
            result.status,
            EslStatus::Compacted | EslStatus::AlreadyCompatible
        );
        let mut merged = merge_fields(status, vec![("ok", Value::Bool(ok))]);
        if let (Some(target), Value::Object(extra)) = (merged.as_object_mut(), esl_json(&result)) {
            target.extend(extra);
        }
        Ok(merged)
    }

    fn resolve_conflict(&self, args: &[Value]) -> Result<Value, RpcError> {
        let form_key = string_arg(args, 0).trim();
        let winner = string_arg(args, 1).trim();
        let patch = string_arg(args, 2).trim();
        if form_key.is_empty() {
            return Err(RpcError::new("FormKeyMissing", "Record FormKey is empty"));
        }
        if winner.is_empty() {
            return Err(RpcError::new("SourcePluginMissing", "Winner plugin name is empty"));
        }
        if patch.is_empty() {
            return Err(RpcError::new("TargetPluginMissing", "Patch plugin name is empty"));
        }
        let forwarded = copy_as_override_args(winner, form_key, patch, args);
        self.invoke_record_op("CopyAsOverride", &forwarded)
    }
}

fn copy_as_override_args(winner: &str, form_key: &str, patch: &str, args: &[Value]) -> [Value; 5] {
    [
        json!(winner),
        json!(form_key),
        json!(patch),
        args.get(4).cloned().unwrap_or(Value::Bool(false)),
        args.get(3).cloned().unwrap_or(Value::Bool(false)),
    ]
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use radicle_ffi::plugin_ops::EslBlocker;
    use std::sync::{Arc, RwLock};

    fn target() -> WorkspaceTarget {
        WorkspaceTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn string_lists_accept_arrays_json_strings_and_separated_text() {
        let expect = vec!["A.esm".to_string(), "B.esp".to_string()];
        assert_eq!(string_list_arg(&[json!(["A.esm", " B.esp ", ""])], 0), expect);
        assert_eq!(string_list_arg(&[json!("[\"A.esm\",\"B.esp\"]")], 0), expect);
        assert_eq!(string_list_arg(&[json!("A.esm, B.esp\n")], 0), expect);
        assert!(string_list_arg(&[], 0).is_empty());
    }

    #[test]
    fn resolve_conflict_maps_its_allow_losing_and_overwrite_flags_into_copy_order() {
        let args = [json!("000800:A.esm"), json!("A.esm"), json!("P.esp"), json!(false), json!(true)];
        let forwarded = copy_as_override_args("A.esm", "000800:A.esm", "P.esp", &args);
        assert_eq!(forwarded[3], json!(true));
        assert_eq!(forwarded[4], json!(false));
    }

    #[test]
    fn master_descriptors_take_kinds_from_the_environment_and_reject_unknowns() {
        let kinds = HashMap::from([
            ("a.esm".to_string(), RadiclePluginKind::Full),
            ("b.esl".to_string(), RadiclePluginKind::Light),
        ]);
        let ok = master_descriptors(&["B.esl".to_string(), "A.esm".to_string()], &kinds).unwrap();
        assert_eq!(ok[0], ("B.esl".to_string(), RadiclePluginKind::Light));
        assert_eq!(ok[1], ("A.esm".to_string(), RadiclePluginKind::Full));
        let err = master_descriptors(&["C.esp".to_string()], &kinds).unwrap_err();
        assert_eq!(err.kind, "MasterNotLoaded");
    }

    #[test]
    fn esl_result_shapes_status_and_blockers() {
        let value = esl_json(&EslCompaction {
            status: EslStatus::BlockedNestedRecords,
            remapped: 2,
            next_form_id: 0x801,
            blockers: vec![EslBlocker {
                form_key: "000800:Mod.esp".into(),
                signature: "REFR".into(),
                nested: true,
            }],
        });
        assert_eq!(value["compactStatus"], "blockedNestedRecords");
        assert_eq!(value["compacted"], false);
        assert_eq!(value["blockers"][0]["nested"], true);
    }

    #[test]
    fn staged_header_reports_the_unsaved_flags_of_the_open_session() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let path = dir.path().join("Mod.esp").to_string_lossy().into_owned();
        target.invoke("CreateEmptyPlugin", &[json!(path)]).unwrap();
        target.invoke("OpenPlugin", &[json!(path)]).unwrap();
        target.invoke("SetLight", &[json!(path), json!(true)]).unwrap();

        let header = target.staged_header(&path).unwrap().unwrap();

        assert_eq!(header.info.kind, RadiclePluginKind::Light);
        assert!(!header.info.localized);
        assert!(header.dirty);
    }

    #[test]
    fn plugin_ops_validate_arguments_before_touching_radicle() {
        let target = target();
        let kind = |method: &str, args: &[Value]| target.invoke(method, args).unwrap_err().kind;
        assert_eq!(kind("SetLight", &[json!("")]), "PluginMissing");
        assert_eq!(kind("SetLight", &[json!("Mod.esp")]), "InvalidArgument");
        assert_eq!(kind("SetMaster", &[json!("Mod.esp"), json!("yes")]), "InvalidArgument");
        assert_eq!(kind("Reorder", &[json!("Mod.esp"), json!("[]")]), "InvalidMasterOrder");
        assert_eq!(
            kind("Reorder", &[json!("Mod.esp"), json!(["A.esm"])]),
            "PluginBackendUnavailable"
        );
        assert_eq!(kind("CompactToEsl", &[json!("")]), "PluginMissing");
        assert_eq!(kind("ResolveConflict", &[json!(""), json!("A.esm"), json!("P.esp")]), "FormKeyMissing");
        assert_eq!(kind("ResolveConflict", &[json!("000800:A.esm"), json!(""), json!("P.esp")]), "SourcePluginMissing");
        assert_eq!(kind("ResolveConflict", &[json!("000800:A.esm"), json!("A.esm"), json!("")]), "TargetPluginMissing");
        assert_eq!(kind("NoSuchOp", &[]), "UnknownMethod");
    }
}
