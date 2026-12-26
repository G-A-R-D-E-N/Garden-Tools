use std::sync::{Arc, RwLock};

use radicle_ffi::hkx::{HkxBoneMotion, HkxClipPose, HkxDoc, HkxMotionQuery, HkxProjectChain};
use radicle_ffi::hkx_raw::RadicleHkxQsTransform;
use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::dialogs::{browse_file, browse_folder, browse_save, no_dialogs, open_in_shell, FileDialogs};
use crate::file_guard::FileGuard;
use crate::folder_files::stage_dropped_file;
use crate::hkx_scene::source_hash;
use crate::nif_io::{radicle_error, require_radicle};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

pub(crate) const DEFAULT_LIMIT: usize = 200;
pub(crate) const MAX_LIMIT: usize = 5000;
const MAX_STAGED_BYTES: usize = 64 * 1024 * 1024;
const MOTION_PATH_LIMIT: usize = 2000;

pub struct HkxTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) guard: FileGuard,
    dialogs: Arc<dyn FileDialogs>,
}

pub(crate) fn hkx_fail(err: RadicleError) -> RpcError {
    radicle_error("HkxFailed", err)
}

pub(crate) fn limit_arg(args: &[Value], index: usize, fallback: usize) -> usize {
    args.get(index)
        .and_then(Value::as_u64)
        .map_or(fallback, |n| (n as usize).clamp(1, MAX_LIMIT))
}

fn time_arg(args: &[Value], index: usize) -> Result<f32, RpcError> {
    args.get(index)
        .and_then(Value::as_f64)
        .filter(|s| s.is_finite() && *s >= 0.0)
        .map(|s| s as f32)
        .ok_or_else(|| RpcError::new("InvalidTime", "time must be a finite number of seconds, zero or more"))
}

fn bone_json(name: &str, parent: i16, t: &RadicleHkxQsTransform) -> Value {
    json!({ "name": name, "parent": parent, "translation": t.translation, "rotation": t.rotation, "scale": t.scale })
}

fn posed_bones(mut bones: Vec<Value>, values: &[f32]) -> Result<Vec<Value>, RpcError> {
    if values.len() != bones.len() * 10 {
        return Err(RpcError::new("HkxFailed", "the pose does not match the skeleton bone count"));
    }
    for (bone, row) in bones.iter_mut().zip(values.chunks_exact(10)) {
        bone["translation"] = json!(row[0..3]);
        bone["rotation"] = json!(row[3..7]);
        bone["scale"] = json!(row[7..10]);
    }
    Ok(bones)
}

fn pose_reply(pose: &HkxClipPose, bones: Vec<Value>) -> Result<Value, RpcError> {
    Ok(json!({ "duration": pose.duration, "frame_count": pose.frame_count, "bones": posed_bones(bones, &pose.values)? }))
}

fn root_motion_reply(info: &HkxBoneMotion, bone_name: &str, samples: &[f32]) -> Value {
    let rows: Vec<Value> = samples
        .chunks_exact(7)
        .enumerate()
        .map(|(frame, row)| json!({ "frame": frame, "time": row[0], "translation": row[1..4], "delta": row[4..7] }))
        .collect();
    json!({
        "bone": info.bone,
        "bone_name": bone_name,
        "track": info.track,
        "frame_count": info.frame_count,
        "duration": info.duration,
        "frame_duration": info.frame_duration,
        "total": info.total,
        "distance": info.distance,
        "yaw_degrees": info.yaw_degrees,
        "velocity": info.velocity,
        "loops": info.loops != 0,
        "loop_gap": info.loop_gap,
        "samples": rows,
    })
}

