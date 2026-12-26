use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::records_target::RecordsTarget;
use crate::rpc::RpcTarget;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

struct Opened {
    _dir: tempfile::TempDir,
    path: PathBuf,
    other: PathBuf,
    plugin: Value,
    target: WorkspaceTarget,
}

impl Opened {
    fn open() -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        let mut cfg = Settings::default();
        cfg.output_folder = dir.path().to_string_lossy().into_owned();
        let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
        let (path, other) = (dir.path().join("Patch.esp"), dir.path().join("Other.esp"));
        let plugin = json!(path.to_string_lossy());
        target.invoke("CreateEmptyPlugin", std::slice::from_ref(&plugin)).unwrap();
        target.invoke("CreateEmptyPlugin", &[json!(other.to_string_lossy()), json!("xEdit")]).unwrap();
        target.invoke("OpenPlugin", std::slice::from_ref(&plugin)).unwrap();
        Some(Self { _dir: dir, path, other, plugin, target })
    }

    fn call(&self, method: &str) -> Value {
        self.target.invoke(method, std::slice::from_ref(&self.plugin)).unwrap()
    }

    fn edit(&self) -> Value {
        let args = [self.plugin.clone(), json!("FLST"), json!({ "editorId": "Links" })];
        self.target.invoke("CreateRecord", &args).unwrap()["formKey"].clone()
    }

    fn write_outside(&self) -> Vec<u8> {
        std::fs::copy(&self.other, &self.path).unwrap();
        self.bytes()
    }

    fn bytes(&self) -> Vec<u8> {
        std::fs::read(&self.path).unwrap()
    }
}

#[test]
fn create_empty_plugin_never_overwrites_an_official_plugin() {
    let Some(t) = Opened::open() else {
        return;
    };
    let official = t.path.with_file_name("Fallout4.esm");
    std::fs::write(&official, b"keep").unwrap();
    let args = [json!(official.to_string_lossy()), json!(""), json!(""), json!(true), json!(true)];

    let error = t.target.invoke("CreateEmptyPlugin", &args).unwrap_err();

    assert_eq!(error.kind, "PluginReadOnly");
    assert_eq!(std::fs::read(&official).unwrap(), b"keep");
}

#[test]
fn only_a_known_data_folder_is_refused_and_the_refusal_names_the_plugin() {
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("Data").join("My Mod.esp");
    super::refuse_game_data_write(&path, &[]).unwrap();
    let error = super::refuse_game_data_write(&path, &[dir.path().join("Data")]).unwrap_err();
    assert_eq!(error.kind, "PluginReadOnly");
    assert!(error.message.ends_with("plugin: My Mod.esp"), "{}", error.message);
}

// Constraint: the test binary stands in for the running game, so only Windows finds it as an exe.
#[cfg(windows)]
#[test]
fn writes_are_refused_in_a_second_data_folder_while_its_game_runs() {
    use crate::{file_guard::FileGuard, output_policy::OutputPolicy, papyrus_target::PapyrusTarget};

    let dir = tempfile::tempdir().unwrap();
    let (active, second) = (dir.path().join("Active"), dir.path().join("Second"));
    std::fs::create_dir_all(active.join("Data")).unwrap();
    std::fs::create_dir_all(second.join("Data")).unwrap();
    let running = std::env::current_exe().unwrap();
    std::fs::write(second.join(running.file_name().unwrap()), b"").unwrap();
    let settings = Arc::new(RwLock::new(Settings {
        data_folder: active.join("Data").to_string_lossy().into_owned(),
        fallout4_path: second.to_string_lossy().into_owned(),
        ..Settings::default()
    }));
    let guard = FileGuard::new(RadicleRuntime::without_library(), settings.clone());
    let policy = OutputPolicy::new(RadicleRuntime::without_library(), settings.clone());
    let file = second.join("Data").join("a.nif");
    for result in [guard.check_write_guard(&file, false), policy.check_write_guard(&file, false)] {
        assert_eq!(result.unwrap_err().kind, "GameOrCkRunning");
    }
    assert!(guard.check_write_guard(&file, true).unwrap().overridden);

    let workspace = WorkspaceTarget::new(RadicleRuntime::without_library(), settings.clone());
    let plugin = [json!(second.join("Data").join("a.esp").to_string_lossy())];
    let papyrus = PapyrusTarget::new(RadicleRuntime::without_library(), settings);
    let script = [json!(second.join("Data").join("a.psc").to_string_lossy()), json!("x")];
    let refused = [workspace.invoke("CreateEmptyPlugin", &plugin), papyrus.invoke("WriteScript", &script)];
    for result in refused {
        assert_eq!(result.unwrap_err().kind, "GameOrCkRunning");
    }
}

#[test]
fn allow_direct_saves_lifts_the_data_refusal() {
    let data = [Path::new("Game").join("Data")];
    let path = data[0].join("Patch.esp");
    let launched = |args: &[&str]| super::direct_saves_in(args.iter().map(std::ffi::OsString::from));
    assert!(super::refuse_data_path(launched(&["fo4ide-host"]), &path, &data).is_err());
    super::refuse_data_path(launched(&["fo4ide-host", "--allow-direct-saves"]), &path, &data).unwrap();
}

