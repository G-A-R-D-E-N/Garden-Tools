pub(crate) mod browse;
mod edit;
mod io;
mod resolve;
mod sibling;
mod translation;
#[cfg(test)]
mod apply_tests;
#[cfg(test)]
mod test_tables;
#[cfg(test)]
mod opened_tests;
#[cfg(test)]
mod tests;
mod types;

use std::{
    collections::HashMap,
    path::{Path, PathBuf},
    sync::{Arc, Mutex, RwLock},
};

use radicle_ffi::localization::{LocalizationTables, StringSource};
use radicle_ffi::string_edit::TranslationDictionary;
use serde_json::{json, Value};

use crate::{
    output_policy::OutputPolicy,
    rpc::{bool_arg, string_arg, RpcError, RpcTarget},
    runtime::RadicleRuntime,
    settings::Settings,
    tool_util::{display, int_arg, radicle_err},
    plugin_save_guard::{refuse_game_data_write, refuse_read_only_plugin},
    workspace_hook::plugin_key,
    workspace_session::{SessionStore, WorkspaceSession},
    workspace_target::WorkspaceTarget,
};

use io::{
    apply_localized_edits_on_plugin, capture_file_backups, clone_localization_tables,
    ensure_canonical_table_paths, restore_file_backups, table_paths, EditWriteContext,
};
use edit::{
    current_stages, flag_outside_changes, has_table_edits, load_effective, load_readable, load_resolved, other_languages, plugin_on_disk,
    rebaseline, refuse_changed_tables, refuse_stale_stages, reserve_sibling_ids, resolve_complete,
    save_removes_ids, table_files,
};
use resolve::{resolve_strings_dir_with_ba2, GameArchives, SnapshotPaths};
#[cfg(test)]
use resolve::{candidate_string_archives, resolve_strings_dir_with_ba2_ops, select_unique_loose_match};
use sibling::{plugin_stem, PreparedSiblingLanguage};
use types::{RecordStringEdit, StagedEntry, StagedKey};

fn run_localized_edits_and_write(
    session: &mut WorkspaceSession,
    ctx: &EditWriteContext<'_>,
    edits: &[RecordStringEdit],
    tables: &mut LocalizationTables,
) -> Result<(Vec<Value>, Vec<PreparedSiblingLanguage>, bool), RpcError> {
    let (results, sibling_updates, _backups, deltas) = session.run_transactional_rpc_with_rollback(
        ctx.lib,
        |plugin| apply_localized_edits_on_plugin(plugin, ctx, edits, tables),
        |(_, _, backups, _)| restore_file_backups(backups),
    )?;
    let mut overwrote_outside = false;
    if let Some(stage) = ctx.staged.get(&(ctx.session_key.to_string(), ctx.language.to_string())) {
        let own = table_paths(&ctx.dir.join("Strings"), ctx.plugin_name, ctx.language);
        // Constraint: a staged target's own deltas are only bytes its stage never read.
        overwrote_outside = deltas.iter().any(|d| own.contains(&d.path));
        if !stage.overwrote_outside {
            session.forget_table_paths(&own);
        }
    }
    session.attach_last_table_deltas(deltas);
    Ok((results, sibling_updates, overwrote_outside))
}

pub(crate) const DEFAULT_LANGUAGE: &str = "en";

fn revalidate_stage<T>(
    staged: &mut HashMap<StagedKey, StagedEntry<T>>,
    key: &StagedKey,
    session_instance: u64,
    env_generation: u64,
    allow_unsaved_recovery: bool,
) -> Result<bool, RpcError> {
    // Constraint: a saved stage is never reused, so later changes to the saved files are not overwritten.
    staged.retain(|(plugin, _), entry| *plugin != key.0 || !entry.saved);
    let foreign = staged.get(key).is_some_and(|entry| {
        entry.env_generation != env_generation || entry.session_instance != session_instance
    });
    if foreign && !allow_unsaved_recovery {
        return Err(RpcError::new(
            "StagedStringsSessionConflict",
            "Unsaved staged string tables remain from a previous session or environment; keep them with Save string tables (SaveStringTables with recover=true) or drop them with Discard edits (DiscardStringEdits). Before discarding Localize tables, close the plugin or pass force=true (force only drops tables the open plugin does not use)",
        ));
    }
    Ok(foreign)
}

