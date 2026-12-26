use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, MutexGuard};

use crate::rpc::RpcError;

const MAX_TABLE_UNDO_ENTRIES: usize = 50;
const MAX_TABLE_UNDO_BYTES: usize = 32 * 1024 * 1024;

pub(crate) type TableSnapshots = HashMap<PathBuf, (Option<Vec<u8>>, Option<std::fs::Permissions>)>;
pub(crate) type TableBytes = Vec<(PathBuf, Option<Vec<u8>>)>;

#[derive(Debug, Clone)]
pub(crate) struct TableFileDelta {
    pub(crate) path: PathBuf,
    pub(crate) before: Option<Vec<u8>>,
    pub(crate) after: Option<Vec<u8>>,
    pub(crate) permissions: Option<std::fs::Permissions>,
    // Constraint: set once a later write records no Undo copy; Undo then leaves the file alone.
    pub(crate) unrecorded: bool,
}

pub(crate) fn read_optional_bytes(path: &Path) -> Result<Option<Vec<u8>>, String> {
    match std::fs::read(path) {
        Ok(bytes) => Ok(Some(bytes)),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(e) => Err(format!("read {}: {e}", path.display())),
    }
}

/// What the session last wrote to each table, and which tables took in another tool's change.
// Constraint: clones share one ledger, so a stage still sees its session's writes after the session closes.
#[derive(Clone, Default)]
pub(crate) struct TableWrites(Arc<Mutex<Ledger>>);

#[derive(Default)]
struct Ledger {
    last: HashMap<PathBuf, Option<Vec<u8>>>,
    foreign: HashSet<PathBuf>,
    changed: HashSet<PathBuf>,
    outside: HashSet<(PathBuf, Vec<u8>)>,
}

impl TableWrites {
    fn ledger(&self) -> MutexGuard<'_, Ledger> {
        self.0.lock().expect("table write ledger lock poisoned")
    }

    pub(crate) fn wrote(&self, path: &Path, current: &Option<Vec<u8>>) -> bool {
        let ledger = self.ledger();
        let outside = ledger.outside.iter().any(|(marked, bytes)| marked == path && current.as_ref() == Some(bytes));
        !outside && !ledger.foreign.contains(path) && ledger.last.get(path) == Some(current)
    }

    // Constraint: bytes another tool wrote stay theirs after Undo puts them back, so `forget` keeps them.
    pub(crate) fn mark_outside(&self, path: PathBuf, bytes: Vec<u8>) {
        self.ledger().outside.insert((path, bytes));
    }

    // Constraint: `old` must be the bytes on disk just before the session's write.
    pub(crate) fn record(
        &self,
        snapshots: &TableSnapshots,
        path: &Path,
        old: Option<&[u8]>,
        new: Option<Vec<u8>>,
    ) {
        let saved_differs = snapshots.get(path).is_some_and(|(saved, _)| saved.as_deref() != old);
        let mut ledger = self.ledger();
        if saved_differs && ledger.last.get(path).map(Option::as_deref) != Some(old) {
            ledger.foreign.insert(path.to_path_buf());
        }
        if new.as_deref() != old {
            ledger.changed.insert(path.to_path_buf());
        }
        ledger.last.insert(path.to_path_buf(), new);
    }

    // A tracked table that changed across our own write now holds bytes this session wrote.
    pub(crate) fn record_changed(&self, snapshots: &TableSnapshots, before: TableBytes) {
        for (path, old) in before {
            if let Ok(current) = read_optional_bytes(&path) {
                if current != old {
                    self.record(snapshots, &path, old.as_deref(), current);
                }
            }
        }
    }

    // Call after a plugin save: the new snapshots already hold any outside change.
    pub(crate) fn forget_foreign(&self) {
        let mut ledger = self.ledger();
        ledger.foreign.clear();
        ledger.changed.clear();
    }

    // Call when the session stops tracking a table: it was saved, or written without an Undo copy.
    pub(crate) fn forget(&self, listed: impl Fn(&Path) -> bool) {
        let mut ledger = self.ledger();
        ledger.last.retain(|path, _| !listed(path));
        ledger.foreign.retain(|path| !listed(path));
        ledger.changed.retain(|path| !listed(path));
    }

    // Discard restores and checks only these: a file untouched since the save is not the session's to change.
    pub(crate) fn changed_since_save<'a>(
        &self,
        snapshots: &'a TableSnapshots,
    ) -> impl Iterator<Item = (&'a PathBuf, &'a (Option<Vec<u8>>, Option<std::fs::Permissions>))> {
        let changed = self.ledger().changed.clone();
        snapshots.iter().filter(move |(path, _)| changed.contains(*path))
    }

    pub(crate) fn verify_discard(&self, snapshots: &TableSnapshots) -> Result<(), RpcError> {
        for (path, (saved, _)) in self.changed_since_save(snapshots) {
            let current = read_optional_bytes(path)
                .map_err(|e| RpcError::new("StringTableModifiedExternally", e))?;
            let ledger = self.ledger();
            let ours = !ledger.foreign.contains(path) && ledger.last.get(path) == Some(&current);
            if current != *saved && !ours {
                return Err(RpcError::new(
                    "StringTableModifiedExternally",
                    format!(
                        "File {} changed on disk outside this session; refusing to discard over it",
                        path.display()
                    ),
                ));
            }
        }
        Ok(())
    }
}

