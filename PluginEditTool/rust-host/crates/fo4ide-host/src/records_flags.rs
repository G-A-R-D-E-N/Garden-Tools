use std::path::Path;

use radicle_ffi::cell_read::is_placed_signature;
use radicle_ffi::cells::FormKeyData;
use radicle_ffi::plugin_edit::FlagsStatus;
use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::file_guard::FileGuard;
use crate::nif_io::back_up;
use crate::plugin_save_guard::{content_hash, game_data_dirs, refuse_game_data_write};
use crate::records_target::RecordsTarget;
use crate::rpc::{string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::workspace_session::{normalize_session_key, parse_form_key, write_plugin_checked, WorkspaceSession};
use crate::workspace_target::WorkspaceTarget;
use crate::write_guard::{detect_running_processes, evaluate_game_data_write_guard};

fn check_plugin_write_guard(plugin_path: &Path) -> Result<(), RpcError> {
    let data_dir = plugin_path.parent().unwrap_or(plugin_path);
    let running = detect_running_processes();
    let verdict = match &running {
        Ok(list) => evaluate_game_data_write_guard(plugin_path, data_dir, false, Ok(list)),
        Err(err) => evaluate_game_data_write_guard(plugin_path, data_dir, false, Err(err)),
    };
    if verdict.allowed {
        Ok(())
    } else {
        Err(RpcError::new(verdict.code, verdict.message))
    }
}

pub(crate) fn ini_archives(runtime: &RadicleRuntime, lib: &RadicleLibrary) -> radicle_ffi::Result<Vec<String>> {
    let (instance, profile) = {
        let env = runtime.env_state.read().expect("env_state lock poisoned");
        (env.instance_path.clone(), env.profile.clone())
    };
    lib.ini_archive_list(
        (!instance.is_empty()).then(|| Path::new(&instance)),
        (!profile.is_empty()).then_some(profile.as_str()),
    )
}

fn parse_form_key_list(value: Option<&Value>) -> Result<Vec<String>, RpcError> {
    let Some(val) = value else {
        return Ok(Vec::new());
    };
    match val {
        Value::Null => Ok(Vec::new()),
        Value::Array(items) => Ok(items
            .iter()
            .filter_map(Value::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(str::to_string)
            .collect()),
        Value::String(raw) if raw.trim().is_empty() => Ok(Vec::new()),
        Value::String(raw) => {
            if let Ok(Value::Array(items)) = serde_json::from_str::<Value>(raw) {
                Ok(items
                    .iter()
                    .filter_map(Value::as_str)
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .map(str::to_string)
                    .collect())
            } else {
                Ok(raw
                    .split(',')
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .map(str::to_string)
                    .collect())
            }
        }
        _ => Err(RpcError::new(
            "InvalidArgument",
            "formKeys must be an array of form key strings",
        )),
    }
}

fn parse_flag_bit(args: &[Value]) -> Result<u32, RpcError> {
    let bit_raw = args
        .get(2)
        .and_then(Value::as_i64)
        .ok_or_else(|| RpcError::new("InvalidArgument", "bit must be an integer between 0 and 31"))?;
    u32::try_from(bit_raw)
        .ok()
        .filter(|&bit| bit <= 31)
        .ok_or_else(|| RpcError::new("InvalidArgument", "bit must be an integer between 0 and 31"))
}

enum FlagOutcome {
    Changed,
    Unchanged,
}

fn record_flag_outcome(
    fresh_env: &radicle_ffi::EnvHandle,
    handle: &mut radicle_ffi::PluginHandle,
    plugin: &str,
    form_key: &str,
    mask: u32,
    value: bool,
) -> Result<FlagOutcome, String> {
    let (local_id, owner) = parse_form_key(form_key).map_err(|e| e.message)?;
    let info = fresh_env
        .record_info_in_plugin(&owner, local_id, plugin)
        .map_err(|e| e.to_string())?;
    let next_flags = if value {
        info.record_flags | mask
    } else {
        info.record_flags & !mask
    };
    if next_flags == info.record_flags {
        return Ok(FlagOutcome::Unchanged);
    }
    match handle.set_record_flags(&owner, local_id, next_flags) {
        Ok(FlagsStatus::Changed) => Ok(FlagOutcome::Changed),
        Ok(FlagsStatus::Unchanged) => Ok(FlagOutcome::Unchanged),
        Ok(status) => Err(format!("{status:?}")),
        Err(err) => Err(err.to_string()),
    }
}

fn refuse_unsaved_session(session: &WorkspaceSession) -> Result<(), RpcError> {
    if session.dirty_tracker.is_dirty() {
        return Err(RpcError::new("PluginDirty", "Plugin has unsaved edits; save or discard them first"));
    }
    if !session.unsaved_string_languages.is_empty() {
        return Err(RpcError::new(
            "UnsavedStringTables",
            "Plugin has unsaved string tables; save or discard them first",
        ));
    }
    Ok(())
}

fn reload_env(runtime: &RadicleRuntime, lib: &RadicleLibrary, path_refs: &[&Path], generation: u64) -> &'static str {
    let loaded = lib.load_env(path_refs);
    let mut guard = runtime.env_state.write().expect("env_state lock poisoned");
    let current = guard.generation == generation;
    match loaded {
        Ok(reloaded) => {
            if current {
                guard.env = Some(reloaded);
            }
            ""
        }
        Err(err) => {
            // Constraint: the old environment predates the write, so nothing may copy from it.
            if current {
                guard.env = None;
            }
            tracing::warn!(error = %err, "Reload after plugin write failed");
            " The plugin was written, but reloading it failed; reload the load order to see the change."
        }
    }
}

impl RecordsTarget {
    fn plugin_context(
        &self,
        plugin: &str,
    ) -> Result<(std::path::PathBuf, Vec<std::path::PathBuf>, u64), RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        if guard.env.is_none() {
            return Err(RpcError::new(
                "EnvironmentUnavailable",
                "Load a game or plugins first.",
            ));
        }
        let plugin_path = guard
            .plugins
            .iter()
            .find(|p| p.filename.eq_ignore_ascii_case(plugin))
            .map(|p| Path::new(&p.path).to_path_buf())
            .ok_or_else(|| {
                RpcError::new("PluginNotLoaded", format!("Plugin is not loaded: {plugin}"))
            })?;
        let paths: Vec<std::path::PathBuf> = guard
            .plugins
            .iter()
            .map(|p| Path::new(&p.path).to_path_buf())
            .collect();
        Ok((plugin_path, paths, guard.generation))
    }

    pub(crate) fn get_record_flags(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let form_key = string_arg(args, 1).trim();
        if plugin.is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        if form_key.is_empty() {
            return Err(RpcError::new("FormKeyMissing", "Record FormKey is empty"));
        }
        let (local_id, owner) = parse_form_key(form_key)?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard
            .env
            .as_ref()
            .ok_or_else(|| RpcError::new("EnvironmentUnavailable", "Load a game or plugins first."))?;
        let lib = self
            .runtime
            .library
            .as_ref()
            .ok_or_else(|| RpcError::new("RadicleUnavailable", "radicle.dll is not loaded"))?;
        let info = env
            .record_info_in_plugin(&owner, local_id, plugin)
            .map_err(|e| RpcError::new("GetRecordFlagsFailed", e.to_string()))?;
        let table: Vec<(u32, String)> = if is_placed_signature(&info.signature) {
            let key = FormKeyData { plugin: owner.clone(), local_id };
            let base = env
                .placed_reference(&key)
                .ok()
                .flatten()
                .and_then(|data| data.base)
                .and_then(|base| env.record_summary_of(&base).ok())
                .map(|summary| summary.signature);
            let mut rows: Vec<(u32, String)> = lib
                .record_flag_table(&info.signature)
                .map_err(|e| RpcError::new("GetRecordFlagsFailed", e.to_string()))?
                .into_iter()
                .map(|row| (row.bit, row.name))
                .collect();
            for (bit, name) in env
                .placed_ref_flag_rows(&info.signature, base.as_deref())
                .map_err(|e| RpcError::new("GetRecordFlagsFailed", e.to_string()))?
            {
                if !rows.iter().any(|(existing, _)| *existing == bit) {
                    rows.push((bit, name));
                }
            }
            rows.sort_by_key(|(bit, _)| *bit);
            rows
        } else {
            lib.record_flag_table(&info.signature)
                .map_err(|e| RpcError::new("GetRecordFlagsFailed", e.to_string()))?
                .into_iter()
                .map(|row| (row.bit, row.name))
                .collect()
        };
        let rows = table
            .into_iter()
            .map(|(bit, name)| {
                json!({
                    "bit": bit,
                    "name": name,
                    "set": info.record_flags & (1u32 << bit.min(31)) != 0,
                    // Constraint: deleted, partial form and compressed are never toggled as plain bits.
                    "editable": !matches!(bit, 5 | 14 | 18),
                })
            })
            .collect::<Vec<_>>();
        Ok(Value::String(
            json!({
                "formKey": form_key,
                "signature": info.signature,
                "flags": info.record_flags,
                "rows": rows,
            })
            .to_string(),
        ))
    }

    pub(crate) fn set_record_flag_bits(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        if plugin.is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        let form_keys = parse_form_key_list(args.get(1))?;
        if form_keys.is_empty() {
            return Err(RpcError::new("FormKeyMissing", "No record FormKeys were supplied"));
        }
        let bit = parse_flag_bit(args)?;
        let value = args
            .get(3)
            .and_then(Value::as_bool)
            .ok_or_else(|| RpcError::new("InvalidArgument", "value must be true or false"))?;
        let mask = 1u32 << bit;

        let (plugin_path, plugin_paths, generation) = self.plugin_context(plugin)?;
        let lib = self
            .runtime
            .library
            .as_ref()
            .ok_or_else(|| RpcError::new("RadicleUnavailable", "radicle.dll is not loaded"))?;
        let official = lib
            .is_official_plugin_name(plugin)
            .map_err(|e| RpcError::new("SetRecordFlagBitsFailed", e.to_string()))?;
        if official {
            return Err(RpcError::new(
                "OfficialPluginReadOnly",
                format!("{plugin} is an official game file and cannot be edited"),
            ));
        }
        check_plugin_write_guard(&plugin_path)?;
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        refuse_game_data_write(&plugin_path, &game_data_dirs(&self.runtime, &cfg))?;

        // Constraint: held across the write so an open session cannot save its older copy over it.
        let mut sessions = self
            .sessions
            .as_ref()
            .map(|store| store.lock().expect("workspace sessions lock poisoned"));
        let session_key = normalize_session_key(&plugin_path);
        if let Some(session) = sessions.as_ref().and_then(|open| open.get(&session_key)) {
            refuse_unsaved_session(session)?;
        }

        let path_refs: Vec<&Path> = plugin_paths.iter().map(std::path::PathBuf::as_path).collect();
        let fresh_env = lib
            .load_env(&path_refs)
            .map_err(|e| RpcError::new("SetRecordFlagBitsFailed", e.to_string()))?;
        let mut handle = lib
            .read_plugin(&plugin_path)
            .map_err(|e| RpcError::new("SetRecordFlagBitsFailed", e.to_string()))?;
        let mut changed = 0usize;
        let mut unchanged = 0usize;
        let mut skipped: Vec<Value> = Vec::new();
        for fk in &form_keys {
            match record_flag_outcome(&fresh_env, &mut handle, plugin, fk, mask, value) {
                Ok(FlagOutcome::Changed) => changed += 1,
                Ok(FlagOutcome::Unchanged) => unchanged += 1,
                Err(reason) => skipped.push(json!({ "formKey": fk, "reason": reason })),
            }
        }
        if changed > 0 {
            let history = lib
                .create_edit_history()
                .map_err(|e| RpcError::new("SetRecordFlagBitsFailed", e.to_string()))?;
            let mut staging = plugin_path.clone().into_os_string();
            staging.push(".fo4ide");
            back_up(&plugin_path, &plugin_path, Path::new(&staging)).map_err(|e| {
                RpcError::new("SetRecordFlagBitsFailed", format!("Nothing written; could not back up the plugin: {e}"))
            })?;
            write_plugin_checked(&handle, &plugin_path, true, "SetRecordFlagBitsFailed")?;
            // Constraint: a new instance, so clients holding the old sessionId get SessionChanged.
            if let Some(session) = sessions.as_mut().and_then(|open| open.get_mut(&session_key)) {
                *session = WorkspaceSession::new(session.canonical_path.clone(), handle, history);
                session.disk_hash = content_hash(&plugin_path);
            }
        }
        drop(sessions);
        let stale = if changed > 0 { reload_env(&self.runtime, lib, &path_refs, generation) } else { "" };
        let message = format!(
            "Updated bit {bit} to {value} on {changed} record(s) ({unchanged} unchanged, {} skipped).{stale}",
            skipped.len()
        );
        Ok(Value::String(
            json!({
                "changed": changed,
                "unchanged": unchanged,
                "skipped": skipped,
                "message": message,
            })
            .to_string(),
        ))
    }

    pub(crate) fn set_vwd_from_meshes(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        if plugin.is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        let apply = match args.get(1) {
            None | Some(Value::Null) => false,
            Some(Value::Bool(apply)) => *apply,
            Some(_) => return Err(RpcError::new("InvalidVwdArgument", "apply must be boolean")),
        };
        let form_keys = vwd_form_keys(args.get(2))?;
        let (plugin_path, plugin_paths, _) = self.plugin_context(plugin)?;
        let failed = |e: radicle_ffi::RadicleError| RpcError::new("SetVwdFromMeshesFailed", e.to_string());
        let lib = self
            .runtime
            .library
            .as_ref()
            .ok_or_else(|| RpcError::new("RadicleUnavailable", "radicle.dll is not loaded"))?;
        let sessions = self
            .sessions
            .clone()
            .ok_or_else(|| RpcError::new("HistoryUnavailable", "Edit sessions are not available"))?;
        if sessions
            .lock()
            .expect("workspace sessions lock poisoned")
            .get(&normalize_session_key(&plugin_path))
            .is_some_and(|session| session.dirty_tracker.is_dirty())
        {
            return Err(RpcError::new("PluginDirty", "Plugin has unsaved edits; save or discard them first"));
        }

        let file_name = |path: &std::path::PathBuf| {
            path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default()
        };
        let mut roots = FileGuard::new(self.runtime.clone(), self.settings.clone()).asset_roots();
        if let Some(folder) = plugin_path.parent().filter(|folder| !roots.iter().any(|r| r == folder)) {
            roots.push(folder.to_path_buf());
        }
        let loaded: Vec<String> = plugin_paths.iter().map(file_name).collect();
        let ini = ini_archives(&self.runtime, lib).map_err(failed)?;
        let archives = lib.archive_load_order_roots(&roots, &ini, &loaded).map_err(failed)?;
        let path_refs: Vec<&Path> = plugin_paths.iter().map(std::path::PathBuf::as_path).collect();
        let env = lib.load_env(&path_refs).map_err(failed)?;
        let request = json!({
            "plugin": file_name(&plugin_path),
            "form_keys": form_keys,
            "roots": roots.iter().map(|r| r.to_string_lossy()).collect::<Vec<_>>(),
            "archives": archives,
        })
        .to_string();
        let reply = if apply {
            WorkspaceTarget::with_sessions(self.runtime.clone(), self.settings.clone(), sessions)
                .edit_plugin(plugin, "SetVwdFromMeshesFailed", |handle| {
                    let reply = env.vwd_from_meshes(Some(handle), &request).map_err(|e| e.to_string())?;
                    let report: Value = serde_json::from_str(&reply).map_err(|e| e.to_string())?;
                    let changed = report["changed"].as_u64().unwrap_or(0) > 0;
                    Ok((reply, changed))
                })?
                .0
        } else {
            env.vwd_from_meshes(None, &request).map_err(failed)?
        };
        let mut report: Value = serde_json::from_str(&reply)
            .map_err(|e| RpcError::new("SetVwdFromMeshesFailed", e.to_string()))?;
        let count = |key: &str| report[key].as_u64().unwrap_or(0);
        let mut message = if apply {
            let changed = count("changed");
            let save = if changed > 0 { " SavePlugin to persist it." } else { "" };
            format!("Set Visible when distant on {changed} reference(s) in {plugin}.{save}")
        } else {
            let candidates = count("candidates");
            format!("{candidates} reference(s) in {plugin} would get Visible when distant. Nothing was changed.")
        };
        let unreadable = report["unreadableArchives"].as_array().map_or(0, Vec::len);
        if unreadable > 0 {
            message.push_str(&format!(
                " {unreadable} archive(s) could not be read, so some bases counted under baseHasNoDistantMesh may have a distant mesh inside them."
            ));
        }
        report["applied"] = json!(apply);
        report["message"] = json!(message);
        Ok(Value::String(report.to_string()))
    }
}

