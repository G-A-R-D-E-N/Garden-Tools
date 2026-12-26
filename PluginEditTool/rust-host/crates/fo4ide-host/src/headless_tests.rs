use std::path::{Path, PathBuf};

use clap::Parser;
use serde_json::json;

use crate::cell_read_target::tests::{fixture_record, fixture_subrecord, navmesh_plugin};
use crate::cli::Cli;
use crate::headless::{
    check_outcome, compile_args, count_after, dispatch, generate_succeeded, partial_exit,
    save_with_backup, HeadlessArgs, Outcome,
};
use crate::headless_catalog::{capabilities, help_search};
use crate::headless_cdx::{publish_cdx, replace_with_backup};
use crate::headless_env::{add_masters, find_plugin, place_target};
use crate::headless_inspect::{explain_outcome, hazards_outcome, quest_outcome};
use crate::headless_psg::{owning_master, psg_paths};
use crate::headless_shape::{self, OutputFormat, OutputShape};
use crate::plugin_save_guard::content_hash;
use crate::HostServices;

fn services(config: &Path) -> HostServices {
    HostServices::build(config.to_path_buf(), None, PathBuf::from("fo4ide-host")).unwrap()
}

fn names(paths: &[PathBuf]) -> Vec<String> {
    paths
        .iter()
        .map(|p| p.file_name().unwrap().to_string_lossy().into_owned())
        .collect()
}

#[test]
fn a_check_fails_on_errors_and_under_strict_on_warnings() {
    let report = json!({
        "errors": 0, "warnings": 1, "infos": 0,
        "findings": [{"severity": "warning", "code": "HEDR_COUNT", "formKey": "", "editorId": "",
                      "field": "HEDR", "message": "count disagrees"}],
    })
    .to_string();
    let lax = check_outcome("A.esp", &report, false).unwrap();
    assert_eq!(lax.exit, 0);
    assert_eq!(
        lax.text,
        "A.esp: 0 error(s), 1 warning(s), 0 note(s)\nwarning HEDR_COUNT [HEDR]: count disagrees"
    );
    let strict = check_outcome("A.esp", &report, true).unwrap();
    assert_eq!(strict.exit, 1);
    assert!(strict.text.ends_with("--strict: warnings fail the check"));
    assert_eq!(strict.body["strict"], true);
    let errors = json!({"errors": 2, "warnings": 0, "infos": 0, "findings": []}).to_string();
    assert_eq!(check_outcome("A.esp", &errors, false).unwrap().exit, 1);
    assert!(check_outcome("A.esp", "not json", false).is_err());
}

#[test]
fn clean_counts_and_partial_exit_codes() {
    let udr = "Cleaned A.esp: undeleted + disabled 12 record(s).";
    assert_eq!(count_after(udr, "undeleted + disabled "), 12);
    assert_eq!(count_after("Removed 3 identical-to-master record(s) from A.esp.", "Removed "), 3);
    assert_eq!(count_after("No identical-to-master records in A.esp.", "Removed "), 0);
    assert_eq!(partial_exit(3, 3, 0), 0);
    assert_eq!(partial_exit(1, 3, 0), 1);
    assert_eq!(partial_exit(0, 3, 0), 2);
    assert_eq!(partial_exit(3, 3, 1), 1);
    assert_eq!(partial_exit(0, 3, 1), 2);
}

#[test]
fn a_dry_run_cell_is_judged_by_its_plan_and_an_apply_by_its_result() {
    let planned = json!({"dryRun": true, "ok": false, "planOk": true});
    assert!(generate_succeeded(&planned, false));
    assert!(!generate_succeeded(&planned, true));
    let blocked = json!({"dryRun": true, "ok": false, "planOk": false});
    assert!(!generate_succeeded(&blocked, false));
    assert!(!generate_succeeded(&json!({"ok": false, "cancelled": true}), false));
    assert!(generate_succeeded(&json!({"dryRun": false, "ok": true}), true));
}

#[test]
fn compile_arguments_sit_where_the_papyrus_target_reads_them() {
    let cli = Cli::try_parse_from(["fo4ide-host", "--compile-papyrus", "a.psc", "--release"]).unwrap();
    let args = compile_args(&cli.headless, Path::new("a.psc"));
    assert_eq!(args.len(), 10);
    assert!(Path::new(args[0].as_str().unwrap()).is_absolute());
    assert_eq!(args[1], "");
    assert_eq!(args[2], "");
    assert_eq!(args[6], true);
    assert_eq!(args[9], true);
}

