use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use crate::cell_target::geometry::{is_safe_rel_asset_path, open_asset_stack};
use crate::file_guard::FileGuard;
use crate::nif_io::{radicle_error, require_radicle};
use crate::nif_target::NifTarget;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::write_guard::is_path_inside_directory;

fn write_extracted(guard: &FileGuard, candidate: &Path, bytes: &[u8]) -> Result<PathBuf, RpcError> {
    let out = guard.prepare_output(&candidate.to_string_lossy(), None, true)?;
    // Constraint: an existing copy may hold the user's edits, so it is never replaced.
    if !out.exists() {
        guard.write_output(&out, bytes, false)?;
    }
    Ok(out)
}

impl NifTarget {
    pub(crate) fn resolve_asset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw = string_arg(args, 0);
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Asset path is required"));
        }
        if !is_safe_rel_asset_path(trimmed) {
            return Err(RpcError::new(
                "InvalidArguments",
                "Asset path must be relative, without '..' segments or drive prefixes",
            ));
        }
        let path = trimmed.replace('\\', "/");
        let extract = bool_arg(args, 1);
        let roots = self.guard.asset_roots();
        if roots.is_empty() {
            return Err(RpcError::new(
                "NoAllowedRoots",
                "Configure a Data folder or MO2 instance before resolving assets",
            ));
        }
        let lib = require_radicle(&self.runtime)?;
        let fail = |e| radicle_error("ResolveAssetFailed", e);
        let stack = open_asset_stack(lib, &roots)?;
        let located = stack.locate(&path).map_err(fail)?;
        let loose = match &located {
            Some(l) if !l.archive => stack.locate_loose(&path).map_err(fail)?,
            _ => None,
        };

        let mut extracted = false;
        let mut extracted_path: Option<String> = None;
        if extract && located.is_some() {
            if let Some((loose_path, _)) = &loose {
                extracted = true;
                extracted_path = Some(loose_path.to_string_lossy().into_owned());
            } else if let Some((bytes, _)) = stack.read(&path).map_err(fail)? {
                let write_roots = self.guard.write_roots();
                let Some(base_root) = write_roots.first() else {
                    return Err(RpcError::new(
                        "OutputDirNotAllowed",
                        "Configure an output or workspace root before extracting assets",
                    ));
                };
                let candidate: PathBuf = base_root.join("FO4IDE-Extracted").join(&path);
                if !is_path_inside_directory(&candidate, base_root) {
                    return Err(RpcError::new(
                        "OutputDirNotAllowed",
                        "Refusing to extract outside the configured output root",
                    ));
                }
                let out = write_extracted(&self.guard, &candidate, &bytes)?;
                extracted = true;
                extracted_path = Some(out.to_string_lossy().into_owned());
            }
        }

        let winner = if let Some((ref p, _)) = loose {
            let p_str = p.to_string_lossy().into_owned();
            Some(json!({
                "Kind": "loose",
                "Provider": p_str,
                "Container": p_str,
                "Inner": path,
            }))
        } else {
            located.as_ref().filter(|l| l.archive).map(|l| {
                let archive_label = format!("archive #{}", l.archive_index);
                json!({
                    "Kind": "ba2",
                    "Provider": archive_label,
                    "Container": archive_label,
                    "Inner": path,
                })
            })
        };

        let text = json!({
            "Found": located.is_some(),
            "Winner": winner,
            "Others": [],
            "ExtractedTo": extracted_path,
            "path": path,
            "found": located.is_some(),
            "loose": loose.as_ref().map(|(p, size)| json!({ "path": p.to_string_lossy(), "size": size })),
            "archive": located.as_ref().filter(|l| l.archive).map(|l| json!({ "archiveIndex": l.archive_index, "entryIndex": l.entry_index })),
            "archivesSearched": true,
            "extracted": extracted,
            "extractedPath": extracted_path,
        });
        Ok(Value::String(text.to_string()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    #[test]
    fn an_edited_extracted_file_is_kept() {
        let root = tempfile::tempdir().unwrap();
        let mut settings = Settings::default();
        settings.output_folder = root.path().to_string_lossy().into_owned();
        let guard = FileGuard::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let candidate = root.path().join("meshes").join("a.bin");
        let first = write_extracted(&guard, &candidate, b"original").unwrap();
        std::fs::write(&first, b"edited").unwrap();
        assert_eq!(write_extracted(&guard, &candidate, b"original").unwrap(), first);
        assert_eq!(std::fs::read(&first).unwrap(), b"edited");

        guard.write_output(&first, b"second", true).unwrap();
        guard.write_output(&first, b"third", true).unwrap();
        assert_eq!(std::fs::read(first.with_file_name("a.bin.bak")).unwrap(), b"edited");
        assert_eq!(std::fs::read(first.with_file_name("a.bin.bak1")).unwrap(), b"second");
        assert_eq!(std::fs::read(&first).unwrap(), b"third");
    }
}
