use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::file_guard::{temp_scratch_dir, FileGuard, MAX_READ_BYTES};
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::write_guard::{is_path_inside_directory, is_path_writable_under};

pub(crate) fn require_radicle(runtime: &RadicleRuntime) -> Result<&RadicleLibrary, RpcError> {
    runtime.library.as_ref().ok_or_else(|| {
        RpcError::new(
            "RadicleUnavailable",
            "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
        )
    })
}

pub(crate) fn radicle_error(kind: &str, err: RadicleError) -> RpcError {
    RpcError::new(kind, err.to_string())
}

pub(crate) fn not_yet_migrated(what: &str) -> RpcError {
    RpcError::new(
        "NotYetMigrated",
        format!("{what} is not available in the Rust host yet"),
    )
}

pub(crate) fn text_value(value: &Value) -> Value {
    Value::String(value.to_string())
}

pub(crate) fn json_text(result: Result<Value, RpcError>) -> Result<Value, RpcError> {
    match result {
        Ok(value) => Ok(text_value(&value)),
        Err(err) => Ok(text_value(&json!({ "error": err.message, "type": err.kind }))),
    }
}

pub(crate) fn radicle_json(reply: Result<String, RadicleError>, kind: &str) -> Result<Value, RpcError> {
    let text = reply.map_err(|e| radicle_error(kind, e))?;
    serde_json::from_str(&text).map_err(|e| RpcError::new(kind, e.to_string()))
}

pub(crate) fn block_arg(args: &[Value], index: usize, label: &str) -> Result<u32, RpcError> {
    whole_number(args.get(index), label, "BlockIndexMissing")
}

pub(crate) fn whole_number(value: Option<&Value>, label: &str, kind: &str) -> Result<u32, RpcError> {
    value
        .and_then(Value::as_u64)
        .and_then(|n| u32::try_from(n).ok())
        .ok_or_else(|| RpcError::new(kind, format!("{label} must be a whole number, zero or more")))
}

pub(crate) fn finite_f64(args: &[Value], index: usize, fallback: f64) -> f64 {
    args.get(index)
        .and_then(Value::as_f64)
        .filter(|n| n.is_finite())
        .unwrap_or(fallback)
}

pub(crate) fn json_arg(args: &[Value], index: usize, label: &str) -> Result<Value, RpcError> {
    match args.get(index) {
        Some(Value::String(text)) => serde_json::from_str(text)
            .map_err(|e| RpcError::new("InvalidArgument", format!("{label} is not valid JSON: {e}"))),
        Some(Value::Null) | None => Err(RpcError::new("InvalidArgument", format!("{label} is required"))),
        Some(other) => Ok(other.clone()),
    }
}

impl FileGuard {
    pub(crate) fn validate_read_file(&self, raw: &str) -> Result<PathBuf, RpcError> {
        let path = self.validate_read_path(raw)?;
        let meta = fs::metadata(&path)
            .map_err(|_| RpcError::new("FileNotFound", format!("{} not found", path.display())))?;
        if !meta.is_file() {
            return Err(RpcError::new("FileNotFound", format!("{} is not a file", path.display())));
        }
        if meta.len() > MAX_READ_BYTES {
            return Err(RpcError::new(
                "FileTooLarge",
                format!("{} exceeds maximum size of {} MB", path.display(), MAX_READ_BYTES / (1024 * 1024)),
            ));
        }
        Ok(path)
    }

    pub(crate) fn read_input(&self, raw: &str) -> Result<(PathBuf, Vec<u8>), RpcError> {
        let path = self.validate_read_file(raw)?;
        let bytes = crate::file_guard::read_bounded_file(&path)?;
        Ok((path, bytes))
    }

