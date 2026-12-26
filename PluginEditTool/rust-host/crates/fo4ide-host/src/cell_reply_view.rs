use radicle_ffi::cell_read::LockData;
use radicle_ffi::cells::{FormKeyData, RecordSummary};
use radicle_ffi::placed_scripts::{PlacedProperty, PlacedScripts, ScriptValue};
use serde_json::{json, Value};

use crate::cell_session::form_key_text;

const DELETED_BIT: u32 = 5;
const PERSISTENT_BIT: u32 = 10;
const INITIALLY_DISABLED_BIT: u32 = 11;
const COMPRESSED_BIT: u32 = 18;
// Radicle's set_placed_reference_record_flags never changes these header bits.
const LOCKED_BITS: [u32; 3] = [DELETED_BIT, PERSISTENT_BIT, COMPRESSED_BIT];

pub(crate) fn search_hit_json(
    form_key: &str,
    editor_id: &str,
    signature: &str,
    plugin: &str,
    name: Option<String>,
) -> Value {
    json!({
        "FormKey": form_key,
        "EditorID": editor_id,
        "Type": signature,
        "Plugin": plugin,
        "Name": name.unwrap_or_default(),
    })
}

pub(crate) fn lock_json(lock: &LockData, link: &impl Fn(&FormKeyData) -> Value) -> Value {
    json!({
        "level": lock.level,
        "levelName": null,
        "key": lock.key.as_ref().map(link),
        "flags": lock.flags,
    })
}

fn vmad_type_name(kind: u8) -> &'static str {
    match kind {
        0 => "none",
        1 => "object",
        2 => "string",
        3 => "int",
        4 => "float",
        5 => "bool",
        6 => "variable",
        7 => "struct",
        11 => "objectArray",
        12 => "stringArray",
        13 => "intArray",
        14 => "floatArray",
        15 => "boolArray",
        16 => "variableArray",
        17 => "structArray",
        _ => "unknown",
    }
}

fn script_value_json(value: &ScriptValue, link: &impl Fn(&FormKeyData) -> Value) -> Value {
    match value {
        ScriptValue::Null => Value::Null,
        ScriptValue::Object(target, alias) => json!({ "object": target.as_ref().map(link), "alias": alias }),
        ScriptValue::Text(text) => json!(text),
        ScriptValue::Int(number) => json!(number),
        ScriptValue::Float(number) => json!(number),
        ScriptValue::Bool(flag) => json!(flag),
        ScriptValue::List(items) => items.iter().map(|item| script_value_json(item, link)).collect(),
        ScriptValue::Struct(members) => json!({
            "members": members.iter().map(|m| json!({
                "name": m.name,
                "type": m.kind,
                "typeName": vmad_type_name(m.kind),
                "flags": m.flags,
                "value": script_value_json(&m.value, link),
            })).collect::<Vec<_>>(),
        }),
    }
}

fn script_property_json(property: &PlacedProperty, link: &impl Fn(&FormKeyData) -> Value) -> Value {
    let value = script_value_json(&property.value, link);
    let elements = script_value_json(&property.elements, link);
    let undecoded = value.is_null() && elements.is_null() && property.kind != 0;
    json!({
        "name": property.name,
        "type": property.kind,
        "typeName": vmad_type_name(property.kind),
        "flags": property.flags,
        "elementCount": property.element_count,
        "value": value,
        "elements": elements,
        "tree": null,
        "undecoded": undecoded,
    })
}

/// The C reader returns stored values only: no nested struct tree and no declarations from the PEX.
pub(crate) fn scripts_json(set: &PlacedScripts, link: &impl Fn(&FormKeyData) -> Value) -> Value {
    let scripts: Vec<Value> = set
        .scripts
        .iter()
        .map(|script| {
            json!({
                "name": script.name,
                "flags": script.flags,
                "properties": script.properties.iter().map(|p| script_property_json(p, link)).collect::<Vec<_>>(),
                "parent": null,
                "declared": [],
                "declaredError": null,
            })
        })
        .collect();
    json!({
        "version": set.version,
        "objectFormat": set.object_format,
        "unsupported": set.unsupported,
        "scripts": scripts,
    })
}

