use std::fs;
use std::path::{Path, PathBuf};
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};

use radicle_ffi::records::{RecordInfo, RecordSearchQuery};
use rusqlite::{params, Connection, ErrorCode, OptionalExtension};

#[path = "record_index_query.rs"]
mod query;

use query::{query_plugin_records, query_search, query_signature_counts};

const SCHEMA_VERSION: i32 = 2;

const SCHEMA_SQL: &str = "
CREATE TABLE IF NOT EXISTS plugins (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    path_key TEXT NOT NULL UNIQUE,
    filename TEXT NOT NULL,
    file_size INTEGER NOT NULL,
    mtime_secs INTEGER NOT NULL,
    mtime_nanos INTEGER NOT NULL,
    record_count INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS records (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    plugin_id INTEGER NOT NULL REFERENCES plugins(id) ON DELETE CASCADE,
    form_key TEXT NOT NULL,
    owner_plugin TEXT NOT NULL,
    local_id INTEGER NOT NULL,
    signature TEXT NOT NULL,
    editor_id TEXT NOT NULL,
    name_text TEXT NOT NULL,
    record_flags INTEGER NOT NULL,
    deleted INTEGER NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_records_plugin_sig ON records(plugin_id, signature);
CREATE INDEX IF NOT EXISTS idx_records_form_key ON records(form_key);
CREATE INDEX IF NOT EXISTS idx_records_local_id ON records(local_id);
CREATE INDEX IF NOT EXISTS idx_records_editor_id ON records(editor_id COLLATE NOCASE);

CREATE VIRTUAL TABLE IF NOT EXISTS records_fts USING fts5(
    form_key,
    signature,
    editor_id,
    name_text,
    content='records',
    content_rowid='id',
    tokenize='trigram'
);

CREATE TRIGGER IF NOT EXISTS records_ai AFTER INSERT ON records BEGIN
    INSERT INTO records_fts(rowid, form_key, signature, editor_id, name_text)
    VALUES (new.id, new.form_key, new.signature, new.editor_id, new.name_text);
END;

CREATE TRIGGER IF NOT EXISTS records_ad AFTER DELETE ON records BEGIN
    INSERT INTO records_fts(records_fts, rowid, form_key, signature, editor_id, name_text)
    VALUES ('delete', old.id, old.form_key, old.signature, old.editor_id, old.name_text);
END;
";

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FileStamp {
    pub exists: bool,
    pub len: u64,
    pub modified: Option<SystemTime>,
}

impl FileStamp {
    pub fn capture(path: &Path) -> Self {
        match fs::metadata(path) {
            Ok(meta) => Self {
                exists: true,
                len: meta.len(),
                modified: meta.modified().ok(),
            },
            Err(_) => Self {
                exists: false,
                len: 0,
                modified: None,
            },
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct IndexedRecord {
    pub form_key: String,
    pub owner_plugin: String,
    pub local_id: u32,
    pub signature: String,
    pub editor_id: Option<String>,
    pub name_text: Option<String>,
    pub record_flags: u32,
    pub deleted: bool,
}

impl IndexedRecord {
    pub fn from_record_info(info: &RecordInfo) -> Self {
        Self {
            form_key: format!("{:06X}:{}", info.local_id, info.owner_plugin),
            owner_plugin: info.owner_plugin.clone(),
            local_id: info.local_id,
            signature: info.signature.clone(),
            editor_id: info.editor_id.clone(),
            name_text: info.name_text.clone(),
            record_flags: info.record_flags,
            deleted: info.deleted,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct IndexedSearchHit {
    pub form_key: String,
    pub signature: String,
    pub plugin_index: usize,
    pub plugin: String,
    pub editor_id: String,
    pub name_text: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct IndexedSearchResult {
    pub hits: Vec<IndexedSearchHit>,
    pub truncated: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SyncStatus {
    CacheHit,
    Rebuilt,
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct FileFingerprint {
    path_key: String,
    file_size: i64,
    mtime_secs: i64,
    mtime_nanos: i64,
}

#[derive(Debug, thiserror::Error)]
pub enum RecordIndexError {
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
    #[error("SQLite error: {0}")]
    Sqlite(#[from] rusqlite::Error),
    #[error("Record source error: {0}")]
    Source(String),
}

pub struct RecordIndex {
    db_path: PathBuf,
    conn: Mutex<Connection>,
}

impl RecordIndex {
    pub fn open(db_path: PathBuf) -> Result<Self, RecordIndexError> {
        if let Some(parent) = db_path.parent() {
            if !parent.as_os_str().is_empty() {
                fs::create_dir_all(parent)?;
            }
        }
        let conn = match open_and_init(&db_path) {
            Ok(conn) => conn,
            Err(err) if is_recoverable_db_error(&err) => {
                tracing::warn!(
                    path = %db_path.display(),
                    error = %err,
                    "Record index database is corrupt or incompatible; recreating"
                );
                remove_db_files(&db_path);
                open_and_init(&db_path)?
            }
            Err(err) => return Err(err),
        };
        Ok(Self {
            db_path,
            conn: Mutex::new(conn),
        })
    }

    pub fn db_path(&self) -> &Path {
        &self.db_path
    }

    pub fn can_handle_query(query: &RecordSearchQuery) -> bool {
        query.field_value.is_none() && query.conflict_category_mask == 0
    }

    pub fn is_plugin_indexed_with_stamp(
        &self,
        plugin_path: &Path,
        stamp: &FileStamp,
    ) -> Result<bool, RecordIndexError> {
        if !stamp.exists {
            return Ok(false);
        }
        let fp = fingerprint_from_stamp(plugin_path, stamp)?;
        let conn = self.conn.lock().expect("record_index lock poisoned");
        plugin_matches_fingerprint(&conn, &fp)
    }

    pub fn try_is_plugin_indexed_with_stamp(
        &self,
        plugin_path: &Path,
        stamp: &FileStamp,
    ) -> Result<Option<bool>, RecordIndexError> {
        if !stamp.exists {
            return Ok(Some(false));
        }
        let fp = fingerprint_from_stamp(plugin_path, stamp)?;
        let Ok(conn) = self.conn.try_lock() else {
            return Ok(None);
        };
        plugin_matches_fingerprint(&conn, &fp).map(Some)
    }

    pub fn ensure_plugin_indexed<F>(
        &self,
        plugin_path: &Path,
        filename: &str,
        load_records: F,
    ) -> Result<SyncStatus, RecordIndexError>
    where
        F: FnOnce() -> Result<Vec<IndexedRecord>, String>,
    {
        let fp = capture_fingerprint(plugin_path)?;
        self.ensure_plugin_indexed_for_fingerprint(&fp, filename, load_records)
    }

    pub fn ensure_plugin_indexed_with_stamp<F>(
        &self,
        plugin_path: &Path,
        filename: &str,
        stamp: &FileStamp,
        load_records: F,
    ) -> Result<SyncStatus, RecordIndexError>
    where
        F: FnOnce() -> Result<Vec<IndexedRecord>, String>,
    {
        let fp = fingerprint_from_stamp(plugin_path, stamp)?;
        self.ensure_plugin_indexed_for_fingerprint(&fp, filename, load_records)
    }

    fn ensure_plugin_indexed_for_fingerprint<F>(
        &self,
        fp: &FileFingerprint,
        filename: &str,
        load_records: F,
    ) -> Result<SyncStatus, RecordIndexError>
    where
        F: FnOnce() -> Result<Vec<IndexedRecord>, String>,
    {
        {
            let conn = self.conn.lock().expect("record_index lock poisoned");
            if plugin_matches_fingerprint(&conn, fp)? {
                return Ok(SyncStatus::CacheHit);
            }
        }

        let records = load_records().map_err(RecordIndexError::Source)?;
        let mut conn = self.conn.lock().expect("record_index lock poisoned");
        if plugin_matches_fingerprint(&conn, fp)? {
            return Ok(SyncStatus::CacheHit);
        }
        write_plugin_records(&mut conn, fp, filename, &records)?;
        Ok(SyncStatus::Rebuilt)
    }

    pub fn signature_counts(
        &self,
        plugin_path: &Path,
    ) -> Result<Vec<(String, usize)>, RecordIndexError> {
        let conn = self.conn.lock().expect("record_index lock poisoned");
        query_signature_counts(&conn, plugin_path)
    }

    pub fn list_plugin_records(
        &self,
        plugin_path: &Path,
        signature: Option<&str>,
        offset: usize,
        limit: Option<usize>,
    ) -> Result<(usize, Vec<IndexedRecord>), RecordIndexError> {
        let conn = self.conn.lock().expect("record_index lock poisoned");
        query_plugin_records(&conn, plugin_path, signature, offset, limit)
    }

    pub fn search(
        &self,
        plugins: &[(usize, PathBuf, String)],
        query: &RecordSearchQuery,
    ) -> Result<IndexedSearchResult, RecordIndexError> {
        let conn = self.conn.lock().expect("record_index lock poisoned");
        query_search(&conn, plugins, query)
    }
}

fn open_and_init(path: &Path) -> Result<Connection, RecordIndexError> {
    let conn = Connection::open(path)?;
    conn.execute_batch(
        "PRAGMA journal_mode = WAL;
         PRAGMA synchronous = NORMAL;
         PRAGMA foreign_keys = ON;",
    )?;
    let check: String = conn.query_row("PRAGMA quick_check(1)", [], |row| row.get(0))?;
    if !check.eq_ignore_ascii_case("ok") {
        return Err(RecordIndexError::Sqlite(rusqlite::Error::SqliteFailure(
            rusqlite::ffi::Error::new(rusqlite::ffi::SQLITE_CORRUPT),
            Some(format!("quick_check failed: {check}")),
        )));
    }
    let version: i32 = conn.query_row("PRAGMA user_version", [], |row| row.get(0))?;
    if version == 0 {
        conn.execute_batch(SCHEMA_SQL)?;
        conn.execute_batch(&format!("PRAGMA user_version = {SCHEMA_VERSION};"))?;
    } else if version != SCHEMA_VERSION {
        return Err(RecordIndexError::Sqlite(rusqlite::Error::SqliteFailure(
            rusqlite::ffi::Error::new(rusqlite::ffi::SQLITE_SCHEMA),
            Some(format!("unsupported schema version {version}")),
        )));
    } else {
        conn.query_row("SELECT COUNT(*) FROM plugins WHERE 0", [], |row| row.get::<_, i64>(0))?;
        conn.query_row("SELECT COUNT(*) FROM records_fts WHERE 0", [], |row| row.get::<_, i64>(0))?;
    }
    Ok(conn)
}

fn is_recoverable_db_error(err: &RecordIndexError) -> bool {
    match err {
        RecordIndexError::Sqlite(rusqlite::Error::SqliteFailure(ffi_err, _)) => matches!(
            ffi_err.code,
            ErrorCode::DatabaseCorrupt
                | ErrorCode::NotADatabase
                | ErrorCode::SchemaChanged
                | ErrorCode::Unknown
        ),
        RecordIndexError::Sqlite(rusqlite::Error::ExecuteReturnedResults) => true,
        _ => false,
    }
}

fn remove_db_files(db_path: &Path) {
    let _ = fs::remove_file(db_path);
    let mut wal = db_path.as_os_str().to_os_string();
    wal.push("-wal");
    let _ = fs::remove_file(wal);
    let mut shm = db_path.as_os_str().to_os_string();
    shm.push("-shm");
    let _ = fs::remove_file(shm);
}

pub(crate) fn normalize_path_key(path: &Path) -> String {
    let resolved = fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf());
    let raw = resolved.to_string_lossy().replace('\\', "/");
    if cfg!(windows) {
        raw.to_ascii_lowercase()
    } else {
        raw
    }
}

fn system_time_to_secs_nanos(modified: Option<SystemTime>) -> (i64, i64) {
    match modified {
        Some(ts) => match ts.duration_since(UNIX_EPOCH) {
            Ok(dur) => (dur.as_secs() as i64, dur.subsec_nanos() as i64),
            Err(err) => {
                let dur = err.duration();
                (-(dur.as_secs() as i64), -(dur.subsec_nanos() as i64))
            }
        },
        None => (0, 0),
    }
}

fn capture_fingerprint(path: &Path) -> Result<FileFingerprint, RecordIndexError> {
    let meta = fs::metadata(path)?;
    let (mtime_secs, mtime_nanos) = system_time_to_secs_nanos(meta.modified().ok());
    Ok(FileFingerprint {
        path_key: normalize_path_key(path),
        file_size: meta.len() as i64,
        mtime_secs,
        mtime_nanos,
    })
}

fn fingerprint_from_stamp(
    path: &Path,
    stamp: &FileStamp,
) -> Result<FileFingerprint, RecordIndexError> {
    if !stamp.exists {
        return Err(RecordIndexError::Source(
            "loaded plugin snapshot is unavailable".to_string(),
        ));
    }
    let (mtime_secs, mtime_nanos) = system_time_to_secs_nanos(stamp.modified);
    Ok(FileFingerprint {
        path_key: normalize_path_key(path),
        file_size: stamp.len as i64,
        mtime_secs,
        mtime_nanos,
    })
}

fn plugin_matches_fingerprint(
    conn: &Connection,
    fp: &FileFingerprint,
) -> Result<bool, RecordIndexError> {
    let row: Option<(i64, i64, i64)> = conn
        .query_row(
            "SELECT file_size, mtime_secs, mtime_nanos FROM plugins WHERE path_key = ?1",
            params![fp.path_key],
            |row| Ok((row.get(0)?, row.get(1)?, row.get(2)?)),
        )
        .optional()?;
    Ok(row == Some((fp.file_size, fp.mtime_secs, fp.mtime_nanos)))
}

fn write_plugin_records(
    conn: &mut Connection,
    fp: &FileFingerprint,
    filename: &str,
    records: &[IndexedRecord],
) -> Result<(), RecordIndexError> {
    let tx = conn.transaction()?;
    let existing_id: Option<i64> = tx
        .query_row(
            "SELECT id FROM plugins WHERE path_key = ?1",
            params![fp.path_key],
            |row| row.get(0),
        )
        .optional()?;

    let plugin_id = match existing_id {
        Some(id) => {
            tx.execute("DELETE FROM records WHERE plugin_id = ?1", params![id])?;
            tx.execute(
                "UPDATE plugins SET filename = ?1, file_size = ?2, mtime_secs = ?3, mtime_nanos = ?4, record_count = ?5 WHERE id = ?6",
                params![filename, fp.file_size, fp.mtime_secs, fp.mtime_nanos, records.len() as i64, id],
            )?;
            id
        }
        None => {
            tx.execute(
                "INSERT INTO plugins (path_key, filename, file_size, mtime_secs, mtime_nanos, record_count)
                 VALUES (?1, ?2, ?3, ?4, ?5, ?6)",
                params![fp.path_key, filename, fp.file_size, fp.mtime_secs, fp.mtime_nanos, records.len() as i64],
            )?;
            tx.last_insert_rowid()
        }
    };

    {
        let mut insert_stmt = tx.prepare_cached(
            "INSERT INTO records (plugin_id, form_key, owner_plugin, local_id, signature, editor_id, name_text, record_flags, deleted)
             VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)",
        )?;
        for rec in records {
            insert_stmt.execute(params![
                plugin_id,
                rec.form_key,
                rec.owner_plugin,
                rec.local_id as i64,
                rec.signature,
                rec.editor_id.as_deref().unwrap_or(""),
                rec.name_text.as_deref().unwrap_or(""),
                rec.record_flags as i64,
                i64::from(rec.deleted),
            ])?;
        }
    }
    tx.commit()?;
    Ok(())
}

#[cfg(test)]
#[path = "record_index_tests.rs"]
mod tests;

#[cfg(test)]
mod stamp_tests {
    use super::*;
    use std::time::Duration;
    use tempfile::tempdir;

    #[test]
    fn is_plugin_indexed_with_stamp_tracks_cache_presence_and_stamp_changes() {
        let dir = tempdir().unwrap();
        let db_path = dir.path().join("record_index.sqlite");
        let plugin_path = dir.path().join("StampTest.esp");
        fs::write(&plugin_path, b"TES4_v1").unwrap();

        let index = RecordIndex::open(db_path).unwrap();
        let stamp1 = FileStamp::capture(&plugin_path);
        assert!(stamp1.exists);
        assert!(!index.is_plugin_indexed_with_stamp(&plugin_path, &stamp1).unwrap());

        let status = index
            .ensure_plugin_indexed_with_stamp(&plugin_path, "StampTest.esp", &stamp1, || {
                Ok(vec![IndexedRecord {
                    form_key: "000800:StampTest.esp".to_string(),
                    owner_plugin: "StampTest.esp".to_string(),
                    local_id: 0x800,
                    signature: "WEAP".to_string(),
                    editor_id: Some("TestWeap".to_string()),
                    name_text: Some("Test Weapon".to_string()),
                    record_flags: 0,
                    deleted: false,
                }])
            })
            .unwrap();
        assert_eq!(status, SyncStatus::Rebuilt);
        assert!(index.is_plugin_indexed_with_stamp(&plugin_path, &stamp1).unwrap());

        let changed_stamp = FileStamp {
            exists: true,
            len: stamp1.len + 1,
            modified: stamp1.modified.map(|t| t + Duration::from_secs(1)),
        };
        assert!(!index
            .is_plugin_indexed_with_stamp(&plugin_path, &changed_stamp)
            .unwrap());

        let missing_stamp = FileStamp {
            exists: false,
            len: 0,
            modified: None,
        };
        assert!(!index
            .is_plugin_indexed_with_stamp(&plugin_path, &missing_stamp)
            .unwrap());

        assert!(index.is_plugin_indexed_with_stamp(&plugin_path, &stamp1).unwrap());
    }

    #[test]
    fn try_is_plugin_indexed_returns_none_when_mutex_is_held() {
        let dir = tempdir().unwrap();
        let db_path = dir.path().join("record_index_busy.sqlite");
        let plugin_path = dir.path().join("BusyTest.esp");
        fs::write(&plugin_path, b"TES4_v1").unwrap();
        let index = RecordIndex::open(db_path).unwrap();
        let stamp = FileStamp::capture(&plugin_path);

        let _guard = index.conn.lock().unwrap();
        assert_eq!(
            index
                .try_is_plugin_indexed_with_stamp(&plugin_path, &stamp)
                .unwrap(),
            None
        );
    }
}
