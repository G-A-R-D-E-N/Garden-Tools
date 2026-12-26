use serde_json::{json, Value};

use crate::rpc::{string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::workspace_target::WorkspaceTarget;

/// The argument that names the plugin to read; `None` reads the winners of the load order.
fn read_plugin_arg(method: &str) -> Option<Option<usize>> {
    match method {
        "GetNpc" | "GetFaction" | "GetLeveledList" => Some(Some(1)),
        "GetMagicEffects" | "GetPerkEffects" | "GetTerminalEntries" => Some(Some(0)),
        "GetWeaponDamageTypes" | "GetRaceSkeletons" | "GetActorBodies" | "GetIdleTree" => Some(None),
        _ => None,
    }
}

/// The plugin an edit changes is always the first argument.
fn is_write(method: &str) -> bool {
    matches!(
        method,
        "EditNpcEntries"
            | "EditFactionEntries"
            | "SetLeveledListSettings"
            | "EditLeveledListEntry"
            | "AddMagicEffect"
            | "SetMagicEffect"
            | "RemoveMagicEffect"
            | "SetMessageButtons"
            | "SetTerminalEntries"
            | "MoveIdle"
    )
}

fn unavailable() -> RpcError {
    RpcError::new("PluginBackendUnavailable", "Load a game or plugins first.")
}

fn reply_changed(reply: &str) -> bool {
    serde_json::from_str::<Value>(reply).is_ok_and(|reply| reply.get("changed") == Some(&Value::Bool(true)))
}

// Constraint: the readers accept and some require JSON text, so objects are never returned as values.
fn reply_text(reply: &str) -> Result<Value, RpcError> {
    let mut reply: Value =
        serde_json::from_str(reply).map_err(|e| RpcError::new("TypedRecordFailed", e.to_string()))?;
    if let Some(error) = reply.get("error") {
        let text = |name: &str| error.get(name).and_then(Value::as_str).unwrap_or_default().to_string();
        return Err(RpcError::new(text("code"), text("message")));
    }
    Ok(match reply.get_mut("result").map(Value::take) {
        Some(Value::String(text)) => Value::String(text),
        Some(value) => Value::String(value.to_string()),
        None => return Err(RpcError::new("TypedRecordFailed", "Radicle returned no result")),
    })
}

pub(crate) fn read(
    runtime: &RadicleRuntime,
    workspace: &WorkspaceTarget,
    plugin: &str,
    mut request: Value,
) -> Result<Value, RpcError> {
    let lib = runtime.library.as_ref().ok_or_else(unavailable)?;
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    let saved = guard.env.as_ref().ok_or_else(unavailable)?;
    let single = if plugin.is_empty() {
        None
    } else {
        workspace.session_views(lib, &guard, plugin, true)?.pop().map(|(_, view)| view)
    };
    let merged = if plugin.is_empty() { workspace.session_load_order(lib, &guard, plugin, false)? } else { None };
    let env = single.as_ref().or(merged.as_ref()).unwrap_or(saved);
    // Constraint: a session view is read from a deleted temporary copy, so string tables need the real folder.
    if let Some(folder) = workspace.session_folder(plugin) {
        request["pluginDir"] = json!(folder.to_string_lossy());
    }
    let reply = env
        .typed_read_json(saved, &request.to_string())
        .map_err(|e| RpcError::new("TypedRecordFailed", e.to_string()))?;
    reply_text(&reply)
}

pub(crate) fn write(
    runtime: &RadicleRuntime,
    workspace: &WorkspaceTarget,
    plugin: &str,
    request: &str,
) -> Result<Value, RpcError> {
    let lib = runtime.library.as_ref().ok_or_else(unavailable)?;
    let path = workspace.resolve_plugin_path(plugin)?;
    let data_dirs = workspace.game_data_dirs();
    // Constraint: env_state is locked before sessions, so this guard is taken before the edit and held over it.
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    let saved = guard.env.as_ref().ok_or_else(unavailable)?;
    let merged = workspace.session_load_order(lib, &guard, &WorkspaceTarget::plugin_filename(&path), false)?;
    let env = merged.as_ref().unwrap_or(saved);
    let (reply, _) = workspace.edit_plugin_at_in(&data_dirs, &path, "TypedRecordFailed", |handle| {
        let reply = handle.typed_edit_json(env, request).map_err(|e| e.to_string())?;
        let changed = reply_changed(&reply);
        Ok((reply, changed))
    })?;
    reply_text(&reply)
}

pub(crate) fn invoke(
    runtime: &RadicleRuntime,
    workspace: &WorkspaceTarget,
    method: &str,
    args: &[Value],
) -> Option<Result<Value, RpcError>> {
    let request = json!({ "method": method, "args": args });
    if is_write(method) {
        return Some(write(runtime, workspace, string_arg(args, 0), &request.to_string()));
    }
    let plugin_arg = read_plugin_arg(method)?;
    let plugin = plugin_arg.map_or("", |index| string_arg(args, index));
    Some(read(runtime, workspace, plugin, request))
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use super::*;
    use crate::settings::Settings;

    fn host() -> (RadicleRuntime, WorkspaceTarget) {
        let runtime = RadicleRuntime::from_discovery(None, None);
        let workspace = WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default())));
        (runtime, workspace)
    }

    #[test]
    fn every_typed_read_is_routed_and_refuses_without_a_load_order() {
        let (runtime, workspace) = host();
        for method in [
            "GetNpc",
            "GetFaction",
            "GetLeveledList",
            "GetWeaponDamageTypes",
            "GetMagicEffects",
            "GetPerkEffects",
            "GetTerminalEntries",
            "GetRaceSkeletons",
            "GetActorBodies",
            "GetIdleTree",
        ] {
            let outcome = invoke(&runtime, &workspace, method, &[]).expect(method);
            assert_eq!(outcome.unwrap_err().kind, "PluginBackendUnavailable", "{method}");
        }
        assert!(invoke(&runtime, &workspace, "GetRecords", &[]).is_none());
    }

    #[test]
    fn every_typed_edit_is_routed_and_refuses_without_a_load_order() {
        let runtime = RadicleRuntime::unavailable();
        let workspace = WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default())));
        for method in [
            "EditNpcEntries",
            "EditFactionEntries",
            "SetLeveledListSettings",
            "EditLeveledListEntry",
            "AddMagicEffect",
            "SetMagicEffect",
            "RemoveMagicEffect",
            "SetMessageButtons",
            "SetTerminalEntries",
            "MoveIdle",
        ] {
            let outcome = invoke(&runtime, &workspace, method, &[]).expect(method);
            assert_eq!(outcome.unwrap_err().kind, "PluginBackendUnavailable", "{method}");
        }
    }

    #[test]
    fn only_a_reported_change_makes_an_undo_entry() {
        assert!(reply_changed(r#"{"result":"Done.","changed":true}"#));
        assert!(!reply_changed(r#"{"result":"No change.","changed":false}"#));
        assert!(!reply_changed(r#"{"error":{"code":"MasterOrder","message":"m"}}"#));
    }

    #[test]
    fn replies_are_json_text_and_refusals_keep_their_code() {
        let object = reply_text(r#"{"result":{"races":[]}}"#).unwrap();
        assert_eq!(object, Value::String(r#"{"races":[]}"#.to_string()));
        assert_eq!(reply_text(r#"{"result":"Done."}"#).unwrap(), Value::String("Done.".to_string()));
        let refusal = reply_text(r#"{"error":{"code":"RecordNotFound","message":"Record not found: K"}}"#)
            .unwrap_err();
        assert_eq!((refusal.kind.as_str(), refusal.message.as_str()), ("RecordNotFound", "Record not found: K"));
        assert!(reply_text("{}").is_err());
    }
}
