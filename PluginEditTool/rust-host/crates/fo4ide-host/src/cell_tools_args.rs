use radicle_ffi::cell_tools::{BatchScope, BatchSelection, CleanupOptions, HeightmapOptions};
use radicle_ffi::cell_writes::BatchAction;
use radicle_ffi::cells::FormKeyData;
use serde_json::{Map, Value};

use crate::cell_session::form_key_value;
use crate::cell_read_target::int_arg;
use crate::rpc::{string_arg, RpcError};

pub(crate) fn key_value(value: Option<&Value>, code: &str, what: &str) -> Result<FormKeyData, RpcError> {
    match value.and_then(Value::as_str) {
        Some(text) => form_key_value(text),
        None => Err(RpcError::new(code, format!("{what} must be a FormKey"))),
    }
}

pub(crate) fn optional_key_value(
    value: Option<&Value>,
    code: &str,
    what: &str,
) -> Result<Option<FormKeyData>, RpcError> {
    match value {
        None | Some(Value::Null) => Ok(None),
        some => key_value(some, code, what).map(Some),
    }
}

pub(crate) fn batch_selection(request: &Map<String, Value>) -> Result<BatchSelection, RpcError> {
    const CODE: &str = "BatchArgumentsInvalid";
    let bad = |message: &str| RpcError::new(CODE, message);
    let scope = match request.get("scope").and_then(Value::as_str) {
        Some("references") => {
            let items = request
                .get("references")
                .and_then(Value::as_array)
                .ok_or_else(|| bad("The references scope needs a references array"))?;
            let keys = items.iter().map(|item| key_value(Some(item), CODE, "references item"));
            BatchScope::References(keys.collect::<Result<_, _>>()?)
        }
        Some("cell") => BatchScope::Cell(key_value(request.get("cell"), CODE, "cell")?),
        Some("loaded") => BatchScope::Loaded,
        Some(_) => return Err(bad("scope must be references, cell or loaded")),
        None => return Err(bad("The batch request needs a scope")),
    };
    let match_base = optional_key_value(request.get("matchBase"), CODE, "matchBase")?;
    if scope == BatchScope::Loaded && match_base.is_none() {
        return Err(bad("Searching every loaded cell needs a base object to match"));
    }
    Ok(BatchSelection { scope, match_base })
}

fn enable_parent(value: &Value) -> Result<Option<(FormKeyData, u8)>, RpcError> {
    const CODE: &str = "BatchArgumentsInvalid";
    if value.is_null() {
        return Ok(None);
    }
    let key = key_value(value.get("parent"), CODE, "enableParent.parent")?;
    let flags = match value.get("flags") {
        None => Some(0),
        Some(flags) => flags.as_u64().and_then(|n| u8::try_from(n).ok()),
    };
    let flags = flags.ok_or_else(|| RpcError::new(CODE, "enableParent flags must be 0-255"))?;
    Ok(Some((key, flags)))
}

pub(crate) fn batch_action(request: &Map<String, Value>) -> Result<BatchAction, RpcError> {
    const CODE: &str = "BatchArgumentsInvalid";
    let bad = |message: &str| RpcError::new(CODE, message);
    let action = request.get("action").and_then(Value::as_object);
    let action = action.ok_or_else(|| bad("The batch request needs an action object"))?;
    let persistent = match action.get("persistent") {
        None => None,
        Some(value) => Some(value.as_bool().ok_or_else(|| bad("persistent must be a boolean"))?),
    };
    let parsed = BatchAction {
        replace_base: action.get("replaceBase").map(|v| key_value(Some(v), CODE, "replaceBase")).transpose()?,
        enable_parent: action.get("enableParent").map(enable_parent).transpose()?,
        layer: action.get("layer").map(|v| optional_key_value(Some(v), CODE, "layer")).transpose()?,
        persistent,
    };
    if parsed == BatchAction::default() {
        return Err(bad("The action needs replaceBase, enableParent, layer or persistent"));
    }
    Ok(parsed)
}

/// `[cell, patch, mode, maxCount, byModel]`, shared by the plan and the apply.
pub(crate) fn cleanup_request(args: &[Value]) -> Result<(String, String, CleanupOptions), RpcError> {
        let cell_id = string_arg(args, 0).trim().to_string();
        let patch = string_arg(args, 1).trim().to_string();
        if cell_id.is_empty() || patch.is_empty() {
            return Err(RpcError::new(
                "CellCleanupArgumentsMissing",
                "a cell cleanup needs a cell and a patch plugin",
            ));
        }
        let excess = match string_arg(args, 2) {
            "dedupe" => false,
            "excess" => true,
            other => {
                let message = format!("mode must be dedupe or excess, not {other}");
                return Err(RpcError::new("CellCleanupModeInvalid", message));
            }
        };
        let max_count = int_arg(args, 3)?;
        if max_count.is_some_and(|n| n < 0) || (excess && max_count.is_none()) {
            return Err(RpcError::new(
                "CellCleanupArgumentsInvalid",
                "maxCount must be 0 or more, and excess mode requires it",
            ));
        }
        let options = CleanupOptions {
            excess,
            max_count: max_count.map(|n| n as usize),
            by_model: args.get(4).and_then(Value::as_bool).unwrap_or(false),
        };
    Ok((cell_id, patch, options))
}

