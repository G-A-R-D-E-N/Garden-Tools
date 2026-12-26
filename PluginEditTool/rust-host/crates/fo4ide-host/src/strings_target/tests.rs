use std::collections::HashMap;
use std::path::Path;
use std::sync::{Arc, RwLock};

use radicle_ffi::localization::StringSource;
use serde_json::json;

use crate::rpc::RpcTarget;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

use super::io::{capture_file_backups, restore_file_backups};
use super::sibling::{discover_sibling_languages, remap_tables_in_dir, string_table_filename, StringIdRemap};
use super::test_tables::BinaryStringTable;
use super::types::StagedEntry;
use super::{language_arg, refuse_official_name, revalidate_stage, StringsTarget};

fn target() -> StringsTarget {
    let runtime = RadicleRuntime::without_library();
    let settings = Arc::new(RwLock::new(Settings::default()));
    let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
    StringsTarget::new(runtime, settings, &workspace)
}

#[test]
fn language_defaults_and_rejects_non_letters() {
    assert_eq!(language_arg(&[], 1).unwrap(), "en");
    assert_eq!(language_arg(&[json!("p"), json!(" DE ")], 1).unwrap(), "de");
    assert_eq!(language_arg(&[json!("p"), json!("../x")], 1).unwrap_err().kind, "InvalidLanguage");
}

#[test]
fn unknown_method_and_missing_arguments_are_reported() {
    let t = target();
    assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    assert_eq!(t.invoke("LocalizePlugin", &[]).unwrap_err().kind, "InvalidArguments");
    assert_eq!(
        t.invoke("LocalizePlugin", &[json!("C:/x/a.esp")]).unwrap_err().kind,
        "RadicleUnavailable"
    );
    assert_eq!(
        t.invoke("LookupString", &[json!("a.esp"), json!("en"), json!(-1)]).unwrap_err().kind,
        "InvalidStringId"
    );
}

#[test]
fn string_edits_and_translation_writes_are_routed() {
    let t = target();
    let args = [json!("C:/x/a.esp"), json!("en"), json!("strings"), json!(1), json!("text")];
    let calls: [(&str, &[serde_json::Value]); 6] = [
        ("SetString", &args),
        ("AddString", &[json!("C:/x/a.esp"), json!("en"), json!("strings"), json!("text")]),
        ("RemoveString", &args[..4]),
        ("ImportStrings", &[json!("C:/x/a.esp"), json!("en"), json!("strings"), json!("{}"), json!("merge")]),
        ("TranslationApply", &[json!("a.esp"), json!("[{}]"), json!("en"), json!("fr")]),
        ("TranslationDictionaryBuild", &[json!("a.esp"), json!("en"), json!("fr")]),
    ];
    for (method, call) in calls {
        assert_eq!(t.invoke(method, call).unwrap_err().kind, "RadicleUnavailable", "{method}");
    }
    let bad_mode = [json!("C:/x/a.esp"), json!("en"), json!("strings"), json!("{}"), json!("all")];
    assert_eq!(t.invoke("ImportStrings", &bad_mode).unwrap_err().kind, "ImportModeInvalid");
}

#[test]
fn official_plugins_are_refused_for_string_writes() {
    let official = |name: &str| Ok(name.eq_ignore_ascii_case("Fallout4.esm"));
    let err = refuse_official_name("c:/games/data/fallout4.esm", "StringSaveProtected", official).unwrap_err();
    assert_eq!(err.kind, "StringSaveProtected");
    assert!(err.message.ends_with("fallout4.esm"), "{}", err.message);
    for shared in ["c:/games/data/fallout4.esp", "c:/mods/fallout4.esl"] {
        let err = refuse_official_name(shared, "PluginReadOnly", official).unwrap_err();
        assert_eq!(err.kind, "PluginReadOnly", "{shared}");
    }
    refuse_official_name("c:/games/data/patch.esp", "PluginReadOnly", official).unwrap();
}

