use std::path::Path;
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};
use tempfile::{tempdir, TempDir};

use super::*;
use crate::mcp::McpServer;
use crate::rpc::{RpcDispatcher, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_session::SessionStore;
use crate::workspace_target::WorkspaceTarget;

fn refusal(method: &str, args: &[Value]) -> String {
    let target = CellTarget::new(RadicleRuntime::without_library());
    target.invoke_reads(method, args).unwrap_err().kind
}

#[test]
fn a_batch_needs_an_action_before_it_reaches_the_environment() {
    let mut request = json!({"scope": "references", "references": ["000811:A.esm"], "action": {}});
    let args = |request: &Value| [json!("Patch.esp"), request.clone()];
    assert_eq!(refusal("ApplyPlacedBatch", &args(&request)), "BatchArgumentsInvalid");
    request["action"] = json!({"persistent": true});
    assert_eq!(refusal("ApplyPlacedBatch", &args(&request)), "EnvironmentNotLoaded");
}

#[test]
fn a_cleanup_apply_checks_its_arguments_like_the_plan() {
    let args = [json!("000800:A.esm"), json!("Patch.esp"), json!("excess")];
    assert_eq!(refusal("ApplyCellCleanup", &args), "CellCleanupArgumentsInvalid");
}

#[test]
fn an_authored_reference_takes_the_patch_first_and_a_request_object() {
    let args = [json!("Patch.esp"), json!({"kind": "room"})];
    assert_eq!(refusal("CreateAuthoredReference", &args), "EnvironmentNotLoaded");
    assert_eq!(refusal("CreateAuthoredReference", &[json!("Patch.esp"), json!(1)]), "InvalidArgument");
}

#[test]
fn a_multibound_link_needs_a_references_array() {
    let args = |request: Value| [json!("Patch.esp"), request];
    assert_eq!(refusal("ApplyMultibound", &args(json!({"multibound": null}))), "AuthoringArgumentsInvalid");
    assert_eq!(refusal("ApplyMultibound", &args(json!({"references": []}))), "EnvironmentNotLoaded");
}

#[test]
fn a_collection_takes_the_patch_first_and_a_request_object() {
    let args = [json!("Patch.esp"), json!({"kind": "scol", "references": []})];
    assert_eq!(refusal("CreateCollection", &args), "EnvironmentNotLoaded");
}

#[test]
fn a_workshop_apply_takes_the_patch_first_and_a_request_object() {
    let args = [json!("Patch.esp"), json!({"workbench": "000A10:A.esm"})];
    assert_eq!(refusal("ApplyWorkshopSetup", &args), "EnvironmentNotLoaded");
}

#[test]
fn region_writes_name_the_patch_as_argument_one() {
    for method in ["SetRegion", "CreateRegion"] {
        assert_eq!(crate::events::plugin_arg_index(method), Some(1));
    }
    let args = vec![json!("000800:Base.esm"), json!("Patch.esp"), json!({ "mapColor": [1, 2, 3] })];
    assert_eq!(refusal("SetRegion", &args), "EnvironmentNotLoaded");
}

#[test]
fn a_heightmap_import_needs_a_patch_and_an_image_path() {
    let args = [json!("000800:Base.esm"), json!("Patch.esp")];
    assert_eq!(refusal("ImportWorldHeightmap", &args), "HeightmapArgumentsMissing");
    let args = [json!("000800:Base.esm"), json!("Patch.esp"), json!("world.png"), json!({ "scale": 0 })];
    assert_eq!(refusal("ImportWorldHeightmap", &args), "HeightmapOptionsInvalid");
}

fn record(kind: &str, id: u32, flags: u32, data: &[u8]) -> Vec<u8> {
    let size = (data.len() as u32).to_le_bytes();
    [kind.as_bytes(), &size, &flags.to_le_bytes(), &id.to_le_bytes(), &[0; 8], data].concat()
}

fn world_master() -> Vec<u8> {
    let sub = |kind: &str, data: &[u8]| [kind.as_bytes(), &(data.len() as u16).to_le_bytes(), data].concat();
    let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
    let world = record("WRLD", 0x800, 0, &sub("EDID", b"TestWorld\0"));
    let size = (world.len() as u32 + 24).to_le_bytes();
    let group = [&b"GRUP"[..], &size, b"WRLD", &[0; 12], &world].concat();
    [record("TES4", 0, 1, &sub("HEDR", &header)), group].concat()
}

struct Fixture {
    cells: CellTarget,
    files: WorkspaceTarget,
    session: Value,
    dir: TempDir,
}

impl Fixture {
    /// Every name but Patch.esp is a master holding world 000800; the names are the load order.
    fn open(order: &[&str]) -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        for name in order.iter().filter(|name| **name != "Patch.esp") {
            std::fs::write(data.join(name), world_master()).unwrap();
        }
        let mut cfg = Settings::default();
        cfg.data_folder = data.to_string_lossy().into_owned();
        let output = dir.path().join("Output");
        std::fs::create_dir_all(&output).unwrap();
        cfg.output_folder = output.to_string_lossy().into_owned();
        let sessions = Arc::new(SessionStore::default());
        let cells = CellTarget::with_sessions(runtime.clone(), sessions.clone());
        let files = WorkspaceTarget::with_sessions(runtime, Arc::new(RwLock::new(cfg)), sessions);
        let full = json!(output.join("Patch.esp").to_string_lossy());
        files.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
        let mut fixture = Self { cells, files, session: Value::Null, dir };
        fixture.load(order);
        fixture.session = fixture.files.invoke("OpenPlugin", &[full]).unwrap()["sessionId"].clone();
        Some(fixture)
    }

    fn load(&self, order: &[&str]) {
        let folder = |name: &str| self.dir.path().join(if name == "Patch.esp" { "Output" } else { "Data" });
        let paths: Vec<_> = order.iter().map(|name| folder(name).join(name)).collect();
        let env = self.cells.runtime.library.as_ref().unwrap().load_env(&paths).unwrap();
        self.cells.runtime.env_state.write().unwrap().env = Some(env);
    }

    fn create_region(&self, world: &str, editor_id: &str) -> Result<Value, RpcError> {
        let args = [json!(world), json!("Patch.esp"), json!(editor_id), self.session.clone()];
        self.cells.invoke("CreateRegion", &args)
    }

    fn saved(&self) -> String {
        self.files.invoke("SavePlugin", &[json!("Patch.esp")]).unwrap();
        let bytes = std::fs::read(self.dir.path().join("Output").join("Patch.esp")).unwrap();
        String::from_utf8_lossy(&bytes).into_owned()
    }
}

