use std::collections::hash_map::RandomState;
use std::collections::{HashMap, HashSet};
use std::fs::OpenOptions;
use std::hash::{BuildHasher, Hasher};
use std::io::Write;
use std::ops::Deref;
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{LazyLock, Mutex};

use radicle_ffi::workspace::EditHistoryHandle;
use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::{json, Value};

use crate::plugin_save_guard::{changed_on_disk, content_hash, plugin_bytes_info};
use crate::rpc::RpcError;
use crate::workspace_tables::{
    apply_table_deltas_atomic, apply_table_file_state, read_optional_bytes, trim_table_history,
    verify_table_deltas_precondition, TableBytes, TableFileDelta, TableSnapshots, TableWrites,
};
use crate::write_guard::strip_extended_path_prefix;

#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) struct DirtyTracker {
    current_state_id: u64,
    saved_state_id: u64,
    undo_ids: Vec<u64>,
    redo_ids: Vec<u64>,
    next_state_id: u64,
}

impl DirtyTracker {
    pub(crate) fn new() -> Self {
        Self {
            current_state_id: 0,
            saved_state_id: 0,
            undo_ids: Vec::new(),
            redo_ids: Vec::new(),
            next_state_id: 1,
        }
    }

    pub(crate) fn on_new_edit(&mut self) {
        self.undo_ids.push(self.current_state_id);
        self.redo_ids.clear();
        self.current_state_id = self.next_state_id;
        self.next_state_id += 1;
    }

    pub(crate) fn on_undo(&mut self) {
        if let Some(prev) = self.undo_ids.pop() {
            self.redo_ids.push(self.current_state_id);
            self.current_state_id = prev;
        }
    }

    pub(crate) fn on_redo(&mut self) {
        if let Some(next) = self.redo_ids.pop() {
            self.undo_ids.push(self.current_state_id);
            self.current_state_id = next;
        }
    }

    pub(crate) fn on_save(&mut self) {
        self.saved_state_id = self.current_state_id;
    }

    pub(crate) fn clear_history(&mut self) {
        self.undo_ids.clear();
        self.redo_ids.clear();
    }

    pub(crate) fn is_dirty(&self) -> bool {
        self.current_state_id != self.saved_state_id
    }
}

// Constraint: random per process and below 2^53, so a sessionId held across a restart misses and JSON keeps it exact.
static SESSION_INSTANCES: LazyLock<AtomicU64> = LazyLock::new(|| {
    let salt = RandomState::new().build_hasher().finish();
    AtomicU64::new(((salt & 0xFFFF_FFFF) << 20) + 1)
});

pub(crate) fn next_session_instance() -> u64 {
    SESSION_INSTANCES.fetch_add(1, Ordering::Relaxed)
}

#[derive(Default)]
pub(crate) struct SessionStore(Mutex<HashMap<String, WorkspaceSession>>, Mutex<HashSet<u64>>);

impl SessionStore {
    /// Closes a session without saving; `sessions` is this store's locked map.
    pub(crate) fn discard(
        &self,
        sessions: &mut HashMap<String, WorkspaceSession>,
        key: &str,
    ) -> Result<bool, RpcError> {
        if let Some(session) = sessions.get(key) {
            session.restore_saved_tables_on_discard()?;
            self.1.lock().expect("discarded sessions lock poisoned").insert(session.instance);
        }
        Ok(sessions.remove(key).is_some())
    }

    /// Session instances discarded since the last call; their staged string tables go with them.
    pub(crate) fn take_discarded(&self) -> HashSet<u64> {
        std::mem::take(&mut *self.1.lock().expect("discarded sessions lock poisoned"))
    }
}

impl Deref for SessionStore {
    type Target = Mutex<HashMap<String, WorkspaceSession>>;

    fn deref(&self) -> &Self::Target {
        &self.0
    }
}

fn is_string_table(path: &Path) -> bool {
    path.extension().and_then(|e| e.to_str()).is_some_and(|e| e.to_ascii_lowercase().ends_with("strings"))
}

// table_revision invalidates staged string tables, so fragment script deltas must not move it.
fn touches_string_tables(deltas: &[TableFileDelta]) -> bool {
    deltas.iter().any(|d| is_string_table(&d.path))
}

