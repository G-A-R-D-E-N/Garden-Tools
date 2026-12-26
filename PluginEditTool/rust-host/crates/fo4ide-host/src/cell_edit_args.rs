use radicle_ffi::cells::FormKeyData;
use radicle_ffi::cell_edit::{CellEditInput, OwnershipEdit, PlacedEdit};
use serde_json::{Map, Value};

use crate::cell_session::{
    form_key_value, integer_value, link_value, number_value,
};
use crate::rpc::RpcError;

pub(crate) fn object_arg(args: &[Value], index: usize, label: &str) -> Result<Map<String, Value>, RpcError> {
    let bad = || RpcError::new("InvalidArgument", format!("{label} must be a JSON object"));
    match args.get(index) {
        Some(Value::Object(map)) => Ok(map.clone()),
        Some(Value::String(text)) => match serde_json::from_str::<Value>(text) {
            Ok(Value::Object(map)) => Ok(map),
            _ => Err(bad()),
        },
        _ => Err(bad()),
    }
}

pub(crate) fn array_arg(args: &[Value], index: usize, label: &str) -> Result<Vec<Value>, RpcError> {
    let bad = || RpcError::new("InvalidArgument", format!("{label} must be a JSON array"));
    match args.get(index) {
        Some(Value::Array(items)) => Ok(items.clone()),
        Some(Value::String(text)) => match serde_json::from_str::<Value>(text) {
            Ok(Value::Array(items)) => Ok(items),
            _ => Err(bad()),
        },
        _ => Err(bad()),
    }
}

fn field_f32(map: &Map<String, Value>, key: &str, what: &str) -> Result<f32, RpcError> {
    let value = map.get(key).ok_or_else(|| {
        RpcError::new("InvalidArgument", format!("{what}.{key} is required"))
    })?;
    value
        .as_f64()
        .map(|n| n as f32)
        .filter(|n| n.is_finite())
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("{what}.{key} must be a finite number")))
}

pub(crate) fn triple(
    map: &Map<String, Value>,
    keys: [&str; 3],
    what: &str,
) -> Result<[f32; 3], RpcError> {
    Ok([
        field_f32(map, keys[0], what)?,
        field_f32(map, keys[1], what)?,
        field_f32(map, keys[2], what)?,
    ])
}

pub(crate) fn offset(map: &Map<String, Value>, what: &str) -> Result<([f32; 3], [f32; 3]), RpcError> {
    const KEYS: [&str; 6] = ["x", "y", "z", "rx", "ry", "rz"];
    if !KEYS.iter().any(|key| map.contains_key(*key)) {
        return Err(RpcError::new("InvalidArgument", format!("{what} needs at least one of x, y, z, rx, ry, rz")));
    }
    let mut values = [0.0f32; 6];
    for (slot, key) in values.iter_mut().zip(KEYS) {
        if map.contains_key(key) {
            *slot = field_f32(map, key, what)?;
        }
    }
    Ok(([values[0], values[1], values[2]], [values[3], values[4], values[5]]))
}

pub(crate) fn transform(map: &Map<String, Value>, what: &str) -> Result<([f32; 3], [f32; 3]), RpcError> {
    Ok((
        triple(map, ["x", "y", "z"], what)?,
        triple(map, ["rx", "ry", "rz"], what)?,
    ))
}

fn unsupported(key: &str) -> RpcError {
    RpcError::new(
        "PlacedEditUnsupported",
        format!("The Radicle C ABI cannot edit '{key}' on a placed reference"),
    )
}

type PlacedSetter = fn(&mut PlacedEdit, &Value) -> Result<(), RpcError>;

fn invalid(message: &str) -> RpcError {
    RpcError::new("InvalidArgument", message)
}

fn set_transform(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    let map = value.as_object().ok_or_else(|| invalid("transform must be an object"))?;
    edit.transform = Some(transform(map, "transform")?);
    Ok(())
}

fn set_scale(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.scale = Some(match value {
        Value::Null => None,
        other => Some(number_value(other, "scale")?),
    });
    Ok(())
}

fn set_editor_id(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.editor_id = Some(match value {
        Value::Null => String::new(),
        Value::String(text) => text.clone(),
        _ => return Err(invalid("editorId must be a string or null")),
    });
    Ok(())
}

fn set_flags(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.record_flags = Some(integer_value(value, "flags", 0, u32::MAX as i64)? as u32);
    Ok(())
}

fn set_comments(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.comments = Some(match value {
        Value::Null => None,
        Value::String(text) => Some(text.clone()),
        _ => return Err(invalid("comments must be a string or null")),
    });
    Ok(())
}

