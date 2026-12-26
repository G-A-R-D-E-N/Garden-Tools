use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::archive::{Ba2Compression, Ba2PackInput, Ba2PackOptions};
use radicle_ffi::localization::StringSource;
use serde_json::{json, Value};

use crate::rpc::{RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

use super::sibling::string_table_filename;
use super::test_tables::BinaryStringTable;
use super::StringsTarget;

#[path = "discard_tests.rs"]
mod discard_tests;

fn build_plugin(record_flags: u32, string_id: u32) -> Vec<u8> {
    let mut out = Vec::new();
    let mast_payload = b"Fallout4.esm\0";
    let mut tes4_data = Vec::new();
    tes4_data.extend_from_slice(b"HEDR");
    tes4_data.extend_from_slice(&12u16.to_le_bytes());
    tes4_data.extend_from_slice(&1.0f32.to_le_bytes());
    tes4_data.extend_from_slice(&1u32.to_le_bytes());
    tes4_data.extend_from_slice(&0x801u32.to_le_bytes());
    tes4_data.extend_from_slice(b"MAST");
    tes4_data.extend_from_slice(&(mast_payload.len() as u16).to_le_bytes());
    tes4_data.extend_from_slice(mast_payload);
    out.extend_from_slice(b"TES4");
    out.extend_from_slice(&(tes4_data.len() as u32).to_le_bytes());
    out.extend_from_slice(&0x80u32.to_le_bytes());
    out.extend_from_slice(&0u32.to_le_bytes());
    out.extend_from_slice(&[0u8; 8]);
    out.extend_from_slice(&tes4_data);

    let mut rec_data = Vec::new();
    rec_data.extend_from_slice(b"FULL");
    rec_data.extend_from_slice(&4u16.to_le_bytes());
    rec_data.extend_from_slice(&string_id.to_le_bytes());

    let mut rec = Vec::new();
    rec.extend_from_slice(b"WEAP");
    rec.extend_from_slice(&(rec_data.len() as u32).to_le_bytes());
    rec.extend_from_slice(&record_flags.to_le_bytes());
    rec.extend_from_slice(&0x0100_0800u32.to_le_bytes());
    rec.extend_from_slice(&[0u8; 8]);
    rec.extend_from_slice(&rec_data);

    let grup_size = (24 + rec.len()) as u32;
    out.extend_from_slice(b"GRUP");
    out.extend_from_slice(&grup_size.to_le_bytes());
    out.extend_from_slice(b"WEAP");
    out.extend_from_slice(&0u32.to_le_bytes());
    out.extend_from_slice(&[0u8; 8]);
    out.extend_from_slice(&rec);
    out
}

struct OpenedTable {
    _dir: tempfile::TempDir,
    table: PathBuf,
    original: Vec<u8>,
    plugin: Value,
    workspace: WorkspaceTarget,
    strings: StringsTarget,
}

impl OpenedTable {
    // Text data is stored out of ID order, so Radicle's writer cannot reproduce these bytes.
    fn open() -> Option<Self> {
        Self::open_in("")
    }

    // The table stays in Data\Strings; `folder` places the plugin beside Data, else in it.
    fn open_in(folder: &str) -> Option<Self> {
        Self::open_with(folder, 1)
    }

    fn open_with(folder: &str, string_id: u32) -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        // Constraint: the session's write ledger is keyed by canonical paths; a Windows temp path is a short name.
        let root = crate::workspace_session::canonicalize_workspace_path(dir.path());
        let data = root.join("Data");
        std::fs::create_dir_all(data.join("Strings")).unwrap();
        // Constraint: a plugin inside a configured Data folder is read-only, so that one holds no plugin.
        let home = if folder.is_empty() { data.clone() } else { root.join(folder) };
        let path = home.join("TestMod.esp");
        std::fs::create_dir_all(&home).unwrap();
        std::fs::write(&path, build_plugin(0, string_id)).unwrap();
        let name = string_table_filename("TestMod.esp", "en", StringSource::Normal);
        let table = data.join("Strings").join(name);
        // Count, data size, then (id, offset) rows: 1 = Lasergewehr, 2 = Other.
        let mut original: Vec<u8> = [2u32, 18, 1, 6, 2, 0].iter().flat_map(|n| n.to_le_bytes()).collect();
        original.extend_from_slice(b"Other\0Lasergewehr\0");
        std::fs::write(&table, &original).unwrap();
        let mut cfg = Settings::default();
        cfg.output_folder = root.to_string_lossy().into_owned();
        if !folder.is_empty() {
            cfg.data_folder = data.to_string_lossy().into_owned();
        }
        let settings = Arc::new(RwLock::new(cfg));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        let strings = StringsTarget::new(runtime, settings, &workspace);
        let plugin = json!(path.to_string_lossy());
        workspace.invoke("OpenPlugin", std::slice::from_ref(&plugin)).unwrap();
        Some(Self { _dir: dir, table, original, plugin, workspace, strings })
    }

    fn apply(&self, text: &str) -> Value {
        self.try_apply(text).unwrap()["results"][0]["status"].clone()
    }

    fn try_apply(&self, text: &str) -> Result<Value, RpcError> {
        let edits = json!([{
            "recordPlugin": "TestMod.esp",
            "localId": 0x800,
            "subrecord": "FULL",
            "index": 0,
            "text": text
        }]);
        let args = [self.plugin.clone(), json!("en"), edits, json!(true)];
        self.strings.invoke("ApplyStringEdits", &args)
    }

    fn data(&self) -> &Path {
        self.table.parent().unwrap().parent().unwrap()
    }

    fn texts(&self) -> Vec<Vec<u8>> {
        let mut texts = BinaryStringTable::parse(&self.bytes(), StringSource::Normal).unwrap().payloads;
        texts.sort();
        texts
    }

    fn strings_call(&self, method: &str) -> Value {
        let args = [self.plugin.clone(), json!("en"), json!(true)];
        self.strings.invoke(method, &args).unwrap()
    }

    fn workspace_call(&self, method: &str) -> Value {
        self.workspace.invoke(method, std::slice::from_ref(&self.plugin)).unwrap()
    }

    fn bytes(&self) -> Vec<u8> {
        std::fs::read(&self.table).unwrap()
    }

    // Runs the discard restore, then puts the current bytes back so the session can carry on.
    fn assert_discardable(&self) {
        let current = self.bytes();
        let sessions = self.workspace.sessions.lock().unwrap();
        sessions.values().next().unwrap().restore_saved_tables_on_discard().unwrap();
        assert_eq!(self.bytes(), self.original);
        std::fs::write(&self.table, &current).unwrap();
        let session = sessions.values().next().unwrap();
        let before = Some(self.original.as_slice());
        session.written_tables.record(&session.saved_table_snapshots, &self.table, before, Some(current));
    }
}

