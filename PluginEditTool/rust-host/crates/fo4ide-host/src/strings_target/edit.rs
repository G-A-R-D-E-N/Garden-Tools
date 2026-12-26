use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use radicle_ffi::localization::{LocalizationTables, StringSource};
use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::{json, Value};

use super::browse::parse_source_arg;
use super::io::{capture_file_backups, clone_localization_tables};
use super::resolve::{
    archived_languages, refuse_unreadable_archives, resolve_strings_dir_with_ba2, GameArchives, SnapshotPaths,
};
use super::sibling::{discover_sibling_languages, find_existing_table_path, plugin_stem, string_table_filename};
use super::types::{SkippedArchive, StagedEntry, StagedKey, TableSnapshot, TempStageDir};
use super::{data_dir, plugin_file_name, revalidate_stage, Request, StringsTarget};
use crate::rpc::{string_arg, RpcError};
use crate::tool_util::radicle_err;
use crate::workspace_hook::plugin_key;
use crate::workspace_session::{canonicalize_workspace_path, WorkspaceSession};
use crate::workspace_tables::TableWrites;

type Staged = HashMap<StagedKey, StagedEntry<LocalizationTables>>;

/// What a staged table edit can read while the edited stage is taken out of the map.
pub(super) struct EditScope<'a> {
    lib: &'a RadicleLibrary,
    data_dir: PathBuf,
    plugin_name: String,
    archives: GameArchives,
    session_instance: u64,
    env_generation: u64,
    req: &'a Request,
    staged: &'a Staged,
    // The open plugin and its saved file, so an ID either of them uses is never reused or removed.
    pub(super) plugins: Vec<&'a PluginHandle>,
}

impl EditScope<'_> {
    /// Another language of this plugin as the user currently sees it.
    pub(super) fn current(&self, language: &str) -> Result<LocalizationTables, RpcError> {
        let key = (self.req.key.clone(), language.to_string());
        match unsaved_stage(self.staged, &key, self.env_generation, Some(self.session_instance)) {
            Some(entry) => clone_localization_tables(self.lib, &entry.tables, &self.plugin_name, language),
            None => self.load(language),
        }
    }

    fn load(&self, language: &str) -> Result<LocalizationTables, RpcError> {
        load_effective(self.lib, &self.data_dir, &self.plugin_name, language, &self.archives)
    }

    fn sibling_tables(&self) -> Result<Vec<LocalizationTables>, RpcError> {
        let languages =
            other_languages(self.lib, &self.data_dir, &self.plugin_name, self.req, self.staged, &self.archives)?;
        languages.iter().map(|language| self.load(language)).collect()
    }

    fn staged_siblings(&self) -> Vec<&LocalizationTables> {
        self.staged.iter().filter(|((key, _), _)| *key == self.req.key).map(|(_, entry)| &entry.tables).collect()
    }
}

pub(super) fn unsaved_stage<'a, T>(
    staged: &'a HashMap<StagedKey, StagedEntry<T>>,
    key: &StagedKey,
    env_generation: u64,
    session_instance: Option<u64>,
) -> Option<&'a StagedEntry<T>> {
    staged.get(key).filter(|entry| {
        !entry.saved && entry.env_generation == env_generation && Some(entry.session_instance) == session_instance
    })
}

/// Table-only edits of a plugin that SaveStringTables has not written yet.
pub(super) fn has_table_edits<T>(staged: &HashMap<StagedKey, StagedEntry<T>>, plugin: &str) -> bool {
    staged.iter().any(|((key, _), entry)| key == plugin && !entry.saved && !entry.localize)
}

pub(super) fn table_files(strings_dir: &Path, plugin_name: &str, language: &str) -> Result<TableSnapshot, RpcError> {
    let paths = table_file_paths(strings_dir, plugin_name, language);
    Ok(capture_file_backups(&paths)?.into_iter().map(|backup| backup.previous).collect())
}

fn table_file_paths(strings_dir: &Path, plugin_name: &str, language: &str) -> Vec<PathBuf> {
    StringSource::ALL
        .iter()
        .map(|&kind| {
            find_existing_table_path(strings_dir, plugin_name, language, kind)
                .unwrap_or_else(|| strings_dir.join(string_table_filename(plugin_name, language, kind)))
        })
        .collect()
}

