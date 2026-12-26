use std::path::Path;
use std::sync::{Arc, RwLock};

use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};
use serde_json::{json, Value};
use tempfile::tempdir;

use super::WorkspaceTarget;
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

fn target_with(runtime: RadicleRuntime, data: &Path) -> WorkspaceTarget {
    let mut cfg = Settings::default();
    cfg.output_folder = data.to_string_lossy().into_owned();
    WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)))
}

fn loaded(path: &Path) -> EnvPluginInfo {
    EnvPluginInfo {
        filename: path.file_name().unwrap().to_string_lossy().into_owned(),
        path: path.to_string_lossy().into_owned(),
        kind: RadiclePluginKind::Full,
        master_flag: false,
        localized: false,
        master_count: 0,
        unresolved_master_count: 0,
    }
}

#[test]
fn bare_names_of_loaded_plugins_resolve_and_keep_the_roots_guard() {
    let root = tempdir().unwrap();
    let outside = tempdir().unwrap();
    let data = root.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let inside = data.join("Patch.esp");
    let escaped = outside.path().join("Away.esp");
    std::fs::write(&inside, b"x").unwrap();
    std::fs::write(&escaped, b"x").unwrap();
    let runtime = runtime_without_dll();
    runtime.env_state.write().unwrap().plugins = vec![loaded(&inside), loaded(&escaped)];
    let target = target_with(runtime, &data);
    let kind = |method: &str, name: &str| {
        target.invoke(method, &[json!(name), json!("")]).unwrap_err().kind
    };

    assert_eq!(kind("SavePlugin", "patch.esp"), "PluginNotOpen");
    assert_eq!(kind("OpenPlugin", "Patch.esp"), "RadicleUnavailable");
    assert_eq!(kind("SavePlugin", "Away.esp"), "PathNotAllowed");
    assert_eq!(kind("SavePlugin", &escaped.to_string_lossy()), "PathNotAllowed");
    assert_eq!(kind("OpenPlugin", "Missing.esp"), "PluginNotLoaded");
}

#[test]
fn a_bare_name_saves_the_open_session() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let path = data.join("Patch.esp");
    let target = target_with(runtime, &data);
    let full = json!(path.to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
    target.invoke("OpenPlugin", &[full]).unwrap();

    let saved = target.invoke("SavePlugin", &[json!("Patch.esp"), json!(""), json!(true)]).unwrap();
    assert_eq!(saved["ok"], Value::Bool(true));
    assert_eq!(saved["name"], "Patch.esp");
    assert_eq!(saved["plugin"], "Patch.esp");
    let history = target.invoke("GetHistoryStatus", &[json!("Patch.esp")]).unwrap();
    assert_eq!(history["open"], Value::Bool(true));
}

#[test]
fn a_link_write_adds_the_loaded_owner_as_a_master() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let path = data.join("Patch.esp");
    let base = data.join("Base.esm");
    let other = data.join("Other.esm");
    lib.make_empty_plugin("Base.esm").unwrap().write_file(&base).unwrap();
    lib.make_empty_plugin("Other.esm").unwrap().write_file(&other).unwrap();
    let env = lib.load_env(&[&base, &other]).unwrap();
    {
        let mut guard = runtime.env_state.write().unwrap();
        guard.plugins = env.all_plugins().unwrap();
        guard.env = Some(env);
    }
    let target = target_with(runtime, &data);
    let full = json!(path.to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
    target.invoke("OpenPlugin", &[full.clone()]).unwrap();
    let list = target
        .invoke("CreateRecord", &[full.clone(), json!("FLST"), json!({ "editorId": "Links" })])
        .unwrap();
    let key = list["formKey"].clone();
    let add = |item: &str| {
        target.invoke("AddListItem", &[full.clone(), key.clone(), json!("FLST\\Items"), json!(item)])
    };
    let masters = || {
        let sessions = target.sessions.lock().unwrap();
        let session = sessions.values().next().unwrap();
        session.plugin.masters().unwrap()
    };

    assert!(add("000800:Away.esm").is_err());
    assert!(masters().is_empty());
    let env = target.runtime.env_state.write().unwrap().env.take();
    let refused = add("000800:Base.esm").unwrap_err().message;
    assert_eq!(refused, "Load order is not loaded, so master Base.esm cannot be added");
    target.runtime.env_state.write().unwrap().env = env;
    add("000800:Base.esm").unwrap();
    assert_eq!(masters(), ["Base.esm"]);
    target
        .invoke(
            "SetRecordField",
            &[full.clone(), key.clone(), json!("FLST\\Items"), json!("000800:Other.esm"), json!(0)],
        )
        .unwrap();
    assert_eq!(masters(), ["Base.esm", "Other.esm"]);

    std::fs::create_dir(data.join("Twin")).unwrap();
    let twin = json!(data.join("Twin").join("Patch.esp").to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[twin.clone()]).unwrap();
    target.invoke("OpenPlugin", &[twin]).unwrap();
    add("000801:Base.esm").unwrap();
}

