use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use super::studio::{arg, exists_as_text, parse_report, refuse_inputs, saved_reply};
use super::state::NifTarget;
use crate::nif_io::{json_arg, radicle_error, refuse_backup_over};
use crate::rpc::{bool_arg, string_arg, RpcError};

// Constraint: Radicle also serves read-only ops whose bytes must never be written over the NIF.
const BLOCK_OPS: [&str; 11] = [
    "duplicate_block",
    "append_child",
    "sort_children_by_name",
    "merge_nif_into",
    "bake_shape_transforms",
    "join_shapes",
    "separate_shape",
    "separate_by_bone",
    "apply_pose",
    "set_keys",
    "reparent_block",
];

fn shape_request(args: &[Value]) -> Result<Value, RpcError> {
    let blocks = json_arg(args, 3, "blocks")?;
    let block = match blocks.as_array().map(Vec::as_slice) {
        Some([only]) => only.clone(),
        _ => Value::Null,
    };
    Ok(json!({
        "op": string_arg(args, 2),
        "blocks": blocks,
        "block": block,
        "crease_degrees": arg(args, 4),
        "ratio": arg(args, 6),
        "max_influences": arg(args, 7),
        "prune_threshold": arg(args, 8),
        "source_block": arg(args, 9),
        "tris": arg(args, 10),
        "distance": arg(args, 11),
        "loop_a": arg(args, 12),
        "loop_b": arg(args, 13),
        "normal": arg(args, 14),
        "offset": arg(args, 15),
        "edges": arg(args, 16),
        "width": arg(args, 17),
    }))
}

fn listed(value: &Value, separator: &str) -> String {
    let items: Vec<String> = value
        .as_array()
        .into_iter()
        .flatten()
        .map(|item| item.as_str().map_or_else(|| item.to_string(), str::to_owned))
        .collect();
    if items.is_empty() {
        "none".to_owned()
    } else {
        items.join(separator)
    }
}

fn count(report: &Value, key: &str) -> u64 {
    report[key].as_u64().unwrap_or(0)
}

fn counts_line(report: &Value, separator: &str, triangles: &str) -> String {
    format!(
        "\nVertices: {} -> {}{separator}{triangles}: {} -> {}",
        count(report, "vertices_before"),
        count(report, "vertices_after"),
        count(report, "triangles_before"),
        count(report, "triangles_after"),
    )
}

fn shape_reply(out: &Path, op: &str, report: &Value, block: &Value, verify: &str, failed: usize) -> Value {
    // Constraint: model op reports carry no `changed` list; the edited block is the requested one.
    let changed = report.get("changed").cloned().unwrap_or_else(|| json!([block]));
    let mut text = format!(
        "Changed blocks: {}\nSkipped: {}",
        listed(&changed, ", "),
        listed(&report["skipped"], "; "),
    );
    for warning in report["warnings"].as_array().into_iter().flatten().filter_map(Value::as_str) {
        text += &format!("\nWarning: {warning}");
    }
    text += &counts_line(report, ", ", "triangles");
    if let Some(error) = report["max_error"].as_f64().filter(|e| *e > 0.0) {
        text += &format!("\nMax vertex displacement: {error:.6}");
    }
    if count(report, "vertices_changed") > 0 {
        text += &format!(
            "\nWeights changed on {} vertices, largest change {:.6}",
            count(report, "vertices_changed"),
            report["max_weight_change"].as_f64().unwrap_or(0.0),
        );
    }
    if op == "knife_plane" {
        text += &format!(
            "\nKnife pieces: {} added, {} zero-area dropped",
            count(report, "triangles_added"),
            count(report, "degenerate_dropped"),
        );
    }
    text += &format!("\n{verify}");
    saved_reply(&format!("shape op {op}"), out, &text, failed)
}

fn pose_detail(report: &Value) -> Result<String, RpcError> {
    let pose = &report["report"];
    let detail = format!(
        "\nApplied: {}\nUnknown pose bones: {}\nUnposed skin bones: {}",
        count(pose, "applied"),
        listed(&pose["unknown_pose_bones"], ", "),
        listed(&pose["unposed_bones"], ", "),
    );
    if count(pose, "applied") == 0 {
        return Err(RpcError::new("NifEditFailed", format!("Nothing posed.{detail}")));
    }
    Ok(detail)
}

