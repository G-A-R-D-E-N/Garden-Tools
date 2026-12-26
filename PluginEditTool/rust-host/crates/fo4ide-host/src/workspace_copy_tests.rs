use super::*;
use crate::rpc::RpcTarget;

fn key(local_id: u32, plugin: &str) -> String {
    format!("{local_id:06X}:{plugin}")
}

#[test]
fn batch_items_report_bad_and_duplicate_entries() {
    let first = key(0x800, "A.esp");
    let second = key(0x801, "A.esp");
    let raw = format!(
        r#"[{{"source":"A.esp","formKey":"{first}"}},
        {{"source":"A.esp","formKey":"{first}"}},
        {{"source":"","formKey":"{second}"}},
        {{"source":"A.esp","formKey":"nonsense"}}]"#
    );
    let (items, failures) = parse_batch_items(&raw).unwrap();
    assert_eq!(items.len(), 1);
    assert_eq!(failures.len(), 3);
    assert_eq!(parse_batch_items("").unwrap_err().kind, "BatchItemsMissing");
    assert_eq!(parse_batch_items("{}").unwrap_err().kind, "InvalidBatchItems");
}

#[test]
fn batch_items_dedup_by_parsed_form_key_and_cap_the_count() {
    let raw = r#"[{"source":"A.esp","formKey":"000800:A.esp"},
        {"source":"B.esp","formKey":"0x800:a.esp"}]"#;
    let (items, failures) = parse_batch_items(raw).unwrap();
    assert_eq!(items.len(), 1);
    assert_eq!(failures.len(), 1);
    let many = vec![json!({"source": "A.esp", "formKey": key(0x800, "A.esp")}); MAX_BATCH_RECORDS + 1];
    let err = parse_batch_items(&Value::Array(many).to_string()).unwrap_err();
    assert_eq!(err.kind, "BatchTooLarge");
}

#[test]
fn batch_replies_take_the_classic_shape() {
    let parse = |reply: Value| serde_json::from_str::<Value>(reply.as_str().unwrap()).unwrap();
    let row = json!({"formKey": "k"});
    let asked = parse(batch_reply(2, 0, Vec::new(), vec![row.clone()], Vec::new()));
    assert_eq!(asked["requiresOverwrite"], true);
    assert_eq!(asked["requiresLoadOrderConfirmation"], false);
    let done = parse(batch_reply(2, 1, vec![row], Vec::new(), Vec::new()));
    assert_eq!(done["total"], 2);
    assert_eq!(done["ok"], 1);
    assert_eq!(done["failed"], 1);
    assert_eq!(done["requiresOverwrite"], false);
}

#[test]
fn only_a_localized_target_is_refused_before_the_source_is_read() {
    let root = tempfile::tempdir().unwrap();
    let data = root.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let runtime = crate::runtime::RadicleRuntime {
        library: None,
        load_error: None,
        env_state: Default::default(),
    };
    runtime.env_state.write().unwrap().plugins = ["Src.esm", "Loc.esp", "Patch.esp"]
        .map(|name| {
            std::fs::write(data.join(name), b"x").unwrap();
            radicle_ffi::EnvPluginInfo {
                filename: name.to_string(),
                path: data.join(name).to_string_lossy().into_owned(),
                kind: radicle_ffi::RadiclePluginKind::Full,
                master_flag: false,
                localized: name != "Patch.esp",
                master_count: 0,
                unresolved_master_count: 0,
            }
        })
        .to_vec();
    let mut cfg = crate::settings::Settings::default();
    cfg.data_folder = data.to_string_lossy().into_owned();
    let target = WorkspaceTarget::new(runtime, std::sync::Arc::new(std::sync::RwLock::new(cfg)));
    let kind = |into: &str| {
        let args = [json!("Src.esm"), json!(key(0x800, "Src.esm")), json!(into)];
        target.copy_as_override(&args, CopyMode::Override).unwrap_err().kind
    };

    assert_eq!(kind("Loc.esp"), "LocalizedStringsUnsupported");
    assert_eq!(kind("Patch.esp"), "RadicleUnavailable");
}

