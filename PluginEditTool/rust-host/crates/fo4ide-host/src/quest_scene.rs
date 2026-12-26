use radicle_ffi::scene::{SCENE_PART_ACTION, SCENE_PART_ACTOR, SCENE_PART_PHASE};
use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::PluginHandle;
use serde_json::{Map, Value};

use crate::quest_target::{
    as_ref, failed, finite_f32, invalid, refs, s, spec_arg, spec_opt, spec_unum, unum, Link, QuestTarget,
};
use crate::rpc::RpcError;
use crate::workspace_session::parse_form_key;

fn head_tracking(spec: &Map<String, Value>) -> Result<Option<Vec<i32>>, RpcError> {
    scene_list(spec, "headTracking")?
        .map(|rows| {
            rows.iter()
                .map(|v| {
                    v.as_i64()
                        .and_then(|a| i32::try_from(a).ok())
                        .ok_or_else(|| invalid("spec.headTracking entries must be 32-bit integers"))
                })
                .collect()
        })
        .transpose()
}

fn packages(spec: &Map<String, Value>) -> Result<Option<Vec<(u32, String)>>, RpcError> {
    scene_list(spec, "packages")?
        .map(|rows| rows.iter().map(|v| parse_form_key(v.as_str().unwrap_or(""))).collect())
        .transpose()
}

fn scene_list<'a>(spec: &'a Map<String, Value>, key: &str) -> Result<Option<&'a Vec<Value>>, RpcError> {
    match spec.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::Array(rows)) => Ok(Some(rows)),
        Some(_) => Err(invalid(format!("spec.{key} must be an array"))),
    }
}

fn camera(spec: &Map<String, Value>) -> Result<Option<(f32, f32)>, RpcError> {
    let number = |key: &str| {
        spec.get(key)
            .and_then(Value::as_f64)
            .map(|v| finite_f32(v).ok_or_else(|| invalid(format!("spec.{key} is out of range"))))
            .transpose()
    };
    Ok(number("cameraFovOnPlayerCamera")?.zip(number("cameraRateOfChange")?))
}

fn ensure_scene_member(
    p: &mut PluginHandle,
    key: FormKeyRef<'_>,
    part: &str,
    index: usize,
    spec: &Map<String, Value>,
    action_type: Option<u16>,
) -> Result<(), String> {
    let code = match part {
        "phase" => SCENE_PART_PHASE,
        "actor" => SCENE_PART_ACTOR,
        _ => SCENE_PART_ACTION,
    };
    let count = p.scene_group_count(key, code).map_err(failed)?;
    if index < count {
        return Ok(());
    }
    if index > count {
        return Err(format!("{part} index {index} is past the end: the scene has {count}, add them in order"));
    }
    let made = match part {
        "phase" => p.insert_scene_phase(key, index, s(spec, "name").unwrap_or("")),
        "actor" => p.insert_scene_actor(key, index),
        _ => p.insert_scene_action(key, index, action_type.ok_or("spec.type is required to create a missing scene action")?),
    };
    made.map_err(failed)
}

fn pascal(key: &str) -> String {
    let mut chars = key.chars();
    chars.next().map_or_else(String::new, |c| c.to_uppercase().collect::<String>() + chars.as_str())
}

fn looks_like_form_key(t: &str) -> bool {
    parse_form_key(t).is_ok_and(|(_, plugin)| {
        let plugin = plugin.to_ascii_lowercase();
        [".esp", ".esm", ".esl"].iter().any(|e| plugin.ends_with(e))
    })
}

fn apply_scene_spec(
    p: &mut PluginHandle,
    key: FormKeyRef<'_>,
    scope: &str,
    group: usize,
    spec: &Map<String, Value>,
    handled: &[&str],
) -> Result<(), String> {
    for (name, value) in spec {
        if handled.contains(&name.as_str()) {
            continue;
        }
        if name.to_ascii_lowercase().contains("conditions") {
            return Err(format!("{name}: conditions need a Radicle export and are not writable here"));
        }
        let path = format!("SCEN\\{scope}{}", pascal(name));
        let target: Option<Link> = match value {
            Value::Null => Some(None),
            Value::String(t) if t.trim().is_empty() => Some(None),
            Value::String(t) if looks_like_form_key(t) => Some(Some(parse_form_key(t).map_err(|e| e.message)?)),
            _ => None,
        };
        if let Some(target) = target {
            p.put_scene_formlink(key, &path, group, as_ref(&target)).map_err(failed)?;
            continue;
        }
        let scalar = match value {
            Value::Bool(b) => u8::from(*b).to_string(),
            Value::Number(num) => num.to_string(),
            Value::String(t) => t.clone(),
            other => return Err(format!("{name}: unsupported value {other}")),
        };
        p.put_scene_scalar(key, &path, group, &scalar).map_err(failed)?;
    }
    Ok(())
}

struct ActionSpec {
    kind: Option<u16>,
    packages: Option<Vec<(u32, String)>>,
    head_tracking: Option<Vec<i32>>,
    camera: Option<(f32, f32)>,
}

impl ActionSpec {
    fn parse(spec: &Map<String, Value>, part: &str) -> Result<Self, RpcError> {
        if part != "action" {
            return Ok(Self { kind: None, packages: None, head_tracking: None, camera: None });
        }
        Ok(Self {
            kind: spec_opt(spec, "type")?,
            packages: packages(spec)?,
            head_tracking: head_tracking(spec)?,
            camera: camera(spec)?,
        })
    }
}