fn apply_sibling_stage_updates(
    staged: &mut HashMap<StagedKey, StagedEntry<LocalizationTables>>,
    session_key: &str,
    session_instance: u64,
    sibling_updates: Vec<PreparedSiblingLanguage>,
) {
    for update in sibling_updates {
        let Some(reloaded) = update.reloaded_stage else {
            continue;
        };
        let sibling_key = (session_key.to_string(), update.language);
        let Some(entry) = staged.get_mut(&sibling_key) else {
            continue;
        };
        if entry.session_instance != session_instance {
            continue;
        }
        entry.tables = reloaded;
    }
}

fn parse_record_string_edits(args: &[Value]) -> Result<Vec<RecordStringEdit>, RpcError> {
    let edits_val = args
        .get(2)
        .and_then(Value::as_array)
        .ok_or_else(|| RpcError::new("InvalidArguments", "An edits array is required"))?;
    if edits_val.is_empty() {
        return Err(RpcError::new("InvalidArguments", "At least one string edit is required"));
    }

    let mut edits = Vec::with_capacity(edits_val.len());
    for item in edits_val {
        let obj = item
            .as_object()
            .ok_or_else(|| RpcError::new("InvalidArguments", "Each edit must be an object"))?;
        if obj.get("remove").and_then(Value::as_bool).unwrap_or(false) {
            return Err(RpcError::new(
                "UnsupportedStringEdit",
                "Direct string-table entry removal by ID is not supported; use Radicle record localization workflows instead",
            ));
        }
        let record_plugin = obj
            .get("recordPlugin")
            .and_then(Value::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty());
        let local_id = obj
            .get("localId")
            .and_then(Value::as_u64)
            .and_then(|v| u32::try_from(v).ok());
        let subrecord = obj
            .get("subrecord")
            .and_then(Value::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty());
        let (Some(record_plugin), Some(local_id), Some(subrecord)) =
            (record_plugin, local_id, subrecord)
        else {
            return Err(RpcError::new(
                "UnsupportedStringEdit",
                "Direct by-ID string table mutations are not supported; edits must reference a plugin record (recordPlugin, localId, subrecord) so Radicle writes the string tables",
            ));
        };
        let index = match obj.get("index") {
            None | Some(Value::Null) => 0,
            Some(v) => v
                .as_u64()
                .and_then(|n| usize::try_from(n).ok())
                .ok_or_else(|| {
                    RpcError::new("InvalidArguments", "index must be a nonnegative integer")
                })?,
        };
        let text = obj
            .get("text")
            .and_then(Value::as_str)
            .filter(|s| !s.is_empty())
            .ok_or_else(|| {
                RpcError::new(
                    "InvalidArguments",
                    "Non-empty text is required for localized string edits",
                )
            })?;
        edits.push(RecordStringEdit {
            record_plugin: record_plugin.to_string(),
            local_id,
            subrecord: subrecord.to_string(),
            index,
            text: text.to_string(),
        });
    }
    Ok(edits)
}

pub struct StringsTarget {
    runtime: RadicleRuntime,
    policy: OutputPolicy,
    sessions: Arc<SessionStore>,
    workspace: WorkspaceTarget,
    staged: Mutex<HashMap<StagedKey, StagedEntry<LocalizationTables>>>,
    dictionaries: Mutex<HashMap<String, TranslationDictionary>>,
}

struct Request {
    path: String,
    key: String,
    language: String,
    data_dirs: Vec<PathBuf>,
}

pub(super) fn language_arg(args: &[Value], index: usize) -> Result<String, RpcError> {
    let raw = string_arg(args, index).trim();
    let language = if raw.is_empty() { DEFAULT_LANGUAGE } else { raw };
    if !language.chars().all(|c| c.is_ascii_alphabetic()) {
        return Err(RpcError::new("InvalidLanguage", "language must be ASCII letters only"));
    }
    Ok(language.to_ascii_lowercase())
}

