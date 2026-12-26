use std::path::{Path, PathBuf};

use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{RadicleError, RadicleStatus};
use serde_json::{json, Value};

use crate::cell_target::CellTarget;
use crate::plugin_save_guard::{direct_saves_allowed, refuse_game_data_write};
use crate::rpc::{string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_records::{format_key, OpResult};
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

struct ExteriorCell {
    world: String,
    x: i32,
    y: i32,
}

fn exterior_request(payload: &Value) -> Option<Result<ExteriorCell, RpcError>> {
    let object = match payload {
        Value::String(text) => serde_json::from_str::<Value>(text).ok()?,
        other => other.clone(),
    };
    if !["worldspace", "x", "y"].iter().any(|key| object.get(*key).is_some()) {
        return None;
    }
    let coordinate = |key: &str| {
        object
            .get(key)
            .and_then(Value::as_i64)
            .and_then(|v| i32::try_from(v).ok())
    };
    let world = object
        .get("worldspace")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|w| !w.is_empty());
    Some(match (world, coordinate("x"), coordinate("y")) {
        (Some(world), Some(x), Some(y)) => Ok(ExteriorCell {
            world: world.to_string(),
            x,
            y,
        }),
        _ => Err(RpcError::new(
            "InvalidArgument",
            "An exterior CELL needs a worldspace FormKey and integer x and y",
        )),
    })
}

pub(crate) fn is_plugin_file_name(name: &str) -> bool {
    !name.contains(['/', '\\', ':'])
        && Path::new(name).extension().and_then(|e| e.to_str()).is_some_and(|e| {
            ["esp", "esm", "esl"]
                .iter()
                .any(|known| e.eq_ignore_ascii_case(known))
        })
}

/// The configured folder, else one in the MO2 mods folder. A loaded Data folder has no default.
// Constraint: reads env_state, so never call it while holding env_state.
pub(crate) fn new_plugin_folder(runtime: &RadicleRuntime, cfg: &Settings) -> Option<PathBuf> {
    let configured = cfg.new_plugin_folder.trim();
    if !configured.is_empty() {
        return Some(PathBuf::from(configured));
    }
    let instance = {
        let env = runtime.env_state.read().expect("env_state lock poisoned");
        if !env.instance_path.trim().is_empty() {
            env.instance_path.clone()
        } else if env.data_folder.trim().is_empty() {
            cfg.mo2_instance_path.clone()
        } else {
            return None;
        }
    };
    if instance.trim().is_empty() {
        return None;
    }
    let fields = runtime.library.as_ref()?.mo2_instance_read(Path::new(instance.trim())).ok()?;
    let mods = fields.get(4).map(|dir| dir.trim()).filter(|dir| !dir.is_empty())?;
    Some(Path::new(mods).join("FO4IDE New Plugins"))
}

fn no_plugin_folder() -> RpcError {
    let message = if direct_saves_allowed() {
        "Set a New Plugin Folder in Settings"
    } else {
        "Set a New Plugin Folder outside the game Data folder in Settings"
    };
    RpcError::new("NoPluginFolder", message)
}

