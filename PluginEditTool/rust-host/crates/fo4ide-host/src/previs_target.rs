use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, RwLock};

use radicle_ffi::previs::{PrevisCell, PrevisIssue, PrevisScan};
use radicle_ffi::EnvHandle;
use serde_json::{json, Value};

use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::assets_index::{resolve_roots, roots_by_priority};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::target_args::validate_in_roots;
use crate::workspace_session::{normalize_session_key, SessionStore};
use crate::workspace_target::WorkspaceTarget;

#[path = "previs_patch.rs"]
mod patch;

const MAX_REPORTED_CELLS: usize = 5000;

pub struct PrevisTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    sessions: Arc<SessionStore>,
    files: Arc<WorkspaceTarget>,
    scanning: AtomicBool,
}

impl PrevisTarget {
    pub(crate) fn new(files: Arc<WorkspaceTarget>) -> Self {
        Self {
            runtime: files.runtime.clone(),
            settings: files.settings.clone(),
            sessions: files.sessions.clone(),
            files,
            scanning: AtomicBool::new(false),
        }
    }

    fn data_dirs(&self, args: &[Value]) -> Result<Vec<PathBuf>, RpcError> {
        let explicit = string_arg(args, 0).trim();
        let dirs = if explicit.is_empty() {
            let cfg = self.settings.read().expect("settings lock poisoned").clone();
            let mut dirs: Vec<PathBuf> = roots_by_priority(resolve_roots(&self.runtime, &cfg))
                .into_iter()
                .filter(|root| root.exists)
                .map(|root| root.path)
                .collect();
            dirs.reverse();
            dirs
        } else {
            let dir = validate_in_roots(&self.runtime, &self.settings, explicit)?;
            if !dir.is_dir() {
                return Err(RpcError::new(
                    "PrevisDataDir",
                    format!("not a readable Data folder: {}", dir.display()),
                ));
            }
            vec![dir]
        };
        if dirs.is_empty() {
            return Err(RpcError::new(
                "PrevisDataDir",
                "no readable Data folder is configured; set one in Settings",
            ));
        }
        Ok(dirs)
    }

    fn get_data_folder(&self) -> Value {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let configured = cfg.data_folder.trim();
        let valid = !configured.is_empty()
            && validate_in_roots(&self.runtime, &self.settings, configured)
                .is_ok_and(|dir| dir.is_dir());
        if valid {
            return json!({ "dataDir": configured, "source": "settings" });
        }
        let resolved = roots_by_priority(resolve_roots(&self.runtime, &cfg))
            .into_iter()
            .find(|root| root.exists)
            .map(|root| root.path.to_string_lossy().into_owned())
            .unwrap_or_default();
        let source = if resolved.is_empty() { "none" } else { "discovered" };
        json!({ "dataDir": resolved, "source": source })
    }

    fn scan(&self, args: &[Value]) -> Result<Value, RpcError> {
        let generation = self.generation();
        let dirs = self.data_dirs(args)?;
        if self.scanning.swap(true, Ordering::AcqRel) {
            return Err(RpcError::new(
                "PrevisScanBusy",
                "a previs scan is already running; wait for it to finish",
            ));
        }
        let result = self.run_scan(&dirs, generation);
        self.scanning.store(false, Ordering::Release);
        result
    }

    fn generation(&self) -> u64 {
        self.runtime.env_state.read().expect("env_state lock poisoned").generation
    }

    fn run_scan(&self, dirs: &[PathBuf], generation: u64) -> Result<Value, RpcError> {
        let dirty = dirty_sessions(&self.sessions);
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "PrevisNoEnvironment",
                "no plugin paths are loaded; load an MO2 profile first",
            ));
        };
        if guard.generation != generation {
            return Err(RpcError::new(
                "PrevisEnvironmentChanged",
                "the loaded plugins changed while the scan was starting; run it again",
            ));
        }
        let roots: Vec<String> = dirs.iter().map(|d| d.to_string_lossy().into_owned()).collect();
        let scan = match roots.as_slice() {
            [only] => env.previs_scan(only),
            _ => env.previs_scan_roots(&roots),
        }
        .map_err(|e| RpcError::new("PrevisScanFailed", e.to_string()))?;
        let loaded: Vec<String> = guard
            .plugins
            .iter()
            .map(|p| normalize_session_key(Path::new(&p.path)))
            .collect();
        Ok(scan_json(env, &dirs[0], &scan, &pending_plugins(dirty, &loaded)))
    }
}

