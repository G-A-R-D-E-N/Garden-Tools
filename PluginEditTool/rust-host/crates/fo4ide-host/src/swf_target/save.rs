use std::fs::{self, OpenOptions};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::time::SystemTime;

use radicle_ffi::RadicleLibrary;
use serde_json::json;

use super::{Document, Out, SwfError, SwfTarget};
use crate::assets_index::{resolve_roots, RootLayer};
use crate::plugin_save_guard::game_data_dirs;
use crate::write_guard::{
    detect_running_processes, evaluate_game_data_write_guard, is_path_inside_directory,
};

const STAGING_ATTEMPTS: u32 = 64;

fn same_file(a: &Path, b: &Path) -> bool {
    match (fs::canonicalize(a), fs::canonicalize(b)) {
        (Ok(a), Ok(b)) => a == b,
        _ => false,
    }
}

pub(super) fn file_stamp(path: &Path) -> Option<(u64, SystemTime)> {
    let meta = fs::metadata(path).ok()?;
    Some((meta.len(), meta.modified().ok()?))
}

pub(super) fn write_staged(target: &Path, bytes: &[u8]) -> io::Result<()> {
    let dir = target.parent().unwrap_or_else(|| Path::new("."));
    let name = target
        .file_name()
        .map(|n| n.to_string_lossy().into_owned())
        .unwrap_or_default();
    let mut attempt = 0;
    let (staging, mut file) = loop {
        let candidate = dir.join(format!(".{name}.{}.{attempt}.saving", std::process::id()));
        match OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&candidate)
        {
            Ok(file) => break (candidate, file),
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists && attempt < STAGING_ATTEMPTS => {
                attempt += 1;
            }
            Err(e) => return Err(e),
        }
    };
    let written = file.write_all(bytes).and_then(|()| file.sync_all());
    drop(file);
    let result = written.and_then(|()| fs::rename(&staging, target));
    if result.is_err() {
        let _ = fs::remove_file(&staging);
    }
    result
}

pub(super) fn resolve_target(destination: &Path) -> PathBuf {
    if let Ok(existing) = fs::canonicalize(destination) {
        return existing;
    }
    match destination.parent().filter(|p| !p.as_os_str().is_empty()) {
        Some(parent) => fs::canonicalize(parent)
            .ok()
            .zip(destination.file_name())
            .map(|(dir, name)| dir.join(name))
            .unwrap_or_else(|| destination.to_path_buf()),
        None => destination.to_path_buf(),
    }
}

pub(super) fn backup_existing(target: &Path, own_file: bool) -> Result<(), SwfError> {
    let mut backup = PathBuf::from(format!("{}.bak", target.display()));
    if own_file {
        if backup.exists() {
            return Ok(());
        }
    } else {
        let mut n = 1;
        while backup.exists() {
            backup = PathBuf::from(format!("{}.bak{n}", target.display()));
            n += 1;
        }
    }
    fs::read(target)
        .and_then(|bytes| write_staged(&backup, &bytes))
        .map_err(|e| {
            SwfError::text(format!(
                "the SWF backup could not be written: {}: {e}",
                backup.display()
            ))
        })
}

impl SwfTarget {
    pub(super) fn check_write_guard(&self, target: &Path) -> Result<(), SwfError> {
        let cfg = self.settings_snapshot();
        let mut data_dirs: Vec<PathBuf> = resolve_roots(&self.runtime, &cfg)
            .into_iter()
            .filter(|root| root.layer == RootLayer::Data)
            .map(|root| root.path)
            .collect();
        data_dirs.extend(self.data_dir());
        data_dirs.extend(game_data_dirs(&self.runtime, &cfg));
        let guarded: Vec<PathBuf> = data_dirs
            .into_iter()
            .filter(|dir| is_path_inside_directory(target, dir.as_path()))
            .collect();
        if guarded.is_empty() {
            return Ok(());
        }
        let running = detect_running_processes();
        for data_dir in &guarded {
            let verdict = match &running {
                Ok(list) => evaluate_game_data_write_guard(target, data_dir, false, Ok(list)),
                Err(err) => evaluate_game_data_write_guard(target, data_dir, false, Err(err)),
            };
            if !verdict.allowed {
                return Err(SwfError::text(verdict.message));
            }
        }
        Ok(())
    }

    pub(super) fn write_to(
        &self,
        lib: &RadicleLibrary,
        doc: &mut Document,
        destination: &Path,
    ) -> Out {
        let bytes = doc.history.write_bytes()?;
        if let Err(err) = lib.swf_open_bytes(&bytes) {
            let err = SwfError::from(err);
            return Err(SwfError::text(format!(
                "the edited movie does not reopen, so nothing was saved: {}",
                err.message
            )));
        }
        let target = resolve_target(destination);
        if !target
            .extension()
            .is_some_and(|ext| ext.eq_ignore_ascii_case("swf"))
        {
            return Err(SwfError::text(format!(
                "the destination is not a .swf file: {}",
                target.display()
            )));
        }
        self.require_under_roots(&target.to_string_lossy())?;
        self.check_write_guard(&target)?;
        let own_file = !doc.archived
            && doc
                .path
                .as_deref()
                .is_some_and(|p| same_file(Path::new(p), &target));
        if own_file && file_stamp(&target) != doc.disk {
            return Err(SwfError::text(format!(
                "the file changed on disk since it was opened, so it was not overwritten; save under another name: {}",
                target.display()
            )));
        }
        if target.exists() {
            backup_existing(&target, own_file)?;
        }
        write_staged(&target, &bytes).map_err(|e| {
            SwfError::text(format!(
                "the SWF file could not be written: {}: {e}",
                target.display()
            ))
        })?;
        let saved = target.to_string_lossy().into_owned();
        doc.path = Some(saved.clone());
        doc.archived = false;
        doc.saved = bytes;
        doc.disk = file_stamp(&target);
        Ok(json!({ "saved": saved }))
    }
}