impl WorkspaceTarget {
    pub(crate) fn new_plugin_folder(&self) -> Option<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        new_plugin_folder(&self.runtime, &cfg)
    }

    pub(crate) fn create_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let name = string_arg(args, 0).trim();
        if !is_plugin_file_name(name) {
            return Err(RpcError::new(
                "InvalidArgument",
                "Plugin name must be a file name ending in .esp, .esm or .esl",
            ));
        }
        let folder = self.new_plugin_folder();
        let open = {
            let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            sessions
                .values()
                .find(|s| Self::plugin_filename(&s.canonical_path).eq_ignore_ascii_case(name))
                .map(|s| s.canonical_path.clone())
        };
        let loaded = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            guard.plugins.iter().any(|p| p.filename.eq_ignore_ascii_case(name))
        };
        if let Some(path) = open {
            let canonical = |p: &Path| std::fs::canonicalize(p).ok();
            let in_patch_folder = folder
                .as_deref()
                .and_then(canonical)
                .is_some_and(|dir| path.parent().and_then(canonical) == Some(dir));
            let note = if !loaded && in_patch_folder {
                self.add_to_loaded_env(&path)
            } else {
                String::new()
            };
            return Ok(Value::String(format!("{name} is already open in this session{note}")));
        }
        if loaded {
            return Err(RpcError::new(
                "PluginAlreadyLoaded",
                format!("A plugin named {name} is already in the load order"),
            ));
        }
        let official = self
            .require_library()?
            .is_official_plugin_name(name)
            .map_err(|e| RpcError::new("CreatePluginFailed", e.to_string()))?;
        if official {
            return Err(RpcError::new(
                "PluginReadOnly",
                format!("Refusing to create an official game plugin: {name}"),
            ));
        }
        let folder = folder.ok_or_else(no_plugin_folder)?;
        let file = folder.join(name);
        // A patch saved in an earlier run is on disk but not loaded: open it, never recreate it.
        let existed = file.exists();
        let path = [Value::String(file.to_string_lossy().into_owned())];
        if !existed {
            refuse_game_data_write(&file, &self.game_data_dirs()).map_err(|_| no_plugin_folder())?;
            std::fs::create_dir_all(&folder).map_err(|e| {
                RpcError::new("CreatePluginFailed", format!("Could not create {}: {e}", folder.display()))
            })?;
            self.create_empty_plugin(&path)?;
        }
        self.open_plugin(&path)?;
        let note = self.add_to_loaded_env(&file);
        let done = if existed { "Opened the existing" } else { "Created" };
        Ok(Value::String(format!("{done} {name} in {}{note}", folder.display())))
    }

    fn add_to_loaded_env(&self, file: &Path) -> String {
        let Some(warning) = self.refresh_loaded_env(Some(file)).1 else {
            return String::new();
        };
        tracing::warn!(%warning, "patch plugin could not be added to the loaded environment");
        format!(" (warning: not added to the loaded environment: {warning})")
    }

    pub(crate) fn exterior_cell_op(&self, plugin_arg: &str, payload: &Value, editor_id: &str) -> OpResult {
        exterior_request(payload).map(|request| {
            request.and_then(|cell| self.create_exterior_cell(plugin_arg, &cell, editor_id))
        })
    }

    /// The worldspace version to copy: the highest one the target already loads after, so no later master is added.
    fn free_exterior_site(&self, world: &FormKeyData, x: i32, y: i32, limit: usize) -> Result<Option<String>, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before creating an exterior CELL",
            ));
        };
        match env.find_exterior_cell(&world.plugin, world.local_id, x, y) {
            Ok(_) => {
                return Err(RpcError::new(
                    "CellGridOccupied",
                    format!("An exterior CELL already exists at ({x}, {y})"),
                ))
            }
            Err(RadicleError::Api { status: RadicleStatus::NotFound, .. }) => {}
            Err(err) => return Err(RpcError::new("RecordCreateFailed", err.to_string())),
        }
        Ok(env
            .record_versions(&world.plugin, world.local_id)
            .ok()
            .and_then(|versions| versions.into_iter().map(|v| v.plugin_index).filter(|i| *i <= limit).max())
            .and_then(|index| guard.plugins.get(index))
            .map(|info| info.filename.clone()))
    }

    fn create_exterior_cell(
        &self,
        plugin_arg: &str,
        request: &ExteriorCell,
        editor_id: &str,
    ) -> Result<Value, RpcError> {
        let (local_id, owner) = parse_form_key(&request.world)?;
        let world = FormKeyData { plugin: owner, local_id };
        let target_path = self.resolve_plugin_path(plugin_arg)?;
        let target_file = Self::plugin_filename(&target_path);
        let winner = self.free_exterior_site(&world, request.x, request.y, self.load_index(plugin_arg))?;
        let present = self
            .read_source_plugin(plugin_arg)?
            .collect_form_keys()
            .map_err(|e| RpcError::new("RecordCreateFailed", e.to_string()))?
            .iter()
            .any(|key| {
                matches!(parse_form_key(key), Ok((id, owner))
                    if id == world.local_id && owner.eq_ignore_ascii_case(&world.plugin))
            });
        // Constraint: read before the edit locks the sessions, and only when the target lacks the worldspace.
        let source = (!present).then(|| {
            winner
                .ok_or_else(|| {
                    let message = format!("No plugin loading before {target_file} has worldspace {}", request.world);
                    RpcError::new("WorldNotFound", message)
                })
                .and_then(|name| self.read_copy_source(&name, &target_path))
        });
        let (key, mut status) =
            self.edit_cell_plugin_at(&target_path, "RecordCreateFailed", |plugin| {
                if let Some(source) = source {
                    let source = source.map_err(|e| {
                        format!(
                            "{target_file} has no override of worldspace {} and one cannot be copied: {}",
                            request.world, e.message
                        )
                    })?;
                    plugin
                        .copy_record(&source, false, &world.plugin, world.local_id, false)
                        .map_err(|e| e.to_string())?;
                }
                let key = plugin
                    .create_exterior_cell(&world, request.x, request.y, editor_id)
                    .map_err(|e| e.to_string())?;
                Ok((key, true))
            })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), format_key(&key.plugin, key.local_id));
            obj.insert("signature".to_string(), Value::String("CELL".to_string()));
        }
        Ok(status)
    }
}

