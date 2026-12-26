use std::path::Path;
use std::sync::{Arc, Mutex, RwLock};

use radicle_ffi::nif::NifDoc;
use serde_json::{json, Value};

mod collision_write;
mod extras;
mod fbx;
mod material_pose;
mod mesh_ops;
mod slider;
pub(crate) mod state;
pub(crate) mod studio;
mod turn;
mod vehicle;
mod weapon_tools;

use crate::dialogs::{browse_file, browse_folder, browse_save, no_dialogs, open_in_shell, FileDialogs};
use crate::file_guard::{FileGuard, MAX_READ_BYTES};
use crate::folder_files;
use crate::nif_io::{
    block_arg, json_arg, json_text, radicle_error, radicle_json, require_radicle, text_value,
};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
pub use state::NifTarget;
pub(crate) use state::shape_index_for_block;
use state::{geometry_value, shape_summary, NifReportProgress, Radicle};

impl NifTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        let guard = FileGuard::new(runtime.clone(), settings);
        Self {
            runtime,
            guard,
            report_progress: Arc::new(NifReportProgress::default()),
            dialogs: no_dialogs(),
            workspace: None,
            scratch: Mutex::default(),
        }
    }

    pub(crate) fn with_workspace(mut self, workspace: crate::workspace_target::WorkspaceTarget) -> Self {
        self.workspace = Some(workspace);
        self
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub(crate) fn open(&self, raw: &str) -> Result<(std::path::PathBuf, Vec<u8>, NifDoc), RpcError> {
        let (path, bytes) = self.guard.read_input(raw)?;
        let lib = require_radicle(&self.runtime)?;
        let doc = lib
            .nif_open(&bytes)
            .map_err(|e| radicle_error("NifParseFailed", e))?;
        Ok((path, bytes, doc))
    }

    fn open_folder(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = self.guard.validate_read_path(string_arg(args, 0).trim().trim_matches('"'))?;
        open_in_shell(&[json!(folder.to_string_lossy())])
    }

    fn stage_dropped_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let staged = folder_files::stage_dropped_file(args, "nif", "dropped.nif", MAX_READ_BYTES as usize)?;
        if let Some(path) = staged.as_str() {
            self.guard.allow_staged(path);
        }
        Ok(staged)
    }

    pub(crate) fn open_for_write(
        &self,
        input: &str,
        output: &str,
        overwrite: bool,
    ) -> Result<(std::path::PathBuf, NifDoc), RpcError> {
        let (path, bytes) = self.guard.read_input(input)?;
        let out = self.guard.prepare_output(output, Some(&path), overwrite)?;
        let lib = require_radicle(&self.runtime)?;
        let doc = lib.nif_open(&bytes).map_err(|e| radicle_error("NifParseFailed", e))?;
        Ok((out, doc))
    }

    fn inspect(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes, doc) = self.open(string_arg(args, 0))?;
        let lib = require_radicle(&self.runtime)?;
        let read = || -> Radicle<Value> {
            let header = lib.nif_header(&bytes)?;
            let mut shapes = Vec::new();
            for i in 0..doc.shape_count()? {
                let mut shape = shape_summary(&doc, i)?;
                shape["vertexCount"] = json!(doc.shape_vertex_count(i)?);
                shapes.push(shape);
            }
            let connect = doc.connect_points()?;
            Ok(json!({
                "file": path.file_name().map(|n| n.to_string_lossy().into_owned()),
                "fileVersion": header.file_version,
                "userVersion": header.user_version,
                "blockCount": header.block_count,
                "hasCollision": !doc.collisions()?.is_empty(),
                "shapes": shapes,
                "connectPoints": connect_points_json(&connect.points),
            }))
        };
        read().map(|v| text_value(&v)).map_err(|e| radicle_error("NifParseFailed", e))
    }

    fn geometry(&self, args: &[Value], include_skin: bool) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(path, bytes, doc)| {
            let lib = require_radicle(&self.runtime)?;
            let mut value = geometry_value(lib, &bytes, &doc, include_skin).map_err(|e| radicle_error("NifParseFailed", e))?;
            value["source"] = json!(self.source_hash(&path));
            Ok(value)
        }))
    }

    fn verify(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.guard.validate_read_file(string_arg(args, 0))?;
        let lib = require_radicle(&self.runtime)?;
        let (text, failed) = lib
            .nif_verify_file_text(&path)
            .map_err(|e| radicle_error("NifVerifyFailed", e))?;
        let checks: Vec<Value> = lib
            .nif_verify_file_checks(&path)
            .unwrap_or_default()
            .iter()
            .map(|c| json!({ "name": c.name, "failure": c.failure, "fixable": c.fixable }))
            .collect();
        Ok(text_value(&json!({ "text": text, "failed": failed, "checks": checks })))
    }

    fn tree(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(path, _, doc)| {
            let mut tree = radicle_json(doc.describe_json(), "NifParseFailed")?;
            tree["file"] = json!(path.file_name().map(|n| n.to_string_lossy().into_owned()));
            tree["source"] = json!(self.source_hash(&path));
            Ok(tree)
        }))
    }

    fn segments(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = block_arg(args, 1, "block index")?;
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(path, _, doc)| {
            let table = doc
                .segments(block)
                .map_err(|e| radicle_error("NifSegmentsFailed", e))?;
            let segments: Vec<Value> = table
                .segments
                .iter()
                .map(|s| {
                    let subs: Vec<Value> = s
                        .sub_segments
                        .iter()
                        .map(|u| {
                            json!({
                                "startIndex": u.start_index,
                                "primitives": u.primitives,
                                "parentArrayIndex": u.parent_array_index,
                                "unused": u.unused,
                            })
                        })
                        .collect();
                    json!({
                        "startIndex": s.segment.start_index,
                        "primitives": s.segment.primitives,
                        "parentArrayIndex": s.segment.parent_array_index,
                        "subSegments": subs,
                    })
                })
                .collect();
            let user_data: Vec<Value> = table
                .user_data
                .iter()
                .map(|u| {
                    json!({ "userIndex": u.data.user_index, "boneId": u.data.bone_id, "cutOffsets": u.cut_offsets })
                })
                .collect();
            let ssf = doc
                .segment_ssf_file(block)
                .map_err(|e| radicle_error("NifSegmentsFailed", e))?;
            let name = shape_index_for_block(&doc, block).ok().and_then(|i| doc.shape_name(i).ok());
            Ok(json!({
                "block": block,
                "name": name.unwrap_or_default(),
                // Non-UTF-8 paths become null so the UI blocks Save instead of rewriting them.
                "ssfFile": std::str::from_utf8(&ssf).ok(),
                "primitives": table.table.primitives,
                "totalSegments": table.table.total_segments,
                "segments": segments,
                "segmentStarts": table.starts,
                "userData": user_data,
                "source": self.source_hash(&path),
            }))
        }))
    }

    fn generate_ssf(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = block_arg(args, 1, "block index")?;
        let out_raw = string_arg(args, 2);
        if !out_raw.trim().to_ascii_lowercase().ends_with(".ssf") {
            return Err(RpcError::new(
                "SsfGenerateFailed",
                "out must name the .ssf file to write; nothing was written",
            ));
        }
        let (out, doc) = self.open_for_write(string_arg(args, 0), out_raw, bool_arg(args, 3))?;
        let request = json!({ "op": "segment_ssf", "block": block }).to_string();
        let (bytes, report) = doc
            .block_op(&request)
            .map_err(|e| radicle_error("SsfGenerateFailed", e))?;
        let report = studio::parse_report(&report)?;
        self.guard.write_output(&out, &bytes, bool_arg(args, 3))?;
        Ok(Value::String(ssf_reply(&out, &report)))
    }

    fn apply_edits(&self, args: &[Value]) -> Result<Value, RpcError> {
        let edits = json_arg(args, 1, "edits")?;
        if !edits.is_array() {
            return Err(RpcError::new("InvalidArgument", "edits must be a JSON array"));
        }
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 2), bool_arg(args, 4))?;
        let bytes = doc
            .apply_edits_json(&edits.to_string())
            .map_err(|e| radicle_error("NifEditFailed", e))?;
        let source = Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 3))?;
        self.write_nif(&out, &bytes, Some(source), bool_arg(args, 4))?;
        Ok(Value::String(format!("set OK (in-process)\nSaved: {}", out.display())))
    }

    fn import_obj(&self, args: &[Value]) -> Result<Value, RpcError> {
        let collision = match args.get(5) {
            None | Some(Value::Null | Value::Bool(false)) => "none",
            Some(Value::Bool(true)) => "box",
            Some(Value::String(text)) if text.is_empty() => "none",
            Some(value) => value.as_str().unwrap_or_default(),
        };
        if !matches!(collision, "none" | "box" | "hull" | "mesh") {
            return Err(RpcError::new("InvalidCollision", "collision must be none, box, hull or mesh"));
        }
        let mass = match args.get(7) {
            None | Some(Value::Null) => 0.0,
            Some(value) => value
                .as_f64()
                .ok_or_else(|| RpcError::new("InvalidMass", "mass_kg must be a number of kilograms"))?,
        };
        let options = json!({
            "material": string_arg(args, 2),
            "tex_diffuse": string_arg(args, 3).trim(),
            "tex_normal": string_arg(args, 4).trim(),
            "collision": collision,
            "mass": mass,
            "from_blender": bool_arg(args, 6),
        });
        let obj = self.guard.validate_read_file(string_arg(args, 0))?;
        studio::refuse_inputs(std::path::Path::new(string_arg(args, 1).trim()), &[&obj])?;
        let out = self.guard.prepare_output(string_arg(args, 1), Some(&obj), bool_arg(args, 8))?;
        let lib = require_radicle(&self.runtime)?;
        let bytes = lib
            .nif_import_obj_file(&obj, &options.to_string())
            .map_err(|e| radicle_error("NifImportFailed", e))?;
        let (verify, failed) = self.write_and_verify(&out, &bytes, None, bool_arg(args, 8))?;
        Ok(studio::saved_reply("import", &out, &verify, failed))
    }

    fn connect_points(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            let found = doc
                .connect_points()
                .map_err(|e| radicle_error("NifParseFailed", e))?;
            let mut blocks: Vec<Value> = Vec::new();
            for point in &found.points {
                if !blocks.iter().any(|b| b["block"] == json!(point.block)) {
                    blocks.push(json!({
                        "block": point.block,
                        "type": "BSConnectPoint::Parents",
                        "name": point.block_name,
                        "points": [],
                    }));
                }
                let entry = blocks
                    .iter_mut()
                    .find(|b| b["block"] == json!(point.block))
                    .expect("block pushed above");
                if let Some(list) = entry["points"].as_array_mut() {
                    list.push(connect_point_json(point));
                }
            }
            if !found.child_targets.is_empty() {
                blocks.push(json!({
                    "block": -1,
                    "type": "BSConnectPoint::Children",
                    "name": "",
                    "skinned": found.has_skinned_children,
                    "names": found.child_targets,
                }));
            }
            Ok(Value::Array(blocks))
        }))
    }

    fn read_keys(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = block_arg(args, 1, "block index")?;
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            radicle_json(doc.controller_keys_json(block), "NifReadFailed")
        }))
    }

    fn vertex_colors(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(path, _, doc)| {
            let build = || -> Radicle<Value> {
                let mut shapes = Vec::new();
                for i in 0..doc.shape_count()? {
                    shapes.push(json!({
                        "block": doc.shape_block(i)?,
                        "name": doc.shape_name(i)?,
                        "vertices": doc.shape_vertex_count(i)?,
                        "color": { "present": !doc.shape_colors(i)?.is_empty() },
                    }));
                }
                Ok(json!({ "shapes": shapes, "source": self.source_hash(&path) }))
            };
            build().map_err(|e| radicle_error("NifParseFailed", e))
        }))
    }
}