// Constraint: an unsaved stage is never written over tables that changed on disk outside these sessions.
pub(super) fn refuse_changed_tables<T>(
    entry: &StagedEntry<T>,
    strings_dir: &Path,
    plugin_name: &str,
    language: &str,
    writes: &TableWrites,
) -> Result<(), RpcError> {
    let files = table_files(strings_dir, plugin_name, language)?;
    let paths = table_file_paths(strings_dir, plugin_name, language);
    let ours = |(index, (bytes, path)): (usize, (&Option<Vec<u8>>, &PathBuf))| {
        entry.baseline.get(index) == Some(bytes) || writes.wrote(path, bytes) || entry.writes.wrote(path, bytes)
    };
    if entry.matches(&files) || (!entry.overwrote_outside && files.iter().zip(&paths).enumerate().all(ours)) {
        return Ok(());
    }
    Err(RpcError::new(
        "StringTablesChangedOnDisk",
        "The string tables changed on disk after these edits were staged; discard the edits and redo them, or save with force to overwrite the changes",
    ))
}

// Constraint: call before a plugin change that any unsaved stage of this plugin may be saved against.
pub(super) fn refuse_stale_stages<T>(
    staged: &HashMap<StagedKey, StagedEntry<T>>,
    plugin: &str,
    strings_dir: &Path,
    plugin_name: &str,
    writes: &TableWrites,
) -> Result<(), RpcError> {
    for ((key, language), entry) in staged {
        if key == plugin && !entry.saved {
            refuse_changed_tables(entry, strings_dir, plugin_name, language, writes)?;
        }
    }
    Ok(())
}

// Constraint: call before a forced write, which may overwrite outside changes and keep them as an Undo copy.
pub(super) fn flag_outside_changes<T>(
    staged: &mut HashMap<StagedKey, StagedEntry<T>>,
    req: &Request,
    strings_dir: &Path,
    plugin_name: &str,
    writes: &TableWrites,
) {
    for ((key, language), entry) in staged {
        if *key != req.key || entry.saved {
            continue;
        }
        if *language != req.language {
            entry.overwrote_outside |= refuse_changed_tables(entry, strings_dir, plugin_name, language, writes).is_err();
        }
        let Ok(files) = table_files(strings_dir, plugin_name, language) else {
            continue;
        };
        let paths = table_file_paths(strings_dir, plugin_name, language);
        for (index, (bytes, path)) in files.into_iter().zip(paths).enumerate() {
            let ours = entry.has_read(index, &bytes) || writes.wrote(&path, &bytes) || entry.writes.wrote(&path, &bytes);
            if let (false, Some(bytes)) = (ours, bytes) {
                writes.mark_outside(path, bytes);
            }
        }
    }
}

/// Languages whose stage of this plugin still matches the files on disk.
pub(super) fn current_stages<T>(
    staged: &HashMap<StagedKey, StagedEntry<T>>,
    plugin: &str,
    strings_dir: &Path,
    plugin_name: &str,
) -> Result<Vec<String>, RpcError> {
    let mut current = Vec::new();
    for ((key, language), entry) in staged {
        if key == plugin && entry.matches(&table_files(strings_dir, plugin_name, language)?) {
            current.push(language.clone());
        }
    }
    Ok(current)
}

// Constraint: only for stages that matched before our own write; an unreadable file keeps the old, refusing baseline.
pub(super) fn rebaseline<T>(
    staged: &mut HashMap<StagedKey, StagedEntry<T>>,
    plugin: &str,
    languages: &[String],
    strings_dir: &Path,
    plugin_name: &str,
) {
    for language in languages {
        if let Some(entry) = staged.get_mut(&(plugin.to_string(), language.clone())) {
            if let Ok(files) = table_files(strings_dir, plugin_name, language) {
                entry.rebaseline(files);
            }
        }
    }
}

fn table_ids(lib: &RadicleLibrary, path: &Path, kind: StringSource) -> Option<HashSet<u32>> {
    let ids = lib.string_table_ids(&std::fs::read(path).ok()?, kind).ok()?;
    Some(ids.into_iter().collect())
}

fn snapshot_tables(tables: &LocalizationTables, plugin_name: &str, language: &str) -> Result<TempStageDir, RpcError> {
    let stage = TempStageDir::create()?;
    tables.write(&stage.0, plugin_name, language).map_err(|e| radicle_err("StringTablesSnapshotFailed", e))?;
    Ok(stage)
}