#[test]
fn geometry_files_resolve_under_the_root_and_refuse_parent_steps() {
    let root = tempfile::tempdir().unwrap();
    let (source, destination) = psg_paths("Patch.esp", root.path(), None).unwrap();
    assert_eq!(source, root.path().join("Patch - Geometry.psg"));
    assert_eq!(destination, root.path().join("Patch - Geometry.csg"));
    let out = root.path().join("out");
    let (source, destination) = psg_paths("x.psg", root.path(), Some(&out)).unwrap();
    assert_eq!(source, root.path().join("x.psg"));
    assert_eq!(destination, out.join("x.csg"));
    assert!(psg_paths("x.psg", root.path(), Some(Path::new("a/../b"))).is_err());
    assert_eq!(owning_master(Path::new("Fallout4 - Geometry.csg")), "Fallout4.esm");
    assert_eq!(owning_master(Path::new("DLCCoast - GEOMETRY.csg")), "DLCCoast.esm");
    assert_eq!(owning_master(Path::new("Loose.csg")), "Loose.esm");
}

#[test]
fn the_target_ends_the_load_order_and_its_unlisted_masters_load_first() {
    let dir = tempfile::tempdir().unwrap();
    for name in ["Base.esm", "Mid.esm", "Patch.esp", "After.esp"] {
        std::fs::write(dir.path().join(name), b"x").unwrap();
    }
    let at = |name: &str| dir.path().join(name);
    let mut listed = vec![at("Base.esm"), at("patch.ESP"), at("After.esp")];
    place_target(&mut listed, &at("Patch.esp"));
    assert_eq!(names(&listed), ["Base.esm", "Patch.esp"]);
    add_masters(&mut listed, &[dir.path()], &|plugin| {
        Ok(match plugin.file_name().unwrap().to_str().unwrap() {
            "Patch.esp" => vec!["Mid.esm".into(), "BASE.esm".into(), "Gone.esm".into()],
            "Mid.esm" => vec!["Base.esm".into()],
            _ => Vec::new(),
        })
    })
    .unwrap();
    assert_eq!(names(&listed), ["Base.esm", "Mid.esm", "Patch.esp"]);

    let mut deep = vec![at("Patch.esp")];
    let error = add_masters(&mut deep, &[dir.path()], &|plugin| {
        Ok(match plugin.file_name().unwrap().to_str().unwrap() {
            "Patch.esp" => vec!["Mid.esm".into()],
            "Mid.esm" => vec!["Gone.esm".into()],
            _ => Vec::new(),
        })
    })
    .unwrap_err();
    assert_eq!(error, "MasterMissing: Gone.esm, needed by Mid.esm, was not found");

    // Invariant: the target listing the same unfound master does not excuse the master that needs it.
    let mut shared = vec![at("Patch.esp")];
    let error = add_masters(&mut shared, &[dir.path()], &|plugin| {
        Ok(match plugin.file_name().unwrap().to_str().unwrap() {
            "Patch.esp" => vec!["Gone.esm".into(), "Mid.esm".into()],
            "Mid.esm" => vec!["Gone.esm".into()],
            _ => Vec::new(),
        })
    })
    .unwrap_err();
    assert_eq!(error, "MasterMissing: Gone.esm, needed by Mid.esm, was not found");

    let mut alone = Vec::new();
    place_target(&mut alone, &at("Patch.esp"));
    assert!(add_masters(&mut alone, &[dir.path()], &|_| Err("bad".to_string())).is_err());
    assert!(find_plugin("Missing.esp", Some(dir.path())).is_err());
    assert_eq!(find_plugin("Base.esm", Some(dir.path())).unwrap(), at("Base.esm"));
}

#[test]
fn previs_without_cells_is_refused_before_anything_loads() {
    let dir = tempfile::tempdir().unwrap();
    let services =
        HostServices::build(dir.path().to_path_buf(), None, PathBuf::from("fo4ide-host")).unwrap();
    let cli = Cli::try_parse_from(["fo4ide-host", "--generate-previs", "Patch.esp"]).unwrap();
    let error = dispatch(&services, &cli.headless).err().unwrap();
    assert!(error.starts_with("NoCells:"), "{error}");
}

