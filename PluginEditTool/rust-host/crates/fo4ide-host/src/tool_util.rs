use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Mutex, MutexGuard, PoisonError};
use std::time::{SystemTime, UNIX_EPOCH};

use serde_json::Value;

use crate::rpc::RpcError;

pub(crate) fn int_arg(args: &[Value], index: usize, default: i64) -> i64 {
    args.get(index).and_then(Value::as_i64).unwrap_or(default)
}

pub(crate) fn json_value_arg(args: &[Value], index: usize) -> Result<Value, RpcError> {
    match args.get(index) {
        Some(Value::String(text)) if text.trim().is_empty() => Ok(Value::Null),
        Some(Value::String(text)) => serde_json::from_str(text)
            .map_err(|e| RpcError::new("InvalidArguments", format!("argument {index} is not valid JSON: {e}"))),
        Some(other) => Ok(other.clone()),
        None => Ok(Value::Null),
    }
}

pub(crate) fn json_array_arg(args: &[Value], index: usize, what: &str) -> Result<Vec<Value>, RpcError> {
    match json_value_arg(args, index)? {
        Value::Array(items) => Ok(items),
        _ => Err(RpcError::new("InvalidArguments", format!("{what} must be a JSON array"))),
    }
}

pub(crate) fn string_list_arg(args: &[Value], index: usize, what: &str) -> Result<Vec<String>, RpcError> {
    json_array_arg(args, index, what)?
        .into_iter()
        .map(|v| match v {
            Value::String(s) => Ok(s),
            _ => Err(RpcError::new("InvalidArguments", format!("{what} must be strings"))),
        })
        .collect()
}

pub(crate) fn is_plain_file_name(name: &str) -> bool {
    !name.is_empty()
        && name != "."
        && name != ".."
        && !name.contains(['/', '\\', ':', '\0'])
}

// Constraint: NTFS reads `:` in a file name as a stream on the file before it.
pub(crate) fn names_stream(path: &Path) -> bool {
    path.file_name().is_some_and(|name| name.to_string_lossy().contains(':'))
}

pub(crate) fn extension_lower(path: &str) -> String {
    Path::new(path)
        .extension()
        .map(|e| e.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default()
}

pub(crate) fn ensure_extension(path: PathBuf, ext: &str) -> PathBuf {
    if extension_lower(&path.to_string_lossy()) == ext.to_ascii_lowercase() {
        return path;
    }
    let mut text = path.into_os_string();
    text.push(format!(".{ext}"));
    PathBuf::from(text)
}

// ponytail: one process-wide lock; it does not serialize writers in other processes.
static PUBLISH_LOCK: Mutex<()> = Mutex::new(());

pub(crate) fn publish_lock() -> MutexGuard<'static, ()> {
    PUBLISH_LOCK.lock().unwrap_or_else(PoisonError::into_inner)
}

pub(crate) fn refuse_link(path: &Path) -> Result<(), RpcError> {
    if fs::symlink_metadata(path).is_ok_and(|m| m.file_type().is_symlink()) {
        return Err(RpcError::new(
            "OutputIsLink",
            format!("{} is a link; refusing to replace it", path.display()),
        ));
    }
    Ok(())
}

pub(crate) fn publish(
    path: &Path,
    bytes: &[u8],
    overwrite: bool,
    exists_kind: &'static str,
) -> Result<(), RpcError> {
    publish_set(&[(path, bytes)], overwrite, exists_kind)
}

