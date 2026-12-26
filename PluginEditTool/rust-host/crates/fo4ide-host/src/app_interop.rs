use std::collections::{HashMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicI32, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, PoisonError, RwLock};
use std::time::{SystemTime, UNIX_EPOCH};

use radicle_ffi::{
    EnvHandle, EnvPluginInfo, RadicleError, RadicleOfficialTable, RadiclePluginKind, RadicleStatus,
};
use serde_json::{json, Value};

use crate::dialogs::{self, FileDialogs};
use crate::previs_target::dirty_sessions;
use crate::record_index::RecordIndex;
use crate::record_index_warmer::spawn_background_index_warm;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::{
    capture_plugin_stamps, resolve_loaded_plugin_stamps, LoadedEnvironmentState, RadicleRuntime,
    WatchKind, WatchedFile,
};
use crate::settings::Settings;
use crate::tree_rows::{open_record_key, split_tree_path, PluginTree};
use crate::workspace_session::{normalize_session_key, SessionStore, WorkspaceSession};

pub(crate) const NON_CONFLICT_CATEGORIES: [&str; 2] = ["no_conflict", "only_one"];

pub struct AppTarget {
    runtime: RadicleRuntime,
    dialogs: Arc<dyn FileDialogs>,
}

impl AppTarget {
    pub fn new(runtime: RadicleRuntime) -> Self {
        Self {
            runtime,
            dialogs: dialogs::no_dialogs(),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }
}

impl RpcTarget for AppTarget {
    fn invoke(&self, method: &str, _args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetHealth" => {
                let mut health = self.runtime.health_json();
                if let Some(obj) = health.as_object_mut() {
                    obj.insert(
                        "fileDialogsSupported".to_string(),
                        Value::Bool(self.dialogs.supported()),
                    );
                }
                Ok(health)
            }
            _ => Err(RpcError::unknown_method("app", method)),
        }
    }
}

pub struct AppInteropTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    dialogs: Arc<dyn FileDialogs>,
    record_index: Option<Arc<RecordIndex>>,
    warm_generation: Arc<AtomicU64>,
    sessions: Arc<SessionStore>,
    load_serial: Mutex<()>,
    load_active: Mutex<bool>,
    load_cancel: AtomicI32,
    // Constraint: keyed by lowercased plugin name; nothing else is locked while this is held.
    tree_cache: Mutex<HashMap<String, (TreeStamp, Arc<PluginTree>)>>,
}

/// The environment instance and, for a session view, the session's edit stamp.
type TreeStamp = (u64, Option<String>);

/// An open session as a plugin row; flags come from its staged header.
fn session_info(session: &WorkspaceSession, loaded: &[EnvPluginInfo]) -> EnvPluginInfo {
    let filename = session.plugin_filename().to_string();
    let lower = filename.to_ascii_lowercase();
    let header = session.plugin.as_env().and_then(|env| env.plugin_info(0)).ok();
    let masters = session.plugin.masters().unwrap_or_default();
    let by_extension = if lower.ends_with(".esl") {
        RadiclePluginKind::Light
    } else {
        RadiclePluginKind::Full
    };
    EnvPluginInfo {
        kind: header.as_ref().map_or(by_extension, |h| h.kind),
        master_flag: header.as_ref().map_or(lower.ends_with(".esm"), |h| h.master_flag),
        localized: header.as_ref().is_some_and(|h| h.localized),
        master_count: masters.len(),
        unresolved_master_count: masters
            .iter()
            .filter(|master| !loaded.iter().any(|p| p.filename.eq_ignore_ascii_case(master)))
            .count(),
        path: session.display_path.clone(),
        filename,
    }
}

fn plugin_row(index: usize, info: &EnvPluginInfo, pending: bool) -> Value {
    json!({
        "Index": index,
        "Key": info.filename,
        "Name": info.filename,
        "Path": info.path,
        "IsLight": info.kind == RadiclePluginKind::Light,
        "IsMaster": info.master_flag,
        "IsLocalized": info.localized,
        "MasterCount": info.master_count,
        "UnresolvedMasterCount": info.unresolved_master_count,
        "Pending": pending,
        "ConflictStatus": 0,
        "IsRecordNode": false,
        "HasChildren": true,
        "FilePath": info.path,
    })
}

fn load_cancelled() -> RpcError {
    RpcError::new("Cancelled", "Environment load cancelled")
}