#[test]
fn a_second_save_keeps_the_original_backup() {
    let dir = tempfile::tempdir().unwrap();
    let services = services(dir.path());
    let target = dir.path().join("Patch.esp");
    for content in ["original", "second"] {
        std::fs::write(&target, content).unwrap();
        assert!(save_with_backup(&services, &target).is_err(), "nothing is open to save");
    }
    let kept = |name: &str| std::fs::read_to_string(dir.path().join(name)).unwrap();
    assert_eq!(kept("Patch.esp.bak"), "original");
    assert_eq!(kept("Patch.esp.bak1"), "second");
}

// Constraint: the test binary stands in for the running game, so only Windows finds it as an exe.
#[cfg(windows)]
#[test]
fn a_save_while_the_game_runs_is_refused_before_any_backup() {
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir(&data).unwrap();
    let running = std::env::current_exe().unwrap();
    std::fs::write(dir.path().join(running.file_name().unwrap()), b"").unwrap();
    let target = data.join("Patch.esp");
    std::fs::write(&target, b"original").unwrap();
    let services = services(dir.path());
    services.settings.write().unwrap().data_folder = data.to_string_lossy().into_owned();

    let error = save_with_backup(&services, &target).unwrap_err();

    assert!(error.starts_with("GameOrCkRunning:"), "{error}");
    assert!(!data.join("Patch.esp.bak").exists());
}

#[test]
fn compile_papyrus_refuses_the_switches_it_would_ignore() {
    let dir = tempfile::tempdir().unwrap();
    let services = services(dir.path());
    for extra in [&["--dry-run"][..], &["--data", "Data"]] {
        let line = ["fo4ide-host", "--compile-papyrus", "a.psc"];
        let cli = Cli::try_parse_from(line.iter().chain(extra)).unwrap();
        let error = dispatch(&services, &cli.headless).err().unwrap();
        assert!(error.starts_with("UnsupportedSwitch:"), "{error}");
    }
}

#[test]
fn a_localized_plugin_is_cleaned_without_the_identical_record_pass() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let dir = tempfile::tempdir().unwrap();
    let (data, out) = (dir.path().join("Data"), dir.path().join("Out"));
    std::fs::create_dir(&data).unwrap();
    std::fs::create_dir(&out).unwrap();
    let list = dir.path().join("plugins.txt");
    std::fs::write(&list, "").unwrap();
    let dll = Some(Path::new(dll.trim()));
    let services =
        HostServices::build(dir.path().to_path_buf(), dll, PathBuf::from("fo4ide-host")).unwrap();
    services.settings.write().unwrap().output_folder = out.to_string_lossy().into_owned();
    let patch = out.join("Patch.esp");
    let lib = services.runtime.library.as_ref().unwrap();
    let mut plugin = lib.make_empty_plugin("Patch.esp").unwrap();
    plugin.set_localized_flag(true).unwrap();
    plugin.write_file(&patch).unwrap();
    let before = std::fs::read(&patch).unwrap();

    for dry_run in [true, false] {
        let args = HeadlessArgs {
            quick_auto_clean: Some(patch.to_string_lossy().into_owned()),
            data: Some(data.clone()),
            plugins: Some(list.clone()),
            dry_run,
            ..HeadlessArgs::default()
        };
        let outcome = dispatch(&services, &args).unwrap();
        assert_eq!(outcome.exit, 0);
        let skipped = "Pass 1 ITM: skipped, Patch.esp is localized";
        assert!(outcome.text.contains(skipped), "{}", outcome.text);
        assert_eq!(outcome.body["itmSkipped"], true);
    }
    assert_eq!(std::fs::read(&patch).unwrap(), before);
}

#[test]
fn build_cdx_takes_the_old_argument_set() {
    let line = "fo4ide-host --build-cdx P.esp --cell 000800:Base.esm --cell 000801:Base.esm --worldspace World --dry-run --json";
    let cli = Cli::try_parse_from(line.split(' ')).unwrap();
    assert_eq!(cli.headless.mode(), Some("build-cdx"));
    assert_eq!(cli.headless.build_cdx.as_deref(), Some("P.esp"));
    assert_eq!(cli.headless.cell.len(), 2);
    assert_eq!(cli.headless.worldspace.as_deref(), Some("World"));
    assert!(cli.headless.dry_run && cli.headless.json);
    let two = ["fo4ide-host", "--build-cdx", "P.esp", "--generate-previs", "P.esp"];
    assert!(Cli::try_parse_from(two).is_err());
}

