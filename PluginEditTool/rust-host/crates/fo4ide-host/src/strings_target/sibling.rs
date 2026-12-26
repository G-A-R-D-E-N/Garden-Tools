use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use radicle_ffi::localization::{LocalizationTables, StringCopy, StringSource};
use radicle_ffi::RadicleLibrary;

use crate::rpc::RpcError;
use crate::tool_util::radicle_err;

use super::edit::resolve_complete;
use super::resolve::GameArchives;
pub(super) use super::resolve::{plugin_stem, string_table_filename};
use super::types::{StagedEntry, StagedKey, TempStageDir};

pub(super) fn find_existing_table_path(
    strings_dir: &Path,
    plugin_name: &str,
    language: &str,
    kind: StringSource,
) -> Option<PathBuf> {
    let expected = string_table_filename(plugin_name, language, kind);
    let direct = strings_dir.join(&expected);
    if direct.is_file() {
        return Some(direct);
    }
    let entries = std::fs::read_dir(strings_dir).ok()?;
    for entry in entries.flatten() {
        let name = entry.file_name();
        if name.to_string_lossy().eq_ignore_ascii_case(&expected) && entry.path().is_file() {
            return Some(entry.path());
        }
    }
    None
}

pub(super) fn discover_sibling_languages<'a>(
    strings_dir: &Path,
    plugin_name: &str,
    target_language: &str,
    staged_keys: impl Iterator<Item = (&'a str, &'a str)>,
    session_key: &str,
) -> Result<Vec<String>, RpcError> {
    let prefix = format!("{}_", plugin_stem(plugin_name)).to_ascii_lowercase();
    let mut langs = HashSet::new();

    match std::fs::read_dir(strings_dir) {
        Ok(entries) => {
            for entry_res in entries {
                let entry = entry_res.map_err(|e| {
                    RpcError::new(
                        "SiblingDiscoveryFailed",
                        format!("Failed to read entry in {}: {e}", strings_dir.display()),
                    )
                })?;
                if !entry.path().is_file() {
                    continue;
                }
                let file_name = entry.file_name().to_string_lossy().into_owned();
                let lower = file_name.to_ascii_lowercase();
                let Some(rest) = lower.strip_prefix(&prefix) else {
                    continue;
                };
                let Some((lang, ext)) = rest.rsplit_once('.') else {
                    continue;
                };
                if StringSource::from_kind(ext).is_none() {
                    continue;
                }
                if !lang.is_empty()
                    && lang.chars().all(|c| c.is_ascii_alphabetic())
                    && !lang.eq_ignore_ascii_case(target_language)
                {
                    langs.insert(lang.to_string());
                }
            }
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
        Err(e) => {
            return Err(RpcError::new(
                "SiblingDiscoveryFailed",
                format!("Failed to read Strings directory {}: {e}", strings_dir.display()),
            ));
        }
    }

    for (key, lang) in staged_keys {
        if key == session_key && !lang.eq_ignore_ascii_case(target_language) {
            langs.insert(lang.to_ascii_lowercase());
        }
    }

    let mut sorted: Vec<String> = langs.into_iter().collect();
    sorted.sort();
    Ok(sorted)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(super) struct StringIdRemap {
    pub(super) kind: StringSource,
    pub(super) old_id: u32,
    pub(super) new_id: u32,
}

pub(super) struct PreparedSiblingLanguage {
    pub(super) language: String,
    pub(super) files: Vec<(PathBuf, Vec<u8>)>,
    pub(super) reloaded_stage: Option<LocalizationTables>,
}

pub(super) struct SiblingContext<'a> {
    pub(super) lib: &'a RadicleLibrary,
    pub(super) data_dir: &'a Path,
    pub(super) strings_dir: &'a Path,
    pub(super) archives: &'a GameArchives,
    pub(super) plugin_name: &'a str,
    pub(super) session_key: &'a str,
    pub(super) session_instance: u64,
    pub(super) table_revision: u64,
    pub(super) staged: &'a HashMap<StagedKey, StagedEntry<LocalizationTables>>,
}

fn remap_conflict(translation: &str, id: u32) -> RpcError {
    RpcError::new(
        "SiblingTranslationRemapConflict",
        format!("Sibling language table already contains {translation} translation at string ID {id}"),
    )
}

pub(super) fn remap_tables_in_dir(
    lib: &RadicleLibrary,
    source_strings_dir: &Path,
    dest_strings_dir: &Path,
    plugin_name: &str,
    language: &str,
    remaps: &[StringIdRemap],
) -> Result<Vec<(PathBuf, Vec<u8>)>, RpcError> {
    let mut updated_files = Vec::new();
    for kind in StringSource::ALL {
        let relevant: Vec<(u32, u32)> = remaps
            .iter()
            .filter(|r| r.kind == kind)
            .map(|r| (r.old_id, r.new_id))
            .collect();
        if relevant.is_empty() {
            continue;
        }
        let Some(src_path) = find_existing_table_path(source_strings_dir, plugin_name, language, kind) else {
            continue;
        };
        if std::fs::symlink_metadata(&src_path).is_ok_and(|m| m.file_type().is_symlink()) {
            return Err(RpcError::new(
                "SiblingTranslationRemapFailed",
                format!("Refusing to read symlinked sibling string table {}", src_path.display()),
            ));
        }
        let raw = std::fs::read(&src_path).map_err(|e| {
            RpcError::new(
                "SiblingTranslationRemapFailed",
                format!("Failed to read sibling string table {}: {e}", src_path.display()),
            )
        })?;
        let copied = lib
            .string_table_copy_ids(&raw, kind, &relevant)
            .map_err(|e| radicle_err("StringTablesParseFailed", e))?;
        let bytes = match copied {
            StringCopy::Unchanged => continue,
            StringCopy::Changed(bytes) => bytes,
            StringCopy::UnrelatedText(id) => return Err(remap_conflict("an unrelated", id)),
            StringCopy::DifferentText(id) => return Err(remap_conflict("a different", id)),
        };
        let dest_path = find_existing_table_path(dest_strings_dir, plugin_name, language, kind)
            .unwrap_or_else(|| dest_strings_dir.join(string_table_filename(plugin_name, language, kind)));
        updated_files.push((dest_path, bytes));
    }
    Ok(updated_files)
}

// Constraint: reads loose and archived tables, writes loose; an archived table left alone would keep the old ID.
fn remap_effective_tables(
    ctx: &SiblingContext<'_>,
    language: &str,
    remaps: &[StringIdRemap],
) -> Result<Vec<(PathBuf, Vec<u8>)>, RpcError> {
    let source = resolve_complete(ctx.lib, ctx.data_dir, ctx.plugin_name, language, ctx.archives)?;
    // Constraint: staging copies loose files, which would follow a symlink.
    for remap in remaps {
        let Some(path) = source.loose_sources.get(remap.kind.kind()) else { continue };
        if std::fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_symlink()) {
            return Err(RpcError::new(
                "SiblingTranslationRemapFailed",
                format!("Refusing to read symlinked sibling string table {path}"),
            ));
        }
    }
    remap_tables_in_dir(ctx.lib, &source.effective_dir, ctx.strings_dir, ctx.plugin_name, language, remaps)
}

