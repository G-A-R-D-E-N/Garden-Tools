use std::path::Path;

use radicle_ffi::{EnvHandle, PluginHandle};
use serde_json::Value;

use crate::patch_rpc::fill_copy_strings;
use crate::plugin_tools::{answer, loaded, required, split};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

type Reply = Result<Value, RpcError>;
type Native = radicle_ffi::error::Result<String>;

const REMAP: &str = "ReferenceRemapFailed";

pub(crate) fn invoke(ws: &WorkspaceTarget, method: &str, args: &[Value]) -> Option<Reply> {
    Some(match method {
        "ChangeReferencingRecords" => change(ws, args),
        "BatchChangeReferencingRecords" => change_listed(ws, args),
        "CopyAsWrapper" => copy_as_wrapper(ws, args),
        _ => return None,
    })
}

fn cap(args: &[Value], index: usize) -> usize {
    args.get(index).and_then(Value::as_u64).unwrap_or(0) as usize
}

fn not_loaded(error: RpcError, kind: &str, message: &str, name: &str) -> RpcError {
    if error.kind != "PluginNotLoaded" {
        return error;
    }
    RpcError::new(kind, format!("{message}: {name}"))
}

fn change(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "ReferenceRemapArgumentsMissing";
    const MISSING: &str = "ChangeReferencingRecords requires from, to, and patch plugin";
    let from = required(args, 0, KIND, MISSING)?;
    let to = required(args, 1, KIND, MISSING)?;
    let patch = required(args, 2, KIND, MISSING)?;
    let cap = cap(args, 4);
    repoint(ws, patch, bool_arg(args, 3), |env, target, file| {
        env.repoint_referencing_records(target, file, from, to, cap)
    })
}

fn change_listed(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "BatchReferenceRemapArgumentsMissing";
    const MISSING: &str = "BatchChangeReferencingRecords requires the list text and the patch plugin";
    // Constraint: untrimmed, so reported line numbers match the pasted text.
    let list = string_arg(args, 0);
    if list.trim().is_empty() {
        return Err(RpcError::new(KIND, MISSING));
    }
    let patch = required(args, 1, KIND, MISSING)?;
    let cap = cap(args, 3);
    repoint(ws, patch, bool_arg(args, 2), |env, target, file| {
        env.repoint_referencing_list(target, file, list, cap)
    })
}

fn repoint(
    ws: &WorkspaceTarget,
    patch: &str,
    apply: bool,
    run: impl FnOnce(&EnvHandle, Option<&mut PluginHandle>, &str) -> Native,
) -> Reply {
    let file = WorkspaceTarget::plugin_filename(Path::new(patch));
    if !apply {
        let lib = ws.require_library()?;
        let assets = ws.copy_string_assets()?;
        let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
        let view = ws.session_load_order(lib, &guard, &file, false)?;
        let env = loaded(view.as_ref().or(guard.env.as_ref()))?;
        fill_copy_strings(env, assets.as_deref())?;
        return answer(REMAP, run(env, None, &file)).map(|a| split(a).0);
    }
    let path = ws
        .resolve_plugin_path(patch)
        .map_err(|e| not_loaded(e, "TargetPluginNotLoaded", "Patch plugin is not loaded yet", patch))?;
    let (lib, _) = ws.preflight_plugin_edit(&path, REMAP)?;
    ws.refuse_localized_patch(&path)?;
    let assets = ws.copy_string_assets()?;
    // Constraint: env_state is locked before sessions, never after.
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let view = ws.session_load_order(lib, &guard, &file, false)?;
    let env = loaded(view.as_ref().or(guard.env.as_ref()))?;
    fill_copy_strings(env, assets.as_deref())?;
    let mut sessions = ws.sessions.lock().expect("workspace sessions lock poisoned");
    let session = ws.ensure_session_open(&mut sessions, &path)?;
    session.run_transactional_rpc(lib, |target| answer(REMAP, run(env, Some(target), &file)).map(split))
}

fn copy_as_wrapper(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "CopyWrapperFailed";
    let source_name = required(args, 0, "SourcePluginMissing", "Source plugin name is empty")?;
    let form_key = required(args, 1, "FormKeyMissing", "Record FormKey is empty")?;
    let target_name = required(args, 2, "TargetPluginMissing", "Target plugin name is empty")?;
    let editor_id = match args.get(3) {
        None | Some(Value::Null) => "",
        Some(Value::String(text)) => text.trim(),
        Some(_) => return Err(RpcError::new("InvalidEditorId", "Wrapper editor ID must be a string or null")),
    };
    let path = ws
        .resolve_plugin_path(target_name)
        .map_err(|e| not_loaded(e, "TargetPluginNotLoaded", "Target plugin is not loaded yet", target_name))?;
    let (lib, _) = ws.preflight_plugin_edit(&path, KIND)?;
    let source = ws
        .read_copy_source(source_name, &path)
        .map_err(|e| not_loaded(e, "SourcePluginNotLoaded", "Source plugin is not loaded", source_name))?;
    let (local_id, owner) = parse_form_key(form_key)?;
    let file = WorkspaceTarget::plugin_filename(&path);
    let (later, warning) = ws.later_overrides(&file, &owner, local_id);
    if !later.is_empty() {
        return Ok(Value::String(format!(
            "LOSES: {file} loads before {}, which also override {form_key}. The copied override will not win until {file} loads after them.",
            later.join(", ")
        )));
    }
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let view = ws.session_load_order(lib, &guard, &file, false)?;
    let env = view.as_ref().or(guard.env.as_ref());
    let mut sessions = ws.sessions.lock().expect("workspace sessions lock poisoned");
    let session = ws.ensure_session_open(&mut sessions, &path)?;
    let mut reply = session.run_transactional_rpc(lib, |target| {
        let reply = answer(KIND, target.copy_record_as_wrapper(&source, form_key, editor_id)).map(split)?;
        if let Some(env) = env {
            sort_loaded_masters(target, env).map_err(|e| RpcError::new(KIND, e.to_string()))?;
        }
        Ok(reply)
    })?;
    if let (Value::String(text), Some(warning)) = (&mut reply, warning) {
        text.push(' ');
        text.push_str(&warning);
    }
    Ok(reply)
}

// Constraint: sort_masters rejects a declared master that is not loaded, so such a list keeps its order.
fn sort_loaded_masters(plugin: &mut PluginHandle, env: &EnvHandle) -> radicle_ffi::error::Result<()> {
    let loaded = env.all_plugins()?;
    let is_loaded = |name: &String| loaded.iter().any(|p| p.filename.eq_ignore_ascii_case(name));
    if plugin.masters()?.iter().all(is_loaded) {
        plugin.sort_masters(env)?;
    }
    Ok(())
}