#[test]
fn a_target_flagged_localized_after_the_load_order_was_read_is_refused() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = crate::runtime::RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let root = tempfile::tempdir().unwrap();
    let data = root.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let mut cfg = crate::settings::Settings::default();
    cfg.data_folder = data.to_string_lossy().into_owned();
    let output = root.path().join("Output");
    std::fs::create_dir_all(&output).unwrap();
    cfg.output_folder = output.to_string_lossy().into_owned();
    let target = WorkspaceTarget::new(runtime, std::sync::Arc::new(std::sync::RwLock::new(cfg)));
    let patch = json!(output.join("Patch.esp").to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[patch.clone()]).unwrap();
    target.invoke("SetLocalizedFlag", &[patch.clone(), json!(true)]).unwrap();

    let args = [json!("Src.esm"), json!(key(0x800, "Src.esm")), patch];
    let err = target.copy_as_override(&args, CopyMode::Override).unwrap_err();
    assert_eq!(err.kind, "LocalizedStringsUnsupported");
}

#[test]
fn copy_status_messages_match_the_classic_wording() {
    let form_key = key(0x800, "A.esp");
    assert_eq!(
        copy_message(CopyStatus::Inserted, &form_key, "P.esp").unwrap(),
        format!("Copied {form_key} as override in P.esp.")
    );
    assert!(copy_message(CopyStatus::AlreadyExists, "k", "P.esp")
        .unwrap()
        .starts_with("EXISTS:"));
    assert!(copy_message(CopyStatus::Unknown(9), "k", "P.esp").is_err());
}

#[test]
fn dry_run_messages_start_with_the_classic_marker_and_cap_the_list() {
    let keys: Vec<String> = (0..12).map(|id| key(id, "A.esp")).collect();
    let message = dry_run_message("k", "P.esp", &keys, 2);
    assert!(message.starts_with("DRY RUN: deep copy of k would bring 12 record(s) into P.esp: "));
    assert!(message.contains(" and 2 more. 2 of them are already in P.esp."));
    assert!(!dry_run_message("k", "P.esp", &keys[..1], 0).contains("already"));
}

#[test]
fn deep_copy_limits_links_by_default_and_everything_on_request() {
    assert_eq!(over_limit(None, 900, 199), None);
    assert_eq!(over_limit(None, 201, 200), Some((201, 200)));
    assert_eq!(over_limit(Some(3), 4, 0), Some((4, 3)));
    let held = vec!["000800:a.esp".to_string()];
    assert_eq!(held_keys(&["000800:A.esp", "000801:A.esp"], &held), ["000800:A.esp"]);
}

#[test]
fn a_deep_copy_preview_writes_nothing() {
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;

    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let mut cfg = crate::settings::Settings::default();
    cfg.output_folder = data.to_string_lossy().into_owned();
    let target = WorkspaceTarget::new(runtime, std::sync::Arc::new(std::sync::RwLock::new(cfg)));
    let source = json!(data.join("Source.esp").to_string_lossy());
    let patch = json!(data.join("Patch.esp").to_string_lossy());
    for plugin in [&source, &patch] {
        target.invoke("CreateEmptyPlugin", std::slice::from_ref(plugin)).unwrap();
    }
    let payload = json!({"editorId": "PreviewKeyword"});
    let created = target.invoke("CreateRecord", &[source.clone(), json!("KYWD"), payload]).unwrap();
    let form_key = created["formKey"].clone();
    let args = |apply: bool| [source.clone(), form_key.clone(), patch.clone(), json!(apply), json!(false)];
    let patch_open = || {
        target.invoke("GetHistoryStatus", std::slice::from_ref(&patch)).unwrap()["open"].clone()
    };

    let preview = target.invoke("DeepCopyAsOverride", &args(false)).unwrap();
    assert!(preview["message"].as_str().unwrap().starts_with("DRY RUN"), "{preview}");
    assert_eq!(patch_open(), Value::Bool(false));

    target.invoke("DeepCopyAsOverride", &args(true)).unwrap();
    assert_eq!(patch_open(), Value::Bool(true));
}
