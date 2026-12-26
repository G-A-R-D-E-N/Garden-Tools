//! Editor reports: Radicle builds the replies; this supplies the environment, paths and guards.

use std::fmt::Display;
use std::path::Path;
use std::sync::Arc;

use serde_json::Value;

mod patch_rules;

use crate::patcherini_target::game_data_dir;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::target_args::validate_in_roots;
use crate::workspace_target::WorkspaceTarget;

pub(crate) struct PapyrusLogTarget(pub Arc<WorkspaceTarget>);

impl RpcTarget for PapyrusLogTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "AnalyzeLog" | "ScriptShadows" => report(&self.0, method, args),
            _ => Err(RpcError::unknown_method("papyrusLog", method)),
        }
    }
}

pub(crate) fn invoke(
    workspace: &WorkspaceTarget,
    method: &str,
    args: &[Value],
) -> Option<Result<Value, RpcError>> {
    Some(match method {
        "PatcherIniValidate" | "PatcherIniPreview" => patcher_ini(workspace, method, args),
        "PatcherIniAddEntry" => report(workspace, method, args),
        "LootCleaningReport" => loot_report(workspace, method, args),
        "RuntimeHazards" | "ExplainRecord" | "QuestStatus" => saved_report(workspace, method, args),
        "PatchRulesPreview" => patch_rules::preview(workspace, args),
        "PatchRulesApply" => patch_rules::apply(workspace, args),
        _ => return None,
    })
}

fn patcher_ini(workspace: &WorkspaceTarget, method: &str, args: &[Value]) -> Result<Value, RpcError> {
    let path = string_arg(args, 2);
    // A path is only read when no text is given.
    if !args.get(1).is_some_and(Value::is_string) && !path.is_empty() {
        validate_in_roots(&workspace.runtime, &workspace.settings, path)?;
    }
    report(workspace, method, args)
}

fn saved_report(workspace: &WorkspaceTarget, method: &str, args: &[Value]) -> Result<Value, RpcError> {
    let mut reply = report(workspace, method, args)?;
    if let Some(obj) = reply.as_object_mut() {
        obj.insert("usesSavedState".to_string(), Value::Bool(true));
        let name = string_arg(args, 0);
        let unsaved = !name.is_empty()
            && workspace.unsaved_plugins("").iter().any(|path| {
                Path::new(path)
                    .file_name()
                    .is_some_and(|file| file.to_string_lossy().eq_ignore_ascii_case(name))
            });
        if unsaved {
            obj.entry("warnings")
                .or_insert_with(|| Value::Array(Vec::new()))
                .as_array_mut()
                .map(|w| w.push(Value::String(format!("Report reflects the saved file on disk; {name} has unsaved edits."))));
        }
    }
    Ok(reply)
}

fn loot_report(workspace: &WorkspaceTarget, method: &str, args: &[Value]) -> Result<Value, RpcError> {
    let name = string_arg(args, 0);
    // LOOT matches the file on disk, so unsaved edits are refused.
    let unsaved = workspace.unsaved_plugins("").iter().any(|path| {
        Path::new(path)
            .file_name()
            .is_some_and(|file| file.to_string_lossy().eq_ignore_ascii_case(name))
    });
    if unsaved {
        return Err(RpcError::new(
            "PluginHasPendingChanges",
            format!("Save or discard pending changes first; LOOT matches the file on disk: {name}"),
        ));
    }
    report(workspace, method, args)
}

pub(crate) fn report(
    workspace: &WorkspaceTarget,
    method: &str,
    args: &[Value],
) -> Result<Value, RpcError> {
    let library = workspace.require_library()?;
    let data_dir = game_data_dir(&workspace.runtime, &workspace.settings);
    let state = workspace.runtime.env_state.read().expect("env_state lock poisoned");
    let args = Value::from(args).to_string();
    let reply = library
        .editor_report(state.env.as_ref(), None, data_dir.as_deref(), method, &args)
        .map_err(report_failed)?;
    decode(&reply)
}

pub(crate) fn report_failed(error: impl Display) -> RpcError {
    RpcError::new("EditorReportFailed", error.to_string())
}

pub(crate) fn decode(reply: &str) -> Result<Value, RpcError> {
    let mut document: Value = serde_json::from_str(reply).map_err(report_failed)?;
    match document.get("error") {
        Some(error) => Err(RpcError::new(
            error["code"].as_str().unwrap_or("EditorReportFailed"),
            error["message"].as_str().unwrap_or_default(),
        )),
        None => Ok(document["result"].take()),
    }
}

#[cfg(test)]
#[path = "plugin_reports_tests.rs"]
mod tests;