#[test]
fn a_master_loading_after_the_patch_is_refused_and_rolled_back() {
    let Some(fixture) = Fixture::open(&["Base.esm", "Patch.esp", "Later.esm"]) else {
        return;
    };
    assert_eq!(fixture.create_region("000800:Later.esm", "InLater").unwrap_err().kind, "MasterOrder");
    assert!(!fixture.saved().contains("Later.esm"));
    fixture.create_region("000800:Base.esm", "InBase").unwrap();
    assert!(fixture.saved().contains("Base.esm"));
}

#[test]
fn an_appended_master_is_sorted_into_load_order() {
    let Some(fixture) = Fixture::open(&["A.esm", "B.esm", "Patch.esp"]) else {
        return;
    };
    fixture.create_region("000800:B.esm", "InB").unwrap();
    fixture.create_region("000800:A.esm", "InA").unwrap();
    let saved = fixture.saved();
    assert!(saved.find("A.esm").unwrap() < saved.find("B.esm").unwrap());
}

#[test]
fn a_patch_with_an_unloaded_master_still_takes_a_new_one() {
    let Some(fixture) = Fixture::open(&["A.esm", "B.esm", "Patch.esp"]) else {
        return;
    };
    fixture.create_region("000800:B.esm", "InB").unwrap();
    fixture.load(&["A.esm"]);
    fixture.create_region("000800:A.esm", "InA").unwrap();
    let saved = fixture.saved();
    assert!(saved.find("B.esm").unwrap() < saved.find("A.esm").unwrap());
}