fn env_load_error(error: RadicleError) -> RpcError {
    match error {
        RadicleError::Api {
            status: RadicleStatus::Cancelled,
            ..
        } => load_cancelled(),
        other => RpcError::new("EnvLoadFailed", other.to_string()),
    }
}

impl AppInteropTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            dialogs: dialogs::no_dialogs(),
            record_index: None,
            warm_generation: Arc::new(AtomicU64::new(0)),
            sessions: Arc::default(),
            load_serial: Mutex::new(()),
            load_active: Mutex::new(false),
            load_cancel: AtomicI32::new(0),
            tree_cache: Mutex::default(),
        }
    }

    fn load_active(&self) -> std::sync::MutexGuard<'_, bool> {
        self.load_active.lock().unwrap_or_else(PoisonError::into_inner)
    }

    fn cancellable_load<T>(
        &self,
        load: impl FnOnce() -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let _serial = self.load_serial.lock().unwrap_or_else(PoisonError::into_inner);
        {
            let mut active = self.load_active();
            self.load_cancel.store(0, Ordering::SeqCst);
            *active = true;
        }
        let result = load();
        *self.load_active() = false;
        result
    }

    fn claim_commit(&self) -> Result<(), RpcError> {
        let mut active = self.load_active();
        if self.load_cancel.load(Ordering::SeqCst) != 0 {
            return Err(load_cancelled());
        }
        *active = false;
        Ok(())
    }

    fn cancel_load(&self) -> Value {
        let active = self.load_active();
        if *active {
            self.load_cancel.store(1, Ordering::SeqCst);
        }
        json!({ "cancelled": *active })
    }

    pub(crate) fn with_sessions(mut self, sessions: Arc<SessionStore>) -> Self {
        self.sessions = sessions;
        self
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub fn with_record_index(mut self, record_index: Option<Arc<RecordIndex>>) -> Self {
        self.record_index = record_index;
        self
    }

    fn schedule_background_index_warm(&self) {
        let Some(index) = self.record_index.clone() else {
            return;
        };
        spawn_background_index_warm(self.runtime.clone(), index, self.warm_generation.clone());
    }

    fn browse_for_mo2_folder(&self) -> Result<Value, RpcError> {
        let configured = self
            .settings
            .read()
            .expect("settings lock poisoned")
            .mo2_instance_path
            .clone();
        let initial = Path::new(&configured)
            .is_dir()
            .then_some(configured.as_str());
        let picked = self
            .dialogs
            .pick_folder(Some("Select your Mod Organizer 2 instance folder"), initial)
            .map_err(|message| RpcError::new("FileDialogUnavailable", message))?;
        let Some(chosen) = picked else {
            return Ok(Value::String(String::new()));
        };
        let instance = Path::new(&chosen);
        let instance_fields = self
            .runtime
            .library
            .as_ref()
            .and_then(|lib| lib.mo2_instance_read(instance).ok())
            .unwrap_or_default();
        if !mo2_profiles_dir(instance, &instance_fields).is_dir() {
            return Err(RpcError::new(
                "InvalidMo2Folder",
                format!("Not a Mod Organizer 2 instance folder (no profiles folder): {chosen}"),
            ));
        }
        Ok(Value::String(chosen))
    }

    fn get_children(&self, path: &str) -> Result<Value, RpcError> {
        let path = path.trim();
        if path.is_empty() {
            return Ok(Value::String("[]".to_string()));
        }
        let (plugin_name, signature) = split_tree_path(path);
        let (file_path, tree) = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            self.plugin_tree(&guard, plugin_name)?
        };
        let rows = match signature {
            None => tree.signature_rows(&file_path),
            Some(signature) => tree.record_rows(&file_path, signature),
        };
        Ok(Value::String(Value::Array(rows).to_string()))
    }

    /// The tree's view of `plugin`: the saved environment, or the open session that is ahead of it.
    fn plugin_tree(
        &self,
        saved: &LoadedEnvironmentState,
        plugin: &str,
    ) -> Result<(String, Arc<PluginTree>), RpcError> {
        let failed = |e: RadicleError| RpcError::new("GetChildrenFailed", e.to_string());
        let unavailable =
            || RpcError::new("PluginBackendUnavailable", "Load a game or plugins first.");
        let loaded = saved
            .plugins
            .iter()
            .enumerate()
            .find(|(_, info)| info.filename.eq_ignore_ascii_case(plugin));
        let key = plugin.to_ascii_lowercase();
        let instance = saved.env.as_ref().map_or(0, EnvHandle::instance_id);

        // Constraint: env_state is locked before sessions, never after.
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let ahead = loaded
            .and_then(|(_, info)| sessions.get(&normalize_session_key(Path::new(&info.path))))
            .filter(|session| session.dirty_tracker.is_dirty());
        let listed = loaded.filter(|_| !saved.is_closed(plugin));
        let session = match (ahead, listed) {
            (Some(session), _) => Some(session),
            (None, Some(_)) => None,
            (None, None) => {
                let mut open = sessions
                    .values()
                    .filter(|session| session.plugin_filename().eq_ignore_ascii_case(plugin));
                match (open.next(), open.next()) {
                    (Some(session), None) => Some(session),
                    (Some(_), Some(_)) => {
                        return Err(RpcError::new(
                            "AmbiguousPlugin",
                            format!("More than one open plugin is named {plugin}; close one of them"),
                        ))
                    }
                    (None, _) if loaded.is_none() && saved.env.is_none() => return Err(unavailable()),
                    (None, _) => {
                        return Err(RpcError::new(
                            "PluginNotLoaded",
                            format!("Plugin is not loaded: {plugin}"),
                        ))
                    }
                }
            }
        };
        let file_path = match (loaded, session) {
            (Some((_, info)), _) if ahead.is_some() || listed.is_some() => info.path.clone(),
            (_, Some(session)) => session.display_path.clone(),
            (_, None) => String::new(),
        };
        let stamp: TreeStamp = (instance, session.map(WorkspaceSession::edit_stamp));
        let cached = self
            .tree_cache
            .lock()
            .unwrap_or_else(PoisonError::into_inner)
            .get(&key)
            .filter(|(filled, _)| *filled == stamp)
            .map(|(_, tree)| Arc::clone(tree));
        if let Some(tree) = cached {
            return Ok((file_path, tree));
        }
        let view = session
            .map(|session| session.plugin.as_env())
            .transpose()
            .map_err(failed)?;
        drop(sessions);

        let records = match (view.as_ref(), loaded) {
            (Some(view), _) => view.plugin_records(0),
            (None, Some((index, _))) => saved.env.as_ref().ok_or_else(unavailable)?.plugin_records(index),
            (None, None) => return Err(unavailable()),
        }
        .map_err(failed)?;
        let tree = Arc::new(PluginTree::new(records));
        let mut cache = self.tree_cache.lock().unwrap_or_else(PoisonError::into_inner);
        cache.retain(|_, (filled, _)| filled.0 == instance);
        cache.insert(key, (stamp, Arc::clone(&tree)));
        Ok((file_path, tree))
    }

    fn scan_conflicts(&self) -> Result<Value, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(|| {
            RpcError::new("PluginBackendUnavailable", "Load a game or plugins first.")
        })?;
        let rows = env
            .classify_conflicts()
            .map_err(|e| RpcError::new("ScanConflictsFailed", e.to_string()))?;
        let records: HashSet<&str> = rows
            .iter()
            .filter(|row| !NON_CONFLICT_CATEGORIES.contains(&row.category.as_str()))
            .map(|row| row.record.as_str())
            .collect();
        let count = records.len();
        Ok(Value::String(format!(
            "Found {count} conflicted record{} across {} loaded plugins.",
            if count == 1 { "" } else { "s" },
            guard.plugins.len()
        )))
    }

    fn get_plugins(&self) -> Value {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        // Constraint: env_state is locked before sessions, never after.
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let dirty = |path: &str| {
            !sessions.is_empty()
                && sessions
                    .get(&normalize_session_key(Path::new(path)))
                    .is_some_and(|session| session.dirty_tracker.is_dirty())
        };
        let mut names = HashSet::new();
        let mut rows = Vec::new();
        for (index, info) in guard.plugins.iter().enumerate() {
            let pending = dirty(&info.path);
            // A closed plugin comes back while it holds unsaved edits, so they cannot be lost from sight.
            if pending || !guard.is_closed(&info.filename) {
                names.insert(info.filename.to_ascii_lowercase());
                rows.push(plugin_row(index, info, pending));
            }
        }
        let mut outside: Vec<&WorkspaceSession> = sessions.values().collect();
        outside.sort_by(|a, b| a.display_path.cmp(&b.display_path));
        let mut index = guard.plugins.len();
        for session in outside {
            // Constraint: the tree addresses a plugin by name, so each name has one row and cannot shadow a closed load-order plugin.
            let lower = session.plugin_filename().to_ascii_lowercase();
            if !guard.is_closed(&lower) && names.insert(lower) {
                let info = session_info(session, &guard.plugins);
                rows.push(plugin_row(index, &info, session.dirty_tracker.is_dirty()));
                index += 1;
            }
        }
        Value::String(Value::Array(rows).to_string())
    }

    fn get_mo2_status(&self) -> Value {
        let mut pending: Vec<String> = dirty_sessions(&self.sessions).into_iter().map(|(_, name)| name).collect();
        pending.sort();
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let stale_config = guard.is_watch_kind_stale(WatchKind::Config);
        let stale_load_order = guard.is_watch_kind_stale(WatchKind::LoadOrder);
        let stale = stale_config || stale_load_order;
        json!({
            "loaded": guard.env.is_some() && !guard.instance_path.is_empty(),
            "instancePath": guard.instance_path,
            "profile": guard.profile,
            "dataFolder": guard.data_folder,
            "pluginCount": guard.plugins.len(),
            "loadedAtUnixMs": guard.loaded_at_unix_ms,
            "stale": stale,
            "staleConfig": stale_config,
            "staleLoadOrder": stale_load_order,
            "nativePluginBackend": self.runtime.library.is_some(),
            "pendingPlugins": pending,
        })
    }

    fn load_mo2_instance(
        &self,
        instance_path: &str,
        requested_profile: Option<&str>,
    ) -> Result<Value, RpcError> {
        let Some(lib) = self.runtime.library.as_ref() else {
            return Err(RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            ));
        };
        let instance = Path::new(instance_path);
        let profile_arg = requested_profile.filter(|p| !p.trim().is_empty());
        let instance_fields = lib
            .mo2_instance_read(instance)
            .map_err(|e| RpcError::new("Mo2LoadFailed", e.to_string()))?;
        let resolved_profile = profile_arg
            .map(str::to_string)
            .or_else(|| extract_mo2_profile(&instance_fields))
            .unwrap_or_default();
        if resolved_profile.is_empty() {
            return Err(RpcError::new(
                "Mo2ProfileMissing",
                "Could not determine an active MO2 profile for this instance",
            ));
        }

        let profiles_dir = mo2_profiles_dir(instance, &instance_fields);
        let watched_files = capture_mo2_watch_files(instance, &profiles_dir, &resolved_profile);

        let (_mod_rows, plugin_rows) = lib
            .mo2_profile_read(instance, Some(&resolved_profile))
            .map_err(|e| RpcError::new("Mo2LoadFailed", e.to_string()))?;
        let path_rows = lib
            .mo2_plugin_paths(instance, Some(&resolved_profile))
            .map_err(|e| RpcError::new("Mo2LoadFailed", e.to_string()))?;
        let mut implicit_masters = mo2_implicit_masters(
            lib.official_plugins(RadicleOfficialTable::OgNg)
                .unwrap_or_default(),
        );
        if let Some(mo2_data_dir) = instance_fields
            .get(2)
            .filter(|dir| !dir.trim().is_empty())
            .map(Path::new)
        {
            append_ccc_implicit_masters(mo2_data_dir, &mut implicit_masters, |p| lib.ccc_read(p))?;
        }
        let paths = resolve_mo2_active_plugin_paths(&implicit_masters, &plugin_rows, &path_rows);
        let stamps_before = capture_plugin_stamps(&paths);
        let env = lib
            .load_env_cancellable(&paths, &self.load_cancel)
            .map_err(env_load_error)?;
        let plugins = env
            .all_plugins()
            .map_err(|e| RpcError::new("EnvInspectFailed", e.to_string()))?;
        let plugin_stamps = resolve_loaded_plugin_stamps(&stamps_before, &plugins);
        self.claim_commit()?;

        {
            let mut guard = self.runtime.env_state.write().expect("env_state lock poisoned");
            guard.env = Some(env);
            guard.generation = guard.generation.wrapping_add(1);
            guard.plugins = plugins;
            guard.plugin_stamps = plugin_stamps;
            guard.instance_path = instance_path.to_string();
            guard.profile = resolved_profile;
            guard.data_folder.clear();
            guard.closed.clear();
            guard.loaded_at_unix_ms = now_unix_ms();
            guard.watched_files = watched_files;
        }
        self.schedule_background_index_warm();
        Ok(Value::Null)
    }

    fn load_data_folder(&self, requested: &str) -> Result<Value, RpcError> {
        let Some(lib) = self.runtime.library.as_ref() else {
            return Err(RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            ));
        };
        let data_dir = {
            let s = self.settings.read().expect("settings lock poisoned");
            resolve_data_dir(requested, &s.data_folder, &s.fallout4_path)?
        };
        let ccc_path = find_ccc_file(&data_dir);
        let plugins_txt = find_data_plugins_txt(&data_dir, ccc_path.as_deref());
        let mut watched_files = Vec::new();
        if let Some(list_path) = plugins_txt.clone() {
            watched_files.push(WatchedFile::capture(list_path, WatchKind::LoadOrder));
        }
        if let Some(ccc) = ccc_path.clone() {
            watched_files.push(WatchedFile::capture(ccc, WatchKind::Config));
        }
        let assembly = lib
            .load_order_assemble(
                &data_dir,
                plugins_txt.as_deref(),
                ccc_path.as_deref(),
                RadicleOfficialTable::OgNg,
            )
            .map_err(|e| RpcError::new("LoadOrderFailed", e.to_string()))?;
        if assembly.failed {
            let detail = if assembly.findings.is_empty() {
                "Load order assembly failed".to_string()
            } else {
                format!("Load order assembly failed: {}", assembly.findings.join("; "))
            };
            return Err(RpcError::new("LoadOrderFailed", detail));
        }
        let (paths, missing_plugins) = require_active_data_plugins(&data_dir, &assembly.rows)?;
        let stamps_before = capture_plugin_stamps(&paths);
        let env = lib
            .load_env_cancellable(&paths, &self.load_cancel)
            .map_err(env_load_error)?;
        let plugins = env
            .all_plugins()
            .map_err(|e| RpcError::new("EnvInspectFailed", e.to_string()))?;
        let plugin_stamps = resolve_loaded_plugin_stamps(&stamps_before, &plugins);
        self.claim_commit()?;
        let count = plugins.len();
        let (errors, warnings) = format_assembly_findings(&assembly.findings);

        let loaded_folder = data_dir.to_string_lossy().into_owned();
        {
            let mut guard = self.runtime.env_state.write().expect("env_state lock poisoned");
            guard.env = Some(env);
            guard.generation = guard.generation.wrapping_add(1);
            guard.plugins = plugins;
            guard.plugin_stamps = plugin_stamps;
            guard.instance_path.clear();
            guard.profile.clear();
            guard.data_folder = loaded_folder.clone();
            guard.closed.clear();
            guard.loaded_at_unix_ms = now_unix_ms();
            guard.watched_files = watched_files;
        }
        self.schedule_background_index_warm();
        Ok(json!({
            "dataFolder": loaded_folder,
            "plugins": count,
            "failedPlugins": missing_plugins,
            "errors": errors,
            "warnings": warnings,
        }))
    }

    fn scan_broken_refs(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin_raw = string_arg(args, 0).trim();
        let plugin = (!plugin_raw.is_empty()).then_some(plugin_raw);
        let (explicit_limit, effective_limit) = parse_broken_refs_limit(args.get(1))?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "PluginBackendUnavailable",
                "Load a game or plugins first.",
            ));
        };
        let findings = env
            .check_errors(plugin, effective_limit.saturating_add(1))
            .map_err(|e| RpcError::new("CheckErrorsFailed", e.to_string()))?;
        Ok(build_broken_refs_response(findings, explicit_limit, effective_limit))
    }
}

