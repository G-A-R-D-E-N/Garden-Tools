use std::path::Path;
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};
use tempfile::tempdir;

use super::{is_hkx_name, limit_rows};
use crate::hkx_target::HkxTarget;
use crate::rpc::RpcTarget;
use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
use crate::settings::Settings;

fn hkx(data: &Path) -> HkxTarget {
    let runtime = RadicleRuntime {
        library: None,
        load_error: None,
        env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
    };
    let mut settings = Settings::default();
    settings.output_folder = data.to_string_lossy().into_owned();
    HkxTarget::new(runtime, Arc::new(RwLock::new(settings)))
}

fn text(path: &Path) -> Value {
    json!(path.to_string_lossy())
}

#[test]
fn a_save_name_must_be_hkx_and_never_a_stream() {
    for good in ["a.hkx", "dir/B.HKX"] {
        assert!(is_hkx_name(Path::new(good)), "{good}");
    }
    for bad in ["a.esp", "a", "a.hkx.", "a.hkx.esm", "Plugin.esp:a.hkx"] {
        assert!(!is_hkx_name(Path::new(bad)), "{bad}");
    }
}

#[test]
fn mapper_rows_and_chains_are_cut_to_the_limit_and_totals_stay() {
    let mut reply = json!({ "mappers": [{ "rows": [1, 2, 3], "chains": [1, 2], "row_total": 3 }] });
    limit_rows(&mut reply, 1);
    assert_eq!(reply["mappers"][0], json!({ "rows": [1], "chains": [1], "row_total": 3 }));
}

#[test]
fn graph_and_mapper_calls_guard_every_path_before_radicle() {
    let allowed = tempdir().unwrap();
    let outside = tempdir().unwrap();
    let source = allowed.path().join("a.hkx");
    let other = allowed.path().join("b.hkx");
    let plugin = allowed.path().join("a.esp");
    let stray = outside.path().join("stray.hkx");
    for file in [&source, &other, &plugin, &stray] {
        std::fs::write(file, b"x").unwrap();
    }
    let target = hkx(allowed.path());
    let failed = |method: &str, args: &[Value]| target.invoke(method, args).unwrap_err().kind;
    let edits = json!("[{}]");

    for method in ["ReadBehaviorAuthoring", "EditBehaviorGraph", "ReadMappers", "EditMapper"] {
        assert_eq!(failed(method, &[text(&stray)]), "PathOutsideAllowedRoots", "{method}");
    }
    let save = |out: &Path, overwrite: bool| {
        let behavior = failed("EditBehaviorGraph", &[text(&source), edits.clone(), text(out), json!(overwrite)]);
        let mapper = failed("EditMapper", &[text(&source), json!(0), edits.clone(), text(out), json!(overwrite)]);
        assert_eq!(behavior, mapper, "{}", out.display());
        behavior
    };
    assert_eq!(save(&plugin, true), "InvalidPath");
    assert_eq!(save(&outside.path().join("new.hkx"), false), "OutputDirNotAllowed");
    assert_eq!(save(&other, false), "OutputExists");
    assert_eq!(save(&source, false), "OutputExists");
    assert_eq!(save(&source, true), "RadicleUnavailable");
    assert_eq!(save(&allowed.path().join("new.hkx"), false), "RadicleUnavailable");
}