fn bake_detail(report: &Value) -> Result<String, RpcError> {
    let baked = report["baked"].as_array().is_some_and(|b| !b.is_empty());
    let mut detail = String::new();
    if baked {
        detail = format!("\nBaked: {}", listed(&report["baked"], ", "));
    }
    for skipped in report["skipped"].as_array().into_iter().flatten().filter_map(Value::as_str) {
        detail += &format!("\nSkipped: {skipped}");
    }
    if !baked {
        return Err(RpcError::new("NifEditFailed", format!("Nothing baked.{detail}")));
    }
    Ok(detail)
}

fn block_detail(op: &str, report: &Value) -> Result<String, RpcError> {
    Ok(match op {
        "join_shapes" => format!(
            "\nTarget: {}\nRemoved: {}{}",
            count(report, "target"),
            listed(&report["removed"], ", "),
            counts_line(report, "\n", "Triangles"),
        ),
        "separate_shape" | "separate_by_bone" => format!("\nShapes: {}", listed(&report["blocks"], ", ")),
        "apply_pose" => pose_detail(report)?,
        "set_keys" => format!("\nChannel: {}\nKeys: {}", report["channel"].as_str().unwrap_or(""), count(report, "keys")),
        "bake_shape_transforms" => bake_detail(report)?,
        _ => String::new(),
    })
}

impl NifTarget {
    fn shape_op(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = shape_request(args)?;
        let input = string_arg(args, 0);
        let overwrite = bool_arg(args, 5);
        let expected_path = self.optional_input(args, 18)?;
        let (out, doc) = self.open_edit(input, string_arg(args, 1), overwrite)?;
        let (bytes, report) = doc
            .shape_op(&request.to_string())
            .map_err(|e| radicle_error("NifShapeOpFailed", e))?;
        let report = parse_report(&report)?;
        let checked = expected_path.unwrap_or_else(|| PathBuf::from(input.trim()));
        refuse_backup_over(&out, &[&checked])?;
        self.require_unchanged(&checked, string_arg(args, 19))?;
        let (verify, failed) = self.write_and_verify(&out, &bytes, Some(&checked), overwrite)?;
        Ok(shape_reply(&out, string_arg(args, 2), &report, &request["block"], &verify, failed))
    }

    fn block_op(&self, args: &[Value]) -> Result<Value, RpcError> {
        let op = string_arg(args, 1);
        if !BLOCK_OPS.contains(&op) {
            let valid = BLOCK_OPS.join(", ");
            return Err(RpcError::new("InvalidBlockOp", format!("Unknown block op '{op}'. Valid ops: {valid}")));
        }
        let donor = self.optional_input(args, 4)?;
        let pose = self.optional_input(args, 10)?;
        let request = json!({
            "op": op,
            "block": arg(args, 2),
            "child": arg(args, 3),
            "donor_path": donor.as_ref().map(|p| p.to_string_lossy()),
            "blocks": arg(args, 5),
            "groups": arg(args, 9),
            "pose_path": pose.as_ref().map(|p| p.to_string_lossy()),
            "pose": arg(args, 11),
            "channel": arg(args, 12),
            "interpolation": arg(args, 13),
            "keys": arg(args, 14),
        })
        .to_string();
        let input = string_arg(args, 0);
        let overwrite = bool_arg(args, 8);
        let (out, doc) = self.open_edit(input, string_arg(args, 6), overwrite)?;
        let secondary: Vec<&Path> = donor.iter().chain(pose.iter()).map(PathBuf::as_path).collect();
        refuse_inputs(&out, &secondary)?;
        let (bytes, report) = doc.block_op(&request).map_err(|e| radicle_error("NifEditFailed", e))?;
        let detail = block_detail(op, &parse_report(&report)?)?;
        self.require_unchanged(Path::new(input.trim()), string_arg(args, 7))?;
        self.write_nif(&out, &bytes, Some(Path::new(input.trim())), overwrite)?;
        Ok(Value::String(format!("{op} OK (in-process)\nSaved: {}{detail}", out.display())))
    }