pub(crate) struct WorkspaceSession {
    pub(crate) instance: u64,
    // Order of the last LAND write or refusal through this session; 0 before the first.
    pub(crate) land_edited: u64,
    pub(crate) canonical_path: PathBuf,
    pub(crate) display_path: String,
    pub(crate) plugin: PluginHandle,
    pub(crate) history: EditHistoryHandle,
    pub(crate) dirty_tracker: DirtyTracker,
    pub(crate) unsaved_string_languages: HashSet<String>,
    pub(crate) table_undo: Vec<Option<Vec<TableFileDelta>>>,
    pub(crate) table_redo: Vec<Option<Vec<TableFileDelta>>>,
    pub(crate) table_revision: u64,
    pub(crate) saved_table_snapshots: TableSnapshots,
    pub(crate) written_tables: TableWrites,
    pub(crate) disk_hash: Option<u64>,
    // Set by cell writes; saving such a session adds it to the loaded environment.
    pub(crate) cell_patch: bool,
}

impl WorkspaceSession {
    // Constraint: a session with unsaved work is never stale; save refuses over the change instead.
    pub(crate) fn is_stale(&self) -> bool {
        !self.dirty_tracker.is_dirty()
            && self.unsaved_string_languages.is_empty()
            && changed_on_disk(&self.canonical_path, self.disk_hash)
    }

    // Constraint: LocalizePlugin assigns new string IDs, which no table on disk has until SaveStringTables.
    pub(crate) fn refuse_unsaved_localization(&self, lib: &RadicleLibrary) -> Result<(), RpcError> {
        if self.unsaved_string_languages.is_empty() {
            return Ok(());
        }
        let fail = |e: String| RpcError::new("SavePluginFailed", e);
        let bytes = self.plugin.write_bytes().map_err(|e| fail(e.to_string()))?;
        if !plugin_bytes_info(lib, self.plugin_filename(), &bytes).map_err(fail)?.localized {
            return Ok(());
        }
        Err(RpcError::new(
            "UnsavedStringTables",
            format!(
                "{} was localized and its string tables are not saved; save them with SaveStringTables first, or pass allowOverride",
                self.plugin_filename()
            ),
        ))
    }

    pub(crate) fn new(path: PathBuf, plugin: PluginHandle, history: EditHistoryHandle) -> Self {
        Self {
            instance: next_session_instance(),
            display_path: path.to_string_lossy().into_owned(),
            canonical_path: path,
            plugin,
            history,
            land_edited: 0,
            dirty_tracker: DirtyTracker::new(),
            unsaved_string_languages: HashSet::new(),
            table_undo: Vec::new(),
            table_redo: Vec::new(),
            table_revision: 0,
            saved_table_snapshots: HashMap::new(),
            written_tables: TableWrites::default(),
            disk_hash: None,
            cell_patch: false,
        }
    }

    pub(crate) fn plugin_filename(&self) -> &str {
        self.canonical_path
            .file_name()
            .and_then(|n| n.to_str())
            .filter(|n| !n.is_empty())
            .unwrap_or("workspace.esp")
    }

    pub(crate) fn status_json(&self) -> Result<Value, RpcError> {
        let undo_count = self
            .history
            .undo_count()
            .map_err(|e| RpcError::new("HistoryError", e.to_string()))?;
        let redo_count = self
            .history
            .redo_count()
            .map_err(|e| RpcError::new("HistoryError", e.to_string()))?;
        let revision = self
            .history
            .revision()
            .map_err(|e| RpcError::new("HistoryError", e.to_string()))?;
        let dirty = self.dirty_tracker.is_dirty();
        let name = self
            .canonical_path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or("")
            .to_string();
        Ok(json!({
            "open": true,
            "sessionId": self.instance,
            "path": self.display_path,
            "name": name,
            "dirty": dirty,
            "undoCount": undo_count,
            "redoCount": redo_count,
            "revision": revision,
        }))
    }

    /// Changes with every edit, undo and redo of this session.
    pub(crate) fn edit_stamp(&self) -> String {
        format!("{}:{}", self.instance, self.dirty_tracker.current_state_id)
    }

