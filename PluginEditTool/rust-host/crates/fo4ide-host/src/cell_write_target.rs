use radicle_ffi::plugin_edit::CopyStatus;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Value};

use crate::cell_edit_args::object_arg;
use crate::cell_edit_target::{merge, patch_file_name, place_with_owner_masters};
use crate::cell_read_target::needs_env;
use crate::cell_session::{expected_instance, form_key_arg, form_key_text, rpc_error, session_key};
use crate::cell_target::CellTarget;
use crate::cell_tools_target::{workshop_report, workshop_request};
use crate::cell_tools_args::{
    batch_action, batch_selection, cleanup_request, key_value, heightmap_options, optional_key_value,
};
use crate::rpc::{bool_arg, string_arg, RpcError};

/// Part of the refusal in `c_api_world_region_edit.cpp:radicle_plugin_set_region`.
const STRING_ID_REFUSAL: &str = "string-table ID";

fn refused(code: &'static str, detail: impl Into<String>) -> RadicleError {
    RadicleError::Refused { code, detail: detail.into() }
}

fn result_json(code: &'static str, text: &str) -> Result<Value, RadicleError> {
    serde_json::from_str(text).map_err(|e| refused(code, e.to_string()))
}

impl CellTarget {
    pub(crate) fn invoke_writes(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "ApplyPlacedBatch" => self.apply_placed_batch(args),
            "ApplyMultibound" => self.apply_multibound(args),
            "CreateCollection" => self.create_collection(args),
            "ApplyWorkshopSetup" => self.apply_workshop_setup(args),
            "ApplyCellCleanup" => self.apply_cell_cleanup(args),
            "CreateAuthoredReference" => self.create_authored_reference(args),
            "SetRegion" => self.set_region(args),
            "CreateRegion" => self.create_region(args),
            "ImportWorldHeightmap" => self.import_heightmap(args),
            _ => Err(RpcError::unknown_method("cell", method)),
        }
    }

    fn apply_placed_batch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let patch = string_arg(args, 0);
        let request = object_arg(args, 1, "request")?;
        let selection = batch_selection(&request)?;
        let action = batch_action(&request)?;
        let apply = |plugin: &mut PluginHandle, env: &EnvHandle| -> Result<_, RadicleError> {
            let targets = env.collect_batch_targets(&selection)?.references;
            if targets.is_empty() {
                return Err(refused("BatchNothingMatched", "No placed reference matched the batch"));
            }
            let limit = env.batch_target_limit()?;
            if targets.len() > limit {
                let detail = format!("The batch matches more than {limit} references; narrow it");
                return Err(refused("BatchTooLarge", detail));
            }
            let parent = action.enable_parent.as_ref().and_then(Option::as_ref).map(|p| &p.0);
            let layer = action.layer.as_ref().and_then(Option::as_ref);
            let links = [action.replace_base.as_ref(), parent, layer];
            let owners = links.into_iter().flatten().map(|k| k.plugin.as_str());
            let (changed, skipped) = place_with_owner_masters(plugin, env, patch_file_name(patch), owners, |plugin| {
                plugin.apply_placed_batch(env, &targets, &action)
            })?;
            Ok(((targets.len(), changed, skipped), changed > 0))
        };
        let ((matched, changed, skipped), history) =
            self.mutate(patch, expected_instance(args, 2), "BatchApplyFailed", apply)?;
        Ok(merge(history, json!({"matched": matched, "changed": changed, "skipped": skipped})))
    }

    fn apply_cell_cleanup(&self, args: &[Value]) -> Result<Value, RpcError> {
        const FAILED: &str = "CellCleanupFailed";
        let (cell_id, patch, options) = cleanup_request(args)?;
        let cell = self.with_state(|env, _| Self::cell_from_id(env, &cell_id))?;
        let (mut plan, history) = self.mutate(&patch, expected_instance(args, 5), FAILED, |plugin, env| {
            let text = env.plan_cell_cleanup_json(&cell, &options)?;
            let mut plan = result_json(FAILED, &text)?;
            let removed = plugin.apply_cell_cleanup(env, &cell, &options)?;
            plan["removed"] = json!(removed);
            Ok((plan, removed > 0))
        })?;
        plan["plugin"] = json!(patch);
        Ok(merge(history, plan))
    }

    fn import_heightmap(&self, args: &[Value]) -> Result<Value, RpcError> {
        const FAILED: &str = "HeightmapImportFailed";
        let id = string_arg(args, 0).trim();
        let patch = string_arg(args, 1);
        let path = string_arg(args, 2).trim();
        if id.is_empty() || patch.is_empty() || path.is_empty() {
            let detail = "ImportWorldHeightmap requires a worldspace, patch plugin and image file path";
            return Err(RpcError::new("HeightmapArgumentsMissing", detail));
        }
        let options = heightmap_options(args.get(3))?;
        let world = self.with_state(|env, _| Self::world_from_id(env, id))?;
        let run = |plugin: &mut PluginHandle, env: &EnvHandle, apply: bool| -> Result<Value, RadicleError> {
            let text = plugin.import_world_heightmap_json(env, &world, path, &options, apply)?;
            result_json(FAILED, &text)
        };
        if !bool_arg(args, 4) {
            let failed = |e: RadicleError| rpc_error(FAILED, &e);
            return self.with_state(|env, _| {
                let lib = self.runtime.library.as_ref().ok_or_else(needs_env)?;
                let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
                let mut plugin = sessions[&session_key(&sessions, patch)?].snapshot_plugin(lib)?;
                run(&mut plugin, env, false).map_err(failed)
            });
        }
        let (report, history) = self.mutate(patch, expected_instance(args, 5), FAILED, |plugin, env| {
            let report = run(plugin, env, true)?;
            let changed = report["applied"] == true;
            Ok((report, changed))
        })?;
        Ok(merge(history, report))
    }

    fn set_region(&self, args: &[Value]) -> Result<Value, RpcError> {
        let region = form_key_arg(args, 0, "region")?;
        let patch = string_arg(args, 1);
        let mut changes = object_arg(args, 2, "changes")?;
        let origin = self.localized_region(&region, patch)?;
        if let Some(origin) = &origin {
            self.inline_map_names(origin, &mut changes)?;
        }
        let has_entries = changes.contains_key("entries");
        let changes = Value::Object(changes).to_string();
        let write = |source: Option<(PluginHandle, String)>| {
            self.mutate(patch, expected_instance(args, 3), "RegionWriteFailed", |plugin, env| {
                let Some((source, name)) = &source else {
                    return Ok((plugin.set_region(env, &region, &changes)?, true));
                };
                let owners = [name.as_str()];
                let from = place_with_owner_masters(plugin, env, patch_file_name(patch), owners, |plugin| {
                    let status = plugin.copy_record(source, false, &region.plugin, region.local_id, false)?;
                    let from = plugin.set_region(env, &region, &changes)?;
                    Ok(if status == CopyStatus::Inserted { name.clone() } else { from })
                })?;
                Ok((from, true))
            })
        };
        let (copied_from, history) = match (write(None), origin) {
            // Constraint: our copy must precede set_region, because Radicle's own carries only the string ID.
            (Err(error), Some(origin)) if !has_entries && error.message.contains(STRING_ID_REFUSAL) => {
                write(Some((self.region_copy_source(&origin)?, origin.name)))?
            }
            (result, _) => result?,
        };
        let reply = json!({ "formKey": string_arg(args, 0), "copiedFrom": copied_from });
        Ok(merge(history, reply))
    }

    fn create_region(&self, args: &[Value]) -> Result<Value, RpcError> {
        let worldspace = form_key_arg(args, 0, "worldspace")?;
        let patch = string_arg(args, 1);
        let editor_id = string_arg(args, 2);
        let (key, history) =
            self.mutate(patch, expected_instance(args, 3), "RegionCreateFailed", |plugin, env| {
                Ok((plugin.create_region(env, &worldspace, editor_id)?, true))
            })?;
        let reply = json!({ "formKey": form_key_text(&key), "worldspace": string_arg(args, 0) });
        Ok(merge(history, reply))
    }

    fn create_authored_reference(&self, args: &[Value]) -> Result<Value, RpcError> {
        const FAILED: &str = "AuthoringCreateFailed";
        let patch = string_arg(args, 0);
        let request = Value::Object(object_arg(args, 1, "request")?).to_string();
        let (out, history) = self.mutate(patch, expected_instance(args, 2), FAILED, |plugin, env| {
            Ok((result_json(FAILED, &plugin.create_authored_reference_json(env, &request)?)?, true))
        })?;
        Ok(merge(history, out))
    }

    fn apply_multibound(&self, args: &[Value]) -> Result<Value, RpcError> {
        const CODE: &str = "AuthoringArgumentsInvalid";
        let patch = string_arg(args, 0);
        let request = object_arg(args, 1, "request")?;
        let multibound = optional_key_value(request.get("multibound"), CODE, "multibound")?;
        let references = request.get("references").and_then(Value::as_array);
        let references = references
            .ok_or_else(|| RpcError::new(CODE, "ApplyMultibound needs a references array"))?
            .iter()
            .map(|item| key_value(Some(item), CODE, "references item"))
            .collect::<Result<Vec<_>, _>>()?;
        let ((changed, skipped), history) =
            self.mutate(patch, expected_instance(args, 2), "MultiboundAssignFailed", |plugin, env| {
                let owner = multibound.as_ref().map(|key| key.plugin.as_str());
                let (changed, skipped) = place_with_owner_masters(plugin, env, patch_file_name(patch), owner, |plugin| {
                    plugin.assign_multibound(env, multibound.as_ref(), &references)
                })?;
                Ok(((changed, skipped), changed > 0))
            })?;
        let skipped: Value = serde_json::from_str(&skipped)
            .map_err(|e| RpcError::new("MultiboundAssignFailed", e.to_string()))?;
        Ok(merge(history, json!({"changed": changed, "skipped": skipped})))
    }

    fn create_collection(&self, args: &[Value]) -> Result<Value, RpcError> {
        const FAILED: &str = "CollectionCreateFailed";
        let patch = string_arg(args, 0);
        let request = Value::Object(object_arg(args, 1, "request")?).to_string();
        let (out, history) = self.mutate(patch, expected_instance(args, 2), FAILED, |plugin, env| {
            let plan = result_json(FAILED, &env.plan_collection_json(&request)?)?;
            let members = plan["members"].as_array().into_iter().flatten();
            let bases = members.filter_map(|m| m["base"].as_str()?.split_once(':').map(|(_, owner)| owner));
            let created = place_with_owner_masters(plugin, env, patch_file_name(patch), bases, |plugin| {
                plugin.create_collection_json(env, &request)
            })?;
            Ok((result_json(FAILED, &created)?, true))
        })?;
        Ok(merge(history, out))
    }

    fn apply_workshop_setup(&self, args: &[Value]) -> Result<Value, RpcError> {
        const FAILED: &str = "WorkshopApplyFailed";
        let patch = string_arg(args, 0);
        let request = object_arg(args, 1, "request")?;
        let (setup, context) = self.with_state(|env, _| workshop_request(env, &request))?;
        let (report, history) = self.mutate(patch, expected_instance(args, 2), FAILED, |plugin, env| {
            let links = [Some(&setup.primitive_keyword), setup.primitive.as_ref(),
                         setup.location.as_ref(), setup.primitive_base.as_ref()];
            let owners = links.into_iter().flatten().map(|k| k.plugin.as_str());
            let report = place_with_owner_masters(plugin, env, patch_file_name(patch), owners, |plugin| {
                plugin.apply_workshop_setup_json(env, &setup)
            })?;
            let report = result_json(FAILED, &report)?;
            let changed = report["issues"].as_array().into_iter().flatten().any(|i| i["fixed"] == true);
            Ok((report, changed))
        })?;
        Ok(merge(history, workshop_report(report, &context)))
    }
}

#[cfg(test)]
#[path = "cell_write_target_tests.rs"]
mod tests;
