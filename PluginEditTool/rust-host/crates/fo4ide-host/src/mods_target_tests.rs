use std::fs;
use std::sync::{Arc, RwLock};
use std::time::{Duration, SystemTime};

use serde_json::json;

use super::*;

fn target(output_folder: &Path) -> ModsTarget {
    let settings = Settings {
        output_folder: output_folder.to_string_lossy().into_owned(),
        ..Settings::default()
    };
    ModsTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
}

// Detects: a mod manager call that writes into any folder the caller names, outside the configured roots.
#[test]
fn instance_folders_outside_the_configured_roots_are_refused() {
    let allowed = tempfile::tempdir().unwrap();
    let outside = tempfile::tempdir().unwrap();
    let target = target(allowed.path());
    let refused = target
        .invoke("Undeploy", &[json!(outside.path().to_string_lossy())])
        .unwrap_err();
    assert_eq!(refused.kind, "OutputDirNotAllowed");
    let inside = allowed.path().join("instance");
    let reached = target.invoke("ReadInstance", &[json!(inside.to_string_lossy())]).unwrap_err();
    assert_eq!(reached.kind, "RadicleUnavailable");
}

// Detects: an archive install that fails only because the instance has no downloads folder yet.
#[test]
fn archives_unpack_into_an_instance_without_a_downloads_folder() {
    let instance = tempfile::tempdir().unwrap();
    let source = instance.path().join("mod.zip");
    fs::write(&source, b"not a zip").unwrap();
    let refused = source_folder(&source, instance.path()).unwrap_err();
    assert_eq!(refused.kind, "ArchiveUnreadable");
    assert!(instance.path().join("downloads").is_dir());
}

// Detects: a Creation Kit job reported as successful because an output from an earlier run still exists.
#[test]
fn only_outputs_written_after_the_start_count() {
    let dir = tempfile::tempdir().unwrap();
    let file = dir.path().join("PreVis.esp");
    fs::write(&file, b"x").unwrap();
    let now = SystemTime::now();
    assert!(written_since(&file, now));
    assert!(written_since(dir.path(), now));
    assert!(!written_since(&file, now + Duration::from_secs(60)));
    assert!(!written_since(&dir.path().join("missing"), now));
}