#[test]
fn write_methods_refuse_official_string_tables() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let settings = Arc::new(RwLock::new(Settings::default()));
    let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
    let t = StringsTarget::new(runtime, settings, &workspace);
    for plugin in ["C:/x/Data/Fallout4.esm", "C:/x/Data/Fallout4.esp", "C:/x/Data/DLCRobot.esl"] {
        let p = json!(plugin);
        let calls = [
            ("SetLocalizedFlag", "PluginReadOnly", vec![p.clone(), json!(true)]),
            ("LocalizePlugin", "PluginReadOnly", vec![p.clone(), json!("en")]),
            ("SaveStringTables", "StringSaveProtected", vec![p.clone(), json!("en")]),
            ("AddString", "PluginReadOnly", vec![p.clone(), json!("en"), json!("strings"), json!("x")]),
            ("TranslationApply", "PluginReadOnly", vec![p.clone(), json!("[{}]"), json!("en"), json!("fr")]),
        ];
        for (method, kind, args) in calls {
            assert_eq!(t.invoke(method, &args).unwrap_err().kind, kind, "{method} {plugin}");
        }
    }
}

#[test]
fn discard_reports_nothing_staged() {
    let t = target();
    let reply = t.invoke("DiscardStringEdits", &[json!("C:/x/a.esp")]).unwrap();
    assert_eq!(reply["discarded"], false);
    assert_eq!(
        t.invoke("SaveStringTables", &[json!("C:/x/a.esp")]).unwrap_err().kind,
        "PluginNotOpen"
    );
}

#[test]
fn revalidate_stage_evicts_saved_and_keeps_unsaved_for_recovery() {
    let key = ("c:/x/a.esp".to_string(), "en".to_string());
    let mut staged = HashMap::new();
    staged.insert(
        key.clone(),
        StagedEntry { session_instance: 1, env_generation: 0, table_revision: 0, saved: true, tables: (), baseline: Vec::new(), earlier: Vec::new(), localize: false, overwrote_outside: false, writes: Default::default() },
    );

    // A saved stage is dropped, sibling languages too, so the next edit or save reads the files again.
    let sibling = (key.0.clone(), "fr".to_string());
    staged.insert(
        sibling.clone(),
        StagedEntry { session_instance: 1, env_generation: 0, table_revision: 0, saved: true, tables: (), baseline: Vec::new(), earlier: Vec::new(), localize: false, overwrote_outside: false, writes: Default::default() },
    );
    assert!(!revalidate_stage(&mut staged, &key, 1, 0, false).unwrap());
    assert!(!staged.contains_key(&key));
    assert!(!staged.contains_key(&sibling));

    // Saved stage from a previous session is evicted even when recovery is requested.
    staged.insert(
        key.clone(),
        StagedEntry { session_instance: 1, env_generation: 0, table_revision: 0, saved: true, tables: (), baseline: Vec::new(), earlier: Vec::new(), localize: false, overwrote_outside: false, writes: Default::default() },
    );
    assert!(!revalidate_stage(&mut staged, &key, 2, 0, true).unwrap());
    assert!(!staged.contains_key(&key));

    // Unsaved stage from a previous session is rejected by default, but allowed for explicit recovery.
    staged.insert(
        key.clone(),
        StagedEntry { session_instance: 2, env_generation: 0, table_revision: 0, saved: false, tables: (), baseline: Vec::new(), earlier: Vec::new(), localize: false, overwrote_outside: false, writes: Default::default() },
    );
    let err = revalidate_stage(&mut staged, &key, 3, 0, false).unwrap_err();
    assert_eq!(err.kind, "StagedStringsSessionConflict");
    assert!(staged.contains_key(&key));

    assert!(revalidate_stage(&mut staged, &key, 3, 0, true).unwrap());
    assert!(staged.contains_key(&key));

    // Unsaved edits also survive an environment reload, as a conflict.
    let err = revalidate_stage(&mut staged, &key, 2, 1, false).unwrap_err();
    assert_eq!(err.kind, "StagedStringsSessionConflict");
    assert!(staged.contains_key(&key));
    assert!(revalidate_stage(&mut staged, &key, 2, 1, true).unwrap());
}

