use radicle_ffi::nif::{NifDoc, SkinBrushParams};
use serde_json::{json, Map, Value};

use crate::nif_io::{
    finite_f64, json_arg, json_text, radicle_error, radicle_json, refuse_backup_over, require_radicle,
    whole_number,
};
use crate::nif_target::{shape_index_for_block, NifTarget};
use crate::rpc::{bool_arg, string_arg, RpcError};


fn same_file(a: &std::path::Path, b: &std::path::Path) -> bool {
    matches!((std::fs::canonicalize(a), std::fs::canonicalize(b)), (Ok(x), Ok(y)) if x == y)
}

struct SkinData {
    shape: usize,
    bones: Vec<u8>,
    weights: Vec<f32>,
}

fn read_skin(doc: &NifDoc, block: u32) -> Result<SkinData, RpcError> {
    let shape = shape_index_for_block(doc, block)?;
    let (bones, weights) = doc
        .skin_read(block)
        .map_err(|e| radicle_error("NifSkinFailed", e))?;
    Ok(SkinData { shape, bones, weights })
}

fn skin_edit_reply(kind: &str, saved: &str, report: &Value) -> String {
    let mut reply = format!(
        "RESULT: skin edit {kind} OK (in-process)\nSaved: {saved}\nBlock: {}\nVertices changed: {}, largest weight change {}",
        report["block"], report["changed"], report["largest"]
    );
    if kind == "mirror_weights" {
        reply.push_str(&format!(
            "\nMirrored: {}, no partner vertex {}, ambiguous {}, no partner bone {}",
            report["mirrored"], report["no_partner_vertex"], report["ambiguous_vertex"], report["no_partner_bone"]
        ));
    }
    let skipped: Vec<&str> = report["skipped"].as_array().into_iter().flatten().filter_map(Value::as_str).collect();
    if !skipped.is_empty() {
        reply.push_str(&format!("\nSkipped bones: {}", skipped.join(", ")));
    }
    reply
}

/// Largest per-bone weight difference between two (bones, weights) records of one vertex.
fn largest_weight_change(old: (&[u8], &[f32]), new: (&[u8], &[f32])) -> f32 {
    let of = |record: (&[u8], &[f32]), bone: u8| -> f32 {
        record.0.iter().zip(record.1).filter(|(b, _)| **b == bone).map(|(_, w)| *w).sum()
    };
    old.0.iter().chain(new.0).map(|&bone| (of(new, bone) - of(old, bone)).abs()).fold(0.0, f32::max)
}

fn invalid_bind_transforms(doc: &NifDoc, block: u32) -> Result<Vec<String>, RpcError> {
    let mut errors = Vec::new();
    let shape = shape_index_for_block(doc, block)?;
    let bone_names = doc
        .shape_bone_names(shape)
        .map_err(|e| radicle_error("NifSkinFailed", e))?;
    for (idx, name) in bone_names.iter().enumerate() {
        let b = doc
            .shape_bone_transform(shape, idx)
            .map_err(|e| radicle_error("NifSkinFailed", e))?;
        let finite = b.center.iter().all(|v| v.is_finite())
            && b.radius.is_finite()
            && b.transform.rotation.iter().all(|v| v.is_finite())
            && b.transform.translation.iter().all(|v| v.is_finite())
            && b.transform.scale.is_finite();
        if !finite || b.transform.scale <= 0.0 {
            errors.push(format!("bone {idx} ({name}) has invalid bind transform"));
        }
    }
    Ok(errors)
}

fn add_report_errors(report: &mut Value, errors: Vec<String>) {
    if errors.is_empty() {
        return;
    }
    report["ok"] = json!(false);
    report["errors"] = json!(report["errors"].as_u64().unwrap_or(0) + errors.len() as u64);
    if let Some(findings) = report["findings"].as_array_mut() {
        for (at, what) in errors.into_iter().enumerate() {
            findings.insert(at, json!({ "level": "error", "where": "bind transform", "what": what }));
        }
    }
}

fn index_arg(args: &[Value], index: usize, label: &str) -> Result<u32, RpcError> {
    whole_number(args.get(index), label, "InvalidArgument")
}

