use std::collections::{HashMap, HashSet};
use std::ffi::OsStr;
use std::path::{Path, PathBuf};

use radicle_ffi::localization::{LocalizationTables, StringSource};
use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::{json, Value};

use crate::rpc::RpcError;
use crate::tool_util::radicle_err;

use super::sibling::{
    find_existing_table_path, prepare_sibling_language_updates, string_table_filename, PreparedSiblingLanguage,
    SiblingContext, StringIdRemap,
};
use super::resolve::GameArchives;
use super::types::{RecordStringEdit, StagedEntry, StagedKey, TableFileDelta, TempStageDir};

pub(super) fn clone_localization_tables(
    lib: &RadicleLibrary,
    tables: &LocalizationTables,
    plugin_name: &str,
    language: &str,
) -> Result<LocalizationTables, RpcError> {
    let temp = TempStageDir::create()?;
    tables
        .write(&temp.0, plugin_name, language)
        .map_err(|e| radicle_err("StringTablesSnapshotFailed", e))?;
    lib.localization_tables_load(&temp.0, plugin_name, language)
        .map_err(|e| radicle_err("StringTablesSnapshotFailed", e))
}

pub(super) struct FileBackup {
    pub(super) path: PathBuf,
    pub(super) previous: Option<Vec<u8>>,
    pub(super) permissions: Option<std::fs::Permissions>,
}

pub(super) fn capture_file_backups(paths: &[PathBuf]) -> Result<Vec<FileBackup>, RpcError> {
    let mut seen = HashSet::new();
    let mut backups = Vec::new();
    for path in paths {
        if !seen.insert(path.clone()) {
            continue;
        }
        let (previous, permissions) = if path.is_file() {
            let bytes = std::fs::read(path).map_err(|e| {
                RpcError::new(
                    "SaveStringTablesFailed",
                    format!("Failed to back up {}: {e}", path.display()),
                )
            })?;
            let perms = std::fs::metadata(path).ok().map(|m| m.permissions());
            (Some(bytes), perms)
        } else {
            (None, None)
        };
        backups.push(FileBackup {
            path: path.clone(),
            previous,
            permissions,
        });
    }
    Ok(backups)
}

fn replace_file_atomically(
    path: &Path,
    bytes: &[u8],
    permissions: Option<&std::fs::Permissions>,
    idx: usize,
) -> Result<(), String> {
    let parent = path.parent().unwrap_or_else(|| Path::new("."));
    let name = path.file_name().and_then(OsStr::to_str).unwrap_or("table");
    let tmp = parent.join(format!(".{name}.rollback-{}-{idx}.tmp", std::process::id()));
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

/// Restores only files whose on-disk state actually changed during the failed save,
/// replacing read-only files atomically and reporting any restoration failures.
pub(super) fn restore_file_backups(backups: &[FileBackup]) -> Result<(), String> {
    let mut errors = Vec::new();
    for (idx, backup) in backups.iter().enumerate() {
        match &backup.previous {
            Some(bytes) => {
                let unchanged = std::fs::read(&backup.path)
                    .map(|current| current == *bytes)
                    .unwrap_or(false);
                if !unchanged {
                    if let Err(e) = replace_file_atomically(
                        &backup.path,
                        bytes,
                        backup.permissions.as_ref(),
                        idx,
                    ) {
                        errors.push(e);
                    }
                }
            }
            None => {
                if backup.path.exists() {
                    if let Err(e) = std::fs::remove_file(&backup.path) {
                        errors.push(format!("remove {}: {e}", backup.path.display()));
                    }
                }
            }
        }
    }
    if errors.is_empty() {
        Ok(())
    } else {
        Err(errors.join("; "))
    }
}

pub(super) fn ensure_canonical_table_paths(
    strings_dir: &Path,
    plugin_name: &str,
    language: &str,
) -> Result<(), RpcError> {
    for kind in StringSource::ALL {
        let canonical = string_table_filename(plugin_name, language, kind);
        if let Some(existing) = find_existing_table_path(strings_dir, plugin_name, language, kind) {
            if existing.file_name() != Some(OsStr::new(&canonical)) {
                return Err(RpcError::new(
                    "StringTableCaseMismatch",
                    format!(
                        "Existing string table {} differs in case from canonical filename {canonical}",
                        existing.display()
                    ),
                ));
            }
        }
    }
    Ok(())
}

pub(super) struct EditWriteContext<'a> {
    pub(super) lib: &'a RadicleLibrary,
    pub(super) dir: &'a Path,
    pub(super) plugin_name: &'a str,
    pub(super) language: &'a str,
    pub(super) session_key: &'a str,
    pub(super) session_instance: u64,
    pub(super) table_revision: u64,
    pub(super) sibling_languages: &'a [String],
    pub(super) staged: &'a HashMap<StagedKey, StagedEntry<LocalizationTables>>,
    pub(super) archives: &'a GameArchives,
    /// False when no table of any kind was found for this language.
    pub(super) tables_found: bool,
}