#[test]
fn a_saved_cell_patch_outside_the_load_order_joins_it() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    {
        let mut state = fixture.cells.runtime.env_state.write().unwrap();
        let plugins = state.env.as_ref().unwrap().all_plugins().unwrap();
        state.plugins = plugins;
    }
    let loaded = || -> Vec<String> {
        let state = fixture.cells.runtime.env_state.read().unwrap();
        state.plugins.iter().map(|p| p.filename.clone()).collect()
    };
    fixture.saved();
    assert_eq!(loaded(), ["Base.esm"]);
    fixture.create_region("000800:Base.esm", "InBase").unwrap();
    fixture.saved();
    assert_eq!(loaded(), ["Base.esm", "Patch.esp"]);
}

fn group(label: [u8; 4], kind: u32, body: Vec<u8>) -> Vec<u8> {
    let size = (body.len() as u32 + 24).to_le_bytes();
    [&b"GRUP"[..], &size, &label, &kind.to_le_bytes(), &[0; 8], &body].concat()
}

/// Interior cell 000800 holding references 000810 and 000811 at the origin.
fn cell_master() -> Vec<u8> {
    let sub = |kind: &str, data: &[u8]| [kind.as_bytes(), &(data.len() as u16).to_le_bytes(), data].concat();
    let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
    let base = record("STAT", 0x820, 0, &sub("EDID", b"Box\0"));
    let placed = [sub("NAME", &0x820u32.to_le_bytes()), sub("DATA", &[0; 24])].concat();
    let id = 0x800u32.to_le_bytes();
    let refs = [record("REFR", 0x810, 0, &placed), record("REFR", 0x811, 0, &placed)].concat();
    let children = group(id, 6, group(id, 9, refs));
    let cell = [record("CELL", 0x800, 0, &sub("DATA", &1u16.to_le_bytes())), children].concat();
    let block = group(8u32.to_le_bytes(), 2, group(4u32.to_le_bytes(), 3, cell));
    [record("TES4", 0, 1, &sub("HEDR", &header)), group(*b"STAT", 0, base), group(*b"CELL", 0, block)].concat()
}

/// World 000800: cell 000801 at grid 0,0 holding reference 000810; interior cell 000802 holding door 000811 into it.
fn door_world_master() -> Vec<u8> {
    let sub = |kind: &str, data: &[u8]| [kind.as_bytes(), &(data.len() as u16).to_le_bytes(), data].concat();
    let floats = |values: &[f32]| values.iter().flat_map(|value| value.to_le_bytes()).collect::<Vec<u8>>();
    let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
    let base = record("STAT", 0x820, 0, &sub("EDID", b"Box\0"));
    let name = sub("NAME", &0x820u32.to_le_bytes());
    let placed = [name.clone(), sub("DATA", &floats(&[10.0, 20.0, 0.0, 0.0, 0.0, 0.0]))].concat();
    let target = [&0x810u32.to_le_bytes()[..], &floats(&[10.0, 20.0, 0.0, 0.0, 0.0, 0.0]), &[0; 4]].concat();
    let door = [name, sub("XTEL", &target), sub("DATA", &[0; 24])].concat();
    let children = |cell: u32, reference: Vec<u8>| {
        let id = cell.to_le_bytes();
        group(id, 6, group(id, 9, reference))
    };
    let data = [sub("DATA", &2u16.to_le_bytes()), sub("XCLC", &[0; 12])].concat();
    let cell = [record("CELL", 0x801, 0, &data), children(0x801, record("REFR", 0x810, 0, &placed))].concat();
    let block = group(0u32.to_le_bytes(), 4, group(0u32.to_le_bytes(), 5, cell));
    let world = record("WRLD", 0x800, 0, &sub("EDID", b"TestWorld\0"));
    let worlds = [world, group(0x800u32.to_le_bytes(), 1, block)].concat();
    let room = [record("CELL", 0x802, 0, &sub("DATA", &1u16.to_le_bytes())), children(0x802, record("REFR", 0x811, 0, &door))].concat();
    let rooms = group(0u32.to_le_bytes(), 2, group(0u32.to_le_bytes(), 3, room));
    [
        record("TES4", 0, 1, &sub("HEDR", &header)),
        group(*b"STAT", 0, base),
        group(*b"CELL", 0, rooms),
        group(*b"WRLD", 0, worlds),
    ]
    .concat()
}

