use std::collections::HashMap;
use std::path::{Path, PathBuf};

use radicle_ffi::plugin_tools::{FaceGenRequest, SorterRequest};
use radicle_ffi::{EnvHandle, PluginHandle};
use serde_json::{json, Value};

use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_create::is_plugin_file_name;
use crate::workspace_session::{normalize_session_key, write_plugin_checked, WorkspaceSession};
use crate::workspace_target::WorkspaceTarget;
use crate::write_guard::{is_path_inside_directory, is_path_writable_under};

type Reply = Result<Value, RpcError>;

pub(crate) fn invoke(ws: &WorkspaceTarget, method: &str, args: &[Value]) -> Option<Reply> {
    Some(match method {
        "AddMasters" => add_masters(ws, args),
        "UpdateOnam" => update_onam(ws, args),
        "RenumberPluginFormIds" => renumber(ws, args),
        "InjectFormsIntoMaster" => inject(ws, args),
        "MarkModified" => mark_modified(ws, args),
        "RebuildLocationRefs" => location_refs(ws, args),
        "CreateSeqFile" => create_seq(ws, args),
        "ExportPluginText" => export_text(ws, args, false),
        "ExportPluginYaml" => export_text(ws, args, true),
        "ImportPluginText" => import_text(ws, args),
        "ExportFaceGen" => face_gen(ws, args, true),
        "FaceGenStatus" => face_gen(ws, args, false),
        "BuildSorterPatch" => item_sorter(ws, args),
        "ExportInnr" => export_innr(ws, args),
        "GetPluginWorklist" => worklist(ws, args),
        _ => return None,
    })
}

pub(crate) fn required<'a>(args: &'a [Value], index: usize, kind: &str, message: &str) -> Result<&'a str, RpcError> {
    let value = string_arg(args, index).trim();
    if value.is_empty() {
        return Err(RpcError::new(kind, message));
    }
    Ok(value)
}

fn policy(ws: &WorkspaceTarget) -> OutputPolicy {
    OutputPolicy::new(ws.runtime.clone(), ws.settings.clone())
}

pub(crate) fn loaded(env: Option<&EnvHandle>) -> Result<&EnvHandle, RpcError> {
    env.ok_or_else(|| RpcError::new("PluginBackendUnavailable", "Load a game or plugins first."))
}

fn with_env<T>(
    ws: &WorkspaceTarget,
    read: impl FnOnce(&LoadedEnvironmentState, &EnvHandle) -> Result<T, RpcError>,
) -> Result<T, RpcError> {
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let env = loaded(guard.env.as_ref())?;
    read(&guard, env)
}

/// Radicle answers `{"refused":{code,message}}` or `{"reply":..,"changed":bool}`.
pub(crate) fn answer(kind: &str, json: radicle_ffi::error::Result<String>) -> Reply {
    let fail = |e: String| RpcError::new(kind, e);
    let json = json.map_err(|e| fail(e.to_string()))?;
    let value: Value = serde_json::from_str(&json).map_err(|e| fail(e.to_string()))?;
    match value.get("refused") {
        Some(refused) => Err(RpcError::new(
            refused["code"].as_str().unwrap_or(kind),
            refused["message"].as_str().unwrap_or_default(),
        )),
        None => Ok(value),
    }
}

pub(crate) fn split(mut answer: Value) -> (Value, bool) {
    let changed = answer["changed"].as_bool().unwrap_or(false);
    (answer["reply"].take(), changed)
}

/// Radicle reads other plugins from disk, so their unsaved edits would be missed or masked.
fn refuse_unsaved(sessions: &HashMap<String, WorkspaceSession>, read: &[String]) -> Result<(), RpcError> {
    for session in sessions.values().filter(|session| session.dirty_tracker.is_dirty()) {
        let name = WorkspaceTarget::plugin_filename(&session.canonical_path);
        if read.iter().any(|other| other.eq_ignore_ascii_case(&name)) {
            let message = format!("{name} has unsaved edits; save or discard them first");
            return Err(RpcError::new("PluginDirty", message));
        }
    }
    Ok(())
}

