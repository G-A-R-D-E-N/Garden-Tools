use std::path::Path;

use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Value};

use crate::cell_edit_args::object_arg;
use crate::cell_edit_target::{merge, place_with_owner_masters};
use crate::cell_session::{expected_instance, form_key_arg, form_key_text, rpc_error};
use crate::cell_target::CellTarget;
use crate::rpc::{string_arg, RpcError};

fn parse_report(report: &str) -> Result<Value, RadicleError> {
    serde_json::from_str(report).map_err(|err| RadicleError::Refused {
        code: "BlueprintPlanFailed",
        detail: err.to_string(),
    })
}

fn blueprint_cell(env: &EnvHandle, id: &str) -> Result<Option<FormKeyData>, RadicleError> {
    if id.is_empty() {
        return Ok(None);
    }
    env.resolve_cell_id(id)?.map(Some).ok_or_else(|| RadicleError::Refused {
        code: "BlueprintCellNotFound",
        detail: format!("Cell not found: {id}"),
    })
}

/// Places every planned item, declaring the owners of the placed bases as masters.
fn place_blueprint(
    plugin: &mut PluginHandle,
    env: &EnvHandle,
    patch_name: &str,
    path: &str,
    cell_id: &str,
) -> Result<Value, RadicleError> {
    let cell = blueprint_cell(env, cell_id)?;
    let plan = parse_report(&env.plan_settlement_blueprint(path, cell.as_ref())?)?;
    let owners = plan["baseOwners"].as_array().into_iter().flatten().filter_map(Value::as_str);
    place_with_owner_masters(plugin, env, patch_name, owners, |plugin| {
        parse_report(&plugin.apply_settlement_blueprint(env, path, cell.as_ref())?)
    })
}

impl CellTarget {
    pub(crate) fn edit_world_or_navmesh(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SetWorldProperties" => self.set_world_properties(args),
            "ImportSettlementBlueprint" => self.import_settlement_blueprint(args),
            _ => self.edit_navmesh(method, args),
        }
    }

    fn import_settlement_blueprint(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = string_arg(args, 0).trim();
        let patch = string_arg(args, 1).trim();
        let cell_id = string_arg(args, 2).trim();
        let dry_run = args.get(3).and_then(Value::as_bool).unwrap_or(true);
        if path.is_empty() || (patch.is_empty() && !dry_run) {
            return Err(RpcError::new(
                "BlueprintArgumentsMissing",
                "ImportSettlementBlueprint requires a blueprint path and, to place, a patch plugin",
            ));
        }
        let mut reply = if dry_run {
            self.plan_blueprint(path, cell_id)?
        } else {
            let patch_name = Path::new(patch).file_name().and_then(|n| n.to_str()).unwrap_or(patch);
            let expected = expected_instance(args, 4);
            let (report, history) = self.mutate(patch, expected, "BlueprintPlaceFailed", |plugin, env| {
                Ok((place_blueprint(plugin, env, patch_name, path, cell_id)?, true))
            })?;
            merge(history, report)
        };
        reply["dryRun"] = json!(dry_run);
        reply["plugin"] = json!(patch);
        Ok(reply)
    }

    fn plan_blueprint(&self, path: &str, cell_id: &str) -> Result<Value, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard
            .env
            .as_ref()
            .ok_or_else(|| RpcError::new("BlueprintPlanFailed", "Load a load order first"))?;
        blueprint_cell(env, cell_id)
            .and_then(|cell| parse_report(&env.plan_settlement_blueprint(path, cell.as_ref())?))
            .map_err(|err| rpc_error("BlueprintPlanFailed", &err))
    }

    fn set_world_properties(&self, args: &[Value]) -> Result<Value, RpcError> {
        let world = form_key_arg(args, 0, "worldspaceFormKey")?;
        let patch = string_arg(args, 1);
        let changes = Value::Object(object_arg(args, 2, "changes")?).to_string();
        let expected = expected_instance(args, 3);
        let (copied_from, history) = self.mutate(patch, expected, "WorldPropertyWriteFailed", |plugin, env| {
            Ok((plugin.set_world_properties(env, &world, &changes)?, true))
        })?;
        let reply = json!({"formKey": form_key_text(&world), "copiedFrom": copied_from.unwrap_or_default()});
        Ok(merge(history, reply))
    }
}

#[cfg(test)]
mod tests {
    use std::path::{Path, PathBuf};
    use std::sync::{Arc, RwLock};

    use tempfile::{tempdir, TempDir};

    use super::*;
    use crate::cell_land_target::tests::{group, record, sub};
    use crate::events::EventBus;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_session::SessionStore;
    use crate::workspace_target::WorkspaceTarget;

    fn master(groups: &[u8]) -> Vec<u8> {
        let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
        [&record("TES4", 0, 1, &sub("HEDR", &header))[..], groups].concat()
    }

