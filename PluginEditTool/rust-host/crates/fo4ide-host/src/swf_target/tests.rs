use std::fs;
use std::path::Path;
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use super::archives::archive_roots;
use super::args::{expected_arguments, normalize_asset_path, parse_hex_color, parse_label_row};
use super::query::kind_name;
use super::save::{backup_existing, file_stamp, write_staged};
use super::*;
use crate::assets_index::{AssetRootEntry, RootLayer};

fn target() -> SwfTarget {
    SwfTarget::new(
        RadicleRuntime::from_discovery(Some(Path::new("missing_radicle_for_swf_test.dll")), None),
        Arc::new(RwLock::new(Settings::default())),
    )
}

fn reply(value: Value) -> Value {
    serde_json::from_str(value.as_str().expect("swf replies are JSON strings")).unwrap()
}

// Constraint: the test binary stands in for the running game, so only Windows finds it as an exe.
#[cfg(windows)]
#[test]
fn a_save_into_a_second_data_folder_is_refused_while_its_game_runs() {
    let dir = tempfile::tempdir().unwrap();
    let (active, second) = (dir.path().join("Active"), dir.path().join("Second"));
    std::fs::create_dir_all(active.join("Data")).unwrap();
    std::fs::create_dir_all(second.join("Data")).unwrap();
    let running = std::env::current_exe().unwrap();
    std::fs::write(second.join(running.file_name().unwrap()), b"").unwrap();
    let settings = Settings {
        data_folder: active.join("Data").to_string_lossy().into_owned(),
        fallout4_path: second.to_string_lossy().into_owned(),
        ..Settings::default()
    };
    let swf = SwfTarget::new(
        RadicleRuntime::without_library(),
        Arc::new(RwLock::new(settings)),
    );
    let refused = swf
        .check_write_guard(&second.join("Data").join("a.swf"))
        .unwrap_err();
    assert!(
        refused.message.starts_with("Refusing to write into game Data/"),
        "{}",
        refused.message
    );
}

#[test]
fn invalid_arguments_are_refused_before_radicle_is_needed() {
    let swf = target();
    let cases: [(&str, Vec<Value>, &str); 8] = [
        ("Open", vec![], "argument 0 is missing"),
        ("Open", vec![json!(5)], "argument 0 must be a string"),
        (
            "Timeline",
            vec![json!(-1)],
            "argument 0 must not be negative",
        ),
        (
            "FrameLabels",
            vec![json!(70000)],
            "argument 0 must be an integer from 0..65535",
        ),
        (
            "RenameLabel",
            vec![json!(1), json!(0)],
            "argument 2 is missing",
        ),
        (
            "SetTransform",
            vec![
                json!(0),
                json!(0),
                json!(0),
                json!(0),
                json!(0),
                json!(0),
                json!(3_000_000_000_i64),
            ],
            "argument 6 must fit a 32-bit integer",
        ),
        (
            "FrameSvg",
            vec![json!("x")],
            "argument 0 must be an integer",
        ),
        (
            "InsertKeyframe",
            vec![json!(1), json!(1.5)],
            "argument 1 must be an integer",
        ),
    ];
    for (method, args, expected) in cases {
        let body = reply(swf.invoke(method, &args).unwrap());
        assert_eq!(body["error"], expected, "{method}");
    }
}

#[test]
fn an_out_of_range_character_or_depth_is_refused_instead_of_wrapping() {
    let swf = target();
    let wraps_to_one = json!(65_537);
    for (method, args, position) in [
        ("FrameLabels", vec![wraps_to_one.clone()], 0),
        ("ShapeSvg", vec![wraps_to_one.clone()], 0),
        ("PlacementList", vec![wraps_to_one.clone()], 0),
        ("RenameLabel", vec![wraps_to_one.clone(), json!(0), json!("a")], 0),
        ("AddLabel", vec![json!(0), json!("a"), wraps_to_one.clone()], 2),
        ("RemoveLabel", vec![wraps_to_one.clone(), json!(0)], 0),
        ("SetDepth", vec![json!(0), wraps_to_one.clone()], 1),
    ] {
        let body = reply(swf.invoke(method, &args).unwrap());
        let expected = format!("argument {position} must be an integer from 0..65535");
        assert_eq!(body["error"], json!(expected), "{method}");
    }
}