fn vwd_form_keys(filter: Option<&Value>) -> Result<Option<Vec<String>>, RpcError> {
    let items = match filter {
        None | Some(Value::Null) => return Ok(None),
        Some(Value::Array(items)) => items.as_slice(),
        Some(text @ Value::String(_)) => std::slice::from_ref(text),
        Some(_) => {
            return Err(RpcError::new("InvalidFormKey", "FormKeys must be a string or an array of strings"))
        }
    };
    items
        .iter()
        .map(|item| {
            let key = item
                .as_str()
                .ok_or_else(|| RpcError::new("InvalidFormKey", "FormKeys must be strings"))?;
            parse_form_key(key)?;
            Ok(key.trim().to_string())
        })
        .collect::<Result<_, _>>()
        .map(Some)
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use crate::records_target::RecordsTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;

    #[test]
    fn record_flags_validate_arguments_then_need_an_environment() {
        let target = RecordsTarget::new(RadicleRuntime::without_library());
        let kind = |args: &[serde_json::Value]| target.invoke("GetRecordFlags", args).unwrap_err().kind;
        assert_eq!(kind(&[json!(""), json!("000800:Mod.esp")]), "PluginMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!("")]), "FormKeyMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!("nope")]), "InvalidFormKey");
        assert_eq!(kind(&[json!("Mod.esp"), json!("000800:Mod.esp")]), "EnvironmentUnavailable");
    }

    #[test]
    fn set_record_flag_bits_validates_inputs_before_env() {
        let target = RecordsTarget::new(RadicleRuntime::without_library());
        let kind = |args: &[serde_json::Value]| target.invoke("SetRecordFlagBits", args).unwrap_err().kind;
        assert_eq!(kind(&[json!(""), json!(["000800:Mod.esp"]), json!(15), json!(true)]), "PluginMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!([]), json!(15), json!(true)]), "FormKeyMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!(["000800:Mod.esp"]), json!(32), json!(true)]), "InvalidArgument");
        assert_eq!(kind(&[json!("Mod.esp"), json!(["000800:Mod.esp"]), json!(15), json!(true)]), "EnvironmentUnavailable");
        assert_eq!(kind(&[json!("Mod.esp"), json!(["000800:Mod.esp"]), json!(15)]), "InvalidArgument");
    }

    #[test]
    fn set_record_flag_bits_refuses_a_data_plugin_under_mo2() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let (instance, game) = (dir.path().join("inst"), dir.path().join("Game"));
        let path = game.join("Data").join("Patch.esp");
        std::fs::create_dir_all(&instance).unwrap();
        std::fs::create_dir_all(game.join("Data")).unwrap();
        let ini = format!("gamePath={}\n", game.to_string_lossy().replace('\\', "/"));
        std::fs::write(instance.join("ModOrganizer.ini"), ini).unwrap();
        lib.make_empty_plugin("Patch.esp").unwrap().write_file(&path).unwrap();
        let env = lib.load_env(&[&path]).unwrap();
        {
            let mut state = runtime.env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.env = Some(env);
            state.instance_path = instance.to_string_lossy().into_owned();
        }
        let before = std::fs::read(&path).unwrap();
        let args = [json!("Patch.esp"), json!(["000800:Patch.esp"]), json!(15), json!(true)];
        let error = RecordsTarget::new(runtime.clone()).invoke("SetRecordFlagBits", &args).unwrap_err();
        assert_eq!(error.kind, "PluginReadOnly");
        assert_eq!(std::fs::read(&path).unwrap(), before);

        runtime.env_state.write().unwrap().instance_path = String::new();
        let settings = crate::settings::Settings {
            data_folder: game.join("Data").to_string_lossy().into_owned(),
            ..Default::default()
        };
        let records = RecordsTarget::new(runtime.clone()).with_settings(std::sync::Arc::new(std::sync::RwLock::new(settings)));
        assert_eq!(records.invoke("SetRecordFlagBits", &args).unwrap_err().kind, "PluginReadOnly");
        assert_eq!(std::fs::read(&path).unwrap(), before);
    }

    #[test]
    fn set_record_flag_bits_keeps_the_replaced_plugin() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Patch.esp");
        std::fs::write(&path, exterior_static_plugin()).unwrap();
        let env = lib.load_env(&[&path]).unwrap();
        {
            let mut state = runtime.env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.env = Some(env);
        }
        let before = std::fs::read(&path).unwrap();
        let args = [json!("Patch.esp"), json!(["000811:Patch.esp"]), json!(15), json!(true)];
        RecordsTarget::new(runtime.clone()).invoke("SetRecordFlagBits", &args).unwrap();
        assert_ne!(std::fs::read(&path).unwrap(), before);
        assert_eq!(std::fs::read(dir.path().join("Patch.esp.bak1")).unwrap(), before);
    }

    #[test]
    fn a_failed_reload_drops_the_stale_environment_it_wrote_over() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Patch.esp");
        lib.make_empty_plugin("Patch.esp").unwrap().write_file(&path).unwrap();
        runtime.env_state.write().unwrap().env = Some(lib.load_env(&[&path]).unwrap());
        let missing = dir.path().join("Missing.esp");
        let generation = runtime.env_state.read().unwrap().generation;

        assert!(!super::reload_env(&runtime, lib, &[&missing], generation + 1).is_empty());
        assert!(runtime.env_state.read().unwrap().env.is_some());
        assert!(!super::reload_env(&runtime, lib, &[&missing], generation).is_empty());
        assert!(runtime.env_state.read().unwrap().env.is_none());
    }

    #[test]
    fn set_vwd_from_meshes_validates_arguments_then_needs_an_environment() {
        let target = RecordsTarget::new(RadicleRuntime::without_library());
        let kind = |args: &[serde_json::Value]| target.invoke("SetVwdFromMeshes", args).unwrap_err().kind;
        assert_eq!(kind(&[json!(""), json!(false)]), "PluginMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!("yes")]), "InvalidVwdArgument");
        assert_eq!(kind(&[json!("Mod.esp"), json!(true), json!(5)]), "InvalidFormKey");
        assert_eq!(kind(&[json!("Mod.esp"), json!(true), json!(["nokey"])]), "InvalidFormKey");
        assert_eq!(kind(&[json!("Mod.esp"), json!(true)]), "EnvironmentUnavailable");
    }

    #[test]
    fn set_vwd_from_meshes_previews_and_applies_through_a_session() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Patch.esp");
        std::fs::write(&path, exterior_static_plugin()).unwrap();
        std::fs::create_dir_all(dir.path().join("meshes/test")).unwrap();
        std::fs::write(dir.path().join("meshes/test/thing_far.nif"), [0]).unwrap();
        let env = lib.load_env(&[&path]).unwrap();
        {
            let mut state = runtime.env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.env = Some(env);
        }
        let settings = crate::settings::Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Default::default()
        };
        let sessions = std::sync::Arc::<crate::workspace_session::SessionStore>::default();
        let target = RecordsTarget::new(runtime)
            .with_settings(std::sync::Arc::new(std::sync::RwLock::new(settings)))
            .with_sessions(sessions.clone());
        let args = |apply: bool| [json!("Patch.esp"), json!(apply)];
        let dirty = || sessions.lock().unwrap().values().any(|s| s.dirty_tracker.is_dirty());
        for apply in [false, true] {
            let reply = target.invoke("SetVwdFromMeshes", &args(apply)).unwrap();
            let report: serde_json::Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
            assert_eq!(report["applied"], json!(apply));
            assert_eq!(report["candidates"], json!(1));
            assert_eq!(report["changed"], json!(u8::from(apply)));
            assert!(report["formKeys"][0].as_str().unwrap().starts_with("000811:"));
            assert_eq!(report["unreadableArchives"], json!([]));
            assert_eq!(dirty(), apply);
        }
        assert_eq!(target.invoke("SetVwdFromMeshes", &args(false)).unwrap_err().kind, "PluginDirty");
        let flags = [json!("Patch.esp"), json!(["000811:Patch.esp"]), json!(15), json!(true)];
        assert_eq!(target.invoke("SetRecordFlagBits", &flags).unwrap_err().kind, "PluginDirty");
    }

    // Regression: a placed reference listing only the common header flags, or offering Deleted as a toggle.
    #[test]
    fn record_flags_use_the_placed_table_and_lock_deleted() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Patch.esp");
        std::fs::write(&path, exterior_static_plugin()).unwrap();
        runtime.env_state.write().unwrap().env = Some(lib.load_env(&[&path]).unwrap());
        let target = RecordsTarget::new(runtime);
        let rows = |key: &str| {
            let reply = target.invoke("GetRecordFlags", &[json!("Patch.esp"), json!(key)]).unwrap();
            let report: serde_json::Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
            report["rows"].as_array().unwrap().clone()
        };
        assert!(rows("000811:Patch.esp").iter().any(|r| r["name"] == "LOD Respects Enable State"));
        assert!(rows("000820:Patch.esp").iter().any(|r| r["bit"] == 5 && r["editable"] == false));
    }

    /// Exterior cell 000802 of a worldspace holding REFR 000811 of a static that names a model.
    fn exterior_static_plugin() -> Vec<u8> {
        use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord as sub};
        let hedr = [1.0f32.to_le_bytes(), 4u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
        let header = fixture_record(b"TES4", 0, 0, &sub(b"HEDR", &hedr));
        let stat = [sub(b"EDID", b"WithFar\0"), sub(b"MODL", b"test\\thing.nif\0")].concat();
        let stats = fixture_group(*b"STAT", 0, fixture_record(b"STAT", 0, 0x820, &stat));
        let grid = [1i32.to_le_bytes(), 2i32.to_le_bytes(), [0; 4]].concat();
        let cell = fixture_record(b"CELL", 0, 0x802, &[sub(b"DATA", &[2, 0]), sub(b"XCLC", &grid)].concat());
        let placed = [sub(b"NAME", &0x820u32.to_le_bytes()), sub(b"DATA", &[0; 24])].concat();
        let cell_id = 0x802u32.to_le_bytes();
        let temporary = fixture_group(cell_id, 9, fixture_record(b"REFR", 0, 0x811, &placed));
        let sub_block = fixture_group([0; 4], 5, [cell, fixture_group(cell_id, 6, temporary)].concat());
        let children = fixture_group(0x800u32.to_le_bytes(), 1, fixture_group([0; 4], 4, sub_block));
        let world = fixture_record(b"WRLD", 0, 0x800, &sub(b"EDID", b"TestWorld\0"));
        [header, stats, fixture_group(*b"WRLD", 0, [world, children].concat())].concat()
    }
}