impl RpcTarget for AppInteropTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetPlugins" | "RefreshTree" => Ok(self.get_plugins()),
            "GetMo2Status" => Ok(self.get_mo2_status()),
            "BrowseForMo2Folder" => self.browse_for_mo2_folder(),
            "OpenMo2Profile" => {
                let instance = string_arg(args, 0);
                if instance.is_empty() {
                    return Err(RpcError::new("Mo2InstanceMissing", "MO2 instance path is empty"));
                }
                let profile = string_arg(args, 1);
                let profile_opt = (!profile.trim().is_empty()).then_some(profile.trim());
                self.cancellable_load(|| self.load_mo2_instance(instance, profile_opt))
            }
            "LoadEnvironment" => {
                let instance = self
                    .settings
                    .read()
                    .expect("settings lock poisoned")
                    .mo2_instance_path
                    .clone();
                if instance.is_empty() {
                    return Err(RpcError::new(
                        "EnvironmentUnavailable",
                        "No MO2 instance is configured",
                    ));
                }
                self.cancellable_load(|| self.load_mo2_instance(&instance, None))
            }
            "LoadDataFolder" => {
                self.cancellable_load(|| self.load_data_folder(string_arg(args, 0).trim()))
            }
            "ReloadMo2Profile" => {
                let (active_instance, active_profile) = {
                    let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
                    (guard.instance_path.clone(), guard.profile.clone())
                };
                let (instance, profile_opt) = if !active_instance.is_empty() {
                    let prof = (!active_profile.trim().is_empty()).then_some(active_profile);
                    (active_instance, prof)
                } else {
                    let configured = self
                        .settings
                        .read()
                        .expect("settings lock poisoned")
                        .mo2_instance_path
                        .clone();
                    (configured, None)
                };
                if instance.is_empty() {
                    return Err(RpcError::new("Mo2InstanceMissing", "No MO2 instance is configured"));
                }
                self.cancellable_load(|| {
                    self.load_mo2_instance(&instance, profile_opt.as_deref())
                })?;
                Ok(self.get_mo2_status())
            }
            "CancelLoad" => Ok(self.cancel_load()),
            "ScanBrokenRefs" => self.scan_broken_refs(args),
            "GetChildren" => self.get_children(string_arg(args, 0)),
            "OpenRecord" => Ok(Value::String(open_record_key(string_arg(args, 0)).to_string())),
            "ScanConflicts" => self.scan_conflicts(),
            _ => Err(RpcError::unknown_method("appInterop", method)),
        }
    }
}