#[test]
fn edits_and_saves_are_refused_in_the_game_data_folder() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir(&data).unwrap();
    let mut cfg = Settings::default();
    cfg.output_folder = dir.path().to_string_lossy().into_owned();
    cfg.data_folder = data.to_string_lossy().into_owned();
    let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
    let path = data.join("Patch.esp");
    let plugin = json!(path.to_string_lossy());
    let refused = target.invoke("CreateEmptyPlugin", std::slice::from_ref(&plugin)).unwrap_err();
    assert_eq!(refused.kind, "PluginReadOnly");
    let forced = [plugin.clone(), json!(""), json!(""), json!(false), json!(true)];
    target.invoke("CreateEmptyPlugin", &forced).unwrap();
    target.invoke("OpenPlugin", std::slice::from_ref(&plugin)).unwrap();
    let before = std::fs::read(&path).unwrap();
    let edit = [plugin.clone(), json!("KYWD"), json!({ "editorId": "Refused" })];
    assert_eq!(target.invoke("CreateRecord", &edit).unwrap_err().kind, "PluginReadOnly");
    let error = target.invoke("SavePlugin", std::slice::from_ref(&plugin)).unwrap_err();
    assert_eq!(error.kind, "PluginReadOnly");
    target.invoke("CleanUnusedMasters", &[plugin.clone(), json!(false)]).unwrap();
    let applied = target.invoke("CleanUnusedMasters", &[plugin.clone(), json!(true)]).unwrap_err();
    assert_eq!(applied.kind, "PluginReadOnly");
    assert_eq!(std::fs::read(&path).unwrap(), before);
    target.invoke("SavePlugin", &[plugin, json!(true), json!(true)]).unwrap();
}

#[test]
fn save_refuses_a_plugin_another_tool_changed() {
    let Some(t) = Opened::open() else {
        return;
    };
    t.call("SavePlugin");
    let outside = t.write_outside();
    let error = t.target.invoke("SavePlugin", std::slice::from_ref(&t.plugin)).unwrap_err();
    assert_eq!(error.kind, "PluginChangedOnDisk");
    assert_eq!(t.bytes(), outside);
    t.target.invoke("SavePlugin", &[t.plugin.clone(), json!(true), json!(true)]).unwrap();
    assert_ne!(t.bytes(), outside);
    t.call("SavePlugin");
}

#[test]
fn save_twice_and_undo_then_save_are_not_refused() {
    let Some(t) = Opened::open() else {
        return;
    };
    let session = t.call("OpenPlugin")["sessionId"].clone();
    t.edit();
    t.call("SavePlugin");
    t.call("SavePlugin");
    t.call("Undo");
    t.call("SavePlugin");
    t.call("Redo");
    t.call("SavePlugin");
    assert_eq!(t.call("OpenPlugin")["sessionId"], session);
}

#[test]
fn save_is_not_refused_after_a_record_flag_write() {
    let Some(t) = Opened::open() else {
        return;
    };
    let key = t.edit();
    t.call("SavePlugin");
    let runtime = t.target.runtime.clone();
    let env = runtime.library.as_ref().unwrap().load_env(&[t.path.as_path()]).unwrap();
    {
        let mut state = runtime.env_state.write().unwrap();
        state.plugins = env.all_plugins().unwrap();
        state.env = Some(env);
    }
    let records = RecordsTarget::new(runtime).with_sessions(t.target.sessions.clone());
    let args = [json!("Patch.esp"), json!([key]), json!(10), json!(true)];
    let reply = records.invoke("SetRecordFlagBits", &args).unwrap();
    let reply: Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
    assert_eq!(reply["changed"], 1, "{reply}");
    t.call("SavePlugin");
}

#[test]
fn a_clean_session_reloads_after_an_outside_write() {
    let Some(t) = Opened::open() else {
        return;
    };
    let session = t.call("OpenPlugin")["sessionId"].clone();
    t.write_outside();
    assert_ne!(t.call("OpenPlugin")["sessionId"], session);
    t.call("SavePlugin");
}

#[test]
fn a_copy_reads_the_file_not_a_stale_session() {
    let Some(t) = Opened::open() else {
        return;
    };
    t.edit();
    t.call("SavePlugin");
    t.write_outside();
    let source = t.target.read_source_plugin(&t.path.to_string_lossy()).unwrap();
    assert!(source.collect_form_keys().unwrap().is_empty());
}

#[test]
fn an_unsaved_session_is_kept_after_an_outside_write() {
    let Some(t) = Opened::open() else {
        return;
    };
    t.edit();
    let session = t.call("OpenPlugin")["sessionId"].clone();
    let outside = t.write_outside();
    assert_eq!(t.call("OpenPlugin")["sessionId"], session);
    let error = t.target.invoke("SavePlugin", std::slice::from_ref(&t.plugin)).unwrap_err();
    assert_eq!(error.kind, "PluginChangedOnDisk");
    assert!(error.message.contains("unsaved edits stay in the open plugin"), "{}", error.message);
    assert_eq!(t.bytes(), outside);
}
