use std::path::PathBuf;
use std::sync::{Arc, RwLock};

use radicle_ffi::archive::{Ba2Compression, Ba2PackInput, Ba2PackOptions};
use radicle_ffi::localization::StringSource;
use serde_json::{json, Value};

use crate::rpc::{RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

use super::test_tables::BinaryStringTable;
use super::StringsTarget;

fn field(signature: &[u8; 4], data: &[u8]) -> Vec<u8> {
    [signature.as_slice(), &(data.len() as u16).to_le_bytes(), data].concat()
}

fn record(signature: &[u8; 4], form_id: u32, data: &[u8]) -> Vec<u8> {
    let size = (data.len() as u32).to_le_bytes();
    let (flags, stamp, version) = ([0_u8; 4], [0_u8; 4], 131_u32.to_le_bytes());
    [signature.as_slice(), &size, &flags, &form_id.to_le_bytes(), &stamp, &version, data].concat()
}

fn gun_plugin() -> Vec<u8> {
    let hedr = [1.0_f32.to_le_bytes(), 2_u32.to_le_bytes(), 0x801_u32.to_le_bytes()].concat();
    let weapon = record(b"WEAP", 0x800, &[field(b"EDID", b"Gun\0"), field(b"FULL", b"Gun\0")].concat());
    let size = (24 + weapon.len() as u32).to_le_bytes();
    let group = [b"GRUP".as_slice(), &size, b"WEAP", &[0; 12], &weapon].concat();
    [record(b"TES4", 0, &field(b"HEDR", &hedr)), group].concat()
}

/// An unlocalized plugin with one weapon named "Gun", open in the workspace.
struct Gun {
    _dir: tempfile::TempDir,
    data: PathBuf,
    plugin: Value,
    runtime: RadicleRuntime,
    workspace: WorkspaceTarget,
    strings: StringsTarget,
}

impl Gun {
    fn open() -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        std::fs::write(data.join("Patch.esp"), gun_plugin()).unwrap();
        let mut cfg = Settings::default();
        cfg.output_folder = data.to_string_lossy().into_owned();
        let settings = Arc::new(RwLock::new(cfg));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        let plugin = json!(data.join("Patch.esp").to_string_lossy());
        workspace.invoke("OpenPlugin", std::slice::from_ref(&plugin)).unwrap();
        let strings = StringsTarget::new(runtime.clone(), settings, &workspace);
        Some(Self { _dir: dir, data, plugin, runtime, workspace, strings })
    }

    fn call(&self, method: &str, language: &str) -> Result<Value, RpcError> {
        self.strings.invoke(method, &[self.plugin.clone(), json!(language)])
    }

    fn apply(&self, text: &str) -> Result<Value, RpcError> {
        let edits = json!([{"recordPlugin": "Patch.esp", "localId": 0x800, "subrecord": "FULL", "text": text}]);
        self.strings.invoke("ApplyStringEdits", &[self.plugin.clone(), json!("en"), edits])
    }

    fn history(&self, method: &str) -> Result<Value, RpcError> {
        self.workspace.invoke(method, std::slice::from_ref(&self.plugin))
    }

    fn file(&self, language: &str) -> PathBuf {
        self.data.join("Strings").join(format!("Patch_{language}.STRINGS"))
    }

    fn table(&self, language: &str) -> BinaryStringTable {
        BinaryStringTable::parse(&std::fs::read(self.file(language)).unwrap(), StringSource::Normal).unwrap()
    }

    fn entries(&self, language: &str) -> Vec<(u32, String)> {
        let table = self.table(language);
        let text = |index: usize| String::from_utf8_lossy(&table.payloads[index]).trim_end_matches('\0').to_string();
        table.entries.iter().map(|&(id, index)| (id, text(index))).collect()
    }

    fn archive(&self, language: &str, table: &BinaryStringTable) {
        let input = Ba2PackInput {
            path: format!("Strings\\Patch_{language}.STRINGS"),
            data: table.serialize(StringSource::Normal).unwrap(),
            compression: Ba2Compression::Stored,
        };
        let options = Ba2PackOptions { textures: false, version: 1, compress: false, share_data: false, split_bytes: 0 };
        let parts = self.runtime.library.as_ref().unwrap().ba2_pack_files(&[input], &options).unwrap();
        std::fs::write(self.data.join("Patch - Main.ba2"), &parts[0].bytes).unwrap();
    }
}