    pub(crate) fn snapshot_plugin(&self, lib: &RadicleLibrary) -> Result<PluginHandle, RpcError> {
        let fail = |e: radicle_ffi::RadicleError| RpcError::new("SourcePluginUnreadable", e.to_string());
        let mut scratch = lib.create_edit_history().map_err(fail)?;
        scratch.record(&self.plugin).map_err(fail)?;
        let mut snapshot = lib.make_empty_plugin(self.plugin_filename()).map_err(fail)?;
        scratch.undo(&mut snapshot).map_err(fail)?;
        Ok(snapshot)
    }

    fn rollback_from_scratch(
        &mut self,
        scratch: &mut EditHistoryHandle,
        error_kind: &str,
        cause: impl std::fmt::Display,
    ) -> RpcError {
        if let Err(restore_err) = scratch.undo(&mut self.plugin) {
            return RpcError::new(
                error_kind,
                format!("{cause} (rollback also failed: {restore_err})"),
            );
        }
        RpcError::new(error_kind, cause.to_string())
    }

    pub(crate) fn run_transactional<T, F>(
        &mut self,
        lib: &RadicleLibrary,
        error_kind: &str,
        mutate: F,
    ) -> Result<T, RpcError>
    where
        F: FnOnce(&mut PluginHandle) -> Result<(T, bool), String>,
    {
        self.run_transactional_rpc(lib, |plugin| {
            mutate(plugin).map_err(|err| RpcError::new(error_kind, err))
        })
    }

    pub(crate) fn run_transactional_rpc<T, F>(
        &mut self,
        lib: &RadicleLibrary,
        mutate: F,
    ) -> Result<T, RpcError>
    where
        F: FnOnce(&mut PluginHandle) -> Result<(T, bool), RpcError>,
    {
        self.run_transactional_rpc_with_rollback(lib, mutate, |_| Ok(()))
    }

    pub(crate) fn run_transactional_rpc_with_rollback<T, F, R>(
        &mut self,
        lib: &RadicleLibrary,
        mutate: F,
        on_rollback: R,
    ) -> Result<T, RpcError>
    where
        F: FnOnce(&mut PluginHandle) -> Result<(T, bool), RpcError>,
        R: FnOnce(&T) -> Result<(), String>,
    {
        let mut scratch = lib
            .create_edit_history()
            .map_err(|e| RpcError::new("HistorySnapshotFailed", e.to_string()))?;
        scratch
            .record(&self.plugin)
            .map_err(|e| RpcError::new("HistorySnapshotFailed", e.to_string()))?;

        match mutate(&mut self.plugin) {
            Ok((value, false)) => {
                if let Err(err) = scratch.undo(&mut self.plugin) {
                    let rb = on_rollback(&value).err();
                    return Err(Self::with_rollback_err(
                        RpcError::new("HistoryRecordFailed", err.to_string()),
                        rb,
                    ));
                }
                Ok(value)
            }
            Ok((value, true)) => {
                let mut before_clone = match lib.make_empty_plugin(self.plugin_filename()) {
                    Ok(p) => p,
                    Err(err) => {
                        let rb = on_rollback(&value).err();
                        return Err(Self::with_rollback_err(
                            self.rollback_from_scratch(&mut scratch, "HistoryRecordFailed", err),
                            rb,
                        ));
                    }
                };
                if let Err(err) = scratch.undo(&mut before_clone) {
                    let rb = on_rollback(&value).err();
                    return Err(Self::with_rollback_err(
                        self.rollback_from_scratch(&mut scratch, "HistoryRecordFailed", err),
                        rb,
                    ));
                }
                if let Err(err) = self.history.record(&before_clone) {
                    let rb = on_rollback(&value).err();
                    // before_clone holds the exact pre-mutation snapshot; restore it directly.
                    self.plugin = before_clone;
                    return Err(Self::with_rollback_err(
                        RpcError::new("HistoryRecordFailed", err.to_string()),
                        rb,
                    ));
                }
                self.dirty_tracker.on_new_edit();
                self.table_undo.push(None);
                let native_undo = self.history.undo_count().ok().map(|n| n as usize);
                trim_table_history(&mut self.table_undo, native_undo);
                self.table_redo.clear();
                Ok(value)
            }
            Err(err) => Err(self.rollback_from_scratch(&mut scratch, &err.kind, err.message)),
        }
    }