fn prepare_staged_sibling(
    ctx: &SiblingContext<'_>,
    entry: &StagedEntry<LocalizationTables>,
    sibling_lang: &str,
    remaps: &[StringIdRemap],
) -> Result<Option<PreparedSiblingLanguage>, RpcError> {
    let disk_files = remap_effective_tables(ctx, sibling_lang, remaps)?;
    let temp = TempStageDir::create()?;
    entry
        .tables
        .write(&temp.0, ctx.plugin_name, sibling_lang)
        .map_err(|e| radicle_err("SiblingTranslationRemapFailed", e))?;
    let temp_strings = temp.0.join("Strings");
    let stage_files = remap_tables_in_dir(
        ctx.lib,
        &temp_strings,
        &temp_strings,
        ctx.plugin_name,
        sibling_lang,
        remaps,
    )?;
    if disk_files.is_empty() && stage_files.is_empty() {
        return Ok(None);
    }
    let reloaded_stage = if stage_files.is_empty() {
        None
    } else {
        for (temp_path, bytes) in &stage_files {
            std::fs::write(temp_path, bytes).map_err(|e| {
                RpcError::new(
                    "SiblingTranslationRemapFailed",
                    format!("Failed to stage remapped sibling table: {e}"),
                )
            })?;
        }
        Some(
            ctx.lib
                .localization_tables_load(&temp.0, ctx.plugin_name, sibling_lang)
                .map_err(|e| radicle_err("SiblingTranslationRemapFailed", e))?,
        )
    };
    Ok(Some(PreparedSiblingLanguage {
        language: sibling_lang.to_string(),
        files: disk_files,
        reloaded_stage,
    }))
}

fn prepare_disk_sibling(
    ctx: &SiblingContext<'_>,
    sibling_lang: &str,
    remaps: &[StringIdRemap],
) -> Result<Option<PreparedSiblingLanguage>, RpcError> {
    let files = remap_effective_tables(ctx, sibling_lang, remaps)?;
    if files.is_empty() {
        return Ok(None);
    }
    Ok(Some(PreparedSiblingLanguage {
        language: sibling_lang.to_string(),
        files,
        reloaded_stage: None,
    }))
}

pub(super) fn prepare_sibling_language_updates(
    ctx: &SiblingContext<'_>,
    sibling_languages: &[String],
    remaps: &[StringIdRemap],
) -> Result<Vec<PreparedSiblingLanguage>, RpcError> {
    if remaps.is_empty() || sibling_languages.is_empty() {
        return Ok(Vec::new());
    }
    let mut prepared = Vec::new();
    for sibling_lang in sibling_languages {
        let staged_key = (ctx.session_key.to_string(), sibling_lang.clone());
        let next = match ctx.staged.get(&staged_key) {
            Some(entry)
                if entry.session_instance == ctx.session_instance
                    && (!entry.saved || entry.table_revision == ctx.table_revision) =>
            {
                prepare_staged_sibling(ctx, entry, sibling_lang, remaps)?
            }
            Some(entry) if !entry.saved => {
                return Err(RpcError::new(
                    "StagedStringsSessionConflict",
                    format!(
                        "Unsaved staged string tables for sibling language '{sibling_lang}' remain from a previous session; save or discard them first"
                    ),
                ));
            }
            _ => prepare_disk_sibling(ctx, sibling_lang, remaps)?,
        };
        if let Some(update) = next {
            prepared.push(update);
        }
    }
    Ok(prepared)
}
