use std::fs;
use std::path::{Path, PathBuf};

use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::folder_files::collect_regular_files;
use crate::rpc::RpcError;
use crate::tool_util::{display, radicle_err};

pub(crate) const MAX_IMAGE_BYTES: u64 = 384 * 1024 * 1024;
pub(crate) const MAX_BATCH_FILES: usize = 2_000;

pub(crate) struct Source {
    pub(crate) input: PathBuf,
    pub(crate) relative: PathBuf,
}

pub(crate) struct Sources {
    pub(crate) files: Vec<Source>,
    pub(crate) failed: Vec<Value>,
}

pub(crate) fn image_extension(path: &Path) -> Option<&'static str> {
    let extension = path.extension()?.to_str()?;
    ["dds", "png"].into_iter().find(|known| extension.eq_ignore_ascii_case(known))
}

fn read_image(path: &Path) -> Result<Vec<u8>, RpcError> {
    let failed = |e: std::io::Error| RpcError::new("SourceReadFailed", format!("{}: {e}", display(path)));
    if fs::metadata(path).map_err(failed)?.len() > MAX_IMAGE_BYTES {
        return Err(RpcError::new("SourceTooLarge", format!("{} is too large", display(path))));
    }
    fs::read(path).map_err(failed)
}

pub(crate) fn read_source(lib: &RadicleLibrary, archive: Option<&Path>, input: &Path) -> Result<Vec<u8>, RpcError> {
    match archive {
        None => read_image(input),
        Some(archive) => lib
            .ba2_extract_bytes_bounded(archive, &input.to_string_lossy(), MAX_IMAGE_BYTES)
            .map_err(|e| radicle_err("SourceReadFailed", e)),
    }
}

fn too_many(kind: &str) -> RpcError {
    RpcError::new(
        "FolderTooLarge",
        format!("More than {MAX_BATCH_FILES} images; choose a smaller {kind}"),
    )
}

pub(crate) fn image_files(folder: &Path, recurse: bool) -> Result<Vec<PathBuf>, RpcError> {
    let mut files = Vec::new();
    let truncated = if recurse {
        collect_regular_files(folder, &mut files)?
    } else {
        let failed = |e: std::io::Error| RpcError::new("FolderScanFailed", format!("{}: {e}", display(folder)));
        for entry in fs::read_dir(folder).map_err(failed)? {
            let entry = entry.map_err(failed)?;
            if entry.file_type().map_err(failed)?.is_file() {
                files.push(entry.path());
            }
        }
        false
    };
    files.retain(|path| image_extension(path).is_some());
    files.sort();
    if truncated || files.len() > MAX_BATCH_FILES {
        return Err(too_many("folder"));
    }
    Ok(files)
}

fn under_prefix(entry: &str, prefix: &str) -> Option<String> {
    let entry = entry.replace('\\', "/");
    let prefix = prefix.replace('\\', "/");
    let prefix = prefix.trim_matches('/');
    if prefix.is_empty() {
        return Some(entry);
    }
    if entry.eq_ignore_ascii_case(prefix) {
        return entry.rsplit('/').next().map(str::to_string);
    }
    let rest = entry.get(prefix.len()..)?.strip_prefix('/')?;
    entry.get(..prefix.len())?.eq_ignore_ascii_case(prefix).then(|| rest.to_string())
}

fn archive_entries(lib: &RadicleLibrary, archive: &Path, query: Option<&str>) -> Result<Vec<String>, RpcError> {
    if !archive.is_file() {
        return Err(RpcError::new("SourceReadFailed", format!("Archive not found: {}", display(archive))));
    }
    let summary = lib
        .ba2_list_entries(archive, query, usize::MAX)
        .map_err(|e| radicle_err("SourceReadFailed", e))?;
    let mut entries: Vec<String> = summary
        .entries
        .into_iter()
        .map(|entry| entry.path)
        .filter(|path| image_extension(Path::new(path)).is_some())
        .collect();
    entries.sort();
    Ok(entries)
}

pub(crate) fn list_archive(lib: &RadicleLibrary, archive: &Path, query: Option<&str>) -> Result<Value, RpcError> {
    let mut entries = archive_entries(lib, archive, query)?;
    let truncated = entries.len() > MAX_BATCH_FILES;
    entries.truncate(MAX_BATCH_FILES);
    Ok(json!({"entries": entries, "truncated": truncated}))
}

pub(crate) fn archive_sources(
    lib: &RadicleLibrary,
    archive: &Path,
    prefix: &str,
    recurse: bool,
) -> Result<Sources, RpcError> {
    let mut sources = Sources { files: Vec::new(), failed: Vec::new() };
    for entry in archive_entries(lib, archive, None)? {
        let Some(relative) = under_prefix(&entry, prefix) else {
            continue;
        };
        if !recurse && relative.contains('/') {
            continue;
        }
        match lib.ba2_sanitize_relative_path(&relative) {
            Ok(safe) => sources.files.push(Source {
                input: PathBuf::from(entry),
                relative: safe.split('\\').collect(),
            }),
            Err(error) => sources.failed.push(json!({"input": entry, "error": error.to_string()})),
        }
        if sources.files.len() > MAX_BATCH_FILES {
            return Err(too_many("archive folder"));
        }
    }
    Ok(sources)
}

pub(crate) fn folder_sources(folder: &Path, recurse: bool) -> Result<Sources, RpcError> {
    if !folder.is_dir() {
        return Err(RpcError::new("FolderMissing", format!("Folder not found: {}", display(folder))));
    }
    let files = image_files(folder, recurse)?
        .into_iter()
        .map(|input| Source {
            relative: input.strip_prefix(folder).unwrap_or(&input).to_path_buf(),
            input,
        })
        .collect();
    Ok(Sources { files, failed: Vec::new() })
}

#[cfg(test)]
mod tests {
    use super::*;

    // Detects: an archive folder filter that leaks sibling folders sharing a prefix, or loses case-insensitive matches.
    #[test]
    fn archive_prefixes_match_whole_folders() {
        assert_eq!(under_prefix("Textures\\Armor\\a.dds", "textures/armor").as_deref(), Some("a.dds"));
        assert_eq!(under_prefix("Textures\\ArmorOld\\a.dds", "Textures\\Armor"), None);
        assert_eq!(under_prefix("Textures\\Armor\\a.dds", "Textures\\Armor\\a.dds").as_deref(), Some("a.dds"));
        assert_eq!(under_prefix("Textures\\Armor\\a.dds", "").as_deref(), Some("Textures/Armor/a.dds"));
    }
}