#[test]
fn discard_stays_allowed_after_edit_undo_and_redo() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.assert_discardable();
    assert_eq!(t.apply("Second"), "updated");
    t.workspace_call("Undo");
    t.assert_discardable();
    t.workspace_call("Redo");
    t.assert_discardable();
    assert_eq!(t.workspace_call("DiscardPlugin")["discarded"], true);
    assert_eq!(t.bytes(), t.original);
}

#[test]
fn discard_keeps_the_tables_saved_by_save_string_tables() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");
    t.workspace.invoke("SavePlugin", &[t.plugin.clone(), json!(true), json!(true)]).unwrap();
    let edited = t.bytes();
    t.strings_call("SaveStringTables");
    let saved = t.bytes();
    assert_ne!(saved, edited);
    assert_eq!(t.apply("Second"), "updated");
    assert_eq!(t.workspace_call("DiscardPlugin")["discarded"], true);
    assert_eq!(t.bytes(), saved);
}

#[test]
fn discard_after_a_save_keeps_a_later_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.workspace.invoke("SavePlugin", &[t.plugin.clone(), json!(true), json!(true)]).unwrap();
    let outside = t.add_outside_row();
    let create = [t.plugin.clone(), json!("MISC"), json!("AfterSave")];
    t.workspace.invoke("CreateRecord", &create).unwrap();
    assert_eq!(t.workspace_call("DiscardPlugin")["discarded"], true);
    assert_eq!(t.bytes(), outside);
}

