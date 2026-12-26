use std::ffi::OsString;
use std::hash::{DefaultHasher, Hasher};
use std::path::{Path, PathBuf};
use std::sync::OnceLock;

use radicle_ffi::{EnvPluginInfo, RadicleLibrary};

use crate::assets_index::resolve_data_dir;
use crate::diagnostics_target::is_protected_master;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::write_guard::{
    detect_running_processes, evaluate_game_data_write_guard, is_path_inside_directory,
    WriteGuardVerdict,
};

pub(crate) fn content_hash(path: &Path) -> Option<u64> {
    let mut hasher = DefaultHasher::new();
    hasher.write(&std::fs::read(path).ok()?);
    Some(hasher.finish())
}

// A deleted file holds nothing to lose, so a save may recreate it.
pub(crate) fn changed_on_disk(path: &Path, seen: Option<u64>) -> bool {
    content_hash(path).is_some_and(|now| Some(now) != seen)
}

pub(crate) fn refuse_changed_plugin(path: &Path, seen: Option<u64>) -> Result<(), RpcError> {
    if !changed_on_disk(path, seen) {
        return Ok(());
    }
    Err(RpcError::new(
        "PluginChangedOnDisk",
        format!(
            "{} changed on disk after it was opened; refusing to overwrite it. Close it and reopen it, or pass allowOverride=true",
            path.display()
        ),
    ))
}

// Constraint: a launch argument only; never a setting or an RPC argument.
pub(crate) fn direct_saves_allowed() -> bool {
    static ALLOWED: OnceLock<bool> = OnceLock::new();
    *ALLOWED.get_or_init(|| direct_saves_in(std::env::args_os()))
}

fn direct_saves_in(mut args: impl Iterator<Item = OsString>) -> bool {
    args.any(|arg| arg == "--allow-direct-saves")
}

/// The one game Data rule for every edit and write path. With no known Data folder nothing is refused.
pub(crate) fn refuse_game_data_write(path: &Path, data_dirs: &[PathBuf]) -> Result<(), RpcError> {
    refuse_data_path(direct_saves_allowed(), path, data_dirs)
}

fn refuse_data_path(direct: bool, path: &Path, data_dirs: &[PathBuf]) -> Result<(), RpcError> {
    if direct || !data_dirs.iter().any(|dir| is_path_inside_directory(path, dir)) {
        return Ok(());
    }
    // Constraint: the frontend reads the plugin name after the last "plugin: ".
    Err(RpcError::new(
        "PluginReadOnly",
        format!(
            "Refusing to write protected or game-Data plugin: {}",
            file_name(path)
        ),
    ))
}

fn file_name(path: &Path) -> &str {
    path.file_name().and_then(|name| name.to_str()).unwrap_or_default()
}

/// Radicle's reading of plugin bytes under their file name, by the rules of a loaded plugin.
pub(crate) fn plugin_bytes_info(lib: &RadicleLibrary, filename: &str, bytes: &[u8]) -> Result<EnvPluginInfo, String> {
    let scratch = tempfile::tempdir().map_err(|e| e.to_string())?;
    let path = scratch.path().join(filename);
    std::fs::write(&path, bytes).map_err(|e| e.to_string())?;
    // ponytail: loads the whole plugin to read its flags; add a Radicle header-flags export if this gets slow.
    lib.load_env(&[path])
        .and_then(|env| env.plugin_info(0))
        .map_err(|e| e.to_string())
}

/// Official masters and Creation Club plugins stay read-only, with or without direct saves.
pub(crate) fn refuse_official_plugin(lib: &RadicleLibrary, filename: &str, err_kind: &str) -> Result<(), RpcError> {
    let official = lib
        .is_official_plugin_name(filename)
        .map_err(|e| RpcError::new(err_kind, e.to_string()))?;
    if official || is_protected_master(Some(lib), filename)? {
        return Err(RpcError::new(
            "PluginReadOnly",
            format!("Refusing to edit an official game plugin: {filename}"),
        ));
    }
    Ok(())
}

/// Both rules, for edits of an open session that do not pass `preflight_plugin_edit`.
pub(crate) fn refuse_read_only_plugin(lib: &RadicleLibrary, path: &Path, data_dirs: &[PathBuf]) -> Result<(), RpcError> {
    refuse_official_plugin(lib, file_name(path), "PolicyCheckFailed")?;
    refuse_game_data_write(path, data_dirs)
}

/// The active Data folder and every configured one; they can differ.
// Constraint: reads env_state, so never call it while holding env_state or the sessions lock.
pub(crate) fn game_data_dirs(runtime: &RadicleRuntime, cfg: &Settings) -> Vec<PathBuf> {
    let folder = cfg.data_folder.trim();
    let install = cfg.fallout4_path.trim();
    resolve_data_dir(runtime, cfg)
        .into_iter()
        .chain((!folder.is_empty()).then(|| PathBuf::from(folder)))
        .chain((!install.is_empty()).then(|| PathBuf::from(install).join("Data")))
        .collect()
}

pub(crate) fn refuse_running_game_write(
    target: &Path,
    data_dirs: &[PathBuf],
    allow_override: bool,
) -> Result<WriteGuardVerdict, RpcError> {
    let mut found = evaluate_game_data_write_guard(target, Path::new(""), allow_override, Ok(&[]));
    let mut running = None;
    for dir in data_dirs.iter().filter(|dir| is_path_inside_directory(target, dir)) {
        let list = running.get_or_insert_with(detect_running_processes);
        let verdict =
            evaluate_game_data_write_guard(target, dir, allow_override, list.as_deref().map_err(String::as_str));
        if !verdict.allowed {
            return Err(RpcError::new(verdict.code, verdict.message));
        }
        if !found.overridden {
            found = verdict;
        }
    }
    Ok(found)
}

#[cfg(test)]
#[path = "plugin_save_guard_tests.rs"]
mod tests;
