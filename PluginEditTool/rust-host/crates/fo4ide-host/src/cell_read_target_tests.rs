use super::*;
use radicle_ffi::cell_read::LandLayerData;
use crate::runtime::RadicleRuntime;

fn target() -> CellTarget {
    CellTarget::new(RadicleRuntime::without_library())
}

fn kind(method: &str, args: &[Value]) -> String {
    target().invoke_reads(method, args).unwrap_err().kind
}

#[test]
fn reads_without_environment_report_not_loaded() {
    for method in [
        "GetPlacedReferences",
        "GetCellProperties",
        "ResolveWorldspace",
        "ResolveWorldspaceId",
        "GetNavmeshInfo",
    ] {
        assert_eq!(kind(method, &[json!("VaultCell")]), "EnvironmentNotLoaded", "{method}");
    }
    for method in [
        "GetCellLand",
        "GetCellLandPaint",
        "GetWorldProperties",
        "GetReferenceDetails",
        "GetLandTextureDiffuse",
        "GetNavmeshVertices",
        "GetNavmeshTriangles",
        "GetNavmeshLinks",
    ] {
        assert_eq!(kind(method, &[json!("000800:Base.esm")]), "EnvironmentNotLoaded", "{method}");
    }
    assert_eq!(kind("SearchCells", &[json!("vault")]), "EnvironmentNotLoaded");
    assert_eq!(kind("SearchWorldspaces", &[]), "EnvironmentNotLoaded");
    let grid = [json!("Commonwealth"), json!(1), json!(-2)];
    assert_eq!(kind("GetPlacedReferencesAtGrid", &grid), "EnvironmentNotLoaded");
}

#[test]
fn empty_ids_report_the_classic_missing_kinds() {
    assert_eq!(kind("GetPlacedReferences", &[json!(" ")]), "CellMissing");
    assert_eq!(kind("ResolveWorldspaceId", &[]), "WorldspaceMissing");
    assert_eq!(kind("GetWorldProperties", &[]), "WorldMissing");
    assert_eq!(kind("GetCellLand", &[]), "CellMissing");
    assert_eq!(kind("GetNavmeshInfo", &[]), "NavmeshArgumentsMissing");
    assert_eq!(kind("GetNavmeshVertices", &[]), "NavmeshArgumentsMissing");
    assert_eq!(kind("GetReferenceDetails", &[]), "ReferenceFormKeyMissing");
    assert_eq!(kind("GetPlacedReferencesAtGrid", &[json!("World"), json!(1)]), "CellGridArgumentsMissing");
}

#[test]
fn malformed_form_keys_fail_before_the_environment_is_touched() {
    for method in ["GetCellLand", "GetCellLandPaint", "GetWorldProperties", "GetReferenceDetails", "GetNavmeshLinks"] {
        assert_eq!(kind(method, &[json!("not-a-key")]), "InvalidFormKey", "{method}");
    }
    assert_eq!(kind("GetCellLand", &[json!("ZZZ:Base.esm")]), "InvalidFormKey");
}

#[test]
fn navmesh_paging_rejects_negative_offsets_and_empty_limits() {
    let key = json!("000800:Base.esm");
    assert_eq!(kind("GetNavmeshVertices", &[key.clone(), json!(-1)]), "NavmeshPagingInvalid");
    assert_eq!(kind("GetNavmeshTriangles", &[key.clone(), json!(0), json!(0)]), "NavmeshPagingInvalid");
    assert_eq!(kind("GetNavmeshLinks", &[key, json!("x")]), "InvalidArgument");
}

#[test]
fn navmesh_paging_defaults_and_caps_the_limit() {
    let default = navmesh_paging(None, None).unwrap();
    assert_eq!((default.offset, default.limit), (0, 200));
    let capped = navmesh_paging(Some(5), Some(50_000)).unwrap();
    assert_eq!((capped.offset, capped.limit), (5, 2000));
}

#[test]
fn read_methods_are_reachable_through_the_cell_target() {
    use crate::rpc::RpcTarget;
    let err = target().invoke("GetCellLand", &[json!("000800:Base.esm")]).unwrap_err();
    assert_eq!(err.kind, "EnvironmentNotLoaded");
}

#[test]
fn unknown_read_methods_fall_through() {
    assert_eq!(kind("Nope", &[]), "UnknownMethod");
}

