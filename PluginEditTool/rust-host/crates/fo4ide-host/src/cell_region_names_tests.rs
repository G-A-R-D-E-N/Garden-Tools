use std::path::Path;
use std::sync::{Arc, RwLock};

use super::*;
use crate::rpc::RpcTarget;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_session::SessionStore;

fn run(mut changes: Value, bytes: Option<&[u8]>) -> Result<Value, String> {
    let map = changes.as_object_mut().expect("changes object");
    inline_names(map, "Base.esm", |_| Ok(bytes.map(<[u8]>::to_vec))).map_err(|e| e.kind)?;
    Ok(changes)
}

#[test]
fn a_map_name_id_is_written_as_the_bytes_of_its_string_or_not_at_all() {
    let changes = json!({"entries": [
        {"mapName": {"stringId": 7}}, {"mapName": {"text": "Kept"}}, {"mapName": {"stringId": 0}}, {}
    ]});
    let inlined = run(changes.clone(), Some(b"Caf\xE9\0")).expect("resolved");
    assert_eq!(
        inlined,
        json!({"entries": [
            {"mapName": {"bytes": [67, 97, 102, 233]}}, {"mapName": {"text": "Kept"}}, {"mapName": {"bytes": []}}, {}
        ]})
    );
    for unusable in [None, Some(&b""[..]), Some(&b"\0"[..])] {
        assert_eq!(run(changes.clone(), unusable).unwrap_err(), "RegionMapNameUnresolved");
    }
}

#[test]
fn changes_without_string_ids_need_no_lookup() {
    let changes = json!({"mapColor": [1, 2, 3], "entries": [{"mapName": null}]});
    let mut same = changes.clone();
    let map = same.as_object_mut().expect("changes object");
    inline_names(map, "Base.esm", |_| panic!("nothing to look up")).expect("unchanged");
    assert_eq!(same, changes);
}

fn sub(kind: &str, data: &[u8]) -> Vec<u8> {
    [kind.as_bytes(), &(data.len() as u16).to_le_bytes(), data].concat()
}

fn record(kind: &str, id: u32, flags: u32, data: &[u8]) -> Vec<u8> {
    let size = (data.len() as u32).to_le_bytes();
    [kind.as_bytes(), &size, &flags.to_le_bytes(), &id.to_le_bytes(), &[0; 8], data].concat()
}

/// A localized ESM with one map REGN per (form ID, map name string ID).
fn localized_master(masters: &[&str], regions: &[(u32, u32)]) -> Vec<u8> {
    let hedr = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
    let mut header = sub("HEDR", &hedr);
    for name in masters {
        header.extend(sub("MAST", &[name.as_bytes(), &[0]].concat()));
        header.extend(sub("DATA", &[0; 8]));
    }
    let map_entry = sub("RDAT", &[4, 0, 0, 0, 0, 0, 0, 0]);
    let records: Vec<u8> = regions
        .iter()
        .flat_map(|&(id, name)| {
            let data = [&map_entry[..], &sub("RDMP", &name.to_le_bytes())].concat();
            record("REGN", id, 0, &data)
        })
        .collect();
    let size = (records.len() as u32 + 24).to_le_bytes();
    let group = [&b"GRUP"[..], &size, b"REGN", &[0; 12], &records].concat();
    [record("TES4", 0, 0x81, &header), group].concat()
}

fn strings(rows: &[(u32, &[u8])]) -> Vec<u8> {
    let (mut index, mut data) = (Vec::new(), Vec::new());
    for (id, text) in rows {
        index.extend([id.to_le_bytes(), (data.len() as u32).to_le_bytes()].concat());
        data.extend_from_slice(text);
        data.push(0);
    }
    let count = (rows.len() as u32).to_le_bytes();
    [&count[..], &(data.len() as u32).to_le_bytes(), &index, &data].concat()
}

fn holds(bytes: &[u8], needle: &[u8]) -> bool {
    bytes.windows(needle.len()).any(|window| window == needle)
}