    pub(crate) fn attach_last_table_deltas(&mut self, deltas: Vec<TableFileDelta>) {
        if deltas.is_empty() {
            return;
        }
        for d in &deltas {
            self.saved_table_snapshots
                .entry(d.path.clone())
                .or_insert_with(|| (d.before.clone(), d.permissions.clone()));
            self.written_tables
                .record(&self.saved_table_snapshots, &d.path, d.before.as_deref(), d.after.clone());
        }
        if let Some(slot) = self.table_undo.last_mut() {
            *slot = Some(deltas);
        }
        let native_undo = self.history.undo_count().ok().map(|n| n as usize);
        trim_table_history(&mut self.table_undo, native_undo);
    }

    pub(crate) fn tracked_table_bytes(&self) -> TableBytes {
        self.saved_table_snapshots
            .keys()
            .filter_map(|path| Some((path.clone(), read_optional_bytes(path).ok()?)))
            .collect()
    }

    pub(crate) fn record_table_writes(&mut self, before: TableBytes) {
        self.written_tables.record_changed(&self.saved_table_snapshots, before);
    }

    // Constraint: call after a table write that records no Undo copy, or older entries refuse the new bytes.
    pub(crate) fn forget_table_paths(&mut self, paths: &[PathBuf]) {
        let listed = |path: &Path| paths.iter().any(|p| path.as_os_str().eq_ignore_ascii_case(p.as_os_str()));
        // Constraint: redo entries keep their copies, so Redo refuses tables written since its Undo.
        for d in self.table_undo.iter_mut().flatten().flatten().filter(|d| listed(&d.path)) {
            (d.before, d.after, d.unrecorded) = (None, None, true);
        }
        self.saved_table_snapshots.retain(|path, _| !listed(path));
        self.written_tables.forget(listed);
    }

    // Constraint: call after SaveStringTables with the bytes it replaced; a file it left alone keeps its Undo copies.
    pub(crate) fn on_tables_saved(&mut self, replaced: impl Iterator<Item = (PathBuf, Option<Vec<u8>>)>) {
        for (path, old) in replaced {
            if !matches!(read_optional_bytes(&path), Ok(new) if new == old) {
                self.forget_table_paths(&[path]);
                continue;
            }
            let listed = |other: &Path| other.as_os_str().eq_ignore_ascii_case(path.as_os_str());
            // Constraint: Discard returns to the tables as saved now, even after an Undo.
            for (_, saved) in self.saved_table_snapshots.iter_mut().filter(|(p, _)| listed(p)) {
                saved.0 = old.clone();
            }
            self.written_tables.forget(listed);
        }
    }

    // Constraint: for a save that removed string IDs, which records in the history may still use.
    pub(crate) fn reset_history(&mut self, fresh: EditHistoryHandle) {
        self.history = fresh;
        self.table_undo.clear();
        self.table_redo.clear();
        self.dirty_tracker.clear_history();
    }

    pub(crate) fn on_plugin_saved(&mut self) {
        self.dirty_tracker.on_save();
        self.written_tables.forget_foreign();
        self.disk_hash = content_hash(&self.canonical_path);
        // Constraint: the saved plugin may use any ID now on disk, so Undo leaves those tables alone.
        for d in self.table_undo.iter_mut().flatten().flatten().filter(|d| is_string_table(&d.path)) {
            (d.before, d.after, d.unrecorded) = (None, None, true);
        }
        let mut tracked: Vec<(PathBuf, Option<std::fs::Permissions>)> = self
            .saved_table_snapshots
            .iter()
            .map(|(p, (_, perms))| (p.clone(), perms.clone()))
            .collect();
        let mut seen: HashSet<PathBuf> = tracked.iter().map(|(p, _)| p.clone()).collect();
        for slot in self.table_undo.iter().chain(self.table_redo.iter()).flatten() {
            for d in slot {
                if seen.insert(d.path.clone()) {
                    tracked.push((d.path.clone(), d.permissions.clone()));
                }
            }
        }
        self.saved_table_snapshots.clear();
        for (path, perms) in tracked {
            if let Ok(bytes) = read_optional_bytes(&path) {
                self.saved_table_snapshots.insert(path, (bytes, perms));
            }
        }
    }