#[test]
fn a_replaced_cdx_keeps_the_first_and_the_last_version() {
    let dir = tempfile::tempdir().unwrap();
    let cdx = dir.path().join("Patch.cdx");
    let read = |name: &str| std::fs::read(dir.path().join(name)).unwrap();
    replace_with_backup(&cdx, b"first").unwrap();
    assert!(!dir.path().join("Patch.cdx.bak").exists());
    replace_with_backup(&cdx, b"second").unwrap();
    replace_with_backup(&cdx, b"third").unwrap();
    assert_eq!(read("Patch.cdx"), b"third");
    assert_eq!(read("Patch.cdx.bak"), b"first");
    assert_eq!(read("Patch.cdx.bak1"), b"second");
}

#[test]
fn build_cdx_copies_the_index_row_and_a_dry_run_writes_nothing() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let dir = tempfile::tempdir().unwrap();
    let (data, out) = (dir.path().join("Data"), dir.path().join("Out"));
    std::fs::create_dir(&data).unwrap();
    std::fs::create_dir(&out).unwrap();
    let list = dir.path().join("plugins.txt");
    std::fs::write(&list, "").unwrap();
    std::fs::write(data.join("Base.esm"), navmesh_plugin()).unwrap();
    let row: Vec<u8> = [0x80u32, 0x800, 7, 9].iter().flat_map(|word| word.to_le_bytes()).collect();
    let index = [&b"bcdx"[..], &1u32.to_le_bytes(), &row].concat();
    std::fs::write(data.join("Base.cdx"), &index).unwrap();
    let hedr = [1.0f32.to_le_bytes(), 0u32.to_le_bytes(), 0x800u32.to_le_bytes()].concat();
    let master = [
        fixture_subrecord(b"HEDR", &hedr),
        fixture_subrecord(b"MAST", b"Base.esm\0"),
        fixture_subrecord(b"DATA", &[0; 8]),
    ];
    let patch = out.join("Patch.esp");
    std::fs::write(&patch, fixture_record(b"TES4", 0, 0, &master.concat())).unwrap();

    let dll = Some(Path::new(dll.trim()));
    let services =
        HostServices::build(dir.path().to_path_buf(), dll, PathBuf::from("fo4ide-host")).unwrap();
    services.settings.write().unwrap().output_folder = out.to_string_lossy().into_owned();
    let run = |cells: &[&str], dry_run: bool| {
        let args = HeadlessArgs {
            build_cdx: Some(patch.to_string_lossy().into_owned()),
            cell: cells.iter().map(|cell| cell.to_string()).collect(),
            data: Some(data.clone()),
            plugins: Some(list.clone()),
            dry_run,
            ..HeadlessArgs::default()
        };
        dispatch(&services, &args).unwrap()
    };

    let ledger = out.join("Patch - Generated tomes.json");
    let planned = run(&["000800:Base.esm"], true);
    assert_eq!((planned.exit, planned.body["written"].as_u64()), (0, Some(1)));
    assert_eq!(planned.body["applied"], false);
    assert!(!out.join("Patch.cdx").exists());
    assert!(!ledger.exists());

    let written = run(&["000800:Base.esm"], false);
    assert_eq!(written.body["applied"], true);
    assert_eq!(written.body["cells"][0]["source"], "Base.cdx");
    assert_eq!(std::fs::read(out.join("Patch.cdx")).unwrap(), index);
    let recorded: serde_json::Value =
        serde_json::from_slice(&std::fs::read(&ledger).unwrap()).unwrap();
    assert_eq!(recorded["plugin"], "Patch.esp");
    assert_eq!(recorded["cdx"]["masters"], json!(["Base.esm"]));

    std::fs::remove_file(data.join("Base.cdx")).unwrap();
    let unindexed = run(&["000800:Base.esm"], false);
    assert_eq!((unindexed.exit, unindexed.body["missing"].as_u64()), (1, Some(1)));
    assert_eq!(std::fs::read(out.join("Patch.cdx")).unwrap(), index);
    assert!(!out.join("Patch.cdx.bak").exists());

    std::fs::write(data.join("Base.cdx"), &index).unwrap();
    assert_eq!(run(&["000800:Base.esm"], false).body["applied"], true);
    assert_eq!(std::fs::read(out.join("Patch.cdx.bak")).unwrap(), index);
}