#[test]
fn an_unchanged_edit_leaves_the_table_bytes_alone() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("Lasergewehr"), "unchanged");
    assert_eq!(t.bytes(), t.original);
}

impl OpenedTable {
    // Another tool adds a row to the table behind the session's back.
    fn add_outside_row(&self) -> Vec<u8> {
        let mut table = BinaryStringTable::parse(&self.bytes(), StringSource::Normal).unwrap();
        table.entries.push((900, table.payloads.len()));
        table.payloads.push(b"Outside row\0".to_vec());
        let bytes = table.serialize(StringSource::Normal).unwrap();
        std::fs::write(&self.table, &bytes).unwrap();
        bytes
    }

    fn refusal(&self, target: &dyn RpcTarget, method: &str) -> String {
        let args = [self.plugin.clone(), json!("en"), json!(true)];
        target.invoke(method, &args).unwrap_err().kind
    }
}

#[test]
fn discard_is_refused_after_an_edit_or_undo_over_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.add_outside_row();
    assert_eq!(t.apply("Second"), "updated");
    assert!(t.bytes().windows(11).any(|w| w == b"Outside row"));
    assert_eq!(t.refusal(&t.workspace, "DiscardPlugin"), "StringTableModifiedExternally");
    t.workspace_call("Undo");
    assert_eq!(t.refusal(&t.workspace, "DiscardPlugin"), "StringTableModifiedExternally");
    assert!(t.bytes().windows(11).any(|w| w == b"Outside row"));
}

#[test]
fn staged_tables_are_not_written_over_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");
    let outside = t.add_outside_row();
    let save = [t.plugin.clone(), json!("en")];
    assert_eq!(t.strings.invoke("SaveStringTables", &save).unwrap_err().kind, "StringTablesChangedOnDisk");
    let edits = json!([{"recordPlugin": "TestMod.esp", "localId": 0x800, "subrecord": "FULL", "text": "Second"}]);
    let args = [t.plugin.clone(), json!("en"), edits];
    let refused = t.strings.invoke("ApplyStringEdits", &args).unwrap_err();
    assert_eq!(refused.kind, "StringTablesChangedOnDisk");
    assert_eq!(t.bytes(), outside);
}

impl OpenedTable {
    // Apply records the session's first table write; delocalize then localize leaves an unsaved stage.
    fn stage(&self) {
        assert_eq!(self.apply("First"), "updated");
        self.strings_call("DelocalizePlugin");
        self.strings_call("LocalizePlugin");
    }

    fn has_outside_row(&self) -> bool {
        self.bytes().windows(11).any(|w| w == b"Outside row")
    }
}

#[test]
fn a_stale_saved_stage_is_reloaded_by_delocalize_and_localize() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    t.strings_call("SaveStringTables");
    t.add_outside_row();
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");
    t.strings_call("SaveStringTables");
    assert!(t.has_outside_row());
}

#[test]
fn a_stale_unsaved_stage_stops_localize_and_delocalize() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    let outside = t.add_outside_row();
    for method in ["LocalizePlugin", "DelocalizePlugin"] {
        let args = [t.plugin.clone(), json!("en")];
        let refused = t.strings.invoke(method, &args).unwrap_err();
        assert_eq!(refused.kind, "StringTablesChangedOnDisk");
    }
    assert_eq!(t.bytes(), outside);
}

#[test]
fn a_stale_saved_stage_is_reloaded_by_an_edit() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    t.strings_call("SaveStringTables");
    t.add_outside_row();
    assert_eq!(t.apply("Second"), "updated");
    assert!(t.has_outside_row());
}

#[test]
fn an_edit_over_a_localize_stage_writes_it_and_keeps_an_outside_row() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.add_outside_row();
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");
    assert_eq!(t.apply("Second"), "updated");
    let args = [t.plugin.clone(), json!("en"), json!(true)];
    assert_eq!(t.strings.invoke("SaveStringTables", &args).unwrap_err().kind, "NoStagedStrings");
    assert!(t.texts().contains(&b"Second\0".to_vec()));
    assert!(t.has_outside_row());
}

#[test]
fn an_unsaved_stage_survives_a_new_environment() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    let edited = t.bytes();
    t.recover().unwrap();
    assert_ne!(t.bytes(), edited);
}

