use std::path::PathBuf;

use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};
use serde_json::json;

use super::{iso_utc, parse_params};
use crate::debug_tools_env::scratch_folder;
use crate::debug_tools_host::changed_since_load;
use crate::debug_tools_table::{find, TOOLS};
use crate::record_index::FileStamp;
use crate::runtime::LoadedEnvironmentState;

#[test]
fn writing_tools_need_an_output_folder_and_reject_unknown_params() {
    let tool = find("plugin.roundtrip").unwrap();
    let missing = parse_params(tool, Some(&json!(r#"{"plugin":"A.esp"}"#))).unwrap_err();
    assert_eq!(missing.kind, "BadParams");
    assert!(parse_params(tool, Some(&json!({ "plugin": "A.esp", "outputDir": "C:/x", "extra": "1" }))).is_err());
    assert!(parse_params(tool, Some(&json!({ "plugin": "A.esp", "outputDir": "C:/x" }))).is_ok());
}

#[test]
fn scratch_folder_stays_out_of_protected_folders() {
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    let out = dir.path().join("out");
    std::fs::create_dir_all(data.join("sub")).unwrap();
    std::fs::create_dir(&out).unwrap();
    let protected = vec![data.clone()];
    assert!(scratch_folder(&data.join("sub"), &protected, "1").is_err());
    assert!(scratch_folder(&PathBuf::from("relative"), &protected, "1").is_err());
    let target = scratch_folder(&out, &protected, "1").unwrap();
    assert!(target.ends_with("debugtools-1"));
    assert!(!target.exists());
}

#[test]
fn tool_ids_are_unique_and_times_are_iso() {
    for tool in TOOLS {
        assert_eq!(TOOLS.iter().filter(|other| other.id == tool.id).count(), 1, "{}", tool.id);
    }
    assert_eq!(iso_utc(0), "1970-01-01T00:00:00.000Z");
    assert_eq!(iso_utc(1_709_164_800_123), "2024-02-29T00:00:00.123Z");
}

#[test]
fn plugins_rewritten_or_unstamped_since_load_are_reported() {
    let dir = tempfile::tempdir().unwrap();
    let mut state = LoadedEnvironmentState::default();
    for name in ["Same.esp", "Rewritten.esp", "Unstamped.esp"] {
        let path = dir.path().join(name);
        std::fs::write(&path, b"old").unwrap();
        state.plugin_stamps.push((name != "Unstamped.esp").then(|| FileStamp::capture(&path)));
        state.plugins.push(EnvPluginInfo {
            filename: name.into(),
            path: path.to_string_lossy().into_owned(),
            kind: RadiclePluginKind::Full,
            master_flag: false,
            localized: false,
            master_count: 0,
            unresolved_master_count: 0,
        });
    }
    std::fs::write(dir.path().join("Rewritten.esp"), b"longer").unwrap();
    assert_eq!(changed_since_load(&state), ["Rewritten.esp", "Unstamped.esp"]);
}