    pub(super) fn invoke_mesh(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "ShapeOp" => exists_as_text(self.shape_op(args)),
            "BlockOp" => exists_as_text(self.block_op(args)),
            _ => return None,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::super::studio::tests::target_in;
    use super::*;
    use crate::rpc::RpcTarget;

    #[test]
    fn shape_request_names_the_single_block_only_when_there_is_one() {
        let mut args = vec![json!("a.nif"), json!("b.nif"), json!("recalc_normals"), json!("[4]"), json!(180)];
        let request = shape_request(&args).unwrap();
        assert_eq!(request["block"], json!(4));
        assert_eq!(request["blocks"], json!([4]));
        assert_eq!(request["crease_degrees"], json!(180));
        args[3] = json!("[4,5]");
        assert_eq!(shape_request(&args).unwrap()["block"], Value::Null);
    }

    #[test]
    fn shape_reply_has_the_lines_the_panel_parses() {
        let report = json!({
            "vertices_before": 8, "vertices_after": 6, "triangles_before": 4, "triangles_after": 4,
            "changed": [3, 7], "skipped": [], "warnings": ["thin"], "max_error": 0.5,
            "vertices_changed": 2, "max_weight_change": 0.25,
        });
        let weld = |failed| shape_reply(Path::new("o.nif"), "weld_vertices", &report, &Value::Null, "checks", failed);
        assert_eq!(
            weld(0),
            json!("RESULT: shape op weld_vertices OK (in-process)\nSaved: o.nif\nChanged blocks: 3, 7\nSkipped: none\
             \nWarning: thin\nVertices: 8 -> 6, triangles: 4 -> 4\nMax vertex displacement: 0.500000\
             \nWeights changed on 2 vertices, largest change 0.250000\nchecks")
        );
        let unclean = weld(1);
        let unclean = unclean.as_str().unwrap();
        assert!(
            unclean.starts_with("RESULT: shape op weld_vertices PUBLISHED WITH FAILED CHECKS (in-process)\nSaved: o.nif\n"),
            "{unclean}"
        );
        let knife = json!({ "triangles_added": 2, "degenerate_dropped": 1 });
        let reply = shape_reply(Path::new("o.nif"), "knife_plane", &knife, &json!(4), "checks", 0);
        let reply = reply.as_str().unwrap();
        assert!(reply.contains("Changed blocks: 4\n"), "{reply}");
        assert!(reply.ends_with("Knife pieces: 2 added, 1 zero-area dropped\nchecks"), "{reply}");
    }

    #[test]
    fn empty_pose_and_bake_results_are_errors() {
        let posed = json!({ "report": { "applied": 2, "unknown_pose_bones": ["x"], "unposed_bones": [] } });
        assert_eq!(
            block_detail("apply_pose", &posed).unwrap(),
            "\nApplied: 2\nUnknown pose bones: x\nUnposed skin bones: none"
        );
        let unposed = json!({ "report": { "applied": 0 } });
        assert!(block_detail("apply_pose", &unposed).unwrap_err().message.starts_with("Nothing posed."));
        let unbaked = json!({ "baked": [], "skipped": ["3: skinned"] });
        assert_eq!(
            block_detail("bake_shape_transforms", &unbaked).unwrap_err().message,
            "Nothing baked.\nSkipped: 3: skinned"
        );
    }

    #[test]
    fn block_op_refuses_unlisted_ops_and_leaves_the_file_alone() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let source = root.path().join("a.nif");
        std::fs::write(&source, b"original").unwrap();
        for op in ["segment_ssf", "get_keys", "remove_block", "create_texture_set", "attach_alpha", ""] {
            let args = [json!(source.to_string_lossy()), json!(op), json!(1)];
            let err = target.invoke("BlockOp", &args).unwrap_err();
            assert_eq!(err.kind, "InvalidBlockOp", "{op}");
        }
        assert_eq!(std::fs::read(&source).unwrap(), b"original");
        assert_eq!(std::fs::read_dir(root.path()).unwrap().count(), 1);
    }

    #[test]
    fn set_keys_reply_has_the_lines_the_key_panel_parses() {
        assert_eq!(
            block_detail("set_keys", &json!({ "channel": "scale", "keys": 2 })).unwrap(),
            "\nChannel: scale\nKeys: 2"
        );
    }
}