    /// Base.esm holds worldspace 000800 with exterior cell 000802; Props.esm holds STAT 000801.
    fn masters() -> [(&'static str, Vec<u8>); 2] {
        let cell = record("CELL", 0x802, 0, &[sub("DATA", &[2, 0]), sub("XCLC", &[0; 12])].concat());
        let world = record("WRLD", 0x800, 0, &sub("EDID", b"TestWorld\0"));
        let world = [world, group(0x800, 1, &group(0, 4, &group(0, 5, &cell)))].concat();
        let crate_base = record("STAT", 0x801, 0, &sub("EDID", b"TestCrate\0"));
        let stat_group = group(u32::from_le_bytes(*b"STAT"), 0, &crate_base);
        [("Base.esm", master(&group(0, 0, &world))), ("Props.esm", master(&stat_group))]
    }

    /// Overrides Base.esm's cell 000802 and gives it its own music type 000900.
    fn later() -> Vec<u8> {
        let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x901u32.to_le_bytes()].concat();
        let header = [sub("HEDR", &header), sub("MAST", b"Base.esm\0"), sub("DATA", &[0; 8])].concat();
        let music = record("MUSC", 0x0100_0900, 0, &sub("EDID", b"TestMusic\0"));
        let music = group(u32::from_le_bytes(*b"MUSC"), 0, &music);
        let music_link = sub("XCMO", &0x0100_0900u32.to_le_bytes());
        let data = [sub("DATA", &[2, 0]), sub("XCLC", &[0; 12]), music_link].concat();
        let cell = record("CELL", 0x802, 0, &data);
        let world = record("WRLD", 0x800, 0, &sub("EDID", b"TestWorld\0"));
        let world = [world, group(0x800, 1, &group(0, 4, &group(0, 5, &cell)))].concat();
        [record("TES4", 0, 0, &header), music, group(0, 0, &world)].concat()
    }

    fn load_order(fixture: &Fixture, names: &[&str]) {
        let path = |name: &&str| if *name == "Patch.esp" { fixture.patch.clone() } else { fixture.data.join(name) };
        let paths: Vec<_> = names.iter().map(path).collect();
        let runtime = &fixture.cells.runtime;
        let env = runtime.library.as_ref().unwrap().load_env(&paths).unwrap();
        runtime.env_state.write().unwrap().env = Some(env);
    }

    fn place(fixture: &Fixture, bases: &[&str]) -> Result<Value, RpcError> {
        let at = json!({"x": 0, "y": 0, "z": 0, "rx": 0, "ry": 0, "rz": 0});
        let items: Vec<Value> = bases.iter().map(|base| json!({"baseFormKey": base, "transform": at})).collect();
        let args = [json!("Patch.esp"), json!("000802:Base.esm"), json!(items), Value::Null, fixture.session.clone()];
        fixture.cells.invoke("PlaceReferences", &args)
    }

    struct Fixture {
        _dir: TempDir,
        cells: CellTarget,
        files: WorkspaceTarget,
        data: PathBuf,
        patch: PathBuf,
        session: Value,
    }

