use std::path::PathBuf;
use std::sync::{Arc, RwLock};

use serde_json::Value;

use crate::assets_index::resolve_roots;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_session::canonicalize_workspace_path;
use crate::write_guard::{is_dangling_link, is_path_inside_directory};

pub(crate) fn i64_arg(args: &[Value], index: usize) -> Option<i64> {
    args.get(index).and_then(Value::as_i64)
}

pub(crate) fn i32_arg(args: &[Value], index: usize) -> Result<i32, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(0),
        Some(value) => value
            .as_i64()
            .and_then(|raw| i32::try_from(raw).ok())
            .ok_or_else(|| {
                RpcError::new("InvalidArgument", format!("argument {index} must be a 32-bit whole number"))
            }),
    }
}

pub(crate) fn require_library(
    runtime: &RadicleRuntime,
) -> Result<&radicle_ffi::RadicleLibrary, RpcError> {
    runtime.library.as_ref().ok_or_else(|| {
        RpcError::new(
            "RadicleUnavailable",
            "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
        )
    })
}

pub(crate) fn json_or_text(text: String) -> Value {
    serde_json::from_str(&text).unwrap_or(Value::String(text))
}

pub(crate) fn papyrus_base_roots(settings: &Arc<RwLock<Settings>>) -> Vec<String> {
    settings
        .read()
        .expect("settings lock poisoned")
        .papyrus_base_imports
        .split(';')
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_owned)
        .collect()
}

pub(crate) fn modding_roots(runtime: &RadicleRuntime, settings: &Arc<RwLock<Settings>>) -> Vec<PathBuf> {
    let cfg = settings.read().expect("settings lock poisoned").clone();
    let mut roots: Vec<PathBuf> = resolve_roots(runtime, &cfg)
        .into_iter()
        .map(|r| r.path)
        .collect();
    let extras = [
        &cfg.output_folder,
        &cfg.mo2_instance_path,
        &cfg.new_plugin_folder,
        &cfg.previs_output_folder,
    ];
    roots.extend(extras.iter().map(|s| s.trim()).filter(|s| !s.is_empty()).map(PathBuf::from));
    roots
}

pub(crate) fn allowed_roots(runtime: &RadicleRuntime, settings: &Arc<RwLock<Settings>>) -> Vec<PathBuf> {
    let mut roots = modding_roots(runtime, settings);
    roots.extend(papyrus_base_roots(settings).into_iter().map(PathBuf::from));
    roots
}

pub(crate) fn validate_in_roots(
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
    raw_path: &str,
) -> Result<PathBuf, RpcError> {
    let trimmed = raw_path.trim();
    if trimmed.is_empty() {
        return Err(RpcError::new("InvalidArguments", "Path is required"));
    }
    let candidate = PathBuf::from(trimmed);
    if candidate
        .components()
        .any(|c| matches!(c, std::path::Component::ParentDir))
    {
        return Err(RpcError::new(
            "PathOutsideAllowedRoots",
            "Paths with '..' segments are refused",
        ));
    }
    if is_dangling_link(&candidate) {
        return Err(RpcError::new(
            "PathOutsideAllowedRoots",
            format!("Refusing {}: it is a link to a missing target", candidate.display()),
        ));
    }
    let roots = allowed_roots(runtime, settings);
    if roots.is_empty() {
        return Err(RpcError::new(
            "NoAllowedRoots",
            "Configure a Data folder, MO2 instance, or output folder first",
        ));
    }
    if !roots.iter().any(|root| is_path_inside_directory(&candidate, root)) {
        return Err(RpcError::new(
            "PathOutsideAllowedRoots",
            format!(
                "Refusing {} outside configured Data/MO2/modding roots",
                candidate.display()
            ),
        ));
    }
    Ok(canonicalize_workspace_path(&candidate))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture(dir: &std::path::Path) -> (RadicleRuntime, Arc<RwLock<Settings>>) {
        let settings = Settings {
            data_folder: dir.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        (RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
    }

    #[test]
    fn i32_arg_rejects_present_values_outside_32_bits() {
        use serde_json::json;
        let args = [json!(u64::MAX), json!(4_294_967_296_i64), json!(null)];
        assert!(i32_arg(&args, 0).is_err());
        assert!(i32_arg(&args, 1).is_err());
        assert_eq!(i32_arg(&args, 2).unwrap(), 0);
        assert_eq!(i32_arg(&args, 9).unwrap(), 0);
    }

    #[cfg(unix)]
    #[test]
    fn validate_in_roots_refuses_a_dangling_link_into_a_missing_target() {
        let (data, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (runtime, settings) = fixture(data.path());
        let link = data.path().join("doc.fograph");
        std::os::unix::fs::symlink(outside.path().join("new.fograph"), &link).unwrap();
        let kind = validate_in_roots(&runtime, &settings, &link.to_string_lossy()).unwrap_err().kind;
        assert_eq!(kind, "PathOutsideAllowedRoots");
    }

    #[test]
    fn validate_in_roots_refuses_traversal_and_outside_paths() {
        let (data, other) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (runtime, settings) = fixture(data.path());
        let kind = |p: std::path::PathBuf| validate_in_roots(&runtime, &settings, &p.to_string_lossy()).unwrap_err().kind;
        assert_eq!(kind(data.path().join("..").join("escape.fograph")), "PathOutsideAllowedRoots");
        assert_eq!(kind(other.path().join("a.fograph")), "PathOutsideAllowedRoots");
    }

    #[test]
    fn validate_in_roots_returns_the_resolved_path() {
        let data = tempfile::tempdir().unwrap();
        let (runtime, settings) = fixture(data.path());
        let file = data.path().join("a.fograph");
        std::fs::write(&file, b"{}").unwrap();
        let resolved = validate_in_roots(&runtime, &settings, &file.to_string_lossy()).unwrap();
        assert!(resolved.is_absolute() && resolved.ends_with("a.fograph"));
    }
}