fn mo2_profiles_dir(instance: &Path, instance_fields: &[String]) -> PathBuf {
    instance_fields
        .get(6)
        .filter(|dir| !dir.trim().is_empty())
        .map(PathBuf::from)
        .unwrap_or_else(|| instance.join("profiles"))
}

fn capture_mo2_watch_files(
    instance_dir: &Path,
    profiles_dir: &Path,
    profile: &str,
) -> Vec<WatchedFile> {
    let mut watched = vec![WatchedFile::capture(
        instance_dir.join("ModOrganizer.ini"),
        WatchKind::Config,
    )];
    if !profile.trim().is_empty() {
        let profile_root = profiles_dir.join(profile);
        watched.push(WatchedFile::capture(
            profile_root.join("plugins.txt"),
            WatchKind::LoadOrder,
        ));
        watched.push(WatchedFile::capture(
            profile_root.join("modlist.txt"),
            WatchKind::LoadOrder,
        ));
        watched.push(WatchedFile::capture(
            profile_root.join("loadorder.txt"),
            WatchKind::LoadOrder,
        ));
    }
    watched
}

fn mo2_implicit_masters(official_dlc: Vec<String>) -> Vec<String> {
    let mut masters = Vec::with_capacity(official_dlc.len() + 1);
    masters.push("Fallout4.esm".to_string());
    for name in official_dlc {
        if !name.eq_ignore_ascii_case("Fallout4.esm") {
            masters.push(name);
        }
    }
    masters
}

