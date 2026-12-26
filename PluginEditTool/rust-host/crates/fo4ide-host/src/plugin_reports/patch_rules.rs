//! Rule-driven patching: tried on a copy first, then staged as an undoable edit of the patch.

use std::path::Path;

use serde_json::Value;

use super::{decode, report, report_failed};
use crate::patcherini_target::game_data_dir;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_create::is_plugin_file_name;
use crate::workspace_target::WorkspaceTarget;

const APPLIED: &str = "Patch rules applied ";

pub(super) fn preview(workspace: &WorkspaceTarget, args: &[Value]) -> Result<Value, RpcError> {
    let patch = match string_arg(args, 2).trim() {
        "" => String::new(),
        raw => target_name(raw)?,
    };
    refuse_unsaved_sources(workspace, &patch)?;
    let mut args = args.to_vec();
    if let Some(third) = args.get_mut(2) {
        *third = Value::String(patch);
    }
    report(workspace, "PatchRulesPreview", &args)
}

pub(super) fn apply(workspace: &WorkspaceTarget, args: &[Value]) -> Result<Value, RpcError> {
    let patch = target_name(string_arg(args, 0))?;
    let library = workspace.require_library()?;
    refuse_unsaved_sources(workspace, &patch)?;
    let mut args = args.to_vec();
    if let Some(first) = args.first_mut() {
        *first = Value::String(patch.clone());
    }
    let args = Value::from(args).to_string();
    let data_dir = game_data_dir(&workspace.runtime, &workspace.settings);

    // Constraint: refusals surface on a copy, before the patch file exists or changes.
    let mut trial = workspace.trial_plugin(&patch)?;
    let tried = {
        let state = workspace.runtime.env_state.read().expect("env_state lock poisoned");
        let reply = library
            .editor_report(state.env.as_ref(), Some(&mut trial), data_dir.as_deref(), "PatchRulesApply", &args)
            .map_err(report_failed)?;
        decode(&reply)?
    };
    if !tried.as_str().is_some_and(|text| text.starts_with(APPLIED)) {
        return Ok(tried);
    }
    workspace.ensure_patch_plugin(&patch)?;
    workspace.stage_patch(&patch, |env, target| {
        let reply = library
            .editor_report(Some(env), Some(target), data_dir.as_deref(), "PatchRulesApply", &args)
            .map_err(|e| e.to_string())?;
        let outcome = decode(&reply);
        let changed = outcome
            .as_ref()
            .is_ok_and(|value| value.as_str().is_some_and(|text| text.starts_with(APPLIED)));
        Ok((outcome, changed))
    })?
}

fn target_name(raw: &str) -> Result<String, RpcError> {
    let name = raw.trim();
    if name.is_empty() {
        return Err(RpcError::new("TargetPluginMissing", "Target plugin name is empty"));
    }
    let known = name.rsplit_once('.').is_some_and(|(_, extension)| {
        ["esp", "esm", "esl"].iter().any(|known| extension.eq_ignore_ascii_case(known))
    });
    let name = if known { name.to_string() } else { format!("{name}.esp") };
    // Constraint: the name is joined onto folders, so it must not be a path.
    if !is_plugin_file_name(&name) {
        return Err(RpcError::new("InvalidArgument", "The patch plugin must be a file name, not a path"));
    }
    Ok(name)
}

// Rules are planned from the files on disk, so unsaved edits below the patch are refused.
fn refuse_unsaved_sources(workspace: &WorkspaceTarget, patch: &str) -> Result<(), RpcError> {
    let loaded: Vec<String> = {
        let state = workspace.runtime.env_state.read().expect("env_state lock poisoned");
        state.plugins.iter().map(|plugin| plugin.filename.clone()).collect()
    };
    let unsaved: Vec<String> = workspace
        .unsaved_plugins("")
        .iter()
        .filter_map(|path| Path::new(path).file_name())
        .map(|file| file.to_string_lossy().into_owned())
        .filter(|file| !file.eq_ignore_ascii_case(patch))
        .filter(|file| loaded.iter().any(|name| name.eq_ignore_ascii_case(file)))
        .collect();
    if unsaved.is_empty() {
        return Ok(());
    }
    Err(RpcError::new(
        "PluginHasPendingChanges",
        format!("Save or discard pending changes first; patch rules read the files on disk: {}", unsaved.join(", ")),
    ))
}
