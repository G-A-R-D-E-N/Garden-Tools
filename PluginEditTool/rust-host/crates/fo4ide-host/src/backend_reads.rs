use std::path::Path;

use serde_json::{json, Value};

use crate::backend_target::{wrap, BackendTarget};
use crate::plugin_save_guard::refuse_game_data_write;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_plugin_ops::string_list_arg;
use crate::workspace_session::{canonicalize_workspace_path, parse_form_key};

const RECORD_NAMES: &[(&str, &str)] = &[
    ("AACT", "Action"),
    ("ACHR", "Placed NPC"),
    ("ACTI", "Activator"),
    ("ADDN", "Addon Node"),
    ("ALCH", "Ingestible"),
    ("AMMO", "Ammo"),
    ("ANIO", "Animated Object"),
    ("AORU", "Attraction Rule"),
    ("ARMA", "Armor Addon"),
    ("ARMO", "Armor"),
    ("ARTO", "Art Object"),
    ("ASPC", "Acoustic Space"),
    ("ASTP", "Association Type"),
    ("AVIF", "Actor Value Information"),
    ("BNDS", "Bendable Spline"),
    ("BOOK", "Book"),
    ("BPTD", "Body Part Data"),
    ("CAMS", "Camera Shot"),
    ("CELL", "Cell"),
    ("CLAS", "Class"),
    ("CLFM", "Color"),
    ("CLMT", "Climate"),
    ("CMPO", "Component"),
    ("COBJ", "Constructible Object"),
    ("COLL", "Collision Layer"),
    ("CONT", "Container"),
    ("CPTH", "Camera Path"),
    ("CSTY", "Combat Style"),
    ("DEBR", "Debris"),
    ("DIAL", "Dialog Topic"),
    ("DLBR", "Dialog Branch"),
    ("DLVW", "Dialog View"),
    ("DMGT", "Damage Type"),
    ("DOBJ", "Default Object Manager"),
    ("DOOR", "Door"),
    ("ECZN", "Encounter Zone"),
    ("EFSH", "Effect Shader"),
    ("ENCH", "Object Effect"),
    ("EQUP", "Equip Type"),
    ("EXPL", "Explosion"),
    ("FACT", "Faction"),
    ("FLOR", "Flora"),
    ("FLST", "FormID List"),
    ("FSTP", "Footstep"),
    ("FSTS", "Footstep Set"),
    ("FURN", "Furniture"),
    ("GLOB", "Global"),
    ("GMST", "Game Setting"),
    ("GRAS", "Grass"),
    ("HAZD", "Hazard"),
    ("HDPT", "Head Part"),
    ("IDLE", "Idle Animation"),
    ("IDLM", "Idle Marker"),
    ("IMAD", "Image Space Adapter"),
    ("IMGS", "Image Space"),
    ("INFO", "Dialog Info"),
    ("INGR", "Ingredient"),
    ("INNR", "Instance Naming Rules"),
    ("IPCT", "Impact"),
    ("IPDS", "Impact Data Set"),
    ("KEYM", "Key"),
    ("KYWD", "Keyword"),
    ("LAND", "Landscape"),
    ("LCRT", "Location Reference Type"),
    ("LCTN", "Location"),
    ("LENS", "Lens Flare"),
    ("LGTM", "Lighting Template"),
    ("LIGH", "Light"),
    ("LSCR", "Load Screen"),
    ("LTEX", "Landscape Texture"),
    ("LVLI", "Leveled Item"),
    ("LVLN", "Leveled NPC"),
    ("LVSP", "Leveled Spell"),
    ("MATO", "Material Object"),
    ("MATT", "Material Type"),
    ("MESG", "Message"),
    ("MGEF", "Magic Effect"),
    ("MISC", "Misc Item"),
    ("MOVT", "Movement Type"),
    ("MSTT", "Moveable Static"),
    ("MSWP", "Material Swap"),
    ("MUSC", "Music Type"),
    ("MUST", "Music Track"),
    ("NAVI", "Navigation Mesh Info Map"),
    ("NAVM", "Navigation Mesh"),
    ("NOTE", "Holotape"),
    ("NPC_", "NPC"),
    ("OMOD", "Object Modification"),
    ("OTFT", "Outfit"),
    ("PACK", "Package"),
    ("PARW", "Placed Arrow"),
    ("PBAR", "Placed Barrier"),
    ("PBEA", "Placed Beam"),
    ("PCON", "Placed Cone"),
    ("PERK", "Perk"),
    ("PFLA", "Placed Flame"),
    ("PGRD", "Path Grid"),
    ("PGRE", "Placed Projectile"),
    ("PHZD", "Placed Hazard"),
    ("PKIN", "Pack-In"),
    ("PMIS", "Placed Missile"),
    ("PROJ", "Projectile"),
    ("QUST", "Quest"),
    ("RACE", "Race"),
    ("REFR", "Placed Object"),
    ("REGN", "Region"),
    ("RELA", "Relationship"),
    ("REVB", "Reverb Parameters"),
    ("RFCT", "Visual Effect"),
    ("RFGP", "Reference Group"),
    ("SCEN", "Scene"),
    ("SCOL", "Static Collection"),
    ("SCRL", "Scroll"),
    ("SHOU", "Shout"),
    ("SMBN", "Story Manager Branch Node"),
    ("SMEN", "Story Manager Event Node"),
    ("SMQN", "Story Manager Quest Node"),
    ("SNCT", "Sound Category"),
    ("SNDR", "Sound Descriptor"),
    ("SOPM", "Sound Output Model"),
    ("SOUN", "Sound Marker"),
    ("SPEL", "Spell"),
    ("SPGD", "Shader Particle Geometry"),
    ("STAT", "Static"),
    ("TACT", "Talking Activator"),
    ("TERM", "Terminal"),
    ("TREE", "Tree"),
    ("TXST", "Texture Set"),
    ("VTYP", "Voice Type"),
    ("WATR", "Water"),
    ("WEAP", "Weapon"),
    ("WRLD", "Worldspace"),
    ("WTHR", "Weather"),
];