impl CellTarget {
    // Constraint: locks sessions, so callers must not already hold that lock.
    pub(crate) fn unsaved_cell_properties(&self, id: &str) -> Option<Value> {
        let (local_id, plugin) = parse_form_key(id).ok()?;
        let key = FormKeyData { plugin, local_id };
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let (x, y) = sessions
            .values()
            .find_map(|session| session.plugin.cell_grid(&key).ok().flatten())?;
        Some(json!({
            "cellFormKey": id,
            "cellEditorId": "",
            "descriptors": [],
            "values": {},
            "gridX": x,
            "gridY": y,
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use std::sync::{Arc, RwLock};

    fn target(output: &Path) -> WorkspaceTarget {
        let settings = Settings {
            output_folder: output.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
    }

    #[test]
    fn exterior_cell_payload_is_recognised_and_checked() {
        assert!(exterior_request(&json!({"editorId": "Plain"})).is_none());
        assert!(exterior_request(&Value::Null).is_none());
        let good = exterior_request(&json!({"worldspace": "00003C:Fallout4.esm", "x": -3, "y": 7}))
            .unwrap()
            .unwrap();
        assert_eq!((good.world.as_str(), good.x, good.y), ("00003C:Fallout4.esm", -3, 7));
        for bad in [
            json!({"worldspace": "00003C:Fallout4.esm", "x": 1}),
            json!({"x": 1, "y": 2}),
            json!({"worldspace": "00003C:Fallout4.esm", "x": 1.5, "y": 2}),
        ] {
            assert_eq!(exterior_request(&bad).unwrap().err().unwrap().kind, "InvalidArgument");
        }
    }

    #[test]
    fn exterior_cell_is_refused_before_anything_is_created() {
        let dir = tempfile::tempdir().unwrap();
        let ws = target(dir.path());
        let patch = json!(dir.path().join("Patch.esp").to_string_lossy());
        let create = |payload: Value| {
            ws.invoke("CreateRecord", &[patch.clone(), json!("CELL"), payload])
                .unwrap_err()
                .kind
        };
        assert_eq!(create(json!({"worldspace": "00003C:Fallout4.esm"})), "InvalidArgument");
        assert_eq!(
            create(json!({"worldspace": "00003C:Fallout4.esm", "x": 0, "y": 0})),
            "EnvironmentNotLoaded"
        );
        assert!(ws.sessions.lock().unwrap().is_empty());
    }

    #[test]
    fn under_mo2_new_plugins_default_to_the_mods_folder_and_never_to_data() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let (instance, game, mods) = (dir.path().join("inst"), dir.path().join("Game"), dir.path().join("mods"));
        std::fs::create_dir_all(&instance).unwrap();
        std::fs::create_dir_all(game.join("Data")).unwrap();
        std::fs::create_dir_all(&mods).unwrap();
        let slashed = |path: &Path| path.to_string_lossy().replace('\\', "/");
        let ini = format!("gamePath={}\nmod_directory={}\n", slashed(&game), slashed(&mods));
        std::fs::write(instance.join("ModOrganizer.ini"), ini).unwrap();
        let mut cfg = Settings::default();
        cfg.mo2_instance_path = instance.to_string_lossy().into_owned();
        let ws = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
        let folder = mods.join("FO4IDE New Plugins");
        assert_eq!(ws.new_plugin_folder().map(|f| slashed(&f)), Some(slashed(&folder)));
        ws.invoke("CreatePlugin", &[json!("Patch.esp")]).unwrap();
        assert!(folder.join("Patch.esp").is_file());
        assert!(!game.join("Data").join("Patch.esp").exists());
    }

    #[test]
    fn create_plugin_takes_only_plugin_file_names() {
        let dir = tempfile::tempdir().unwrap();
        let ws = target(dir.path());
        for bad in ["", "notes.txt", "../Escape.esp", "sub/Mod.esp", "C:\\Mods\\Mod.esp"] {
            let err = ws.invoke("CreatePlugin", &[json!(bad)]).unwrap_err();
            assert_eq!(err.kind, "InvalidArgument", "{bad}");
        }
        let err = ws.invoke("CreatePlugin", &[json!("NewMod.esl")]).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
    }
}
