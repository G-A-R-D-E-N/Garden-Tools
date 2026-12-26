use std::collections::HashSet;
use std::path::{Path, PathBuf};

use radicle_ffi::swf::SwfMovie;
use radicle_ffi::{RadicleError, RadicleLibrary, RadicleStatus};
use serde_json::json;

use super::args::{normalize_asset_path, MAX_SWF_FILE_BYTES};
use super::{Out, SwfError, SwfTarget};
use crate::assets_index::{
    resolve_data_dir, resolve_roots, roots_by_priority, AssetRootEntry, RootLayer,
};

pub(super) fn archive_roots(roots: Vec<AssetRootEntry>, data_dir: PathBuf) -> Vec<PathBuf> {
    let mut ordered: Vec<PathBuf> = roots_by_priority(roots)
        .into_iter()
        .filter(|root| root.layer == RootLayer::Mo2)
        .map(|root| root.path)
        .collect();
    if !ordered.contains(&data_dir) {
        ordered.push(data_dir);
    }
    ordered
}

fn archive_file_name(archive: &Path) -> String {
    archive
        .file_name()
        .map(|n| n.to_string_lossy().into_owned())
        .unwrap_or_default()
}

pub(super) fn asset_key(stored: &str) -> String {
    stored.to_ascii_lowercase().replace('\\', "/")
}

fn archive_error(file: &str, err: RadicleError) -> SwfError {
    let err = SwfError::from(err);
    SwfError {
        message: format!("{file}: {}", err.message),
        status: err.status,
    }
}

impl SwfTarget {
    fn archives_in_load_order(&self, lib: &RadicleLibrary) -> Result<Vec<PathBuf>, SwfError> {
        let cfg = self.settings_snapshot();
        let (data_dir, roots, plugins, instance, profile) = loop {
            let generation = self
                .runtime
                .env_state
                .read()
                .expect("env_state lock poisoned")
                .generation;
            let data_dir = resolve_data_dir(&self.runtime, &cfg);
            let roots = resolve_roots(&self.runtime, &cfg);
            let env = self
                .runtime
                .env_state
                .read()
                .expect("env_state lock poisoned");
            if env.generation == generation {
                let plugins: Vec<String> = env.plugins.iter().map(|p| p.filename.clone()).collect();
                break (
                    data_dir,
                    roots,
                    plugins,
                    env.instance_path.clone(),
                    env.profile.clone(),
                );
            }
        };
        let data_dir =
            data_dir.ok_or_else(|| SwfError::text("no game Data folder is set in the settings"))?;
        let roots = archive_roots(roots, data_dir)
            .into_iter()
            .map(|root| {
                std::path::absolute(&root).map_err(|e| {
                    SwfError::text(format!(
                        "an archive folder could not be made absolute: {}: {e}",
                        root.display()
                    ))
                })
            })
            .collect::<Result<Vec<_>, _>>()?;
        if plugins.is_empty() {
            return Err(SwfError::text(
                "no active load order is loaded; load the game Data folder or an MO2 profile first",
            ));
        }
        let ini_archives = lib.ini_archive_list(
            (!instance.is_empty()).then(|| Path::new(&instance)),
            (!profile.is_empty()).then_some(profile.as_str()),
        )?;
        Ok(lib
            .archive_load_order_roots(&roots, &ini_archives, &plugins)?
            .into_iter()
            .map(PathBuf::from)
            .collect())
    }

    pub(super) fn list_archives(&self, lib: &RadicleLibrary) -> Out {
        let mut seen = HashSet::new();
        let mut entries = Vec::new();
        let mut warnings = Vec::new();
        for archive in self.archives_in_load_order(lib)?.iter().rev() {
            let file = archive_file_name(archive);
            let summary = match lib.ba2_list_entries(archive, Some(".swf"), usize::MAX) {
                Ok(summary) => summary,
                Err(err) => {
                    warnings.push(format!("{file}: {}", SwfError::from(err).message));
                    continue;
                }
            };
            for entry in summary.entries {
                let key = asset_key(&entry.path);
                if key.ends_with(".swf") && seen.insert(key) {
                    entries.push(json!({
                        "path": entry.path,
                        "archive": file,
                        "size": entry.unpacked_size,
                    }));
                }
            }
        }
        entries.sort_by(|a, b| a["path"].as_str().cmp(&b["path"].as_str()));
        Ok(json!({ "entries": entries, "warnings": warnings }))
    }

    pub(super) fn open_from_archives(
        &self,
        lib: &RadicleLibrary,
        name: &str,
    ) -> Result<(SwfMovie, String), SwfError> {
        let key = normalize_asset_path(name)?;
        let mut unreadable = None;
        for archive in self.archives_in_load_order(lib)?.iter().rev() {
            let file = archive_file_name(archive);
            let bytes = match lib.ba2_extract_bytes_bounded(archive, &key, MAX_SWF_FILE_BYTES) {
                Ok(bytes) => bytes,
                Err(RadicleError::Api {
                    status: RadicleStatus::NotFound,
                    ..
                }) => continue,
                Err(err) => {
                    if lib.ba2_list_entries(archive, None, 0).is_ok() {
                        return Err(archive_error(&file, err));
                    }
                    unreadable.get_or_insert_with(|| archive_error(&file, err));
                    continue;
                }
            };
            return lib
                .swf_open_bytes(&bytes)
                .map(|movie| (movie, format!("{}/{key}", archive.display())))
                .map_err(|err| archive_error(&file, err));
        }
        Err(unreadable.unwrap_or_else(|| {
            SwfError::text(format!("no SWF named {name} is in the game archives"))
        }))
    }
}
