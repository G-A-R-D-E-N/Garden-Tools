//! Condition editor rows, quest checks and quest script sources on the "quest" host.

use std::path::Path;

use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::{PluginHandle, RadicleError, RadicleStatus};
use serde_json::{json, Value};

use crate::output_policy::OutputPolicy;
use crate::quest_target::{failed, text, QuestTarget};
use crate::rpc::{string_arg, RpcError};
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;
use crate::write_guard::is_path_inside_directory;

const DEFAULT_FINDINGS: i64 = 500;
const MAX_FINDINGS: i64 = 100_000;

fn write_outcome(status: i32) -> Result<&'static str, String> {
    Err(match status {
        0 => return Ok("Conditions saved"),
        1 => return Ok("No condition changes"),
        2 => "This record cannot carry a condition list",
        3 => "This scope has more than one condition list",
        4 => "The record's alias structure is invalid",
        5 => "The condition scope index is out of range",
        6 => "This element cannot carry conditions",
        _ => "These conditions cannot be saved without losing data",
    }
    .to_string())
}

fn check_rows(reply: &str) -> Result<String, RpcError> {
    let failed = |detail: String| RpcError::new("CheckQuestFailed", detail);
    let reply: Value = serde_json::from_str(reply).map_err(|e| failed(e.to_string()))?;
    let findings = reply["findings"]
        .as_array()
        .ok_or_else(|| failed("Radicle returned no findings list".to_string()))?;
    let rows: Vec<Value> = findings
        .iter()
        .map(|f| {
            json!({
                "Code": f["code"], "Detail": f["detail"], "Severity": f["severity"], "Plugin": f["plugin"],
                "FormKey": f["record"], "Subrecord": f["subrecord"], "Target": f["target"], "Message": f["message"],
            })
        })
        .collect();
    Ok(Value::Array(rows).to_string())
}

fn record_args(args: &[Value]) -> Result<(String, u32, String), RpcError> {
    let plugin = text(args, 0, "plugin")?;
    let (local_id, owner) = parse_form_key(&text(args, 1, "formKey")?)?;
    Ok((plugin, local_id, owner))
}