pub(crate) fn refuse_unsaved_in(
    ws: &WorkspaceTarget,
    names: impl FnOnce(&LoadedEnvironmentState) -> Vec<String>,
) -> Result<(), RpcError> {
    let state = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let names = names(&state);
    let sessions = ws.sessions.lock().expect("workspace sessions lock poisoned");
    refuse_unsaved(&sessions, &names)
}

pub(crate) fn other_loaded(state: &LoadedEnvironmentState, target: &str) -> Vec<String> {
    let names = state.plugins.iter().map(|info| info.filename.clone());
    names.filter(|name| !name.eq_ignore_ascii_case(target)).collect()
}

/// One undoable session edit; Radicle leaves the plugin untouched unless it reports a change.
fn edit(
    ws: &WorkspaceTarget,
    plugin: &str,
    kind: &str,
    run: impl FnOnce(Option<&EnvHandle>, &mut PluginHandle) -> Reply,
) -> Reply {
    edit_reading(ws, plugin, kind, |_, _| Ok(Vec::new()), run)
}

/// `read` names the other plugins Radicle takes from disk; a dirty one refuses the edit.
fn edit_reading(
    ws: &WorkspaceTarget,
    plugin: &str,
    kind: &str,
    read: impl FnOnce(&LoadedEnvironmentState, &PluginHandle) -> Result<Vec<String>, RpcError>,
    run: impl FnOnce(Option<&EnvHandle>, &mut PluginHandle) -> Reply,
) -> Reply {
    let path = ws.resolve_plugin_path(plugin)?;
    let (lib, _) = ws.preflight_plugin_edit(&path, kind)?;
    // Constraint: env_state is locked before sessions, never after.
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let mut sessions = ws.sessions.lock().expect("workspace sessions lock poisoned");
    let names = read(&guard, &ws.ensure_session_open(&mut sessions, &path)?.plugin)?;
    refuse_unsaved(&sessions, &names)?;
    let session = ws.ensure_session_open(&mut sessions, &path)?;
    session.run_transactional_rpc(lib, |target| run(guard.env.as_ref(), target).map(split))
}

fn add_masters(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "AddMastersFailed";
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    let csv = required(args, 1, "MastersMissing", "No master filenames were supplied")?;
    edit(ws, plugin, KIND, |env, target| {
        answer(KIND, target.add_masters_in_load_order(loaded(env)?, csv))
    })
}

fn update_onam(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "UpdateOnamFailed";
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    edit(ws, plugin, KIND, |_, target| answer(KIND, target.refresh_onam()))
}

fn renumber(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "RenumberPluginFailed";
    const MISSING: &str = "RenumberPluginFormIds requires plugin name and starting hexadecimal FormID";
    let plugin = required(args, 0, "RenumberPluginArgumentsMissing", MISSING)?;
    let start = required(args, 1, "RenumberPluginArgumentsMissing", MISSING)?;
    let apply = bool_arg(args, 2);
    edit(ws, plugin, KIND, |_, target| answer(KIND, target.renumber_native(start, apply)))
}

fn inject(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "InjectPluginFailed";
    const MISSING: &str = "InjectFormsIntoMaster requires plugin, master and starting hexadecimal id";
    let plugin = required(args, 0, "InjectArgumentsMissing", MISSING)?;
    let master = required(args, 1, "InjectArgumentsMissing", MISSING)?;
    let start = required(args, 2, "InjectArgumentsMissing", MISSING)?;
    let apply = bool_arg(args, 3);
    let owner = WorkspaceTarget::plugin_filename(Path::new(master));
    edit_reading(ws, plugin, KIND, |_, _| Ok(vec![owner]), |env, target| {
        answer(KIND, target.inject_native(loaded(env)?, master, start, apply))
    })
}

fn mark_modified(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    let reply = json!({ "ok": true, "plugin": plugin, "pending": true }).to_string();
    edit(ws, plugin, "MarkModifiedFailed", |_, _| Ok(json!({ "reply": reply, "changed": true })))
}

fn location_refs(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "LocationRefsRebuildFailed";
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    let masters = |_: &LoadedEnvironmentState, target: &PluginHandle| {
        target.masters().map_err(|e| RpcError::new(KIND, e.to_string()))
    };
    edit_reading(ws, plugin, KIND, masters, |env, target| {
        answer(KIND, target.rebuild_location_refs(loaded(env)?))
    })
}