fn request(target: &StringsTarget, args: &[Value], language_index: usize) -> Result<Request, RpcError> {
    let path = string_arg(args, 0).trim().to_string();
    if path.is_empty() {
        return Err(RpcError::new("InvalidArguments", "A plugin path is required"));
    }
    Ok(Request {
        key: plugin_key(&target.runtime, &target.sessions, &path)?,
        language: language_arg(args, language_index)?,
        path,
        data_dirs: Vec::new(),
    })
}

fn plugin_file_name(session: &WorkspaceSession) -> String {
    session
        .canonical_path
        .file_name()
        .map(|n| n.to_string_lossy().into_owned())
        .unwrap_or_default()
}

fn data_dir(session: &WorkspaceSession) -> PathBuf {
    session
        .canonical_path
        .parent()
        .map(Path::to_path_buf)
        .unwrap_or_default()
}

// Constraint: neither official plugins nor plugins sharing their string table names are written, even with `force`.
fn refuse_official_name(
    plugin: &str,
    kind: &'static str,
    is_official: impl Fn(&str) -> radicle_ffi::Result<bool>,
) -> Result<(), RpcError> {
    let name = WorkspaceTarget::plugin_filename(Path::new(plugin));
    let master = format!("{}.esm", plugin_stem(&name));
    let official = |name: &str| is_official(name).map_err(|e| radicle_err(kind, e));
    if official(&name)? || official(&master)? {
        return Err(RpcError::new(kind, format!("Refusing to write an official game plugin or its string tables: {name}")));
    }
    Ok(())
}

fn outcome_json(outcome: radicle_ffi::localization::LocalizationOutcome) -> Value {
    json!({
        "ok": true,
        "status": outcome.status,
        "converted": outcome.converted,
        "emptyText": outcome.empty_text,
    })
}

