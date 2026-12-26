use std::sync::{Arc, RwLock};

use tempfile::{tempdir, TempDir};

use super::*;
use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord};
use crate::previs_target::dirty_sessions;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

const CELL: &str = "000800:Base.esm";

fn workspace(runtime: RadicleRuntime, root: &Path) -> Arc<WorkspaceTarget> {
    let cfg = Settings {
        data_folder: text(&root.join("Data")),
        output_folder: text(&root.join("Mods")),
        ..Settings::default()
    };
    std::fs::create_dir_all(root.join("Data")).unwrap();
    std::fs::create_dir_all(root.join("Mods")).unwrap();
    Arc::new(WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg))))
}

fn offline(root: &Path) -> PrevisTarget {
    PrevisTarget::new(workspace(RadicleRuntime::without_library(), root))
}

#[test]
fn each_patch_method_names_its_missing_arguments() {
    let dir = tempdir().unwrap();
    let target = offline(dir.path());
    for (method, kind) in [
        ("Generate", "PrevisGenerateArgs"),
        ("PatchStamp", "PrevisStampArgs"),
        ("PatchDisable", "PrevisDisableArgs"),
        ("PatchPlan", "PrecombinePlanArgs"),
        ("Impact", "PrevisImpactArgs"),
        ("CellCleanup", "CellCleanupArgumentsMissing"),
        ("ResolveOcTemplate", "ResolveOcTemplateArgs"),
        ("PatchBake", "BakeOcArgs"),
        ("PatchWriteContainer", "PrevisContainerArgs"),
        ("PatchSave", "PluginMissing"),
    ] {
        assert_eq!(target.invoke(method, &[]).unwrap_err().kind, kind, "{method}");
    }
    let bad_cell = target.invoke("ResolveOcTemplate", &[json!("not a form key")]);
    assert_eq!(bad_cell.unwrap_err().kind, "ResolveOcTemplateArgs");
}

#[test]
fn the_workflow_lists_every_step_without_the_library() {
    let dir = tempdir().unwrap();
    let steps = offline(dir.path()).invoke("PatchWorkflow", &[]).unwrap();
    assert_eq!(steps.as_array().unwrap().len(), 11);
    assert_eq!(steps[0]["id"], "scan");
    assert_eq!(steps[10]["status"], "done");
}

#[test]
fn outputs_are_guarded_before_radicle_is_asked() {
    let (dir, elsewhere) = (tempdir().unwrap(), tempdir().unwrap());
    let target = offline(dir.path());
    let outside = json!(text(&elsewhere.path().join("out.nif")));
    let plugin = json!(text(&dir.path().join("Mods").join("out.esp")));
    let inside = json!(text(&dir.path().join("Mods").join("out.nif")));
    let bake = |output: &Value| target.invoke("PatchBake", &[json!("in.nif"), output.clone()]).unwrap_err().kind;
    assert_eq!(bake(&outside), "OutputDirNotAllowed");
    assert_eq!(bake(&plugin), "InvalidArguments");
    assert_eq!(bake(&inside), "RadicleUnavailable");
    let container = target.invoke("PatchWriteContainer", &[json!("cdx"), json!("in.cdx"), outside]);
    assert_eq!(container.unwrap_err().kind, "OutputDirNotAllowed");
}

#[test]
fn generate_checks_its_destinations() {
    let (dir, elsewhere) = (tempdir().unwrap(), tempdir().unwrap());
    let target = offline(dir.path());
    let data = dir.path().join("Data");
    let inside = dir.path().join("Mods").join("Patch.esp");
    target.guard_generate(&inside, &data, Some(&data)).unwrap();
    let refused = |patch: &Path, root: &Path| target.guard_generate(patch, root, None).unwrap_err().kind;
    assert_eq!(refused(&elsewhere.path().join("Patch.esp"), &data), "OutputDirNotAllowed");
    assert_eq!(refused(&inside, elsewhere.path()), "OutputDirNotAllowed");
}

