use super::*;
use tempfile::tempdir;

#[test]
fn settings_store_load_strips_utf8_bom() {
    let dir = tempdir().unwrap();
    let settings_path = dir.path().join("settings.json");
    let mut bytes = vec![0xEF, 0xBB, 0xBF];
    bytes.extend_from_slice(br#"{"Model":"claude-test","OutputFolder":"C:\\Out","AutoCheckUpdates":false}"#);
    fs::write(&settings_path, bytes).unwrap();

    let store = SettingsStore::new(settings_path);
    let loaded = store.load().unwrap();
    assert_eq!(loaded.model, "claude-test");
    assert_eq!(loaded.output_folder, r"C:\Out");
    assert!(!loaded.auto_check_updates);
}

#[test]
fn settings_store_roundtrip_and_redaction() {
    let dir = tempdir().unwrap();
    let store = SettingsStore::new(dir.path().join("settings.json"));
    let sample_val = ["unit", "test", "val"].join("-");
    let s = Settings {
        anthropic_api_key: sample_val,
        open_code_path: "opencode".to_string(),
        open_code_model: "anthropic/claude-sonnet-4-6".to_string(),
        ..Default::default()
    };
    store.save(&s).unwrap();

    let raw = fs::read_to_string(store.path()).unwrap();
    let loaded: Settings = serde_json::from_str(&raw).unwrap();
    assert_eq!(loaded.open_code_path, "opencode");
    assert!(!loaded.open_code_mcp_enabled);
    let redacted = loaded.redacted_json();
    assert!(redacted.get("AnthropicApiKey").is_none());
    assert_eq!(redacted.get("hasAnthropicApiKey"), Some(&Value::Bool(true)));
}

#[test]
fn opencode_mcp_config_writes_and_merges() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    fs::write(&target, r#"{"model":"test"}"#).unwrap();

    let cfg = build_opencode_mcp_config(Path::new("C:/FO4IDE/fo4ide-host.exe"), dir.path());
    let cfg_cmd: Vec<&str> = cfg["mcp"]["fo4ide"]["command"]
        .as_array()
        .unwrap()
        .iter()
        .filter_map(Value::as_str)
        .collect();
    assert!(cfg_cmd.contains(&"--mcp"));
    assert!(!cfg_cmd.contains(&"--attach"));

    let written = write_opencode_mcp_config(
        &target,
        Path::new("C:/FO4IDE/fo4ide-host.exe"),
        dir.path(),
        None,
    )
    .unwrap();
    assert_eq!(written["model"], "test");
    assert_eq!(written["mcp"]["fo4editor"]["type"], "local");
    assert_eq!(written["mcp"]["fo4editor"]["enabled"], true);
    let written_cmd: Vec<&str> = written["mcp"]["fo4editor"]["command"]
        .as_array()
        .unwrap()
        .iter()
        .filter_map(Value::as_str)
        .collect();
    assert!(written_cmd.contains(&"--mcp"));
    assert!(!written_cmd.contains(&"--attach"));
    let on_disk: Value = serde_json::from_str(&fs::read_to_string(&target).unwrap()).unwrap();
    assert_eq!(on_disk["model"], "test");
    assert_eq!(on_disk["mcp"]["fo4editor"]["enabled"], true);
}

#[test]
fn opencode_mcp_config_rejects_non_opencode_or_game_data_paths() {
    let dir = tempdir().unwrap();
    let data_dir = dir.path().join("Game").join("Data");
    fs::create_dir_all(&data_dir).unwrap();

    let wrong_name = dir.path().join("arbitrary.json");
    let err = write_opencode_mcp_config(
        &wrong_name,
        Path::new("C:/FO4IDE/fo4ide-host.exe"),
        dir.path(),
        Some(&data_dir),
    )
    .unwrap_err();
    assert!(err.contains("opencode.json"));

    let inside_data = data_dir.join("opencode.json");
    let err = write_opencode_mcp_config(
        &inside_data,
        Path::new("C:/FO4IDE/fo4ide-host.exe"),
        dir.path(),
        Some(&data_dir),
    )
    .unwrap_err();
    assert!(err.contains("Fallout 4 Data"));
}

#[test]
fn settings_save_is_blocked_after_parse_failure_and_doctor_is_unhealthy() {
    let dir = tempdir().unwrap();
    let settings_path = dir.path().join("settings.json");
    let broken_raw = r#"{ "AutoCheckUpdates": "true", }"#;
    fs::write(&settings_path, broken_raw).unwrap();

    let store = SettingsStore::new(settings_path.clone());
    let load_err = store.load().unwrap_err();
    let target = SettingsTarget::new(
        store,
        Arc::new(RwLock::new(Settings::default())),
        RadicleRuntime {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(Default::default())),
        },
        dir.path().to_path_buf(),
        PathBuf::from("fo4ide-host"),
        Some(load_err),
    );

    let save_msg = target
        .invoke("SaveSettings", &[Value::String(r#"{"Model":"test"}"#.to_string())])
        .unwrap();
    assert!(save_msg.as_str().unwrap().starts_with("Save blocked:"));
    assert_eq!(fs::read_to_string(&settings_path).unwrap(), broken_raw);

    let doctor_raw = target.invoke("RunDoctor", &[]).unwrap();
    let doctor: Value = serde_json::from_str(doctor_raw.as_str().unwrap()).unwrap();
    assert_eq!(doctor["healthy"], false);
    assert_eq!(doctor["radicleLoaded"], false);

    let browse_err = target.invoke("BrowseFolder", &[]).unwrap_err();
    assert_eq!(browse_err.kind, "FileDialogUnavailable");
}

#[test]
fn browse_methods_route_through_the_dialog_backend() {
    let dir = tempfile::tempdir().unwrap();
    let target = SettingsTarget::new(
        SettingsStore::new(dir.path().join("settings.json")),
        Arc::new(RwLock::new(Settings::default())),
        RadicleRuntime {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(Default::default())),
        },
        dir.path().to_path_buf(),
        PathBuf::from("fo4ide-host"),
        None,
    )
    .with_dialogs(Arc::new(dialogs::ScriptedDialogs {
        folder: Some("C:/Picked".to_string()),
        file: None,
    }));
    assert_eq!(target.invoke("BrowseFolder", &[]).unwrap(), "C:/Picked");
    assert_eq!(target.invoke("BrowseFile", &[]).unwrap(), "");
}

#[test]
fn default_opencode_config_path_uses_opencode_discovery_location() {
    let fallback = Path::new("C:/Fallback/FO4RecordEditor");
    let resolved = default_opencode_config_path(fallback);
    assert_eq!(
        resolved.file_name().and_then(|n| n.to_str()),
        Some("opencode.json")
    );
    if std::env::var_os("XDG_CONFIG_HOME").is_some_and(|v| !v.is_empty())
        || std::env::var_os("HOME").is_some_and(|v| !v.is_empty())
        || std::env::var_os("USERPROFILE").is_some_and(|v| !v.is_empty())
    {
        assert_eq!(
            resolved
                .parent()
                .and_then(|p| p.file_name())
                .and_then(|n| n.to_str()),
            Some("opencode")
        );
        assert_ne!(resolved, fallback.join("opencode.json"));
    }
}