impl NifTarget {
    fn invoke_inspect(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "Inspect" => self.inspect(args),
            "Geo" => self.geometry(args, false),
            "GeoSkinned" => self.geometry(args, true),
            "Verify" => self.verify(args),
            "Tree" => self.tree(args),
            "Segments" => self.segments(args),
            "WeaponReport" => self.weapon_report(args),
            "WeaponSave" => self.weapon_save(args),
            "WeaponSheet" => self.weapon_sheet(args),
            "WeaponClips" => self.weapon_clips(args),
            "WeaponClippingBatch" => self.weapon_clipping_batch(args),
            _ => return None,
        })
    }

    fn invoke_authoring(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "GenerateSsf" => studio::exists_as_text(self.generate_ssf(args)),
            "ApplyEdits" => self.apply_edits(args),
            "Import" => studio::exists_as_text(self.import_obj(args)),
            "ConnectPoints" => self.connect_points(args),
            "ReadKeys" => self.read_keys(args),
            "VertexColorGet" => self.vertex_colors(args),
            "ResolveAsset" => self.resolve_asset(args),
            "GetTexture" => extras::get_texture(&self.runtime, &self.guard, args),
            "LoadOrderReport" => {
                extras::load_order_report(&self.runtime, &self.guard, &self.report_progress, args)
            }
            "LoadOrderReportProgress" => extras::load_order_report_progress(&self.report_progress),
            "RecalculateObjectBounds" => {
                extras::recalculate_object_bounds(&self.runtime, &self.guard, self.workspace.as_ref(), args)
            }
            "ExportGltf" => extras::export_gltf(&self.runtime, &self.guard, args),
            _ => return None,
        })
    }

    fn invoke_skin(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "SkinInfluences" => self.skin_influences(args),
            "SkinInfluencedBy" => self.skin_influenced_by(args),
            "SkinValidate" => self.skin_validate(args),
            "SkinBinding" => self.skin_binding(args),
            "SkinEdit" => self.skin_edit(args),
            "SkinToolOp" => self.skin_tool_op(args),
            _ => return None,
        })
    }

    fn invoke_collision_uv(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "CollisionInfo" => self.collision_info(args),
            "CollisionGeo" | "GetCollisionGeometry" => self.collision_geo(args),
            "GetCollisionLayers" => self.collision_layers(),
            "UvGet" => self.uv_get(args),
            "UvTransform" => studio::exists_as_text(self.uv_transform(args)),
            "UvOp" => self.uv_op(args),
            "BrowseForFile" => browse_file(self.dialogs.as_ref(), args),
            "BrowseForFolder" => browse_folder(self.dialogs.as_ref(), args),
            "BrowseForSave" => browse_save(self.dialogs.as_ref(), args),
            "OpenFolder" => self.open_folder(args),
            "StageDroppedFile" => self.stage_dropped_file(args),
            _ => return None,
        })
    }
}