// Regression: move_cell_to_grid left a master's references behind and teleports pointing at the old location.
#[test]
fn moving_a_master_cell_takes_its_references_and_the_teleports_into_it() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), door_world_master()).unwrap();
    fixture.load(&["Base.esm"]);
    {
        let mut state = fixture.cells.runtime.env_state.write().unwrap();
        let plugins = state.env.as_ref().unwrap().all_plugins().unwrap();
        state.plugins = plugins;
    }
    let args = [json!("000801:Base.esm"), json!("Patch.esp"), json!(1), json!(0), fixture.session.clone()];
    let moved = fixture.cells.invoke("MoveCellToGrid", &args).unwrap();
    assert_eq!((&moved["relocated"], &moved["incomingTeleportsUpdated"]), (&json!(true), &json!(1)));
    let key = radicle_ffi::cells::FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x810 };
    let sessions = fixture.cells.sessions.lock().unwrap();
    let patch = sessions.values().next().unwrap().plugin.as_env().unwrap();
    let (position, _) = patch.placed_reference(&key).unwrap().unwrap().placement.unwrap();
    assert_eq!((position[0], position[1]), (4106.0, 20.0));
    let door_key = radicle_ffi::cells::FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x811 };
    let teleport = patch.placed_reference(&door_key).unwrap().unwrap().teleport.unwrap();
    assert_eq!(teleport.door, Some(key));
    assert_eq!((teleport.position[0], teleport.position[1], teleport.position[2]), (4106.0, 20.0, 0.0));
}

#[test]
fn a_move_from_a_view_without_the_patch_keeps_the_patch_values() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["Base.esm"]);
    let show = || fixture.cells.invoke_reads("GetPlacedReferences", &[json!("000800:Base.esm")]).unwrap();
    let pose = |x: f32, rz: f32| json!({"x": x, "y": 0, "z": 0, "rx": 0, "ry": 0, "rz": rz});
    let move_to = |to: Value, shown: Value| {
        let changes = json!({"transform": to, "shownTransform": shown});
        let args = [json!("000810:Base.esm"), json!("Patch.esp"), changes, fixture.session.clone()];
        fixture.cells.invoke("EditPlacedReference", &args).unwrap();
    };
    let held = || {
        let key = radicle_ffi::cells::FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x810 };
        let sessions = fixture.cells.sessions.lock().unwrap();
        let patch = sessions.values().next().unwrap().plugin.as_env().unwrap();
        let (position, rotation) = patch.placed_reference(&key).unwrap().unwrap().placement.unwrap();
        (position[0], rotation[2])
    };

    show();
    move_to(pose(1.0, 1.0), pose(0.0, 0.0));
    assert_eq!(held(), (1.0, 1.0));
    show();
    move_to(pose(0.0, 0.0), pose(1.0, 0.0));
    assert_eq!(held(), (0.0, 1.0));
}

#[test]
fn a_transform_without_a_shown_pose_is_written_as_given() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["Base.esm"]);
    let show = || fixture.cells.invoke_reads("GetPlacedReferences", &[json!("000800:Base.esm")]).unwrap();
    let set = |x: f32| {
        let mut args = vec![json!("000810:Base.esm"), json!("Patch.esp")];
        args.extend([x, 0.0, 0.0, 0.0, 0.0, 0.0].map(|value| json!(value)));
        args.push(fixture.session.clone());
        fixture.cells.invoke("SetPlacedReferenceTransform", &args).unwrap();
    };
    let edit = |x: f32| {
        let changes = json!({"transform": {"x": x, "y": 0, "z": 0, "rx": 0, "ry": 0, "rz": 0}});
        let args = [json!("000810:Base.esm"), json!("Patch.esp"), changes, fixture.session.clone()];
        fixture.cells.invoke("EditPlacedReference", &args).unwrap();
    };
    let held_x = || {
        let key = radicle_ffi::cells::FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x810 };
        let sessions = fixture.cells.sessions.lock().unwrap();
        let patch = sessions.values().next().unwrap().plugin.as_env().unwrap();
        let (position, _) = patch.placed_reference(&key).unwrap().unwrap().placement.unwrap();
        position[0]
    };

    set(100.0);
    show();
    set(0.0);
    assert_eq!(held_x(), 0.0);

    set(100.0);
    show();
    edit(0.0);
    assert_eq!(held_x(), 0.0);
}