/// Whether an ID held in the Strings folder `from` is missing from `to`, where each table is read from
/// the first `to` folder that has it. Refused while one of `plugins` uses such an ID.
fn drops_ids(
    lib: &RadicleLibrary,
    from: &Path,
    to: &[&Path],
    plugin_name: &str,
    language: &str,
    plugins: &[&PluginHandle],
) -> Result<bool, RpcError> {
    let mut dropped = Vec::new();
    for kind in StringSource::ALL {
        let name = string_table_filename(plugin_name, language, kind);
        let held = table_ids(lib, &from.join(&name), kind).unwrap_or_default();
        let kept = to.iter().find_map(|dir| table_ids(lib, &dir.join(&name), kind)).unwrap_or_default();
        dropped.extend(held.difference(&kept).map(|&id| (kind, id)));
    }
    if dropped.is_empty() || plugins.is_empty() {
        return Ok(!dropped.is_empty());
    }
    // Tables Radicle cannot load hold no reference it could check.
    if let Ok(mut tables) = lib.localization_tables_load(from.parent().unwrap_or(from), plugin_name, language) {
        for (kind, id) in dropped {
            tables.remove_string(kind, id, plugins).map_err(|e| radicle_err("StringsStillReferenced", e))?;
        }
    }
    Ok(true)
}

/// Whether saving `tables` drops an ID the game reads now; refused while one of `plugins` uses it.
// Constraint: call before the write.
pub(super) fn save_removes_ids(
    lib: &RadicleLibrary,
    tables: &LocalizationTables,
    data_dir: &Path,
    plugin_name: &str,
    language: &str,
    archives: &GameArchives,
    plugins: &[&PluginHandle],
) -> Result<bool, RpcError> {
    let next = snapshot_tables(tables, plugin_name, language)?;
    let strings_dir = data_dir.join("Strings");
    let now = resolve_strings_dir_with_ba2(lib, data_dir, &strings_dir, plugin_name, language, archives)?;
    // A kind the write skips keeps its file.
    let after = next.0.join("Strings");
    drops_ids(lib, &now.effective_dir, &[&after, &now.effective_dir], plugin_name, language, plugins)
}

fn lost_rows(
    lib: &RadicleLibrary,
    before: &TempStageDir,
    tables: &LocalizationTables,
    plugin_name: &str,
    language: &str,
) -> Result<bool, RpcError> {
    let after = snapshot_tables(tables, plugin_name, language)?;
    drops_ids(lib, &before.0.join("Strings"), &[&after.0.join("Strings")], plugin_name, language, &[])
}

pub(super) fn plugin_on_disk(lib: &RadicleLibrary, path: &Path) -> Result<Option<PluginHandle>, RpcError> {
    path.is_file()
        .then(|| lib.read_plugin(path))
        .transpose()
        .map_err(|e| radicle_err("SourcePluginUnreadable", e))
}

// Constraint: a table not found may be in an archive we could not see, and saving would override it.
fn require_complete(
    found: usize,
    skipped_archives: &[SkippedArchive],
    archives: &GameArchives,
) -> Result<(), RpcError> {
    if found >= StringSource::ALL.len() {
        return Ok(());
    }
    archives.require_ini()?;
    if skipped_archives.is_empty() {
        return Ok(());
    }
    let skipped: Vec<String> = skipped_archives.iter().map(|a| format!("{}: {}", a.path, a.reason)).collect();
    Err(RpcError::new(
        "StringTablesLoadFailed",
        format!("Refusing to edit: a string table may be in an archive that failed to read: {}", skipped.join("; ")),
    ))
}

/// The tables of an apply, with new string IDs kept clear of every sibling language.
pub(super) fn reserve_sibling_ids<'a>(
    lib: &RadicleLibrary,
    tables: &mut LocalizationTables,
    data_dir: &Path,
    plugin_name: &str,
    languages: &[String],
    staged: impl Iterator<Item = &'a LocalizationTables>,
    archives: &GameArchives,
) -> Result<(), RpcError> {
    let loaded = languages
        .iter()
        .map(|language| load_effective(lib, data_dir, plugin_name, language, archives))
        .collect::<Result<Vec<_>, _>>()?;
    let mut others: Vec<&LocalizationTables> = staged.collect();
    others.extend(&loaded);
    tables.reserve_ids(&others).map_err(edit_error)
}