    pub(crate) fn restore_saved_tables_on_discard(&self) -> Result<(), RpcError> {
        if !self.dirty_tracker.is_dirty() || self.saved_table_snapshots.is_empty() {
            return Ok(());
        }
        self.written_tables.verify_discard(&self.saved_table_snapshots)?;
        let tracked = self.tracked_table_bytes();
        let mut errors = Vec::new();
        let changed = self.written_tables.changed_since_save(&self.saved_table_snapshots);
        for (idx, (path, (bytes, perms))) in changed.enumerate() {
            if let Err(e) = apply_table_file_state(path, bytes.as_deref(), perms.as_ref(), idx) {
                errors.push(e);
            }
        }
        self.written_tables.record_changed(&self.saved_table_snapshots, tracked);
        if !errors.is_empty() {
            return Err(RpcError::new(
                "DiscardPluginFailed",
                format!("Failed to restore saved files: {}", errors.join("; ")),
            ));
        }
        Ok(())
    }

    pub(crate) fn undo_edit(&mut self) -> Result<(), RpcError> {
        if let Some(Some(deltas)) = self.table_undo.last() {
            verify_table_deltas_precondition(deltas, true)?;
        }
        let tracked = self.tracked_table_bytes();
        self.history
            .undo(&mut self.plugin)
            .map_err(|e| RpcError::new("UndoFailed", e.to_string()))?;
        if let Some(Some(deltas)) = self.table_undo.last() {
            if let Err(err) = apply_table_deltas_atomic(deltas, true) {
                let comp = self.history.redo(&mut self.plugin).err();
                let suffix = comp.map_or_else(String::new, |c| format!(" (plugin redo also failed: {c})"));
                return Err(RpcError::new(
                    "UndoFailed",
                    format!("Failed to revert string tables: {err}{suffix}"),
                ));
            }
            let strings_changed = touches_string_tables(deltas);
            self.record_table_writes(tracked);
            if strings_changed {
                self.table_revision = self.table_revision.wrapping_add(1);
            }
        }
        if let Some(mut entry) = self.table_undo.pop() {
            for d in entry.iter_mut().flatten().filter(|d| d.unrecorded) {
                if let Ok(bytes) = read_optional_bytes(&d.path) {
                    // Constraint: Redo expects the tables as this Undo leaves them.
                    (d.before, d.after, d.unrecorded) = (bytes.clone(), bytes, false);
                }
            }
            self.table_redo.push(entry);
        }
        self.dirty_tracker.on_undo();
        Ok(())
    }

    pub(crate) fn redo_edit(&mut self) -> Result<(), RpcError> {
        if let Some(Some(deltas)) = self.table_redo.last() {
            verify_table_deltas_precondition(deltas, false)?;
        }
        let tracked = self.tracked_table_bytes();
        self.history
            .redo(&mut self.plugin)
            .map_err(|e| RpcError::new("RedoFailed", e.to_string()))?;
        if let Some(Some(deltas)) = self.table_redo.last() {
            if let Err(err) = apply_table_deltas_atomic(deltas, false) {
                let comp = self.history.undo(&mut self.plugin).err();
                let suffix = comp.map_or_else(String::new, |c| format!(" (plugin undo also failed: {c})"));
                return Err(RpcError::new(
                    "RedoFailed",
                    format!("Failed to reapply string tables: {err}{suffix}"),
                ));
            }
            let strings_changed = touches_string_tables(deltas);
            self.record_table_writes(tracked);
            if strings_changed {
                self.table_revision = self.table_revision.wrapping_add(1);
            }
        }
        if let Some(entry) = self.table_redo.pop() {
            self.table_undo.push(entry);
        }
        self.dirty_tracker.on_redo();
        Ok(())
    }

    fn with_rollback_err(mut err: RpcError, rollback_err: Option<String>) -> RpcError {
        if let Some(rb) = rollback_err {
            err.message = format!("{} (table rollback also failed: {rb})", err.message);
        }
        err
    }
}