#[test]
fn an_edit_built_before_the_patch_joined_is_refused_after_a_re_read() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["Base.esm"]);
    let show = || {
        let details = fixture.cells.invoke_reads("GetReferenceDetails", &[json!("000810:Base.esm")]).unwrap();
        details["detailsToken"].clone()
    };
    let link = |token: &Value| {
        let links = json!([{"keyword": null, "reference": "000811:Base.esm"}]);
        let changes = json!({"linkedReferences": links, "detailsToken": token});
        let args = [json!("000810:Base.esm"), json!("Patch.esp"), changes, fixture.session.clone()];
        fixture.cells.invoke("EditPlacedReference", &args)
    };
    let before = show();
    link(&before).unwrap();
    fixture.saved();
    fixture.load(&["Base.esm", "Patch.esp"]);
    let after = show();
    assert_eq!(link(&before).unwrap_err().kind, "PlacedDataStale");
    link(&after).unwrap();
}

#[test]
fn a_batch_edit_makes_one_history_entry_or_none() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["Base.esm"]);
    let moved = |key: &str| {
        let transform = json!({"x": 5, "y": 0, "z": 0, "rx": 0, "ry": 0, "rz": 0});
        json!({"formKey": key, "changes": {"transform": transform}})
    };
    let send = |second: &str| {
        let edits = json!([moved("000810:Base.esm"), moved(second)]);
        fixture.cells.invoke("EditPlacedReferences", &[json!("Patch.esp"), edits, fixture.session.clone()])
    };
    let history = || fixture.cells.invoke("GetCellEditHistory", &[json!("Patch.esp")]).unwrap();
    let undo = |stamp: &Value| {
        fixture.cells.invoke("UndoCellEdit", &[json!("Patch.esp"), fixture.session.clone(), stamp.clone()])
    };

    let before = history();
    send("000899:Base.esm").unwrap_err();
    assert_eq!(history()["undoCount"], 0);
    let done = send("000811:Base.esm").unwrap();
    assert_eq!(done["undoCount"], 1);
    assert_eq!(undo(&before["editStamp"]).unwrap_err().kind, "PluginChanged");
    assert_eq!(undo(&done["editStamp"]).unwrap()["undoCount"], 0);
}

#[test]
fn a_batch_delete_or_duplicate_makes_one_history_entry_or_none() {
    let Some(fixture) = Fixture::open(&["Base.esm"]) else {
        return;
    };
    std::fs::write(fixture.dir.path().join("Data").join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["Base.esm"]);
    let history = || fixture.cells.invoke("GetCellEditHistory", &[json!("Patch.esp")]).unwrap();

    for method in ["DuplicatePlacedReferences", "DeletePlacedReferences"] {
        let send = |second: &str| {
            let keys = json!(["000810:Base.esm", second]);
            fixture.cells.invoke(method, &[json!("Patch.esp"), keys, fixture.session.clone()])
        };
        send("000899:Base.esm").unwrap_err();
        assert_eq!(history()["undoCount"], 0, "{method}");
        assert_eq!(send("000811:Base.esm").unwrap()["undoCount"], 1, "{method}");
        fixture.cells.invoke("UndoCellEdit", &[json!("Patch.esp"), fixture.session.clone()]).unwrap();
    }
}

/// One `tools/call` through the MCP server: whether it failed, and its reply text.
fn tool_call(server: &McpServer, tool: &str, arguments: Value) -> (bool, String) {
    let params = json!({"name": tool, "arguments": arguments});
    let request = json!({"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": params});
    let reply: Value = serde_json::from_str(&server.handle_line(&request.to_string()).unwrap()).unwrap();
    let text = reply["result"]["content"][0]["text"].as_str().unwrap().to_string();
    (reply["result"]["isError"] == true, text)
}