#[test]
fn record_checks_report_wrong_type_and_deleted() {
    let key = FormKeyData { plugin: "Base.esm".into(), local_id: 0x800 };
    let kind_of = |kind, signature, flags| check_record(kind, signature, flags, &key).map_err(|e| e.kind);
    assert_eq!(kind_of(&CELL_RECORD, "CELL", 0), Ok(()));
    assert_eq!(kind_of(&CELL_RECORD, "WRLD", 0), Err("CellLandNotACell".to_string()));
    assert_eq!(kind_of(&CELL_RECORD, "CELL", RECORD_DELETED), Err("CellDeleted".to_string()));
    assert_eq!(kind_of(&WORLD_RECORD, "CELL", 0), Err("WorldNotAWorld".to_string()));
    assert_eq!(kind_of(&WORLD_RECORD, "WRLD", RECORD_DELETED), Err("WorldDeleted".to_string()));
}

#[test]
fn property_descriptors_mark_uneditable_fields_read_only() {
    let values = json!({ "Flags": 1, "LightingFogMax": null });
    assert_eq!(
        property_descriptors(&values, is_editable_cell_property),
        vec![json!({"name": "Flags", "readOnly": false}), json!({"name": "LightingFogMax", "readOnly": true})]
    );
}

#[test]
fn placed_reference_json_keeps_classic_names() {
    let view = CellViewData {
        summary: radicle_ffi::cell_read::CellSummaryData {
            key: Some(FormKeyData { plugin: "Base.esm".into(), local_id: 0x800 }),
            editor_id: Some("Vault".into()),
            name_kind: 1,
            name_text: Some("Vault 111".into()),
            name_string_id: 0,
            interior: true,
            grid: None,
            worldspace: None,
            localized: false,
        },
        total: 0,
        references: Vec::new(),
    };
    let out = placed_references_json(&view, |_| None);
    assert_eq!(out["cellFormKey"], "000800:Base.esm");
    assert_eq!(out["cellName"], "Vault 111");
    assert_eq!(out["referenceCount"], 0);
    assert_eq!(out["references"], json!([]));
}

#[test]
fn reference_details_send_ownership_with_its_no_crime_flag() {
    let key = |local_id| FormKeyData { plugin: "Base.esm".to_string(), local_id };
    let owner = json!({ "formKey": "000123:Base.esm", "editorId": null, "signature": "FACT" });
    let data = PlacedRefData { owner: Some(key(0x123)), no_crime: Some(true), ..Default::default() };
    let out = reference_details_json(&key(0x800), None, 0, None, None, owner.clone(), &data);
    assert_eq!(out["ownership"], json!({ "owner": owner, "noCrime": true }));

    let unowned = PlacedRefData::default();
    let out = reference_details_json(&key(0x800), None, 0, None, None, Value::Null, &unowned);
    assert_eq!(out["ownership"], Value::Null);
}

#[test]
fn land_paint_sends_vertex_colors_and_layer_alpha() {
    let cell = FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x800 };
    let paint = LandPaintData {
        colors: vec![7; LAND_GRID_SIZE * LAND_GRID_SIZE * 3],
        layers: vec![
            LandLayerData { is_base: true, ..Default::default() },
            LandLayerData { alpha: Some(vec![0.5; 17 * 17]), ..Default::default() },
        ],
        ..Default::default()
    };
    let out = land_paint_json(&cell, &paint, |_| String::new());
    assert_eq!(out["hasColors"], true);
    assert_eq!(out["colors"].as_array().unwrap().len(), 3267);
    assert_eq!(out["layers"][0]["alpha"], Value::Null);
    assert_eq!(out["layers"][1]["alpha"].as_array().unwrap().len(), 289);

    let plain = land_paint_json(&cell, &LandPaintData::default(), |_| String::new());
    assert_eq!(plain["hasColors"], false);
}

pub(crate) fn fixture_record(signature: &[u8; 4], flags: u32, form_id: u32, body: &[u8]) -> Vec<u8> {
    let size = (body.len() as u32).to_le_bytes();
    let header = [*signature, size, flags.to_le_bytes(), form_id.to_le_bytes(), [0; 4], [131, 0, 0, 0]];
    [header.concat(), body.to_vec()].concat()
}

pub(crate) fn fixture_subrecord(signature: &[u8; 4], data: &[u8]) -> Vec<u8> {
    [&signature[..], &(data.len() as u16).to_le_bytes(), data].concat()
}

pub(crate) fn fixture_group(label: [u8; 4], kind: u32, body: Vec<u8>) -> Vec<u8> {
    let size = (body.len() as u32 + 24).to_le_bytes();
    let header = [*b"GRUP", size, label, kind.to_le_bytes(), [0; 4], [0; 4]];
    [header.concat(), body].concat()
}