fn motion_reply(info: &HkxMotionQuery, time: f32, looping: bool) -> Value {
    let kind = match info.kind {
        1 => "default",
        2 => "unsupported",
        _ => "none",
    };
    let previewable = info.previewable != 0;
    let mut reply = json!({
        "kind": kind,
        "previewable": previewable,
        "duration": info.duration,
        "up": info.up,
        "forward": info.forward,
        "sample_count": info.sample_count,
    });
    if previewable {
        reply["origin"] = json!(info.origin);
        reply["at"] = json!(info.at);
        reply["time"] = json!(time);
        reply["loop"] = json!(looping);
        reply["summary"] = json!({
            "net_translation": info.net_translation,
            "net_turn_radians": info.net_turn_radians,
            "mean_planar_speed": info.mean_planar_speed,
            "mean_turn_rate": info.mean_turn_rate,
        });
    }
    reply
}

fn motion_poses(values: &[f32]) -> Value {
    json!(values.chunks_exact(4).collect::<Vec<_>>())
}

fn chain_reply(chain: &HkxProjectChain) -> Value {
    let link = |l: &radicle_ffi::hkx::HkxChainLink| {
        json!({ "role": l.role, "declared": l.declared, "resolved": l.resolved, "source": l.source, "note": l.note, "exists": l.exists, "blocked": l.blocked })
    };
    json!({
        "root": chain.root,
        "animation_root": chain.animation_root,
        "links": chain.links.iter().map(link).collect::<Vec<_>>(),
        "animations": chain.animations.iter().take(MAX_LIMIT).map(link).collect::<Vec<_>>(),
        "animation_count": chain.animations.len(),
        "problems": chain.problems,
        "warnings": chain.warnings,
        "ok": chain.problems.is_empty(),
        "notes": ["BA2 archives were not searched"],
        "archivesSearched": false,
    })
}