#[test]
fn apply_string_edits_requires_record_references_and_radicle() {
    let t = target();

    assert_eq!(
        t.invoke("ApplyStringEdits", &[json!("C:/x/a.esp"), json!("en"), json!([])])
            .unwrap_err()
            .kind,
        "InvalidArguments"
    );

    assert_eq!(
        t.invoke(
            "ApplyStringEdits",
            &[
                json!("C:/x/a.esp"),
                json!("en"),
                json!([{"kind": "STRINGS", "id": 10, "text": "Hello"}]),
            ],
        )
        .unwrap_err()
        .kind,
        "UnsupportedStringEdit"
    );

    assert_eq!(
        t.invoke(
            "ApplyStringEdits",
            &[
                json!("C:/x/a.esp"),
                json!("en"),
                json!([{"kind": "STRINGS", "id": 10, "remove": true}]),
            ],
        )
        .unwrap_err()
        .kind,
        "UnsupportedStringEdit"
    );

    assert_eq!(
        t.invoke(
            "ApplyStringEdits",
            &[
                json!("C:/x/a.esp"),
                json!("en"),
                json!([{
                    "recordPlugin": "a.esp",
                    "localId": 2048,
                    "subrecord": "FULL",
                    "index": 0,
                    "text": "Updated Name"
                }]),
            ],
        )
        .unwrap_err()
        .kind,
        "RadicleUnavailable"
    );
}

fn radicle() -> Option<RadicleRuntime> {
    let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    runtime.library.is_some().then_some(runtime)
}

#[test]
fn sibling_remap_copies_every_table_kind_and_rejects_conflicting_text() {
    let Some(runtime) = radicle() else { return };
    let lib = runtime.library.as_ref().unwrap();
    for kind in StringSource::ALL {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join(string_table_filename("TestMod.esp", "de", kind));
        let table = BinaryStringTable {
            entries: vec![(1, 0), (3, 1)],
            payloads: vec![b"Hallo Welt\0".to_vec(), b"Anderer Text\0".to_vec()],
        };
        std::fs::write(&path, table.serialize(kind).unwrap()).unwrap();
        let remap = |old_id, new_id| {
            let remaps = [StringIdRemap { kind, old_id, new_id }];
            remap_tables_in_dir(lib, dir.path(), dir.path(), "TestMod.esp", "de", &remaps)
        };

        let updated = remap(1, 2).unwrap();
        assert_eq!(updated[0].0, path);
        let parsed = BinaryStringTable::parse(&updated[0].1, kind).unwrap();
        let rows: Vec<(u32, &[u8])> =
            parsed.entries.iter().map(|&(id, i)| (id, parsed.payloads[i].as_slice())).collect();
        let (hallo, other) = (b"Hallo Welt\0".as_slice(), b"Anderer Text\0".as_slice());
        assert_eq!(rows, [(1, hallo), (2, hallo), (3, other)]);

        std::fs::write(&path, &updated[0].1).unwrap();
        assert!(remap(1, 2).unwrap().is_empty());
        for (old_id, message) in [(1, "a different translation"), (7, "an unrelated translation")] {
            let error = remap(old_id, 3).unwrap_err();
            assert_eq!(error.kind, "SiblingTranslationRemapConflict");
            assert!(error.message.contains(message), "{}", error.message);
        }
    }
}

#[test]
fn remap_tables_in_dir_preserves_sibling_language_translations() {
    let Some(runtime) = radicle() else { return };
    let dir = tempfile::tempdir().unwrap();
    let strings_dir = dir.path().join("Strings");
    std::fs::create_dir_all(&strings_dir).unwrap();

    let de_table = BinaryStringTable {
        entries: vec![(1, 0)],
        payloads: vec![b"Lasergewehr\0".to_vec()],
    };
    let de_path = strings_dir.join("TestMod_de.STRINGS");
    std::fs::write(&de_path, de_table.serialize(StringSource::Normal).unwrap()).unwrap();

    let siblings = discover_sibling_languages(
        &strings_dir,
        "TestMod.esp",
        "en",
        std::iter::empty(),
        "c:/fo4/data/testmod.esp",
    )
    .unwrap();
    assert_eq!(siblings, vec!["de".to_string()]);

    let updated = remap_tables_in_dir(
        runtime.library.as_ref().unwrap(),
        &strings_dir,
        &strings_dir,
        "TestMod.esp",
        "de",
        &[StringIdRemap {
            kind: StringSource::Normal,
            old_id: 1,
            new_id: 2,
        }],
    )
    .unwrap();
    assert_eq!(updated.len(), 1);
    assert_eq!(updated[0].0, de_path);

    let parsed = BinaryStringTable::parse(&updated[0].1, StringSource::Normal).unwrap();
    assert_eq!(parsed.entries.len(), 2);
    assert_eq!(parsed.entries[0].0, 1);
    assert_eq!(parsed.payloads[parsed.entries[0].1], b"Lasergewehr\0");
    assert_eq!(parsed.entries[1].0, 2);
    assert_eq!(parsed.payloads[parsed.entries[1].1], b"Lasergewehr\0");
}