pub(crate) fn verify_table_deltas_precondition(deltas: &[TableFileDelta], undo: bool) -> Result<(), RpcError> {
    for d in deltas.iter().filter(|d| !(undo && d.unrecorded)) {
        let expected_start = if undo { d.after.as_deref() } else { d.before.as_deref() };
        let target = if undo { d.before.as_deref() } else { d.after.as_deref() };
        let current = read_optional_bytes(&d.path)
            .map_err(|e| RpcError::new("StringTableModifiedExternally", e))?;
        if current.as_deref() != expected_start && current.as_deref() != target {
            return Err(RpcError::new(
                "StringTableModifiedExternally",
                format!(
                    "String table {} changed on disk since the edit was recorded; refusing to overwrite it",
                    d.path.display()
                ),
            ));
        }
    }
    Ok(())
}

pub(crate) fn apply_table_deltas_atomic(deltas: &[TableFileDelta], undo: bool) -> Result<(), String> {
    let mut applied: Vec<usize> = Vec::new();
    for (idx, d) in deltas.iter().enumerate() {
        if undo && d.unrecorded {
            continue;
        }
        let target = if undo { d.before.as_deref() } else { d.after.as_deref() };
        if let Err(err) = apply_table_file_state(&d.path, target, d.permissions.as_ref(), idx) {
            let mut rb_errors = Vec::new();
            for &prev_idx in applied.iter().rev() {
                let prev = &deltas[prev_idx];
                let orig = if undo { prev.after.as_deref() } else { prev.before.as_deref() };
                if let Err(rb) = apply_table_file_state(&prev.path, orig, prev.permissions.as_ref(), prev_idx) {
                    rb_errors.push(rb);
                }
            }
            if rb_errors.is_empty() {
                return Err(err);
            }
            return Err(format!("{err} (rollback also failed: {})", rb_errors.join("; ")));
        }
        applied.push(idx);
    }
    Ok(())
}

fn table_delta_bytes(entry: &Option<Vec<TableFileDelta>>) -> usize {
    entry.as_ref().map_or(0, |deltas| {
        deltas
            .iter()
            .map(|d| d.before.as_ref().map_or(0, Vec::len) + d.after.as_ref().map_or(0, Vec::len))
            .sum()
    })
}

pub(crate) fn trim_table_history(
    stack: &mut Vec<Option<Vec<TableFileDelta>>>,
    native_undo_count: Option<usize>,
) {
    // Drop oldest slots evicted by native EditHistory so table_undo stays aligned
    // with reachable undo entries and releases their snapshots immediately.
    let cap = native_undo_count
        .map_or(MAX_TABLE_UNDO_ENTRIES, |n| n.min(MAX_TABLE_UNDO_ENTRIES));
    if stack.len() > cap {
        let excess = stack.len() - cap;
        stack.drain(0..excess);
    }
    let mut total_bytes: usize = stack.iter().map(table_delta_bytes).sum();
    for slot in stack.iter_mut() {
        if total_bytes <= MAX_TABLE_UNDO_BYTES {
            break;
        }
        let b = table_delta_bytes(slot);
        if b > 0 {
            *slot = None;
            total_bytes = total_bytes.saturating_sub(b);
        }
    }
}