fn resolve_mo2_active_plugin_paths(
    implicit_masters: &[String],
    plugin_rows: &[String],
    path_rows: &[String],
) -> Vec<PathBuf> {
    let mut path_map: HashMap<String, PathBuf> = HashMap::new();
    for row in path_rows {
        let Some((key, path)) = row.split_once('\t') else {
            continue;
        };
        let key = key.trim().to_ascii_lowercase();
        let path = path.trim();
        if !key.is_empty() && !path.is_empty() {
            path_map.insert(key, PathBuf::from(path));
        }
    }

    let mut ordered = Vec::new();
    let mut seen = HashSet::new();
    for master in implicit_masters {
        let lower = master.trim().to_ascii_lowercase();
        if lower.is_empty() || !seen.insert(lower.clone()) {
            continue;
        }
        if let Some(path) = path_map.get(&lower) {
            ordered.push(path.clone());
        }
    }
    for row in plugin_rows {
        let mut parts = row.split('\t');
        let Some(name) = parts.next().map(str::trim).filter(|n| !n.is_empty()) else {
            continue;
        };
        let active = parts.next().map(str::trim).unwrap_or("0");
        if active == "0" {
            continue;
        }
        let lower = name.to_ascii_lowercase();
        if !seen.insert(lower.clone()) {
            continue;
        }
        if let Some(path) = path_map.get(&lower) {
            ordered.push(path.clone());
        }
    }
    ordered
}

