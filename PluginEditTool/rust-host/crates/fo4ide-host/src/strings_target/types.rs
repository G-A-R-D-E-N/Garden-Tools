use std::path::PathBuf;
use std::sync::atomic::{AtomicU64, Ordering};

use crate::rpc::RpcError;
use crate::workspace_tables::TableWrites;
pub(crate) use crate::workspace_tables::TableFileDelta;

pub(super) type StagedKey = (String, String);

/// The loose STRINGS, DLSTRINGS and ILSTRINGS bytes a stage was read over; None for a missing file.
pub(super) type TableSnapshot = Vec<Option<Vec<u8>>>;

#[derive(Debug, serde::Serialize)]
pub(super) struct SkippedArchive {
    pub(super) path: String,
    pub(super) reason: String,
}

pub(super) struct StagedEntry<T> {
    pub(super) session_instance: u64,
    pub(super) env_generation: u64,
    pub(super) table_revision: u64,
    pub(super) saved: bool,
    pub(super) tables: T,
    // Constraint: saving refuses loose files that match neither this nor an earlier baseline.
    pub(super) baseline: TableSnapshot,
    // Constraint: an Undo puts these back; `tables` only gains rows from a remap, so it still covers them.
    pub(super) earlier: Vec<TableSnapshot>,
    pub(super) writes: TableWrites,
    // Constraint: the open plugin's records may point into a Localize stage, so it is not freely discarded.
    pub(super) localize: bool,
    // Constraint: a stage that overwrote outside tables stays unsaved until Save, since Undo puts them back.
    pub(super) overwrote_outside: bool,
}

impl<T> StagedEntry<T> {
    pub(super) fn matches(&self, files: &TableSnapshot) -> bool {
        self.baseline == *files || self.earlier.contains(files)
    }

    pub(super) fn has_read(&self, index: usize, bytes: &Option<Vec<u8>>) -> bool {
        std::iter::once(&self.baseline).chain(&self.earlier).any(|files| files.get(index) == Some(bytes))
    }

    pub(super) fn rebaseline(&mut self, files: TableSnapshot) {
        if self.baseline != files {
            self.earlier.push(std::mem::replace(&mut self.baseline, files));
        }
    }
}

pub(super) struct RecordStringEdit {
    pub(super) record_plugin: String,
    pub(super) local_id: u32,
    pub(super) subrecord: String,
    pub(super) index: usize,
    pub(super) text: String,
}

pub(super) struct TempStageDir(pub(super) PathBuf);

impl TempStageDir {
    pub(super) fn create() -> Result<Self, RpcError> {
        static COUNTER: AtomicU64 = AtomicU64::new(1);
        let dir = std::env::temp_dir().join(format!(
            "fo4ide-strings-stage-{}-{}",
            std::process::id(),
            COUNTER.fetch_add(1, Ordering::Relaxed)
        ));
        std::fs::create_dir_all(dir.join("Strings")).map_err(|e| {
            RpcError::new(
                "StringTablesSnapshotFailed",
                format!("Failed to create temporary staging directory: {e}"),
            )
        })?;
        Ok(Self(dir))
    }
}

impl Drop for TempStageDir {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}