#[test]
fn a_cdx_publish_is_refused_by_each_guard_and_leaves_the_folder_alone() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let dir = tempfile::tempdir().unwrap();
    let (data, out) = (dir.path().join("Data"), dir.path().join("Out"));
    let outside = dir.path().join("Outside");
    for folder in [&data, &out, &outside] {
        std::fs::create_dir(folder).unwrap();
    }
    let dll = Some(Path::new(dll.trim()));
    let services =
        HostServices::build(dir.path().to_path_buf(), dll, PathBuf::from("fo4ide-host")).unwrap();
    {
        let mut cfg = services.settings.write().unwrap();
        cfg.data_folder = data.to_string_lossy().into_owned();
        cfg.output_folder = out.to_string_lossy().into_owned();
    }

    for (patch, kind) in [
        (data.join("Patch.esp"), "PluginReadOnly:"),
        (out.join("Fallout4.esm"), "PluginReadOnly:"),
        (out.join("Fallout4.esp"), "PluginReadOnly:"),
        (outside.join("Patch.esp"), "OutputDirNotAllowed:"),
    ] {
        let error = publish_cdx(&services, &patch, b"new", None, None, None).unwrap_err();
        assert!(error.starts_with(kind), "{}: {error}", patch.display());
        assert!(!patch.with_extension("cdx").exists(), "{}", patch.display());
    }

    let (patch, cdx) = (out.join("Patch.esp"), out.join("Patch.cdx"));
    std::fs::write(&cdx, b"read by the build").unwrap();
    let seen = content_hash(&cdx);
    std::fs::write(&cdx, b"written since").unwrap();
    for stale in [seen, None] {
        let error = publish_cdx(&services, &patch, b"new", None, stale, None).unwrap_err();
        assert!(error.contains("changed while it was built"), "{error}");
        assert_eq!(std::fs::read(&cdx).unwrap(), b"written since");
        assert!(!out.join("Patch.cdx.bak").exists());
    }
    // Regression: a CDX published for a patch whose masters were reordered during the build.
    std::fs::write(&patch, b"masters the build read").unwrap();
    let loaded = content_hash(&patch);
    std::fs::write(&patch, b"masters reordered since").unwrap();
    let error =
        publish_cdx(&services, &patch, b"new", loaded, content_hash(&cdx), None).unwrap_err();
    assert!(error.contains("changed while it was built"), "{error}");
    assert_eq!(std::fs::read(&cdx).unwrap(), b"written since");
    let kept = content_hash(&patch);
    publish_cdx(&services, &patch, b"new", kept, content_hash(&cdx), None).unwrap();
    assert_eq!(std::fs::read(&cdx).unwrap(), b"new");

    let blocked = out.join("Patch - Generated tomes.json");
    std::fs::create_dir(&blocked).unwrap();
    let record = Some((blocked.as_path(), "{}"));
    assert!(publish_cdx(&services, &patch, b"newer", kept, content_hash(&cdx), record).is_err());
    assert_eq!(std::fs::read(&cdx).unwrap(), b"new");

    let seen = content_hash(&cdx);
    std::fs::remove_file(&cdx).unwrap();
    let error = publish_cdx(&services, &patch, b"newer", kept, seen, None).unwrap_err();
    assert!(error.contains("changed while it was built"), "{error}");
    assert!(!cdx.exists());
}

fn quest_rows() -> Outcome {
    let body = json!({"rows": [
        {"formKey": "000800:A.esp", "start": "startGameEnabled", "issueCount": 1, "issues": ["SEQ_MISSING"]},
        {"formKey": "000801:A.esp", "start": "external", "issueCount": 0, "issues": []},
        {"formKey": "000802:A.esp", "start": "external", "issueCount": 0, "issues": []},
    ]});
    Outcome { exit: 1, text: "full report".to_string(), body }
}

fn shaped(shape: &OutputShape) -> Result<Outcome, String> {
    let mut outcome = quest_rows();
    headless_shape::apply(shape, "quest-status", &mut outcome)?;
    Ok(outcome)
}

fn filters(list: &[&str]) -> OutputShape {
    OutputShape { filters: list.iter().map(|f| f.to_string()).collect(), ..OutputShape::default() }
}

// Catches a filter that stops matching array fields, ignores negation, or passes a misspelt field.
#[test]
fn row_filters_select_fields_and_refuse_unknown_ones() {
    let mut shape = filters(&["issues=seq_missing"]);
    shape.fields = vec!["formKey".to_string()];
    let kept = shaped(&shape).unwrap();
    assert_eq!(kept.body["rows"], json!([{"formKey": "000800:A.esp"}]));
    assert_eq!(kept.text, "formKey=000800:A.esp");
    assert_eq!(kept.exit, 1);
    let clean = shaped(&filters(&["issueCount!=1", "formKey~0802"])).unwrap();
    assert_eq!(clean.body["rows"].as_array().unwrap().len(), 1);
    assert_eq!(clean.body["rows"][0]["formKey"], "000802:A.esp");
    assert!(shaped(&filters(&["strat=external"])).err().unwrap().starts_with("UnknownField:"));
    assert_eq!(shaped(&OutputShape::default()).unwrap().text, "full report");
}