impl HkxTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        let guard = FileGuard::new(runtime.clone(), settings);
        Self { runtime, guard, dialogs: no_dialogs() }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub(crate) fn lib(&self) -> Result<&RadicleLibrary, RpcError> {
        require_radicle(&self.runtime)
    }

    pub(crate) fn open(&self, raw: &str) -> Result<HkxDoc, RpcError> {
        let (_, bytes) = self.guard.read_input(raw)?;
        self.lib()?.hkx_open(&bytes).map_err(|e| radicle_error("HkxParseFailed", e))
    }

    fn bones(doc: &HkxDoc) -> Result<Vec<Value>, RpcError> {
        let count = doc.bone_count().map_err(hkx_fail)?;
        (0..count)
            .map(|i| {
                let name = doc.bone_name(i).map_err(hkx_fail)?;
                let parent = doc.bone_parent(i).map_err(hkx_fail)?;
                let pose = doc.bone_pose(i).map_err(hkx_fail)?;
                Ok(bone_json(&name, parent, &pose))
            })
            .collect()
    }

    fn skeleton(&self, args: &[Value]) -> Result<Value, RpcError> {
        let doc = self.open(string_arg(args, 0))?;
        Ok(json!({
            "name": doc.skeleton_name().map_err(hkx_fail)?.unwrap_or_default(),
            "bones": Self::bones(&doc)?,
        }))
    }

    fn skeleton_document(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let document = self.lib()?.hkx_skeleton_document(&bytes).map_err(|e| radicle_error("HkxParseFailed", e))?;
        let mut reply: Value = serde_json::from_str(&document).map_err(|e| RpcError::new("HkxFailed", e.to_string()))?;
        reply["source_hash"] = json!(source_hash(&bytes));
        Ok(reply)
    }

    fn summary(&self, args: &[Value]) -> Result<Value, RpcError> {
        let doc = self.open(string_arg(args, 0))?;
        let skeleton = doc.skeleton_name().ok().flatten().map(|name| {
            json!({ "name": name, "bone_count": doc.bone_count().unwrap_or(0) })
        });
        let animation = doc.animation_header().ok().map(|h| {
            json!({
                "class_name": doc.animation_class_name().ok().flatten(),
                "kind": h.kind,
                "duration": h.duration,
                "frame_count": h.frame_count,
                "track_count": h.track_count,
                "annotation_track_count": h.annotation_track_count,
            })
        });
        let behavior = doc.behavior_summary().ok().map(|s| {
            json!({
                "graph_name": doc.behavior_graph_name().ok().flatten(),
                "event_count": s.event_count,
                "variable_count": s.variable_count,
                "node_count": s.node_count,
                "state_machine_count": s.state_machine_count,
                "clip_count": s.clip_count,
                "diagnostic_count": s.diagnostic_count,
            })
        });
        let characters = doc.project_characters().unwrap_or_default();
        let character = doc.character_behavior_name().ok().flatten().map(|behavior_name| {
            json!({
                "behavior": behavior_name,
                "rig": doc.character_rig_name().ok().flatten(),
                "animations": doc.character_animations().unwrap_or_default(),
            })
        });
        Ok(json!({
            "skeleton": skeleton,
            "animation": animation,
            "behavior": behavior,
            "project": { "characters": characters },
            "character": character,
        }))
    }

    fn inspect_animation(&self, args: &[Value]) -> Result<Value, RpcError> {
        let track = match args.get(1) {
            None | Some(Value::Null) => None,
            Some(v) => Some(
                v.as_u64()
                    .ok_or_else(|| RpcError::new("InvalidTrack", "track must be an integer index, zero or more"))?
                    as usize,
            ),
        };
        let limit = limit_arg(args, 2, DEFAULT_LIMIT);
        let doc = self.open(string_arg(args, 0))?;
        let skeleton_path = string_arg(args, 3).trim();
        let skeleton = if skeleton_path.is_empty() { None } else { Some(self.open(skeleton_path)?) };
        let header = doc.animation_header().map_err(hkx_fail)?;
        let annotation_tracks = doc.annotation_tracks(header.annotation_track_count).map_err(hkx_fail)?;
        let annotation_count: usize = annotation_tracks.iter().map(|t| t.annotations.len()).sum();
        let annotations: Vec<Value> = annotation_tracks
            .iter()
            .map(|t| {
                let entries: Vec<Value> = t.annotations.iter().map(|(time, text)| json!({ "time": time, "text": text })).collect();
                json!({ "name": t.name, "entries": entries })
            })
            .collect();
        let bone_of_track = if skeleton.is_some() { doc.binding_track_to_bone().map_err(hkx_fail)? } else { Vec::new() };
        let track_name = |index: usize| -> Option<String> {
            let bone = usize::try_from(*bone_of_track.get(index)?).ok()?;
            skeleton.as_ref()?.bone_name(bone).ok()
        };
        let mut out = json!({
            "class_name": doc.animation_class_name().map_err(hkx_fail)?.unwrap_or_default(),
            "kind": header.kind,
            "duration": header.duration,
            "frame_count": header.frame_count,
            "frame_duration": header.frame_duration,
            "track_count": header.track_count,
            "annotation_track_count": header.annotation_track_count,
            "annotation_count": annotation_count,
            "annotations": annotations,
            "track_name_source": if skeleton.is_some() { "explicit" } else { "none" },
        });
        if let Some(skeleton) = &skeleton {
            out["track_name_skeleton"] = json!(skeleton.skeleton_name().map_err(hkx_fail)?.unwrap_or_default());
        }
        match track {
            None => {
                let mut rows = Vec::new();
                for index in 0..header.track_count.min(limit) {
                    let flags = doc.track_flags(index).map_err(hkx_fail)?;
                    rows.push(json!({
                        "index": index,
                        "name": track_name(index),
                        "translation_animated": flags.translation_animated.iter().any(|&f| f != 0),
                        "rotation_animated": flags.rotation_animated != 0,
                        "scale_animated": flags.scale_animated.iter().any(|&f| f != 0),
                    }));
                }
                out["tracks"] = json!(rows);
            }
            Some(index) => {
                if index >= header.track_count {
                    return Err(RpcError::new("InvalidTrack", format!("track {index} is out of range")));
                }
                let take = |values: Vec<f32>, width: usize| -> Vec<f32> { values.into_iter().take(limit * width).collect() };
                let (t, r, s) = (
                    doc.track_translations(index).map_err(hkx_fail)?,
                    doc.track_rotations(index).map_err(hkx_fail)?,
                    doc.track_scales(index).map_err(hkx_fail)?,
                );
                let frames = t.len() / 3;
                out["track"] = json!({
                    "index": index,
                    "frames": frames,
                    "shown": frames.min(limit),
                    "truncated": frames > limit,
                    "translations": take(t, 3),
                    "rotations": take(r, 4),
                    "scales": take(s, 3),
                });
            }
        }
        Ok(out)
    }

    fn pose(&self, args: &[Value]) -> Result<Value, RpcError> {
        let time = time_arg(args, 2)?;
        let space = string_arg(args, 3);
        if !space.is_empty() && space != "local" && space != "model" {
            return Err(RpcError::new("InvalidSpace", "space must be \"local\" or \"model\""));
        }
        let skeleton = self.open(string_arg(args, 0))?;
        let clip = self.open(string_arg(args, 1))?;
        let bones = Self::bones(&skeleton)?;
        let pose = self.lib()?.hkx_clip_pose_at(&skeleton, &clip, time, space == "model").map_err(hkx_fail)?;
        pose_reply(&pose, bones)
    }

    fn pose_both(&self, args: &[Value]) -> Result<Value, RpcError> {
        let time = time_arg(args, 2)?;
        let skeleton = self.open(string_arg(args, 0))?;
        let clip = self.open(string_arg(args, 1))?;
        let bones = Self::bones(&skeleton)?;
        let lib = self.lib()?;
        let pose = |model: bool| lib.hkx_clip_pose_at(&skeleton, &clip, time, model).map_err(hkx_fail);
        let (local, model) = (pose(false)?, pose(true)?);
        Ok(json!({
            "duration": local.duration,
            "frame_count": local.frame_count,
            "local": posed_bones(bones.clone(), &local.values)?,
            "model": posed_bones(bones, &model.values)?,
        }))
    }

    fn load_clip(&self, args: &[Value]) -> Result<Value, RpcError> {
        let skeleton = self.open(string_arg(args, 0))?;
        let clip = self.open(string_arg(args, 1))?;
        let header = clip.animation_header().map_err(hkx_fail)?;
        let skeleton_name = skeleton.skeleton_name().map_err(hkx_fail)?.unwrap_or_default();
        let original = clip.binding_original_skeleton().map_err(hkx_fail)?.unwrap_or_default();
        let matched = if original.is_empty() {
            "unverified"
        } else if original.eq_ignore_ascii_case(&skeleton_name) {
            "match"
        } else {
            "mismatch"
        };
        Ok(json!({
            "duration": header.duration,
            "frame_count": header.frame_count,
            "skeleton_name": skeleton_name,
            "original_skeleton_name": original,
            "skeleton_match": matched,
        }))
    }

    fn extracted_motion(&self, args: &[Value]) -> Result<Value, RpcError> {
        let time = match args.get(1).filter(|v| !v.is_null()) {
            Some(v) => time_arg(std::slice::from_ref(v), 0)?,
            None => 0.0,
        };
        let looping = args.get(2).and_then(Value::as_bool).unwrap_or(false);
        let include_path = args.get(3).and_then(Value::as_bool).unwrap_or(false);
        let limit = limit_arg(args, 4, MOTION_PATH_LIMIT);
        let doc = self.open(string_arg(args, 0))?;
        let info = doc.motion_query(time, looping).map_err(hkx_fail)?;
        let mut reply = motion_reply(&info, time, looping);
        if include_path && info.previewable != 0 {
            reply["path"] = motion_poses(&doc.motion_path_points(limit).map_err(hkx_fail)?);
            reply["path_truncated"] = json!(info.sample_count > limit);
            reply["marks"] = motion_poses(&doc.motion_second_marks().map_err(hkx_fail)?);
        }
        Ok(reply)
    }

    fn root_motion(&self, args: &[Value]) -> Result<Value, RpcError> {
        let bone = args
            .get(2)
            .and_then(Value::as_i64)
            .and_then(|b| i32::try_from(b).ok())
            .filter(|b| *b >= 0)
            .ok_or_else(|| RpcError::new("InvalidBone", "bone must be zero or more"))?;
        let limit = limit_arg(args, 3, DEFAULT_LIMIT);
        let skeleton = self.open(string_arg(args, 0))?;
        let clip = self.open(string_arg(args, 1))?;
        let (info, samples) = self.lib()?.hkx_bone_motion(&skeleton, &clip, bone, limit).map_err(hkx_fail)?;
        let name = skeleton.bone_name(bone as usize).map_err(hkx_fail)?;
        Ok(root_motion_reply(&info, &name, &samples))
    }

    fn chain(&self, args: &[Value]) -> Result<Value, RpcError> {
        let project = string_arg(args, 0).trim().replace('\\', "/");
        if project.is_empty() {
            return Err(RpcError::new("InvalidArguments", "project path is required"));
        }
        let roots = self.guard.asset_roots();
        if roots.is_empty() {
            return Err(RpcError::new("NoAllowedRoots", "Configure a Data folder or MO2 instance before resolving a project chain"));
        }
        let stack = self.lib()?.asset_stack_open(&roots, &[]).map_err(hkx_fail)?;
        let chain = stack.project_chain(&project).map_err(hkx_fail)?;
        Ok(chain_reply(&chain))
    }
}