/// Every other language of the plugin, loose, staged or archived.
pub(super) fn other_languages<T>(
    lib: &RadicleLibrary,
    data_dir: &Path,
    plugin_name: &str,
    req: &Request,
    staged: &HashMap<StagedKey, StagedEntry<T>>,
    archives: &GameArchives,
) -> Result<Vec<String>, RpcError> {
    let staged_keys = staged.keys().map(|(key, language)| (key.as_str(), language.as_str()));
    let strings_dir = data_dir.join("Strings");
    let mut languages = discover_sibling_languages(&strings_dir, plugin_name, &req.language, staged_keys, &req.key)?;
    if let Some(dir) = archives.fallback.as_deref().filter(|dir| *dir != data_dir) {
        let none = std::iter::empty();
        let fallback_dir = dir.join("Strings");
        languages.extend(discover_sibling_languages(&fallback_dir, plugin_name, &req.language, none, &req.key)?);
    }
    languages.extend(archived_languages(lib, data_dir, plugin_stem(plugin_name), archives)?);
    languages.sort();
    languages.dedup();
    languages.retain(|language| *language != req.language);
    Ok(languages)
}

// Constraint: saving writes loose files over archive tables, so writes start from everything the game reads.
pub(super) fn resolve_complete(
    lib: &RadicleLibrary,
    data_dir: &Path,
    plugin_name: &str,
    language: &str,
    archives: &GameArchives,
) -> Result<SnapshotPaths, RpcError> {
    let strings_dir = data_dir.join("Strings");
    let resolved = resolve_strings_dir_with_ba2(lib, data_dir, &strings_dir, plugin_name, language, archives)?;
    let found = resolved.loose_sources.len() + resolved.ba2_sources.len();
    refuse_unreadable_archives(&resolved.skipped_archives, plugin_name, language)?;
    require_complete(found, &resolved.skipped_archives, archives)?;
    Ok(resolved)
}

pub(super) fn load_effective(
    lib: &RadicleLibrary,
    data_dir: &Path,
    plugin_name: &str,
    language: &str,
    archives: &GameArchives,
) -> Result<LocalizationTables, RpcError> {
    let resolved = resolve_complete(lib, data_dir, plugin_name, language, archives)?;
    load_resolved(lib, &resolved, plugin_name, language)
}

// Constraint: only for callers that write no table, since one may be missing behind an unreadable archive.
pub(super) fn load_readable(
    lib: &RadicleLibrary,
    data_dir: &Path,
    plugin_name: &str,
    language: &str,
    archives: &GameArchives,
) -> Result<LocalizationTables, RpcError> {
    let strings_dir = data_dir.join("Strings");
    let resolved = resolve_strings_dir_with_ba2(lib, data_dir, &strings_dir, plugin_name, language, archives)?;
    refuse_unreadable_archives(&resolved.skipped_archives, plugin_name, language)?;
    load_resolved(lib, &resolved, plugin_name, language)
}

pub(super) fn load_resolved(
    lib: &RadicleLibrary,
    resolved: &SnapshotPaths,
    plugin_name: &str,
    language: &str,
) -> Result<LocalizationTables, RpcError> {
    let root = resolved.effective_dir.parent().map(Path::to_path_buf).unwrap_or_default();
    lib.localization_tables_load(&root, plugin_name, language)
        .map_err(|e| radicle_err("StringTablesLoadFailed", e))
}

fn fresh_stage(
    lib: &RadicleLibrary,
    session: &WorkspaceSession,
    language: &str,
    env_generation: u64,
    archives: &GameArchives,
) -> Result<StagedEntry<LocalizationTables>, RpcError> {
    let (dir, plugin_name) = (data_dir(session), plugin_file_name(session));
    let baseline = table_files(&dir.join("Strings"), &plugin_name, language)?;
    Ok(StagedEntry {
        session_instance: session.instance,
        env_generation,
        table_revision: session.table_revision,
        saved: true,
        tables: load_effective(lib, &dir, &plugin_name, language, archives)?,
        baseline,
        earlier: Vec::new(),
        writes: session.written_tables.clone(),
        localize: false,
        overwrote_outside: false,
    })
}

fn id_arg(args: &[Value], index: usize) -> Result<u32, RpcError> {
    args.get(index)
        .and_then(Value::as_u64)
        .and_then(|v| u32::try_from(v).ok())
        .ok_or_else(|| RpcError::new("InvalidStringId", "String ID must be a 32-bit integer"))
}

