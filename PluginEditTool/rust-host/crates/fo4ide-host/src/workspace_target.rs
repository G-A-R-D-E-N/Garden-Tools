use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, RwLock};

use radicle_ffi::workspace::{CleanMastersStatus, FormKeyRef};
use radicle_ffi::{EnvHandle, RadicleLibrary};
use serde_json::{json, Value};

use crate::assets_index::resolve_data_dir;
use crate::plugin_save_guard::{
    content_hash, game_data_dirs, refuse_changed_plugin, refuse_game_data_write, refuse_official_plugin,
    refuse_running_game_write,
};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::{capture_plugin_stamps, resolve_loaded_plugin_stamps, RadicleRuntime};
use crate::settings::Settings;
use crate::workspace_session::{
    canonicalize_workspace_path, normalize_session_key, parse_form_key, resolve_form_key_from_args,
    write_plugin_checked, SessionStore, WorkspaceSession,
};
use crate::workspace_records::write_link;
use crate::write_guard::{is_path_writable_under, WriteGuardVerdict};

// Constraint: the plugin is on disk once written, so nothing after the write may fail the save.
fn written_status(status: Result<Value, RpcError>, instance: u64) -> Value {
    status.unwrap_or_else(|err| json!({"open": true, "sessionId": instance, "dirty": false, "statusWarning": err.message}))
}

// Constraint: the frontend reads the plugin name after the last "plugin: ", so PluginReadOnly stays as is.
fn note_unsaved_edits(mut err: RpcError, unsaved: bool) -> RpcError {
    if unsaved && err.kind != "PluginReadOnly" {
        err.message.push_str(
            " (unsaved edits stay in the open plugin and the next save writes them; undo them or discard the plugin to drop them)",
        );
    }
    err
}

fn write_session(
    session: &mut WorkspaceSession,
    lib: &RadicleLibrary,
    overwrite: bool,
    allow_override: bool,
) -> Result<(Value, Option<PathBuf>), RpcError> {
    if !allow_override {
        refuse_changed_plugin(&session.canonical_path, session.disk_hash)?;
        session.refuse_unsaved_localization(lib)?;
    }
    write_plugin_checked(&session.plugin, &session.canonical_path, overwrite, "SavePluginFailed")?;
    session.on_plugin_saved();
    let status = written_status(session.status_json(), session.instance);
    Ok((status, session.cell_patch.then(|| session.canonical_path.clone())))
}

pub struct WorkspaceTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) settings: Arc<RwLock<Settings>>,
    pub(crate) sessions: Arc<SessionStore>,
    env_refresh_lock: Mutex<()>,
}