#[test]
fn restore_file_backups_restores_modified_and_removes_created_without_touching_unchanged() {
    let dir = tempfile::tempdir().unwrap();
    let existing = dir.path().join("TestMod_en.STRINGS");
    let unchanged = dir.path().join("TestMod_en.DLSTRINGS");
    let created = dir.path().join("TestMod_en.ILSTRINGS");

    std::fs::write(&existing, b"original-strings").unwrap();
    std::fs::write(&unchanged, b"untouched-dlstrings").unwrap();

    let backups = capture_file_backups(&[existing.clone(), unchanged.clone(), created.clone()]).unwrap();

    std::fs::write(&existing, b"corrupted-strings").unwrap();
    std::fs::write(&created, b"newly-created").unwrap();

    restore_file_backups(&backups).unwrap();

    assert_eq!(std::fs::read(&existing).unwrap(), b"original-strings");
    assert_eq!(std::fs::read(&unchanged).unwrap(), b"untouched-dlstrings");
    assert!(!created.exists());
}

#[test]
fn record_string_methods_see_the_archives() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    if runtime.library.is_none() {
        return;
    }
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(&data).unwrap();
    let mut cfg = Settings::default();
    cfg.output_folder = data.to_string_lossy().into_owned();
    let settings = Arc::new(RwLock::new(cfg));
    let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
    let plugin = json!(data.join("Patch.esp").to_string_lossy());
    for method in ["CreateEmptyPlugin", "OpenPlugin"] {
        workspace.invoke(method, std::slice::from_ref(&plugin)).unwrap();
    }
    let t = StringsTarget::new(runtime, settings, &workspace);
    // An archive the game loads but nobody can read, so a method that looks only at loose files passes over it.
    std::fs::write(data.join("Patch - Main.ba2"), b"not an archive").unwrap();
    let edits = json!([{"recordPlugin": "Patch.esp", "localId": 2048, "subrecord": "FULL", "text": "x"}]);
    for (method, args) in [
        ("ApplyStringEdits", vec![plugin.clone(), json!("en"), edits]),
        ("LocalizePlugin", vec![plugin.clone(), json!("en")]),
    ] {
        let err = t.invoke(method, &args).unwrap_err();
        assert_eq!(err.kind, "StringTablesLoadFailed", "{method}: {}", err.message);
    }
    assert!(!data.join("Strings").exists());
}

#[test]
fn table_edits_reach_disk_only_on_save_and_survive_reloads_and_outside_changes() {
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
    let mut cfg = Settings::default();
    cfg.output_folder = data.to_string_lossy().into_owned();
    let settings = Arc::new(RwLock::new(cfg));
    let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
    let plugin = json!(data.join("Patch.esp").to_string_lossy());
    workspace.invoke("CreateEmptyPlugin", std::slice::from_ref(&plugin)).unwrap();
    let t = StringsTarget::new(runtime.clone(), settings, &workspace);
    let add = [plugin.clone(), json!("en"), json!("strings"), json!("Hello")];
    let save = [plugin.clone(), json!("en")];
    let file = data.join("Strings").join("Patch_en.STRINGS");

    // The plugin was never opened, and nothing is written before Save.
    t.invoke("AddString", &add).unwrap();
    assert!(!file.exists());

    runtime.env_state.write().unwrap().generation += 1;
    for (method, args) in [("AddString", &add[..]), ("SaveStringTables", &save[..])] {
        assert_eq!(t.invoke(method, args).unwrap_err().kind, "StagedStringsSessionConflict", "{method}");
    }
    assert_eq!(t.invoke("DiscardStringEdits", &save).unwrap()["discarded"], true);
    assert_eq!(t.invoke("SaveStringTables", &save).unwrap_err().kind, "NoStagedStrings");
    assert!(!file.exists());

    t.invoke("AddString", &add).unwrap();
    t.invoke("SaveStringTables", &save).unwrap();
    assert!(file.exists());
    std::fs::write(&file, b"changed outside").unwrap();
    assert_eq!(t.invoke("SaveStringTables", &save).unwrap_err().kind, "NoStagedStrings");
    assert_eq!(std::fs::read(&file).unwrap(), b"changed outside");
}
