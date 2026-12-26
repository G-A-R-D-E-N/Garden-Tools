use radicle_ffi::read::ReadError;
use radicle_ffi::EnvHandle;
use serde_json::Value;

use crate::quest_target::{text, QuestTarget};
use crate::rpc::RpcError;
use crate::workspace_session::parse_form_key;

type EnvRead = fn(&EnvHandle, &str, &str) -> Result<Value, ReadError>;

fn read_error(kind: &str, err: ReadError) -> RpcError {
    match err {
        ReadError::PluginNotLoaded(_) => RpcError::new("PluginNotLoaded", err.to_string()),
        ReadError::RecordNotFound(_) => RpcError::new("RecordNotFound", err.to_string()),
        ReadError::RecordTypeMismatch(_) => RpcError::new("RecordTypeMismatch", err.to_string()),
        ReadError::Radicle(inner) => RpcError::new(kind, inner.to_string()),
    }
}

// Constraint: a plugin whose open session is ahead of the loaded environment is read from that session.
fn read_spec(method: &str) -> Option<(&'static str, EnvRead)> {
    Some(match method {
        "GetQuestFragments" => ("GetQuestFragmentsFailed", |e, p, k| e.read_quest_fragments(p, k)),
        "GetDialogue" => ("GetDialogueFailed", |e, p, k| e.read_dialogue(p, k)),
        "GetScene" => ("GetSceneFailed", |e, p, k| e.read_scene(p, k)),
        "GetPackageProcedure" => ("GetPackageProcedureFailed", |e, p, k| e.read_package_procedure(p, k)),
        "GetPackageFragments" => ("GetPackageFragmentsFailed", |e, p, k| e.read_package_fragments(p, k)),
        _ => return None,
    })
}

impl QuestTarget {
    pub(crate) fn env_read(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        let (kind, read) = read_spec(method)?;
        Some(self.run_env_read(kind, read, args))
    }

    fn run_env_read(&self, kind: &str, read: EnvRead, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = text(args, 0, "plugin")?;
        let form_key = text(args, 1, "formKey")?;
        parse_form_key(&form_key)?;
        let lib = self.lib()?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(saved) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before reading quest records",
            ));
        };
        let views = self.workspace.session_views(lib, &guard, &plugin, true)?;
        let env = views.first().map_or(saved, |(_, view)| view);
        let mut value = read(env, &plugin, &form_key).map_err(|err| read_error(kind, err))?;
        if !views.is_empty() {
            fill_branch_names(&mut value, |key| saved.record_names(key).ok()?.get("editorId").cloned());
        }
        Ok(value)
    }

    pub(crate) fn with_names(&self, mut structure: Value, form_key: &str) -> Value {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let names = guard.env.as_ref().map(|env| env.record_names(form_key));
        let Some(out) = structure.as_object_mut() else {
            return structure;
        };
        match names {
            Some(Ok(Value::Object(names))) => {
                for (key, value) in names {
                    let empty = out.get(&key).map_or(true, |v| v.is_null() || v.as_str() == Some(""));
                    if empty {
                        out.insert(key, value);
                    }
                }
            }
            Some(Err(_)) => {
                out.insert("namesUnavailable".into(), Value::Bool(true));
            }
            _ => {}
        }
        structure
    }
}

// Constraint: a session view holds only its own plugin, so a master's branch is named from the loaded environment.
fn fill_branch_names(dialogue: &mut Value, lookup: impl Fn(&str) -> Option<Value>) {
    let Some(branches) = dialogue.get_mut("branches").and_then(Value::as_array_mut) else {
        return;
    };
    for branch in branches.iter_mut().filter_map(Value::as_object_mut) {
        if branch.contains_key("editorId") {
            continue;
        }
        if let Some(editor_id) = branch.get("formKey").and_then(Value::as_str).and_then(&lookup) {
            branch.insert("editorId".into(), editor_id);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;
    use crate::rpc::RpcTarget;
    use serde_json::json;
    use std::sync::{Arc, RwLock};

    fn target() -> QuestTarget {
        let runtime = RadicleRuntime::without_library();
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default()))));
        QuestTarget::new(runtime, workspace)
    }

    #[test]
    fn only_unnamed_branches_are_named_from_the_loaded_environment() {
        let mut dialogue = json!({ "branches": [
            { "formKey": "000800:Base.esm" },
            { "formKey": "000801:Patch.esp", "editorId": "Staged" },
        ] });
        fill_branch_names(&mut dialogue, |_| Some(json!("Saved")));
        assert_eq!(dialogue["branches"][0]["editorId"], "Saved");
        assert_eq!(dialogue["branches"][1]["editorId"], "Staged");
    }

    const METHODS: [&str; 5] = ["GetQuestFragments", "GetDialogue", "GetScene", "GetPackageProcedure", "GetPackageFragments"];

    #[test]
    fn read_arguments_are_validated_first() {
        let t = target();
        for method in METHODS {
            assert_eq!(t.invoke(method, &[]).unwrap_err().kind, "InvalidArgument", "{method}");
            assert_eq!(t.invoke(method, &[json!("Mod.esp")]).unwrap_err().kind, "InvalidArgument", "{method}");
            assert_eq!(t.invoke(method, &[json!("Mod.esp"), json!("bad")]).unwrap_err().kind, "InvalidFormKey", "{method}");
        }
    }

    #[test]
    fn reads_need_radicle_and_a_loaded_environment() {
        let t = target();
        let args = [json!("Mod.esp"), json!("000800:Mod.esp")];
        for method in METHODS {
            let kind = t.invoke(method, &args).unwrap_err().kind;
            assert!(kind == "RadicleUnavailable" || kind == "EnvironmentNotLoaded", "{method}: {kind}");
        }
        assert_eq!(t.invoke("GetNothing", &args).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn read_errors_keep_their_kind() {
        let kind = |e| read_error("GetSceneFailed", e).kind;
        assert_eq!(kind(ReadError::PluginNotLoaded("a.esp".into())), "PluginNotLoaded");
        assert_eq!(kind(ReadError::RecordNotFound("a.esp".into())), "RecordNotFound");
        assert_eq!(kind(ReadError::RecordTypeMismatch("x".into())), "RecordTypeMismatch");
        let other = ReadError::Radicle(radicle_ffi::error::RadicleError::UnsupportedCapability { capability: "x" });
        assert_eq!(kind(other), "GetSceneFailed");
    }

    #[test]
    fn structure_names_are_left_alone_without_an_environment() {
        let structure = json!({ "editorId": "", "name": "" });
        assert_eq!(target().with_names(structure.clone(), "000800:Mod.esp"), structure);
    }
}