#[test]
fn mcp_cell_writes_take_the_open_session_id_and_refuse_a_discarded_one() {
    let Some(fixture) = Fixture::open(&["World.esm", "Patch.esp"]) else {
        return;
    };
    let data = fixture.dir.path().join("Data");
    std::fs::write(data.join("Base.esm"), cell_master()).unwrap();
    fixture.load(&["World.esm", "Base.esm", "Patch.esp"]);
    {
        let mut state = fixture.cells.runtime.env_state.write().unwrap();
        let plugins = state.env.as_ref().unwrap().all_plugins().unwrap();
        state.plugins = plugins;
        state.data_folder = data.to_string_lossy().into_owned();
    }
    let Fixture { cells, files, dir, .. } = fixture;
    let dispatcher = RpcDispatcher::new();
    dispatcher.register_target("cell", Arc::new(cells)).unwrap();
    dispatcher.register_target("workspace", Arc::new(files)).unwrap();
    let server = McpServer::with_default_tools(dispatcher.clone());
    let path = dir.path().join("Output").join("Patch.esp").to_string_lossy().into_owned();
    let open = || {
        let (failed, text) = tool_call(&server, "open_plugin", json!({"path": path}));
        assert!(!failed, "{text}");
        serde_json::from_str::<Value>(&text).unwrap()["sessionId"].clone()
    };
    let create_room = |session: &Value| {
        let arguments = json!({"patch_plugin": "Patch.esp", "editor_id": "Room", "sessionId": session});
        tool_call(&server, "create_interior_cell", arguments)
    };

    let session = open();
    let (failed, text) = create_room(&Value::Null);
    assert!(failed && text.starts_with("InvalidArgument: cell writes need the sessionId"), "{text}");
    let (failed, text) = create_room(&session);
    assert!(!failed, "{text}");

    assert!(dispatcher.invoke("workspace", "DiscardPlugin", &[json!(path)]).is_ok());
    let reopened = open();
    assert_ne!(reopened, session);

    let cell = "000800:Base.esm";
    let pose = json!({"x": 1, "y": 1, "z": 0, "rx": 0, "ry": 0, "rz": 0});
    let mut item = pose.clone();
    item["formKey"] = json!("000810:Base.esm");
    let mut arguments = pose.clone();
    let rest = json!({
        "patch_plugin": "Patch.esp", "sessionId": session, "editor_id": "Copy", "path": "heights.png",
        "form_key": cell, "form_keys": [cell], "cell_id": cell, "base_form_key": cell,
        "worldspace": "000800:World.esm", "changes": {}, "heights": [], "persistent": true,
        "mode": "dedupe", "apply": true, "dry_run": false, "transform": pose, "items": [item],
        "placements": [{"baseFormKey": cell, "transform": pose}],
    });
    arguments.as_object_mut().unwrap().extend(rest.as_object().unwrap().clone());
    let list = server.handle_line(r#"{"jsonrpc":"2.0","id":2,"method":"tools/list"}"#).unwrap();
    let list: Value = serde_json::from_str(&list).unwrap();
    let writes: Vec<&str> = list["result"]["tools"]
        .as_array()
        .unwrap()
        .iter()
        .filter(|tool| !tool["inputSchema"]["properties"]["sessionId"].is_null())
        .filter_map(|tool| tool["name"].as_str())
        .collect();
    assert_eq!(writes.len(), 31);
    for tool in writes {
        let (failed, text) = tool_call(&server, tool, arguments.clone());
        assert!(failed && text.starts_with("SessionChanged: "), "{tool}: {text}");
    }

    let (failed, text) = tool_call(&server, "get_cell_edit_history", json!({"patch_plugin": "Patch.esp"}));
    assert!(!failed, "{text}");
    let history: Value = serde_json::from_str(&text).unwrap();
    assert_eq!((&history["sessionId"], &history["undoCount"]), (&reopened, &json!(0)));
    let (failed, text) = create_room(&reopened);
    assert!(!failed, "{text}");
}