pub(crate) fn publish_single(
    path: &Path,
    bytes: &[u8],
    overwrite: bool,
    exists_kind: &'static str,
) -> Result<(), RpcError> {
    static SINGLE_COUNTER: AtomicU64 = AtomicU64::new(0);
    refuse_link(path)?;
    if !overwrite && path.exists() {
        return Err(RpcError::new(
            exists_kind,
            format!("{} already exists", path.display()),
        ));
    }
    let nanos = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or_default();
    let serial = SINGLE_COUNTER.fetch_add(1, Ordering::Relaxed);
    let staged = stage(path, bytes, &format!(".fo4ide-{nanos:x}-{serial}.tmp"))
        .map_err(|e| write_failed(path, e))?;
    let result = {
        let _lock = publish_lock();
        refuse_link(path).and_then(|()| {
            if !overwrite {
                publish_no_overwrite(path, &staged).map_err(|e| {
                    if e.kind() == std::io::ErrorKind::AlreadyExists {
                        RpcError::new(exists_kind, format!("{} already exists", path.display()))
                    } else {
                        write_failed(path, e)
                    }
                })
            } else {
                match fs::symlink_metadata(path) {
                    Ok(meta) if meta.is_dir() => {
                        return Err(write_failed(
                            path,
                            std::io::Error::other("destination is a directory"),
                        ));
                    }
                    Ok(_) => {}
                    Err(e) if e.kind() == std::io::ErrorKind::NotFound => {}
                    Err(e) => return Err(write_failed(path, e)),
                }
                fs::rename(&staged, path).map_err(|e| write_failed(path, e))
            }
        })
    };
    let _ = fs::remove_file(&staged);
    result
}

pub(crate) fn publish_set(
    outputs: &[(impl AsRef<Path>, impl AsRef<[u8]>)],
    overwrite: bool,
    exists_kind: &'static str,
) -> Result<(), RpcError> {
    static STAGE_COUNTER: AtomicU64 = AtomicU64::new(0);
    for (path, _) in outputs {
        refuse_link(path.as_ref())?;
    }
    let nanos = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or_default();
    let mut staged = Vec::with_capacity(outputs.len());
    let result = outputs
        .iter()
        .try_for_each(|(path, bytes)| -> Result<(), RpcError> {
            let path = path.as_ref();
            let serial = STAGE_COUNTER.fetch_add(1, Ordering::Relaxed);
            let file = stage(path, bytes.as_ref(), &format!(".fo4ide-{nanos:x}-{serial}.tmp"))
                .map_err(|e| write_failed(path, e))?;
            staged.push(file);
            Ok(())
        })
        .and_then(|()| commit(outputs, &staged, overwrite, exists_kind));
    for file in &staged {
        let _ = fs::remove_file(file);
    }
    result
}

fn write_failed(path: &Path, e: std::io::Error) -> RpcError {
    RpcError::new("OutputWriteFailed", format!("{}: {e}", path.display()))
}

fn stage(path: &Path, bytes: &[u8], name: &str) -> std::io::Result<PathBuf> {
    if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
        fs::create_dir_all(parent)?;
    }
    let staged = path.with_file_name(name);
    let mut file = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&staged)?;
    if let Err(e) = file.write_all(bytes) {
        drop(file);
        let _ = fs::remove_file(&staged);
        return Err(e);
    }
    Ok(staged)
}

fn commit(
    outputs: &[(impl AsRef<Path>, impl AsRef<[u8]>)],
    staged: &[PathBuf],
    overwrite: bool,
    exists_kind: &'static str,
) -> Result<(), RpcError> {
    let _lock = publish_lock();
    let mut done: Vec<(&Path, Option<PathBuf>)> = Vec::with_capacity(staged.len());
    for ((path, _), staged) in outputs.iter().zip(staged) {
        let path = path.as_ref();
        let step = refuse_link(path).and_then(|()| {
            replace(path, staged, overwrite).map_err(|e| {
                if !overwrite && e.kind() == std::io::ErrorKind::AlreadyExists {
                    RpcError::new(exists_kind, format!("{} already exists", path.display()))
                } else {
                    write_failed(path, e)
                }
            })
        });
        match step {
            Ok(backup) => done.push((path, backup)),
            Err(mut error) => {
                for left in undo(done) {
                    error.message.push_str("; not restored: ");
                    error.message.push_str(&left);
                }
                return Err(error);
            }
        }
    }
    for backup in done.into_iter().filter_map(|(_, backup)| backup) {
        let _ = fs::remove_file(backup);
    }
    Ok(())
}