impl OpenedTable {
    // Saves the stage as a new environment would, without the force that overwrites outside changes.
    fn recover(&self) -> Result<Value, RpcError> {
        self.strings.runtime.env_state.write().unwrap().generation += 1;
        let args = [self.plugin.clone(), json!("en"), json!(false), json!(true)];
        self.strings.invoke("SaveStringTables", &args)
    }
}

#[test]
fn recovery_still_refuses_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    let outside = t.add_outside_row();
    assert_eq!(t.recover().unwrap_err().kind, "StringTablesChangedOnDisk");
    assert_eq!(t.bytes(), outside);
}

impl OpenedTable {
    fn assert_recovers_the_stage(&self) {
        assert_eq!(self.bytes(), self.original);
        assert_eq!(self.recover().unwrap()["recovered"], true);
        assert_ne!(self.bytes(), self.original);
    }
}

#[test]
fn recovery_after_undo_is_not_reported_as_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    for _ in 0..3 {
        t.workspace_call("Undo");
    }
    t.assert_recovers_the_stage();
}

#[test]
fn recovery_after_a_discard_restore_is_not_reported_as_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    // A discard keeps a stage the saved plugin needs, so only its table restore runs here.
    t.workspace.sessions.lock().unwrap().values().next().unwrap().restore_saved_tables_on_discard().unwrap();
    t.assert_recovers_the_stage();
}

#[test]
fn a_remapped_unsaved_stage_keeps_the_new_id_across_undo_and_redo() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let french = t.table.with_file_name(string_table_filename("TestMod.esp", "fr", StringSource::Normal));
    let table = BinaryStringTable { entries: vec![(1, 0)], payloads: vec![b"Fusil\0".to_vec()] };
    std::fs::write(&french, table.serialize(StringSource::Normal).unwrap()).unwrap();
    let french_call = |method: &str| {
        let args = [t.plugin.clone(), json!("fr"), json!(true)];
        t.strings.invoke(method, &args).unwrap()
    };
    french_call("DelocalizePlugin");
    french_call("LocalizePlugin");

    assert_eq!(t.apply("First"), "updated");
    t.workspace_call("Undo");
    t.workspace_call("Redo");
    french_call("SaveStringTables");

    let english = BinaryStringTable::parse(&t.bytes(), StringSource::Normal).unwrap();
    let new_id = english.entries.iter().find(|&&(_, i)| english.payloads[i] == b"First\0").unwrap().0;
    let saved = BinaryStringTable::parse(&std::fs::read(&french).unwrap(), StringSource::Normal).unwrap();
    let text = saved.entries.iter().find(|&&(id, _)| id == new_id).map(|&(_, i)| saved.payloads[i].as_slice());
    assert_eq!(text, Some(b"Fusil\0".as_slice()));
}

#[test]
fn an_edit_keeps_rows_from_tables_outside_the_plugin_folder() {
    let Some(t) = OpenedTable::open_in("Mod") else {
        return;
    };
    let name = |language| string_table_filename("TestMod.esp", language, StringSource::Normal);
    let french = BinaryStringTable { entries: vec![(1, 0)], payloads: vec![b"Fusil\0".to_vec()] };
    std::fs::write(t.table.with_file_name(name("fr")), french.serialize(StringSource::Normal).unwrap()).unwrap();

    assert_eq!(t.apply("First"), "updated");

    let written = t.data().parent().unwrap().join("Mod").join("Strings");
    let texts = |language| {
        let bytes = std::fs::read(written.join(name(language))).unwrap();
        let mut texts = BinaryStringTable::parse(&bytes, StringSource::Normal).unwrap().payloads;
        texts.sort();
        texts
    };
    assert_eq!(texts("en"), [b"First\0".to_vec(), b"Lasergewehr\0".to_vec(), b"Other\0".to_vec()]);
    assert_eq!(texts("fr"), [b"Fusil\0".to_vec()]);
    let bytes = std::fs::read(written.join(name("fr"))).unwrap();
    assert_eq!(BinaryStringTable::parse(&bytes, StringSource::Normal).unwrap().entries.len(), 2);
    assert_eq!(t.bytes(), t.original);
}