pub(crate) fn resolve_data_dir(
    requested: &str,
    data_folder: &str,
    fallout4_path: &str,
) -> Result<PathBuf, RpcError> {
    if !requested.is_empty() {
        Ok(PathBuf::from(requested))
    } else if !data_folder.is_empty() {
        Ok(PathBuf::from(data_folder))
    } else if !fallout4_path.is_empty() {
        Ok(PathBuf::from(fallout4_path).join("Data"))
    } else {
        Err(RpcError::new(
            "DataFolderMissing",
            "Configure DataFolder or Fallout4Path in settings first",
        ))
    }
}

/// Where the plugin list of a Data folder can be, best first.
pub(crate) fn data_plugins_txt_candidates(data_dir: &Path, ccc_path: Option<&Path>) -> Vec<PathBuf> {
    let mut candidates = vec![data_dir.join("plugins.txt")];
    if let Ok(local_app_data) = std::env::var("LOCALAPPDATA") {
        let trimmed = local_app_data.trim();
        if !trimmed.is_empty() {
            let mut app_dirs = Vec::new();
            if let Some(stem) = ccc_path
                .and_then(|p| p.file_stem())
                .and_then(|s| s.to_str())
                .filter(|s| !s.is_empty())
            {
                app_dirs.push(stem.to_string());
            }
            if let Some(root_name) = data_dir
                .parent()
                .and_then(|p| p.file_name())
                .and_then(|s| s.to_str())
                .filter(|s| !s.is_empty())
            {
                let compact: String = root_name.chars().filter(|c| !c.is_whitespace()).collect();
                if !compact.is_empty() && !app_dirs.iter().any(|d| d.eq_ignore_ascii_case(&compact))
                {
                    app_dirs.push(compact);
                }
                if !app_dirs.iter().any(|d| d.eq_ignore_ascii_case(root_name)) {
                    app_dirs.push(root_name.to_string());
                }
            }
            candidates.extend(app_dirs.iter().map(|dir| PathBuf::from(trimmed).join(dir).join("plugins.txt")));
        }
    }
    candidates
}

