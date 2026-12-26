use std::fs::File;
use std::path::Path;

use super::resolve::{archived_language, format_listed_table_row, GameArchives};
use super::*;

fn create_stub_file(path: &Path) {
    File::create(path).unwrap();
}

#[test]
fn resolves_case_insensitive_loose_records_skipped_archives_and_avoids_dangling_stage_paths() {
    let dir = tempfile::tempdir().unwrap();
    let (data, loose) = (dir.path(), dir.path().join("Strings"));
    std::fs::create_dir_all(&loose).unwrap();
    let loose_normal = loose.join("mymod_en.strings");
    create_stub_file(&loose_normal);
    create_stub_file(&data.join("Base - Interface.ba2"));
    let good_ba2 = data.join("MyMod - Main.ba2");
    create_stub_file(&good_ba2);
    create_stub_file(&data.join("Unrelated - Main.ba2"));
    let game = GameArchives { plugins: vec!["Base.esm".into()], ..Default::default() };
    assert_eq!(candidate_string_archives(data, "MyMod", &game)[0], good_ba2);
    let resolved = resolve_strings_dir_with_ba2_ops(
        data,
        &loose,
        "MyMod.esp",
        "en",
        &game,
        |p, _| {
            if p == good_ba2 {
                Ok(vec![(
                    "strings/mymod_en.dlstrings".into(),
                    "Strings\\MyMod_en.DLSTRINGS".into(),
                )])
            } else {
                Err(format!("{}: corrupt", display(p)))
            }
        },
        |_, _, dest| {
            File::create(dest)
                .map(|_| ())
                .map_err(|e| RpcError::new("StringTablesSnapshotFailed", e.to_string()))
        },
    )
    .unwrap();
    assert_eq!(resolved.skipped_archives.len(), 1);
    assert!(resolved.skipped_archives[0].path.contains("Base - Interface.ba2"));
    assert_eq!(
        format_listed_table_row(StringSource::Normal, "temp", &resolved)["path"],
        display(&loose_normal)
    );
    let ba2_row = format_listed_table_row(StringSource::Dl, "temp", &resolved);
    assert_eq!(ba2_row["source"], "ba2");
    assert!(ba2_row.get("pending").is_none());
    assert_eq!(
        ba2_row["path"],
        format!("{}::Strings\\MyMod_en.DLSTRINGS", display(&good_ba2))
    );
}

#[test]
fn propagates_ba2_extract_failure_during_staging() {
    let dir = tempfile::tempdir().unwrap();
    create_stub_file(&dir.path().join("MyMod - Interface.ba2"));
    let err = resolve_strings_dir_with_ba2_ops(
        dir.path(),
        &dir.path().join("Strings"),
        "MyMod.esp",
        "en",
        &GameArchives::default(),
        |_, _| {
            Ok(vec![(
                "strings/mymod_en.strings".into(),
                "Strings\\MyMod_en.STRINGS".into(),
            )])
        },
        |_, _, _| Err(RpcError::new("StringTablesSnapshotFailed", "extract boom")),
    )
    .err()
    .expect("extract error must propagate");
    assert_eq!(err.kind, "StringTablesSnapshotFailed");
}

#[test]
fn rejects_ambiguous_case_insensitive_loose_table_matches() {
    let loose_dir = Path::new("Strings");
    let err = select_unique_loose_match(
        loose_dir,
        "MyMod_en.STRINGS",
        vec![
            loose_dir.join("MyMod_en.STRINGS"),
            loose_dir.join("mymod_en.strings"),
        ],
    )
    .unwrap_err();
    assert_eq!(err.kind, "StringTablesLoadFailed");
    assert!(err.message.contains("Ambiguous loose string tables"));

    let single = select_unique_loose_match(
        loose_dir,
        "MyMod_en.STRINGS",
        vec![loose_dir.join("mymod_en.strings")],
    )
    .unwrap();
    assert_eq!(single, Some(loose_dir.join("mymod_en.strings")));
}