fn publish_no_overwrite(path: &Path, staged: &Path) -> std::io::Result<()> {
    match fs::hard_link(staged, path) {
        Ok(()) => Ok(()),
        Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => Err(e),
        Err(_) => {
            let mut src = fs::File::open(staged)?;
            let mut dst = fs::OpenOptions::new().write(true).create_new(true).open(path)?;
            if let Err(copy_err) = std::io::copy(&mut src, &mut dst) {
                drop(dst);
                let _ = fs::remove_file(path);
                return Err(copy_err);
            }
            Ok(())
        }
    }
}

fn replace(path: &Path, staged: &Path, overwrite: bool) -> std::io::Result<Option<PathBuf>> {
    if !overwrite {
        return publish_no_overwrite(path, staged).map(|()| None);
    }
    let backup = match fs::symlink_metadata(path) {
        Ok(meta) if meta.is_dir() => {
            return Err(std::io::Error::other("destination is a directory"));
        }
        Ok(_) => {
            let backup = staged.with_extension("bak");
            fs::hard_link(path, &backup).or_else(|_| fs::rename(path, &backup))?;
            Some(backup)
        }
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => None,
        Err(e) => return Err(e),
    };
    if let Err(e) = fs::rename(staged, path) {
        if let Some(backup) = &backup {
            let _ = if path.exists() {
                fs::remove_file(backup)
            } else {
                fs::rename(backup, path)
            };
        }
        return Err(e);
    }
    Ok(backup)
}

fn undo(done: Vec<(&Path, Option<PathBuf>)>) -> Vec<String> {
    done.into_iter()
        .rev()
        .filter_map(|(path, backup)| match backup {
            Some(backup) => fs::rename(&backup, path).err().map(|e| {
                format!("{} (previous bytes are in {}): {e}", path.display(), backup.display())
            }),
            None => fs::remove_file(path)
                .err()
                .map(|e| format!("{} (new file): {e}", path.display())),
        })
        .collect()
}

pub(crate) fn destination_key(path: &Path) -> String {
    let path = std::path::absolute(path).unwrap_or_else(|_| path.to_path_buf());
    let full = path
        .ancestors()
        .find_map(|base| Some(fs::canonicalize(base).ok()?.join(path.strip_prefix(base).ok()?)))
        .unwrap_or_else(|| path.clone());
    let text = full.to_string_lossy().replace('\\', "/");
    if cfg!(windows) { text.to_ascii_lowercase() } else { text }
}

pub(crate) fn same_destination(a: &Path, b: &Path) -> bool {
    destination_key(a) == destination_key(b)
}

// TODO: wire the Browse*/OpenFolder methods to the FileDialogs trait once #2350 merges
pub(crate) fn not_yet_migrated(target: &str, method: &str) -> RpcError {
    RpcError::new(
        "NotYetMigrated",
        format!("{target}.{method} requires Tauri file dialog migration; see MIGRATION.md"),
    )
}

pub(crate) fn display(path: &Path) -> String {
    path.to_string_lossy().into_owned()
}

