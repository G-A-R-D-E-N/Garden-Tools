use std::fs;
use std::path::{Component, Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::assets_index::{
    resolve_roots, resolve_winner_for_path, AssetRootEntry, WinnerSource,
};
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{publish_lock, refuse_link};
use crate::write_guard::{is_path_inside_directory, is_path_writable_under};

const MAX_TEXT_PREVIEW_BYTES: usize = 64 * 1024;
pub(crate) const RESERVED_WIN_NAMES: [&str; 22] = [
    "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8",
    "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
];

pub(crate) fn is_text_preview_ext(ext: &str) -> bool {
    matches!(ext, "txt" | "xml" | "json" | "psc" | "ini" | "cfg" | "log" | "md")
}

pub(crate) fn build_text_preview_details(bytes: &[u8]) -> Value {
    let truncated = bytes.len() > MAX_TEXT_PREVIEW_BYTES;
    let shown = &bytes[..bytes.len().min(MAX_TEXT_PREVIEW_BYTES)];
    let text = String::from_utf8_lossy(shown).into_owned();
    let line_count = text.lines().count();
    json!({
        "byteLength": bytes.len(),
        "text": text,
        "truncated": truncated,
        "lineCount": line_count,
    })
}

pub(crate) fn read_loose_text_preview(path: &Path) -> Result<(u64, Value), RpcError> {
    use std::io::Read;
    let meta = fs::metadata(path).map_err(|e| {
        RpcError::new(
            "AssetReadError",
            format!("Could not stat {}: {e}", path.display()),
        )
    })?;
    let total_size = meta.len();
    let mut file = fs::File::open(path).map_err(|e| {
        RpcError::new(
            "AssetReadError",
            format!("Could not open {}: {e}", path.display()),
        )
    })?;
    let cap = (total_size as usize).min(MAX_TEXT_PREVIEW_BYTES + 1);
    let mut buf = vec![0u8; cap];
    let n = file.read(&mut buf).map_err(|e| {
        RpcError::new(
            "AssetReadError",
            format!("Could not read {}: {e}", path.display()),
        )
    })?;
    buf.truncate(n);
    let truncated = total_size as usize > MAX_TEXT_PREVIEW_BYTES || buf.len() > MAX_TEXT_PREVIEW_BYTES;
    let shown = &buf[..buf.len().min(MAX_TEXT_PREVIEW_BYTES)];
    let text = String::from_utf8_lossy(shown).into_owned();
    let line_count = text.lines().count();
    Ok((
        total_size,
        json!({
            "byteLength": total_size,
            "text": text,
            "truncated": truncated,
            "lineCount": line_count,
        }),
    ))
}

pub(crate) fn extract_asset_rpc(
    policy: &OutputPolicy,
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    args: &[Value],
) -> Result<Value, RpcError> {
    let relative_raw = string_arg(args, 0).trim();
    let output_dir_raw = string_arg(args, 1).trim();
    let overwrite = bool_arg(args, 2);
    let allow_override = bool_arg(args, 3);
    let source_kind = string_arg(args, 4).trim().to_ascii_lowercase();
    let provider_path = string_arg(args, 5).trim();

    if relative_raw.is_empty() {
        return Err(RpcError::new(
            "InvalidArguments",
            "relativePath is required",
        ));
    }

    let output_dir = policy.resolve_output_dir(output_dir_raw)?;
    let sanitized = sanitize_relative_path(runtime.library.as_ref(), relative_raw)?;
    let final_output = output_dir.join(sanitized.replace('\\', "/"));
    if !is_path_writable_under(&final_output, &output_dir) {
        return Err(RpcError::new(
            "PathTraversalBlocked",
            "Refusing to extract outside the target output directory",
        ));
    }

    let cfg = settings.read().expect("settings lock poisoned").clone();
    let roots = resolve_roots(runtime, &cfg);

    let (mode, resolved_kind, resolved_provider) = resolve_extraction_source(
        &source_kind,
        provider_path,
        &sanitized,
        &roots,
        runtime.library.as_ref(),
    )?;

    let verdict = policy.check_write_guard(&final_output, allow_override)?;
    ensure_parent_dir(&final_output)?;
    refuse_link(&final_output)?;

    if resolved_kind == "loose" {
        copy_loose_asset(Path::new(&resolved_provider), &final_output, overwrite)?;
    } else {
        let lib = policy.require_radicle()?;
        let _lock = publish_lock();
        lib.ba2_extract_file(Path::new(&resolved_provider), &sanitized, &final_output, overwrite)
            .map_err(|e| RpcError::new("Ba2ExtractFailed", e.to_string()))?;
    }

    Ok(json!({
        "ok": true,
        "mode": mode,
        "sourceKind": resolved_kind,
        "providerPath": resolved_provider,
        "relativePath": sanitized,
        "outputPath": final_output.to_string_lossy(),
        "writeGuard": verdict.to_json(),
    }))
}

fn resolve_extraction_source(
    source_kind: &str,
    provider_path: &str,
    sanitized_rel: &str,
    roots: &[AssetRootEntry],
    lib: Option<&RadicleLibrary>,
) -> Result<(&'static str, &'static str, String), RpcError> {
    if source_kind.is_empty() || source_kind == "winner" {
        let winner = resolve_winner_for_path(roots, lib, sanitized_rel).ok_or_else(|| {
            RpcError::new(
                "AssetNotFound",
                format!("No provider found for virtual asset {sanitized_rel}"),
            )
        })?;
        return match winner {
            WinnerSource::Archive(archive) => Ok((
                "winner",
                "archive",
                archive.to_string_lossy().into_owned(),
            )),
            WinnerSource::Loose(path) => {
                Ok(("winner", "loose", path.to_string_lossy().into_owned()))
            }
        };
    }

    if provider_path.is_empty() {
        return Err(RpcError::new(
            "InvalidArguments",
            "providerPath is required when extracting from a specific provider",
        ));
    }

    match source_kind {
        "loose" => {
            let canonical = validate_provider_path_in_roots(provider_path, roots, "Loose")?;
            Ok(("provider", "loose", canonical.to_string_lossy().into_owned()))
        }
        "archive" => {
            let canonical = validate_provider_path_in_roots(provider_path, roots, "Archive")?;
            Ok(("provider", "archive", canonical.to_string_lossy().into_owned()))
        }
        _ => Err(RpcError::new(
            "InvalidArguments",
            "sourceKind must be winner, loose, or archive",
        )),
    }
}

fn validate_provider_path_in_roots(
    provider_path: &str,
    roots: &[AssetRootEntry],
    kind_label: &str,
) -> Result<PathBuf, RpcError> {
    let candidate = Path::new(provider_path);
    let canonical = fs::canonicalize(candidate).map_err(|_| {
        RpcError::new(
            "ProviderNotAllowed",
            format!("{kind_label} provider path must exist inside a configured asset root"),
        )
    })?;
    let inside_root = roots.iter().any(|root| {
        root.exists
            && fs::canonicalize(&root.path)
                .map(|canon_root| is_path_inside_directory(&canonical, &canon_root))
                .unwrap_or_else(|_| is_path_inside_directory(&canonical, &root.path))
    });
    if !inside_root {
        return Err(RpcError::new(
            "ProviderNotAllowed",
            format!("{kind_label} provider path must be inside a configured asset root"),
        ));
    }
    Ok(canonical)
}

fn sanitize_relative_path(
    lib: Option<&RadicleLibrary>,
    raw: &str,
) -> Result<String, RpcError> {
    if let Some(lib) = lib {
        let sanitized = lib
            .ba2_sanitize_relative_path(raw)
            .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
        if sanitized.trim().is_empty() {
            return Err(RpcError::new(
                "InvalidArchivePath",
                "Sanitized asset path is empty",
            ));
        }
        return Ok(sanitized.replace('\\', "/"));
    }

    if raw.contains('\0') {
        return Err(RpcError::new("InvalidArchivePath", "Path contains NUL byte"));
    }
    let normalized = raw.replace('\\', "/");
    let mut parts = Vec::new();
    for comp in Path::new(&normalized).components() {
        match comp {
            Component::Normal(seg) => {
                let s = seg.to_string_lossy();
                let stem = s.split('.').next().unwrap_or("").to_ascii_lowercase();
                if RESERVED_WIN_NAMES.contains(&stem.as_str()) {
                    return Err(RpcError::new(
                        "InvalidArchivePath",
                        format!("Reserved path component: {s}"),
                    ));
                }
                parts.push(s.into_owned());
            }
            Component::CurDir => {}
            Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                return Err(RpcError::new(
                    "PathTraversalBlocked",
                    "Relative asset path cannot escape output directory",
                ));
            }
        }
    }
    if parts.is_empty() {
        return Err(RpcError::new(
            "InvalidArchivePath",
            "Sanitized asset path is empty",
        ));
    }
    Ok(parts.join("/"))
}