fn set_location_reference(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.location_reference = Some(link_value(value, "locationReference")?);
    Ok(())
}

fn set_ownership(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.ownership = Some(match value {
        Value::Null => OwnershipEdit::default(),
        Value::Object(map) => OwnershipEdit {
            owner: link_value(map.get("owner").unwrap_or(&Value::Null), "ownership.owner")?,
            no_crime: match map.get("noCrime") {
                None | Some(Value::Null) => false,
                Some(v) => v.as_bool().ok_or_else(|| invalid("ownership.noCrime must be a boolean"))?,
            },
            faction_rank: match map.get("rank") {
                None | Some(Value::Null) => None,
                Some(rank) => Some(integer_value(rank, "ownership.rank", i32::MIN as i64, i32::MAX as i64)? as i32),
            },
        },
        _ => return Err(invalid("ownership must be an object or null")),
    });
    Ok(())
}

fn set_enable_parent(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    edit.enable_parent = Some(match value {
        Value::Null => (None, 0),
        Value::Object(map) => (
            link_value(map.get("parent").unwrap_or(&Value::Null), "enableParent.parent")?,
            integer_value(map.get("flags").unwrap_or(&Value::from(0)), "enableParent.flags", 0, 255)? as u8,
        ),
        _ => return Err(invalid("enableParent must be an object or null")),
    });
    Ok(())
}

fn linked_reference(item: &Value) -> Result<(Option<FormKeyData>, FormKeyData), RpcError> {
    let map = item.as_object().ok_or_else(|| invalid("linkedReferences entries must be objects"))?;
    let keyword = link_value(map.get("keyword").unwrap_or(&Value::Null), "linkedReferences.keyword")?;
    let reference = link_value(map.get("reference").unwrap_or(&Value::Null), "linkedReferences.reference")?
        .ok_or_else(|| invalid("linkedReferences.reference is required"))?;
    Ok((keyword, reference))
}

fn set_linked_references(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    let items = value.as_array().ok_or_else(|| invalid("linkedReferences must be an array"))?;
    edit.linked_references = Some(items.iter().map(linked_reference).collect::<Result<_, _>>()?);
    Ok(())
}

fn set_teleport(edit: &mut PlacedEdit, value: &Value) -> Result<(), RpcError> {
    let map = value.as_object().ok_or_else(|| invalid("teleport must be an object or null"))?;
    const KEYS: [&str; 5] = ["door", "position", "rotation", "flags", "transitionInterior"];
    if let Some(key) = map.keys().find(|k| !KEYS.contains(&k.as_str())) {
        return Err(unsupported(&format!("teleport.{key}")));
    }
    let door = form_key_value(map.get("door").and_then(Value::as_str).unwrap_or(""))?;
    let position = map.get("position").and_then(Value::as_object).ok_or_else(|| invalid("teleport.position is required"))?;
    let rotation = map.get("rotation").and_then(Value::as_object).ok_or_else(|| invalid("teleport.rotation is required"))?;
    edit.teleport = Some((
        door,
        triple(position, ["x", "y", "z"], "teleport.position")?,
        triple(rotation, ["x", "y", "z"], "teleport.rotation")?,
    ));
    Ok(())
}

/// Flags and transition interior have no slot in the edit struct, so they travel in the extras.
fn teleport_extras(teleport: Option<&Value>) -> Option<Value> {
    let out: Map<String, Value> = ["flags", "transitionInterior"]
        .iter()
        .filter_map(|key| Some((key.to_string(), teleport?.get(key)?.clone())))
        .collect();
    (!out.is_empty()).then_some(Value::Object(out))
}

const PLACED_FIELDS: &[(&str, PlacedSetter)] = &[
    ("transform", set_transform),
    ("scale", set_scale),
    ("editorId", set_editor_id),
    ("flags", set_flags),
    ("comments", set_comments),
    ("locationReference", set_location_reference),
    ("ownership", set_ownership),
    ("enableParent", set_enable_parent),
    ("linkedReferences", set_linked_references),
    ("teleport", set_teleport),
];

const EXTRA_FIELDS: &[&str] = &[
    "lock",
    "primitive",
    "openByDefault",
    "ignoredBySandbox",
    "fields",
    "layer",
    "scriptValues",
    "scriptArrays",
    "scriptStructure",
];

/// Edits built from values or indices the editors read from the load order, which the patch may have outgrown.
const SHOWN_BASE_FIELDS: &[&str] = &["lock", "primitive", "scriptValues", "scriptArrays", "scriptStructure"];