impl RpcTarget for HkxTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Skeleton" => self.skeleton(args),
            "SkeletonDocument" => self.skeleton_document(args),
            "ReadScene" => self.read_scene(args),
            "ReadRagdoll" => self.read_ragdoll(args),
            "PreviewRagdoll" => self.preview_ragdoll(args),
            "SaveRagdoll" => self.save_ragdoll(args),
            "SkeletonEdit" => self.skeleton_edit(args),
            "SkeletonPreview" => self.skeleton_preview(args),
            "SkeletonSave" => self.skeleton_save(args),
            "ClipEdit" => self.clip_edit(args),
            "RetargetClip" => self.retarget_clip(args),
            "RetargetBatch" => self.retarget_batch(args),
            "ConvertAsset" => self.convert_asset(args),
            "SaveGltfAnimation" => self.save_gltf_animation(args),
            "ExportGltfAnimation" => self.export_gltf_animation(args),
            "Summary" => self.summary(args),
            "InspectAnimation" => self.inspect_animation(args),
            "LoadClip" => self.load_clip(args),
            "Pose" => self.pose(args),
            "PoseBoth" => self.pose_both(args),
            "ExtractedMotion" => self.extracted_motion(args),
            "RootMotion" => self.root_motion(args),
            "ProjectChain" => self.chain(args),
            "ReadBehaviorModel" => self.behavior_model(args),
            "InspectBehavior" => self.inspect_behavior(args),
            "Subgraph" => self.subgraph(args),
            "ProjectCheck" => self.project_check(args),
            "ProjectIndex" => self.project_index(args),
            "ValidateBehaviorGraph" => self.validate_behavior_graph(args),
            "ReadBehaviorAuthoring" => self.behavior_authoring(args),
            "EditBehaviorGraph" => self.edit_behavior_graph(args),
            "ReadMappers" => self.read_mappers(args),
            "EditMapper" => self.edit_mapper(args),
            "InspectObjects" => self.inspect_objects(args),
            "InspectObject" => self.inspect_object(args),
            "ObjectTree" => self.object_tree(args),
            "PackfileDiagnostics" => self.packfile_diagnostics(args),
            "RepackCheck" => self.repack_check(args),
            "SearchHkx" => self.search_hkx(args),
            "AuditChannels" => self.audit_channels(args),
            "SymbolUsage" => self.symbol_usage(args),

            "SubgraphManifest" => self.subgraph_manifest(args),
            "SubgraphSweep" => self.subgraph_sweep(args),
            "SubgraphDiff" => self.subgraph_diff(args),
            "CrashSubgraph" => self.crash_subgraph(args),
            "ModlistScan" => self.modlist_scan(args),
            "AnimationIndex" => self.animation_index(args),
            "ExtractAnimationAsset" => self.extract_animation_asset(args),
            "CharacterCheck" => self.character_check(args),
            "CharacterSavePlan" => self.character_save_plan(args),
            "CharacterSave" => self.character_save(args),
            "BrowseForFile" => browse_file(self.dialogs.as_ref(), args),
            "BrowseForFolder" => browse_folder(self.dialogs.as_ref(), args),
            "BrowseForSave" => browse_save(self.dialogs.as_ref(), args),
            "OpenFolder" => open_in_shell(args),
            "StageDroppedFile" => stage_dropped_file(args, "hkx", "animation.hkx", MAX_STAGED_BYTES),
            other => Err(RpcError::unknown_method("hkx", other)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_model_pose_replaces_each_bone_transform() {
        let rest = vec![json!({ "name": "Root", "parent": -1 })];
        let values = [1.0, 2.0, 3.0, 0.0, 0.0, 0.0, 1.0, 1.0, 1.0, 1.0];
        let bones = posed_bones(rest.clone(), &values).unwrap();
        assert_eq!(bones[0]["name"], "Root");
        assert_eq!(bones[0]["translation"], json!([1.0, 2.0, 3.0]));
        assert_eq!(bones[0]["rotation"], json!([0.0, 0.0, 0.0, 1.0]));
        assert!(posed_bones(rest, &values[..9]).is_err());
    }

    #[test]
    fn extracted_motion_reports_a_path_origin_only_when_previewable() {
        let mut info = HkxMotionQuery { kind: 1, previewable: 1, origin: [1.0, 2.0, 3.0, 0.5], ..Default::default() };
        let reply = motion_reply(&info, 0.0, false);
        assert_eq!(reply["previewable"], true);
        assert_eq!(reply["origin"], json!([1.0, 2.0, 3.0, 0.5]));
        assert_eq!(motion_poses(&[0.0; 8]).as_array().unwrap().len(), 2);
        info.previewable = 0;
        assert!(motion_reply(&info, 0.0, false).get("origin").is_none());
    }

    #[test]
    fn a_pose_reply_holds_one_posed_bone_list() {
        let pose = HkxClipPose { duration: 2.0, frame_count: 3, values: vec![4.0; 10] };
        let reply = pose_reply(&pose, vec![json!({ "name": "Root", "parent": -1 })]).unwrap();
        assert_eq!(reply["frame_count"], 3);
        assert_eq!(reply["bones"][0]["translation"], json!([4.0, 4.0, 4.0]));
    }

    #[test]
    fn root_motion_numbers_each_sample_by_frame() {
        let info = HkxBoneMotion { bone: 1, loops: 1, ..Default::default() };
        let samples = [0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.5, 1.0, 2.0, 3.0, 1.0, 2.0, 3.0];
        let reply = root_motion_reply(&info, "COM", &samples);
        assert_eq!(reply["bone_name"], "COM");
        assert_eq!(reply["loops"], true);
        assert_eq!(reply["samples"][1]["frame"], 1);
        assert_eq!(reply["samples"][1]["translation"], json!([1.0, 2.0, 3.0]));
    }

    #[test]
    fn a_project_chain_carries_ok_and_notes() {
        let mut chain = HkxProjectChain::default();
        assert_eq!(chain_reply(&chain)["ok"], true);
        assert!(chain_reply(&chain)["notes"].is_array());
        chain.problems.push("missing rig".into());
        assert_eq!(chain_reply(&chain)["ok"], false);
    }
}