#[test]
fn tables_read_from_an_unsaved_stage_are_marked_pending() {
    let dir = tempfile::tempdir().unwrap();
    let loose = dir.path().join("Strings");
    let mut resolved = resolve_strings_dir_with_ba2_ops(
        dir.path(),
        &loose,
        "MyMod.esp",
        "en",
        &GameArchives::default(),
        |_, _| Ok(Vec::new()),
        |_, _, _| Ok(()),
    )
    .unwrap();
    resolved.read_from(types::TempStageDir::create().unwrap(), &loose, "MyMod.esp", "en");
    assert_eq!(format_listed_table_row(StringSource::Normal, "temp", &resolved)["pending"], true);
}

#[test]
fn an_unreadable_ini_archive_list_refuses_new_strings() {
    GameArchives::default().require_ini().unwrap();
    let game = GameArchives { ini_error: Some("locked".into()), ..Default::default() };
    let err = game.require_ini().unwrap_err();
    assert_eq!(err.kind, "StringTablesLoadFailed");
    assert!(err.message.ends_with("locked"), "{}", err.message);
}

#[test]
fn archive_entries_name_the_languages_of_their_own_plugin() {
    assert_eq!(archived_language("Strings\\MyMod_DE.ILSTRINGS", "MyMod").as_deref(), Some("de"));
    for other in ["strings/mymod_extra_de.strings", "strings/other_de.strings", "strings/mymod_de.txt"] {
        assert_eq!(archived_language(other, "MyMod"), None, "{other}");
    }
}

#[test]
fn plugin_folder_tables_win_and_the_data_folder_fills_the_rest() {
    let dir = tempfile::tempdir().unwrap();
    let (folder, data) = (dir.path().join("mod"), dir.path().join("Data"));
    std::fs::create_dir_all(folder.join("Strings")).unwrap();
    std::fs::create_dir_all(data.join("Strings")).unwrap();
    std::fs::write(folder.join("Strings/MyMod_en.STRINGS"), b"mod").unwrap();
    std::fs::write(data.join("Strings/MyMod_en.STRINGS"), b"data").unwrap();
    std::fs::write(data.join("Strings/MyMod_en.DLSTRINGS"), b"data").unwrap();
    create_stub_file(&data.join("MyMod - Main.ba2"));
    let game = GameArchives { fallback: Some(data), ..Default::default() };
    let resolved = resolve_strings_dir_with_ba2_ops(
        &folder,
        &folder.join("Strings"),
        "MyMod.esp",
        "en",
        &game,
        |_, _| {
            Ok(vec![(
                "strings/mymod_en.ilstrings".into(),
                "Strings\\MyMod_en.ILSTRINGS".into(),
            )])
        },
        |_, _, dest| {
            File::create(dest)
                .map(|_| ())
                .map_err(|e| RpcError::new("StringTablesSnapshotFailed", e.to_string()))
        },
    )
    .unwrap();
    let staged = &resolved.effective_dir;
    assert_eq!(std::fs::read(staged.join("MyMod_en.STRINGS")).unwrap(), b"mod");
    assert_eq!(std::fs::read(staged.join("MyMod_en.DLSTRINGS")).unwrap(), b"data");
    assert!(staged.join("MyMod_en.ILSTRINGS").exists());
}

#[test]
fn later_plugins_archives_come_first_and_unowned_ones_last() {
    let dir = tempfile::tempdir().unwrap();
    for name in ["Loose - Interface.ba2", "MyMod - Main.ba2", "Patch - Main.ba2"] {
        create_stub_file(&dir.path().join(name));
    }
    let game = GameArchives {
        plugins: vec!["MyMod.esp".into(), "Patch.esp".into()],
        ini: vec!["Loose - Interface.ba2".into()],
        ..Default::default()
    };
    assert_eq!(
        candidate_string_archives(dir.path(), "MyMod", &game),
        ["Patch - Main.ba2", "MyMod - Main.ba2", "Loose - Interface.ba2"].map(|name| dir.path().join(name))
    );
}