const SHOWN_BASE_CHANGES: &[&str] = &["teleport", "linkedReferences", "ownership", "enableParent"];

pub(crate) fn built_from_shown(changes: &Map<String, Value>) -> bool {
    SHOWN_BASE_CHANGES.iter().chain(SHOWN_BASE_FIELDS).any(|key| changes.contains_key(*key))
}

pub(crate) fn parse_placed_changes(changes: &Map<String, Value>) -> Result<PlacedEdit, RpcError> {
    let mut edit = PlacedEdit::default();
    let mut extras = Map::new();
    for (key, value) in changes {
        if EXTRA_FIELDS.contains(&key.as_str()) {
            extras.insert(key.clone(), value.clone());
            continue;
        }
        if key == "teleport" && value.is_null() {
            extras.insert("removeTeleport".to_string(), Value::Bool(true));
            continue;
        }
        let (_, setter) = PLACED_FIELDS
            .iter()
            .find(|(name, _)| *name == key.as_str())
            .ok_or_else(|| unsupported(key))?;
        setter(&mut edit, value)?;
    }
    let teleport = teleport_extras(changes.get("teleport"));
    if SHOWN_BASE_CHANGES.iter().any(|key| changes.contains_key(*key)) || SHOWN_BASE_FIELDS.iter().any(|key| extras.contains_key(*key)) {
        extras.insert("shownBase".to_string(), Value::Bool(true));
    }
    if let Some(teleport) = teleport {
        extras.insert("teleport".to_string(), teleport);
    }
    edit.extras = (!extras.is_empty()).then(|| Value::Object(extras).to_string());
    Ok(edit)
}

fn rgb(value: &Value, name: &str) -> Result<[u8; 3], RpcError> {
    let items = value
        .as_array()
        .filter(|a| a.len() == 3)
        .ok_or_else(|| RpcError::new("CellPropertyInvalid", format!("{name} must be [r,g,b]")))?;
    let mut out = [0u8; 3];
    for (slot, item) in out.iter_mut().zip(items) {
        *slot = integer_value(item, name, 0, 255)? as u8;
    }
    Ok(out)
}

type CellSetter = fn(&mut CellEditInput, &Value, &str) -> Result<(), RpcError>;

fn int32(value: &Value, key: &str) -> Result<i32, RpcError> {
    Ok(integer_value(value, key, i32::MIN as i64, i32::MAX as i64)? as i32)
}

fn set_regions(edit: &mut CellEditInput, value: &Value, key: &str) -> Result<(), RpcError> {
    let items = value
        .as_array()
        .ok_or_else(|| RpcError::new("CellPropertyInvalid", "Regions must be an array of FormKeys"))?;
    let mut keys = Vec::new();
    for item in items {
        keys.push(
            link_value(item, key)?
                .ok_or_else(|| RpcError::new("CellPropertyInvalid", "Regions entries must be FormKeys"))?,
        );
    }
    edit.regions = Some(keys);
    Ok(())
}