    pub(crate) fn prepare_output(
        &self,
        raw: &str,
        input: Option<&Path>,
        overwrite: bool,
    ) -> Result<PathBuf, RpcError> {
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            return Err(RpcError::new("OutputRequired", "An explicit output path is required"));
        }
        let candidate = PathBuf::from(trimmed);
        let mut roots = self.write_roots();
        roots.extend(temp_scratch_dir());
        if !roots.iter().any(|root| is_path_writable_under(&candidate, root)) {
            return Err(RpcError::new(
                "OutputDirNotAllowed",
                format!(
                    "Refusing to write {} outside configured workspace/output roots",
                    candidate.display()
                ),
            ));
        }
        if candidate.is_dir() {
            return Err(RpcError::new(
                "InvalidArguments",
                format!("{} is a directory", candidate.display()),
            ));
        }
        let same_as_input = input.is_some_and(|input| {
            (is_path_inside_directory(&candidate, input) && is_path_inside_directory(input, &candidate))
                || matches!((fs::canonicalize(&candidate), fs::canonicalize(input)), (Ok(a), Ok(b)) if a == b)
        });
        if (candidate.exists() || same_as_input) && !overwrite {
            return Err(RpcError::new(
                "OutputExists",
                format!(
                    "Refusing to replace {} without overwrite",
                    candidate.display()
                ),
            ));
        }
        if let Some(input) = input {
            refuse_backup_over(&candidate, &[input])?;
        }
        self.check_write_guard(&candidate, false)?;
        Ok(candidate)
    }

    /// `overwrite` must be the same flag given to `prepare_output`; it is re-enforced at commit
    /// time because a file can appear after the early check.
    pub(crate) fn write_output(&self, path: &Path, bytes: &[u8], overwrite: bool) -> Result<(), RpcError> {
        let io_err = |what: &str, e: std::io::Error| {
            RpcError::new("WriteFailed", format!("Could not {what} {}: {e}", path.display()))
        };
        if let Some(parent) = path.parent().filter(|p| !p.as_os_str().is_empty()) {
            fs::create_dir_all(parent).map_err(|e| io_err("create directory for", e))?;
        }
        // Unique per call and per process, created exclusively, so concurrent writes of `a.nif` and
        // `a.ssf` (same stem) or a leftover temp file can never share or clobber a staging file.
        static STAGING_SEQ: AtomicU64 = AtomicU64::new(0);
        let seq = STAGING_SEQ.fetch_add(1, Ordering::Relaxed);
        let mut name = path.file_name().map(|n| n.to_os_string()).unwrap_or_default();
        name.push(format!(".{}-{seq}.fo4ide-tmp", std::process::id()));
        let staging = path.with_file_name(name);
        let staged = fs::OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&staging)
            .and_then(|mut f| f.write_all(bytes));
        if let Err(e) = staged {
            let _ = fs::remove_file(&staging);
            return Err(io_err("write", e));
        }
        if !overwrite {
            // hard_link fails atomically if `path` exists, so it never replaces a file created
            // after prepare_output ran.
            match fs::hard_link(&staging, path) {
                Ok(()) => {
                    let _ = fs::remove_file(&staging);
                    return Ok(());
                }
                Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {
                    let _ = fs::remove_file(&staging);
                    return Err(RpcError::new(
                        "OutputExists",
                        format!("Refusing to replace {} without overwrite", path.display()),
                    ));
                }
                // Filesystem without hard links: fall back to a last-moment existence check.
                Err(_) if path.exists() => {
                    let _ = fs::remove_file(&staging);
                    return Err(RpcError::new(
                        "OutputExists",
                        format!("Refusing to replace {} without overwrite", path.display()),
                    ));
                }
                Err(_) => {}
            }
        }
        if path.exists() {
            if let Err(e) = back_up(path, path, &staging) {
                let _ = fs::remove_file(&staging);
                return Err(io_err("back up", e));
            }
        }
        fs::rename(&staging, path).map_err(|e| {
            let _ = fs::remove_file(&staging);
            io_err("replace", e)
        })
    }
}

// Constraint: `back_up` renames onto the `<out>.bak1` directory entry, so no input of the same save may be that entry.
fn entry_identity(path: &Path) -> Option<(PathBuf, std::ffi::OsString)> {
    let name = path.file_name()?.to_os_string();
    let parent = match path.parent() {
        Some(dir) if !dir.as_os_str().is_empty() => dir,
        _ => Path::new("."),
    };
    Some((fs::canonicalize(parent).ok()?, name))
}

fn same_entry_name(a: &std::ffi::OsStr, b: &std::ffi::OsStr) -> bool {
    #[cfg(windows)]
    {
        a.to_string_lossy().eq_ignore_ascii_case(&b.to_string_lossy())
    }
    #[cfg(not(windows))]
    {
        a == b
    }
}

fn same_entry(a: &(PathBuf, std::ffi::OsString), b: &(PathBuf, std::ffi::OsString)) -> bool {
    a.0 == b.0 && same_entry_name(&a.1, &b.1)
}