pub(crate) fn find_data_plugins_txt(data_dir: &Path, ccc_path: Option<&Path>) -> Option<PathBuf> {
    data_plugins_txt_candidates(data_dir, ccc_path).into_iter().find(|path| path.is_file())
}

pub(crate) fn find_ccc_file(data_dir: &Path) -> Option<PathBuf> {
    let game_root = data_dir.parent()?;
    let entries = fs::read_dir(game_root).ok()?;
    let mut matches: Vec<PathBuf> = entries
        .flatten()
        .map(|entry| entry.path())
        .filter(|path| {
            path.is_file()
                && path
                    .extension()
                    .and_then(|ext| ext.to_str())
                    .is_some_and(|ext| ext.eq_ignore_ascii_case("ccc"))
        })
        .collect();
    matches.sort();
    matches.into_iter().next()
}

fn format_assembly_findings(findings: &[String]) -> (Vec<Value>, Vec<String>) {
    let mut errors = Vec::new();
    let mut warnings = Vec::new();
    for finding in findings {
        let mut parts = finding.splitn(3, '\t');
        let code = parts.next().unwrap_or("").trim();
        let plugin = parts.next().unwrap_or("").trim();
        let detail = parts.next().unwrap_or("").trim();
        if !plugin.is_empty() && code.to_ascii_lowercase().contains("skip") {
            let reason = if detail.is_empty() { code } else { detail };
            errors.push(json!({
                "plugin": plugin,
                "error": reason,
            }));
        } else {
            warnings.push(finding.clone());
        }
    }
    (errors, warnings)
}