#[test]
fn valid_calls_skip_cleanly_without_radicle() {
    let swf = target();
    for (method, args) in [
        ("Open", vec![json!("C:/Data/Interface/a.swf")]),
        ("State", vec![]),
        ("AddLabel", vec![json!(0), json!("intro"), json!(0)]),
        ("ArchiveSwfs", vec![]),
    ] {
        let err = swf.invoke(method, &args).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable", "{method}");
    }
}

#[test]
fn file_dialogs_report_unavailable_without_shell_and_work_with_scripted_dialogs() {
    let swf = target();
    for method in ["BrowseForFile", "SaveAs"] {
        assert_eq!(swf.invoke(method, &[]).unwrap_err().kind, "FileDialogUnavailable");
    }
    let scripted = Arc::new(crate::dialogs::ScriptedDialogs {
        folder: None,
        file: Some("C:/Data/Interface/hud.swf".to_string()),
    });
    let swf_with_dialog = target().with_dialogs(scripted);
    assert_eq!(
        swf_with_dialog.invoke("BrowseForFile", &[]).unwrap(),
        json!("C:/Data/Interface/hud.swf")
    );
    assert_eq!(
        swf_with_dialog.invoke("SaveAs", &[]).unwrap_err().kind,
        "RadicleUnavailable"
    );
    let cancelled = Arc::new(crate::dialogs::ScriptedDialogs {
        folder: None,
        file: None,
    });
    let swf_cancelled = target().with_dialogs(cancelled);
    assert_eq!(
        reply(swf_cancelled.invoke("SaveAs", &[]).unwrap())["saved"],
        ""
    );
    assert_eq!(swf.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
}

#[test]
fn every_classic_swf_method_has_an_argument_table_entry() {
    for method in [
        "Open",
        "OpenArchived",
        "OpenAsset",
        "ArchiveSwfs",
        "State",
        "Characters",
        "Timeline",
        "FrameLabels",
        "Frame",
        "RenameLabel",
        "AddLabel",
        "RemoveLabel",
        "ReadEditText",
        "EditEditText",
        "Placements",
        "SetDepth",
        "PlacementMatrix",
        "SetTransform",
        "InsertKeyframe",
        "ImportBitmap",
        "AbcBlocks",
        "Disassemble",
        "AbcText",
        "InsertAbcInstruction",
        "ReplaceAbcInstruction",
        "ApplyAbcText",
        "CompileAbcAs3",
        "InspectText",
        "ActionTags",
        "Avm1Disassemble",
        "ShapeSvg",
        "FrameSvg",
        "BitmapPng",
        "BitmapJpeg",
        "Undo",
        "Redo",
        "Save",
        "SaveTo",
    ] {
        assert!(expected_arguments(method).is_some(), "{method}");
    }
    assert_eq!(expected_arguments("AddLabel"), Some("ush"));
    assert_eq!(expected_arguments("InsertAbcInstruction"), Some("iuis"));
}

#[test]
fn hex_colors_follow_the_classic_parser() {
    let rgb = u32::from_be_bytes([0, 1, 2, 3]);
    let argb = u32::from_be_bytes([4, 3, 2, 1]);
    assert_eq!(parse_hex_color("").unwrap(), None);
    assert_eq!(
        parse_hex_color(&format!(" #{rgb:06X} ")).unwrap(),
        Some(rgb)
    );
    assert_eq!(
        parse_hex_color(&format!("0x{argb:08x}")).unwrap(),
        Some(argb)
    );
    assert!(parse_hex_color("zz").is_err());
}

#[test]
fn hex_colors_refuse_non_ascii_and_signs_without_panicking() {
    assert!(parse_hex_color("\u{e9}\u{e9}").is_err());
    assert!(parse_hex_color("0\u{e9}1").is_err());
    assert!(parse_hex_color("+1").is_err());
    assert!(parse_hex_color("100000000").is_err());
}

#[test]
fn label_rows_and_kind_names_match_the_classic_shape() {
    assert_eq!(
        parse_label_row("2\t10\tidle loop"),
        Some((2, 10, "idle loop"))
    );
    assert_eq!(parse_label_row("2\tx\tname"), None);
    assert_eq!(kind_name(4), "EditText");
    assert_eq!(kind_name(99), "99");
}

#[test]
fn asset_paths_are_normalised_like_the_archive_resolver() {
    assert_eq!(
        normalize_asset_path("Data\\Interface\\HUDMenu.SWF")
            .ok()
            .as_deref(),
        Some("interface/hudmenu.swf")
    );
    assert!(normalize_asset_path("../x.swf").is_err());
    assert!(normalize_asset_path("c:/x.swf").is_err());
    assert!(normalize_asset_path("data").is_err());
    assert_eq!(
        normalize_asset_path("Data/data/Interface/a.swf")
            .ok()
            .as_deref(),
        Some("interface/a.swf")
    );
}

#[test]
fn staged_writes_replace_the_target_and_leave_no_staging_file() {
    let dir = tempfile::tempdir().unwrap();
    let target = dir.path().join("menu.swf");
    fs::write(&target, b"old").unwrap();
    write_staged(&target, b"new").unwrap();
    assert_eq!(fs::read(&target).unwrap(), b"new");
    let names: Vec<_> = fs::read_dir(dir.path()).unwrap().flatten().collect();
    assert_eq!(names.len(), 1);
}

#[test]
fn staged_writes_never_reuse_a_staging_file_they_do_not_own() {
    let dir = tempfile::tempdir().unwrap();
    let target = dir.path().join("menu.swf");
    let foreign = dir
        .path()
        .join(format!(".menu.swf.{}.0.saving", std::process::id()));
    fs::write(&foreign, b"other writer").unwrap();
    write_staged(&target, b"new").unwrap();
    assert_eq!(fs::read(&target).unwrap(), b"new");
    assert_eq!(fs::read(&foreign).unwrap(), b"other writer");
}

#[test]
fn own_file_keeps_the_first_backup_and_other_files_get_numbered_ones() {
    let dir = std::env::temp_dir().join(format!("fo4ide-swf-backup-{}", std::process::id()));
    fs::create_dir_all(&dir).unwrap();
    let movie = dir.join("menu.swf");
    let backup = |suffix: &str| fs::read(dir.join(format!("menu.swf.{suffix}"))).unwrap();
    fs::write(&movie, b"first").unwrap();
    let opened = file_stamp(&movie);
    backup_existing(&movie, true).unwrap();
    fs::write(&movie, b"second!").unwrap();
    assert_ne!(file_stamp(&movie), opened);
    backup_existing(&movie, true).unwrap();
    assert_eq!(backup("bak"), b"first");
    backup_existing(&movie, false).unwrap();
    assert_eq!(backup("bak1"), b"second!");
    assert_eq!(backup("bak"), b"first");
    fs::remove_dir_all(&dir).unwrap();
}

#[test]
fn archive_roots_search_mo2_mods_high_to_low_before_game_data() {
    let entry = |path: &str, layer| AssetRootEntry {
        path: path.into(),
        kind: "",
        layer,
        exists: true,
        archive_count: 0,
    };
    let low_to_high = vec![
        entry("game", RootLayer::Mo2),
        entry("mods/low", RootLayer::Mo2),
        entry("mods/high", RootLayer::Mo2),
        entry("other", RootLayer::Data),
    ];
    assert_eq!(
        archive_roots(low_to_high, "game".into()),
        ["mods/high", "mods/low", "game"].map(std::path::PathBuf::from)
    );
    assert_eq!(
        archive_roots(vec![entry("other", RootLayer::Data)], "game".into()),
        [std::path::PathBuf::from("game")]
    );
}

#[cfg(windows)]
#[test]
#[ignore = "needs Developer Mode or an elevated shell to create a symlink; run with --ignored"]
fn saving_through_an_alias_targets_the_file_it_points_to() {
    let dir = tempfile::tempdir().unwrap();
    let inside = dir.path().join("inside");
    let outside = dir.path().join("outside");
    fs::create_dir_all(&inside).unwrap();
    fs::create_dir_all(&outside).unwrap();
    let real = inside.join("menu.swf");
    fs::write(&real, b"old").unwrap();
    let alias = outside.join("menu.swf");
    std::os::windows::fs::symlink_file(&real, &alias)
        .expect("creating the test symlink needs Developer Mode or an elevated shell");
    assert_eq!(super::save::resolve_target(&alias), fs::canonicalize(&real).unwrap());
}

fn sample_swf() -> Vec<u8> {
    let mut bytes = b"FWS".to_vec();
    bytes.push(10);
    bytes.extend_from_slice(&39u32.to_le_bytes());
    bytes.extend_from_slice(&[0x00, 0x00, 0x0C, 0x01, 0x00]);
    bytes.extend_from_slice(&[0xC8, 0x09, 0x09, 0x00, 0x01, 0x00, 0x40, 0x00, 0x00, 0x00]);
    bytes.extend_from_slice(&[0x8A, 0x06, 0x26, 0x01, 0x00, 0x09, 0x00, 0x00]);
    bytes.extend_from_slice(b"Art\0");
    bytes.extend_from_slice(&[0x40, 0x00, 0x00, 0x00]);
    bytes
}

#[test]
#[ignore = "needs the native Radicle library with the SWF ABI; set RADICLE_DLL_PATH and run with --ignored"]
fn edits_round_trip_through_the_radicle_library_needs_native_dll() {
    let runtime = RadicleRuntime::from_discovery(None, None);
    assert!(
        runtime
            .library
            .as_ref()
            .is_some_and(|lib| lib.supports_swf()),
        "the Radicle library with the SWF ABI is not loaded: {:?}",
        runtime.load_error
    );
    let dir = tempfile::tempdir().unwrap();
    let source = dir.path().join("menu.swf");
    fs::write(&source, sample_swf()).unwrap();
    let settings = Settings {
        data_folder: dir.path().to_string_lossy().into_owned(),
        ..Settings::default()
    };
    let swf = SwfTarget::new(runtime, Arc::new(RwLock::new(settings)));
    let call = |method: &str, args: &[Value]| reply(swf.invoke(method, args).unwrap());

    let opened = call("Open", &[json!(source.to_string_lossy())]);
    assert_eq!(opened["undo"], 0, "{opened}");
    assert_eq!(opened["dirty"], false);
    assert_eq!(call("Timeline", &[json!(0)])["frameCount"], 1);
    let characters = call("Characters", &[]);
    assert_eq!(characters["characters"][0]["id"], 9, "{characters}");
    assert_eq!(characters["characters"][0]["kind"], "Sprite");
    let placements = call("Placements", &[]);
    let place = &placements["placements"][0];
    assert_eq!(
        (place["depth"].as_i64(), place["character"].as_i64()),
        (Some(1), Some(9))
    );
    let tag = place["tagIndex"].clone();
    let row = call("Frame", &[json!(0), json!(0)])["rows"][0].clone();
    assert_eq!(
        (row["name"].as_str(), row["character"].as_i64()),
        (Some("Art"), Some(9))
    );
    assert_eq!(
        call("PlacementMatrix", std::slice::from_ref(&tag))["hasScale"],
        false
    );
    let moved = call("SetDepth", &[tag, json!(5)]);
    assert_eq!(moved["changed"], true, "{moved}");
    assert_eq!(call("Frame", &[json!(0), json!(0)])["rows"][0]["depth"], 5);
    assert_eq!(call("Undo", &[])["undo"], 0);
    assert_eq!(call("Frame", &[json!(0), json!(0)])["rows"][0]["depth"], 1);
    assert_eq!(call("ShapeSvg", &[json!(9)])["status"], "NotFound");
    assert!(call("FrameSvg", &[json!(0)])["svg"]
        .as_str()
        .unwrap()
        .contains("<svg"));
    assert_eq!(call("AbcBlocks", &[])["blocks"], json!([]));
    assert!(call("Disassemble", &[json!(0), json!(0)])["error"].is_string());

    let added = call("AddLabel", &[json!(0), json!("intro"), json!(0)]);
    assert_eq!(added["changed"], true, "{added}");
    assert_eq!(added["dirty"], true);
    assert_eq!(
        call("FrameLabels", &[json!(0)])["labels"][0]["name"],
        "intro"
    );
    assert_eq!(call("Undo", &[])["undo"], 0);
    assert_eq!(call("Redo", &[])["redo"], 0);

    let destination = dir.path().join("copy.swf");
    let saved = call("SaveTo", &[json!(destination.to_string_lossy())]);
    assert!(saved["saved"].is_string(), "{saved}");
    assert!(fs::read(&destination).unwrap().len() > 39);
    assert_eq!(call("Save", &[])["saved"], saved["saved"]);
    assert_eq!(call("State", &[])["dirty"], false);
    let outside = tempfile::tempdir().unwrap().path().join("x.swf");
    assert!(call("SaveTo", &[json!(outside.to_string_lossy())])["error"].is_string());
}

#[test]
fn open_outside_the_configured_roots_is_refused() {
    let swf = target();
    let err = swf.require_under_roots("C:/elsewhere/a.swf").err().unwrap();
    assert!(err.message.contains("outside the configured"));
}