// An apply refuses a localized plugin with no tables in the edited language.
fn write_english(gun: &Gun) {
    let table = BinaryStringTable { entries: vec![(1, 0)], payloads: vec![b"Gun\0".to_vec()] };
    std::fs::create_dir_all(gun.data.join("Strings")).unwrap();
    std::fs::write(gun.file("en"), table.serialize(StringSource::Normal).unwrap()).unwrap();
}

fn rows(expected: &[(u32, &str)]) -> Vec<(u32, String)> {
    expected.iter().map(|&(id, text)| (id, text.to_string())).collect()
}

#[test]
fn a_same_text_apply_writes_nothing_and_a_change_keeps_the_archived_strings() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    let mut table = gun.table("en");
    table.entries.push((900, table.payloads.len()));
    table.payloads.push(b"Other\0".to_vec());
    gun.archive("en", &table);
    std::fs::remove_dir_all(gun.data.join("Strings")).unwrap();

    assert_eq!(gun.apply("Gun").unwrap()["results"][0]["status"], "unchanged");
    assert!(!gun.data.join("Strings").exists());

    assert_eq!(gun.apply("Rifle").unwrap()["results"][0]["status"], "updated");
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun"), (900, "Other"), (901, "Rifle")]));
}

#[test]
fn an_undone_apply_over_a_localize_stage_keeps_its_strings() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.apply("Rifle").unwrap();
    gun.workspace.invoke("Undo", std::slice::from_ref(&gun.plugin)).unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun"), (2, "Rifle")]));
    assert_eq!(gun.call("DelocalizePlugin", "en").unwrap()["status"], "converted");
}

#[test]
fn delocalize_passes_an_unreadable_archive_only_when_every_id_resolves() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    std::fs::write(gun.data.join("Fallout4 - Textures.ba2"), b"not an archive").unwrap();
    let saved = std::fs::read(gun.file("en")).unwrap();
    std::fs::remove_file(gun.file("en")).unwrap();
    let err = gun.call("DelocalizePlugin", "en").unwrap_err();
    assert_eq!(err.kind, "DelocalizePluginFailed");
    assert!(err.message.contains("a string ID is missing"), "{}", err.message);
    std::fs::write(gun.file("en"), saved).unwrap();
    // An unreadable archive that could hold one of this plugin's tables stops it.
    std::fs::write(gun.data.join("Patch - Main.ba2"), b"not an archive").unwrap();
    assert_eq!(gun.call("DelocalizePlugin", "en").unwrap_err().kind, "StringTablesLoadFailed");
    std::fs::remove_file(gun.data.join("Patch - Main.ba2")).unwrap();
    assert_eq!(gun.call("DelocalizePlugin", "en").unwrap()["status"], "converted");
}

#[test]
fn a_localize_stage_is_not_written_over_outside_changes() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    std::fs::create_dir_all(gun.data.join("Strings")).unwrap();
    std::fs::write(gun.file("en"), b"changed outside").unwrap();
    for result in [gun.call("LocalizePlugin", "en"), gun.call("SaveStringTables", "en"), gun.apply("Rifle")] {
        assert_eq!(result.unwrap_err().kind, "StringTablesChangedOnDisk");
    }
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn an_apply_remaps_an_archived_language_above_its_other_ids() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    let german = BinaryStringTable {
        entries: vec![(1, 0), (2, 1)],
        payloads: vec![b"Hallo\0".to_vec(), b"Extra\0".to_vec()],
    };
    gun.archive("de", &german);

    gun.apply("Rifle").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun"), (3, "Rifle")]));
    assert_eq!(gun.entries("de"), rows(&[(1, "Hallo"), (2, "Extra"), (3, "Hallo")]));
}

#[test]
fn an_apply_remaps_the_unsaved_stage_of_another_language() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "fr").unwrap();
    write_english(&gun);
    gun.apply("Rifle").unwrap();
    gun.call("SaveStringTables", "fr").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun"), (2, "Rifle")]));
    assert_eq!(gun.entries("fr"), rows(&[(1, "Gun"), (2, "Gun")]));
}

#[test]
fn an_unrecorded_stage_apply_leaves_older_undo_reachable() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    gun.call("DelocalizePlugin", "en").unwrap();
    gun.call("LocalizePlugin", "en").unwrap();
    gun.apply("Pistol").unwrap();
    let written = gun.entries("en");
    for _ in 0..5 {
        gun.history("Undo").unwrap();
    }
    assert_eq!(gun.entries("en"), written);
    for _ in 0..5 {
        gun.history("Redo").unwrap();
    }
    assert_eq!(gun.entries("en"), written);
}