fn set_scene_action(
    p: &mut PluginHandle,
    key: FormKeyRef<'_>,
    index: usize,
    spec: &Map<String, Value>,
    action: &ActionSpec,
) -> Result<(), String> {
    if let Some(name) = s(spec, "name") {
        p.set_scene_action_name(key, index, name).map_err(failed)?;
    }
    let mut handled = vec!["name", "type", "packages", "headTracking"];
    if action.camera.is_some() {
        handled.extend(["cameraFovOnPlayerCamera", "cameraRateOfChange"]);
    }
    // Constraint: the Topic link goes in before head tracking, which a fresh dialogue action cannot take first.
    apply_scene_spec(p, key, "Action\\", index, spec, &handled)?;
    if let Some(keys) = &action.packages {
        p.set_scene_action_packages(key, index, &refs(keys)).map_err(failed)?;
    }
    if let Some(aliases) = &action.head_tracking {
        p.set_scene_action_headtracking(key, index, aliases).map_err(failed)?;
    }
    if let Some((fov, rate)) = action.camera {
        p.set_scene_action_camera(key, index, fov, rate).map_err(failed)?;
    }
    Ok(())
}

impl QuestTarget {
    fn set_scene_part(&self, args: &[Value], part: &str) -> Result<Value, RpcError> {
        let spec = spec_arg(args, if part == "scene" { 2 } else { 3 })?;
        let index: usize = if part == "scene" { 0 } else { unum(args, 2, "index")? };
        let action = ActionSpec::parse(&spec, part)?;
        self.unit(args, "SetSceneFailed", |p, k| -> Result<(), String> {
            if part != "scene" {
                ensure_scene_member(p, k, part, index, &spec, action.kind)?;
            }
            match part {
                "scene" => apply_scene_spec(p, k, "", 0, &spec, &[]),
                "phase" => {
                    if let Some(name) = s(&spec, "name") {
                        p.set_scene_phase_name(k, index, name).map_err(failed)?;
                    }
                    apply_scene_spec(p, k, "Phase\\", index, &spec, &["name"])
                }
                "actor" => apply_scene_spec(p, k, "Actor\\", index, &spec, &[]),
                _ => set_scene_action(p, k, index, &spec, &action),
            }
        })
    }

    pub(crate) fn scene_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "CreateScene" => {
                let spec = spec_arg(args, 2)?;
                let (flags, index): (u32, u32) = (spec_unum(&spec, "flags")?, spec_unum(&spec, "index")?);
                self.created(args, "CreateSceneFailed", |p, k| p.create_scene(k, s(&spec, "editorId").unwrap_or(""), flags, index))
            }
            "SetScene" => self.set_scene_part(args, "scene"),
            "AddScenePhase" => {
                let i: usize = unum(args, 2, "index")?;
                let name = spec_arg(args, 3)?.get("name").and_then(Value::as_str).unwrap_or("").to_string();
                self.unit(args, "ScenePhaseFailed", |p, k| p.insert_scene_phase(k, i, &name))
            }
            "SetScenePhase" => self.set_scene_part(args, "phase"),
            "MoveScenePhase" => {
                let (from, to): (usize, usize) = (unum(args, 2, "from")?, unum(args, 3, "to")?);
                self.unit(args, "ScenePhaseFailed", |p, k| p.move_scene_phase(k, from, to))
            }
            "MoveSceneAction" => {
                let (from, to): (usize, usize) = (unum(args, 2, "from")?, unum(args, 3, "to")?);
                self.unit(args, "SceneActionFailed", |p, k| p.move_scene_action(k, from, to))
            }
            "RemoveScenePhase" => {
                let i: usize = unum(args, 2, "phaseIndex")?;
                self.unit(args, "ScenePhaseFailed", |p, k| p.remove_scene_phase(k, i))
            }
            "AddSceneActor" => {
                let i: usize = unum(args, 2, "index")?;
                self.unit(args, "SceneActorFailed", |p, k| p.insert_scene_actor(k, i))
            }
            "SetSceneActor" => self.set_scene_part(args, "actor"),
            "RemoveSceneActor" => {
                let i: usize = unum(args, 2, "actorIndex")?;
                self.unit(args, "SceneActorFailed", |p, k| p.remove_scene_actor(k, i))
            }
            "AddSceneAction" => {
                let (i, ty): (usize, u16) = (unum(args, 2, "index")?, unum(args, 3, "type")?);
                self.unit(args, "SceneActionFailed", |p, k| p.insert_scene_action(k, i, ty))
            }
            "SetSceneAction" => self.set_scene_part(args, "action"),
            _ => {
                let i: usize = unum(args, 2, "actionIndex")?;
                self.unit(args, "SceneActionFailed", |p, k| p.remove_scene_action(k, i))
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn scene_spec_keys_map_to_radicle_paths() {
        assert_eq!(pascal("cameraFovOnPlayerCamera"), "CameraFovOnPlayerCamera");
        assert!(looks_like_form_key("000800:Mod.esp"));
        assert!(!looks_like_form_key("C:/x"));
    }

    #[test]
    fn malformed_scene_lists_are_refused() {
        let spec = |v: Value| v.as_object().cloned().unwrap();
        assert!(head_tracking(&spec(serde_json::json!({ "headTracking": 3 }))).is_err());
        assert!(packages(&spec(serde_json::json!({ "packages": "x" }))).is_err());
        assert_eq!(head_tracking(&spec(serde_json::json!({ "headTracking": [] }))).unwrap(), Some(vec![]));
        assert!(camera(&spec(serde_json::json!({ "cameraFovOnPlayerCamera": 1e39 }))).is_err());
    }
}
