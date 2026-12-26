use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::rpc::{RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

const STUBS: [(&str, &str); 5] = [
    ("ScriptObject", "Scriptname ScriptObject Native Hidden\n"),
    ("Form", "Scriptname Form extends ScriptObject Native Hidden\n"),
    ("ObjectReference", "Scriptname ObjectReference extends Form Native Hidden\n"),
    ("Actor", "Scriptname Actor extends ObjectReference Native Hidden\n"),
    ("Perk", "Scriptname Perk extends Form Native Hidden\n"),
];

// A plugin with no masters and one empty PERK, 000800:Frag.esp.
fn perk_plugin() -> Vec<u8> {
    let mut header = b"HEDR".to_vec();
    header.extend_from_slice(&12u16.to_le_bytes());
    header.extend_from_slice(&1.0f32.to_le_bytes());
    header.extend_from_slice(&1u32.to_le_bytes());
    header.extend_from_slice(&0x801u32.to_le_bytes());

    let mut out = b"TES4".to_vec();
    out.extend_from_slice(&(header.len() as u32).to_le_bytes());
    out.extend_from_slice(&[0u8; 16]);
    out.extend_from_slice(&header);

    let mut record = b"PERK".to_vec();
    record.extend_from_slice(&8u32.to_le_bytes());
    record.extend_from_slice(&0u32.to_le_bytes());
    record.extend_from_slice(&0x800u32.to_le_bytes());
    record.extend_from_slice(&[0u8; 8]);
    record.extend_from_slice(b"EDID\x02\x00P\x00");

    out.extend_from_slice(b"GRUP");
    out.extend_from_slice(&(24 + record.len() as u32).to_le_bytes());
    out.extend_from_slice(b"PERK");
    out.extend_from_slice(&[0u8; 12]);
    out.extend_from_slice(&record);
    out
}

struct Fragment {
    dir: tempfile::TempDir,
    workspace: WorkspaceTarget,
    plugin: Value,
}

impl Fragment {
    fn new() -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        for folder in ["out", "imports"] {
            std::fs::create_dir(dir.path().join(folder)).unwrap();
        }
        for (name, source) in STUBS {
            std::fs::write(dir.path().join("imports").join(format!("{name}.psc")), source).unwrap();
        }
        let path = dir.path().join("Frag.esp");
        std::fs::write(&path, perk_plugin()).unwrap();
        let mut cfg = Settings::default();
        cfg.output_folder = dir.path().to_string_lossy().into_owned();
        let workspace = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
        let plugin = json!(path.to_string_lossy());
        Some(Self { dir, workspace, plugin })
    }

    fn files(&self) -> [PathBuf; 2] {
        ["PRKF_Test.psc", "PRKF_Test.pex"].map(|name| self.dir.path().join("out").join(name))
    }

    // The first call also opens the session.
    fn write(&self, code: &str) -> Result<Value, RpcError> {
        let folder = |name: &str| self.dir.path().join(name).to_string_lossy().into_owned();
        let args = [
            self.plugin.clone(),
            json!("000800:Frag.esp"),
            json!(0),
            json!("PRKF_Test"),
            json!(folder("out")),
            json!(folder("imports")),
            json!(code),
            Value::Null,
        ];
        self.workspace.invoke("SetPerkFragmentCode", &args)
    }

    fn call(&self, method: &str) -> Result<Value, RpcError> {
        self.workspace.invoke(method, std::slice::from_ref(&self.plugin))
    }
}

#[test]
fn undo_and_discard_remove_the_files_the_write_created() {
    let Some(t) = Fragment::new() else {
        return;
    };
    t.write("; first").unwrap();
    assert!(t.files().iter().all(|path| path.is_file()));
    t.call("Undo").unwrap();
    assert!(t.files().iter().all(|path| !path.exists()));
    t.call("Redo").unwrap();
    assert!(t.files().iter().all(|path| path.is_file()));
    t.call("DiscardPlugin").unwrap();
    assert!(t.files().iter().all(|path| !path.exists()));
}

#[test]
fn a_refused_write_changes_neither_the_files_nor_the_session() {
    let Some(t) = Fragment::new() else {
        return;
    };
    t.write("; first").unwrap();
    let before = t.files().map(|path| std::fs::read(path).unwrap());
    let history = t.call("GetHistoryStatus").unwrap();
    assert_eq!(t.write("NoSuchFunction()").unwrap_err().kind, "PerkFragmentFailed");
    assert_eq!(t.files().map(|path| std::fs::read(path).unwrap()), before);
    assert_eq!(t.call("GetHistoryStatus").unwrap()["undoCount"], history["undoCount"]);
}

#[test]
fn discard_refuses_a_script_edited_outside_before_a_save() {
    let Some(t) = Fragment::new() else {
        return;
    };
    t.write("; first").unwrap();
    let [source, _] = t.files();
    std::fs::write(&source, b"outside").unwrap();
    assert_eq!(t.call("DiscardPlugin").unwrap_err().kind, "StringTableModifiedExternally");
    assert_eq!(std::fs::read(&source).unwrap(), b"outside");
}

#[test]
fn discard_after_a_save_keeps_a_script_edited_outside() {
    let Some(t) = Fragment::new() else {
        return;
    };
    t.write("; first").unwrap();
    t.call("SavePlugin").unwrap();
    let [source, pex] = t.files();
    std::fs::write(&source, b"outside").unwrap();
    let create = [t.plugin.clone(), json!("MISC"), json!("AfterSave")];
    t.workspace.invoke("CreateRecord", &create).unwrap();
    assert_eq!(t.call("DiscardPlugin").unwrap()["discarded"], true);
    assert_eq!(std::fs::read(&source).unwrap(), b"outside");
    assert!(pex.is_file());
}

#[test]
fn leftover_files_are_named_when_a_later_session_is_refused() {
    let Some(t) = Fragment::new() else {
        return;
    };
    t.write("; never saved").unwrap();
    let later = WorkspaceTarget::new(t.workspace.runtime.clone(), t.workspace.settings.clone());
    let t = Fragment { workspace: later, ..t };
    let message = t.write("; next").unwrap_err().message;
    assert!(message.contains("PRKF_Test.psc") && message.contains("PRKF_Test.pex"), "{message}");
}
