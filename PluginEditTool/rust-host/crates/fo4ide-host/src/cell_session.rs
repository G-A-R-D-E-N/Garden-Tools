use std::collections::HashMap;
use std::mem::Discriminant;
use std::path::Path;
use std::sync::Mutex;

use radicle_ffi::cell_read::{LandHeightsData, LandLayerData, LandPaintData};
use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{PluginHandle, RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::rpc::{string_arg, RpcError};
use crate::workspace_session::{normalize_session_key, parse_form_key, WorkspaceSession};

/// The terrain or paint of a cell as a caller was last shown it.
#[derive(Clone, PartialEq)]
pub(crate) enum ShownLand {
    Heights(bool, Vec<f32>),
    Paint(Option<u32>, Vec<u8>, Vec<LandLayerData>),
}

impl ShownLand {
    pub(crate) fn heights(land: &LandHeightsData) -> Self {
        Self::Heights(land.has_heights, land.heights.clone())
    }

    pub(crate) fn paint(land: &LandPaintData) -> Self {
        Self::Paint(land.flags, land.colors.clone(), land.layers.clone())
    }
}

/// Keyed by cell FormKey text and part.
pub(crate) type ShownLands = Mutex<HashMap<(String, Discriminant<ShownLand>), ShownLand>>;

pub(crate) fn rpc_error(kind: &str, err: &RadicleError) -> RpcError {
    match err {
        RadicleError::Refused { code, detail } => RpcError::new(*code, detail.clone()),
        other => RpcError::new(kind, other.to_string()),
    }
}

pub(crate) fn session_key(
    sessions: &HashMap<String, WorkspaceSession>,
    name: &str,
) -> Result<String, RpcError> {
    let name = name.trim();
    if name.is_empty() {
        return Err(RpcError::new(
            "PatchPluginMissing",
            "A patch plugin name is required",
        ));
    }
    let direct = normalize_session_key(Path::new(name));
    if sessions.contains_key(&direct) {
        return Ok(direct);
    }
    if Path::new(name).components().count() > 1 {
        return Err(RpcError::new(
            "PluginNotOpen",
            format!("Open {name} with workspace.OpenPlugin before editing its cells"),
        ));
    }
    let wanted = Path::new(name)
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or(name);
    let mut hits = sessions.iter().filter(|(_, session)| {
        session
            .canonical_path
            .file_name()
            .and_then(|n| n.to_str())
            .is_some_and(|n| n.eq_ignore_ascii_case(wanted))
    });
    match (hits.next(), hits.next()) {
        (Some((key, _)), None) => Ok(key.clone()),
        (Some(_), Some(_)) => Err(RpcError::new(
            "PatchPluginAmbiguous",
            format!("More than one open plugin is named {wanted}; pass its full path"),
        )),
        _ => Err(RpcError::new(
            "PluginNotOpen",
            format!("Open {wanted} with workspace.OpenPlugin before editing its cells"),
        )),
    }
}

pub(crate) fn expected_instance(args: &[Value], index: usize) -> Option<u64> {
    let value = args.get(index)?;
    let integral = |n: f64| (n.fract() == 0.0 && n >= 0.0 && n < (1u64 << 53) as f64).then_some(n as u64);
    value
        .as_u64()
        .or_else(|| value.as_f64().and_then(integral))
        .or_else(|| value.as_str().and_then(|text| text.trim().parse().ok()))
}

pub(crate) fn bound_session<'a>(
    sessions: &'a mut HashMap<String, WorkspaceSession>,
    name: &str,
    expected: Option<u64>,
) -> Result<&'a mut WorkspaceSession, RpcError> {
    let key = session_key(sessions, name)?;
    let session = sessions.get_mut(&key).expect("session key was just resolved");
    let expected = expected.ok_or_else(|| {
        RpcError::new(
            "InvalidArgument",
            "cell writes need the sessionId of the open patch session, the integer open_plugin returned",
        )
    })?;
    if expected != session.instance {
        return Err(RpcError::new(
            "SessionChanged",
            format!("{name} was discarded or reopened after this edit was issued; retry it"),
        ));
    }
    Ok(session)
}

pub(crate) fn history_json(session: &WorkspaceSession, name: &str) -> Result<Value, RpcError> {
    let mut status = session.status_json()?;
    if let Some(obj) = status.as_object_mut() {
        obj.insert("plugin".to_string(), json!(name));
        obj.insert("editStamp".to_string(), json!(session.edit_stamp()));
        obj.insert("ok".to_string(), Value::Bool(true));
    }
    Ok(status)
}