fn text_arg(args: &[Value], index: usize) -> Result<&str, RpcError> {
    args.get(index)
        .and_then(Value::as_str)
        .ok_or_else(|| RpcError::new("InvalidArguments", "A text argument is required"))
}

fn edit_error(e: radicle_ffi::RadicleError) -> RpcError {
    radicle_err("StringEditFailed", e)
}

impl StringsTarget {
    // Constraint: locks env_state, so call it before locking sessions.
    pub(super) fn environment(&self, lib: &RadicleLibrary) -> (u64, GameArchives) {
        let fallback = self.policy.active_game_data_dir();
        let env = self.runtime.env_state.read().expect("env_state lock poisoned");
        (env.generation, GameArchives { fallback, ..GameArchives::of(lib, &env) })
    }

    // Constraint: locks env_state, so call it before locking sessions.
    pub(super) fn archives(&self) -> GameArchives {
        self.runtime.library.as_ref().map(|lib| self.environment(lib).1).unwrap_or_default()
    }

    /// Refused when the plugin file on disk, or `open`, uses an ID that only this Localize stage holds.
    pub(super) fn refuse_losing_stage(
        &self,
        key: &StagedKey,
        entry: &StagedEntry<LocalizationTables>,
        archives: &GameArchives,
        open: Option<&PluginHandle>,
    ) -> Result<(), RpcError> {
        if entry.saved || !entry.localize {
            return Ok(());
        }
        let lib = self.policy.require_radicle()?;
        let path = canonicalize_workspace_path(Path::new(&key.0));
        let on_disk = plugin_on_disk(lib, &path)?;
        let plugins: Vec<&PluginHandle> = on_disk.iter().chain(open).collect();
        if plugins.is_empty() {
            return Ok(());
        }
        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let data_dir = path.parent().map(Path::to_path_buf).unwrap_or_default();
        let held = snapshot_tables(&entry.tables, &name, &key.1)?;
        let strings_dir = data_dir.join("Strings");
        let now = resolve_strings_dir_with_ba2(lib, &data_dir, &strings_dir, &name, &key.1, archives)?;
        drops_ids(lib, &held.0.join("Strings"), &[&now.effective_dir], &name, &key.1, &plugins).map(drop)
    }

