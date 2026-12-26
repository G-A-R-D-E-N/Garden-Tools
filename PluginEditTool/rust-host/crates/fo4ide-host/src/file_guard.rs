use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, RwLock};

use crate::assets_index::{resolve_roots, RootLayer};
use crate::plugin_save_guard::{game_data_dirs, refuse_read_only_plugin, refuse_running_game_write};
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::write_guard::{is_path_inside_directory, WriteGuardVerdict};

pub(crate) const MAX_READ_BYTES: u64 = 64 * 1024 * 1024;
const SCRATCH_DIR: &str = "FO4IDE-Scratch";

/// Constraint: the only directory outside the configured roots that may be read and written.
pub(crate) fn temp_scratch_dir() -> Option<PathBuf> {
    unlinked(std::env::temp_dir().join(SCRATCH_DIR))
}

/// Constraint: the temp folder is shared, so a link planted there must not widen access.
fn unlinked(dir: PathBuf) -> Option<PathBuf> {
    let linked = fs::symlink_metadata(&dir).is_ok_and(|meta| meta.file_type().is_symlink());
    (!linked).then_some(dir)
}

#[derive(Clone)]
pub(crate) struct FileGuard {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    staged: Arc<Mutex<Vec<PathBuf>>>,
}

// Invariant: a temp folder the read guard accepts and the write guard never does.
pub(crate) fn lod_preview_dir() -> PathBuf {
    std::env::temp_dir().join("FO4IDE-LodPreview")
}

fn is_lod_preview(candidate: &Path) -> bool {
    let dir = lod_preview_dir();
    // Invariant: a link or junction planted at the folder's name must not widen what can be read.
    fs::symlink_metadata(&dir).is_ok_and(|meta| meta.is_dir()) && is_path_inside_directory(candidate, &dir)
}

impl FileGuard {
    pub(crate) fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self { runtime, settings, staged: Arc::default() }
    }

    pub(crate) fn allow_staged(&self, path: &str) {
        self.staged.lock().expect("staged lock poisoned").push(PathBuf::from(path));
    }

    fn is_host_scratch(&self, candidate: &Path) -> bool {
        is_lod_preview(candidate) || self.staged.lock().expect("staged lock poisoned").iter().any(|p| p == candidate)
    }

    pub(crate) fn read_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let mut roots: Vec<PathBuf> = resolve_roots(&self.runtime, &cfg)
            .into_iter()
            .map(|r| r.path)
            .collect();
        for extra in [
            &cfg.output_folder,
            &cfg.mo2_instance_path,
            &cfg.new_plugin_folder,
            &cfg.previs_output_folder,
        ] {
            let trimmed = extra.trim();
            if !trimmed.is_empty() {
                roots.push(PathBuf::from(trimmed));
            }
        }
        roots
    }

    /// Roots for asset lookup, highest priority first: MO2 roots reversed (overwrite -> highest
    /// mod -> lowest mod -> MO2 Data) followed by configured Data roots. Kept separate from the
    /// file-access allow-list (`read_roots`).
    pub(crate) fn asset_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let resolved = resolve_roots(&self.runtime, &cfg);
        let mut mo2: Vec<PathBuf> = resolved
            .iter()
            .filter(|r| r.layer == RootLayer::Mo2)
            .map(|r| r.path.clone())
            .collect();
        mo2.reverse();
        let data = resolved
            .into_iter()
            .filter(|r| r.layer == RootLayer::Data)
            .map(|r| r.path);
        mo2.extend(data);
        mo2
    }

    pub(crate) fn write_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let mut allowed = Vec::new();
        for raw in [
            cfg.output_folder.as_str(),
            cfg.new_plugin_folder.as_str(),
            cfg.previs_output_folder.as_str(),
        ] {
            if !raw.trim().is_empty() {
                allowed.push(PathBuf::from(raw.trim()));
            }
        }
        for root in resolve_roots(&self.runtime, &cfg) {
            allowed.push(root.path);
        }
        allowed
    }

    pub(crate) fn mesh_scratch_dir(&self) -> Result<PathBuf, RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned");
        match cfg.output_folder.trim() {
            "" => temp_scratch_dir().ok_or_else(|| {
                RpcError::new("WriteFailed", format!("{SCRATCH_DIR} in the temp folder is a link; refusing to use it"))
            }),
            folder => Ok(Path::new(folder).join(SCRATCH_DIR)),
        }
    }

    pub(crate) fn validate_read_path(&self, raw_path: &str) -> Result<PathBuf, RpcError> {
        let trimmed = raw_path.trim();
        if trimmed.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Path is required"));
        }
        let candidate = PathBuf::from(trimmed);
        if self.is_host_scratch(&candidate) || temp_scratch_dir().is_some_and(|dir| is_path_inside_directory(&candidate, &dir)) {
            return Ok(candidate);
        }
        let roots = self.read_roots();
        if roots.is_empty() {
            return Err(RpcError::new(
                "NoAllowedRoots",
                "Configure a Data folder, MO2 instance, or output folder before previewing loose files",
            ));
        }
        if !roots.iter().any(|root| is_path_inside_directory(&candidate, root)) {
            return Err(RpcError::new(
                "PathOutsideAllowedRoots",
                format!(
                    "Refusing to read {} outside configured Data/MO2/modding roots",
                    candidate.display()
                ),
            ));
        }
        Ok(candidate)
    }

    pub(crate) fn refuse_read_only_plugin(
        &self,
        lib: &radicle_ffi::RadicleLibrary,
        target: &Path,
    ) -> Result<(), RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        refuse_read_only_plugin(lib, target, &game_data_dirs(&self.runtime, &cfg))
    }

    // Constraint: judge the file that was opened, so a link swapped in after a path check is caught.
    pub(crate) fn open_confined(&self, path: &Path) -> Result<fs::File, RpcError> {
        let failed = |e: std::io::Error| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display()));
        let file = fs::File::open(path).map_err(failed)?;
        if !self.staged.lock().expect("staged lock poisoned").iter().any(|p| p == path) {
            self.validate_read_path(&opened_path(&file, path).map_err(failed)?.to_string_lossy())?;
        }
        Ok(file)
    }

    pub(crate) fn check_write_guard(
        &self,
        target: &Path,
        allow_override: bool,
    ) -> Result<WriteGuardVerdict, RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        refuse_running_game_write(target, &game_data_dirs(&self.runtime, &cfg), allow_override)
    }
}