impl WorkspaceTarget {
    pub(crate) fn game_data_dirs(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        game_data_dirs(&self.runtime, &cfg)
    }

    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self::with_sessions(runtime, settings, Arc::new(SessionStore::default()))
    }

    pub(crate) fn with_sessions(
        runtime: RadicleRuntime,
        settings: Arc<RwLock<Settings>>,
        sessions: Arc<SessionStore>,
    ) -> Self {
        Self {
            runtime,
            settings,
            sessions,
            env_refresh_lock: Mutex::new(()),
        }
    }

    pub(crate) fn require_library(&self) -> Result<&RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "Radicle native library is not loaded; workspace editing requires Radicle",
            )
        })
    }

    pub(crate) fn allowed_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let (env_data, env_mo2, env_profile) = {
            let guard = self
                .runtime
                .env_state
                .read()
                .expect("env_state lock poisoned");
            (
                guard.data_folder.clone(),
                guard.instance_path.clone(),
                guard.profile.clone(),
            )
        };
        let mut roots = Vec::new();
        push_nonempty_root(&mut roots, &env_data);
        push_nonempty_root(&mut roots, &cfg.data_folder);
        if !cfg.fallout4_path.trim().is_empty() {
            roots.push(PathBuf::from(cfg.fallout4_path.trim()).join("Data"));
        }
        push_nonempty_root(&mut roots, &cfg.output_folder);
        roots.extend(self.new_plugin_folder());
        push_nonempty_root(&mut roots, &cfg.mo2_instance_path);
        push_nonempty_root(&mut roots, &env_mo2);

        let mo2_dir = if !env_mo2.trim().is_empty() {
            env_mo2
        } else {
            cfg.mo2_instance_path
        };
        if let Some(lib) = self.runtime.library.as_ref() {
            if !mo2_dir.trim().is_empty() {
                let profile_opt = (!env_profile.trim().is_empty()).then_some(env_profile.as_str());
                if let Ok(mo2_roots) = lib.mo2_asset_roots(Path::new(mo2_dir.trim()), profile_opt) {
                    for root in mo2_roots {
                        push_nonempty_root(&mut roots, &root);
                    }
                }
            }
        }
        roots
    }

    pub(crate) fn active_game_data_dir(&self) -> Option<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        resolve_data_dir(&self.runtime, &cfg)
    }

    pub(crate) fn validate_path_in_roots(&self, raw_path: &str) -> Result<PathBuf, RpcError> {
        let trimmed = raw_path.trim();
        if trimmed.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "A non-empty plugin path is required",
            ));
        }
        let candidate = PathBuf::from(trimmed);
        let roots = self.allowed_roots();
        if roots.is_empty() {
            return Err(RpcError::new(
                "PathNotAllowed",
                "Configure a Data, MO2, or Output workspace root in Settings before editing plugins",
            ));
        }
        let permitted = roots
            .iter()
            .any(|root| is_path_writable_under(&candidate, root));
        if !permitted {
            return Err(RpcError::new(
                "PathNotAllowed",
                format!(
                    "Refusing to access plugin outside configured workspace roots: {}",
                    candidate.display()
                ),
            ));
        }
        Ok(canonicalize_workspace_path(&candidate))
    }

    fn check_write_guard(
        &self,
        target: &Path,
        allow_override: bool,
    ) -> Result<WriteGuardVerdict, RpcError> {
        refuse_running_game_write(target, &self.game_data_dirs(), allow_override)
    }

    pub(crate) fn ensure_session_open<'a>(
        &self,
        sessions: &'a mut std::collections::HashMap<String, WorkspaceSession>,
        path: &Path,
    ) -> Result<&'a mut WorkspaceSession, RpcError> {
        let key = normalize_session_key(path);
        if sessions.get(&key).is_none_or(WorkspaceSession::is_stale) {
            let lib = self.require_library()?;
            // Constraint: hashed before the read, so a change between the two refuses the save.
            let disk_hash = content_hash(path);
            let plugin = lib
                .read_plugin(path)
                .map_err(|e| RpcError::new("OpenPluginFailed", e.to_string()))?;
            let history = lib
                .create_edit_history()
                .map_err(|e| RpcError::new("HistoryInitFailed", e.to_string()))?;
            let mut session = WorkspaceSession::new(path.to_path_buf(), plugin, history);
            session.disk_hash = disk_hash;
            sessions.insert(key.clone(), session);
        }
        Ok(sessions
            .get_mut(&key)
            .expect("session inserted above"))
    }

    pub(crate) fn with_session<T>(
        &self,
        raw_path: &str,
        f: impl FnOnce(&RadicleLibrary, Option<&EnvHandle>, &mut WorkspaceSession) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let path = self.resolve_plugin_path(raw_path)?;
        let lib = self.require_library()?;
        // Constraint: env_state is locked before sessions, never after.
        let env_state = self.runtime.env_state.read().expect("env_state lock poisoned");
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = sessions.get_mut(&normalize_session_key(&path)).ok_or_else(|| {
            RpcError::new(
                "PluginNotOpen",
                format!("Open the plugin in workspace before editing: {}", path.display()),
            )
        })?;
        f(lib, env_state.env.as_ref(), session)
    }

    pub(crate) fn open_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.resolve_plugin_path(string_arg(args, 0))?;
        {
            let key = normalize_session_key(&path);
            let name = Self::plugin_filename(&path).to_ascii_lowercase();
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            if guard.is_closed(&name)
                && !guard.plugins.iter().any(|p| normalize_session_key(Path::new(&p.path)) == key)
            {
                return Err(RpcError::new(
                    "PluginNameConflict",
                    format!(
                        "Cannot open {}: a closed load-order plugin with the same name exists",
                        path.display()
                    ),
                ));
            }
        }
        let status = {
            let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            self.ensure_session_open(&mut sessions, &path)?.status_json()?
        };
        // Constraint: env_state is locked before sessions, so the sessions lock ends above.
        self.list_in_tree_again(&path);
        Ok(status)
    }

    /// Opening a closed load-order plugin puts it and its hidden masters back in the Records tree.
    fn list_in_tree_again(&self, path: &Path) {
        if self.runtime.env_state.read().expect("env_state lock poisoned").closed.is_empty() {
            return;
        }
        let key = normalize_session_key(path);
        let mut saved = self.runtime.env_state.write().expect("env_state lock poisoned");
        let Some(index) = saved.plugins.iter().position(|p| normalize_session_key(Path::new(&p.path)) == key) else {
            return;
        };
        let mut restore = vec![index];
        let mut seen = vec![false; saved.plugins.len()];
        seen[index] = true;
        let mut names = Vec::new();
        if let Some(env) = saved.env.as_ref() {
            while let Some(current) = restore.pop() {
                let plugin = &saved.plugins[current];
                names.push(plugin.filename.to_ascii_lowercase());
                for m in 0..plugin.master_count {
                    if let Ok(master) = env.plugin_master(current, m) {
                        if let Some(pos) = saved.plugins.iter().position(|p| p.filename.eq_ignore_ascii_case(&master.filename)) {
                            if !seen[pos] {
                                seen[pos] = true;
                                restore.push(pos);
                            }
                        }
                    }
                }
            }
        } else {
            names.push(saved.plugins[index].filename.to_ascii_lowercase());
        }
        for name in names {
            saved.closed.remove(&name);
        }
    }

    fn loaded_plugin_headers(&self) -> Vec<Value> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        guard
            .plugins
            .iter()
            .map(|info| {
                json!({
                    "Name": info.filename,
                    "Kind": crate::backend_reads::plugin_kind_label(info.kind, info.master_flag),
                    "Localized": info.localized,
                    "Master": info.master_flag,
                })
            })
            .collect()
    }

    fn list_dirty_plugins(&self) -> Result<Value, RpcError> {
        let loaded = self.loaded_plugin_headers();
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let mut entries = Vec::with_capacity(sessions.len());
        for session in sessions.values() {
            let mut entry = session.status_json()?;
            // Constraint: staged string tables are unsaved work that no record edit marks.
            if !session.unsaved_string_languages.is_empty() {
                entry["dirty"] = Value::Bool(true);
            }
            entries.push(entry);
        }
        entries.sort_by(|a, b| {
            let pa = a.get("path").and_then(Value::as_str).unwrap_or("");
            let pb = b.get("path").and_then(Value::as_str).unwrap_or("");
            pa.cmp(pb)
        });
        let dirty_count = entries
            .iter()
            .filter(|e| e.get("dirty").and_then(Value::as_bool).unwrap_or(false))
            .count();
        Ok(json!({
            "plugins": entries,
            "dirtyCount": dirty_count,
            "loaded": loaded,
        }))
    }

    fn apply_record_json(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0);
        let record_json = string_arg(args, 1).trim();
        let explicit_key = string_arg(args, 2).trim();
        let options = args.get(3).and_then(Value::as_u64).unwrap_or(0) as u32;
        if record_json.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "ApplyRecordJson requires a non-empty recordJson argument",
            ));
        }
        let form_key_str = resolve_form_key_from_args(explicit_key, record_json)?;
        let (local_id, owner_plugin) = parse_form_key(&form_key_str)?;
        let (applied, mut status) =
            self.edit_plugin(raw_path, "ApplyRecordJsonFailed", |plugin| {
                let res = plugin
                    .apply_record_json(&owner_plugin, local_id, record_json, options)
                    .map_err(|e| e.to_string())?;
                Ok((res, true))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), Value::String(form_key_str));
            obj.insert("results".to_string(), json!(applied.results));
        }
        Ok(status)
    }

    fn set_record_field(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0);
        let form_key_str = string_arg(args, 1).trim();
        let field_path = string_arg(args, 2).trim();
        let value_text = string_arg(args, 3);
        let index = args.get(4).and_then(Value::as_u64).unwrap_or(0) as usize;
        if field_path.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "SetRecordField requires a non-empty fieldPath argument",
            ));
        }
        let (local_id, owner_plugin) = parse_form_key(form_key_str)?;
        let fk = FormKeyRef {
            plugin: &owner_plugin,
            local_id,
        };
        let master = parse_form_key(value_text)
            .ok()
            .and_then(|(_, owner)| self.link_master(raw_path, &owner));
        self.edit_link(raw_path, "SetRecordFieldFailed", master.is_some(), |plugin, env| {
            write_link(plugin, env, master.as_deref(), |plugin| {
                plugin.set_record_field(fk, field_path, index, value_text)
            })
        })
    }

    pub(crate) fn session_lookup_key(&self, raw: &str) -> String {
        let resolved = self.resolve_plugin_path(raw);
        normalize_session_key(resolved.as_deref().unwrap_or(Path::new(raw)))
    }

    fn undo(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0).trim();
        let key = self.session_lookup_key(raw_path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = sessions.get_mut(&key).ok_or_else(|| {
            RpcError::new("PluginNotOpen", format!("Plugin is not open: {raw_path}"))
        })?;
        session.undo_edit()?;
        let mut status = session.status_json()?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
        }
        Ok(status)
    }

    fn redo(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0).trim();
        let key = self.session_lookup_key(raw_path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = sessions.get_mut(&key).ok_or_else(|| {
            RpcError::new("PluginNotOpen", format!("Plugin is not open: {raw_path}"))
        })?;
        session.redo_edit()?;
        let mut status = session.status_json()?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
        }
        Ok(status)
    }

    fn get_history_status(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0).trim();
        if raw_path.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "GetHistoryStatus requires a pluginPath argument",
            ));
        }
        let key = self.session_lookup_key(raw_path);
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        match sessions.get(&key) {
            Some(session) => session.status_json(),
            None => Ok(json!({
                "open": false,
                "path": raw_path,
                "dirty": false,
                "undoCount": 0,
                "redoCount": 0,
                "revision": 0,
            })),
        }
    }

    pub(crate) fn refresh_loaded_env(&self, added: Option<&Path>) -> (bool, Option<String>) {
        let _refresh_guard = self
            .env_refresh_lock
            .lock()
            .expect("env_refresh_lock poisoned");
        let Some(lib) = self.runtime.library.as_ref() else {
            return (false, None);
        };
        let (gen_before, mut plugin_paths): (u64, Vec<PathBuf>) = {
            let guard = self
                .runtime
                .env_state
                .read()
                .expect("env_state lock poisoned");
            if guard.env.is_none() || guard.plugins.is_empty() {
                return (false, None);
            }
            (
                guard.generation,
                guard.plugins.iter().map(|p| PathBuf::from(&p.path)).collect(),
            )
        };
        let mut appended = false;
        if let Some(path) = added {
            let name = path.file_name();
            if !plugin_paths.iter().any(|p| p.file_name().zip(name).is_some_and(|(a, b)| a.eq_ignore_ascii_case(b))) {
                plugin_paths.push(path.to_path_buf());
                appended = true;
            }
        }
        let path_refs: Vec<&Path> = plugin_paths.iter().map(PathBuf::as_path).collect();
        let stamps_before = capture_plugin_stamps(&plugin_paths);
        match lib.load_env(&path_refs) {
            Ok(new_env) => match new_env.all_plugins() {
                Ok(new_plugins) => {
                    let plugin_stamps = resolve_loaded_plugin_stamps(&stamps_before, &new_plugins);
                    let mut guard = self
                        .runtime
                        .env_state
                        .write()
                        .expect("env_state lock poisoned");
                    if guard.generation != gen_before {
                        return (false, appended.then(|| "the loaded environment changed meanwhile".to_string()));
                    }
                    guard.env = Some(new_env);
                    guard.env_revision = guard.env_revision.wrapping_add(1);
                    guard.plugins = new_plugins;
                    guard.plugin_stamps = plugin_stamps;
                    (true, None)
                }
                Err(err) => {
                    let mut guard = self
                        .runtime
                        .env_state
                        .write()
                        .expect("env_state lock poisoned");
                    if guard.generation == gen_before && !appended {
                        guard.env = None;
                    }
                    (false, Some(err.to_string()))
                }
            },
            Err(err) => {
                let mut guard = self
                    .runtime
                    .env_state
                    .write()
                    .expect("env_state lock poisoned");
                if guard.generation == gen_before && !appended {
                    guard.env = None;
                }
                (false, Some(err.to_string()))
            }
        }
    }

    fn save_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0);
        let overwrite = args.get(1).and_then(Value::as_bool).unwrap_or(true);
        let allow_override = bool_arg(args, 2);
        let validated = self.resolve_plugin_path(raw_path)?;
        let key = normalize_session_key(&validated);
        let verdict = self
            .check_write_guard(&validated, allow_override)
            .map_err(|err| note_unsaved_edits(err, self.has_unsaved_edits(&key)))?;
        // Constraint: the preflight reads env_state, so it runs before the sessions lock.
        let writable = self.preflight_plugin_change(&validated, "SavePluginFailed", allow_override).map(|(lib, _)| lib);
        let written = match self.sessions.lock().expect("workspace sessions lock poisoned").get_mut(&key) {
            Some(session) => writable.and_then(|lib| write_session(session, lib, overwrite, allow_override)),
            None => Err(RpcError::new(
                "PluginNotOpen",
                format!("Plugin is not open for saving: {}", validated.display()),
            )),
        };
        let (mut status, cell_patch) =
            written.map_err(|err| note_unsaved_edits(err, self.has_unsaved_edits(&key)))?;
        let (env_refreshed, env_warning) = self.refresh_loaded_env(cell_patch.as_deref());
        let unsaved_plugins = self.unsaved_plugins(&key);
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
            obj.insert("plugin".to_string(), Value::String(Self::plugin_filename(&validated)));
            obj.insert("writeGuard".to_string(), verdict.to_json());
            obj.insert("envRefreshed".to_string(), Value::Bool(env_refreshed));
            obj.insert("unsavedPlugins".to_string(), json!(unsaved_plugins));
            if let Some(warn) = env_warning {
                obj.insert("envRefreshWarning".to_string(), Value::String(warn));
            }
        }
        Ok(status)
    }

    fn has_unsaved_edits(&self, key: &str) -> bool {
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        sessions.get(key).is_some_and(|session| {
            session.dirty_tracker.is_dirty() || !session.unsaved_string_languages.is_empty()
        })
    }

    pub(crate) fn unsaved_plugins(&self, except_key: &str) -> Vec<String> {
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let mut paths: Vec<String> = sessions
            .iter()
            .filter(|(key, session)| key.as_str() != except_key && session.dirty_tracker.is_dirty())
            .map(|(_, session)| session.display_path.clone())
            .collect();
        paths.sort();
        paths
    }

    fn discard_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0).trim();
        if raw_path.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "DiscardPlugin requires a pluginPath argument",
            ));
        }
        let key = self.session_lookup_key(raw_path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let removed = self.sessions.discard(&mut sessions, &key)?;
        Ok(json!({
            "ok": true,
            "path": raw_path,
            "discarded": removed,
        }))
    }

    pub(crate) fn create_empty_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output_raw = string_arg(args, 0);
        let author = string_arg(args, 1).trim();
        let description = string_arg(args, 2).trim();
        let overwrite = bool_arg(args, 3);
        let allow_override = bool_arg(args, 4);

        let target = self.validate_path_in_roots(output_raw)?;
        let verdict = self.check_write_guard(&target, allow_override)?;
        if !allow_override {
            refuse_game_data_write(&target, &self.game_data_dirs())?;
        }
        let session_key = normalize_session_key(&target);
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        if sessions.contains_key(&session_key) {
            return Err(RpcError::new(
                "PluginAlreadyOpen",
                format!(
                    "Discard or close the open workspace session before overwriting: {}",
                    target.display()
                ),
            ));
        }
        let filename = target
            .file_name()
            .and_then(|n| n.to_str())
            .filter(|n| !n.is_empty())
            .ok_or_else(|| {
                RpcError::new("InvalidArgument", "outputPath must include a plugin filename")
            })?;
        let lib = self.require_library()?;
        refuse_official_plugin(lib, filename, "CreatePluginFailed")?;
        let mut plugin = lib
            .make_empty_plugin(filename)
            .map_err(|e| RpcError::new("CreatePluginFailed", e.to_string()))?;
        if !author.is_empty() {
            plugin
                .set_author(author)
                .map_err(|e| RpcError::new("SetAuthorFailed", e.to_string()))?;
        }
        if !description.is_empty() {
            plugin
                .set_description(description)
                .map_err(|e| RpcError::new("SetDescriptionFailed", e.to_string()))?;
        }
        write_plugin_checked(&plugin, &target, overwrite, "WritePluginFailed")?;
        drop(sessions);
        Ok(json!({
            "ok": true,
            "path": target.to_string_lossy(),
            "filename": filename,
            "writeGuard": verdict.to_json(),
        }))
    }

    fn clean_unused_masters(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_path = string_arg(args, 0).trim();
        let apply = args.get(1).and_then(Value::as_bool).unwrap_or(true);
        let path = self.resolve_plugin_path(raw_path)?;
        let (lib, _) = self.preflight_plugin_change(&path, "CleanMastersFailed", !apply)?;
        let key = normalize_session_key(&path);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let opened_here = !sessions.contains_key(&key);
        let session = self.ensure_session_open(&mut sessions, &path)?;
        let result = session.run_transactional(lib, "CleanMastersFailed", |plugin| {
            let res = plugin.clean_unused_masters().map_err(|e| e.to_string())?;
            let changed = apply && res.status == CleanMastersStatus::Cleaned;
            Ok((res, changed))
        });
        let changed = apply && result.as_ref().is_ok_and(|res| res.status == CleanMastersStatus::Cleaned);
        if opened_here && !changed {
            sessions.remove(&key);
        }
        let cleaned = result?;
        Ok(Value::String(clean_masters_reply(cleaned.status, &cleaned.removed, apply)))
    }
}