const CELL_FIELDS: &[(&str, CellSetter)] = &[
    ("EditorId", |e, v, k| {
        let name = v.as_str().filter(|name| !name.is_empty() && !name.contains('\0'));
        let name = name
            .ok_or_else(|| RpcError::new("CellPropertyInvalid", format!("{k} must be a non-empty string")))?;
        e.editor_id = Some(name.to_string());
        Ok(())
    }),
    ("Flags", |e, v, k| {
        e.flags = Some(integer_value(v, k, 0, 65535)? as u16);
        Ok(())
    }),
    ("LightingAmbient", |e, v, k| {
        e.lighting.ambient = Some(rgb(v, k)?);
        Ok(())
    }),
    ("LightingDirectional", |e, v, k| {
        e.lighting.directional = Some(rgb(v, k)?);
        Ok(())
    }),
    ("LightingFogNearColor", |e, v, k| {
        e.lighting.fog_near_color = Some(rgb(v, k)?);
        Ok(())
    }),
    ("LightingFogNear", |e, v, k| {
        e.lighting.fog_near = Some(number_value(v, k)?);
        Ok(())
    }),
    ("LightingFogFar", |e, v, k| {
        e.lighting.fog_far = Some(number_value(v, k)?);
        Ok(())
    }),
    ("LightingDirectionalFade", |e, v, k| {
        e.lighting.directional_fade = Some(number_value(v, k)?);
        Ok(())
    }),
    ("LightingFogClipDistance", |e, v, k| {
        e.lighting.fog_clip_distance = Some(number_value(v, k)?);
        Ok(())
    }),
    ("LightingFogPower", |e, v, k| {
        e.lighting.fog_power = Some(number_value(v, k)?);
        Ok(())
    }),
    ("LightingDirectionalRotationXY", |e, v, k| {
        e.lighting.directional_rotation_xy = Some(int32(v, k)?);
        Ok(())
    }),
    ("LightingDirectionalRotationZ", |e, v, k| {
        e.lighting.directional_rotation_z = Some(int32(v, k)?);
        Ok(())
    }),
    ("LightingTemplate", |e, v, k| {
        e.lighting_template = Some(link_value(v, k)?);
        Ok(())
    }),
    ("Water", |e, v, k| {
        e.water = Some(link_value(v, k)?);
        Ok(())
    }),
    ("ImageSpace", |e, v, k| {
        e.image_space = Some(link_value(v, k)?);
        Ok(())
    }),
    ("EncounterZone", |e, v, k| {
        e.encounter_zone = Some(link_value(v, k)?);
        Ok(())
    }),
    ("Location", |e, v, k| {
        e.location = Some(link_value(v, k)?);
        Ok(())
    }),
    ("AcousticSpace", |e, v, k| {
        e.acoustic_space = Some(link_value(v, k)?);
        Ok(())
    }),
    ("MusicType", |e, v, k| {
        e.music_type = Some(link_value(v, k)?);
        Ok(())
    }),
    ("SkyWeatherRegion", |e, v, k| {
        e.sky_weather_region = Some(link_value(v, k)?);
        Ok(())
    }),
    ("GodRays", |e, v, k| {
        e.god_rays = Some(link_value(v, k)?);
        Ok(())
    }),
    ("LockList", |e, v, k| {
        e.lock_list = Some(link_value(v, k)?);
        Ok(())
    }),
    ("Owner", |e, v, k| {
        e.owner = Some(link_value(v, k)?);
        Ok(())
    }),
    ("WaterHeight", |e, v, k| {
        e.water_height = Some(number_value(v, k)?);
        Ok(())
    }),
    ("OwnerRank", |e, v, k| {
        e.owner_rank = Some(int32(v, k)?);
        Ok(())
    }),
    ("Regions", set_regions),
];

pub(crate) fn is_editable_cell_property(name: &str) -> bool {
    CELL_FIELDS.iter().any(|(field, _)| *field == name)
}