fn append_ccc_implicit_masters<F>(
    mo2_data_dir: &Path,
    implicit_masters: &mut Vec<String>,
    read_ccc: F,
) -> Result<(), RpcError>
where
    F: FnOnce(&Path) -> Result<Vec<String>, radicle_ffi::RadicleError>,
{
    if let Some(ccc_path) = find_ccc_file(mo2_data_dir) {
        let ccc_names = read_ccc(&ccc_path)
            .map_err(|e| RpcError::new("CccReadFailed", e.to_string()))?;
        implicit_masters.extend(ccc_names);
    }
    Ok(())
}

fn require_active_data_plugins(
    data_dir: &Path,
    rows: &[String],
) -> Result<(Vec<PathBuf>, usize), RpcError> {
    let (paths, missing_plugins) = select_active_data_plugins(data_dir, rows);
    if paths.is_empty() {
        return Err(RpcError::new(
            "NoActivePlugins",
            format!(
                "No active plugins resolved in {} ({missing_plugins} missing)",
                data_dir.display()
            ),
        ));
    }
    Ok((paths, missing_plugins))
}

pub(crate) fn select_active_data_plugins(data_dir: &Path, rows: &[String]) -> (Vec<PathBuf>, usize) {
    let mut active_paths = Vec::new();
    let mut missing = 0usize;
    for row in rows {
        let mut parts = row.split('\t');
        let Some(name) = parts.next().map(str::trim).filter(|n| !n.is_empty()) else {
            continue;
        };
        let checked = parts.next().map(str::trim).unwrap_or("1");
        if checked == "0" {
            continue;
        }
        let path = data_dir.join(name);
        if path.is_file() {
            active_paths.push(path);
        } else {
            missing += 1;
        }
    }
    (active_paths, missing)
}

pub(crate) fn extract_mo2_profile(fields: &[String]) -> Option<String> {
    let first = fields.first()?.trim();
    if first.is_empty() {
        return None;
    }
    Some(first.to_string())
}

fn now_unix_ms() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| d.as_millis() as u64)
}

const MAX_BROKEN_REFS_LIMIT: usize = 100_000;

fn parse_broken_refs_limit(arg: Option<&Value>) -> Result<(Option<usize>, usize), RpcError> {
    match arg {
        None | Some(Value::Null) => Ok((None, MAX_BROKEN_REFS_LIMIT)),
        Some(Value::Number(n)) => match n.as_u64() {
            Some(0) => Ok((None, MAX_BROKEN_REFS_LIMIT)),
            Some(v) => { let c = (v as usize).min(MAX_BROKEN_REFS_LIMIT); Ok((Some(c), c)) }
            None => Err(RpcError::new("InvalidArgument", "limit must be a non-negative integer")),
        },
        Some(_) => Err(RpcError::new("InvalidArgument", "limit must be a non-negative integer")),
    }
}

fn build_broken_refs_response(mut findings: Vec<String>, explicit: Option<usize>, eff: usize) -> Value {
    let truncated = findings.len() > eff;
    if truncated { findings.truncate(eff); }
    let limit = if explicit.is_some() || truncated { json!(eff) } else { Value::Null };
    json!({ "findings": findings, "returned": findings.len(), "limit": limit, "truncated": truncated })
}

#[cfg(test)]
mod scan_broken_refs_tests {
    use super::*;

    #[test]
    fn broken_refs_limit_and_truncation_metadata_work() {
        assert_eq!(parse_broken_refs_limit(None).unwrap(), (None, MAX_BROKEN_REFS_LIMIT));
        assert_eq!(parse_broken_refs_limit(Some(&json!(0))).unwrap(), (None, MAX_BROKEN_REFS_LIMIT));
        assert_eq!(parse_broken_refs_limit(Some(&json!(25))).unwrap(), (Some(25), 25));
        assert_eq!(parse_broken_refs_limit(Some(&json!(-1))).unwrap_err().kind, "InvalidArgument");

        let capped = build_broken_refs_response(vec!["a".into(), "b".into(), "c".into()], Some(2), 2);
        assert_eq!(capped, json!({"findings": ["a", "b"], "returned": 2, "limit": 2, "truncated": true}));

        let full = build_broken_refs_response(vec!["a".into()], None, MAX_BROKEN_REFS_LIMIT);
        assert_eq!(full, json!({"findings": ["a"], "returned": 1, "limit": Value::Null, "truncated": false}));
    }
}

#[cfg(test)]
#[path = "app_interop_tests.rs"]
mod tests;