pub(crate) fn apply_table_file_state(
    path: &Path,
    target: Option<&[u8]>,
    permissions: Option<&std::fs::Permissions>,
    idx: usize,
) -> Result<(), String> {
    match target {
        Some(bytes) => {
            if std::fs::read(path).map(|cur| cur == bytes).unwrap_or(false) {
                return Ok(());
            }
            let parent = path.parent().unwrap_or_else(|| Path::new("."));
            if !parent.as_os_str().is_empty() {
                std::fs::create_dir_all(parent)
                    .map_err(|e| format!("create dir for {}: {e}", path.display()))?;
            }
            let name = path
                .file_name()
                .and_then(|n| n.to_str())
                .unwrap_or("table");
            let tmp = parent.join(format!(".{name}.history-{}-{idx}.tmp", std::process::id()));
            std::fs::write(&tmp, bytes)
                .map_err(|e| format!("write temp for {}: {e}", path.display()))?;
            if let Some(perms) = permissions {
                let _ = std::fs::set_permissions(&tmp, perms.clone());
            }
            if std::fs::rename(&tmp, path).is_ok() {
                return Ok(());
            }
            if let Ok(meta) = std::fs::metadata(path) {
                let mut writable = meta.permissions();
                if writable.readonly() {
                    writable.set_readonly(false);
                    let _ = std::fs::set_permissions(path, writable);
                }
            }
            let _ = std::fs::remove_file(path);
            if let Err(e) = std::fs::rename(&tmp, path) {
                let _ = std::fs::remove_file(&tmp);
                return Err(format!("restore {}: {e}", path.display()));
            }
            Ok(())
        }
        None => {
            if path.exists() {
                std::fs::remove_file(path)
                    .map_err(|e| format!("remove {}: {e}", path.display()))?;
            }
            Ok(())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn saved(path: &Path) -> TableSnapshots {
        HashMap::from([(path.to_path_buf(), (Some(b"saved".to_vec()), None))])
    }

    #[test]
    fn discard_refuses_a_table_changed_outside_the_session() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("t.strings");
        let snapshots = saved(&path);
        let writes = TableWrites::default();
        writes.record(&snapshots, &path, Some(b"saved"), Some(b"ours".to_vec()));
        std::fs::write(&path, b"ours").unwrap();
        assert!(writes.verify_discard(&snapshots).is_ok());
        std::fs::write(&path, b"external").unwrap();
        assert_eq!(writes.verify_discard(&snapshots).unwrap_err().kind, "StringTableModifiedExternally");
    }

    #[test]
    fn a_table_rewritten_by_the_session_may_be_discarded() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("t.strings");
        let snapshots = saved(&path);
        let writes = TableWrites::default();
        std::fs::write(&path, b"rewritten").unwrap();
        writes.record_changed(&snapshots, vec![(path, Some(b"saved".to_vec()))]);
        assert!(writes.verify_discard(&snapshots).is_ok());
    }

    #[test]
    fn a_write_over_an_outside_change_blocks_discard_until_the_plugin_is_saved() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("t.strings");
        let snapshots = saved(&path);
        let writes = TableWrites::default();
        std::fs::write(&path, b"merged").unwrap();
        writes.record_changed(&snapshots, vec![(path.clone(), Some(b"external".to_vec()))]);
        assert!(writes.verify_discard(&snapshots).is_err());
        std::fs::write(&path, b"external").unwrap();
        writes.record(&snapshots, &path, Some(b"merged"), Some(b"external".to_vec()));
        assert!(writes.verify_discard(&snapshots).is_err());
        writes.forget_foreign();
        assert!(writes.verify_discard(&snapshots).is_ok());
    }

    #[test]
    fn a_saved_table_is_neither_checked_nor_restored_by_a_later_discard() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("t.strings");
        let snapshots = saved(&path);
        let writes = TableWrites::default();
        writes.record(&snapshots, &path, Some(b"loaded"), Some(b"saved".to_vec()));
        writes.forget_foreign();
        std::fs::write(&path, b"external").unwrap();
        assert!(writes.verify_discard(&snapshots).is_ok());
        assert_eq!(writes.changed_since_save(&snapshots).count(), 0);
    }
}
