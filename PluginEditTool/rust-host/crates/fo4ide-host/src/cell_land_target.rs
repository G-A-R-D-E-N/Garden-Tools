use std::mem::discriminant;

use radicle_ffi::cell_land::{LandPaintInput, LandPaintLayerInput};
use radicle_ffi::cell_read::{LandHeightsData, LandPaintData};
use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Map, Value};

use crate::cell_edit_args::{array_arg, object_arg};
use crate::cell_edit_target::merge;
use crate::cell_session::{bound_session, expected_instance, form_key_arg, form_key_text, form_key_value, ShownLand};
use crate::cell_target::CellTarget;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_session::next_session_instance;

fn invalid(message: &str) -> RpcError {
    RpcError::new("CellLandInvalid", message.to_string())
}

fn byte(value: Option<&Value>, what: &str) -> Result<u8, RpcError> {
    value
        .and_then(Value::as_u64)
        .and_then(|number| u8::try_from(number).ok())
        .ok_or_else(|| invalid(&format!("{what} must be a whole number from 0 to 255")))
}

fn float(value: &Value, what: &str) -> Result<f32, RpcError> {
    value
        .as_f64()
        .map(|number| number as f32)
        .filter(|number| number.is_finite())
        .ok_or_else(|| invalid(&format!("{what} must be a finite number")))
}

fn list<'a>(value: &'a Value, what: &str) -> Result<&'a Vec<Value>, RpcError> {
    value.as_array().ok_or_else(|| invalid(&format!("{what} must be an array")))
}

fn layer(value: &Value) -> Result<LandPaintLayerInput, RpcError> {
    let base = value
        .get("base")
        .and_then(Value::as_bool)
        .ok_or_else(|| invalid("a layer needs base true or false"))?;
    let index = value
        .get("layer")
        .and_then(Value::as_u64)
        .and_then(|number| u16::try_from(number).ok())
        .ok_or_else(|| invalid("a layer needs a layer number"))?;
    let texture = match value.get("texture") {
        Some(Value::Null) => None,
        Some(Value::String(key)) => Some(form_key_value(key)?),
        _ => return Err(invalid("a layer needs a texture FormKey or null")),
    };
    let alpha = match value.get("alpha") {
        None | Some(Value::Null) => Vec::new(),
        Some(values) => list(values, "alpha")?.iter().map(|item| float(item, "alpha")).collect::<Result<_, _>>()?,
    };
    Ok(LandPaintLayerInput { base, quadrant: byte(value.get("quadrant"), "quadrant")?, layer: index, texture, alpha })
}

fn parse_paint(paint: &Map<String, Value>) -> Result<LandPaintInput, RpcError> {
    let given = |key: &str| paint.get(key).filter(|value| !value.is_null());
    let colors = match given("colors") {
        Some(values) => Some(
            list(values, "colors")?.iter().map(|item| byte(Some(item), "colors")).collect::<Result<_, _>>()?,
        ),
        None => None,
    };
    let layers = match given("layers") {
        Some(values) => Some(list(values, "layers")?.iter().map(layer).collect::<Result<_, _>>()?),
        None => None,
    };
    Ok(LandPaintInput { colors, layers })
}

impl CellTarget {
    /// LAND as held by the last-written open patch that overrides it, so a second save starts from the first.
    pub(crate) fn patch_land(
        &self,
        env: &EnvHandle,
        cell: &FormKeyData,
    ) -> Result<Option<(String, LandHeightsData, LandPaintData)>, RpcError> {
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let mut edited: Vec<_> = sessions.values().filter(|session| session.land_edited > 0).collect();
        edited.sort_by_key(|session| std::cmp::Reverse(session.land_edited));
        for session in edited {
            let land = session
                .plugin
                .cell_land(env, cell)
                .map_err(|e| RpcError::new("CellLandReadFailed", e.to_string()))?;
            if let Some((heights, paint)) = land {
                return Ok(Some((session.plugin_filename().to_string(), heights, paint)));
            }
        }
        Ok(None)
    }

    pub(crate) fn show_land(&self, cell: &FormKeyData, land: ShownLand) {
        let key = (form_key_text(cell), discriminant(&land));
        self.shown_land.lock().expect("shown land lock poisoned").insert(key, land);
    }