    // Constraint: lock order is sessions then staged; nothing reaches disk before SaveStringTables.
    pub(super) fn edit_stage<T>(
        &self,
        req: &Request,
        edit: impl FnOnce(&mut LocalizationTables, &EditScope<'_>) -> Result<(T, bool), RpcError>,
    ) -> Result<T, RpcError> {
        let lib = self.policy.require_radicle()?;
        self.ensure_open(req)?;
        let (env_generation, archives) = self.environment(lib);
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = Self::open_session(&mut sessions, req)?;
        let staged_key = (req.key.clone(), req.language.clone());
        let mut staged = self.staged.lock().expect("staged string tables lock poisoned");
        let instance = session.instance;
        revalidate_stage(&mut staged, &staged_key, instance, env_generation, false)?;
        let on_disk = plugin_on_disk(lib, &session.canonical_path)?;
        let history = lib.create_edit_history().map_err(|e| radicle_err("HistoryInitFailed", e))?;
        let name = plugin_file_name(session);
        let (mut entry, existed) = match staged.remove(&staged_key) {
            Some(entry) => (entry, true),
            None => (fresh_stage(lib, session, &req.language, env_generation, &archives)?, false),
        };
        let before = snapshot_tables(&entry.tables, &name, &req.language);
        let outcome = {
            let scope = EditScope {
                lib,
                data_dir: data_dir(session),
                plugin_name: plugin_file_name(session),
                archives,
                session_instance: instance,
                env_generation,
                req,
                staged: &staged,
                plugins: std::iter::once(&session.plugin).chain(on_disk.as_ref()).collect(),
            };
            edit(&mut entry.tables, &scope)
        };
        let changed = matches!(outcome, Ok((_, true)));
        if changed {
            entry.saved = false;
        }
        let removed = before.and_then(|before| lost_rows(lib, &before, &entry.tables, &name, &req.language));
        if existed || changed {
            staged.insert(staged_key, entry);
        }
        drop(staged);
        if changed {
            session.unsaved_string_languages.insert(req.language.clone());
            // Constraint: Undo or Redo could bring back a record that uses a removed ID.
            if !matches!(removed, Ok(false)) {
                session.reset_history(history);
            }
        }
        outcome.map(|(value, _)| value)
    }

    pub(super) fn set_string(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let source = parse_source_arg(args, 2)?;
        let (id, text) = (id_arg(args, 3)?, text_arg(args, 4)?);
        self.edit_stage(&req, |tables, _| {
            tables.set_string(source, id, &req.language, text).map_err(edit_error)?;
            Ok((json!({"id": id, "pending": true}), true))
        })
    }

    pub(super) fn add_string(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let source = parse_source_arg(args, 2)?;
        let text = text_arg(args, 3)?;
        if text.is_empty() {
            return Err(RpcError::new("StringTextEmpty", "Enter the text of the new string"));
        }
        self.edit_stage(&req, |tables, scope| {
            let siblings = scope.sibling_tables()?;
            let others: Vec<&LocalizationTables> = siblings.iter().chain(scope.staged_siblings()).collect();
            let id = tables
                .add_string(source, &req.language, text, &scope.plugins, &others)
                .map_err(edit_error)?;
            Ok((json!({"id": id, "pending": true}), true))
        })
    }

    pub(super) fn remove_string(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let source = parse_source_arg(args, 2)?;
        let id = id_arg(args, 3)?;
        self.edit_stage(&req, |tables, scope| {
            tables.remove_string(source, id, &scope.plugins).map_err(edit_error)?;
            Ok((json!({"id": id, "pending": true}), true))
        })
    }

    pub(super) fn import_strings(&self, args: &[Value]) -> Result<Value, RpcError> {
        let req = self.writable_request(args, 1, "PluginReadOnly")?;
        let source = parse_source_arg(args, 2)?;
        let json_text = text_arg(args, 3)?;
        let mode = string_arg(args, 4).trim();
        let replace = match mode {
            "merge" => false,
            "replace" => true,
            _ => return Err(RpcError::new("ImportModeInvalid", "mode must be merge or replace")),
        };
        self.edit_stage(&req, |tables, scope| {
            let rows = tables
                .import_strings(source, &req.language, json_text, replace, &scope.plugins)
                .map_err(edit_error)?;
            Ok((json!({"rows": rows, "mode": mode, "pending": true}), true))
        })
    }

    // Constraint: locks env_state, sessions and staged in turn, so call it with none of them held.
    pub(super) fn stage_overlay(&self, path: &Path, language: &str) -> Result<Option<TempStageDir>, RpcError> {
        let plugin = plugin_key(&self.runtime, &self.sessions, &path.to_string_lossy())?;
        let key = (plugin, language.to_string());
        let env_generation = self.current_env_generation();
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let staged = self.staged.lock().expect("staged string tables lock poisoned");
        let instance = sessions.get(&key.0).map(|session| session.instance);
        let Some(entry) = unsaved_stage(&staged, &key, env_generation, instance) else {
            return Ok(None);
        };
        let stage = TempStageDir::create()?;
        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        entry
            .tables
            .write(&stage.0, &name, language)
            .map_err(|e| radicle_err("StringTablesSnapshotFailed", e))?;
        Ok(Some(stage))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::workspace_tables::TableSnapshots;

    fn entry(saved: bool, localize: bool) -> StagedEntry<()> {
        StagedEntry {
            session_instance: 1, env_generation: 2, table_revision: 0, saved, tables: (),
            baseline: Vec::new(), earlier: Vec::new(), localize, overwrote_outside: false,
            writes: Default::default(),
        }
    }

    #[test]
    fn only_a_live_unsaved_stage_overlays_reads() {
        let key = ("a.esp".to_string(), "fr".to_string());
        let mut staged = HashMap::from([(key.clone(), entry(false, false))]);
        assert!(unsaved_stage(&staged, &key, 2, Some(1)).is_some());
        assert!(unsaved_stage(&staged, &key, 3, Some(1)).is_none());
        assert!(unsaved_stage(&staged, &key, 2, Some(9)).is_none());
        assert!(unsaved_stage(&staged, &key, 2, None).is_none());
        staged.insert(key.clone(), entry(true, false));
        assert!(unsaved_stage(&staged, &key, 2, Some(1)).is_none());
    }

    #[test]
    fn only_unsaved_table_edits_block_record_edits() {
        let key = ("a.esp".to_string(), "en".to_string());
        let mut staged = HashMap::from([(key.clone(), entry(false, true))]);
        assert!(!has_table_edits(&staged, "a.esp"));
        staged.insert(key.clone(), entry(true, false));
        assert!(!has_table_edits(&staged, "a.esp"));
        staged.insert(key, entry(false, false));
        assert!(has_table_edits(&staged, "a.esp"));
        assert!(!has_table_edits(&staged, "b.esp"));
    }

    #[test]
    fn table_files_notices_a_table_that_changed_on_disk() {
        let dir = tempfile::tempdir().unwrap();
        let before = table_files(dir.path(), "A.esp", "en").unwrap();
        std::fs::write(dir.path().join("A_en.STRINGS"), b"new").unwrap();
        assert_ne!(table_files(dir.path(), "A.esp", "en").unwrap(), before);
    }

    #[test]
    fn only_a_stage_that_was_current_is_rebaselined() {
        let dir = tempfile::tempdir().unwrap();
        let key = ("a.esp".to_string(), "en".to_string());
        let mut stage = entry(false, true);
        stage.baseline = table_files(dir.path(), "A.esp", "en").unwrap();
        let mut staged = HashMap::from([(key.clone(), stage)]);
        refuse_changed_tables(&staged[&key], dir.path(), "A.esp", "en", &Default::default()).unwrap();
        let unchanged = current_stages(&staged, "a.esp", dir.path(), "A.esp").unwrap();
        assert_eq!(unchanged, ["en"]);

        std::fs::write(dir.path().join("A_en.STRINGS"), b"new").unwrap();
        let err = refuse_changed_tables(&staged[&key], dir.path(), "A.esp", "en", &Default::default()).unwrap_err();
        assert_eq!(err.kind, "StringTablesChangedOnDisk");
        assert!(current_stages(&staged, "a.esp", dir.path(), "A.esp").unwrap().is_empty());

        rebaseline(&mut staged, "a.esp", &unchanged, dir.path(), "A.esp");
        refuse_changed_tables(&staged[&key], dir.path(), "A.esp", "en", &Default::default()).unwrap();

        std::fs::remove_file(dir.path().join("A_en.STRINGS")).unwrap();
        refuse_changed_tables(&staged[&key], dir.path(), "A.esp", "en", &Default::default()).unwrap();
        std::fs::write(dir.path().join("A_en.STRINGS"), b"other").unwrap();
        assert!(refuse_changed_tables(&staged[&key], dir.path(), "A.esp", "en", &Default::default()).is_err());
    }

    #[test]
    fn a_stage_is_written_only_over_bytes_it_or_the_session_put_there() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("A_en.STRINGS");
        std::fs::write(&path, b"loaded").unwrap();
        let snapshots = TableSnapshots::from([(path.clone(), (Some(b"saved".to_vec()), None))]);
        let session = TableWrites::default();
        let mut stage = entry(false, true);
        stage.baseline = table_files(dir.path(), "A.esp", "en").unwrap();
        stage.writes = session.clone();
        let check = |writes: &TableWrites| refuse_changed_tables(&stage, dir.path(), "A.esp", "en", writes);
        let other = TableWrites::default();
        check(&session).unwrap();
        std::fs::write(&path, b"external").unwrap();
        assert_eq!(check(&session).unwrap_err().kind, "StringTablesChangedOnDisk");
        session.record(&snapshots, &path, Some(b"saved"), Some(b"ours".to_vec()));
        std::fs::write(&path, b"ours").unwrap();
        check(&session).unwrap();
        check(&other).unwrap();
        session.record(&snapshots, &path, Some(b"external"), Some(b"ours".to_vec()));
        assert!(check(&session).is_err());
        assert!(check(&other).is_err());
    }

    #[test]
    fn a_missing_table_is_not_edited_when_the_ini_archive_list_is_unreadable() {
        let game = GameArchives { ini_error: Some("locked".into()), ..Default::default() };
        require_complete(StringSource::ALL.len(), &[], &game).unwrap();
        require_complete(0, &[], &GameArchives::default()).unwrap();
        let err = require_complete(StringSource::ALL.len() - 1, &[], &game).unwrap_err();
        assert_eq!(err.kind, "StringTablesLoadFailed");
        assert!(err.message.ends_with("locked"), "{}", err.message);
    }

    #[test]
    fn edit_arguments_are_required() {
        assert_eq!(id_arg(&[json!(-1)], 0).unwrap_err().kind, "InvalidStringId");
        assert_eq!(id_arg(&[json!(7)], 0).unwrap(), 7);
        assert_eq!(text_arg(&[], 0).unwrap_err().kind, "InvalidArguments");
    }
}