#[cfg(windows)]
pub(crate) fn opened_path(file: &fs::File, _requested: &Path) -> std::io::Result<PathBuf> {
    use std::os::windows::ffi::OsStringExt;
    use std::os::windows::io::AsRawHandle;

    #[link(name = "kernel32")]
    extern "system" {
        fn GetFinalPathNameByHandleW(file: *mut std::ffi::c_void, path: *mut u16, len: u32, flags: u32) -> u32;
    }
    let mut buffer = vec![0u16; 32 * 1024];
    let size = buffer.len() as u32;
    // SAFETY: the handle stays open for the life of `file`, and `size` is the buffer's length.
    let len = unsafe { GetFinalPathNameByHandleW(file.as_raw_handle().cast(), buffer.as_mut_ptr(), size, 0) };
    if len == 0 || len >= size {
        return Err(std::io::Error::last_os_error());
    }
    Ok(std::ffi::OsString::from_wide(&buffer[..len as usize]).into())
}

#[cfg(target_os = "linux")]
pub(crate) fn opened_path(file: &fs::File, _requested: &Path) -> std::io::Result<PathBuf> {
    use std::os::fd::AsRawFd;

    fs::read_link(format!("/proc/self/fd/{}", file.as_raw_fd()))
}

#[cfg(not(any(windows, target_os = "linux")))]
pub(crate) fn opened_path(_file: &fs::File, requested: &Path) -> std::io::Result<PathBuf> {
    fs::canonicalize(requested)
}

pub(crate) fn read_bounded_file(path: &Path) -> Result<Vec<u8>, RpcError> {
    let meta = fs::metadata(path).map_err(|e| {
        RpcError::new(
            "PreviewReadError",
            format!("Could not stat {}: {e}", path.display()),
        )
    })?;
    if !meta.is_file() {
        return Err(RpcError::new(
            "PreviewReadError",
            format!("{} is not a regular file", path.display()),
        ));
    }
    if meta.len() > MAX_READ_BYTES {
        return Err(RpcError::new(
            "FileTooLarge",
            format!(
                "File {} ({} bytes) exceeds maximum preview size of {} MB",
                path.display(),
                meta.len(),
                MAX_READ_BYTES / (1024 * 1024)
            ),
        ));
    }
    fs::read(path).map_err(|e| {
        RpcError::new(
            "PreviewReadError",
            format!("Could not read {}: {e}", path.display()),
        )
    })
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;

    #[test]
    fn a_linked_scratch_folder_is_refused() {
        let root = tempfile::tempdir().unwrap();
        let (real, link) = (root.path().join("real"), root.path().join("link"));
        fs::create_dir(&real).unwrap();
        std::os::unix::fs::symlink(&real, &link).unwrap();
        assert_eq!(unlinked(link), None);
        assert_eq!(unlinked(real.clone()), Some(real));
    }
}