/// The SEQ folder, `Seq` beside the plugin by default, never outside the plugin's own folder.
fn seq_output_dir(plugin_path: &Path, requested: &str) -> Result<PathBuf, RpcError> {
    let root = plugin_path.parent().ok_or_else(|| {
        RpcError::new("SeqOutputPathInvalid", "Could not resolve the loaded plugin directory")
    })?;
    let requested = requested.trim();
    let output = root.join(if requested.is_empty() { "Seq" } else { requested });
    if !is_path_writable_under(&output, root) {
        return Err(RpcError::new(
            "SeqOutputPathNotAllowed",
            "SEQ output must stay inside the loaded plugin's directory",
        ));
    }
    Ok(output)
}

fn create_seq(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "SeqWriteFailed";
    let plugin = required(args, 0, "PluginMissing", "CreateSeqFile requires a plugin name")?;
    let path = ws.resolve_plugin_path(plugin)?;
    ws.preflight_plugin_edit(&path, KIND)?;
    let source = ws.read_source_plugin(plugin)?;
    let masters = source.masters().map_err(|e| RpcError::new(KIND, e.to_string()))?;
    refuse_unsaved_in(ws, |_| masters)?;
    let output = seq_output_dir(&path, string_arg(args, 1))?;
    policy(ws).check_write_guard(&output, false)?;
    with_env(ws, |_, env| answer(KIND, source.write_seq(env, &output))).map(|a| split(a).0)
}

fn export_target(ws: &WorkspaceTarget, raw: &str) -> Result<PathBuf, RpcError> {
    let dir = PathBuf::from(raw);
    if !dir.is_absolute() {
        return Err(RpcError::new(
            "OutputNotAbsolute",
            format!("output_dir must be an absolute folder path: {raw}"),
        ));
    }
    if ws.game_data_dirs().iter().any(|data| is_path_inside_directory(&dir, data)) {
        return Err(RpcError::new(
            "SavePathNotAllowed",
            format!("Refusing to export into the game Data folder: {raw}"),
        ));
    }
    policy(ws).ensure_inside_roots(&dir)?;
    Ok(dir)
}

fn export_text(ws: &WorkspaceTarget, args: &[Value], yaml: bool) -> Reply {
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    let raw = required(args, 1, "OutputMissing", "output_dir is empty")?;
    let labels = match args.get(2) {
        None | Some(Value::Null) => false,
        Some(Value::Bool(value)) => *value,
        Some(_) => return Err(RpcError::new("InvalidSchemaLabelsFlag", "schema_labels must be boolean")),
    };
    let source = ws.read_source_plugin(plugin)?;
    let dir = export_target(ws, raw)?;
    let written = if yaml { source.export_yaml(&dir, labels) } else { source.export_text(&dir, labels) };
    let written = written
        .map_err(|e| RpcError::new("TextExportFailed", e.to_string()))?;
    Ok(Value::String(format!("Exported '{plugin}' to '{written}'. The plugin itself was not changed.")))
}

/// Loaded and open plugin files, the only ones an import may sit beside and never replace.
fn known_plugins(ws: &WorkspaceTarget) -> Vec<PathBuf> {
    let mut paths: Vec<PathBuf> = {
        let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
        guard.plugins.iter().map(|info| PathBuf::from(&info.path)).collect()
    };
    let sessions = ws.sessions.lock().expect("workspace sessions lock poisoned");
    paths.extend(sessions.values().map(|session| session.canonical_path.clone()));
    paths
}

fn import_refusal(raw: &str, output: &Path) -> Result<(), RpcError> {
    let denied = |message: String| Err(RpcError::new("SavePathNotAllowed", message));
    if !output.is_absolute() {
        return Err(RpcError::new(
            "OutputNotAbsolute",
            format!("output_path must be an absolute file path: {raw}"),
        ));
    }
    let name = output.file_name().and_then(|n| n.to_str()).unwrap_or("");
    if !is_plugin_file_name(name) {
        return denied(format!("output_path must be a .esp, .esm or .esl file: {raw}"));
    }
    Ok(())
}