    fn fixture() -> Option<Fixture> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let lib = runtime.library.as_ref()?;
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        let paths = masters().map(|(name, bytes)| {
            std::fs::write(data.join(name), bytes).unwrap();
            data.join(name)
        });
        runtime.env_state.write().unwrap().env = Some(lib.load_env(&[&paths[0], &paths[1]]).unwrap());
        let mut cfg = Settings::default();
        cfg.data_folder = data.to_string_lossy().into_owned();
        let output = dir.path().join("Output");
        std::fs::create_dir_all(&output).unwrap();
        cfg.output_folder = output.to_string_lossy().into_owned();
        let sessions = Arc::new(SessionStore::default());
        let cells = CellTarget::with_sessions(runtime.clone(), sessions.clone());
        let files = WorkspaceTarget::with_sessions(runtime, Arc::new(RwLock::new(cfg)), sessions);
        let patch = output.join("Patch.esp");
        let full = json!(patch.to_string_lossy());
        files.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
        let session = files.invoke("OpenPlugin", &[full]).unwrap()["sessionId"].clone();
        Some(Fixture { _dir: dir, cells, files, data, patch, session })
    }

    fn saved(fixture: &Fixture) -> Vec<u8> {
        fixture.files.invoke("SavePlugin", &[json!("Patch.esp")]).unwrap();
        std::fs::read(&fixture.patch).unwrap()
    }

    fn contains(bytes: &[u8], needle: &[u8]) -> bool {
        bytes.windows(needle.len()).any(|window| window == needle)
    }

    #[test]
    fn only_a_placing_blueprint_import_publishes_a_plugin_change() {
        let bus = EventBus::new(4);
        let mut events = bus.subscribe();
        let publish = |dry_run: bool| {
            let args = [json!("camp.json"), json!("Patch.esp"), json!(""), json!(dry_run)];
            bus.publish_mcp_mutation("cell", "ImportSettlementBlueprint", &args);
        };
        publish(true);
        assert!(events.try_recv().is_err());
        publish(false);
        assert_eq!(events.try_recv().unwrap().payload["Plugin"], "Patch.esp");
    }

    #[test]
    fn world_properties_are_written_to_an_override_that_keeps_the_record() {
        let Some(fixture) = fixture() else {
            return;
        };
        let set = |world: &str, changes: Value, session: &Value| {
            let args = [json!(world), json!("Patch.esp"), changes, session.clone()];
            fixture.cells.invoke("SetWorldProperties", &args)
        };
        let heights = json!({"DefaultLandHeight": -100.0, "DefaultWaterHeight": 12.5});
        let missing = set("000999:Base.esm", heights.clone(), &fixture.session).unwrap_err();
        assert_eq!(missing.kind, "WorldNotFound");
        assert!(set("000800:Base.esm", json!({"NotAProperty": 1}), &fixture.session).is_err());
        assert_eq!(set("000800:Base.esm", heights.clone(), &Value::Null).unwrap_err().kind, "InvalidArgument");
        let reply = set("000800:Base.esm", heights, &fixture.session).unwrap();
        assert_eq!(reply["copiedFrom"], "Base.esm");
        let bytes = saved(&fixture);
        assert!(contains(&bytes, b"TestWorld\0") && contains(&bytes, b"Base.esm\0"));
        let dnam = [(-100.0f32).to_le_bytes(), 12.5f32.to_le_bytes()].concat();
        assert!(contains(&bytes, &sub("DNAM", &dnam)));
    }

    #[test]
    fn a_world_override_copied_from_a_later_plugin_declares_the_world_owner() {
        let Some(fixture) = fixture() else {
            return;
        };
        std::fs::write(fixture.data.join("Later.esp"), later()).unwrap();
        load_order(&fixture, &["Base.esm", "Props.esm", "Later.esp"]);
        let heights = json!({"DefaultLandHeight": -100.0, "DefaultWaterHeight": 12.5});
        let args = [json!("000800:Base.esm"), json!("Patch.esp"), heights, fixture.session.clone()];
        let reply = fixture.cells.invoke("SetWorldProperties", &args).unwrap();
        assert_eq!(reply["copiedFrom"], "Later.esp");
        let bytes = saved(&fixture);
        assert!(contains(&bytes, b"Base.esm\0") && contains(&bytes, b"Later.esp\0"));
    }

    #[test]
    fn a_blueprint_dry_run_writes_nothing_and_placing_adds_the_base_master() {
        let Some(fixture) = fixture() else {
            return;
        };
        let blueprint = fixture._dir.path().join("camp.json");
        let text = json!({
            "header": {"cell_plugin": "Base.esm", "cell_id": "000802", "settlement_name": "Camp", "isInterior": 0},
            "items": [{"name": "Crate", "plugin_name": "Props.esm", "FormID": "000801",
                       "posX": 10, "posY": 20, "posZ": 30, "rotX": 0, "rotY": 0, "rotZ": 90}],
        });
        std::fs::write(&blueprint, text.to_string()).unwrap();
        let import = |dry_run: bool| {
            let path = json!(blueprint.to_string_lossy());
            let args = [path, json!("Patch.esp"), json!(""), json!(dry_run), fixture.session.clone()];
            fixture.cells.invoke("ImportSettlementBlueprint", &args)
        };
        let dry = import(true).unwrap();
        assert_eq!((dry["placeCount"].as_u64(), dry["dryRun"].as_bool()), (Some(1), Some(true)));
        assert!(!contains(&saved(&fixture), b"Props.esm\0"));
        assert_eq!(import(false).unwrap()["created"], 1);
        let bytes = saved(&fixture);
        assert!(contains(&bytes, b"Props.esm\0") && contains(&bytes, b"Base.esm\0") && contains(&bytes, b"REFR"));
        let offset = |name: &[u8]| bytes.windows(name.len()).position(|window| window == name);
        assert!(offset(b"Base.esm\0") < offset(b"Props.esm\0"));
    }

    #[test]
    fn a_base_owner_that_loads_after_the_patch_is_refused() {
        let Some(fixture) = fixture() else {
            return;
        };
        load_order(&fixture, &["Base.esm", "Patch.esp", "Props.esm"]);
        let before = saved(&fixture);
        assert_eq!(place(&fixture, &["000801:Props.esm"]).unwrap_err().kind, "MasterOrder");
        assert_eq!(saved(&fixture), before);
    }

    #[test]
    fn a_master_appended_by_placing_that_loads_after_the_patch_is_refused() {
        let Some(fixture) = fixture() else {
            return;
        };
        std::fs::write(fixture.data.join("Later.esp"), later()).unwrap();
        load_order(&fixture, &["Base.esm", "Props.esm", "Patch.esp", "Later.esp"]);
        let before = saved(&fixture);
        let err = place(&fixture, &["000801:Props.esm"]).unwrap_err();
        assert_eq!(err.kind, "MasterOrder");
        assert!(err.message.contains("Later.esp"), "{}", err.message);
        assert_eq!(saved(&fixture), before);
    }

    #[test]
    fn a_placement_failing_after_its_master_was_added_leaves_the_patch_unchanged() {
        let Some(fixture) = fixture() else {
            return;
        };
        let before = saved(&fixture);
        let err = place(&fixture, &["000801:Props.esm", "000999:Props.esm"]).unwrap_err();
        assert_eq!(err.kind, "PlaceReferenceFailed");
        assert_eq!(saved(&fixture), before);
    }
}