// An unreadable record reports no ID, which refuses an updated edit's remap.
fn localized_string_id(plugin: &PluginHandle, edit: &RecordStringEdit) -> Option<(u32, StringSource)> {
    let id = plugin.localized_string_id(&edit.record_plugin, edit.local_id, &edit.subrecord, edit.index);
    id.ok().flatten()
}

fn collect_remaps(
    plugin: &PluginHandle,
    edits: &[RecordStringEdit],
    updated_indices: &[usize],
    before_info: &[Option<(u32, StringSource)>],
) -> Result<Vec<StringIdRemap>, RpcError> {
    let mut remaps = Vec::new();
    for &idx in updated_indices {
        let (old_id, kind) = before_info.get(idx).copied().flatten().ok_or_else(|| {
            RpcError::new(
                "SiblingTranslationRemapFailed",
                format!("Unable to read pre-edit string ID for {}:{}", edits[idx].record_plugin, edits[idx].subrecord),
            )
        })?;
        let (new_id, _) = localized_string_id(plugin, &edits[idx]).ok_or_else(|| {
            RpcError::new(
                "SiblingTranslationRemapFailed",
                format!("Unable to read post-edit string ID for {}:{}", edits[idx].record_plugin, edits[idx].subrecord),
            )
        })?;
        if new_id != 0 && old_id != new_id {
            remaps.push(StringIdRemap { kind, old_id, new_id });
        }
    }
    Ok(remaps)
}

pub(super) fn table_paths(strings_dir: &Path, plugin_name: &str, language: &str) -> Vec<PathBuf> {
    StringSource::ALL
        .iter()
        .map(|&kind| strings_dir.join(string_table_filename(plugin_name, language, kind)))
        .collect()
}

// Constraint: `backups` lists the target's files first, in StringSource::ALL order. A staged target gets an
// Undo copy only of bytes its stage never read, so Undo cannot rewind the tables a localized plugin needs.
// A stage that overwrote outside tables records every change, keeping the chain back to those bytes.
fn table_deltas(backups: &[FileBackup], stage: Option<&StagedEntry<LocalizationTables>>) -> Vec<TableFileDelta> {
    backups
        .iter()
        .enumerate()
        .filter(|(index, b)| match stage {
            Some(stage) if *index < StringSource::ALL.len() => b.previous.is_some() && !stage.has_read(*index, &b.previous),
            _ => true,
        })
        .filter_map(|(_, b)| {
            let after = if b.path.is_file() {
                std::fs::read(&b.path).ok()
            } else {
                None
            };
            (b.previous != after).then(|| TableFileDelta {
                path: b.path.clone(),
                before: b.previous.clone(),
                after,
                permissions: b.permissions.clone(),
                unrecorded: false,
            })
        })
        .collect()
}

fn fail_with_rollback(mut msg: String, backups: &[FileBackup]) -> RpcError {
    if let Err(rb) = restore_file_backups(backups) {
        msg = format!("{msg} (rollback failed: {rb})");
    }
    RpcError::new("SaveStringTablesFailed", msg)
}

fn write_sibling_file(
    strings_dir: &Path,
    path: &Path,
    bytes: &[u8],
    backups: &[FileBackup],
) -> Result<(), RpcError> {
    let valid_parent = path.parent() == Some(strings_dir)
        && path.file_name().is_some()
        && !path
            .components()
            .any(|c| matches!(c, std::path::Component::ParentDir));
    if !valid_parent {
        return Err(fail_with_rollback(
            format!("Refusing to write sibling string table outside Strings directory: {}", path.display()),
            backups,
        ));
    }
    let is_symlink = std::fs::symlink_metadata(path)
        .map(|m| m.file_type().is_symlink())
        .unwrap_or(false);
    if is_symlink {
        return Err(fail_with_rollback(
            format!("Refusing to write symlinked sibling string table {}", path.display()),
            backups,
        ));
    }
    std::fs::write(path, bytes).map_err(|e| {
        fail_with_rollback(
            format!("Failed to write sibling string table {}: {e}", path.display()),
            backups,
        )
    })
}

fn write_tables_with_rollback(
    ctx: &EditWriteContext<'_>,
    tables: &LocalizationTables,
    sibling_updates: &[PreparedSiblingLanguage],
    backups: &[FileBackup],
) -> Result<(), RpcError> {
    if let Err(mut err) = tables
        .write(ctx.dir, ctx.plugin_name, ctx.language)
        .map_err(|e| radicle_err("SaveStringTablesFailed", e))
    {
        if let Err(rb) = restore_file_backups(backups) {
            err.message = format!("{} (rollback failed: {rb})", err.message);
        }
        return Err(err);
    }
    let strings_dir = ctx.dir.join("Strings");
    for update in sibling_updates {
        for (path, bytes) in &update.files {
            write_sibling_file(&strings_dir, path, bytes, backups)?;
        }
    }
    Ok(())
}