/// An interior cell 0x800 with navmesh 0x801 in its persistent group and 0x802 in its temporary one.
pub(crate) fn navmesh_plugin() -> Vec<u8> {
    let hedr = [1.0f32.to_le_bytes(), 5u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
    let header = fixture_record(b"TES4", 1, 0, &fixture_subrecord(b"HEDR", &hedr));
    let cell_body = fixture_subrecord(b"DATA", &1u16.to_le_bytes());
    let cell_id = 0x800u32.to_le_bytes();
    let meshes = [(8, 0x801), (9, 0x802)]
        .map(|(kind, id)| fixture_group(cell_id, kind, fixture_record(b"NAVM", 0, id, &[])));
    let cell = [fixture_record(b"CELL", 0, 0x800, &cell_body), fixture_group(cell_id, 6, meshes.concat())].concat();
    let sub_block = fixture_group(4u32.to_le_bytes(), 3, cell);
    let block = fixture_group(8u32.to_le_bytes(), 2, sub_block);
    [header, fixture_group(*b"CELL", 0, block)].concat()
}

#[test]
fn navmesh_info_reports_which_child_group_holds_each_mesh() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("Nav.esm");
    std::fs::write(&path, navmesh_plugin()).unwrap();
    let env = lib.load_env(&[path.as_path()]).unwrap();
    runtime.env_state.write().unwrap().env = Some(env);

    let reply = CellTarget::new(runtime).invoke_reads("GetNavmeshInfo", &[json!("000800:Nav.esm")]).unwrap();
    let persistent: Vec<(&str, bool)> = reply["navmeshes"]
        .as_array()
        .unwrap()
        .iter()
        .map(|mesh| (mesh["formKey"].as_str().unwrap(), mesh["persistent"].as_bool().unwrap()))
        .collect();
    assert!(persistent.contains(&("000801:Nav.esm", true)), "{reply}");
    assert!(persistent.contains(&("000802:Nav.esm", false)), "{reply}");
}

#[test]
fn placed_references_carry_their_layer() {
    let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
        return;
    };
    let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
    let Some(lib) = runtime.library.as_ref() else {
        return;
    };
    let hedr = [1.0f32.to_le_bytes(), 5u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
    let header = fixture_record(b"TES4", 1, 0, &fixture_subrecord(b"HEDR", &hedr));
    let layer = fixture_record(b"LAYR", 0, 0x830, &fixture_subrecord(b"EDID", b"Clutter\0"));
    let base = fixture_record(b"STAT", 0, 0x820, &fixture_subrecord(b"EDID", b"Box\0"));
    let placed = |id: u32, layer: Option<u32>| {
        let mut body = fixture_subrecord(b"NAME", &0x820u32.to_le_bytes());
        if let Some(layer) = layer {
            body.extend(fixture_subrecord(b"XLYR", &layer.to_le_bytes()));
        }
        body.extend(fixture_subrecord(b"DATA", &[0; 24]));
        fixture_record(b"REFR", 0, id, &body)
    };
    let cell_id = 0x800u32.to_le_bytes();
    let refs = [placed(0x810, Some(0x830)), placed(0x811, None)].concat();
    let cell = [
        fixture_record(b"CELL", 0, 0x800, &fixture_subrecord(b"DATA", &1u16.to_le_bytes())),
        fixture_group(cell_id, 6, fixture_group(cell_id, 9, refs)),
    ]
    .concat();
    let block = fixture_group(8u32.to_le_bytes(), 2, fixture_group(4u32.to_le_bytes(), 3, cell));
    let plugin = [
        header,
        fixture_group(*b"STAT", 0, base),
        fixture_group(*b"LAYR", 0, layer),
        fixture_group(*b"CELL", 0, block),
    ]
    .concat();
    let dir = tempfile::tempdir().unwrap();
    let path = dir.path().join("Layers.esm");
    std::fs::write(&path, plugin).unwrap();
    let env = lib.load_env(&[path.as_path()]).unwrap();
    runtime.env_state.write().unwrap().env = Some(env);

    let reply = CellTarget::new(runtime).invoke_reads("GetPlacedReferences", &[json!("000800:Layers.esm")]).unwrap();
    let layers: Vec<(&str, &Value, &str)> = reply["references"]
        .as_array()
        .unwrap()
        .iter()
        .map(|row| (row["formKey"].as_str().unwrap(), &row["layer"], row["layerEditorId"].as_str().unwrap()))
        .collect();
    assert!(layers.contains(&("000810:Layers.esm", &json!("000830:Layers.esm"), "Clutter")), "{reply}");
    assert!(layers.contains(&("000811:Layers.esm", &Value::Null, "")), "{reply}");
}
