use std::path::Path;
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};
use tempfile::tempdir;

use crate::hkx_target::HkxTarget;
use crate::nif_target::NifTarget;
use crate::rpc::RpcTarget;
use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
use crate::settings::Settings;

fn runtime_without_dll() -> RadicleRuntime {
    RadicleRuntime {
        library: None,
        load_error: None,
        env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
    }
}

fn runtime_from_env() -> Option<RadicleRuntime> {
    let path = std::env::var("RADICLE_DLL_PATH").ok()?;
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(path.trim())), None);
    runtime.library.is_some().then_some(runtime)
}

fn settings_for(data: &Path, output: Option<&Path>) -> Arc<RwLock<Settings>> {
    let mut settings = Settings::default();
    settings.data_folder = data.to_string_lossy().into_owned();
    if let Some(output) = output {
        settings.output_folder = output.to_string_lossy().into_owned();
    }
    Arc::new(RwLock::new(settings))
}

fn nif(data: &Path, output: Option<&Path>) -> NifTarget {
    NifTarget::new(runtime_without_dll(), settings_for(data, output))
}

fn hkx(data: &Path) -> HkxTarget {
    HkxTarget::new(runtime_without_dll(), settings_for(data, None))
}

fn text(path: &Path) -> Value {
    json!(path.to_string_lossy().into_owned())
}

fn kind(reply: Result<Value, crate::rpc::RpcError>) -> String {
    match reply {
        Err(err) => err.kind,
        Ok(value) => payload(&value)["type"].as_str().unwrap_or("ok").to_string(),
    }
}

fn payload(value: &Value) -> Value {
    serde_json::from_str(value.as_str().expect("string payload")).expect("json payload")
}

#[test]
fn unknown_methods_report_the_target() {
    let root = tempdir().unwrap();
    let err = nif(root.path(), None).invoke("Nope", &[]).unwrap_err();
    assert_eq!(err.kind, "UnknownMethod");
    let err = hkx(root.path()).invoke("Nope", &[]).unwrap_err();
    assert_eq!(err.kind, "UnknownMethod");
}

#[test]
fn host_only_rows_are_not_yet_migrated() {
    let root = tempdir().unwrap();
    assert_eq!(nif(root.path(), None).invoke("OpenFolder", &[]).unwrap_err().kind, "InvalidArguments");
    for method in ["BrowseForFile", "BrowseForFolder", "BrowseForSave"] {
        assert_eq!(nif(root.path(), None).invoke(method, &[]).unwrap_err().kind, "FileDialogUnavailable");
        assert_eq!(hkx(root.path()).invoke(method, &[]).unwrap_err().kind, "FileDialogUnavailable");
    }
    assert_eq!(hkx(root.path()).invoke("OpenFolder", &[]).unwrap(), json!("No path."));
}

#[test]
fn read_methods_refuse_paths_outside_allowed_roots() {
    let allowed = tempdir().unwrap();
    let outside = tempdir().unwrap();
    let stray = outside.path().join("stray.nif");
    std::fs::write(&stray, b"x").unwrap();
    let hkx_stray = outside.path().join("stray.hkx");
    std::fs::write(&hkx_stray, b"x").unwrap();
    let target = nif(allowed.path(), None);
    for method in ["Inspect", "Geo", "GeoSkinned", "Tree", "CollisionInfo", "UvGet", "ReadKeys"] {
        assert_eq!(kind(target.invoke(method, &[text(&stray), json!(0)])), "PathOutsideAllowedRoots", "{method}");
    }
    let target = hkx(allowed.path());
    for method in ["Skeleton", "Summary", "SkeletonDocument", "InspectAnimation", "ReadBehaviorModel", "InspectBehavior"] {
        let err = target.invoke(method, &[text(&hkx_stray)]).unwrap_err();
        assert_eq!(err.kind, "PathOutsideAllowedRoots", "{method}");
    }
}

#[test]
fn only_staged_files_and_lod_previews_are_readable_outside_the_roots() {
    let root = tempdir().unwrap();
    let target = nif(root.path(), None);
    let staged = target.invoke("StageDroppedFile", &[json!("a.nif"), json!(crate::base64::encode(b"x"))]).unwrap();
    let staged_path = Path::new(staged.as_str().unwrap()).to_path_buf();
    assert_eq!(kind(target.invoke("Inspect", &[staged.clone()])), "RadicleUnavailable");
    let sibling = staged_path.with_file_name("other.nif");
    std::fs::write(&sibling, b"x").unwrap();
    assert_eq!(kind(target.invoke("Inspect", &[text(&sibling)])), "PathOutsideAllowedRoots");

    let previews = crate::file_guard::lod_preview_dir();
    std::fs::create_dir_all(&previews).unwrap();
    let preview = previews.join(format!("garden-lod-test-{}.bto", std::process::id()));
    std::fs::write(&preview, b"x").unwrap();
    assert_eq!(kind(target.invoke("Inspect", &[text(&preview)])), "RadicleUnavailable");
    let escaped = previews.join("..").join("stray.nif");
    assert_eq!(kind(target.invoke("Inspect", &[text(&escaped)])), "PathOutsideAllowedRoots");

    std::fs::remove_file(preview).unwrap();
    std::fs::remove_dir_all(staged_path.parent().unwrap()).unwrap();
}

