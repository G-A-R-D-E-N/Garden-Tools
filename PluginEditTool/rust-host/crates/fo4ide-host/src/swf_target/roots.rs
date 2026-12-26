use std::fs;
use std::path::PathBuf;

use radicle_ffi::swf::SwfMovie;
use radicle_ffi::RadicleLibrary;

use super::args::{normalize_asset_path, MAX_SWF_FILE_BYTES};
use super::{SwfError, SwfTarget};
use crate::assets_index::{resolve_data_dir, resolve_roots, roots_by_priority};
use crate::write_guard::is_path_writable_under;

impl SwfTarget {
    pub(super) fn data_dir(&self) -> Option<PathBuf> {
        resolve_data_dir(&self.runtime, &self.settings_snapshot())
    }

    fn allowed_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings_snapshot();
        let mut roots: Vec<PathBuf> = resolve_roots(&self.runtime, &cfg)
            .into_iter()
            .map(|root| root.path)
            .collect();
        for extra in [
            &cfg.fallout4_path,
            &cfg.mo2_instance_path,
            &cfg.output_folder,
            &cfg.new_plugin_folder,
            &cfg.previs_output_folder,
        ] {
            if !extra.trim().is_empty() {
                roots.push(PathBuf::from(extra.trim()));
            }
        }
        roots
    }

    pub(super) fn require_under_roots(&self, raw: &str) -> Result<PathBuf, SwfError> {
        let candidate = PathBuf::from(raw.trim());
        let allowed = self
            .allowed_roots()
            .iter()
            .any(|root| is_path_writable_under(&candidate, root));
        if !allowed || raw.trim().is_empty() {
            return Err(SwfError::text(
                "the path is outside the configured Data and project folders",
            ));
        }
        Ok(candidate)
    }

    pub(super) fn open_loose(
        &self,
        lib: &RadicleLibrary,
        raw: &str,
    ) -> Result<(SwfMovie, String), SwfError> {
        let path = self.require_under_roots(raw)?;
        let size = fs::metadata(&path)
            .map_err(|_| SwfError::text(format!("no SWF file was found at that path: {raw}")))?
            .len();
        if size > MAX_SWF_FILE_BYTES {
            return Err(SwfError::text(format!(
                "the SWF file is larger than the 256 MiB limit: {raw}"
            )));
        }
        Ok((
            lib.swf_open_path(&path)?,
            path.to_string_lossy().into_owned(),
        ))
    }

    pub(super) fn open_asset(
        &self,
        lib: &RadicleLibrary,
        name: &str,
    ) -> Result<(SwfMovie, String, bool), SwfError> {
        let key = normalize_asset_path(name)?;
        let cfg = self.settings_snapshot();
        for root in roots_by_priority(resolve_roots(&self.runtime, &cfg)) {
            let loose = root.path.join(&key);
            if loose.is_file() {
                let (movie, label) = self.open_loose(lib, &loose.to_string_lossy())?;
                return Ok((movie, label, false));
            }
        }
        let (movie, label) = self.open_from_archives(lib, name)?;
        Ok((movie, label, true))
    }
}
