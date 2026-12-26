//! Downloads the release the host's own check reported, verifies it and swaps it into the install folder.

use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use sha2::{Digest, Sha256};
use tempfile::TempDir;

use crate::{
    rpc::RpcError,
    update_fetch::{self, Hop},
    update_zip,
};

const APP_FILES: [&str; 3] = ["fo4ide-desktop.exe", "fo4ide-host.exe", "radicle.dll"];
const BACKUP_PREFIX: &str = ".fo4ide-previous-";

#[derive(Clone)]
pub(crate) struct Offer {
    pub version: String,
    pub asset_url: String,
    pub metadata_url: String,
    pub digest: String,
}

pub(crate) struct Staged {
    pub dir: TempDir,
    pub sha256: String,
    pub version: String,
}

impl Staged {
    pub(crate) fn zip(&self) -> PathBuf {
        self.dir.path().join("update.zip")
    }
}

fn io_error(what: &str, error: io::Error) -> RpcError {
    RpcError::new("IoError", format!("{what}: {error}"))
}

pub(crate) fn sha256_hex(bytes: &[u8]) -> String {
    Sha256::digest(bytes).iter().map(|byte| format!("{byte:02x}")).collect()
}

fn hex64(text: &str) -> Option<String> {
    (text.len() == 64 && text.bytes().all(|byte| byte.is_ascii_hexdigit())).then(|| text.to_ascii_lowercase())
}

fn expected_hashes(digest: &str, metadata: Option<&str>) -> Result<Vec<String>, RpcError> {
    let missing = || RpcError::new("MissingChecksum", "The release has no usable SHA-256 checksum; not installing it.");
    let mut expected = Vec::new();
    if !digest.is_empty() {
        expected.push(digest.strip_prefix("sha256:").and_then(hex64).ok_or_else(missing)?);
    }
    if let Some(text) = metadata {
        let listed = text
            .lines()
            .filter_map(|line| line.split_once('='))
            .find(|(key, _)| key.trim() == "sha256")
            .and_then(|(_, value)| hex64(value.trim()));
        expected.push(listed.ok_or_else(missing)?);
    }
    if expected.is_empty() {
        return Err(missing());
    }
    Ok(expected)
}

fn verify(bytes: &[u8], expected: &[String]) -> Result<String, RpcError> {
    let actual = sha256_hex(bytes);
    if expected.iter().any(|wanted| *wanted != actual) {
        let message = format!("Update archive SHA-256 {actual} does not match the release checksum");
        return Err(RpcError::new("ChecksumMismatch", message));
    }
    Ok(actual)
}

pub(crate) fn download(
    offer: &Offer,
    mut get: impl FnMut(&str) -> Result<Hop, RpcError>,
) -> Result<Staged, RpcError> {
    let mut fetch = |url: &str| -> Result<Vec<u8>, RpcError> {
        if !update_fetch::is_release_asset_url(url) {
            let message = format!("Not a G-A-R-D-E-N/Garden-Tools release asset: {url}");
            return Err(RpcError::new("DisallowedUrl", message));
        }
        let response = update_fetch::follow(url, update_fetch::is_allowed_download_url, &mut get)?;
        if response.status != 200 {
            let message = format!("Download failed with HTTP {}", response.status);
            return Err(RpcError::new("HttpError", message));
        }
        Ok(response.body)
    };
    let metadata = match offer.metadata_url.as_str() {
        "" => None,
        url => Some(String::from_utf8_lossy(&fetch(url)?).into_owned()),
    };
    let expected = expected_hashes(&offer.digest, metadata.as_deref())?;
    let bytes = fetch(&offer.asset_url)?;
    let sha256 = verify(&bytes, &expected)?;
    let dir = tempfile::Builder::new()
        .prefix("fo4ide-update-")
        .tempdir()
        .map_err(|e| io_error("Could not create the staging folder", e))?;
    let staged = Staged { dir, sha256, version: offer.version.clone() };
    fs::write(staged.zip(), &bytes).map_err(|e| io_error("Could not write the staged archive", e))?;
    Ok(staged)
}

pub(crate) fn install_dir(exe: &Path) -> Option<&Path> {
    let name = exe.file_name()?.to_str()?;
    let dir = exe.parent()?;
    let packaged = APP_FILES[..2].iter().any(|app| name.eq_ignore_ascii_case(app))
        && APP_FILES.iter().all(|file| dir.join(file).is_file());
    packaged.then_some(dir)
}

fn payload_root(extracted: &Path) -> Option<PathBuf> {
    let has_app = |root: &Path| APP_FILES.iter().all(|file| root.join(file).is_file());
    if has_app(extracted) {
        return Some(extracted.to_path_buf());
    }
    let mut entries = fs::read_dir(extracted).ok()?;
    let only = entries.next()?.ok()?.path();
    (entries.next().is_none() && has_app(&only)).then_some(only)
}