#[test]
fn dot_dot_traversal_out_of_the_root_is_refused() {
    let parent = tempdir().unwrap();
    let root = parent.path().join("root");
    std::fs::create_dir_all(&root).unwrap();
    std::fs::write(parent.path().join("outside.nif"), b"x").unwrap();
    let sneaky = root.join("..").join("outside.nif");
    assert_eq!(kind(nif(&root, None).invoke("Inspect", &[text(&sneaky)])), "PathOutsideAllowedRoots");
}

#[test]
fn missing_input_inside_the_root_is_file_not_found_before_the_dll_check() {
    let root = tempdir().unwrap();
    assert_eq!(kind(nif(root.path(), None).invoke("Inspect", &[text(&root.path().join("gone.nif"))])), "FileNotFound");
    let err = hkx(root.path()).invoke("Skeleton", &[text(&root.path().join("gone.hkx"))]).unwrap_err();
    assert_eq!(err.kind, "FileNotFound");
}

#[test]
fn valid_input_without_the_dll_reports_radicle_unavailable() {
    let root = tempdir().unwrap();
    let file = root.path().join("a.nif");
    std::fs::write(&file, b"x").unwrap();
    assert_eq!(kind(nif(root.path(), None).invoke("Inspect", &[text(&file)])), "RadicleUnavailable");
    let hkx_file = root.path().join("a.hkx");
    std::fs::write(&hkx_file, b"x").unwrap();
    for method in ["Skeleton", "InspectBehavior"] {
        let err = hkx(root.path()).invoke(method, &[text(&hkx_file)]).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable", "{method}");
    }
}

#[test]
fn hkx_project_methods_guard_every_path_they_take() {
    let allowed = tempdir().unwrap();
    let outside = tempdir().unwrap();
    let plugin = allowed.path().join("a.esp");
    std::fs::write(&plugin, b"x").unwrap();
    let stray = outside.path().join("stray.esp");
    std::fs::write(&stray, b"x").unwrap();
    let away = text(outside.path());
    let target = hkx(allowed.path());
    let refused = |method: &str, args: &[Value]| {
        assert_eq!(target.invoke(method, args).unwrap_err().kind, "PathOutsideAllowedRoots", "{method}");
    };
    refused("ValidateBehaviorGraph", &[text(&stray)]);
    refused("Subgraph", &[text(&stray), json!("0x800")]);
    refused("Subgraph", &[text(&plugin), json!("0x800"), away.clone()]);
    refused("ProjectCheck", &[json!("meshes/a.hkx"), away.clone()]);
    refused("ProjectCheck", &[json!("meshes/a.hkx"), json!(""), away.clone()]);
    refused("ProjectIndex", &[away.clone()]);
}

#[test]
fn hkx_project_methods_check_their_arguments_before_radicle() {
    let root = tempdir().unwrap();
    let plugin = root.path().join("a.esp");
    std::fs::write(&plugin, b"x").unwrap();
    let target = hkx(root.path());
    let failed = |method: &str, args: &[Value]| target.invoke(method, args).unwrap_err().kind;
    for bad in ["", "0", "0x0", "+5", "-1", "12g", "0x100000000"] {
        assert_eq!(failed("Subgraph", &[text(&plugin), json!(bad)]), "InvalidFormId", "{bad}");
    }
    for good in ["0x800", "2048"] {
        assert_eq!(failed("Subgraph", &[text(&plugin), json!(good), json!("")]), "RadicleUnavailable", "{good}");
    }
    let master = root.path().join("master.esm");
    std::fs::File::create(&master).unwrap().set_len(crate::file_guard::MAX_READ_BYTES + 1).unwrap();
    assert_eq!(failed("Subgraph", &[text(&master), json!("0x800")]), "RadicleUnavailable");
    assert_eq!(failed("ProjectCheck", &[json!("  ")]), "InvalidArguments");
    assert_eq!(failed("ProjectCheck", &[json!("meshes/a.hkx"), json!(""), json!(""), json!(""), json!(2000)]), "RadicleUnavailable");
    assert_eq!(failed("ProjectIndex", &[text(root.path()), json!(""), json!(400)]), "RadicleUnavailable");
    assert_eq!(failed("ValidateBehaviorGraph", &[text(&plugin)]), "RadicleUnavailable");
}

