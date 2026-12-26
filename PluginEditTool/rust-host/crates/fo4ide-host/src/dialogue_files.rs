use std::path::PathBuf;
use std::sync::Arc;

use radicle_ffi::hkx::AssetStack;
use radicle_ffi::read::ReadError;
use radicle_ffi::workspace::FormKeyRef;
use serde_json::{json, Value};

use crate::backend_target::BackendTarget;
use crate::cell_target::geometry::{asset_roots_for_runtime, open_asset_stack};
use crate::quest_target::{invalid, text};
use crate::rpc::{string_arg, RpcError};
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

fn parse(reply: &str, kind: &str) -> Result<Value, RpcError> {
    serde_json::from_str(reply).map_err(|e| RpcError::new(kind, e.to_string()))
}

fn optional(args: &[Value], index: usize) -> Option<&str> {
    Some(string_arg(args, index).trim()).filter(|value| !value.is_empty())
}

impl BackendTarget {
    pub(crate) fn dialogue_call(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "GetVoicePath" => self.voice_path(args),
            "ExportDialogue" => self.export_dialogue(args),
            "GetVoiceReport" => self.voice_report(args),
            "ImportDialogue" => self.import_dialogue(args),
            _ => return None,
        })
    }

    fn voice_path(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = text(args, 0, "plugin")?;
        let (local_id, owner) = parse_form_key(&text(args, 1, "infoFormKey")?)?;
        let voice_type = text(args, 2, "voiceType")?;
        let source = self.workspace.read_source_plugin(&plugin)?;
        let info = FormKeyRef { plugin: &owner, local_id };
        let reply = source
            .info_voice_paths(info, &voice_type, optional(args, 3), optional(args, 4))
            .map_err(|e| RpcError::new("GetVoicePathFailed", e.to_string()))?;
        parse(&reply, "GetVoicePathFailed")
    }

    // Constraint: env_state is locked before sessions.
    pub(crate) fn dialogue_rows(&self, args: &[Value], kind: &str) -> Result<(Value, Arc<AssetStack>), RpcError> {
        let plugin = text(args, 0, "plugin")?;
        let quest = optional(args, 1).map(parse_form_key).transpose()?;
        let lib = self.workspace.require_library()?;
        let folder = self.workspace.resolve_plugin_path(&plugin)?.parent().map(PathBuf::from);
        let file = WorkspaceTarget::plugin_filename(std::path::Path::new(&plugin));
        let mut roots: Vec<PathBuf> = folder.into_iter().collect();
        let data = self.workspace.active_game_data_dir();
        for root in asset_roots_for_runtime(&self.runtime).into_iter().chain(data) {
            if !roots.contains(&root) {
                roots.push(root);
            }
        }
        let assets = open_asset_stack(lib, &roots)?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(saved) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before exporting dialogue",
            ));
        };
        let newer = self.workspace.session_load_order(lib, &guard, &file, false)?;
        let quest = quest.as_ref().map(|(local_id, owner)| FormKeyRef { plugin: owner, local_id: *local_id });
        let reply = newer.as_ref().unwrap_or(saved).export_dialogue(&file, quest, &assets).map_err(|e| match e {
            ReadError::PluginNotLoaded(_) => RpcError::new("PluginNotLoaded", e.to_string()),
            other => RpcError::new(kind, other.to_string()),
        })?;
        Ok((parse(&reply, kind)?, assets))
    }

    fn export_dialogue(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (mut report, _) = self.dialogue_rows(args, "ExportDialogueFailed")?;
        if let Some(out) = report.as_object_mut() {
            out.remove("lines");
        }
        Ok(report)
    }

    fn voice_report(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (mut report, _) = self.dialogue_rows(args, "GetVoiceReportFailed")?;
        let lines = report.get_mut("lines").map(Value::take).filter(Value::is_array).ok_or_else(|| {
            RpcError::new("GetVoiceReportFailed", "radicle.dll is older than this host and lists no voice lines")
        })?;
        Ok(json!({ "plugin": report["plugin"], "lines": lines }))
    }

    fn import_dialogue(&self, args: &[Value]) -> Result<Value, RpcError> {
        const KIND: &str = "ImportDialogueFailed";
        let plugin = text(args, 0, "plugin")?;
        let body = string_arg(args, 1);
        if body.is_empty() {
            return Err(invalid("The import text is empty"));
        }
        let apply = args.get(2).and_then(Value::as_bool).unwrap_or(false);
        let reply = if apply {
            let lib = self.workspace.require_library()?;
            let import = |p: &mut radicle_ffi::PluginHandle| p.import_dialogue(body, true).map_err(|e| e.to_string());
            self.workspace.edit_open_plugin(lib, &plugin, KIND, import)?.0
        } else {
            let mut source = self.workspace.read_source_plugin(&plugin)?;
            source.import_dialogue(body, false).map_err(|e| RpcError::new(KIND, e.to_string()))?
        };
        parse(&reply, KIND)
    }
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use serde_json::{json, Value};

    use crate::backend_target::BackendTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;

    fn kind(method: &str, args: &[Value]) -> String {
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(Settings::default()));
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), settings));
        BackendTarget::new(runtime, workspace).invoke(method, args).unwrap_err().kind
    }

    #[test]
    fn dialogue_file_calls_are_routed_and_check_arguments_first() {
        for method in ["GetVoicePath", "ExportDialogue", "GetVoiceReport", "ImportDialogue"] {
            assert_eq!(kind(method, &[]), "InvalidArgument", "{method}");
        }
        assert_eq!(kind("ImportDialogue", &[json!("Mod.esp"), json!("")]), "InvalidArgument");
        assert_eq!(kind("GetVoicePath", &[json!("Mod.esp"), json!("nonsense"), json!("MaleX")]), "InvalidFormKey");
    }
}