#[test]
fn stamps_read_hex_or_decimal_and_stay_in_range() {
    assert_eq!(stamp_value(Some(&json!("0x1F"))), Some(31));
    assert_eq!(stamp_value(Some(&json!(" 65535 "))), Some(65535));
    assert_eq!(stamp_value(Some(&json!(7))), Some(7));
    for bad in [json!("65536"), json!("0x10000"), json!(-1), json!(""), Value::Null] {
        assert_eq!(stamp_value(Some(&bad)), None, "{bad}");
    }
    assert_eq!(stamp_value(None), None);
}

#[test]
fn radicle_error_codes_become_rpc_kinds() {
    let api = |detail: &str| RadicleError::Api {
        status: radicle_ffi::RadicleStatus::NotFound,
        detail: detail.to_owned(),
    };
    let coded = previs_error("Fallback", &api("CellNotFound: Cell not found: 000800:A.esm"));
    assert_eq!(coded.kind, "CellNotFound");
    assert_eq!(coded.message, "Cell not found: 000800:A.esm");
    assert_eq!(previs_error("Fallback", &api("could not read: x")).kind, "Fallback");
}

/// Worldspace 000900 holding exterior cell 000901, already flagged NoPreVis with no previs data.
fn disabled_exterior() -> Vec<u8> {
    let world = fixture_record(b"WRLD", 0, 0x900, &fixture_subrecord(b"EDID", b"World\0"));
    let data = fixture_subrecord(b"DATA", &0u16.to_le_bytes());
    let grid = fixture_subrecord(b"XCLC", &[0u8; 12]);
    let cell = fixture_record(b"CELL", 0x80, 0x901, &[data, grid].concat());
    let sub_block = fixture_group([0; 4], 5, cell);
    let block = fixture_group([0; 4], 4, sub_block);
    let children = fixture_group(0x900u32.to_le_bytes(), 1, block);
    fixture_group(*b"WRLD", 0, [world, children].concat())
}

fn interior_master() -> Vec<u8> {
    let hedr = [1.0f32.to_le_bytes(), 1u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
    let header = fixture_record(b"TES4", 1, 0, &fixture_subrecord(b"HEDR", &hedr));
    let cell = fixture_record(b"CELL", 0, 0x800, &fixture_subrecord(b"DATA", &1u16.to_le_bytes()));
    let sub_block = fixture_group(4u32.to_le_bytes(), 3, cell);
    let block = fixture_group(8u32.to_le_bytes(), 2, sub_block);
    [header, fixture_group(*b"CELL", 0, block), disabled_exterior()].concat()
}

fn files_under(dir: &Path) -> Vec<PathBuf> {
    let mut found = Vec::new();
    for entry in std::fs::read_dir(dir).unwrap() {
        let path = entry.unwrap().path();
        if path.is_dir() {
            found.extend(files_under(&path));
        } else {
            found.push(path);
        }
    }
    found.sort();
    found
}

struct Fixture {
    target: PrevisTarget,
    patch: String,
    dir: TempDir,
}

impl Fixture {
    /// A master with interior cell 000800 and an empty patch outside game Data.
    fn open() -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempdir().unwrap();
        let files = workspace(runtime.clone(), dir.path());
        let master = dir.path().join("Data").join("Base.esm");
        std::fs::write(&master, interior_master()).unwrap();
        let patch = dir.path().join("Mods").join("Patch.esp");
        files.invoke("CreateEmptyPlugin", &[json!(text(&patch))]).unwrap();
        let env = runtime.library.as_ref().unwrap().load_env(&[master, patch.clone()]).unwrap();
        let mut state = runtime.env_state.write().unwrap();
        state.plugins = env.all_plugins().unwrap();
        state.env = Some(env);
        drop(state);
        Some(Self { target: PrevisTarget::new(files), patch: text(&patch), dir })
    }

    fn patch_bytes(&self) -> Vec<u8> {
        std::fs::read(&self.patch).unwrap()
    }
}