#[test]
fn dll_gated_project_index_and_validation_report_unreadable_files() {
    let Some(runtime) = runtime_from_env() else { return };
    let root = tempdir().unwrap();
    let junk = root.path().join("junk.hkx");
    std::fs::write(&junk, b"not an hkx").unwrap();
    let target = HkxTarget::new(runtime, settings_for(root.path(), None));
    let index = target.invoke("ProjectIndex", &[text(root.path()), json!(""), json!(400)]).unwrap();
    assert_eq!(index["file_count"], 1);
    assert_eq!(index["read_count"], 0);
    assert_eq!(index["unreadable"].as_array().unwrap().len(), 1);
    assert_eq!(target.invoke("ValidateBehaviorGraph", &[text(&junk)]).unwrap_err().kind, "HkxRead");
}

#[test]
fn block_and_time_arguments_are_validated() {
    let root = tempdir().unwrap();
    let file = root.path().join("a.nif");
    std::fs::write(&file, b"x").unwrap();
    assert_eq!(kind(nif(root.path(), None).invoke("Segments", &[text(&file)])), "BlockIndexMissing");
    let target = hkx(root.path());
    let err = target.invoke("Pose", &[json!("s.hkx"), json!("a.hkx"), json!(-1.0), json!("local")]).unwrap_err();
    assert_eq!(err.kind, "InvalidTime");
    let err = target.invoke("Pose", &[json!("s.hkx"), json!("a.hkx"), json!(0.5), json!("world")]).unwrap_err();
    assert_eq!(err.kind, "InvalidSpace");
    let err = target.invoke("RootMotion", &[json!("s.hkx"), json!("a.hkx"), json!(-1)]).unwrap_err();
    assert_eq!(err.kind, "InvalidBone");
    let err = target.invoke("ExtractedMotion", &[json!("a.hkx"), json!(-0.5)]).unwrap_err();
    assert_eq!(err.kind, "InvalidTime");
}

#[test]
fn write_methods_need_an_output_inside_the_roots_and_never_replace_silently() {
    let data = tempdir().unwrap();
    let output = tempdir().unwrap();
    let outside = tempdir().unwrap();
    let input = data.path().join("in.nif");
    std::fs::write(&input, b"x").unwrap();
    let target = nif(data.path(), Some(output.path()));
    let edits = json!("[]");
    let call = |out: &Path, overwrite: bool| {
        kind(target.invoke("ApplyEdits", &[text(&input), edits.clone(), text(out), json!(""), json!(overwrite)]))
    };
    assert_eq!(kind(target.invoke("ApplyEdits", &[text(&input), edits.clone(), json!(""), json!("")])), "OutputRequired");
    assert_eq!(call(&outside.path().join("o.nif"), false), "OutputDirNotAllowed");
    assert_eq!(call(&output.path().join("..").join("escape.nif"), false), "OutputDirNotAllowed");
    assert_eq!(call(&input, false), "OutputExists");
    let taken = output.path().join("taken.nif");
    std::fs::write(&taken, b"keep").unwrap();
    assert_eq!(call(&taken, false), "OutputExists");
    assert_eq!(std::fs::read(&taken).unwrap(), b"keep");
    assert_eq!(call(&output.path().join("fresh.nif"), false), "RadicleUnavailable");
    assert!(!output.path().join("fresh.nif").exists());
}

#[test]
fn uv_transform_refuses_a_bad_channel_and_keeps_an_unconfirmed_file() {
    let root = tempdir().unwrap();
    let file = root.path().join("a.nif");
    std::fs::write(&file, b"x").unwrap();
    let target = nif(root.path(), None);
    let args = |channel: u32, out: &str| {
        vec![text(&file), json!(1), json!(channel), json!(0.0), json!(0.0), json!(1.0), json!(1.0), json!(0.0), json!(out)]
    };
    assert_eq!(kind(target.invoke("UvTransform", &args(1, ""))), "InvalidChannel");
    for channel in [0, 2] {
        let reply = target.invoke("UvTransform", &args(channel, "")).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
    }
    assert_eq!(std::fs::read(&file).unwrap(), b"x");
}

#[test]
fn resolve_asset_requires_radicle_for_extraction_and_validates_args() {
    let root = tempdir().unwrap();
    let target = nif(root.path(), None);
    assert_eq!(kind(target.invoke("ResolveAsset", &[json!("meshes/a.nif"), json!(true)])), "RadicleUnavailable");
    assert_eq!(kind(target.invoke("ResolveAsset", &[json!("  ")])), "InvalidArguments");
}

#[test]
fn dll_gated_garbage_files_fail_cleanly() {
    let Some(runtime) = runtime_from_env() else { return };
    let root = tempdir().unwrap();
    let nif_path = root.path().join("junk.nif");
    std::fs::write(&nif_path, b"not a nif").unwrap();
    let hkx_path = root.path().join("junk.hkx");
    std::fs::write(&hkx_path, b"not an hkx").unwrap();
    let settings = settings_for(root.path(), None);
    assert_eq!(kind(NifTarget::new(runtime.clone(), settings.clone()).invoke("Inspect", &[text(&nif_path)])), "NifParseFailed");
    let err = HkxTarget::new(runtime, settings).invoke("Skeleton", &[text(&hkx_path)]).unwrap_err();
    assert_eq!(err.kind, "HkxParseFailed");
}
