use radicle_ffi::cell_ops::PasteItem;
use radicle_ffi::cells::FormKeyData;
use radicle_ffi::EnvHandle;
use serde_json::{json, Value};

use crate::cell_edit_args::array_arg;
use crate::cell_edit_target::{merge, patch_file_name};
use crate::cell_session::{expected_instance, form_key_arg, form_key_text, form_key_value};
use crate::cell_target::geometry::{asset_roots_for_runtime, open_asset_stack};
use crate::cell_target::CellTarget;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_target::WorkspaceTarget;

fn editor_id_arg(args: &[Value], index: usize) -> Result<&str, RpcError> {
    let editor_id = string_arg(args, index).trim();
    if editor_id.is_empty() {
        return Err(RpcError::new("InvalidArgument", "editorId is required"));
    }
    Ok(editor_id)
}

fn navmesh_op(method: &str) -> Option<&'static str> {
    Some(match method {
        "CreateNavmesh" => "create",
        "SetNavmeshGeometry" => "setGeometry",
        "GenerateNavmesh" => "generate",
        "FinalizeNavmesh" => "finalize",
        "FindNavmeshCover" => "findCover",
        "SetNavmeshCover" => "setCover",
        "DropNavmeshToGround" => "dropToGround",
        "SinkNavmesh" => "sink",
        "DeleteNavmesh" => "delete",
        _ => return None,
    })
}

fn navmesh_params(args: &[Value], index: usize) -> Result<String, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok("{}".to_string()),
        Some(Value::String(text)) if text.trim().is_empty() => Ok("{}".to_string()),
        Some(Value::String(text)) => Ok(text.clone()),
        Some(value @ Value::Object(_)) => Ok(value.to_string()),
        Some(_) => Err(RpcError::new("InvalidArgument", "params must be a JSON object")),
    }
}

fn optional_key_arg(args: &[Value], index: usize) -> Result<Option<FormKeyData>, RpcError> {
    match string_arg(args, index).trim() {
        "" => Ok(None),
        text => form_key_value(text).map(Some),
    }
}

fn paste_item(value: &Value) -> Result<PasteItem, RpcError> {
    let invalid = || RpcError::new("InvalidArgument", "each paste item needs formKey, x, y, z, rx, ry and rz");
    let reference = form_key_value(value.get("formKey").and_then(Value::as_str).ok_or_else(invalid)?)?;
    let number = |key: &str| {
        value
            .get(key)
            .and_then(Value::as_f64)
            .map(|number| number as f32)
            .filter(|number| number.is_finite())
            .ok_or_else(invalid)
    };
    Ok(PasteItem {
        reference,
        position: [number("x")?, number("y")?, number("z")?],
        rotation: [number("rx")?, number("ry")?, number("rz")?],
    })
}

impl CellTarget {
    pub(crate) fn paste_placed_references(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let cell = form_key_arg(args, 1, "targetCell")?;
        let items = array_arg(args, 2, "items")?
            .iter()
            .map(paste_item)
            .collect::<Result<Vec<_>, _>>()?;
        if items.is_empty() {
            return Err(RpcError::new("InvalidArgument", "items must not be empty"));
        }
        let (keys, history) = self.mutate(patch, expected_instance(args, 3), "PastePlacedReferencesFailed", |plugin, env| {
            Ok((plugin.paste_placed_references(env, &cell, &items)?, true))
        })?;
        let pasted: Vec<Value> = items
            .iter()
            .zip(&keys)
            .map(|(item, key)| json!({"formKey": form_key_text(&item.reference), "newFormKey": form_key_text(key)}))
            .collect();
        Ok(merge(history, json!({"cell": form_key_text(&cell), "pasted": pasted})))
    }

    pub(crate) fn duplicate_interior_cell(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let source = form_key_arg(args, 1, "cell")?;
        let editor_id = editor_id_arg(args, 2)?;
        let newer = self.newer_load_order(patch, false)?;
        let (copy, history) = self.mutate(patch, expected_instance(args, 3), "DuplicateInteriorCellFailed", |plugin, env| {
            Ok((plugin.duplicate_interior_cell(newer.as_ref().unwrap_or(env), &source, editor_id)?, true))
        })?;
        Ok(merge(
            history,
            json!({
                "formKey": form_key_text(&copy.cell),
                "editorId": editor_id,
                "references": copy.references,
                "navmeshesSkipped": copy.navmeshes_skipped,
            }),
        ))
    }

    /// Args: patch, cell, navmesh, params JSON, sessionId.
    pub(crate) fn edit_navmesh(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let Some(op) = navmesh_op(method) else {
            return self.invoke_reads(method, args);
        };
        let patch = string_arg(args, 0);
        let cell = optional_key_arg(args, 1)?;
        let navmesh = optional_key_arg(args, 2)?;
        let params = navmesh_params(args, 3)?;
        let stack = match (op, self.runtime.library.as_ref()) {
            ("generate" | "dropToGround", Some(lib)) => {
                Some(open_asset_stack(lib, &asset_roots_for_runtime(&self.runtime))?)
            }
            _ => None,
        };
        self.navmesh_view.writing(patch);
        let (reply, history) = self.mutate(patch, expected_instance(args, 4), "NavmeshWriteFailed", |plugin, env| {
            self.navmesh_view.check(plugin, env, op, cell.as_ref(), navmesh.as_ref())?;
            let reply = plugin.edit_navmesh(env, stack.as_deref(), op, cell.as_ref(), navmesh.as_ref(), &params)?;
            Ok((reply, true))
        })?;
        let result: Value = serde_json::from_str(&reply)
            .map_err(|e| RpcError::new("NavmeshWriteFailed", e.to_string()))?;
        Ok(merge(history, result))
    }