fn named_mode(body: &Value, key: &str, names: &[(&str, u32)]) -> Result<u32, RpcError> {
    let text = body.get(key).and_then(Value::as_str).unwrap_or("");
    names
        .iter()
        .find(|(name, _)| *name == text)
        .map(|(_, code)| *code)
        .ok_or_else(|| {
            let allowed: Vec<&str> = names.iter().map(|(n, _)| *n).collect();
            RpcError::new("SkinToolFailed", format!("{key} must be one of {}", allowed.join(", ")))
        })
}

fn body_f32(body: &Value, key: &str, fallback: Option<f32>) -> Result<f32, RpcError> {
    match body.get(key) {
        None | Some(Value::Null) => {
            fallback.ok_or_else(|| RpcError::new("SkinToolFailed", format!("{key} is required")))
        }
        Some(v) => v
            .as_f64()
            .filter(|n| n.is_finite())
            .map(|n| n as f32)
            .ok_or_else(|| RpcError::new("SkinToolFailed", format!("{key} must be a finite number"))),
    }
}

impl NifTarget {
    pub(crate) fn skin_influences(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = index_arg(args, 1, "block")?;
        let vertex = index_arg(args, 2, "vertex")?;
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            radicle_json(doc.skin_influences_json(block, vertex), "NifSkinFailed")
        }))
    }

    pub(crate) fn skin_influenced_by(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = index_arg(args, 1, "block")?;
        let bone = index_arg(args, 2, "bone")? as i32;
        let minimum = finite_f64(args, 3, 0.01) as f32;
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            radicle_json(doc.skin_influenced_by_json(block, bone, minimum), "NifSkinFailed")
        }))
    }

    pub(crate) fn skin_validate(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = index_arg(args, 1, "block")?;
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            let mut report = radicle_json(doc.skin_report_json(block), "NifSkinFailed")?;
            add_report_errors(&mut report, invalid_bind_transforms(&doc, block)?);
            Ok(report)
        }))
    }

    pub(crate) fn skin_binding(&self, args: &[Value]) -> Result<Value, RpcError> {
        let wanted = match args.get(1) {
            None | Some(Value::Null) => None,
            Some(v) => Some(whole_number(Some(v), "block", "InvalidArgument")?),
        };
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            let skeleton = self.guard.validate_read_path(string_arg(args, 2))?;
            let tree = match string_arg(args, 3).trim() {
                "" => None,
                raw => Some(self.guard.validate_read_path(raw)?),
            };
            radicle_json(doc.skin_binding_json(wanted, &skeleton, tree.as_deref()), "NifSkinFailed")
        }))
    }

    pub(crate) fn skin_edit(&self, args: &[Value]) -> Result<Value, RpcError> {
        let kind = string_arg(args, 2);
        match kind {
            "set_influences" => {}
            "copy_bone" | "mirror_weights" => return self.skin_bone_edit(args, kind),
            _ => return Err(RpcError::new("InvalidArgument", "kind must be set_influences, copy_bone or mirror_weights")),
        }
        let block = index_arg(args, 3, "block")?;
        let vertex = index_arg(args, 4, "vertex")? as usize;
        let list = json_arg(args, 5, "influences")?;
        let list = list
            .as_array()
            .filter(|l| l.len() <= 4)
            .ok_or_else(|| RpcError::new("InvalidArgument", "influences must be a list of at most 4 {bone, weight} objects"))?;
        let mut record = ([0u8; 4], [0f32; 4]);
        for (slot, item) in list.iter().enumerate() {
            let bone = item.get("bone").and_then(Value::as_u64).and_then(|b| u8::try_from(b).ok());
            let weight = item.get("weight").and_then(Value::as_f64).filter(|w| w.is_finite());
            let (Some(bone), Some(weight)) = (bone, weight) else {
                return Err(RpcError::new("InvalidArgument", "each influence needs a bone from 0 to 255 and a numeric weight"));
            };
            record.0[slot] = bone;
            record.1[slot] = weight as f32;
        }
        let overwrite = bool_arg(args, 11);
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 1), overwrite)?;
        let mut skin = read_skin(&doc, block)?;
        if vertex * 4 >= skin.bones.len() {
            return Err(RpcError::new("InvalidArgument", format!("vertex {vertex} is out of range")));
        }
        let range = vertex * 4..vertex * 4 + 4;
        let largest = largest_weight_change((&skin.bones[range.clone()], &skin.weights[range.clone()]), (&record.0[..], &record.1[..]));
        skin.bones[range.clone()].copy_from_slice(&record.0);
        skin.weights[range].copy_from_slice(&record.1);
        let bytes = doc
            .skin_write(block, &skin.bones, &skin.weights)
            .map_err(|e| radicle_error("NifSkinFailed", e))?;
        let source = std::path::Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 12))?;
        self.write_nif(&out, &bytes, Some(source), overwrite)?;
        let changed = u32::from(largest > 0.0);
        Ok(Value::String(format!(
            "RESULT: skin edit {kind} OK (in-process)\nSaved: {}\nBlock: {block}\nVertices changed: {changed}, largest weight change {largest}",
            out.display()
        )))
    }

    fn skin_bone_edit(&self, args: &[Value], kind: &str) -> Result<Value, RpcError> {
        let arg = |index: usize| args.get(index).cloned().unwrap_or(Value::Null);
        let request = json!({
            "op": "skin_edit",
            "kind": kind,
            "block": index_arg(args, 3, "block")?,
            "from_bone": arg(6),
            "to_bone": arg(7),
            "keep_source": arg(8),
            "lane": arg(9),
            "from_positive_side": arg(10),
        })
        .to_string();
        let overwrite = bool_arg(args, 11);
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 1), overwrite)?;
        let (bytes, report) = doc.block_op(&request).map_err(|e| radicle_error("NifSkinFailed", e))?;
        let report: Value = serde_json::from_str(&report)
            .map_err(|e| RpcError::new("NifSkinFailed", format!("radicle.dll returned a bad report: {e}")))?;
        let source = std::path::Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 12))?;
        self.write_nif(&out, &bytes, Some(source), overwrite)?;
        Ok(Value::String(skin_edit_reply(kind, &out.to_string_lossy(), &report)))
    }

    pub(crate) fn skin_tool_op(&self, args: &[Value]) -> Result<Value, RpcError> {
        let op = string_arg(args, 2).to_string();
        let parsed = json_arg(args, 3, "skin tool arguments");
        let outcome = parsed.and_then(|body| match op.as_str() {
            "brush" => self.skin_brush(args, &body),
            "transfer" => self.skin_transfer(args, &body),
            "remap_read" | "remap_validate" | "osp_read" | "osd_read" => self.skin_file_op(args, &op, body, false),
            "remap_create" | "remap_write" | "osd_apply" | "skin_paint" | "segment_paint" => {
                self.skin_file_op(args, &op, body, true)
            }
            other => Err(RpcError::new("InvalidArgument", format!("unknown SkinToolOp '{other}'"))),
        });
        json_text(outcome)
    }

    fn skin_file_op(&self, args: &[Value], op: &str, mut request: Value, writes: bool) -> Result<Value, RpcError> {
        let fields = request
            .as_object_mut()
            .ok_or_else(|| RpcError::new("SkinToolFailed", "skin tool arguments must be a JSON object"))?;
        let mut read = Vec::new();
        for key in ["path", "osd_path", "osp_path"] {
            if let Some(raw) = fields.get(key).and_then(Value::as_str) {
                let checked = self.guard.validate_read_file(raw)?;
                read.push(checked.clone());
                fields.insert(key.into(), json!(checked.to_string_lossy()));
            }
        }
        fields.insert("op".into(), json!(op));
        let input = string_arg(args, 0);
        let overwrite = bool_arg(args, 4);
        // Constraint: a stroke replayed from a scratch copy still checks the file it came from.
        let origin = if writes { self.optional_input(args, 6)? } else { None };
        let (out, doc) = if writes {
            let secondary: Vec<&std::path::Path> = read.iter().map(std::path::PathBuf::as_path).collect();
            refuse_backup_over(std::path::Path::new(string_arg(args, 1).trim()), &secondary)?;
            let (out, doc) = self.open_for_write(input, string_arg(args, 1), overwrite)?;
            (Some(out), doc)
        } else {
            (None, self.open(input)?.2)
        };
        let (bytes, report) = doc.block_op(&request.to_string()).map_err(|e| radicle_error("SkinToolFailed", e))?;
        let mut report: Value = serde_json::from_str(&report)
            .map_err(|e| RpcError::new("SkinToolFailed", format!("radicle.dll returned a bad report: {e}")))?;
        let mut saved = String::new();
        // Constraint: no bytes means nothing changed, so nothing is written.
        if let Some(out) = out.filter(|_| !bytes.is_empty()) {
            let source = std::path::Path::new(input.trim());
            self.require_unchanged(origin.as_deref().unwrap_or(source), string_arg(args, 5))?;
            self.write_nif(&out, &bytes, Some(source), overwrite)?;
            saved = out.to_string_lossy().into_owned();
        }
        report["ok"] = json!(true);
        report["block"] = request["block"].clone();
        report["saved"] = json!(saved);
        Ok(report)
    }

    fn skin_brush(&self, args: &[Value], body: &Value) -> Result<Value, RpcError> {
        let block = body
            .get("block")
            .and_then(Value::as_u64)
            .and_then(|b| u32::try_from(b).ok())
            .ok_or_else(|| RpcError::new("SkinToolFailed", "block must be a block index"))?;
        let mode = named_mode(body, "mode", &[("add", 0), ("subtract", 1), ("replace", 2), ("smooth", 3)])?;
        let falloff = named_mode(body, "falloff", &[("smoothstep", 0), ("linear", 1), ("constant", 2)])?;
        let center: Vec<f32> = body
            .get("center")
            .and_then(Value::as_array)
            .filter(|c| c.len() == 3)
            .and_then(|c| c.iter().map(|n| n.as_f64().filter(|n| n.is_finite()).map(|n| n as f32)).collect())
            .ok_or_else(|| RpcError::new("SkinToolFailed", "center must be three numbers"))?;
        let bone = match body.get("bone") {
            None | Some(Value::Null) if mode == 3 => 0,
            other => other
                .and_then(Value::as_u64)
                .and_then(|b| u32::try_from(b).ok())
                .filter(|b| *b <= 255)
                .ok_or_else(|| RpcError::new("SkinToolFailed", "bone is required and must be from 0 to 255"))?,
        };
        let locked: Vec<u8> = body
            .get("locked")
            .and_then(Value::as_array)
            .map(|l| l.iter().filter_map(|b| b.as_u64().and_then(|b| u8::try_from(b).ok())).collect())
            .unwrap_or_default();
        let radius = body_f32(body, "radius", None)?;
        let strength = body_f32(body, "strength", Some(1.0))?;
        let target = body_f32(body, "target", Some(1.0))?;
        let dry_run = body.get("dry_run").and_then(Value::as_bool).unwrap_or(false);

        let (out, doc) = if dry_run {
            let (_, _, doc) = self.open(string_arg(args, 0))?;
            (None, doc)
        } else {
            let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 1), bool_arg(args, 4))?;
            (Some(out), doc)
        };
        let skin = read_skin(&doc, block)?;
        let lib = require_radicle(&self.runtime)?;
        let positions = doc.shape_positions(skin.shape).map_err(|e| radicle_error("NifSkinFailed", e))?;
        let triangles = doc.shape_triangles(skin.shape).map_err(|e| radicle_error("NifSkinFailed", e))?;
        let result = lib
            .nif_skin_brush(&SkinBrushParams {
                positions: &positions,
                triangles: &triangles,
                bones: &skin.bones,
                weights: &skin.weights,
                mode,
                falloff,
                center: [center[0], center[1], center[2]],
                radius,
                strength,
                bone,
                target,
                locked_bones: &locked,
            })
            .map_err(|e| radicle_error("SkinToolFailed", e))?;
        let mut reply = Map::new();
        reply.insert("in_reach".into(), json!(result.in_reach));
        reply.insert("changed".into(), json!(result.changed));
        reply.insert("skipped".into(), json!(result.skipped));
        reply.insert("max_weight_change".into(), json!(result.max_weight_change));
        if let Some(out) = out {
            let bytes = doc
                .skin_write(block, &result.bones, &result.weights)
                .map_err(|e| radicle_error("SkinToolFailed", e))?;
            let source = std::path::Path::new(string_arg(args, 0).trim());
            self.require_unchanged(source, string_arg(args, 5))?;
            self.write_nif(&out, &bytes, Some(source), bool_arg(args, 4))?;
            reply.insert("saved".into(), json!(out.to_string_lossy()));
        }
        Ok(Value::Object(reply))
    }

    fn skin_transfer(&self, args: &[Value], body: &Value) -> Result<Value, RpcError> {
        let block_of = |key: &str| {
            body.get(key)
                .and_then(Value::as_u64)
                .and_then(|b| u32::try_from(b).ok())
                .ok_or_else(|| RpcError::new("SkinToolFailed", format!("{key} must be a block index")))
        };
        let (target_block, source_block) = (block_of("block")?, block_of("source_block")?);
        let method = named_mode(body, "method", &[("nearest_vertex", 0), ("barycentric", 1)])?;
        let max_distance = body_f32(body, "max_distance", Some(0.0))?;
        let source_raw = body.get("source_path").and_then(Value::as_str).unwrap_or("");
        let (path, target_bytes) = self.guard.read_input(string_arg(args, 0))?;
        let (source_path, source_bytes) = self.guard.read_input(source_raw)?;
        let out = self.guard.prepare_output(string_arg(args, 1), Some(&path), bool_arg(args, 4))?;
        // Constraint: the result is the target's mesh, so writing it over the source body would lose that body.
        if same_file(&out, &source_path) && !same_file(&path, &source_path) {
            return Err(RpcError::new("OutputIsInput", "Refusing to write over the source body; nothing was written"));
        }
        refuse_backup_over(&out, &[&source_path])?;
        let lib = require_radicle(&self.runtime)?;
        let result = lib
            .nif_skin_transfer(&source_bytes, source_block, &target_bytes, target_block, method, max_distance)
            .map_err(|e| radicle_error("SkinToolFailed", e))?;
        self.require_unchanged(&path, string_arg(args, 5))?;
        self.write_nif(&out, &result.bytes, Some(&path), bool_arg(args, 4))?;
        Ok(json!({
            "transferred": result.transferred,
            "out_of_reach": result.out_of_reach,
            "unmapped": result.unmapped,
            "saved": out.to_string_lossy(),
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::{largest_weight_change, skin_edit_reply};
    use crate::nif_target::NifTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use serde_json::json;
    use std::sync::{Arc, RwLock};

    #[test]
    fn skin_tool_file_paths_outside_the_roots_are_refused() {
        let target = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())));
        let args = [json!("a.nif"), json!(""), json!("osd_read"), json!("{\"path\":\"C:/elsewhere/a.osd\"}")];
        let reply = target.skin_tool_op(&args).unwrap();
        assert!(reply.as_str().unwrap().contains("AllowedRoots"), "{reply}");
    }

    #[test]
    fn mirror_reply_has_the_lines_the_skin_panel_parses() {
        let report = json!({ "block": 1, "changed": 2, "largest": 0.5, "mirrored": 2, "no_partner_vertex": 1,
            "ambiguous_vertex": 0, "no_partner_bone": 0, "skipped": ["A", "B"] });
        assert_eq!(
            skin_edit_reply("mirror_weights", "a.nif", &report),
            "RESULT: skin edit mirror_weights OK (in-process)\nSaved: a.nif\nBlock: 1\n\
             Vertices changed: 2, largest weight change 0.5\n\
             Mirrored: 2, no partner vertex 1, ambiguous 0, no partner bone 0\nSkipped bones: A, B"
        );
    }

    #[test]
    fn weight_change_is_compared_per_bone_not_per_slot() {
        let old = (&[1u8, 2, 0, 0][..], &[0.75f32, 0.25, 0.0, 0.0][..]);
        let swapped = (&[2u8, 1, 0, 0][..], &[0.25f32, 0.75, 0.0, 0.0][..]);
        assert_eq!(largest_weight_change(old, swapped), 0.0);
        let moved = (&[1u8, 3, 0, 0][..], &[0.75f32, 0.25, 0.0, 0.0][..]);
        assert_eq!(largest_weight_change(old, moved), 0.25);
    }
}