#[test]
fn saving_string_tables_leaves_older_undo_reachable() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    let args = [gun.plugin.clone(), json!("en"), json!("STRINGS"), json!(1), json!("Canon")];
    gun.strings.invoke("SetString", &args).unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    let written = gun.entries("en");
    gun.history("Undo").unwrap();
    assert_eq!(gun.entries("en"), written);
    gun.history("Redo").unwrap();
    assert_eq!(gun.entries("en"), written);
}

#[test]
fn a_remapped_stage_keeps_the_new_id_through_undo_and_redo() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "fr").unwrap();
    write_english(&gun);
    gun.apply("Rifle").unwrap();
    gun.history("Undo").unwrap();
    gun.history("Redo").unwrap();
    gun.call("SaveStringTables", "fr").unwrap();
    assert_eq!(gun.entries("fr"), rows(&[(1, "Gun"), (2, "Gun")]));
}

#[test]
fn a_remapped_stage_with_files_still_saves_after_undo_and_redo() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "fr").unwrap();
    gun.call("SaveStringTables", "fr").unwrap();
    gun.call("DelocalizePlugin", "fr").unwrap();
    gun.call("LocalizePlugin", "fr").unwrap();
    write_english(&gun);
    gun.apply("Rifle").unwrap();
    gun.history("Undo").unwrap();
    gun.history("Redo").unwrap();
    gun.call("SaveStringTables", "fr").unwrap();
    let new_id = gun.entries("en").into_iter().find(|(_, text)| text == "Rifle").unwrap().0;
    assert!(gun.entries("fr").iter().any(|(id, _)| *id == new_id));
}

#[test]
fn a_forced_apply_over_outside_changes_can_be_undone() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    std::fs::create_dir_all(gun.data.join("Strings")).unwrap();
    std::fs::write(gun.file("en"), b"changed outside").unwrap();
    let edits = json!([{"recordPlugin": "Patch.esp", "localId": 0x800, "subrecord": "FULL", "text": "Rifle"}]);
    gun.strings.invoke("ApplyStringEdits", &[gun.plugin.clone(), json!("en"), edits, json!(true)]).unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
    assert_eq!(gun.call("SaveStringTables", "en").unwrap_err().kind, "StringTablesChangedOnDisk");
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn a_forced_apply_does_not_let_another_language_save_over_outside_changes() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "fr").unwrap();
    gun.call("SaveStringTables", "fr").unwrap();
    gun.call("DelocalizePlugin", "fr").unwrap();
    gun.call("LocalizePlugin", "fr").unwrap();
    std::fs::copy(gun.file("fr"), gun.file("en")).unwrap();
    let mut outside = gun.table("fr");
    outside.payloads[0] = b"Dehors\0".to_vec();
    // ID 2 is what the plugin uses, so the apply's remap has a row to move in the file on disk.
    outside.entries.push((2, 0));
    let outside = outside.serialize(StringSource::Normal).unwrap();
    std::fs::write(gun.file("fr"), &outside).unwrap();
    let edits = json!([{"recordPlugin": "Patch.esp", "localId": 0x800, "subrecord": "FULL", "text": "Rifle"}]);
    gun.strings.invoke("ApplyStringEdits", &[gun.plugin.clone(), json!("en"), edits, json!(true)]).unwrap();
    let rewritten = std::fs::read(gun.file("fr")).unwrap();
    assert_ne!(rewritten, outside);
    assert_eq!(gun.call("SaveStringTables", "fr").unwrap_err().kind, "StringTablesChangedOnDisk");
    assert_eq!(std::fs::read(gun.file("fr")).unwrap(), rewritten);
}

#[test]
fn a_later_stage_does_not_save_over_outside_changes_that_undo_put_back() {
    let Some(gun) = Gun::open() else { return };
    forced_apply_over_outside_bytes(&gun);
    gun.call("SaveStringTables", "en").unwrap();
    let args = [gun.plugin.clone(), json!("en"), json!("STRINGS"), json!(1), json!("X")];
    gun.strings.invoke("SetString", &args).unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(gun.call("SaveStringTables", "en").unwrap_err().kind, "StringTablesChangedOnDisk");
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
    gun.history("Redo").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
}

fn set_first_string(gun: &Gun, text: &str) {
    let args = [gun.plugin.clone(), json!("en"), json!("STRINGS"), json!(1), json!(text)];
    gun.strings.invoke("SetString", &args).unwrap();
    gun.call("SaveStringTables", "en").unwrap();
}

#[test]
fn redo_is_refused_after_a_save_replaced_the_undone_tables() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    gun.history("Undo").unwrap();
    set_first_string(&gun, "Canon");
    assert_eq!(gun.history("Redo").unwrap_err().kind, "StringTableModifiedExternally");
    assert_eq!(gun.entries("en"), rows(&[(1, "Canon")]));
}