#[test]
fn a_partial_generate_still_counts_as_written() {
    let partial = json!({ "ok": true, "complete": false, "limitations": ["rotated_node_refs:1"] });
    assert!(generate_wrote(&partial));
    assert!(!generate_wrote(&json!({ "ok": false, "complete": false, "limitations": ["cdx_row_missing"] })));
}

#[test]
fn a_dry_run_writes_nothing_and_an_apply_stages_until_save() {
    let Some(f) = Fixture::open() else {
        return;
    };
    let patch = json!(f.patch);
    let stamp = |apply: bool| {
        let args = [patch.clone(), json!(CELL), Value::Null, json!("0x10"), json!(32), json!(""), json!(apply)];
        f.target.invoke("PatchStamp", &args).unwrap()
    };
    let (original, before) = (f.patch_bytes(), files_under(f.dir.path()));
    assert!(stamp(false).as_str().unwrap().starts_with("DRY RUN"));
    let generate = [patch.clone(), json!(CELL), Value::Null, json!(""), json!(2), json!(false)];
    let refused = f.target.invoke("Generate", &generate).unwrap_err();
    assert_eq!(refused.kind, "PrevisGeneratePlan");
    assert!(refused.message.contains("min_instances"), "{}", refused.message);
    assert!(dirty_sessions(&f.target.sessions).is_empty());
    assert_eq!(files_under(f.dir.path()), before);
    assert_eq!(f.patch_bytes(), original);

    assert!(stamp(true).as_str().unwrap().starts_with("Stamped previs"));
    assert_eq!(dirty_sessions(&f.target.sessions).len(), 1);
    assert_eq!(f.patch_bytes(), original);
    f.target.invoke("PatchSave", std::slice::from_ref(&patch)).unwrap();
    assert!(f.patch_bytes().windows(4).any(|w| w == b"PCMB"));
}

#[test]
fn impact_cleanup_templates_and_refusals_answer_in_the_ui_shapes() {
    let Some(f) = Fixture::open() else {
        return;
    };
    let impact = f.target.invoke("Impact", &[json!("Patch.esp")]).unwrap();
    assert_eq!(impact["summary"]["cells"], 0);
    assert_eq!(impact["plugin"], "Patch.esp");
    assert!(impact["notes"].is_array());
    let unknown = f.target.invoke("Impact", &[json!("Nope.esp")]);
    assert_eq!(unknown.unwrap_err().kind, "PluginNotLoaded");

    let cleanup = |apply: bool| {
        f.target.invoke("CellCleanup", &[json!(f.patch), json!(""), json!(apply)]).unwrap()
    };
    let plan = cleanup(false);
    assert_eq!(plan["apply"], false);
    assert!(plan.get("removed").is_none());
    assert_eq!(cleanup(true)["removed"], json!({ "duplicates": 0, "identicalOverrides": 0 }));
    assert!(dirty_sessions(&f.target.sessions).is_empty());

    let disable = f.target.invoke("PatchDisable", &[json!(CELL), json!(f.patch)]);
    assert_eq!(disable.unwrap_err().kind, "PrevisDisableInterior");
    let noop = f.target.invoke("PatchDisable", &[json!("000901:Base.esm"), json!(f.patch)]).unwrap();
    assert!(noop.as_str().unwrap().starts_with("Nothing to disable"), "{noop}");
    assert!(dirty_sessions(&f.target.sessions).is_empty());

    let precombined = f.dir.path().join("Data").join("Meshes").join("PreCombined").join("Base.esm");
    std::fs::create_dir_all(&precombined).unwrap();
    std::fs::write(precombined.join("00000800_12345678_OC.NIF"), b"nif").unwrap();
    let args = [json!(CELL), Value::Null, json!("Patch.esp")];
    let found = f.target.invoke("ResolveOcTemplate", &args).unwrap();
    assert_eq!(found["cellPrefix"], "00000800");
    assert_eq!(found["templates"][0]["ocId"], "12345678");
}
