use super::*;
use crate::workspace_target::WorkspaceTarget;
use radicle_ffi::records::RecordInfo;
use tempfile::tempdir;

#[test]
fn resolve_data_dir_prefers_the_requested_folder_over_settings() {
    let dir = resolve_data_dir("D:/Picked", "C:/Saved", "C:/FO4").expect("data dir");
    assert_eq!(dir, PathBuf::from("D:/Picked"));
    let saved = resolve_data_dir("", "C:/Saved", "C:/FO4").expect("data dir");
    assert_eq!(saved, PathBuf::from("C:/Saved"));
    let derived = resolve_data_dir("", "", "C:/FO4").expect("data dir");
    assert_eq!(derived, PathBuf::from("C:/FO4").join("Data"));
    assert!(resolve_data_dir("", "", "").is_err());
}

#[test]
fn append_ccc_implicit_masters_propagates_read_error() {
    let root = tempdir().unwrap();
    let data_dir = root.path().join("Data");
    fs::create_dir_all(&data_dir).unwrap();
    let manifest_path = root.path().join("Game.ccc");
    fs::write(&manifest_path, b"MOCK").unwrap();

    let mut masters = vec!["Base.esm".to_string()];
    let err = append_ccc_implicit_masters(&data_dir, &mut masters, |_| {
        Err(radicle_ffi::RadicleError::Api {
            status: radicle_ffi::RadicleStatus::IoError,
            detail: "permission denied".to_string(),
        })
    })
    .unwrap_err();
    assert_eq!(err.kind, "CccReadFailed");
    assert_eq!(masters, vec!["Base.esm".to_string()]);

    append_ccc_implicit_masters(&data_dir, &mut masters, |_| {
        Ok(vec!["ClubA.esl".to_string()])
    })
    .unwrap();
    assert_eq!(masters, vec!["Base.esm".to_string(), "ClubA.esl".to_string()]);
}

#[test]
fn require_active_data_plugins_rejects_empty_resolution() {
    let dir = tempdir().unwrap();
    let disabled_path = dir.path().join("Disabled.esp");
    fs::write(&disabled_path, b"MOCK").unwrap();

    let rows = vec![
        "Disabled.esp\t0\t0\t0".to_string(),
        "Missing.esp\t1\t0\t0".to_string(),
    ];
    let err = require_active_data_plugins(dir.path(), &rows).unwrap_err();
    assert_eq!(err.kind, "NoActivePlugins");
    assert!(err.message.contains("1 missing"));
}

#[test]
fn select_active_data_plugins_skips_unchecked_and_counts_missing() {
    let dir = tempdir().unwrap();
    let active_existing = dir.path().join("BaseMaster.esm");
    let unchecked_existing = dir.path().join("Disabled.esp");
    fs::write(&active_existing, b"MOCK").unwrap();
    fs::write(&unchecked_existing, b"MOCK").unwrap();

    let rows = vec![
        "BaseMaster.esm\t1\t1\t0".to_string(),
        "Disabled.esp\t0\t0\t0".to_string(),
        "Missing.esp\t1\t0\t0".to_string(),
    ];
    let (paths, missing) = select_active_data_plugins(dir.path(), &rows);
    assert_eq!(paths, vec![active_existing]);
    assert_eq!(missing, 1);
}

#[test]
fn resolve_mo2_active_plugin_paths_preserves_profile_order_and_skips_inactive() {
    let implicit = vec!["BaseGame.esm".to_string(), "OfficialDlc.esm".to_string()];
    let plugin_rows = vec![
        "ZMaster.esm\t1\t1".to_string(),
        "Inactive.esp\t0\t2".to_string(),
        "AChild.esp\t1\t3".to_string(),
    ];
    let path_rows = vec![
        "achild.esp\t/mods/a/AChild.esp".to_string(),
        "basegame.esm\t/data/BaseGame.esm".to_string(),
        "inactive.esp\t/mods/i/Inactive.esp".to_string(),
        "zmaster.esm\t/data/ZMaster.esm".to_string(),
    ];
    let ordered = resolve_mo2_active_plugin_paths(&implicit, &plugin_rows, &path_rows);
    assert_eq!(
        ordered,
        vec![
            PathBuf::from("/data/BaseGame.esm"),
            PathBuf::from("/data/ZMaster.esm"),
            PathBuf::from("/mods/a/AChild.esp"),
        ]
    );

    let empty_profile = resolve_mo2_active_plugin_paths(&implicit, &[], &path_rows);
    assert_eq!(empty_profile, vec![PathBuf::from("/data/BaseGame.esm")]);
}