#[test]
fn set_region_writes_a_localized_map_name_as_the_patch_can_hold_it() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let dir = tempfile::tempdir().unwrap();
    let data = dir.path().join("Data");
    std::fs::create_dir_all(data.join("Strings")).unwrap();
    let (base, over) = (data.join("Base.esm"), data.join("Loc.esm"));
    std::fs::write(&base, localized_master(&[], &[(0x800, 1), (0x801, 99), (0x802, 0)])).unwrap();
    std::fs::write(&over, localized_master(&["Base.esm"], &[(0x800, 2)])).unwrap();
    std::fs::write(data.join("Strings/Base_en.STRINGS"), strings(&[(1, b"Base name")])).unwrap();
    std::fs::write(data.join("Strings/Loc_en.STRINGS"), strings(&[(2, b"Caf\xE9")])).unwrap();
    let env = lib.load_env(&[&base, &over]).unwrap();
    runtime.env_state.write().unwrap().plugins = env.all_plugins().unwrap();
    runtime.env_state.write().unwrap().env = Some(env);
    let mut cfg = Settings::default();
    cfg.data_folder = data.to_string_lossy().into_owned();
    let output = dir.path().join("Output");
    std::fs::create_dir_all(&output).unwrap();
    cfg.output_folder = output.to_string_lossy().into_owned();
    let cfg = Arc::new(RwLock::new(cfg));
    let sessions = Arc::new(SessionStore::default());
    let cells = CellTarget::with_sessions(runtime.clone(), sessions.clone()).with_settings(cfg.clone());
    let files = WorkspaceTarget::with_sessions(runtime.clone(), cfg, sessions.clone());

    let open = |name: &str, localized: bool| {
        let path = [json!(output.join(name).to_string_lossy())];
        files.invoke("CreateEmptyPlugin", &path).unwrap();
        if localized {
            files.invoke("SetLocalizedFlag", &[path[0].clone(), json!(true)]).unwrap();
        }
        files.invoke("OpenPlugin", &path).unwrap()["sessionId"].clone()
    };
    let set = |patch: &str, session: &Value, region: &str, changes: &Value| {
        cells.invoke("SetRegion", &[json!(region), json!(patch), changes.clone(), session.clone()])
    };
    let read = |patch: &str| {
        let sessions = sessions.lock().unwrap();
        let plugin = &sessions[&session_key(&sessions, patch).unwrap()].plugin;
        (plugin.masters().unwrap(), plugin.write_bytes().unwrap())
    };
    let color = json!({"mapColor": [1, 2, 3]});
    let entries = |id: u32| {
        json!({"entries": [{"type": 4, "override": 0, "priority": 0, "mapName": {"stringId": id},
                            "objects": [], "grasses": [], "weathers": [], "sounds": []}]})
    };
    let inline_cafe = b"RDMP\x05\x00Caf\xE9\x00";
    let inline_empty = b"RDMP\x01\x00\x00";

    let session = open("Patch.esp", false);
    set("Patch.esp", &session, "000801:Base.esm", &color).unwrap_err();
    let (masters, bytes) = read("Patch.esp");
    assert!(masters.is_empty() && !holds(&bytes, b"REGN"), "an unresolved ID leaves the patch alone");
    let reply = set("Patch.esp", &session, "000800:Base.esm", &color).unwrap();
    assert_eq!(reply["copiedFrom"], "Loc.esm");
    let (masters, bytes) = read("Patch.esp");
    assert_eq!(masters, ["Base.esm", "Loc.esm"]);
    assert!(holds(&bytes, inline_cafe));
    let again = set("Patch.esp", &session, "000800:Base.esm", &color).unwrap();
    assert_eq!(again["copiedFrom"], "");
    set("Patch.esp", &session, "000802:Base.esm", &color).unwrap();
    assert!(holds(&read("Patch.esp").1, inline_empty));

    let session = open("Entries.esp", false);
    let error = set("Entries.esp", &session, "000800:Base.esm", &entries(99)).unwrap_err();
    assert_eq!(error.kind, "RegionMapNameUnresolved");
    set("Entries.esp", &session, "000800:Base.esm", &entries(2)).unwrap();
    assert!(holds(&read("Entries.esp").1, inline_cafe));
    set("Entries.esp", &session, "000802:Base.esm", &entries(0)).unwrap();
    let (_, bytes) = read("Entries.esp");
    assert!(holds(&bytes, inline_empty) && !holds(&bytes, b"RDMP\x04\x00"), "no raw ID is left behind");

    // A copy cannot carry a string ID into another localized plugin, where it would name no string.
    let session = open("Kept.esp", true);
    let error = set("Kept.esp", &session, "000800:Base.esm", &color).unwrap_err();
    assert!(error.message.contains("cannot be copied into localized"), "{}", error.message);
    let (masters, bytes) = read("Kept.esp");
    assert!(masters.is_empty() && !holds(&bytes, b"REGN"), "the refused copy leaves the patch alone");

    std::fs::write(output.join("Held.esp"), localized_master(&["Base.esm"], &[(0x800, 2)])).unwrap();
    let held = [json!(output.join("Held.esp").to_string_lossy())];
    let session = files.invoke("OpenPlugin", &held).unwrap()["sessionId"].clone();
    set("Held.esp", &session, "000800:Base.esm", &entries(2)).unwrap();
    assert!(holds(&read("Held.esp").1, b"RDMP\x04\x00\x02\x00\x00\x00"));
}