/// The classic panels match on the start of this text.
fn clean_masters_reply(status: CleanMastersStatus, removed: &[String], apply: bool) -> String {
    let names = removed.join(", ");
    match status {
        CleanMastersStatus::Cleaned if apply => format!("Removed {names}. Save Plugin to write the change."),
        CleanMastersStatus::Cleaned => format!("DRY RUN: would remove {names}"),
        CleanMastersStatus::NothingUnused => "No unused masters.".to_string(),
        CleanMastersStatus::IncompleteUsage | CleanMastersStatus::Unknown(_) => {
            "Masters were not changed: master usage could not be fully determined.".to_string()
        }
    }
}

impl RpcTarget for WorkspaceTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "OpenPlugin" => self.open_plugin(args),
            "ListDirtyPlugins" => self.list_dirty_plugins(),
            "ApplyRecordJson" => self.apply_record_json(args),
            "SetRecordField" => self.set_record_field(args),
            "Undo" => self.undo(args),
            "Redo" => self.redo(args),
            "GetHistoryStatus" => self.get_history_status(args),
            "SavePlugin" => self.save_plugin(args),
            "DiscardPlugin" => self.discard_plugin(args),
            "SetQuestFragment" | "SetInfoFragmentCode" | "SetSceneFragmentCode" | "SetPackageFragmentCode"
            | "SetTerminalFragmentCode" | "SetPerkFragmentCode" => self.write_fragment(method, args),
            "CreateEmptyPlugin" => self.create_empty_plugin(args),
            "CreatePlugin" => self.create_plugin(args),
            "CleanUnusedMasters" | "CleanUnused" => self.clean_unused_masters(args),
            "CleanPlugin" => self.clean_plugin(args),
            "RemoveIdenticalToMaster" => self.remove_identical_to_master(args),
            "CleanPluginsBatch" => self.clean_plugins_batch(args),
            _ => self.invoke_record_op(method, args),
        }
    }
}