fn files_under(root: &Path, relative: &Path, files: &mut Vec<PathBuf>) -> io::Result<()> {
    for entry in fs::read_dir(root.join(relative))? {
        let entry = entry?;
        let path = relative.join(entry.file_name());
        if entry.file_type()?.is_dir() {
            files_under(root, &path, files)?;
        } else {
            files.push(path);
        }
    }
    Ok(())
}

fn replace_one(
    payload: &Path,
    install: &Path,
    backup: &Path,
    file: &Path,
    done: &mut Vec<(PathBuf, bool)>,
) -> io::Result<()> {
    let target = install.join(file);
    fs::create_dir_all(target.parent().unwrap_or(install))?;
    let replaced = target.symlink_metadata().is_ok();
    if replaced {
        let kept = backup.join(file);
        fs::create_dir_all(kept.parent().unwrap_or(backup))?;
        fs::rename(&target, kept)?;
    }
    done.push((file.to_path_buf(), replaced));
    fs::copy(payload.join(file), &target).map(drop)
}

fn roll_back(install: &Path, backup: &Path, done: &[(PathBuf, bool)], cause: io::Error) -> io::Error {
    let mut stuck = false;
    for (file, replaced) in done.iter().rev() {
        let target = install.join(file);
        let removed = match fs::remove_file(&target) {
            Err(error) if error.kind() != io::ErrorKind::NotFound => Err(error),
            _ => Ok(()),
        };
        let undone = if *replaced { fs::rename(backup.join(file), &target) } else { removed };
        stuck |= undone.is_err();
    }
    if !stuck {
        return cause;
    }
    let message = format!("{cause}; restoring also failed, the original files are in {}", backup.display());
    io::Error::new(cause.kind(), message)
}

// Constraint: running exes and loaded DLLs can be renamed but not overwritten, so move before copying.
fn swap_in(payload: &Path, install: &Path, backup: &Path) -> io::Result<()> {
    let mut files = Vec::new();
    files_under(payload, Path::new(""), &mut files)?;
    files.sort();
    let mut done = Vec::new();
    files
        .iter()
        .try_for_each(|file| replace_one(payload, install, backup, file, &mut done))
        .map_err(|cause| roll_back(install, backup, &done, cause))
}

fn remove_old_backups(install: &Path, keep: &Path) {
    for entry in fs::read_dir(install).into_iter().flatten().flatten() {
        if entry.file_name().to_string_lossy().starts_with(BACKUP_PREFIX) && entry.path() != keep {
            let _ = fs::remove_dir_all(entry.path());
        }
    }
}

pub(crate) fn apply(staged: &Staged, install: &Path) -> Result<(), RpcError> {
    let bytes = fs::read(staged.zip()).map_err(|e| io_error("Could not read the staged archive", e))?;
    verify(&bytes, std::slice::from_ref(&staged.sha256))?;
    let extracted = staged.dir.path().join("payload");
    let _ = fs::remove_dir_all(&extracted);
    fs::create_dir(&extracted).map_err(|e| io_error("Could not create the extraction folder", e))?;
    let invalid = |message: String| RpcError::new("InvalidUpdatePackage", message);
    update_zip::extract(&bytes, &extracted).map_err(invalid)?;
    let root = payload_root(&extracted)
        .ok_or_else(|| invalid(format!("The archive does not contain {}", APP_FILES.join(", "))))?;
    let build_info = root.join("build-info.txt");
    if !build_info.is_file() {
        let text = format!("product=FO4IDE\nversion={}\n", staged.version);
        fs::write(build_info, text).map_err(|e| io_error("Could not write build-info.txt", e))?;
    }
    let stamp = SystemTime::now().duration_since(UNIX_EPOCH).unwrap_or_default().as_nanos();
    let backup = install.join(format!("{BACKUP_PREFIX}{stamp}"));
    swap_in(&root, install, &backup).map_err(|e| io_error("Could not replace the installed files", e))?;
    remove_old_backups(install, &backup);
    Ok(())
}

pub(crate) fn restart_after_reply(exe: PathBuf) {
    std::thread::spawn(move || {
        std::thread::sleep(Duration::from_millis(500));
        match std::process::Command::new(&exe).args(std::env::args_os().skip(1)).spawn() {
            Ok(_) => std::process::exit(0),
            Err(error) => tracing::error!("Updated, but could not restart {}: {error}", exe.display()),
        }
    });
}

#[cfg(test)]
#[path = "update_install_tests.rs"]
mod tests;