impl QuestTarget {
    pub(crate) fn condition_call(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetConditionsAt" => self.get_conditions(args),
            "SetConditionsAt" => self.set_conditions(args),
            "CheckQuest" => self.check_quest(args),
            "GetQuestScript" => self.quest_script(args),
            "GetConditionFunctions" => self.condition_lookup("functions"),
            "GetConditionRunOnTypes" => self.condition_lookup("runOns"),
            _ => self.condition_lookup("params"),
        }
    }

    fn condition_lookup(&self, section: &str) -> Result<Value, RpcError> {
        let fail = |detail: String| RpcError::new("ConditionLookupFailed", detail);
        let editor = self.lib()?.condition_editor_json().map_err(|e| fail(e.to_string()))?;
        let editor: Value = serde_json::from_str(&editor).map_err(|e| fail(e.to_string()))?;
        Ok(Value::String(editor[section].to_string()))
    }

    fn get_conditions(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id, owner) = record_args(args)?;
        let path = string_arg(args, 2);
        self.lib()?;
        let read = |p: &mut PluginHandle| {
            p.conditions_json(FormKeyRef { plugin: &owner, local_id }, path).map_err(failed)
        };
        let rows = match self.workspace.read_open_plugin(&plugin, &read) {
            Err(err) if err.kind == "PluginNotOpen" => {
                let mut source = self.workspace.read_source_plugin(&plugin)?;
                read(&mut source).map_err(|e| RpcError::new("QuestReadFailed", e))?
            }
            other => other?,
        };
        Ok(Value::String(rows))
    }

    fn set_conditions(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id, owner) = record_args(args)?;
        let path = string_arg(args, 2);
        let rows = text(args, 3, "conditions")?;
        let lib = self.lib()?;
        let (message, _) = self.workspace.edit_open_plugin(lib, &plugin, "SetConditionsFailed", |p| {
            let key = FormKeyRef { plugin: &owner, local_id };
            write_outcome(p.set_conditions_json(key, path, &rows).map_err(failed)?)
        })?;
        Ok(Value::String(message.to_string()))
    }

    fn check_quest(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id, owner) = record_args(args)?;
        let limit = args.get(2).and_then(Value::as_i64).filter(|v| *v > 0).unwrap_or(DEFAULT_FINDINGS);
        let limit = limit.min(MAX_FINDINGS) as usize;
        let name = WorkspaceTarget::plugin_filename(Path::new(&plugin));
        let lib = self.lib()?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(saved) = guard.env.as_ref() else {
            return Err(RpcError::new("EnvironmentNotLoaded", "Load a Fallout 4 Data folder or MO2 profile before checking"));
        };
        let edited = self.workspace.session_load_order(lib, &guard, &name, false)?;
        let reply = edited
            .as_ref()
            .unwrap_or(saved)
            .check_quest_json(&name, FormKeyRef { plugin: &owner, local_id }, limit)
            .map_err(|e| RpcError::new("CheckQuestFailed", e.to_string()))?;
        check_rows(&reply).map(Value::String)
    }

    fn quest_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let name = text(args, 0, "scriptName")?;
        let imports = string_arg(args, 1).trim();
        if !imports.is_empty() {
            let policy = OutputPolicy::new(self.runtime.clone(), self.workspace.settings.clone());
            let roots = policy.allowed_roots();
            if !roots.iter().any(|root| is_path_inside_directory(Path::new(imports), root)) {
                return Err(RpcError::new("QuestScriptFailed", "import directory is outside trusted writable roots"));
            }
        }
        let lib = self.lib()?;
        let (data_dir, plugins) = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            let names: Vec<String> = guard.plugins.iter().map(|p| p.filename.clone()).collect();
            (guard.data_folder.clone(), names)
        };
        if data_dir.is_empty() && imports.is_empty() {
            return Err(RpcError::new("QuestScriptFailed", "game Data directory is not configured"));
        }
        let plugins: Vec<&str> = plugins.iter().map(String::as_str).collect();
        let reply = lib.quest_script_source_json(&data_dir, &plugins, &name, imports).map_err(|e| {
            let kind = match e {
                RadicleError::Api { status: RadicleStatus::NotFound, .. } => "QuestScriptNotFound",
                _ => "QuestScriptFailed",
            };
            RpcError::new(kind, e.to_string())
        })?;
        serde_json::from_str(&reply).map_err(|e| RpcError::new("QuestScriptFailed", e.to_string()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn an_import_folder_outside_the_configured_roots_is_refused_before_any_read() {
        let runtime = crate::runtime::RadicleRuntime::without_library();
        let settings = std::sync::Arc::new(std::sync::RwLock::new(crate::settings::Settings::default()));
        let workspace = std::sync::Arc::new(WorkspaceTarget::new(runtime.clone(), settings));
        let target = QuestTarget::new(runtime, workspace);
        let err = target.condition_call("GetQuestScript", &[json!("QF_Test"), json!("/elsewhere")]).unwrap_err();
        assert_eq!((err.kind.as_str(), err.message.contains("outside")), ("QuestScriptFailed", true));
    }

    #[test]
    fn only_a_saved_or_unchanged_write_is_reported_as_success() {
        assert_eq!(write_outcome(0), Ok("Conditions saved"));
        assert_eq!(write_outcome(1), Ok("No condition changes"));
        for status in 2..=8 {
            assert!(write_outcome(status).is_err(), "{status}");
        }
    }

    #[test]
    fn check_findings_take_the_names_the_quest_editor_reads() {
        let reply = json!({ "findings": [{
            "code": "results_truncated", "detail": "d", "severity": "warning", "plugin": "Mod.esp",
            "record": "000800:Mod.esp", "subrecord": "CTDA", "offset": 3, "target": "", "message": "m",
        }] });
        let rows: Value = serde_json::from_str(&check_rows(&reply.to_string()).unwrap()).unwrap();
        assert_eq!(rows[0]["Code"], "results_truncated");
        assert_eq!(rows[0]["FormKey"], "000800:Mod.esp");
        assert_eq!(rows[0]["Message"], "m");
        assert_eq!(check_rows("{}").unwrap_err().kind, "CheckQuestFailed");
    }
}