#[test]
fn get_strings_replies_with_the_field_names_the_ui_reads() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    // GetStrings reads a loaded plugin by name.
    let path = t.data().join("TestMod.esp");
    let env = t.strings.policy.require_radicle().unwrap().load_env(&[path]).unwrap();
    {
        let mut state = t.strings.runtime.env_state.write().unwrap();
        state.plugins = env.all_plugins().unwrap();
        state.env = Some(env);
    }
    let args = [json!("TestMod.esp"), json!("en"), json!("STRINGS"), json!(""), json!(0), json!(1)];
    let reply = t.strings.invoke("GetStrings", &args).unwrap();
    assert_eq!(reply["rows"].as_array().map(Vec::len), Some(1), "{reply}");
    assert!(reply.get("entries").is_none(), "{reply}");
    assert_eq!(reply["limit"], 1);
    assert_eq!(reply["plugin"], "TestMod.esp");
    assert_eq!(reply["language"], "en");
}

#[test]
fn an_edit_is_refused_when_a_localized_plugin_has_no_tables() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    std::fs::remove_file(&t.table).unwrap();
    let edits = json!([{"recordPlugin": "TestMod.esp", "localId": 0x800, "subrecord": "FULL", "text": "First"}]);
    let args = [t.plugin.clone(), json!("en"), edits, json!(true)];
    assert_eq!(t.strings.invoke("ApplyStringEdits", &args).unwrap_err().kind, "StringTablesNotFound");
    assert!(!t.table.exists());
}

#[test]
fn an_unreadable_archive_blocks_only_when_it_could_hold_the_strings() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let own = t.data().join("TestMod - Textures.ba2");
    std::fs::write(&own, b"corrupt").unwrap();
    assert_eq!(t.try_apply("First").unwrap_err().kind, "StringTablesLoadFailed");
    std::fs::rename(&own, t.data().join("SomeOtherMod - Textures.ba2")).unwrap();
    assert_eq!(t.apply("First"), "updated");
}

#[test]
fn a_localized_plugin_with_no_string_ids_can_start_from_empty_tables() {
    let Some(t) = OpenedTable::open_with("", 0) else {
        return;
    };
    std::fs::remove_file(&t.table).unwrap();
    assert_eq!(t.apply("First"), "updated");
    assert_eq!(t.texts(), [b"First\0".to_vec()]);
}

#[test]
fn an_edit_loads_tables_that_exist_only_in_an_archive() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let lib = t.strings.policy.require_radicle().unwrap();
    let name = string_table_filename("TestMod.esp", "en", StringSource::Normal);
    let input = Ba2PackInput {
        path: format!("Strings\\{name}"),
        data: t.original.clone(),
        compression: Ba2Compression::Auto,
    };
    let options = Ba2PackOptions { textures: false, version: 1, compress: false, share_data: false, split_bytes: 0 };
    let parts = lib.ba2_pack_files(&[input], &options).unwrap();
    std::fs::write(t.data().join("TestMod - Main.ba2"), &parts[0].bytes).unwrap();
    std::fs::remove_file(&t.table).unwrap();
    assert_eq!(t.apply("First"), "updated");
    assert_eq!(t.texts(), [b"First\0".to_vec(), b"Lasergewehr\0".to_vec(), b"Other\0".to_vec()]);
}

#[test]
fn an_edit_is_refused_when_a_sibling_table_is_a_symlink() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let real = t.data().join("french.bin");
    std::fs::write(&real, &t.original).unwrap();
    let link = t.table.with_file_name(string_table_filename("TestMod.esp", "fr", StringSource::Normal));
    #[cfg(windows)]
    let linked = std::os::windows::fs::symlink_file(&real, &link);
    #[cfg(unix)]
    let linked = std::os::unix::fs::symlink(&real, &link);
    // Windows needs Developer Mode or elevation to create a symlink.
    if linked.is_err() {
        return;
    }
    assert_eq!(t.try_apply("First").unwrap_err().kind, "SiblingTranslationRemapFailed");
    assert_eq!(t.bytes(), t.original);
}

#[path = "archive_tests.rs"]
mod archive_tests;