#[test]
fn mo2_implicit_masters_always_prepends_base_game_master() {
    let from_dlc_only = mo2_implicit_masters(vec!["DLCRobot.esm".to_string()]);
    assert_eq!(from_dlc_only, vec!["Fallout4.esm", "DLCRobot.esm"]);

    let already_has_base = mo2_implicit_masters(vec![
        "fallout4.esm".to_string(),
        "DLCCoast.esm".to_string(),
    ]);
    assert_eq!(already_has_base, vec!["Fallout4.esm", "DLCCoast.esm"]);

    let path_rows = vec![
        "fallout4.esm\t/stock/Data/Fallout4.esm".to_string(),
        "dlcrobot.esm\t/stock/Data/DLCRobot.esm".to_string(),
    ];
    let ordered = resolve_mo2_active_plugin_paths(&from_dlc_only, &[], &path_rows);
    assert_eq!(
        ordered,
        vec![
            PathBuf::from("/stock/Data/Fallout4.esm"),
            PathBuf::from("/stock/Data/DLCRobot.esm"),
        ]
    );
}

#[test]
fn extract_mo2_profile_reads_positional_first_field() {
    let fields = vec![
        "Default".to_string(),
        "C:/Game".to_string(),
        "C:/Game/Data".to_string(),
    ];
    assert_eq!(extract_mo2_profile(&fields).as_deref(), Some("Default"));
    assert_eq!(extract_mo2_profile(&["".to_string()]), None);
}

#[test]
fn mo2_status_detects_stale_load_order_and_config_changes() {
    let dir = tempdir().unwrap();
    let profile_dir = dir.path().join("profiles").join("Default");
    fs::create_dir_all(&profile_dir).unwrap();
    let ini = dir.path().join("ModOrganizer.ini");
    let plugins_txt = profile_dir.join("plugins.txt");
    fs::write(&ini, "selected_profile=Default\n").unwrap();
    fs::write(&plugins_txt, "*PluginA\n").unwrap();

    let runtime = RadicleRuntime::without_library();
    {
        let mut guard = runtime.env_state.write().unwrap();
        guard.watched_files =
            capture_mo2_watch_files(dir.path(), &dir.path().join("profiles"), "Default");
    }
    let target = AppInteropTarget::new(runtime, Arc::new(RwLock::new(Settings::default())));

    let fresh = target.invoke("GetMo2Status", &[]).unwrap();
    assert_eq!(fresh["stale"], false);
    assert_eq!(fresh["staleConfig"], false);
    assert_eq!(fresh["staleLoadOrder"], false);

    fs::write(&plugins_txt, "*PluginA\n*PluginB\n").unwrap();
    let stale = target.invoke("GetMo2Status", &[]).unwrap();
    assert_eq!(stale["stale"], true);
    assert_eq!(stale["staleConfig"], false);
    assert_eq!(stale["staleLoadOrder"], true);
}

#[test]
fn format_assembly_findings_separates_skipped_plugins_from_warnings() {
    let findings = vec![
        "skipped_unreadable\tBroken.esp\tbad header".to_string(),
        "missing_master\tPatch.esp\tmissing Base.esm".to_string(),
    ];
    let (errors, warnings) = format_assembly_findings(&findings);
    assert_eq!(
        errors,
        vec![json!({ "plugin": "Broken.esp", "error": "bad header" })]
    );
    assert_eq!(warnings.len(), 1);
}

fn target_with(dialogs: Arc<dyn FileDialogs>, mo2: &str) -> AppInteropTarget {
    let settings = Settings {
        mo2_instance_path: mo2.to_string(),
        ..Settings::default()
    };
    AppInteropTarget::new(
        RadicleRuntime::without_library(),
        Arc::new(RwLock::new(settings)),
    )
    .with_dialogs(dialogs)
}

#[test]
fn cancel_load_stops_only_a_running_load() {
    let target = target_with(dialogs::no_dialogs(), "");
    let cancel = || target.invoke("CancelLoad", &[]).unwrap()["cancelled"].clone();
    assert_eq!(cancel(), json!(false));
    let result = target.cancellable_load(|| {
        assert_eq!(cancel(), json!(true));
        target.claim_commit()
    });
    assert_eq!(result.unwrap_err().kind, "Cancelled");
    assert_eq!(cancel(), json!(false));
    target
        .cancellable_load(|| {
            target.claim_commit()?;
            assert_eq!(cancel(), json!(false));
            Ok(())
        })
        .unwrap();
}