fn import_destination(ws: &WorkspaceTarget, raw: &str) -> Result<PathBuf, RpcError> {
    let output = PathBuf::from(raw);
    import_refusal(raw, &output)?;
    let lib = ws.require_library()?;
    let name = WorkspaceTarget::plugin_filename(&output);
    let official = lib
        .is_official_plugin_name(&name)
        .map_err(|e| RpcError::new("TextImportFailed", e.to_string()))?;
    if official {
        return Err(RpcError::new(
            "SavePathNotAllowed",
            format!("Refusing to write an official or Creation Club plugin name: {name}"),
        ));
    }
    let output = ws.validate_path_in_roots(raw)?;
    let known = known_plugins(ws);
    let key = normalize_session_key(&output);
    if known.iter().any(|path| normalize_session_key(path) == key) {
        return Err(RpcError::new(
            "OutputIsLoadedPlugin",
            format!("Refusing to overwrite a loaded plugin's file: {raw}"),
        ));
    }
    let folder = output.parent().map(normalize_session_key);
    if !known.iter().any(|path| path.parent().map(normalize_session_key) == folder) {
        return Err(RpcError::new(
            "SavePathNotAllowed",
            format!("Refusing to write: output must be a .esp/.esm/.esl inside a directory hosting a trusted, editable loaded plugin: {raw}"),
        ));
    }
    policy(ws).check_write_guard(&output, false)?;
    Ok(output)
}

fn import_text(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "TextImportFailed";
    let text_dir = required(args, 0, "SourceMissing", "text_dir is empty")?;
    let raw = required(args, 1, "OutputMissing", "output_path is empty")?;
    let overwrite = match args.get(2) {
        None | Some(Value::Null) => false,
        Some(Value::Bool(value)) => *value,
        Some(_) => return Err(RpcError::new("InvalidOverwriteFlag", "overwrite must be boolean")),
    };
    if !Path::new(text_dir).is_dir() {
        return Err(RpcError::new("SourceNotFound", format!("Text folder not found: {text_dir}")));
    }
    let output = import_destination(ws, raw)?;
    if output.exists() && !overwrite {
        return Err(RpcError::new(
            "OutputExists",
            format!("Output file exists; pass overwrite=true to replace it: {raw}"),
        ));
    }
    let plugin = ws
        .require_library()?
        .import_plugin_text(Path::new(text_dir))
        .map_err(|e| RpcError::new(KIND, e.to_string()))?;
    write_plugin_checked(&plugin, &output, overwrite, KIND)?;
    let size = std::fs::metadata(&output).map(|m| format!(" ({} bytes)", m.len())).unwrap_or_default();
    Ok(Value::String(format!(
        "Rebuilt '{}' from '{text_dir}'{size}. Open it with open_plugin to edit it.",
        output.display()
    )))
}

fn face_gen_output(ws: &WorkspaceTarget, data: &Path, requested: &str) -> Result<PathBuf, RpcError> {
    let requested = requested.trim();
    let output = if requested.is_empty() { data.to_path_buf() } else { data.join(requested) };
    if !is_path_writable_under(&output, data) {
        return Err(RpcError::new(
            "FaceGenOutputNotAllowed",
            "FaceGen output must stay inside the Data directory",
        ));
    }
    let policy = policy(ws);
    policy.ensure_inside_roots(&output)?;
    policy.check_write_guard(&output, false)?;
    Ok(output)
}

fn face_gen(ws: &WorkspaceTarget, args: &[Value], write: bool) -> Reply {
    let kind = if write { "FaceGenExportFailed" } else { "FaceGenStatusFailed" };
    let plugin = required(args, 0, "PluginMissing", "FaceGen needs a plugin name")?;
    let keys = match args.get(1) {
        None | Some(Value::Null) => String::new(),
        Some(Value::String(text)) => text.clone(),
        Some(other) => other.to_string(),
    };
    if write {
        refuse_unsaved_in(ws, |state| state.plugins.iter().map(|info| info.filename.clone()).collect())?;
    }
    let data = ws
        .active_game_data_dir()
        .ok_or_else(|| RpcError::new("DataDirectoryMissing", "The game Data directory is not set"))?;
    let output = if write {
        face_gen_output(ws, &data, string_arg(args, 2))?.to_string_lossy().into_owned()
    } else {
        String::new()
    };
    let data_dir = data.to_string_lossy();
    let request = FaceGenRequest {
        plugin_name: plugin,
        form_keys_json: &keys,
        data_dir: &data_dir,
        output_dir: &output,
    };
    with_env(ws, |_, env| answer(kind, env.facegen_run(&request, write))).map(|a| split(a).0)
}