// Catches grouping or counting the rows before the filters are applied.
#[test]
fn rows_group_and_count_after_filtering() {
    let grouped = OutputShape { group_by: Some("start".to_string()), ..OutputShape::default() };
    assert_eq!(
        shaped(&grouped).unwrap().body["rows"],
        json!([{"start": "external", "count": 2}, {"start": "startGameEnabled", "count": 1}])
    );
    let mut counted = filters(&["start=external"]);
    counted.count_only = true;
    let outcome = shaped(&counted).unwrap();
    assert_eq!((outcome.text.as_str(), outcome.body["count"].as_u64()), ("2", Some(2)));
    assert!(outcome.body.get("rows").is_none());
}

// Catches a bad shape reaching a switch that writes, which must be refused before it runs.
#[test]
fn a_shape_is_refused_before_the_switch_runs() {
    let count = OutputShape { count_only: true, ..OutputShape::default() };
    assert!(count.validate("quick-auto-clean", false).unwrap_err().starts_with("UnsupportedSwitch:"));
    assert!(count.validate("check", false).is_ok());
    assert!(filters(&["nofield"]).validate("check", false).unwrap_err().starts_with("InvalidFilter:"));
    let jsonl = OutputShape { format: Some(OutputFormat::Jsonl), ..OutputShape::default() };
    assert!(jsonl.validate("hazards", true).unwrap_err().starts_with("ConflictingSwitches:"));
    let line = ["fo4ide-host", "--quest-status", "A.esp", "--record", "Q", "--fields", "formKey,start", "--where", "issueCount!=0"];
    let cli = Cli::try_parse_from(line).unwrap();
    assert_eq!(cli.headless.mode(), Some("quest-status"));
    assert_eq!(cli.headless.shape.fields, ["formKey", "start"]);
    assert!(Cli::try_parse_from(["fo4ide-host", "--hazards", "A.esp", "--check", "A.esp"]).is_err());
}

// Catches a switch or inspection tool that the capabilities document leaves out.
#[test]
fn capabilities_and_help_search_list_switches_and_tools() {
    let listed = capabilities();
    let rows = listed.body["rows"].as_array().unwrap();
    let named = |name: &str| rows.iter().find(|row| row["name"] == name);
    for mode in HeadlessArgs::MODES {
        assert_eq!(named(&format!("--{mode}")).unwrap()["mode"], true, "{mode}");
    }
    for tool in ["check_runtime_hazards", "explain_record", "quest_status", "get_health"] {
        assert_eq!(named(tool).unwrap()["kind"], "tool", "{tool}");
    }
    let found = help_search("runtime HAZARD").unwrap();
    assert_eq!(found.exit, 0);
    assert!(found.text.contains("switch --hazards:"), "{}", found.text);
    assert_eq!(help_search("zzz-nothing").unwrap().exit, 1);
    assert!(help_search("  ").is_err());
}

// Catches an inspection switch exiting clean while it reports a problem.
#[test]
fn inspection_reports_fail_only_on_findings() {
    assert_eq!(hazards_outcome("A.esp", json!({"rows": []})).exit, 0);
    let hazard = json!({"rows": [{"severity": "error", "code": "LEVELED_LIST_CYCLE", "formKey": "000800:A.esp",
                                  "editorId": "L", "message": "loops", "basis": "f"}]});
    assert_eq!(hazards_outcome("A.esp", hazard).exit, 1);
    let quests = json!({"rows": [{"formKey": "000800:A.esp", "editorId": "Q", "start": "startGameEnabled",
                                  "seq": "missing", "issueCount": 1, "issues": ["SEQ_MISSING"],
                                  "details": ["not listed"]}]});
    let report = quest_outcome("A.esp", quests);
    assert_eq!(report.exit, 1);
    assert!(report.text.ends_with("  SEQ_MISSING: not listed"), "{}", report.text);
    let explained = |status: &str| {
        explain_outcome(json!({"record": {}, "rows": [{"kind": "asset", "depth": 0, "path": "a.nif", "status": status}]}))
    };
    assert_eq!(explained("archive").exit, 0);
    assert_eq!(explained("missing").exit, 1);
}