#[test]
fn cancel_load_leaves_the_loaded_environment_unchanged() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let dir = tempdir().unwrap();
    let path = dir.path().join("Patch.esp");
    lib.make_empty_plugin("Patch.esp").unwrap().write_file(&path).unwrap();
    let cancel = std::sync::atomic::AtomicI32::new(1);
    let error = lib.load_env_cancellable(&[&path], &cancel).err().unwrap();
    assert_eq!(env_load_error(error).kind, "Cancelled");
    assert!(lib.load_env(&[&path]).is_ok());
}

#[test]
fn mo2_profiles_dir_prefers_the_directory_radicle_resolved() {
    let instance = Path::new("mo2");
    let mut fields = vec![String::new(); 7];
    assert_eq!(mo2_profiles_dir(instance, &fields), instance.join("profiles"));
    fields[6] = "elsewhere/profiles".to_string();
    assert_eq!(mo2_profiles_dir(instance, &fields), PathBuf::from("elsewhere/profiles"));
}

#[test]
fn browse_for_mo2_folder_requires_a_profiles_directory() {
    let dir = tempfile::tempdir().unwrap();
    let valid = dir.path().join("mo2");
    fs::create_dir_all(valid.join("profiles")).unwrap();
    let bare = dir.path().join("bare");
    fs::create_dir_all(&bare).unwrap();
    let scripted = |path: &Path| -> Arc<dyn FileDialogs> {
        Arc::new(dialogs::ScriptedDialogs {
            folder: Some(path.to_string_lossy().into_owned()),
            file: None,
        })
    };
    let ok = target_with(scripted(&valid), "").invoke("BrowseForMo2Folder", &[]).unwrap();
    assert_eq!(ok, Value::String(valid.to_string_lossy().into_owned()));
    let rejected = target_with(scripted(&bare), "").invoke("BrowseForMo2Folder", &[]);
    assert_eq!(rejected.unwrap_err().kind, "InvalidMo2Folder");
    let cancelled = target_with(
        Arc::new(dialogs::ScriptedDialogs { folder: None, file: None }),
        "",
    )
    .invoke("BrowseForMo2Folder", &[])
    .unwrap();
    assert_eq!(cancelled, Value::String(String::new()));
    let headless = target_with(dialogs::no_dialogs(), "").invoke("BrowseForMo2Folder", &[]);
    assert_eq!(headless.unwrap_err().kind, "FileDialogUnavailable");
}

#[test]
fn tree_path_helpers_match_the_classic_format() {
    assert_eq!(split_tree_path("Mod.esp"), ("Mod.esp", None));
    assert_eq!(split_tree_path("Mod.esp/WEAP (12)"), ("Mod.esp", Some("WEAP")));
    assert_eq!(split_tree_path("Mod.esp\\WEAP (12)"), ("Mod.esp", Some("WEAP")));
    let key = format!("{:06X}:Mod.esp", 0xABCD);
    assert_eq!(open_record_key(&format!("Mod.esp/WEAP (1)/{key}")), key);
    assert_eq!(open_record_key("00ABCD"), "");
}

#[test]
fn tree_rows_group_by_signature_and_skip_the_header() {
    let record = |sig: &str, id: u32| RecordInfo {
        owner_plugin: "Mod.esp".to_string(),
        local_id: id,
        signature: sig.to_string(),
        plugin_index: 0,
        record_flags: 0,
        deleted: false,
        editor_id: None,
        name_kind: radicle_ffi::records::RadicleNameKind::Absent,
        name_text: None,
        name_string_id: 0,
        model_path: None,
        has_bounds: false,
        bounds_min: [0; 3],
        bounds_max: [0; 3],
    };
    let records = vec![record("TES4", 0), record("WEAP", 1), record("WEAP", 2), record("ARMO", 3)];
    let tree = PluginTree::new(records);
    let rows = tree.signature_rows("C:/Mod.esp");
    assert_eq!(rows.len(), 2);
    assert_eq!(rows[0]["Key"], "ARMO (1)");
    assert_eq!(rows[1]["Key"], "WEAP (2)");
    let children = tree.record_rows("C:/Mod.esp", "WEAP");
    assert_eq!(children.len(), 2);
    assert_eq!(children[0]["Key"], "000001:Mod.esp");
    assert_eq!(children[0]["IsRecordNode"], true);
}