pub(crate) fn friendly_record_name(sig: &str) -> &'static str {
    RECORD_NAMES
        .binary_search_by_key(&sig, |(k, _)| k)
        .map(|i| RECORD_NAMES[i].1)
        .unwrap_or("Record")
}

pub(crate) fn plugin_kind_label(kind: radicle_ffi::RadiclePluginKind, master_flag: bool) -> &'static str {
    if kind == radicle_ffi::RadiclePluginKind::Light {
        "light"
    } else if master_flag {
        "master"
    } else {
        "plugin"
    }
}

impl BackendTarget {
    pub(crate) fn invoke_read(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "GetEditablePlugins" => self.get_editable_plugins(),
            "ResolveFormKeyLabels" => self.resolve_form_key_labels(args),
            "ComparePluginTo" => self.compare_plugin_to(args),
            "FindText" => self.find_text(args),
            "CancelFindText" => self.cancel_find_text(args),
            "GenerateLip" => self.generate_lip(args),
            _ => return self.dialogue_call(method, args),
        })
    }

    fn get_editable_plugins(&self) -> Result<Value, RpcError> {
        let lib = self.workspace.require_library()?;
        let data_dirs = self.workspace.game_data_dirs();
        let candidates: Vec<(String, String)> = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            guard
                .plugins
                .iter()
                .map(|info| (info.filename.clone(), info.path.clone()))
                .collect()
        };
        let mut names = Vec::new();
        for (filename, path) in candidates {
            let official = lib
                .is_official_plugin_name(&filename)
                .map_err(|e| RpcError::new("GetEditablePluginsFailed", e.to_string()))?;
            let writable = !official && refuse_game_data_write(Path::new(&path), &data_dirs).is_ok();
            if writable && self.workspace.validate_path_in_roots(&path).is_ok() {
                names.push(Value::String(filename));
            }
        }
        Ok(wrap(names))
    }

    fn resolve_form_key_labels(&self, args: &[Value]) -> Result<Value, RpcError> {
        let tokens = string_list_arg(args, 0);
        self.with_env(|_, env| {
            let mut labels = serde_json::Map::new();
            for token in tokens {
                let label = parse_form_key(&token)
                    .ok()
                    .and_then(|(local_id, owner)| env.winner_info(&owner, local_id).ok())
                    .and_then(|info| info.editor_id)
                    .filter(|editor_id| !editor_id.is_empty())
                    .map_or_else(|| token.clone(), |editor_id| format!("{editor_id} [{token}]"));
                labels.insert(token, Value::String(label));
            }
            Ok(Value::String(Value::Object(labels).to_string()))
        })
    }

    fn compare_plugin_to(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let other = string_arg(args, 1).trim();
        if plugin.is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        let other_name = Path::new(other)
            .file_name()
            .and_then(|name| name.to_str())
            .filter(|name| !name.is_empty())
            .ok_or_else(|| RpcError::new("InvalidArgument", "Comparison plugin path is empty"))?;
        let form_key = string_arg(args, 2).trim();
        self.with_env(|state, env| {
            if other.contains(['/', '\\']) {
                let given = canonicalize_workspace_path(Path::new(other));
                let loaded = state.plugins.iter().any(|info| {
                    info.filename.eq_ignore_ascii_case(other_name)
                        && canonicalize_workspace_path(Path::new(&info.path)) == given
                });
                if !loaded {
                    return Err(RpcError::new(
                        "PluginNotLoaded",
                        format!("Comparison plugin is not a loaded file: {other}"),
                    ));
                }
            }
            if !form_key.is_empty() {
                return env
                    .compare_record(other_name, plugin, form_key)
                    .map(Value::String)
                    .map_err(|e| RpcError::new("ComparePluginFailed", e.to_string()));
            }
            let rows = env
                .diff_plugins(other_name, plugin)
                .map_err(|e| RpcError::new("ComparePluginFailed", e.to_string()))?;
            Ok(wrap(
                rows.into_iter()
                    .map(|row| {
                        json!({
                            "FormKey": row.form_key,
                            "Signature": row.signature,
                            "Change": row.change,
                            "HeaderChanged": row.header_changed,
                            "PlacementChanged": row.placement_changed,
                            "Subrecords": row.subrecords,
                        })
                    })
                    .collect(),
            ))
        })
    }
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use serde_json::json;

    use super::RECORD_NAMES;
    use crate::backend_target::BackendTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;

    fn target() -> BackendTarget {
        let runtime = RadicleRuntime::without_library();
        let workspace = Arc::new(WorkspaceTarget::new(
            runtime.clone(),
            Arc::new(RwLock::new(Settings::default())),
        ));
        BackendTarget::new(runtime, workspace)
    }

    #[test]
    fn record_names_stay_sorted_for_binary_search() {
        assert!(RECORD_NAMES.windows(2).all(|pair| pair[0].0 < pair[1].0));
    }

    #[test]
    fn plugin_comparison_validates_arguments_then_needs_an_environment() {
        let target = target();
        let kind = |args: &[serde_json::Value]| target.invoke("ComparePluginTo", args).unwrap_err().kind;
        assert_eq!(kind(&[json!(""), json!("C:/x/Old.esp")]), "PluginMissing");
        assert_eq!(kind(&[json!("Mod.esp"), json!("")]), "InvalidArgument");
        assert_eq!(
            kind(&[json!("Mod.esp"), json!("C:/x/Old.esp"), json!("000800:Mod.esp")]),
            "PluginBackendUnavailable"
        );
        assert_eq!(kind(&[json!("Mod.esp"), json!("C:/x/Old.esp")]), "PluginBackendUnavailable");
    }

    #[test]
    fn record_comparison_returns_both_sides_of_one_record() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let empty = dir.path().join("Empty.esp");
        lib.make_empty_plugin("Empty.esp").unwrap().write_file(&empty).unwrap();
        let path = dir.path().join("Mod.esp");
        let mut plugin = lib.make_empty_plugin("Mod.esp").unwrap();
        let key = plugin.create_record("GLOB", "Thing").unwrap();
        plugin.write_file(&path).unwrap();
        let env = lib.load_env(&[&empty, &path]).unwrap();
        runtime.env_state.write().unwrap().env = Some(env);
        let workspace = Arc::new(WorkspaceTarget::new(
            runtime.clone(),
            Arc::new(RwLock::new(Settings::default())),
        ));
        let target = BackendTarget::new(runtime, workspace);
        let form_key = format!("{:06X}:{}", key.local_id, key.plugin);
        let sides = |other: &str| -> serde_json::Value {
            let reply = target
                .invoke("ComparePluginTo", &[json!("Mod.esp"), json!(other), json!(form_key)])
                .unwrap();
            serde_json::from_str(reply.as_str().unwrap()).unwrap()
        };
        let added = sides("Empty.esp");
        assert!(added["Before"].is_null());
        assert_eq!(added["After"][0]["Signature"], json!("EDID"));
        assert_eq!(added["After"][0]["Size"], json!(6));
        assert_eq!(added["After"][0]["Hex"], json!("54 68 69 6E 67 00"));
        assert_eq!(added["After"][0]["Text"], json!("Thing"));
        assert_eq!(added["Differs"][0], json!(true));
        let same = sides("Mod.esp");
        assert_eq!(same["Before"], same["After"]);
        assert!(same["Differs"].as_array().unwrap().iter().all(|d| d == &json!(false)));
    }

    #[test]
    fn labels_and_editable_plugins_report_missing_backends() {
        let target = target();
        assert_eq!(
            target.invoke("ResolveFormKeyLabels", &[json!("000800:Mod.esp")]).unwrap_err().kind,
            "PluginBackendUnavailable"
        );
        assert_eq!(target.invoke("GetEditablePlugins", &[]).unwrap_err().kind, "RadicleUnavailable");
    }
}