impl RpcTarget for NifTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        self.invoke_inspect(method, args)
            .or_else(|| self.invoke_authoring(method, args))
            .or_else(|| self.invoke_skin(method, args))
            .or_else(|| self.invoke_cloth(method, args))
            .or_else(|| self.invoke_collision_uv(method, args))
            .or_else(|| self.invoke_studio(method, args))
            .or_else(|| self.invoke_mesh(method, args))
            .or_else(|| self.invoke_material(method, args))
            .or_else(|| self.invoke_collision_write(method, args))
            .or_else(|| self.invoke_slider(method, args))
            .or_else(|| self.invoke_vehicle(method, args))
            .unwrap_or_else(|| Err(RpcError::unknown_method("nif", method)))
    }
}

fn connect_point_json(p: &radicle_ffi::nif::NifConnectPoint) -> Value {
    json!({
        "parent": p.parent,
        "name": p.name,
        "rotation": p.rotation,
        "translation": p.translation,
        "scale": p.scale,
        "world": p.world_position,
    })
}

fn connect_points_json(points: &[radicle_ffi::nif::NifConnectPoint]) -> Value {
    Value::Array(points.iter().map(connect_point_json).collect())
}

fn ssf_reply(out: &Path, report: &Value) -> String {
    let mut dropped = 0;
    let mut lists = String::new();
    for (key, label) in [("unresolved_ids", "Unresolved"), ("ambiguous_ids", "Ambiguous")] {
        let ids: Vec<String> = report[key].as_array().into_iter().flatten().map(Value::to_string).collect();
        if !ids.is_empty() {
            dropped += ids.len();
            lists += &format!("\n{label} bone IDs: {}", ids.join(", "));
        }
    }
    let status = match dropped {
        0 => "ssf OK (in-process)".to_owned(),
        n => format!("ssf PARTIAL ({n} bone ids left out, in-process)"),
    };
    let shape = report["shape"].as_str().unwrap_or("");
    format!("{status}\nSaved: {}\nShape: {shape}{lists}", out.display())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;

    fn target() -> NifTarget {
        NifTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn ssf_reply_says_partial_when_bone_ids_are_left_out() {
        let report = json!({ "shape": "Arm", "unresolved_ids": [7, 9], "ambiguous_ids": [] });
        assert_eq!(
            ssf_reply(Path::new("a.ssf"), &report),
            "ssf PARTIAL (2 bone ids left out, in-process)\nSaved: a.ssf\nShape: Arm\nUnresolved bone IDs: 7, 9"
        );
        let clean = json!({ "shape": "Arm", "unresolved_ids": [], "ambiguous_ids": [] });
        assert_eq!(ssf_reply(Path::new("a.ssf"), &clean), "ssf OK (in-process)\nSaved: a.ssf\nShape: Arm");
    }

    #[test]
    fn get_texture_returns_empty_string_when_unavailable() {
        let t = target();
        assert_eq!(t.invoke("GetTexture", &[json!(""), json!("")]).unwrap(), json!(""));
        assert_eq!(
            t.invoke("GetTexture", &[json!("a.nif"), json!("textures/a.dds"), json!("")])
                .unwrap(),
            json!("")
        );
    }

    #[test]
    fn get_texture_reports_a_texture_it_cannot_decode() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let root = tempfile::tempdir().unwrap();
        std::fs::create_dir_all(root.path().join("textures")).unwrap();
        std::fs::write(root.path().join("textures").join("broken.dds"), b"not a dds").unwrap();
        let settings = Settings {
            data_folder: root.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = NifTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let error = t.invoke("GetTexture", &[json!(""), json!("broken.dds"), json!("")]).unwrap_err();
        assert_eq!(error.kind, "TextureDecodeFailed");
    }

    #[test]
    fn load_order_report_progress_tracks_counters() {
        let t = target();
        let raw = t.invoke("LoadOrderReportProgress", &[]).unwrap();
        let v: Value = serde_json::from_str(raw.as_str().unwrap()).unwrap();
        assert_eq!(v["done"], 0);
        assert_eq!(v["total"], 0);

        t.report_progress.reset(4);
        t.report_progress.finish_one();
        let raw2 = t.invoke("LoadOrderReportProgress", &[]).unwrap();
        let v2: Value = serde_json::from_str(raw2.as_str().unwrap()).unwrap();
        assert_eq!(v2["done"], 1);
        assert_eq!(v2["total"], 4);
    }

    #[test]
    fn recalculate_bounds_rejects_empty_plugin_and_invalid_json() {
        let t = target();
        assert_eq!(
            t.invoke("RecalculateObjectBounds", &[json!(" ")]).unwrap_err().kind,
            "InvalidArgument"
        );
        assert_eq!(
            t.invoke("RecalculateObjectBounds", &[json!("A.esp"), json!("not-json")])
                .unwrap_err()
                .kind,
            "InvalidArgument"
        );
    }

    #[test]
    fn recalculate_bounds_for_records_checks_keys_and_needs_sessions() {
        let t = target();
        let kind = |keys: &str| {
            t.invoke("RecalculateObjectBounds", &[json!("A.esp"), json!(keys), json!(true)]).unwrap_err().kind
        };
        assert_eq!(kind("[\"nokey\"]"), "InvalidFormKey");
        assert_eq!(kind(""), "HistoryUnavailable");
        assert_eq!(kind("[\"000800:A.esp\"]"), "HistoryUnavailable");
    }

    #[test]
    fn import_obj_never_replaces_its_source_obj() {
        let root = tempfile::tempdir().unwrap();
        let obj = root.path().join("mesh.obj");
        std::fs::write(&obj, b"obj").unwrap();
        let settings = Settings {
            output_folder: root.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let path = json!(obj.to_string_lossy());
        let null = Value::Null;
        let args = [path.clone(), path, null.clone(), null.clone(), null.clone(), null.clone(), null.clone(), null, json!(true)];

        assert_eq!(t.invoke("Import", &args).unwrap_err().kind, "OutputIsInput");
        assert_eq!(std::fs::read(&obj).unwrap(), b"obj");
    }

    #[test]
    fn import_obj_refuses_an_unknown_collision_or_mass() {
        let t = target();
        let call = |collision: Value, mass: Value| {
            let args = [json!("a.obj"), json!("a.nif"), json!(""), json!(""), json!(""), collision, json!(false), mass];
            t.invoke("Import", &args).unwrap_err().kind
        };
        assert_eq!(call(json!("sphere"), Value::Null), "InvalidCollision");
        assert_eq!(call(json!(7), Value::Null), "InvalidCollision");
        assert_eq!(call(json!("box"), json!("heavy")), "InvalidMass");
    }

    #[test]
    fn import_obj_writes_collision_mass_and_textures() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let root = tempfile::tempdir().unwrap();
        let obj = root.path().join("mesh.obj");
        std::fs::write(
            &obj,
            "v 0 0 0\nv 64 0 0\nv 0 64 0\nv 0 0 64\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n\
             f 1/1/1 2/2/1 3/3/1\nf 1/1/1 2/2/1 4/3/1\nf 1/1/1 3/2/1 4/3/1\nf 2/1/1 3/2/1 4/3/1\n",
        )
        .unwrap();
        let settings = Settings {
            output_folder: root.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = NifTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let out = root.path().join("out.nif");
        let args = [
            json!(obj.to_string_lossy()),
            json!(out.to_string_lossy()),
            json!(""),
            json!("textures/kept_d.dds"),
            json!("textures/kept_n.dds"),
            json!("hull"),
            json!(false),
            json!(5.0),
            json!(false),
        ];
        t.invoke("Import", &args).unwrap();
        let bytes = std::fs::read(&out).unwrap();
        for name in ["kept_d.dds", "kept_n.dds", "bhkPhysicsSystem"] {
            assert!(bytes.windows(name.len()).any(|w| w == name.as_bytes()), "{name}");
        }
    }

    #[test]
    fn object_bounds_preview_stays_clean_and_apply_is_undoable() {
        use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord as sub};
        use crate::workspace_session::SessionStore;
        use crate::workspace_target::WorkspaceTarget;

        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let obj = dir.path().join("box.obj");
        std::fs::write(
            &obj,
            "v 0 0 0\nv 64 0 0\nv 0 32 0\nv 0 0 16\nvt 0 0\nvt 1 0\nvt 0 1\nvn 0 0 1\n\
             f 1/1/1 2/2/1 3/3/1\nf 1/1/1 2/2/1 4/3/1\n",
        )
        .unwrap();
        std::fs::create_dir_all(dir.path().join("meshes/test")).unwrap();
        let nif = lib.nif_import_obj_file(&obj, "{}").unwrap();
        std::fs::write(dir.path().join("meshes/test/box.nif"), nif).unwrap();
        let hedr = [1.0f32.to_le_bytes(), 1u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
        let header = fixture_record(b"TES4", 0, 0, &sub(b"HEDR", &hedr));
        let stat = [sub(b"EDID", b"Box\0"), sub(b"MODL", b"test\\box.nif\0")].concat();
        let stats = fixture_group(*b"STAT", 0, fixture_record(b"STAT", 0, 0x820, &stat));
        let path = dir.path().join("Mod.esp");
        std::fs::write(&path, [header, stats].concat()).unwrap();
        let env = lib.load_env(&[&path]).unwrap();
        {
            let mut state = runtime.env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.env = Some(env);
        }
        let settings = Arc::new(RwLock::new(Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        }));
        let sessions = Arc::<SessionStore>::default();
        let workspace = || WorkspaceTarget::with_sessions(runtime.clone(), settings.clone(), sessions.clone());
        let files = workspace();
        let t = NifTarget::new(runtime.clone(), settings.clone()).with_workspace(workspace());
        let run = |apply: bool| -> Value {
            let args = [json!("Mod.esp"), json!(""), json!(apply)];
            let reply = t.invoke("RecalculateObjectBounds", &args).unwrap();
            serde_json::from_str(reply.as_str().unwrap()).unwrap()
        };
        let dirty = || sessions.lock().unwrap().values().any(|s| s.dirty_tracker.is_dirty());

        let preview = run(false);
        assert_eq!(preview["applied"], json!(false));
        assert_eq!(preview["changedCount"], json!(1));
        assert!(!dirty());
        assert_eq!(run(true)["written"], json!(1));
        assert!(dirty());
        files.invoke("Undo", &[json!("Mod.esp")]).unwrap();
        assert!(!dirty());
        assert_eq!(run(false)["changedCount"], json!(1));
    }

    #[test]
    fn skin_transfer_never_replaces_its_source_body() {
        let root = tempfile::tempdir().unwrap();
        let (outfit, body) = (root.path().join("outfit.nif"), root.path().join("body.nif"));
        std::fs::write(&outfit, b"outfit").unwrap();
        std::fs::write(&body, b"body").unwrap();
        let settings = Settings {
            output_folder: root.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let plan = json!({"block": 0, "source_block": 0, "method": "barycentric", "source_path": body.to_string_lossy()});
        let args = [json!(outfit.to_string_lossy()), json!(body.to_string_lossy()), json!("transfer"),
            json!(plan.to_string()), json!(true), json!("")];

        let reply = t.invoke("SkinToolOp", &args).unwrap();
        assert!(reply.as_str().unwrap().contains("OutputIsInput"), "{reply}");
        assert_eq!(std::fs::read(&body).unwrap(), b"body");
    }

    #[test]
    fn export_gltf_and_report_require_radicle_when_unloaded() {
        let t = target();
        assert_eq!(
            t.invoke("LoadOrderReport", &[json!(10)]).unwrap_err().kind,
            "RadicleUnavailable"
        );
        assert_eq!(
            t.invoke("ExportGltf", &[json!("a.nif"), json!("a.glb"), json!(true)])
                .unwrap_err()
                .kind,
            "NoAllowedRoots"
        );
    }
}