    pub(crate) fn delete_cell(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let cell = form_key_arg(args, 1, "cell")?;
        let newer = self.newer_load_order(patch, true)?;
        let ((references, navmeshes), history) =
            self.mutate(patch, expected_instance(args, 2), "CellDeleteFailed", |plugin, env| {
                Ok((plugin.delete_cell(newer.as_ref().unwrap_or(env), &cell)?, true))
            })?;
        Ok(merge(
            history,
            json!({"formKey": form_key_text(&cell), "references": references, "navmeshes": navmeshes}),
        ))
    }

    /// The load order with unsaved edits in place; `every_open` adds clean open plugins outside it.
    pub(crate) fn newer_load_order(&self, patch: &str, every_open: bool) -> Result<Option<EnvHandle>, RpcError> {
        let Some(lib) = self.runtime.library.as_ref() else { return Ok(None) };
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        if guard.env.is_none() {
            return Ok(None);
        }
        WorkspaceTarget::with_sessions(self.runtime.clone(), self.settings.clone(), self.sessions.clone())
            .session_load_order(lib, &guard, patch_file_name(patch), every_open)
    }

    pub(crate) fn create_worldspace(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let editor_id = editor_id_arg(args, 1)?;
        let ((worldspace, persistent), history) =
            self.mutate(patch, expected_instance(args, 2), "WorldspaceCreateFailed", |plugin, _| {
                Ok((plugin.create_worldspace(editor_id)?, true))
            })?;
        Ok(merge(
            history,
            json!({
                "worldspace": form_key_text(&worldspace),
                "persistentCell": form_key_text(&persistent),
                "editorId": editor_id,
            }),
        ))
    }
}

#[cfg(test)]
mod tests {
    use std::path::Path;
    use std::sync::{Arc, RwLock};

    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_session::SessionStore;

    #[test]
    fn paste_items_need_a_key_and_a_full_transform() {
        let item = json!({"formKey": "000800:Patch.esp", "x": 1, "y": 2, "z": 3, "rx": 0, "ry": 0, "rz": 0});
        let parsed = paste_item(&item).expect("valid item");
        assert_eq!(parsed.position, [1.0, 2.0, 3.0]);
        assert!(paste_item(&json!({"formKey": "000800:Patch.esp", "x": 1})).is_err());
    }

    // Regression: an object `params` from an MCP client was silently replaced by "{}".
    #[test]
    fn navmesh_params_keep_an_object_and_refuse_other_shapes() {
        let params = |value: Value| navmesh_params(&[value], 0);
        assert_eq!(params(json!({"cellSize": 16})).unwrap(), r#"{"cellSize":16}"#);
        assert_eq!(params(json!(r#"{"reach":64}"#)).unwrap(), r#"{"reach":64}"#);
        assert_eq!(params(Value::Null).unwrap(), "{}");
        assert_eq!(params(json!(" ")).unwrap(), "{}");
        assert_eq!(params(json!([1, 2])).unwrap_err().kind, "InvalidArgument");
    }

    #[test]
    fn an_override_in_a_clean_plugin_outside_the_load_order_blocks_a_cell_delete() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let patch = dir.path().join("Patch.esp");
        let mut cfg = Settings::default();
        cfg.output_folder = dir.path().to_string_lossy().into_owned();
        let sessions = Arc::new(SessionStore::default());
        let cells = CellTarget::with_sessions(runtime.clone(), sessions.clone());
        let files = WorkspaceTarget::with_sessions(runtime.clone(), Arc::new(RwLock::new(cfg)), sessions);
        let load_patch = || {
            let env = runtime.library.as_ref().unwrap().load_env(std::slice::from_ref(&patch)).unwrap();
            let mut state = runtime.env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.env = Some(env);
        };
        let open = |name: &str| {
            let path = json!(dir.path().join(name).to_string_lossy());
            files.invoke("CreateEmptyPlugin", &[path.clone()]).unwrap();
            files.invoke("OpenPlugin", &[path]).unwrap()["sessionId"].clone()
        };

        let session = open("Patch.esp");
        load_patch();
        let args = [json!("Patch.esp"), json!("Shared"), session.clone()];
        let cell = cells.invoke("CreateInteriorCell", &args).unwrap()["formKey"].clone();
        files.invoke("SavePlugin", &[json!("Patch.esp")]).unwrap();
        load_patch();

        let dependent = open("Dependent.esp");
        let args = [cell.clone(), json!("Dependent.esp"), json!({"Flags": 1}), dependent];
        cells.invoke("SetCellProperties", &args).unwrap();
        files.invoke("SavePlugin", &[json!("Dependent.esp")]).unwrap();

        let err = cells.invoke("DeleteCell", &[json!("Patch.esp"), cell, session]).unwrap_err();
        assert_eq!(err.kind, "CellDeleteFailed");
        assert!(err.message.contains("Dependent.esp overrides"), "{}", err.message);
    }
}