/// A missing or non-numeric axis leaves the size to Radicle's default.
pub(crate) fn size_triple(value: Option<&Value>) -> Option<[f32; 3]> {
    let axis = |name: &str| {
        let number = value?.get(name)?.as_f64()? as f32;
        number.is_finite().then_some(number)
    };
    Some([axis("x")?, axis("y")?, axis("z")?])
}

fn options_object(value: Option<&Value>) -> Result<Map<String, Value>, RpcError> {
    let bad = || RpcError::new("HeightmapOptionsInvalid", "options must be a JSON object");
    let parsed = match value {
        Some(Value::String(text)) if text.is_empty() => Value::Null,
        Some(Value::String(text)) => serde_json::from_str(text).map_err(|_| bad())?,
        other => other.cloned().unwrap_or(Value::Null),
    };
    match parsed {
        Value::Null => Ok(Map::new()),
        Value::Object(map) => Ok(map),
        _ => Err(bad()),
    }
}

pub(crate) fn heightmap_options(value: Option<&Value>) -> Result<HeightmapOptions, RpcError> {
    let map = options_object(value)?;
    let bad = |message: String| RpcError::new("HeightmapOptionsInvalid", message);
    let given = |name: &str| map.get(name).filter(|v| !v.is_null());
    let grid = |name: &str| match given(name) {
        None => Ok(None),
        Some(v) => v
            .as_i64()
            .filter(|n| (-1_000_000..=1_000_000).contains(n))
            .map(|n| Some(n as i32))
            .ok_or_else(|| bad(format!("{name} must be an integer cell coordinate"))),
    };
    let number = |name: &str| match given(name) {
        None => Ok(None),
        Some(v) => v
            .as_f64()
            .filter(|n| n.is_finite() && n.abs() <= 1.0e9)
            .map(|n| Some(n as f32))
            .ok_or_else(|| bad(format!("{name} must be a number"))),
    };
    let format = match given("format").map(|v| v.as_str().map(str::to_ascii_lowercase)) {
        None => 0,
        Some(Some(text)) if text == "raw" || text == "r16" => 1,
        Some(Some(text)) if text == "png" => 2,
        Some(_) => return Err(bad("format must be \"png\" or \"raw\"".to_string())),
    };
    let raw_width = match grid("rawWidth")? {
        Some(width) if width <= 0 => return Err(bad("rawWidth must be positive".to_string())),
        width => width.unwrap_or(0) as u32,
    };
    let scale = number("scale")?;
    if scale.is_some_and(|s| s <= 0.0) {
        return Err(bad("scale must be greater than 0".to_string()));
    }
    Ok(HeightmapOptions {
        min_x: grid("minX")?,
        min_y: grid("minY")?,
        max_x: grid("maxX")?,
        max_y: grid("maxY")?,
        offset: number("offset")?,
        scale,
        format,
        raw_width,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn selection(request: Value) -> Result<BatchSelection, RpcError> {
        batch_selection(request.as_object().expect("object"))
    }

    #[test]
    fn a_loaded_batch_search_needs_a_base() {
        let err = selection(json!({ "scope": "loaded" })).unwrap_err();
        assert_eq!(err.kind, "BatchArgumentsInvalid");
        let found = selection(json!({ "scope": "loaded", "matchBase": "000801:A.esm" })).unwrap();
        assert_eq!(found.match_base.map(|k| k.local_id), Some(0x801));
    }

    #[test]
    fn heightmap_options_are_checked_before_export() {
        for bad in [json!({ "scale": 0 }), json!({ "minX": 1.5 }), json!({ "format": "tif" }), json!([1])] {
            let err = heightmap_options(Some(&bad)).unwrap_err();
            assert_eq!(err.kind, "HeightmapOptionsInvalid", "{bad}");
        }
        let options = heightmap_options(Some(&json!({ "format": "R16", "minX": -2, "rawWidth": 65 }))).unwrap();
        assert_eq!((options.format, options.min_x, options.raw_width), (1, Some(-2), 65));
        assert_eq!(heightmap_options(None).unwrap(), HeightmapOptions::default());
    }
}