// Detects: a plugin row without the tree fields draws no expander, so Records shows only "File Header".
#[test]
fn a_loaded_plugin_row_opens_to_its_record_types_and_records() {
    let dir = tempdir().unwrap();
    let file = dir.path().join("Patch.esp");
    let runtime = RadicleRuntime::from_discovery(None, None);
    runtime.env_state.write().unwrap().plugins.push(radicle_ffi::EnvPluginInfo {
        filename: "Patch.esp".into(),
        path: file.to_string_lossy().into_owned(),
        kind: RadiclePluginKind::Full,
        master_flag: false,
        localized: false,
        master_count: 0,
        unresolved_master_count: 0,
    });
    let target = AppInteropTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default())));
    let call = |method: &str, args: &[Value]| -> Value {
        serde_json::from_str(target.invoke(method, args).unwrap().as_str().unwrap()).unwrap()
    };

    let row = call("GetPlugins", &[])[0].clone();
    assert_eq!(row["IsRecordNode"], false);
    assert_eq!(row["HasChildren"], true);
    assert_eq!(row["ConflictStatus"], 0);
    assert_eq!(row["FilePath"], json!(file.to_string_lossy()));

    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let mut plugin = lib.make_empty_plugin("Patch.esp").unwrap();
    plugin.create_record("ARMO", "Sample").unwrap();
    plugin.write_file(&file).unwrap();
    runtime.env_state.write().unwrap().env = Some(lib.load_env(&[&file]).unwrap());

    let types = call("GetChildren", std::slice::from_ref(&row["Key"]));
    assert_eq!(types[0]["Key"], "ARMO (1)");
    assert_eq!(types[0]["HasChildren"], true);
    let records = call("GetChildren", &[json!("Patch.esp\\ARMO (1)")]);
    assert_eq!(records[0]["IsRecordNode"], true);
}

#[test]
fn explorer_calls_without_an_environment_report_unavailable() {
    let target = target_with(dialogs::no_dialogs(), "");
    assert_eq!(target.invoke("GetChildren", &[Value::String(String::new())]).unwrap(), "[]");
    let err = target.invoke("GetChildren", &[Value::String("Mod.esp".into())]).unwrap_err();
    assert_eq!(err.kind, "PluginBackendUnavailable");
    assert_eq!(target.invoke("ScanConflicts", &[]).unwrap_err().kind, "PluginBackendUnavailable");
    assert_eq!(
        target.invoke("OpenRecord", &[Value::String("A/B/0001:X.esp".into())]).unwrap(),
        "0001:X.esp"
    );
}

#[test]
fn unsaved_sessions_are_reported_as_pending() {
    let dir = tempdir().unwrap();
    let settings = Arc::new(RwLock::new(Settings {
        output_folder: dir.path().to_string_lossy().into_owned(),
        ..Settings::default()
    }));
    let runtime = RadicleRuntime::from_discovery(None, None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let file = dir.path().join("Patch.esp");
    lib.make_empty_plugin("Patch.esp").unwrap().write_file(&file).unwrap();
    runtime.env_state.write().unwrap().plugins.push(radicle_ffi::EnvPluginInfo {
        filename: "Patch.esp".into(),
        path: file.to_string_lossy().into_owned(),
        kind: RadiclePluginKind::Full,
        master_flag: false,
        localized: false,
        master_count: 0,
        unresolved_master_count: 0,
    });
    let sessions = Arc::new(SessionStore::default());
    let workspace = WorkspaceTarget::with_sessions(runtime.clone(), settings.clone(), sessions.clone());
    let target = AppInteropTarget::new(runtime.clone(), settings).with_sessions(sessions);
    let pending = || {
        let rows = target.invoke("GetPlugins", &[]).unwrap();
        let rows: Value = serde_json::from_str(rows.as_str().unwrap()).unwrap();
        let status = target.invoke("GetMo2Status", &[]).unwrap();
        (rows[0]["Pending"].clone(), status["pendingPlugins"].clone())
    };
    let path = json!(file.to_string_lossy());

    workspace.invoke("OpenPlugin", std::slice::from_ref(&path)).unwrap();
    assert_eq!(pending(), (json!(false), json!([])));
    workspace.invoke("CreateRecord", &[path, json!("ARMO"), json!("Sample")]).unwrap();
    assert_eq!(pending(), (json!(true), json!(["Patch.esp"])));
}
