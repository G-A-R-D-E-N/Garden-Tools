use std::fs;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use serde_json::{json, Value};

use crate::base64;
use crate::rpc::{string_arg, RpcError};

const MAX_LISTED_FILES: usize = 50_000;

pub(crate) fn stage_dropped_file(
    args: &[Value],
    prefix: &str,
    default_name: &str,
    max_bytes: usize,
) -> Result<Value, RpcError> {
    let name = Path::new(string_arg(args, 0))
        .file_name()
        .map(|n| n.to_string_lossy().into_owned())
        .filter(|n| !n.trim().is_empty())
        .unwrap_or_else(|| default_name.to_string());
    let bytes = base64::decode(string_arg(args, 1))
        .map_err(|e| RpcError::new("InvalidBase64", e))?;
    if bytes.len() > max_bytes {
        return Err(RpcError::new(
            "DroppedFileTooLarge",
            format!("Dropped file is larger than {max_bytes} bytes"),
        ));
    }
    let nanos = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or_default();
    let directory = std::env::temp_dir().join(format!(
        "FO4IDE_{prefix}_{nanos}_{}",
        std::process::id()
    ));
    fs::create_dir_all(&directory)
        .map_err(|e| RpcError::new("StageFailed", format!("{}: {e}", directory.display())))?;
    let path = directory.join(name);
    fs::write(&path, bytes)
        .map_err(|e| RpcError::new("StageFailed", format!("{}: {e}", path.display())))?;
    Ok(Value::String(path.to_string_lossy().into_owned()))
}

pub(crate) fn list_folder_files(args: &[Value]) -> Result<Value, RpcError> {
    let folder_raw = string_arg(args, 0).trim();
    let folder = PathBuf::from(folder_raw);
    if folder_raw.is_empty() || !folder.is_dir() {
        return Err(RpcError::new(
            "FolderMissing",
            format!("Folder not found: {folder_raw}"),
        ));
    }
    let root_raw = string_arg(args, 1).trim();
    let base = if !root_raw.is_empty() && Path::new(root_raw).is_dir() {
        PathBuf::from(root_raw)
    } else {
        folder.clone()
    };
    let prefix = relative_prefix(&folder, &base)?;
    let mut files = Vec::new();
    let truncated = collect_files(&folder, &prefix, &mut files)?;
    Ok(json!({
        "folder": folder.to_string_lossy(),
        "files": files,
        "truncated": truncated,
    }))
}

fn relative_prefix(folder: &Path, base: &Path) -> Result<PathBuf, RpcError> {
    let resolve = |p: &Path| {
        fs::canonicalize(p)
            .map_err(|e| RpcError::new("FolderMissing", format!("{}: {e}", p.display())))
    };
    let (folder, base) = (resolve(folder)?, resolve(base)?);
    folder
        .strip_prefix(&base)
        .map(Path::to_path_buf)
        .map_err(|_| RpcError::new("InvalidArguments", "rootDirectory must contain the folder"))
}

fn scan_error(path: &Path, e: std::io::Error) -> RpcError {
    RpcError::new("FolderScanFailed", format!("{}: {e}", path.display()))
}

pub(crate) fn collect_regular_files(folder: &Path, out: &mut Vec<PathBuf>) -> Result<bool, RpcError> {
    let mut pending = vec![folder.to_path_buf()];
    while let Some(dir) = pending.pop() {
        let read = fs::read_dir(&dir).map_err(|e| scan_error(&dir, e))?;
        let mut children = Vec::new();
        for entry in read {
            children.push(entry.map_err(|e| scan_error(&dir, e))?);
        }
        children.sort_by_key(|e| e.file_name());
        for entry in children {
            let kind = entry.file_type().map_err(|e| scan_error(&entry.path(), e))?;
            if kind.is_dir() {
                pending.push(entry.path());
            } else if kind.is_file() {
                if out.len() >= MAX_LISTED_FILES {
                    return Ok(true);
                }
                out.push(entry.path());
            }
        }
    }
    Ok(false)
}

fn collect_files(folder: &Path, prefix: &Path, out: &mut Vec<Value>) -> Result<bool, RpcError> {
    let mut paths = Vec::new();
    let truncated = collect_regular_files(folder, &mut paths)?;
    paths.sort();
    for path in paths {
        let Ok(inside) = path.strip_prefix(folder) else {
            continue;
        };
        let relative = prefix.join(inside);
        let bytes = fs::metadata(&path).map(|m| m.len()).unwrap_or(0);
        out.push(json!({
            "sourcePath": path.to_string_lossy(),
            "relativePath": relative.to_string_lossy().replace('\\', "/"),
            "bytes": bytes,
        }));
    }
    Ok(truncated)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stage_dropped_file_writes_only_the_file_name_component() {
        let args = [json!("../../evil/name.bgsm"), json!(base64::encode(b"abc"))];
        let value = stage_dropped_file(&args, "Test", "dropped.bin", 1024).unwrap();
        let path = PathBuf::from(value.as_str().unwrap());
        assert_eq!(path.file_name().unwrap(), "name.bgsm");
        assert_eq!(fs::read(&path).unwrap(), b"abc");
        fs::remove_dir_all(path.parent().unwrap()).unwrap();
    }

    #[test]
    fn stage_dropped_file_rejects_bad_base64_and_oversize() {
        let bad = [json!("a.bin"), json!("@@@")];
        assert_eq!(stage_dropped_file(&bad, "Test", "d", 10).unwrap_err().kind, "InvalidBase64");
        let big = [json!("a.bin"), json!(base64::encode(&[0u8; 32]))];
        assert_eq!(
            stage_dropped_file(&big, "Test", "d", 8).unwrap_err().kind,
            "DroppedFileTooLarge"
        );
    }

    #[test]
    fn list_folder_files_reports_relative_paths_under_the_root() {
        let dir = tempfile::tempdir().unwrap();
        fs::create_dir_all(dir.path().join("meshes/a")).unwrap();
        fs::write(dir.path().join("meshes/a/x.txt"), b"12345").unwrap();
        fs::write(dir.path().join("top.txt"), b"1").unwrap();
        let args = [json!(dir.path().to_string_lossy()), json!("")];
        let value = list_folder_files(&args).unwrap();
        let rows = value["files"].as_array().unwrap();
        let rels: Vec<&str> = rows.iter().map(|r| r["relativePath"].as_str().unwrap()).collect();
        assert_eq!(rels, ["meshes/a/x.txt", "top.txt"]);
        assert_eq!(rows[0]["bytes"], 5);
        assert_eq!(value["truncated"], false);
        let missing = [json!(dir.path().join("nope").to_string_lossy())];
        assert_eq!(list_folder_files(&missing).unwrap_err().kind, "FolderMissing");
    }

    #[test]
    fn list_folder_files_prefixes_names_with_the_path_below_an_ancestor_root() {
        let dir = tempfile::tempdir().unwrap();
        fs::create_dir_all(dir.path().join("mods")).unwrap();
        fs::write(dir.path().join("mods/a.txt"), b"1").unwrap();
        let args = [json!(dir.path().join("mods").to_string_lossy()), json!(dir.path().to_string_lossy())];
        let value = list_folder_files(&args).unwrap();
        assert_eq!(value["files"][0]["relativePath"], "mods/a.txt");
        let outside = tempfile::tempdir().unwrap();
        let bad = [json!(dir.path().to_string_lossy()), json!(outside.path().to_string_lossy())];
        assert_eq!(list_folder_files(&bad).unwrap_err().kind, "InvalidArguments");
    }
}