fn push_nonempty_root(roots: &mut Vec<PathBuf>, raw: &str) {
    let trimmed = raw.trim();
    if !trimmed.is_empty() {
        roots.push(PathBuf::from(trimmed));
    }
}

#[cfg(test)]
#[path = "workspace_bare_name_tests.rs"]
mod bare_name_tests;

#[cfg(test)]
mod tests {
    use super::*;
    use crate::workspace_session::DirtyTracker;
    use crate::write_guard::evaluate_game_data_write_guard;
    use std::fs;
    use tempfile::tempdir;

    fn make_target(data_dir: Option<&Path>, output_dir: Option<&Path>) -> WorkspaceTarget {
        let runtime = RadicleRuntime::without_library();
        let mut cfg = Settings::default();
        if let Some(d) = data_dir {
            cfg.data_folder = d.to_string_lossy().into_owned();
        }
        if let Some(o) = output_dir {
            cfg.output_folder = o.to_string_lossy().into_owned();
        }
        WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)))
    }

    #[test]
    fn open_plugin_refuses_path_outside_configured_roots() {
        let allowed = tempdir().unwrap();
        let outside = tempdir().unwrap();
        let target = make_target(Some(allowed.path()), None);

        let err = target
            .invoke(
                "OpenPlugin",
                &[json!(outside.path().join("SampleMod.esp").to_string_lossy())],
            )
            .unwrap_err();
        assert_eq!(err.kind, "PathNotAllowed");
    }

    #[test]
    fn create_empty_plugin_refuses_outside_roots_and_unconfigured_roots() {
        let outside = tempdir().unwrap();
        let target = make_target(None, None);
        let err = target
            .invoke(
                "CreateEmptyPlugin",
                &[json!(outside.path().join("NewMod.esp").to_string_lossy())],
            )
            .unwrap_err();
        assert_eq!(err.kind, "PathNotAllowed");
    }

    #[test]
    fn save_plugin_refuses_outside_roots_and_respects_write_guard() {
        let root = tempdir().unwrap();
        let game_data = root.path().join("Data");
        fs::create_dir_all(&game_data).unwrap();
        let fake_exe = root.path().join("GameEngineHost.exe");
        fs::write(&fake_exe, b"exe").unwrap();

        let target_plugin = game_data.join("Patch.esp");
        let verdict = evaluate_game_data_write_guard(
            &target_plugin,
            &game_data,
            false,
            Ok(&["GameEngineHost.exe".to_string()]),
        );
        assert!(!verdict.allowed);
        assert_eq!(verdict.code, "GameOrCkRunning");

        let ws = make_target(Some(&game_data), None);
        let err = ws
            .invoke(
                "SavePlugin",
                &[json!(root.path().join("Unrelated.esp").to_string_lossy())],
            )
            .unwrap_err();
        assert_eq!(err.kind, "PathNotAllowed");
    }

    #[test]
    fn staged_string_tables_are_listed_as_unsaved() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempdir().unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let ws = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let patch = [json!(dir.path().join("Patch.esp").to_string_lossy())];
        ws.invoke("CreateEmptyPlugin", &patch).unwrap();
        ws.invoke("OpenPlugin", &patch).unwrap();
        assert_eq!(ws.invoke("ListDirtyPlugins", &[]).unwrap()["dirtyCount"], 0);

        for session in ws.sessions.lock().unwrap().values_mut() {
            session.unsaved_string_languages.insert("en".to_string());
        }
        let listed = ws.invoke("ListDirtyPlugins", &[]).unwrap();
        assert_eq!(listed["dirtyCount"], 1);
        assert_eq!(listed["plugins"][0]["dirty"], true);
    }

    #[test]
    fn history_status_and_list_dirty_plugins_handle_unopened_sessions() {
        let dir = tempdir().unwrap();
        let ws = make_target(Some(dir.path()), None);

        let listed = ws.invoke("ListDirtyPlugins", &[]).unwrap();
        assert_eq!(listed["dirtyCount"], 0);
        assert_eq!(listed["plugins"].as_array().unwrap().len(), 0);
        assert_eq!(listed["loaded"].as_array().unwrap().len(), 0);
        assert!(ws.unsaved_plugins("").is_empty());

        let sample = dir.path().join("Sample.esp");
        let status = ws
            .invoke("GetHistoryStatus", &[json!(sample.to_string_lossy())])
            .unwrap();
        assert_eq!(status["open"], false);
        assert_eq!(status["undoCount"], 0);
        assert_eq!(status["redoCount"], 0);
        assert_eq!(status["revision"], 0);

        let discarded = ws
            .invoke("DiscardPlugin", &[json!(sample.to_string_lossy())])
            .unwrap();
        assert_eq!(discarded["ok"], true);
        assert_eq!(discarded["discarded"], false);
    }

    #[test]
    fn parse_form_key_accepts_hex_and_rejects_malformed() {
        let (id, plugin) = parse_form_key("1A2B:SampleMod.esp").unwrap();
        assert_eq!(id, 6699);
        assert_eq!(plugin, "SampleMod.esp");

        let from_json =
            resolve_form_key_from_args("", r#"{"formKey":"200:SampleMod.esp","fields":{}}"#)
                .unwrap();
        assert_eq!(from_json, "200:SampleMod.esp");

        assert!(parse_form_key("missing_colon").is_err());
        assert!(parse_form_key("ZZZZ:SampleMod.esp").is_err());
        assert!(parse_form_key("100:").is_err());
    }

    #[test]
    fn dirty_tracker_clears_on_undo_to_saved_and_invalidates_on_branching() {
        let mut tracker = DirtyTracker::new();
        assert!(!tracker.is_dirty());

        // Edit 1 makes dirty; undoing back to initial state clears dirty.
        tracker.on_new_edit();
        assert!(tracker.is_dirty());
        tracker.on_undo();
        assert!(!tracker.is_dirty());

        // Redo and save -> clean; undo -> dirty.
        tracker.on_redo();
        tracker.on_save();
        assert!(!tracker.is_dirty());
        tracker.on_undo();
        assert!(tracker.is_dirty());

        // Branch with a new edit -> even at the same undo depth, state ID differs from saved.
        tracker.on_new_edit();
        assert!(tracker.is_dirty());
        tracker.on_undo();
        assert!(tracker.is_dirty());
    }

    // Regression: the sessionId counter restarted at 1, so an id held across a host restart matched a new session.
    #[test]
    fn session_instances_do_not_restart_at_one_and_stay_exact_in_json() {
        let first = crate::workspace_session::next_session_instance();
        let second = crate::workspace_session::next_session_instance();
        assert!(first > 1 << 20 && second > first && second < 1 << 53, "{first} {second}");
    }

    // Regression: a status error after the disk write failed SavePlugin, and the caller then undid the edit only in memory.
    #[test]
    fn a_written_plugin_is_reported_saved_even_when_its_status_cannot_be_read() {
        let status = written_status(Err(RpcError::new("HistoryError", "no revision")), 7);
        assert_eq!((&status["sessionId"], &status["dirty"]), (&json!(7), &json!(false)));
        assert_eq!(status["statusWarning"], "no revision");
        assert_eq!(written_status(Ok(json!({"dirty": false})), 7), json!({"dirty": false}));
    }

    // Regression: a failed save did not say that the staged edits are still there for the next save.
    #[test]
    fn a_failed_save_says_unsaved_edits_are_kept() {
        let failed = || RpcError::new("SavePluginFailed", "disk full");
        assert!(note_unsaved_edits(failed(), true).message.starts_with("disk full (unsaved edits stay"));
        assert_eq!(note_unsaved_edits(failed(), false).message, "disk full");
        let read_only = RpcError::new("PluginReadOnly", "Refusing to write protected or game-Data plugin: A.esp");
        assert!(note_unsaved_edits(read_only, true).message.ends_with("plugin: A.esp"));
    }

    #[test]
    fn normalize_session_key_unifies_aliased_paths() {
        let dir = tempdir().unwrap();
        let sub = dir.path().join("sub");
        fs::create_dir_all(&sub).unwrap();
        let direct = dir.path().join("Sample.esp");
        let aliased = sub.join("..").join("Sample.esp");
        assert_eq!(normalize_session_key(&direct), normalize_session_key(&aliased));
    }

    #[test]
    fn clean_unused_is_an_alias_and_replies_in_the_classic_wording() {
        let target = make_target(None, None);
        let err = target.invoke("CleanUnused", &[]).unwrap_err();
        assert_eq!(err.kind, "PluginMissing");

        let removed = ["A.esm".to_string(), "B.esp".to_string()];
        let reply = |status, apply| clean_masters_reply(status, &removed, apply);
        assert_eq!(reply(CleanMastersStatus::Cleaned, false), "DRY RUN: would remove A.esm, B.esp");
        assert!(reply(CleanMastersStatus::Cleaned, true).starts_with("Removed A.esm, B.esp."));
        assert!(reply(CleanMastersStatus::NothingUnused, true).starts_with("No unused"));
        assert!(reply(CleanMastersStatus::IncompleteUsage, true).starts_with("Masters were not changed"));
    }
}