impl StringsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>, workspace: &WorkspaceTarget) -> Self {
        Self {
            workspace: WorkspaceTarget::with_sessions(runtime.clone(), settings.clone(), workspace.sessions.clone()),
            policy: OutputPolicy::new(runtime.clone(), settings),
            runtime,
            sessions: workspace.sessions.clone(),
            staged: Mutex::new(HashMap::new()),
            dictionaries: Mutex::new(HashMap::new()),
        }
    }

    fn drop_discarded_stages(&self) {
        let gone = self.sessions.take_discarded();
        if gone.is_empty() {
            return;
        }
        let archives = self.archives();
        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        // A stage the saved plugin still needs stays, to be saved with `recover`.
        staged.retain(|key, entry| {
            !gone.contains(&entry.session_instance) || self.refuse_losing_stage(key, entry, &archives, None).is_err()
        });
    }

    fn refuse_official(&self, req: &Request, kind: &'static str) -> Result<(), RpcError> {
        // Without Radicle nothing can be opened or staged, so the caller's own error applies.
        let Some(lib) = self.runtime.library.as_ref() else {
            return Ok(());
        };
        refuse_official_name(&req.key, kind, |name| lib.is_official_plugin_name(name))
    }

    fn writable_request(&self, args: &[Value], language_index: usize, kind: &'static str) -> Result<Request, RpcError> {
        let mut req = request(self, args, language_index)?;
        self.refuse_official(&req, kind)?;
        self.refuse_game_data(&mut req)?;
        Ok(req)
    }

    // Constraint: locks env_state and then sessions, so call it with neither held.
    fn refuse_game_data(&self, req: &mut Request) -> Result<(), RpcError> {
        req.data_dirs = self.workspace.game_data_dirs();
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let open = sessions.get(&req.key).map(|session| session.canonical_path.clone());
        drop(sessions);
        refuse_game_data_write(&open.unwrap_or_else(|| PathBuf::from(&req.key)), &req.data_dirs)
    }

    fn current_env_generation(&self) -> u64 {
        self.runtime.env_state.read().expect("env_state lock poisoned").generation
    }

    fn open_session<'a>(
        sessions: &'a mut HashMap<String, WorkspaceSession>,
        req: &Request,
    ) -> Result<&'a mut WorkspaceSession, RpcError> {
        sessions.get_mut(&req.key).ok_or_else(|| {
            RpcError::new(
                "PluginNotOpen",
                format!("Open the plugin in workspace first: {}", req.path),
            )
        })
    }

    // Constraint: the panel never opens a plugin; locks env_state and sessions, so call it with neither held.
    fn ensure_open(&self, req: &Request) -> Result<(), RpcError> {
        if !self.sessions.lock().expect("workspace sessions lock poisoned").contains_key(&req.key) {
            self.workspace.open_plugin(&[Value::from(req.path.as_str())])?;
        }
        Ok(())
    }

    // Constraint: every write takes its session through this, under the lock it writes under.
    fn writable_session<'a>(
        &self,
        sessions: &'a mut HashMap<String, WorkspaceSession>,
        req: &Request,
    ) -> Result<&'a mut WorkspaceSession, RpcError> {
        let session = Self::open_session(sessions, req)?;
        refuse_read_only_plugin(self.policy.require_radicle()?, &session.canonical_path, &req.data_dirs)?;
        Ok(session)
    }

    // Constraint: locks env_state, so call it before locking sessions.
    fn guarded_strings_dir(&self, req: &Request, force: bool) -> Result<PathBuf, RpcError> {
        let dir = data_dir(Self::open_session(&mut self.sessions.lock().expect("workspace sessions lock poisoned"), req)?);
        let strings_dir = dir.join("Strings");
        self.policy.ensure_inside_roots(&strings_dir)?;
        self.policy.check_write_guard(&strings_dir, force)?;
        Ok(strings_dir)
    }

    fn set_localized_flag(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, usize::MAX, "PluginReadOnly")?;
        let localized = args.get(1).and_then(Value::as_bool).unwrap_or(true);
        let lib = self.policy.require_radicle()?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.writable_session(&mut sessions, &req)?;
        session.run_transactional(lib, "SetLocalizedFlagFailed", |plugin| {
            plugin.set_localized_flag(localized).map_err(|e| e.to_string())?;
            Ok(((), true))
        })?;
        let mut status = session.status_json()?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
            obj.insert("localized".to_string(), Value::Bool(localized));
        }
        Ok(status)
    }

    fn localize(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let lib = self.policy.require_radicle()?;
        let (env_generation, archives) = self.environment(lib);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.writable_session(&mut sessions, &req)?;
        let staged_key = (req.key.clone(), req.language.clone());
        let session_instance = session.instance;
        let table_revision = session.table_revision;
        let (dir, plugin_name) = (data_dir(session), plugin_file_name(session));
        let mut staged_tables = self.staged.lock().expect("staged string tables lock poisoned");
        revalidate_stage(&mut staged_tables, &staged_key, session_instance, env_generation, false)?;
        refuse_stale_stages(&staged_tables, &req.key, &dir.join("Strings"), &plugin_name, &session.written_tables)?;
        let mut run = |tables: &mut LocalizationTables| {
            session.run_transactional(lib, "LocalizePluginFailed", |plugin| {
                let outcome = plugin.localize(tables).map_err(|e| e.to_string())?;
                Ok((outcome, outcome.status == "converted"))
            })
        };
        let (outcome, staged, has_unsaved_stage) = match staged_tables.get_mut(&staged_key) {
            Some(entry) => {
                let outcome = run(&mut entry.tables)?;
                if outcome.status == "converted" && outcome.converted > 0 {
                    entry.saved = false;
                    entry.localize = true;
                }
                (outcome, true, !entry.saved)
            }
            None => {
                let baseline = table_files(&dir.join("Strings"), &plugin_name, &req.language)?;
                let mut tables = load_effective(lib, &dir, &plugin_name, &req.language, &archives)?;
                let outcome = run(&mut tables)?;
                let should_stage = outcome.status == "converted" && outcome.converted > 0;
                if should_stage {
                    staged_tables.insert(
                        staged_key,
                        StagedEntry {
                            session_instance,
                            env_generation,
                            table_revision,
                            saved: false,
                            tables,
                            baseline,
                            earlier: Vec::new(),
                            writes: session.written_tables.clone(),
                            localize: true,
                            overwrote_outside: false,
                        },
                    );
                }
                (outcome, should_stage, should_stage)
            }
        };
        drop(staged_tables);
        if has_unsaved_stage {
            session.unsaved_string_languages.insert(req.language.clone());
        }
        let mut reply = outcome_json(outcome);
        reply["staged"] = Value::Bool(staged);
        reply["plugin"] = session.status_json()?;
        Ok(reply)
    }

    fn delocalize(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let lib = self.policy.require_radicle()?;
        let (env_generation, archives) = self.environment(lib);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.writable_session(&mut sessions, &req)?;
        let staged_key = (req.key.clone(), req.language.clone());
        let session_instance = session.instance;
        let (dir, plugin_name) = (data_dir(session), plugin_file_name(session));
        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        revalidate_stage(&mut staged, &staged_key, session_instance, env_generation, false)?;
        refuse_stale_stages(&staged, &req.key, &dir.join("Strings"), &plugin_name, &session.written_tables)?;
        let mut run = |tables: &mut LocalizationTables| {
            session.run_transactional(lib, "DelocalizePluginFailed", |plugin| {
                let outcome = plugin.delocalize(tables).map_err(|e| e.to_string())?;
                Ok((outcome, outcome.status == "converted"))
            })
        };
        let result = match staged.get_mut(&staged_key) {
            Some(entry) => run(&mut entry.tables),
            None => {
                let mut tables = load_readable(lib, &dir, &plugin_name, &req.language, &archives)?;
                run(&mut tables)
            }
        };
        drop(staged);
        let mut reply = outcome_json(result?);
        reply["plugin"] = session.status_json()?;
        Ok(reply)
    }

    fn save_tables(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "StringSaveProtected")?;
        let force = bool_arg(args, 2);
        let recover = bool_arg(args, 3);
        let env_generation = self.current_env_generation();
        let archives = self.archives();
        let strings_dir = self.guarded_strings_dir(&req, force)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.writable_session(&mut sessions, &req)?;
        let staged_key = (req.key.clone(), req.language.clone());
        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        let recovering_prior = revalidate_stage(
            &mut staged,
            &staged_key,
            session.instance,
            env_generation,
            recover,
        )?;
        let entry = staged.get_mut(&staged_key).ok_or_else(|| {
            RpcError::new("NoStagedStrings", "There are no unsaved string table edits to save")
        })?;
        let lib = self.policy.require_radicle()?;
        let (dir, plugin_name) = (data_dir(session), plugin_file_name(session));
        if !force {
            refuse_changed_tables(entry, &strings_dir, &plugin_name, &req.language, &session.written_tables)?;
        }
        let on_disk = plugin_on_disk(lib, &session.canonical_path)?;
        let plugins: Vec<_> = std::iter::once(&session.plugin).chain(on_disk.as_ref()).collect();
        let removes =
            save_removes_ids(lib, &entry.tables, &dir, &plugin_name, &req.language, &archives, &plugins)?;
        let history = removes
            .then(|| lib.create_edit_history())
            .transpose()
            .map_err(|e| radicle_err("HistoryInitFailed", e))?;
        let replaced = capture_file_backups(&table_paths(&strings_dir, &plugin_name, &req.language))?;
        entry
            .tables
            .write(&dir, &plugin_name, &req.language)
            .map_err(|e| radicle_err("SaveStringTablesFailed", e))?;
        entry.saved = true;
        session.on_tables_saved(replaced.into_iter().map(|backup| (backup.path, backup.previous)));
        if let Some(history) = history {
            session.reset_history(history);
        }
        if recovering_prior {
            staged.remove(&staged_key);
        }
        session.unsaved_string_languages.remove(&req.language);
        Ok(json!({
            "ok": true,
            "stringsDir": display(&strings_dir),
            "language": req.language,
            "recovered": recovering_prior,
        }))
    }

    fn discard(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = request(self, args, 1)?;
        let force = bool_arg(args, 2);
        let key = (req.key.clone(), req.language);
        let archives = self.archives();
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        if !force {
            if let Some(entry) = staged.get(&key).filter(|entry| entry.localize) {
                let referenced_by_open = sessions
                    .get(&req.key)
                    .is_some_and(|session| session.instance == entry.session_instance);
                if referenced_by_open {
                    return Err(RpcError::new(
                        "StringsStillReferenced",
                        "The open plugin may still reference these string tables; delocalize it or close it first (force only drops tables it does not use)",
                    ));
                }
            }
        }
        let mut history = None;
        if let Some(entry) = staged.get(&key) {
            let open = sessions.get(&req.key).filter(|session| session.instance == entry.session_instance);
            self.refuse_losing_stage(&key, entry, &archives, open.map(|session| &session.plugin))?;
            // Constraint: Undo or Redo could bring back a plugin that uses the dropped IDs.
            if open.is_some() && entry.localize && !entry.saved {
                let lib = self.policy.require_radicle()?;
                history = Some(lib.create_edit_history().map_err(|e| radicle_err("HistoryInitFailed", e))?);
            }
        }
        let removed_entry = staged.remove(&key);
        if let Some(entry) = &removed_entry {
            if let Some(session) = sessions.get_mut(&req.key) {
                if session.instance == entry.session_instance {
                    session.unsaved_string_languages.remove(&key.1);
                    if let Some(history) = history {
                        session.reset_history(history);
                    }
                }
            }
        }
        Ok(json!({"ok": true, "discarded": removed_entry.is_some()}))
    }

    fn apply_edits(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let edits = parse_record_string_edits(args)?;
        let force = bool_arg(args, 3);

        let lib = self.policy.require_radicle()?;
        let (env_generation, archives) = self.environment(lib);
        let strings_dir = self.guarded_strings_dir(&req, force)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.writable_session(&mut sessions, &req)?;
        let staged_key = (req.key.clone(), req.language.clone());
        let session_instance = session.instance;
        let table_revision = session.table_revision;
        let (dir, plugin_name) = (data_dir(session), plugin_file_name(session));

        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        revalidate_stage(&mut staged, &staged_key, session_instance, env_generation, false)?;
        if has_table_edits(&staged, &req.key) {
            return Err(RpcError::new(
                "StagedStringEdits",
                "Save or discard the staged string table edits of this plugin first",
            ));
        }

        ensure_canonical_table_paths(&strings_dir, &plugin_name, &req.language)?;
        if !force {
            refuse_stale_stages(&staged, &req.key, &strings_dir, &plugin_name, &session.written_tables)?;
        }
        flag_outside_changes(&mut staged, &req, &strings_dir, &plugin_name, &session.written_tables);
        let mut unchanged = current_stages(&staged, &req.key, &strings_dir, &plugin_name)?;

        let sibling_languages = other_languages(lib, &dir, &plugin_name, &req, &staged, &archives)?;

        let (mut tables, tables_found) = match staged.get(&staged_key) {
            Some(entry) => (clone_localization_tables(lib, &entry.tables, &plugin_name, &req.language)?, true),
            None => {
                let resolved = resolve_complete(lib, &dir, &plugin_name, &req.language, &archives)?;
                let found = !resolved.loose_sources.is_empty() || !resolved.ba2_sources.is_empty();
                (load_resolved(lib, &resolved, &plugin_name, &req.language)?, found)
            }
        };

        let ctx = EditWriteContext {
            lib,
            dir: &dir,
            plugin_name: &plugin_name,
            language: &req.language,
            session_key: &req.key,
            session_instance,
            table_revision,
            sibling_languages: &sibling_languages,
            staged: &staged,
            archives: &archives,
            tables_found,
        };

        let others = staged.iter().filter(|((key, _), _)| *key == req.key).map(|(_, entry)| &entry.tables);
        reserve_sibling_ids(lib, &mut tables, &dir, &plugin_name, &sibling_languages, others, &archives)?;
        let (results, sibling_updates, overwrote_outside) =
            run_localized_edits_and_write(session, &ctx, &edits, &mut tables)?;
        let mut kept = false;
        if let Some(entry) = staged.get_mut(&staged_key) {
            entry.tables = tables;
            entry.table_revision = session.table_revision;
            entry.overwrote_outside |= overwrote_outside;
            kept = entry.overwrote_outside;
            entry.saved = !kept;
        }
        if overwrote_outside {
            unchanged.push(req.language.clone());
        }

        // Update reloaded sibling stages without marking them saved, because only remapped
        // table kinds were written to disk and other staged table kinds may still be unsaved.
        apply_sibling_stage_updates(
            &mut staged,
            &req.key,
            session_instance,
            sibling_updates,
        );
        rebaseline(&mut staged, &req.key, &unchanged, &strings_dir, &plugin_name);
        drop(staged);
        if !kept {
            session.unsaved_string_languages.remove(&req.language);
        }

        Ok(json!({
            "ok": true,
            "applied": results.len(),
            "stringsDir": display(&strings_dir),
            "language": req.language,
            "results": results,
        }))
    }

    fn with_snapshot<T>(
        &self,
        plugin_name: &str,
        language: &str,
        read: impl FnOnce(&radicle_ffi::localization::StringsSnapshot, usize, &SnapshotPaths) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let lib = self.policy.require_radicle()?;
        let name = plugin_name.trim();
        if name.is_empty() {
            return Err(RpcError::new("InvalidArguments", "A plugin name is required"));
        }
        let overlay = match self.loaded_plugin(name) {
            Ok(path) => self.stage_overlay(&path, language)?,
            Err(_) => None,
        };
        let fallback = self.policy.active_game_data_dir();
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(|| RpcError::new("EnvironmentUnavailable", "Load a game or plugins first."))?;
        let index = guard.plugins.iter().position(|p| p.filename.eq_ignore_ascii_case(name))
            .ok_or_else(|| RpcError::new("PluginNotLoaded", format!("Plugin is not loaded: {name}")))?;
        let data_dir = Path::new(&guard.plugins[index].path)
            .parent()
            .filter(|p| !p.as_os_str().is_empty())
            .map(Path::to_path_buf)
            .or_else(|| fallback.clone())
            .ok_or_else(|| RpcError::new("DataFolderUnavailable", "Configure the game Data folder first"))?;
        let archives = GameArchives { fallback, ..GameArchives::of(lib, &guard) };
        let mut resolved =
            resolve_strings_dir_with_ba2(lib, &data_dir, &data_dir.join("Strings"), name, language, &archives)?;
        if let Some(stage) = overlay {
            resolved.read_from(stage, &data_dir.join("Strings"), name, language);
        }
        let snapshot = lib.strings_snapshot(env, &resolved.effective_dir, language).map_err(|e| radicle_err("StringTablesLoadFailed", e))?;
        read(&snapshot, index, &resolved)
    }

    fn lookup(&self, args: &[Value]) -> Result<Value, RpcError> {
        let language = language_arg(args, 1)?;
        let id = u32::try_from(int_arg(args, 2, -1)).map_err(|_| RpcError::new("InvalidStringId", "String ID must be a 32-bit integer"))?;
        self.with_snapshot(string_arg(args, 0), &language, |snapshot, index, resolved| {
            let mut rows = Vec::new();
            for source in StringSource::ALL {
                if let Some(text) = snapshot.lookup(index, source, id).map_err(|e| radicle_err("StringLookupFailed", e))? {
                    rows.push(json!({"kind": source.kind(), "id": id, "text": text, "pending": resolved.pending}));
                }
            }
            Ok(Value::Array(rows))
        })
    }
}

impl RpcTarget for StringsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        self.drop_discarded_stages();
        match method {
            "SetLocalizedFlag" => self.set_localized_flag(args),
            "LocalizePlugin" => self.localize(args),
            "DelocalizePlugin" => self.delocalize(args),
            "SaveStringTables" => self.save_tables(args),
            "ApplyStringEdits" => self.apply_edits(args),
            "DiscardStringEdits" => self.discard(args),
            "SetString" => self.set_string(args),
            "AddString" => self.add_string(args),
            "RemoveString" => self.remove_string(args),
            "ImportStrings" => self.import_strings(args),
            "ListStringTables" => self.list_tables(args),
            "LookupString" => self.lookup(args),
            "GetStrings" => self.get_strings(args),
            "ExportStrings" => self.export_strings(args),
            "TranslationCollect" => self.translation_collect(args),
            "TranslationApply" => self.translation_apply(args),
            "TranslationDictionaryBuild" => self.dictionary_build(args),
            _ => Err(RpcError::unknown_method("strings", method)),
        }
    }
}

#[cfg(test)]
mod fallback_tests;