#[test]
fn an_edit_of_an_open_official_plugin_is_refused_before_it_runs() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let base = data.join("Base.esm");
    let official = data.join("DLCCoast.esm");
    let target = target_with(runtime, &data);
    target.invoke("CreateEmptyPlugin", &[json!(base.to_string_lossy())]).unwrap();
    std::fs::copy(&base, &official).unwrap();
    target.invoke("OpenPlugin", &[json!(official.to_string_lossy())]).unwrap();

    let lib = target.require_library().unwrap();
    let err = target
        .edit_open_plugin(lib, "DLCCoast.esm", "EditFailed", |_| -> Result<(), String> { panic!("edited") })
        .unwrap_err();
    assert_eq!(err.kind, "PluginReadOnly");
}

#[test]
fn only_a_delete_scan_sees_a_clean_open_plugin_outside_the_load_order() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let base = data.join("Base.esm");
    let extra = data.join("Extra.esp");
    let env_state = runtime.env_state.clone();
    let target = target_with(runtime, &data);
    for path in [&base, &extra] {
        target.invoke("CreateEmptyPlugin", &[json!(path.to_string_lossy())]).unwrap();
    }
    target.invoke("OpenPlugin", &[json!(extra.to_string_lossy())]).unwrap();
    env_state.write().unwrap().plugins = vec![loaded(&base)];

    let lib = target.require_library().unwrap();
    let saved = env_state.read().unwrap();
    let reloads = |every_open| target.session_load_order(lib, &saved, "Base.esm", every_open).unwrap().is_some();
    assert!(!reloads(false));
    assert!(reloads(true));
}

#[test]
fn a_delete_scan_refuses_two_open_plugins_with_one_name_outside_the_load_order() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(data.join("A")).unwrap();
    std::fs::create_dir_all(data.join("B")).unwrap();
    let base = data.join("Base.esm");
    let env_state = runtime.env_state.clone();
    let target = target_with(runtime, &data);
    target.invoke("CreateEmptyPlugin", &[json!(base.to_string_lossy())]).unwrap();
    for folder in ["A", "B"] {
        let extra = data.join(folder).join("Extra.esp");
        target.invoke("CreateEmptyPlugin", &[json!(extra.to_string_lossy())]).unwrap();
        target.invoke("OpenPlugin", &[json!(extra.to_string_lossy())]).unwrap();
    }
    env_state.write().unwrap().plugins = vec![loaded(&base)];

    let lib = target.require_library().unwrap();
    let saved = env_state.read().unwrap();
    let err = target.session_load_order(lib, &saved, "Base.esm", true).err().expect("refused");
    assert_eq!(err.kind, "AmbiguousPlugin");
    assert!(err.message.contains("Extra.esp"));
}

#[test]
fn a_describe_caches_no_session() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    let mods = dir.path().join("mods");
    std::fs::create_dir_all(&data).unwrap();
    std::fs::create_dir_all(&mods).unwrap();
    let mut cfg = Settings::default();
    cfg.data_folder = data.to_string_lossy().into_owned();
    cfg.output_folder = mods.to_string_lossy().into_owned();
    let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
    let own = json!(mods.join("Mine.esp").to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[own.clone()]).unwrap();
    let _ = target.invoke("DescribeElement", &[own.clone(), json!("000800:Mine.esp"), json!("")]);
    assert_eq!(target.invoke("SavePlugin", &[own]).unwrap_err().kind, "PluginNotOpen");
}

#[test]
fn a_linked_element_add_is_one_undo_entry_and_a_refused_link_leaves_nothing() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let target = target_with(runtime, &data);
    let full = json!(data.join("Patch.esp").to_string_lossy());
    target.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
    target.invoke("OpenPlugin", &[full.clone()]).unwrap();
    let record = |signature: &str, name: &str| {
        let made = target.invoke("CreateRecord", &[full.clone(), json!(signature), json!({ "editorId": name })]);
        made.unwrap()["formKey"].clone()
    };
    let effect = record("MGEF", "Effect");
    let aid = record("ALCH", "Aid");
    let undos = || target.invoke("GetHistoryStatus", &[full.clone()]).unwrap()["undoCount"].clone();
    let add = |link: Value| {
        let args = [
            full.clone(),
            aid.clone(),
            json!("ALCH\\Effects"),
            json!("Element"),
            json!("ALCH\\EffectBaseEffect"),
            json!(0),
            link,
        ];
        target.invoke("AddLinkedElement", &args)
    };
    // Constraint: removing entry 0 succeeds only while the record holds an effect.
    let remove_first =
        || target.invoke("RemoveElement", &[full.clone(), aid.clone(), json!("ALCH\\Effects[0]"), json!("")]);
    let before = undos();

    assert!(add(json!("000800:Away.esm")).is_err());
    assert_eq!(undos(), before);
    assert!(remove_first().is_err());

    add(effect.clone()).unwrap();
    assert_eq!(undos(), json!(before.as_u64().unwrap() + 1));
    target.invoke("Undo", &[full.clone()]).unwrap();
    assert!(remove_first().is_err());

    target.invoke("Redo", &[full.clone()]).unwrap();
    target.invoke("SavePlugin", &[full.clone()]).unwrap();
    let saved = std::fs::read(data.join("Patch.esp")).unwrap();
    let local_hex = effect.as_str().and_then(|key| key.split(':').next()).unwrap();
    let local = u32::from_str_radix(local_hex, 16).unwrap();
    let mut link = b"EFID\x04\x00".to_vec();
    link.extend_from_slice(&local.to_le_bytes()[..3]);
    assert!(saved.windows(link.len()).any(|window| window == link.as_slice()));
}