fn ensure_parent_dir(target: &Path) -> Result<(), RpcError> {
    if let Some(parent) = target.parent() {
        fs::create_dir_all(parent).map_err(|e| {
            RpcError::new(
                "ExtractIoError",
                format!("Could not create directory {}: {e}", parent.display()),
            )
        })?;
    }
    Ok(())
}

fn copy_loose_asset(source: &Path, target: &Path, overwrite: bool) -> Result<(), RpcError> {
    if !source.is_file() {
        return Err(RpcError::new(
            "AssetNotFound",
            format!("Loose asset does not exist: {}", source.display()),
        ));
    }
    if !overwrite && target.exists() {
        return Err(RpcError::new(
            "OutputExists",
            format!("{} already exists", target.display()),
        ));
    }
    let bytes = fs::read(source).map_err(|e| {
        RpcError::new(
            "ExtractIoError",
            format!("Could not read {}: {e}", source.display()),
        )
    })?;
    crate::tool_util::publish_single(target, &bytes, overwrite, "OutputExists")
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::assets_index::RootLayer;
    use tempfile::tempdir;

    #[test]
    fn loose_extract_replaces_the_target_instead_of_rewriting_it() {
        let dir = tempdir().unwrap();
        let source = dir.path().join("source.txt");
        let target = dir.path().join("target.txt");
        let link = dir.path().join("linked.txt");
        fs::write(&source, b"new").unwrap();
        fs::write(&target, b"old").unwrap();
        fs::hard_link(&target, &link).unwrap();

        copy_loose_asset(&source, &target, true).unwrap();

        assert_eq!(fs::read(&target).unwrap(), b"new");
        assert_eq!(fs::read(&link).unwrap(), b"old");
    }

    #[test]
    fn resolve_extraction_source_validates_archive_provider_against_roots() {
        let dir = tempdir().unwrap();
        let data_root = dir.path().join("Data");
        let secret_dir = dir.path().join("Secret");
        fs::create_dir_all(&data_root).unwrap();
        fs::create_dir_all(&secret_dir).unwrap();

        let allowed_archive = data_root.join("sample_archive.txt");
        let outside_archive = secret_dir.join("outside_archive.txt");
        fs::write(&allowed_archive, b"stub").unwrap();
        fs::write(&outside_archive, b"secret").unwrap();

        let roots = vec![AssetRootEntry {
            path: data_root.clone(),
            kind: RootLayer::Data.label(),
            layer: RootLayer::Data,
            exists: true,
            archive_count: 0,
        }];

        let ok = resolve_extraction_source(
            "archive",
            &allowed_archive.to_string_lossy(),
            "scripts/test.psc",
            &roots,
            None,
        )
        .unwrap();
        assert_eq!(ok.0, "provider");
        assert_eq!(ok.1, "archive");
        assert_eq!(
            PathBuf::from(&ok.2),
            fs::canonicalize(&allowed_archive).unwrap()
        );

        let outside_err = resolve_extraction_source(
            "archive",
            &outside_archive.to_string_lossy(),
            "scripts/test.psc",
            &roots,
            None,
        )
        .unwrap_err();
        assert_eq!(outside_err.kind, "ProviderNotAllowed");

        let traversal = data_root.join("..").join("Secret").join("outside_archive.txt");
        let trav_err = resolve_extraction_source(
            "archive",
            &traversal.to_string_lossy(),
            "scripts/test.psc",
            &roots,
            None,
        )
        .unwrap_err();
        assert_eq!(trav_err.kind, "ProviderNotAllowed");
    }
}