pub(crate) fn base_json(key: &FormKeyData, summary: Option<&RecordSummary>) -> Value {
    json!({
        "formKey": form_key_text(key),
        "editorId": summary.and_then(|s| s.editor_id.as_deref()),
        "signature": summary.map(|s| s.signature.as_str()),
        "name": summary.and_then(|s| s.name_text.as_deref()),
        "type": Value::Null,
        "model": Value::Null,
        "missing": summary.is_none(),
    })
}

pub(crate) fn flags_json(raw: u32, table: &[(u32, String)]) -> Value {
    let is_set = |bit: u32| raw & 1u32.checked_shl(bit).unwrap_or(0) != 0;
    let names: Vec<Value> = table
        .iter()
        .filter(|(bit, _)| is_set(*bit))
        .map(|(bit, name)| json!({ "name": name, "bit": bit }))
        .collect();
    let options: Vec<Value> = table
        .iter()
        .map(|(bit, name)| json!({ "name": name, "bit": bit, "editable": !LOCKED_BITS.contains(bit) }))
        .collect();
    json!({
        "raw": raw,
        "deleted": is_set(DELETED_BIT),
        "persistent": is_set(PERSISTENT_BIT),
        "initiallyDisabled": is_set(INITIALLY_DISABLED_BIT),
        "respawns": Value::Null,
        "names": names,
        "options": options,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn search_hits_use_the_keys_the_classic_ui_reads() {
        let hit = search_hit_json("00003C:Base.esm", "Commonwealth", "WRLD", "Base.esm", None);
        assert_eq!(hit["FormKey"], "00003C:Base.esm");
        assert_eq!(hit["EditorID"], "Commonwealth");
        assert_eq!(hit["Type"], "WRLD");
        assert_eq!(hit["Plugin"], "Base.esm");
        assert_eq!(hit["Name"], "");
    }

    #[test]
    fn flags_report_set_names_and_lock_the_bits_radicle_keeps() {
        let table: Vec<(u32, String)> = [(5, "Deleted"), (10, "Persistent"), (11, "Initially Disabled")]
            .map(|(bit, name)| (bit, name.to_string()))
            .to_vec();
        let flags = flags_json(0x400, &table);
        assert_eq!(flags["persistent"], true);
        assert_eq!(flags["deleted"], false);
        assert_eq!(flags["names"], json!([{ "name": "Persistent", "bit": 10 }]));
        let editable: Vec<&Value> = flags["options"].as_array().unwrap().iter().map(|o| &o["editable"]).collect();
        assert_eq!(editable, [&json!(false), &json!(false), &json!(true)]);
    }

    #[test]
    fn a_base_with_no_record_is_reported_missing() {
        let key = FormKeyData { plugin: "Gone.esp".to_string(), local_id: 0x800 };
        let base = base_json(&key, None);
        assert_eq!(base["formKey"], "000800:Gone.esp");
        assert_eq!(base["signature"], Value::Null);
        assert_eq!(base["missing"], true);
    }

    #[test]
    fn scripts_and_locks_reply_in_the_shape_the_editors_read() {
        let link = |key: &FormKeyData| json!({ "formKey": form_key_text(key) });
        let key = FormKeyData { plugin: "Base.esm".to_string(), local_id: 0x800 };
        let lock = LockData { level: 50, key: Some(key.clone()), flags: 1 };
        assert_eq!(
            lock_json(&lock, &link),
            json!({ "level": 50, "levelName": null, "key": { "formKey": "000800:Base.esm" }, "flags": 1 })
        );

        let property = |kind, value, elements| PlacedProperty {
            name: "P".to_string(), kind, flags: 1, element_count: None, value, elements,
        };
        let set = PlacedScripts {
            version: 6,
            object_format: 2,
            unsupported: false,
            scripts: vec![radicle_ffi::placed_scripts::PlacedScript {
                name: "Trap".to_string(),
                flags: 0,
                properties: vec![
                    property(1, ScriptValue::Object(Some(key), -1), ScriptValue::Null),
                    property(7, ScriptValue::Null, ScriptValue::Null),
                ],
            }],
        };
        let out = scripts_json(&set, &link);
        let properties = &out["scripts"][0]["properties"];
        assert_eq!(properties[0]["typeName"], "object");
        assert_eq!(properties[0]["value"], json!({ "object": { "formKey": "000800:Base.esm" }, "alias": -1 }));
        assert_eq!(properties[1]["undecoded"], true);
        assert_eq!(out["scripts"][0]["declared"], json!([]));
    }
}