#[test]
fn a_save_that_removes_an_undone_string_drops_the_redo() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    set_first_string(&gun, "Canon");
    gun.history("Undo").unwrap();
    remove_string(&gun, 2);
    gun.call("SaveStringTables", "en").unwrap();
    assert_eq!(history_counts(&gun), (0, 0));
    assert_eq!(gun.entries("en"), rows(&[(1, "Canon")]));
}

fn remove_string(gun: &Gun, id: u32) {
    let args = [gun.plugin.clone(), json!("en"), json!("STRINGS"), json!(id)];
    gun.strings.invoke("RemoveString", &args).unwrap();
}

fn history_counts(gun: &Gun) -> (u64, u64) {
    let status = gun.history("GetHistoryStatus").unwrap();
    (status["undoCount"].as_u64().unwrap(), status["redoCount"].as_u64().unwrap())
}

#[test]
fn removing_a_string_leaves_no_undo_back_to_it() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.call("DelocalizePlugin", "en").unwrap();
    remove_string(&gun, 1);
    assert_eq!(history_counts(&gun), (0, 0));
    assert_eq!(gun.history("GetHistoryStatus").unwrap()["dirty"], true);
}

fn saved_plugin_is_localized(gun: &Gun) -> bool {
    std::fs::read(gun.data.join("Patch.esp")).unwrap()[8] & 0x80 != 0
}

#[test]
fn a_redo_cannot_restore_a_string_removed_from_an_unsaved_stage() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.history("Undo").unwrap();
    remove_string(&gun, 1);
    let _ = gun.history("Redo");
    gun.call("SaveStringTables", "en").unwrap();
    gun.history("SavePlugin").unwrap();
    assert!(!saved_plugin_is_localized(&gun));
}

#[test]
fn a_redo_cannot_restore_a_string_removed_from_a_saved_table() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.history("Undo").unwrap();
    remove_string(&gun, 1);
    let _ = gun.history("Redo");
    gun.history("SavePlugin").unwrap();
    let _ = gun.history("Undo");
    gun.call("SaveStringTables", "en").unwrap();
    assert!(!saved_plugin_is_localized(&gun));
}

#[test]
fn a_save_keeps_the_strings_the_plugin_file_uses() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.history("SavePlugin").unwrap();
    let localized = std::fs::read(gun.data.join("Patch.esp")).unwrap();
    gun.history("Undo").unwrap();
    gun.history("SavePlugin").unwrap();
    remove_string(&gun, 1);
    std::fs::write(gun.data.join("Patch.esp"), localized).unwrap();
    assert_eq!(gun.call("SaveStringTables", "en").unwrap_err().kind, "StringsStillReferenced");
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun")]));
}

// SavePlugin with allowOverride: it writes the localized plugin while its tables are still staged.
fn save_before_tables(gun: &Gun) {
    let args = [gun.plugin.clone(), json!(true), json!(true)];
    gun.workspace.invoke("SavePlugin", &args).unwrap();
}

#[test]
fn discarding_the_plugin_keeps_a_stage_the_saved_plugin_needs() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    save_before_tables(&gun);
    gun.history("DiscardPlugin").unwrap();
    gun.history("OpenPlugin").unwrap();
    let recover = [gun.plugin.clone(), json!("en"), json!(false), json!(true)];
    gun.strings.invoke("SaveStringTables", &recover).unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun")]));
}

#[test]
fn a_forced_discard_keeps_a_stage_the_saved_plugin_needs() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    save_before_tables(&gun);
    let forced = [gun.plugin.clone(), json!("en"), json!(true)];
    let err = gun.strings.invoke("DiscardStringEdits", &forced).unwrap_err();
    assert_eq!(err.kind, "StringsStillReferenced");
    gun.call("SaveStringTables", "en").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun")]));
}

#[test]
fn a_forced_discard_keeps_a_stage_the_open_plugin_needs() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    let forced = [gun.plugin.clone(), json!("en"), json!(true)];
    let err = gun.strings.invoke("DiscardStringEdits", &forced).unwrap_err();
    assert_eq!(err.kind, "StringsStillReferenced");
    save_before_tables(&gun);
    gun.call("SaveStringTables", "en").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun")]));
}

#[test]
fn a_forced_discard_of_an_undone_localize_leaves_no_redo() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.history("Undo").unwrap();
    let forced = [gun.plugin.clone(), json!("en"), json!(true)];
    assert_eq!(gun.strings.invoke("DiscardStringEdits", &forced).unwrap()["discarded"], true);
    assert_eq!(history_counts(&gun), (0, 0));
    let _ = gun.history("Redo");
    gun.history("SavePlugin").unwrap();
    assert!(!saved_plugin_is_localized(&gun));
}