pub(crate) fn dirty_sessions(sessions: &SessionStore) -> Vec<(String, String)> {
    let sessions = sessions.lock().expect("workspace sessions lock poisoned");
    sessions
        .iter()
        .filter(|(_, session)| session.dirty_tracker.is_dirty())
        .map(|(key, session)| {
            let name = session.canonical_path.file_name().unwrap_or_default();
            (key.clone(), name.to_string_lossy().into_owned())
        })
        .collect()
}

fn pending_plugins(dirty: Vec<(String, String)>, loaded: &[String]) -> Vec<String> {
    let mut names: Vec<String> = dirty
        .into_iter()
        .filter(|(key, _)| loaded.contains(key))
        .map(|(_, name)| name)
        .collect();
    names.sort();
    names
}

fn issue_rows(issues: &[PrevisIssue]) -> Vec<Value> {
    issues
        .iter()
        .map(|i| json!({ "code": i.code, "detail": i.detail }))
        .collect()
}

fn cell_row(env: &EnvHandle, cell: &PrevisCell) -> Value {
    let plugin = env
        .plugin_info(cell.plugin_index)
        .map(|p| p.filename)
        .unwrap_or_default();
    json!({
        "cell": cell.cell,
        "plugin": plugin,
        "issues": issue_rows(&cell.issues),
        "outdated": issue_rows(&cell.outdated_issues),
        "skips": cell.skips,
    })
}

fn scan_json(env: &EnvHandle, dir: &Path, scan: &PrevisScan, pending: &[String]) -> Value {
    let rows = |keep: fn(&PrevisCell) -> bool| -> Vec<Value> {
        scan.cells
            .iter()
            .filter(|c| keep(c))
            .take(MAX_REPORTED_CELLS)
            .map(|c| cell_row(env, c))
            .collect()
    };
    let s = &scan.summary;
    json!({
        "dataDir": dir.to_string_lossy(),
        "pendingPlugins": pending,
        "summary": {
            "cells": s.cells, "broken": s.broken, "outdated": s.outdated, "skipped": s.skipped,
            "cdxFiles": s.cdx_files, "cdxRows": s.cdx_rows, "csgFiles": s.csg_files,
            "csgRows": s.csg_rows, "csgChunks": s.csg_chunks, "tomeFiles": s.tome_files,
            "ocNifFiles": s.oc_nif_files, "problems": s.problems,
        },
        "problems": scan.problems,
        "broken": rows(|c| c.broken),
        "outdated": rows(|c| c.outdated),
        "skipped": rows(|c| c.skip_unsupported),
        "truncated": s.broken > MAX_REPORTED_CELLS
            || s.outdated > MAX_REPORTED_CELLS
            || s.skipped > MAX_REPORTED_CELLS,
    })
}

impl RpcTarget for PrevisTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Scan" => self.scan(args),
            "GetDataFolder" => Ok(self.get_data_folder()),
            _ => self.patch(method, args),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target(data_folder: &str) -> PrevisTarget {
        let settings = Settings {
            data_folder: data_folder.to_owned(),
            ..Settings::default()
        };
        PrevisTarget::new(Arc::new(WorkspaceTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(settings)),
        )))
    }

    #[test]
    fn scan_needs_data_folder_then_environment() {
        let dir = tempfile::tempdir().unwrap();
        assert_eq!(target("").invoke("Scan", &[]).unwrap_err().kind, "PrevisDataDir");
        let missing = dir.path().join("nope");
        assert_eq!(
            target(&missing.to_string_lossy()).invoke("Scan", &[]).unwrap_err().kind,
            "PrevisDataDir"
        );
        let t = target(&dir.path().to_string_lossy());
        assert_eq!(t.invoke("Scan", &[]).unwrap_err().kind, "PrevisNoEnvironment");
        assert!(!t.scanning.load(Ordering::Acquire));
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        let df = t.invoke("GetDataFolder", &[]).unwrap();
        assert_eq!(df["dataDir"], dir.path().to_string_lossy().as_ref());
        assert_eq!(df["source"], "settings");
    }

    #[test]
    fn pending_plugins_are_the_dirty_ones_in_the_load_order() {
        let pair = |key: &str, name: &str| (key.to_owned(), name.to_owned());
        let dirty = vec![pair("d/b.esp", "B.esp"), pair("x/c.esp", "C.esp"), pair("d/a.esp", "A.esp")];
        let loaded = ["d/a.esp".to_owned(), "d/b.esp".to_owned()];
        assert_eq!(pending_plugins(dirty, &loaded), ["A.esp", "B.esp"]);
    }
}