pub(crate) fn parse_cell_changes(changes: &Map<String, Value>) -> Result<CellEditInput, RpcError> {
    let mut edit = CellEditInput::default();
    for (key, value) in changes {
        let (_, setter) = CELL_FIELDS
            .iter()
            .find(|(name, _)| *name == key.as_str())
            .ok_or_else(|| {
                RpcError::new(
                    "CellPropertyUnsupported",
                    format!("The Radicle C ABI cannot edit cell property '{key}'"),
                )
            })?;
        setter(&mut edit, value, key)?;
    }
    Ok(edit)
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn map(value: Value) -> Map<String, Value> {
        value.as_object().cloned().unwrap()
    }

    fn fk(local_id: u32, plugin: &str) -> String {
        format!("{local_id:06X}:{plugin}")
    }

    #[test]
    fn placed_changes_map_supported_keys_and_reject_the_rest() {
        let edit = parse_placed_changes(&map(json!({
            "transform": {"x": 1, "y": 2, "z": 3, "rx": 0, "ry": 0, "rz": 1.5},
            "scale": null,
            "editorId": "Marker01",
            "ownership": {"owner": fk(0x123, "Base.esm"), "noCrime": true, "rank": 2},
            "linkedReferences": [{"keyword": null, "reference": fk(0xAB, "Patch.esp")}],
        })))
        .unwrap();
        assert_eq!(edit.transform.unwrap().0, [1.0, 2.0, 3.0]);
        assert_eq!(edit.scale, Some(None));
        assert_eq!(edit.editor_id.as_deref(), Some("Marker01"));
        assert_eq!(edit.ownership.unwrap().faction_rank, Some(2));
        assert_eq!(edit.linked_references.unwrap().len(), 1);
        assert_eq!(serde_json::from_str::<Value>(&edit.extras.unwrap()).unwrap(), json!({"shownBase": true}));

        let cleared = parse_placed_changes(&map(json!({"editorId": null}))).unwrap();
        assert_eq!(cleared.editor_id.as_deref(), Some(""));
        assert_eq!(parse_placed_changes(&map(json!({"editorId": 5}))).unwrap_err().kind, "InvalidArgument");

        let err = parse_placed_changes(&map(json!({"refractionPower": 1}))).unwrap_err();
        assert_eq!(err.kind, "PlacedEditUnsupported");
        let extras = parse_placed_changes(&map(json!({"lock": null, "teleport": null, "scale": 2})))
            .unwrap();
        assert_eq!(
            serde_json::from_str::<Value>(&extras.extras.unwrap()).unwrap(),
            json!({"lock": null, "removeTeleport": true, "shownBase": true})
        );
        let err = parse_placed_changes(&map(json!({"transform": {"x": 1}}))).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");
        let origin = json!({"x": 0, "y": 0, "z": 0});
        let edit = parse_placed_changes(&map(json!({"teleport": {
            "door": fk(1, "A.esp"), "position": origin, "rotation": origin, "flags": 2, "transitionInterior": null
        }})))
        .unwrap();
        assert!(edit.teleport.is_some());
        assert_eq!(
            serde_json::from_str::<Value>(&edit.extras.unwrap()).unwrap(),
            json!({"teleport": {"flags": 2, "transitionInterior": null}, "shownBase": true})
        );
        let moved = parse_placed_changes(&map(json!({"teleport": {
            "door": fk(1, "A.esp"), "position": origin, "rotation": origin
        }})))
        .unwrap();
        assert_eq!(serde_json::from_str::<Value>(&moved.extras.unwrap()).unwrap(), json!({"shownBase": true}));
        let shaped = parse_placed_changes(&map(json!({"primitive": {"bounds": [1, 2, 3]}}))).unwrap();
        assert_eq!(serde_json::from_str::<Value>(&shaped.extras.unwrap()).unwrap()["shownBase"], json!(true));
        let err = parse_placed_changes(&map(json!({"teleport": {"door": fk(1, "A.esp"), "marker": 2}})))
            .unwrap_err();
        assert_eq!(err.kind, "PlacedEditUnsupported");
    }

    #[test]
    fn script_and_layer_edits_pass_through_to_radicle() {
        let changes = json!({"layer": null, "scriptStructure": [{"op": "removeScript", "script": 0}]});
        let edit = parse_placed_changes(&map(changes)).unwrap();
        assert_eq!(
            serde_json::from_str::<Value>(&edit.extras.unwrap()).unwrap(),
            json!({"layer": null, "scriptStructure": [{"op": "removeScript", "script": 0}], "shownBase": true})
        );
        let edit = parse_placed_changes(&map(json!({"layer": fk(5, "A.esp")}))).unwrap();
        assert_eq!(serde_json::from_str::<Value>(&edit.extras.unwrap()).unwrap(), json!({"layer": fk(5, "A.esp")}));

        let rename = parse_cell_changes(&map(json!({"EditorId": "NewName"}))).unwrap();
        assert_eq!(rename.editor_id.as_deref(), Some("NewName"));
        for bad in [json!(""), json!(null), json!(5)] {
            let err = parse_cell_changes(&map(json!({"EditorId": bad}))).unwrap_err();
            assert_eq!(err.kind, "CellPropertyInvalid");
        }
    }

    #[test]
    fn cell_changes_map_supported_names_and_reject_the_rest() {
        let edit = parse_cell_changes(&map(json!({
            "Flags": 1,
            "LightingAmbient": [1, 2, 3],
            "LightingFogFar": 4000.5,
            "Water": null,
            "Regions": [fk(0x10, "Base.esm")],
        })))
        .unwrap();
        assert_eq!(edit.flags, Some(1));
        assert_eq!(edit.lighting.ambient, Some([1, 2, 3]));
        assert_eq!(edit.water, Some(None));
        assert_eq!(edit.regions.unwrap().len(), 1);

        assert_eq!(
            parse_cell_changes(&map(json!({"LightingFogMax": 1}))).unwrap_err().kind,
            "CellPropertyUnsupported"
        );
        assert_eq!(
            parse_cell_changes(&map(json!({"LightingAmbient": [1, 2, 300]}))).unwrap_err().kind,
            "CellPropertyInvalid"
        );
    }

    #[test]
    fn object_arg_accepts_objects_and_json_strings() {
        let args = [json!({"a": 1}), json!("{\"b\":2}"), json!(3)];
        assert!(object_arg(&args, 0, "x").unwrap().contains_key("a"));
        assert!(object_arg(&args, 1, "x").unwrap().contains_key("b"));
        assert!(object_arg(&args, 2, "x").is_err());
    }
}