pub(crate) fn refuse_backup_over(out: &Path, inputs: &[&Path]) -> Result<(), RpcError> {
    let mut last = out.as_os_str().to_os_string();
    last.push(".bak1");
    let last_path = PathBuf::from(last);
    if last_path.symlink_metadata().is_err() || !out.exists() {
        return Ok(());
    }
    let Some(last) = entry_identity(&last_path) else {
        return Ok(());
    };
    let hits_backup = |input: &Path| {
        if entry_identity(input).is_some_and(|entry| same_entry(&entry, &last)) {
            return true;
        }
        fs::canonicalize(input)
            .ok()
            .and_then(|resolved| entry_identity(&resolved))
            .is_some_and(|entry| same_entry(&entry, &last))
    };
    match inputs.iter().find(|input| hits_backup(input)) {
        Some(input) => Err(RpcError::new(
            "OutputIsInput",
            format!(
                "Refusing to save {}: its backup would replace the input file {}; nothing was written",
                out.display(),
                input.display()
            ),
        )),
        None => Ok(()),
    }
}

/// Constraint: `<name>.bak` keeps the first version ever replaced, `<name>.bak1` the one replaced last.
pub(crate) fn back_up(content: &Path, path: &Path, staging: &Path) -> std::io::Result<()> {
    let sibling = |base: &Path, suffix: &str| {
        let mut name = base.as_os_str().to_os_string();
        name.push(suffix);
        PathBuf::from(name)
    };
    let copy = sibling(staging, "-bak");
    // Constraint: fs::copy follows a link at the destination, so clear the name first.
    let _ = fs::remove_file(&copy);
    let kept = fs::copy(content, &copy).and_then(|_| {
        let first = sibling(path, ".bak");
        // hard_link never replaces; the fallback is for filesystems without hard links.
        if fs::hard_link(&copy, &first).is_err() && first.symlink_metadata().is_err() {
            fs::copy(&copy, &first)?;
        }
        fs::rename(&copy, sibling(path, ".bak1"))
    });
    if kept.is_err() {
        let _ = fs::remove_file(&copy);
    }
    kept
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::output_policy::OutputPolicy;
    use crate::settings::Settings;
    use crate::write_guard::link_dir;
    use std::sync::{Arc, RwLock};

    #[test]
    fn write_allow_lists_refuse_a_dangling_link() {
        let (root, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (target, link) = (outside.path().join("gone"), root.path().join("a.esp"));
        fs::create_dir(&target).unwrap();
        link_dir(&target, &link);
        fs::remove_dir(&target).unwrap();
        // Refusal rules still count it: renaming over the link writes inside the folder.
        assert!(is_path_inside_directory(&link, root.path()));

        let settings = Arc::new(RwLock::new(Settings {
            output_folder: root.path().to_string_lossy().into_owned(),
            ..Settings::default()
        }));
        let guard = FileGuard::new(RadicleRuntime::without_library(), settings.clone());
        let error = guard.prepare_output(&link.to_string_lossy(), None, true).unwrap_err();
        assert_eq!(error.kind, "OutputDirNotAllowed");
        let policy = OutputPolicy::new(RadicleRuntime::without_library(), settings);
        let error = policy.resolve_output_file(&link.to_string_lossy()).unwrap_err();
        assert_eq!(error.kind, "OutputDirNotAllowed");
        guard.prepare_output(&root.path().join("new.esp").to_string_lossy(), None, true).unwrap();
    }

    // Regression: the backup of the output replaced an input that was named `<out>.bak1`.
    #[test]
    fn an_output_whose_backup_is_the_input_is_refused() {
        let root = tempfile::tempdir().unwrap();
        let (out, input) = (root.path().join("a.nif"), root.path().join("a.nif.bak1"));
        fs::write(&out, b"old").unwrap();
        fs::write(&input, b"in").unwrap();
        let settings = Settings { output_folder: root.path().to_string_lossy().into_owned(), ..Settings::default() };
        let guard = FileGuard::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let prepare = |input: &Path| guard.prepare_output(&out.to_string_lossy(), Some(input), true);
        assert_eq!(prepare(&input).unwrap_err().kind, "OutputIsInput");
        assert_eq!(prepare(&out).unwrap(), out);
        fs::remove_file(&out).unwrap();
        assert_eq!(prepare(&input).unwrap(), out);
    }

    #[cfg(unix)]
    #[test]
    fn back_up_never_writes_through_a_dangling_bak_link() {
        let (dir, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (file, missing) = (dir.path().join("a.nif"), outside.path().join("planted"));
        fs::write(&file, b"old").unwrap();
        std::os::unix::fs::symlink(&missing, dir.path().join("a.nif.bak")).unwrap();
        std::os::unix::fs::symlink(&missing, dir.path().join("a.tmp-bak")).unwrap();
        back_up(&file, &file, &dir.path().join("a.tmp")).unwrap();
        assert!(!missing.exists());
        assert_eq!(fs::read(dir.path().join("a.nif.bak1")).unwrap(), b"old");
    }
}