    fn was_shown(&self, cell: &FormKeyData, land: &ShownLand) -> bool {
        let key = (form_key_text(cell), discriminant(land));
        self.shown_land.lock().expect("shown land lock poisoned").get(&key) == Some(land)
    }

    /// Writes LAND unless the patch holds a part no read showed; only reads record, so a failed save cannot vouch for itself.
    fn write_land(
        &self,
        patch: &str,
        expected: Option<u64>,
        cell: &FormKeyData,
        part: impl Fn(&LandHeightsData, &LandPaintData) -> ShownLand,
        edit: impl FnOnce(&mut PluginHandle, &EnvHandle) -> Result<(), RadicleError>,
    ) -> Result<Value, RpcError> {
        let (written, history) = self.mutate(patch, expected, "CellLandWriteFailed", |plugin, env| {
            let read = |plugin: &PluginHandle| {
                plugin.cell_land(env, cell).map(|land| land.map(|(heights, paint)| part(&heights, &paint)))
            };
            if read(plugin)?.is_some_and(|own| !self.was_shown(cell, &own)) {
                return Ok((false, false));
            }
            edit(plugin, env)?;
            Ok((true, true))
        })?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        bound_session(&mut sessions, patch, expected)?.land_edited = next_session_instance();
        if !written {
            return Err(RpcError::new(
                "CellLandStale",
                "this patch already has its own terrain for this cell; reload the cell and apply the change again",
            ));
        }
        Ok(merge(history, json!({"formKey": form_key_text(cell)})))
    }

    pub(crate) fn set_cell_land(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = form_key_arg(args, 0, "cellFormKey")?;
        let patch = string_arg(args, 1);
        let heights = array_arg(args, 2, "heights")?
            .iter()
            .map(|item| float(item, "height"))
            .collect::<Result<Vec<_>, _>>()?;
        self.write_land(
            patch,
            expected_instance(args, 3),
            &cell,
            |land, _| ShownLand::heights(land),
            |plugin, env| plugin.set_cell_land_heights(env, &cell, &heights),
        )
    }

    pub(crate) fn set_cell_land_paint(&self, args: &[Value]) -> Result<Value, RpcError> {
        let cell = form_key_arg(args, 0, "cellFormKey")?;
        let patch = string_arg(args, 1);
        let paint = parse_paint(&object_arg(args, 2, "paint")?)?;
        self.write_land(
            patch,
            expected_instance(args, 3),
            &cell,
            |_, land| ShownLand::paint(land),
            |plugin, env| plugin.set_cell_land_paint(env, &cell, &paint),
        )
    }
}

#[cfg(test)]
pub(crate) mod tests {
    use std::path::Path;
    use std::sync::{Arc, RwLock};

    use tempfile::tempdir;

    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_session::SessionStore;
    use crate::workspace_target::WorkspaceTarget;

    pub(crate) fn sub(kind: &str, data: &[u8]) -> Vec<u8> {
        [kind.as_bytes(), &(data.len() as u16).to_le_bytes(), data].concat()
    }

    pub(crate) fn record(kind: &str, id: u32, flags: u32, data: &[u8]) -> Vec<u8> {
        let size = (data.len() as u32).to_le_bytes();
        [kind.as_bytes(), &size, &flags.to_le_bytes(), &id.to_le_bytes(), &[0; 8], data].concat()
    }

    pub(crate) fn group(label: u32, kind: i32, data: &[u8]) -> Vec<u8> {
        let label = if kind == 0 && label == 0 { *b"WRLD" } else { label.to_le_bytes() };
        let size = (data.len() as u32 + 24).to_le_bytes();
        [&b"GRUP"[..], &size, &label, &kind.to_le_bytes(), &[0; 8], data].concat()
    }