pub(crate) fn transact<T>(
    session: &mut WorkspaceSession,
    lib: &RadicleLibrary,
    kind: &str,
    edit: impl FnOnce(&mut PluginHandle) -> Result<(T, bool), RadicleError>,
) -> Result<T, RpcError> {
    let mut refusal = None;
    let mut wrote = false;
    let outcome = session.run_transactional(lib, kind, |plugin| {
        edit(plugin).inspect(|(_, changed)| wrote = *changed).map_err(|err| {
            refusal = Some(rpc_error(kind, &err));
            err.to_string()
        })
    });
    session.cell_patch |= wrote && outcome.is_ok();
    outcome.map_err(|err| match refusal {
        Some(refusal) if !err.message.contains("rollback also failed") => refusal,
        _ => err,
    })
}

pub(crate) fn form_key_text(key: &FormKeyData) -> String {
    format!("{:06X}:{}", key.local_id, key.plugin)
}

pub(crate) fn form_key_value(raw: &str) -> Result<FormKeyData, RpcError> {
    let (local_id, plugin) = parse_form_key(raw)?;
    Ok(FormKeyData { plugin, local_id })
}

pub(crate) fn form_key_arg(args: &[Value], index: usize, label: &str) -> Result<FormKeyData, RpcError> {
    let raw = string_arg(args, index).trim();
    if raw.is_empty() {
        return Err(RpcError::new(
            "InvalidArgument",
            format!("{label} is required as a HEX:Plugin FormKey"),
        ));
    }
    form_key_value(raw)
}

pub(crate) fn link_value(value: &Value, name: &str) -> Result<Option<FormKeyData>, RpcError> {
    match value {
        Value::Null => Ok(None),
        Value::String(text) if !text.trim().is_empty() => form_key_value(text).map(Some),
        _ => Err(RpcError::new(
            "CellPropertyInvalid",
            format!("{name} must be a FormKey string or null"),
        )),
    }
}

pub(crate) fn number_value(value: &Value, name: &str) -> Result<f32, RpcError> {
    value
        .as_f64()
        .map(|n| n as f32)
        .filter(|n| n.is_finite())
        .ok_or_else(|| {
            RpcError::new(
                "CellPropertyInvalid",
                format!("{name} must be a finite number"),
            )
        })
}

pub(crate) fn integer_value(value: &Value, name: &str, min: i64, max: i64) -> Result<i64, RpcError> {
    value
        .as_i64()
        .filter(|n| (min..=max).contains(n))
        .ok_or_else(|| {
            RpcError::new(
                "CellPropertyInvalid",
                format!("{name} must be an integer from {min} to {max}"),
            )
        })
}

pub(crate) fn float_arg(args: &[Value], index: usize, label: &str) -> Result<f32, RpcError> {
    args.get(index)
        .and_then(|v| v.as_f64().or_else(|| v.as_str().and_then(|s| s.trim().parse().ok())))
        .map(|n| n as f32)
        .filter(|n| n.is_finite())
        .ok_or_else(|| {
            RpcError::new(
                "InvalidArgument",
                format!("{label} must be a finite number"),
            )
        })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn form_key_text_round_trips_through_the_parser() {
        let text = format!("{:06X}:{}", 0x1F4, "Patch.esp");
        let key = form_key_value(&text).unwrap();
        assert_eq!(key.plugin, "Patch.esp");
        assert_eq!(key.local_id, 0x1F4);
        assert_eq!(form_key_text(&key), text);
        assert!(form_key_value("nonsense").is_err());
    }

    #[test]
    fn link_and_number_values_reject_bad_shapes() {
        assert_eq!(link_value(&Value::Null, "Water").unwrap(), None);
        assert!(link_value(&json!(5), "Water").is_err());
        assert!(number_value(&json!("x"), "WaterHeight").is_err());
        assert_eq!(integer_value(&json!(7), "Flags", 0, 65535).unwrap(), 7);
        assert!(integer_value(&json!(70000), "Flags", 0, 65535).is_err());
    }

    // Regression: a sessionId sent as "3" or 3.0 was reported as missing.
    #[test]
    fn a_session_id_sent_as_text_or_a_whole_float_is_read() {
        for value in [json!(3), json!(3.0), json!("3"), json!(" 3 ")] {
            assert_eq!(expected_instance(std::slice::from_ref(&value), 0), Some(3), "{value}");
        }
        for value in [json!(3.5), json!(-1), json!("x"), json!(true), Value::Null] {
            assert_eq!(expected_instance(std::slice::from_ref(&value), 0), None, "{value}");
        }
    }

    #[test]
    fn missing_session_names_workspace_open_plugin() {
        let sessions = HashMap::new();
        let err = session_key(&sessions, "Patch.esp").unwrap_err();
        assert_eq!(err.kind, "PluginNotOpen");
        assert_eq!(session_key(&sessions, " ").unwrap_err().kind, "PatchPluginMissing");
    }
}