struct SorterArgs {
    patch: String,
    style: String,
    plugins: String,
    excluded: String,
    rules_path: String,
    language: String,
    data_dir: String,
    dry_run: bool,
}

fn sorter_args(ws: &WorkspaceTarget, args: &[Value]) -> Result<SorterArgs, RpcError> {
    let dry_run = match args.get(6) {
        None | Some(Value::Null) => true,
        Some(Value::Bool(value)) => *value,
        Some(_) => return Err(RpcError::new("InvalidDryRunFlag", "dry_run must be boolean")),
    };
    let patch = required(args, 0, "PatchPluginMissing", "Provide patch_plugin.")?;
    let rules = string_arg(args, 4).trim();
    let rules_path = if rules.is_empty() {
        String::new()
    } else {
        ws.validate_path_in_roots(rules)?.to_string_lossy().into_owned()
    };
    Ok(SorterArgs {
        patch: crate::patch_rpc::patch_name(patch)?,
        style: string_arg(args, 1).to_string(),
        plugins: string_arg(args, 2).to_string(),
        excluded: string_arg(args, 3).to_string(),
        rules_path,
        language: string_arg(args, 5).to_string(),
        data_dir: ws
            .active_game_data_dir()
            .map(|dir| dir.to_string_lossy().into_owned())
            .unwrap_or_default(),
        dry_run,
    })
}

impl SorterArgs {
    fn request(&self) -> SorterRequest<'_> {
        SorterRequest {
            patch_name: &self.patch,
            style: &self.style,
            plugins_csv: &self.plugins,
            excluded_csv: &self.excluded,
            rules_path: &self.rules_path,
            language: &self.language,
            data_dir: &self.data_dir,
        }
    }
}

fn item_sorter(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    const KIND: &str = "SorterPatchFailed";
    let sorter = sorter_args(ws, args)?;
    if !sorter.dry_run {
        // Constraint: refused before the patch is created, so no file is left behind.
        refuse_unsaved_in(ws, |state| other_loaded(state, &sorter.patch))?;
    }
    let preview = with_env(ws, |_, env| answer(KIND, env.item_sorter(&sorter.request(), None)))?;
    if sorter.dry_run {
        return Ok(split(preview).0);
    }
    // Checked before the patch is created, so an empty plan leaves no file behind.
    if preview["planned"].as_u64().unwrap_or(0) == 0 {
        return Ok(Value::String(
            "Nothing to tag: no item name needs a tag with these rules and scope.".to_string(),
        ));
    }
    ws.ensure_patch_plugin(&sorter.patch)?;
    let path = ws.resolve_plugin_path(&sorter.patch)?;
    ws.refuse_localized_patch(&path)?;
    let others = |state: &LoadedEnvironmentState, _: &PluginHandle| Ok(other_loaded(state, &sorter.patch));
    edit_reading(ws, &sorter.patch, KIND, others, |env, target| {
        answer(KIND, loaded(env)?.item_sorter(&sorter.request(), Some(target)))
    })
}

fn export_innr(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let plugins = required(args, 0, "InnrNeedsSources", "Choose at least one plugin to export.")?;
    with_env(ws, |_, env| answer("ExportInnrFailed", env.export_innr(plugins))).map(|a| split(a).0)
}

fn worklist_filter(raw: &str) -> Result<String, RpcError> {
    let filter = raw.trim().to_ascii_lowercase();
    if ["", "all", "added", "overrides", "winning", "losing", "conflicted"].contains(&filter.as_str()) {
        return Ok(filter);
    }
    Err(RpcError::new(
        "InvalidWorklistFilter",
        format!("Worklist filter must be all, added, overrides, winning, losing or conflicted: {raw}"),
    ))
}

fn worklist_signature(raw: &str) -> Result<String, RpcError> {
    let signature = raw.trim().to_ascii_uppercase();
    if signature.is_empty() || signature.len() == 4 {
        return Ok(signature);
    }
    Err(RpcError::new(
        "InvalidSignature",
        format!("Record signature must be four characters: {signature}"),
    ))
}