pub(crate) fn radicle_err(kind: &'static str, error: radicle_ffi::RadicleError) -> RpcError {
    RpcError::new(kind, error.to_string())
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn json_array_arg_accepts_arrays_and_json_text() {
        let args = [json!(["a", "b"]), json!("[\"c\"]"), json!("{}")];
        assert_eq!(string_list_arg(&args, 0, "x").unwrap(), ["a", "b"]);
        assert_eq!(string_list_arg(&args, 1, "x").unwrap(), ["c"]);
        assert_eq!(string_list_arg(&args, 2, "x").unwrap_err().kind, "InvalidArguments");
        assert!(string_list_arg(&[json!([1])], 0, "x").is_err());
    }

    #[test]
    fn plain_file_name_rejects_separators_and_dots() {
        assert!(is_plain_file_name("My Mod.esp"));
        for bad in ["", ".", "..", "a/b", "a\\b", "c:x"] {
            assert!(!is_plain_file_name(bad), "{bad}");
        }
    }

    #[test]
    fn ensure_extension_appends_only_when_missing() {
        assert_eq!(ensure_extension(PathBuf::from("a/b.BA2"), "ba2"), PathBuf::from("a/b.BA2"));
        assert_eq!(ensure_extension(PathBuf::from("a/b"), "ba2"), PathBuf::from("a/b.ba2"));
    }

    #[test]
    fn publish_creates_parents_and_replaces() {
        let dir = tempfile::tempdir().unwrap();
        let target = dir.path().join("x/y.bin");
        publish(&target, b"one", true, "Exists").unwrap();
        publish(&target, b"two", true, "Exists").unwrap();
        assert_eq!(fs::read(&target).unwrap(), b"two");
        assert_eq!(fs::read_dir(target.parent().unwrap()).unwrap().count(), 1);
    }

    #[test]
    fn publish_without_overwrite_keeps_the_first_file() {
        let dir = tempfile::tempdir().unwrap();
        let target = dir.path().join("a.bin");
        publish(&target, b"one", false, "Exists").unwrap();
        assert_eq!(publish(&target, b"two", false, "Exists").unwrap_err().kind, "Exists");
        assert_eq!(fs::read(&target).unwrap(), b"one");
        assert_eq!(fs::read_dir(dir.path()).unwrap().count(), 1);
    }

    #[test]
    fn publish_set_restores_earlier_files_when_a_later_one_fails() {
        let dir = tempfile::tempdir().unwrap();
        let (kept, fresh, blocked) =
            (dir.path().join("a.bin"), dir.path().join("b.bin"), dir.path().join("sub"));
        fs::write(&kept, b"old").unwrap();
        fs::create_dir(&blocked).unwrap();
        let outputs = [(&kept, b"new"), (&fresh, b"new"), (&blocked, b"new")];
        assert_eq!(publish_set(&outputs, true, "Exists").unwrap_err().kind, "OutputWriteFailed");
        assert_eq!(fs::read(&kept).unwrap(), b"old");
        assert!(!fresh.exists());
        assert_eq!(fs::read_dir(dir.path()).unwrap().count(), 2);
    }

    #[test]
    fn failed_copy_fallback_leaves_no_destination() {
        let dir = tempfile::tempdir().unwrap();
        let target = dir.path().join("a.bin");
        assert!(publish_no_overwrite(&target, &dir.path().join("gone.tmp")).is_err());
        assert!(!target.exists());
    }

    #[test]
    fn publish_accepts_the_longest_file_name() {
        let dir = tempfile::tempdir().unwrap();
        let target = dir.path().join("a".repeat(251) + ".bin");
        publish(&target, b"one", false, "Exists").unwrap();
        assert_eq!(fs::read(&target).unwrap(), b"one");
    }

    #[test]
    fn publish_refuses_to_replace_a_link() {
        let dir = tempfile::tempdir().unwrap();
        let (real, link) = (dir.path().join("real.bin"), dir.path().join("link.bin"));
        fs::write(&real, b"old").unwrap();
        #[cfg(windows)]
        let made = std::os::windows::fs::symlink_file(&real, &link);
        #[cfg(unix)]
        let made = std::os::unix::fs::symlink(&real, &link);
        if made.is_err() {
            return;
        }
        assert_eq!(publish(&link, b"new", true, "Exists").unwrap_err().kind, "OutputIsLink");
        assert!(fs::symlink_metadata(&link).unwrap().file_type().is_symlink());
        assert_eq!(fs::read(&real).unwrap(), b"old");
    }

    #[test]
    fn same_destination_resolves_relative_and_absolute_names() {
        let dir = tempfile::tempdir().unwrap();
        let a = dir.path().join("x.ba2");
        fs::write(&a, b"1").unwrap();
        fs::create_dir(dir.path().join("sub")).unwrap();
        assert!(same_destination(&a, &dir.path().join("sub/../x.ba2")));
        assert!(!same_destination(&a, &dir.path().join("y.ba2")));
    }
}