    /// One exterior cell 000802 whose LAND is flat at height 80.
    fn flat_master() -> Vec<u8> {
        let header = [&1.0f32.to_le_bytes()[..], &0u32.to_le_bytes(), &0x900u32.to_le_bytes()].concat();
        let mut vhgt = 10.0f32.to_le_bytes().to_vec();
        vhgt.resize(4 + 33 * 33 + 3, 0);
        let land = record("LAND", 0x812, 0, &sub("VHGT", &vhgt));
        let cell = record("CELL", 0x802, 0, &sub("XCLC", &[0; 12]));
        let cell = [cell, group(0x802, 6, &group(0x802, 9, &land))].concat();
        let world = record("WRLD", 0x800, 0, &sub("EDID", b"TestWorld\0"));
        let world = [world, group(0x800, 1, &group(0, 4, &group(0, 5, &cell)))].concat();
        [record("TES4", 0, 1, &sub("HEDR", &header)), group(0, 0, &world)].concat()
    }

    #[test]
    fn a_patch_with_unshown_terrain_is_not_overwritten() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        let master = data.join("Base.esm");
        std::fs::write(&master, flat_master()).unwrap();
        runtime.env_state.write().unwrap().env = Some(lib.load_env(&[&master]).unwrap());
        let mut cfg = Settings::default();
        cfg.data_folder = data.to_string_lossy().into_owned();
        let output = dir.path().join("Output");
        std::fs::create_dir_all(&output).unwrap();
        cfg.output_folder = output.to_string_lossy().into_owned();
        let sessions = Arc::new(SessionStore::default());
        let cells = CellTarget::with_sessions(runtime.clone(), sessions.clone());
        let files = WorkspaceTarget::with_sessions(runtime, Arc::new(RwLock::new(cfg)), sessions);
        let path = output.join("Patch.esp");
        let full = json!(path.to_string_lossy());
        let cell = json!("000802:Base.esm");
        let open = || files.invoke("OpenPlugin", &[full.clone()]).unwrap()["sessionId"].clone();
        let write = |height: f32, session: &Value| {
            let args = [cell.clone(), json!("Patch.esp"), json!(vec![height; 33 * 33]), session.clone()];
            cells.invoke("SetCellLand", &args)
        };
        let shown = || cells.invoke("GetCellLand", &[cell.clone()]).unwrap()["heights"][0].as_f64();
        files.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
        write(96.0, &open()).unwrap();
        files.invoke("SavePlugin", &[json!("Patch.esp")]).unwrap();
        files.invoke("DiscardPlugin", &[full.clone()]).unwrap();
        let saved = std::fs::read(&path).unwrap();

        let session = open();
        assert_eq!(shown(), Some(80.0));
        let other_edit = [cell.clone(), json!("Patch.esp"), json!({"Flags": 2}), session.clone()];
        cells.invoke("SetCellProperties", &other_edit).unwrap();
        assert_eq!(write(88.0, &session).unwrap_err().kind, "CellLandStale");
        assert_eq!(write(88.0, &session).unwrap_err().kind, "CellLandStale");
        assert_eq!(shown(), Some(96.0));
        assert_eq!(cells.invoke("GetCellLand", &[cell.clone()]).unwrap()["source"], "Patch.esp");
        assert_eq!(std::fs::read(&path).unwrap(), saved);
        write(88.0, &session).unwrap();
        assert_eq!(shown(), Some(88.0));
        write(72.0, &session).unwrap();
        assert_eq!(write(64.0, &session).unwrap_err().kind, "CellLandStale");
    }

    fn paint(value: Value) -> Result<LandPaintInput, RpcError> {
        parse_paint(value.as_object().expect("object"))
    }

    #[test]
    fn parses_paint_and_keeps_missing_parts_unchanged() {
        let parsed = paint(json!({"layers": [{"base": true, "quadrant": 1, "layer": 0, "texture": null}]}))
            .expect("valid paint");
        assert_eq!(parsed.colors, None);
        let layer = &parsed.layers.expect("layers")[0];
        assert!(layer.base && layer.texture.is_none() && layer.alpha.is_empty());
        assert_eq!(paint(json!({"colors": [0, 255]})).expect("colors").colors, Some(vec![0, 255]));
    }

    #[test]
    fn refuses_out_of_range_paint_values() {
        assert!(paint(json!({"colors": [256]})).is_err());
        assert!(paint(json!({"layers": [{"base": true, "quadrant": 1, "layer": 0}]})).is_err());
    }
}