fn lexically_normalize(path: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                if !out.pop() {
                    out.push(comp.as_os_str());
                }
            }
            other => out.push(other.as_os_str()),
        }
    }
    out
}

pub(crate) fn canonicalize_workspace_path(path: &Path) -> PathBuf {
    let resolved = if let Ok(canon) = std::fs::canonicalize(path) {
        canon
    } else if let (Some(parent), Some(name)) = (path.parent(), path.file_name()) {
        if let Ok(canon_parent) = std::fs::canonicalize(parent) {
            canon_parent.join(name)
        } else {
            let abs = if path.is_absolute() {
                path.to_path_buf()
            } else if let Ok(cwd) = std::env::current_dir() {
                cwd.join(path)
            } else {
                path.to_path_buf()
            };
            lexically_normalize(&abs)
        }
    } else {
        lexically_normalize(path)
    };
    PathBuf::from(strip_extended_path_prefix(&resolved.to_string_lossy()))
}

pub(crate) fn normalize_session_key(path: &Path) -> String {
    let canon = canonicalize_workspace_path(path);
    let slash_norm = canon.to_string_lossy().replace('\\', "/");
    #[cfg(windows)]
    {
        slash_norm.to_ascii_lowercase()
    }
    #[cfg(not(windows))]
    {
        slash_norm
    }
}

pub(crate) fn write_plugin_checked(
    plugin: &PluginHandle,
    target: &Path,
    overwrite: bool,
    err_kind: &str,
) -> Result<(), RpcError> {
    if overwrite {
        return plugin
            .write_file(target)
            .map_err(|e| RpcError::new(err_kind, e.to_string()));
    }
    let bytes = plugin
        .write_bytes()
        .map_err(|e| RpcError::new(err_kind, e.to_string()))?;
    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(target)
        .map_err(|e| {
            if e.kind() == std::io::ErrorKind::AlreadyExists {
                RpcError::new(
                    "FileExists",
                    format!(
                        "Refusing to overwrite existing plugin without overwrite=true: {}",
                        target.display()
                    ),
                )
            } else {
                RpcError::new(err_kind, e.to_string())
            }
        })?;
    if let Err(err) = file.write_all(&bytes).and_then(|()| file.sync_all()) {
        drop(file);
        let _ = std::fs::remove_file(target);
        return Err(RpcError::new(err_kind, err.to_string()));
    }
    Ok(())
}

pub(crate) fn resolve_form_key_from_args(
    explicit: &str,
    record_json: &str,
) -> Result<String, RpcError> {
    if !explicit.is_empty() {
        return Ok(explicit.to_string());
    }
    let parsed: Value = serde_json::from_str(record_json)
        .map_err(|e| RpcError::new("InvalidJson", format!("Invalid recordJson payload: {e}")))?;
    let from_json = parsed
        .get("formKey")
        .or_else(|| parsed.get("form_key"))
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|s| !s.is_empty());
    from_json.map(ToString::to_string).ok_or_else(|| {
        RpcError::new(
            "InvalidArgument",
            "Provide formKey argument or include formKey/form_key inside recordJson",
        )
    })
}

pub(crate) fn parse_form_key(raw: &str) -> Result<(u32, String), RpcError> {
    let trimmed = raw.trim();
    let Some((id_part, plugin_part)) = trimmed.split_once(':') else {
        return Err(RpcError::new(
            "InvalidFormKey",
            format!("Expected FormKey in '<HEX>:<Plugin>' format, got '{trimmed}'"),
        ));
    };
    let plugin = plugin_part.trim();
    if plugin.is_empty() {
        return Err(RpcError::new(
            "InvalidFormKey",
            format!("FormKey is missing plugin filename: '{trimmed}'"),
        ));
    }
    let hex_str = id_part
        .trim()
        .strip_prefix("0x")
        .or_else(|| id_part.trim().strip_prefix("0X"))
        .unwrap_or_else(|| id_part.trim());
    let local_id = u32::from_str_radix(hex_str, 16).map_err(|_| {
        RpcError::new(
            "InvalidFormKey",
            format!("Invalid hexadecimal local FormID in '{trimmed}'"),
        )
    })?;
    Ok((local_id, plugin.to_string()))
}