fn worklist(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let plugin = required(args, 0, "PluginMissing", "Plugin name is empty")?;
    let filter = worklist_filter(string_arg(args, 1))?;
    let signature = worklist_signature(string_arg(args, 2))?;
    let number = |index: usize, fallback: u64, max: u64| {
        args.get(index).and_then(Value::as_u64).unwrap_or(fallback).min(max) as usize
    };
    let (limit, offset) = (number(3, 200, 5000), number(4, 0, 10_000_000));
    with_env(ws, |state, env| {
        let index = crate::backend_target::find_plugin_index(state, plugin)?;
        env.plugin_worklist(index, &filter, &signature, limit, offset)
            .map(Value::String)
            .map_err(|e| RpcError::new("WorklistFailed", e.to_string()))
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};
    use std::sync::{Arc, RwLock};

    fn call(method: &str, args: &[Value]) -> Reply {
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())));
        invoke(&ws, method, args).expect("routed")
    }

    #[test]
    fn every_call_of_the_group_is_routed_and_refuses_empty_arguments() {
        for method in [
            "AddMasters", "UpdateOnam", "RenumberPluginFormIds", "InjectFormsIntoMaster", "MarkModified",
            "RebuildLocationRefs", "CreateSeqFile", "ExportPluginText", "ExportPluginYaml", "ImportPluginText", "ExportFaceGen",
            "FaceGenStatus", "BuildSorterPatch", "ExportInnr", "GetPluginWorklist",
        ] {
            assert!(call(method, &[]).is_err(), "{method}");
        }
    }

    #[test]
    fn export_refuses_a_configured_data_folder_that_is_not_the_active_one() {
        let dir = tempfile::tempdir().unwrap();
        let mut settings = Settings::default();
        settings.data_folder = dir.path().join("Data").to_string_lossy().into_owned();
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        ws.runtime.env_state.write().unwrap().data_folder = dir.path().join("Mo2Data").to_string_lossy().into_owned();
        let out = dir.path().join("Data").join("out");
        let err = export_target(&ws, &out.to_string_lossy()).unwrap_err();
        assert_eq!(err.kind, "SavePathNotAllowed");
    }

    /// A trusted folder holding A.esm and Mod.esp (master A.esm). None without the Radicle library.
    fn live_workspace() -> Option<(tempfile::TempDir, WorkspaceTarget)> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let lib = runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        let master = dir.path().join("A.esm");
        lib.make_empty_plugin("A.esm").unwrap().write_file(&master).unwrap();
        std::fs::copy(&master, dir.path().join("Fallout4.esm")).unwrap();
        let mut patch = lib.make_empty_plugin("Mod.esp").unwrap();
        patch.add_master("A.esm", RadiclePluginKind::Full).unwrap();
        patch.write_file(&dir.path().join("Mod.esp")).unwrap();
        let mut settings = Settings::default();
        settings.output_folder = dir.path().to_string_lossy().into_owned();
        let ws = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(settings)));
        Some((dir, ws))
    }

    fn load_master_a(ws: &WorkspaceTarget, dir: &Path) {
        ws.runtime.env_state.write().unwrap().plugins = vec![EnvPluginInfo {
            filename: "A.esm".to_string(),
            path: dir.join("A.esm").to_string_lossy().into_owned(),
            kind: RadiclePluginKind::Full,
            master_flag: true,
            localized: false,
            master_count: 0,
            unresolved_master_count: 0,
        }];
    }

    fn full_path(dir: &tempfile::TempDir, name: &str) -> Value {
        json!(dir.path().join(name).to_string_lossy())
    }

    #[test]
    fn edits_that_read_a_dirty_plugin_from_disk_are_refused() {
        let Some((dir, ws)) = live_workspace() else { return };
        let path = |name: &str| full_path(&dir, name);
        load_master_a(&ws, dir.path());
        let none = || json!("");
        let calls = [
            ("InjectFormsIntoMaster", vec![path("Mod.esp"), json!("a.esm"), json!("900"), json!(true)]),
            ("RebuildLocationRefs", vec![path("Mod.esp")]),
            ("BuildSorterPatch", vec![json!("Patch.esp"), none(), none(), none(), none(), none(), json!(false)]),
        ];
        let kind = |method: &str, args: &[Value]| invoke(&ws, method, args).unwrap().unwrap_err().kind;
        for (method, args) in &calls {
            assert_eq!(kind(method, args), "PluginBackendUnavailable", "{method}");
        }
        invoke(&ws, "MarkModified", &[path("A.esm")]).unwrap().unwrap();
        for (method, args) in &calls {
            assert_eq!(kind(method, args), "PluginDirty", "{method}");
        }
        assert!(!dir.path().join("Patch.esp").exists());
    }

    #[test]
    fn seq_files_are_not_written_for_official_plugins() {
        let Some((dir, ws)) = live_workspace() else { return };
        let plugin = json!(dir.path().join("Fallout4.esm").to_string_lossy());
        let error = invoke(&ws, "CreateSeqFile", &[plugin]).unwrap().unwrap_err();
        assert_eq!(error.kind, "PluginReadOnly");
    }

    #[test]
    fn face_gen_export_is_refused_while_a_loaded_plugin_is_dirty() {
        let Some((dir, ws)) = live_workspace() else { return };
        load_master_a(&ws, dir.path());
        invoke(&ws, "MarkModified", &[full_path(&dir, "A.esm")]).unwrap().unwrap();
        let error = invoke(&ws, "ExportFaceGen", &[json!("Mod.esp")]).unwrap().unwrap_err();
        assert_eq!(error.kind, "PluginDirty");
    }

    #[test]
    fn patch_apply_skips_only_the_patch_when_checking_unsaved_edits() {
        let Some((dir, ws)) = live_workspace() else { return };
        load_master_a(&ws, dir.path());
        invoke(&ws, "MarkModified", &[full_path(&dir, "A.esm")]).unwrap().unwrap();
        let error = refuse_unsaved_in(&ws, |state| other_loaded(state, "Mod.esp")).unwrap_err();
        assert_eq!(error.kind, "PluginDirty");
        assert!(refuse_unsaved_in(&ws, |state| other_loaded(state, "A.esm")).is_ok());
    }

    #[test]
    fn seq_is_refused_while_a_declared_master_is_dirty() {
        let Some((dir, ws)) = live_workspace() else { return };
        invoke(&ws, "MarkModified", &[full_path(&dir, "A.esm")]).unwrap().unwrap();
        let error = invoke(&ws, "CreateSeqFile", &[full_path(&dir, "Mod.esp")]).unwrap().unwrap_err();
        assert_eq!(error.kind, "PluginDirty");
        assert!(!dir.path().join("Seq").exists());
    }

    #[test]
    fn worklist_arguments_are_checked() {
        assert_eq!(worklist_filter(" Winning ").unwrap(), "winning");
        assert_eq!(worklist_filter("newest").unwrap_err().kind, "InvalidWorklistFilter");
        assert_eq!(worklist_signature("weap").unwrap(), "WEAP");
        assert_eq!(worklist_signature("WEAPON").unwrap_err().kind, "InvalidSignature");
    }

    #[test]
    fn seq_output_stays_beside_the_plugin() {
        let dir = tempfile::tempdir().unwrap();
        let plugin = dir.path().join("Mod.esp");
        assert_eq!(seq_output_dir(&plugin, " ").unwrap(), dir.path().join("Seq"));
        for bad in ["..", "../Seq"] {
            assert_eq!(seq_output_dir(&plugin, bad).unwrap_err().kind, "SeqOutputPathNotAllowed", "{bad}");
        }
    }

    #[test]
    fn imported_text_only_writes_an_absolute_plugin_file() {
        let dir = tempfile::tempdir().unwrap();
        let text = dir.path().join("Mod.txt");
        assert_eq!(import_refusal("Mod.esp", Path::new("Mod.esp")).unwrap_err().kind, "OutputNotAbsolute");
        assert_eq!(import_refusal("Mod.txt", &text).unwrap_err().kind, "SavePathNotAllowed");
        assert!(import_refusal("Mod.esl", &dir.path().join("Mod.esl")).is_ok());
    }

    #[test]
    fn a_radicle_refusal_keeps_its_code() {
        let refused = r#"{"refused":{"code":"MasterOrder","message":"no"}}"#.to_string();
        let error = answer("Fallback", Ok(refused)).unwrap_err();
        assert_eq!((error.kind.as_str(), error.message.as_str()), ("MasterOrder", "no"));
    }
}