// With no tables, only a plugin whose records hold no string ID has nothing to lose.
fn refuse_missing_tables(
    ctx: &EditWriteContext<'_>,
    plugin: &PluginHandle,
    plugin_bytes: &[u8],
) -> Result<(), RpcError> {
    if ctx.tables_found || !plugin.is_localized().map_err(|e| radicle_err("ApplyStringEditsFailed", e))? {
        return Ok(());
    }
    let temp = TempStageDir::create()?;
    let path = temp.0.join(ctx.plugin_name);
    std::fs::write(&path, plugin_bytes).map_err(|e| {
        RpcError::new("ApplyStringEditsFailed", format!("Failed to stage {} for inspection: {e}", ctx.plugin_name))
    })?;
    let mut probe = ctx.lib.read_plugin(&path).map_err(|e| radicle_err("ApplyStringEditsFailed", e))?;
    let mut empty = ctx.lib.localization_tables_create().map_err(|e| radicle_err("ApplyStringEditsFailed", e))?;
    // Delocalizing with empty tables converts only when every string ID is zero.
    if probe.delocalize(&mut empty).is_ok_and(|outcome| outcome.status == "converted") {
        return Ok(());
    }
    Err(RpcError::new(
        "StringTablesNotFound",
        format!(
            "{} is localized but has no {} string tables, loose or in an archive; refusing to edit from empty tables",
            ctx.plugin_name, ctx.language
        ),
    ))
}

pub(super) fn apply_localized_edits_on_plugin(
    plugin: &mut PluginHandle,
    ctx: &EditWriteContext<'_>,
    edits: &[RecordStringEdit],
    tables: &mut LocalizationTables,
) -> Result<((Vec<Value>, Vec<PreparedSiblingLanguage>, Vec<FileBackup>, Vec<TableFileDelta>), bool), RpcError> {
    let strings_dir = ctx.dir.join("Strings");
    let before_bytes = plugin
        .write_bytes()
        .map_err(|e| radicle_err("ApplyStringEditsFailed", e))?;
    refuse_missing_tables(ctx, plugin, &before_bytes)?;
    let before_info = if ctx.sibling_languages.is_empty() {
        Vec::new()
    } else {
        edits.iter().map(|edit| localized_string_id(plugin, edit)).collect()
    };

    let mut results = Vec::with_capacity(edits.len());
    let mut updated_indices = Vec::new();
    for (idx, edit) in edits.iter().enumerate() {
        let status = plugin
            .set_localized_string(
                &edit.record_plugin,
                edit.local_id,
                &edit.subrecord,
                edit.index,
                &edit.text,
                tables,
            )
            .map_err(|e| RpcError::new("ApplyStringEditsFailed", e.to_string()))?;
        if status == "updated" {
            updated_indices.push(idx);
        }
        results.push(json!({
            "recordPlugin": edit.record_plugin,
            "localId": edit.local_id,
            "subrecord": edit.subrecord,
            "index": edit.index,
            "status": status,
        }));
    }

    let after_bytes = plugin
        .write_bytes()
        .map_err(|e| radicle_err("ApplyStringEditsFailed", e))?;
    let plugin_changed = before_bytes != after_bytes;
    let tables_changed = !updated_indices.is_empty();
    let any_changed = plugin_changed || tables_changed;

    let sibling_updates = if !updated_indices.is_empty() && !ctx.sibling_languages.is_empty() {
        let remaps = collect_remaps(plugin, edits, &updated_indices, &before_info)?;
        let sibling_ctx = SiblingContext {
            lib: ctx.lib,
            data_dir: ctx.dir,
            strings_dir: &strings_dir,
            archives: ctx.archives,
            plugin_name: ctx.plugin_name,
            session_key: ctx.session_key,
            session_instance: ctx.session_instance,
            table_revision: ctx.table_revision,
            staged: ctx.staged,
        };
        prepare_sibling_language_updates(&sibling_ctx, ctx.sibling_languages, &remaps)?
    } else {
        Vec::new()
    };

    let mut backup_paths = table_paths(&strings_dir, ctx.plugin_name, ctx.language);
    backup_paths.extend(sibling_updates.iter().flat_map(|update| update.files.iter().map(|(path, _)| path.clone())));
    let backups = capture_file_backups(&backup_paths)?;
    // Constraint: a no-op writes no loose copy of archived tables; a staged target is still written, as it becomes saved.
    let stage = ctx.staged.get(&(ctx.session_key.to_string(), ctx.language.to_string()));
    if any_changed || stage.is_some() {
        write_tables_with_rollback(ctx, tables, &sibling_updates, &backups)?;
    }

    let deltas = if tables_changed || stage.is_some() { table_deltas(&backups, stage.filter(|s| !s.overwrote_outside)) } else { Vec::new() };
    // Constraint: deltas attach to the newest history entry, so any delta must record one.
    let record = any_changed || !deltas.is_empty();

    Ok(((results, sibling_updates, backups, deltas), record))
}