#[test]
fn undo_after_saving_the_plugin_keeps_the_strings_it_uses() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    gun.history("SavePlugin").unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun"), (2, "Rifle")]));
}

/// A Localize stage whose tables were replaced outside, then applied over with `force`.
fn forced_apply_over_outside_bytes(gun: &Gun) {
    gun.call("LocalizePlugin", "en").unwrap();
    std::fs::create_dir_all(gun.data.join("Strings")).unwrap();
    std::fs::write(gun.file("en"), b"changed outside").unwrap();
    let edits = json!([{"recordPlugin": "Patch.esp", "localId": 0x800, "subrecord": "FULL", "text": "Rifle"}]);
    gun.strings.invoke("ApplyStringEdits", &[gun.plugin.clone(), json!("en"), edits, json!(true)]).unwrap();
}

#[test]
fn a_second_apply_keeps_the_copy_of_the_outside_bytes() {
    let Some(gun) = Gun::open() else { return };
    forced_apply_over_outside_bytes(&gun);
    gun.apply("Pistol").unwrap();
    gun.history("Undo").unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn a_save_that_changes_no_bytes_keeps_the_copy_of_the_outside_bytes() {
    let Some(gun) = Gun::open() else { return };
    forced_apply_over_outside_bytes(&gun);
    gun.call("SaveStringTables", "en").unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn discarding_after_an_undo_returns_to_the_saved_string_tables() {
    let Some(gun) = Gun::open() else { return };
    forced_apply_over_outside_bytes(&gun);
    gun.call("SaveStringTables", "en").unwrap();
    let saved = std::fs::read(gun.file("en")).unwrap();
    gun.history("Undo").unwrap();
    gun.history("DiscardPlugin").unwrap();
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), saved);
}

#[test]
fn closing_with_discard_restores_the_tables_the_saved_plugin_uses() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    gun.history("SavePlugin").unwrap();
    let saved = gun.entries("en");
    gun.history("Undo").unwrap();
    gun.workspace.invoke("ClosePlugin", &[gun.plugin.clone(), json!(true)]).unwrap();
    assert_eq!(gun.entries("en"), saved);
}

#[test]
fn discarding_the_plugin_drops_its_stage() {
    let Some(gun) = Gun::open() else { return };
    forced_apply_over_outside_bytes(&gun);
    gun.history("DiscardPlugin").unwrap();
    gun.history("OpenPlugin").unwrap();
    assert_eq!(gun.call("SaveStringTables", "en").unwrap_err().kind, "NoStagedStrings");
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn discarding_the_plugin_keeps_saved_string_tables() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    set_first_string(&gun, "Canon");
    gun.history("DiscardPlugin").unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Canon"), (2, "Rifle")]));
}

#[test]
fn discarding_the_plugin_does_not_write_over_outside_changes() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    gun.call("SaveStringTables", "en").unwrap();
    gun.apply("Rifle").unwrap();
    std::fs::write(gun.file("en"), b"changed outside").unwrap();
    assert_eq!(gun.history("DiscardPlugin").unwrap_err().kind, "StringTableModifiedExternally");
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
}

#[test]
fn a_forced_same_text_apply_can_be_undone_and_the_stage_saved_again() {
    let Some(gun) = Gun::open() else { return };
    gun.call("LocalizePlugin", "en").unwrap();
    std::fs::create_dir_all(gun.data.join("Strings")).unwrap();
    std::fs::write(gun.file("en"), b"changed outside").unwrap();
    let edits = json!([{"recordPlugin": "Patch.esp", "localId": 0x800, "subrecord": "FULL", "text": "Gun"}]);
    gun.strings.invoke("ApplyStringEdits", &[gun.plugin.clone(), json!("en"), edits, json!(true)]).unwrap();
    gun.history("Undo").unwrap();
    assert_eq!(std::fs::read(gun.file("en")).unwrap(), b"changed outside");
    assert_eq!(gun.call("SaveStringTables", "en").unwrap_err().kind, "StringTablesChangedOnDisk");
    gun.strings.invoke("SaveStringTables", &[gun.plugin.clone(), json!("en"), json!(true)]).unwrap();
    assert_eq!(gun.entries("en"), rows(&[(1, "Gun")]));
    assert_eq!(gun.call("DelocalizePlugin", "en").unwrap()["status"], "converted");
}
