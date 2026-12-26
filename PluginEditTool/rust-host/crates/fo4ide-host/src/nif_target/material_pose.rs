use std::io::Write;

use radicle_ffi::nif::NifDoc;
use serde_json::{json, Value};
use tempfile::{NamedTempFile, TempPath};

use super::studio::{arg, parse_report};
use super::extras;
use super::state::{shape_index_for_block, NifTarget};
use crate::nif_io::{block_arg, json_text, radicle_error, require_radicle};
use crate::rpc::{string_arg, RpcError};

fn missing_reply(op: &str, shape: u32, material: &str, source: &str) -> Value {
    if op == "compare" {
        json!({ "shape": shape, "material": material, "found": false, "format": "", "mismatches": [] })
    } else {
        json!({ "shape": shape, "material": material, "found": false, "edits": [], "source": source })
    }
}

fn link_reply(op: &str, report: &Value, shape: u32, material: &str, source: &str) -> Value {
    // Constraint: Radicle echoes the temporary file it was given as `material`; reply with the shape's own name.
    let mut reply = missing_reply(op, shape, material, source);
    reply["found"] = json!(true);
    if op == "compare" {
        reply["format"] = json!(report["format"].as_str().unwrap_or_default().to_ascii_uppercase());
        reply["mismatches"] = report["mismatches"].clone();
    } else {
        reply["edits"] = report["edits"].clone();
        let slots = &report["missing_texture_set_slots"];
        if slots.as_array().is_some_and(|s| !s.is_empty()) {
            reply["textureSet"] = slots.clone();
        }
    }
    reply
}

impl NifTarget {
    fn material_shapes(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, _, doc) = self.open(string_arg(args, 0))?;
        let request = json!({ "op": "shapes", "material": string_arg(args, 1) }).to_string();
        let report = doc
            .material_link(&request)
            .map_err(|e| radicle_error("NifMaterialLinkFailed", e))?;
        parse_report(&report)
    }

    fn material_file(
        &self,
        doc: &NifDoc,
        nif_path: &str,
        material: &str,
        texture_root: &str,
    ) -> Result<Option<TempPath>, RpcError> {
        if material.trim().is_empty() {
            return Ok(None);
        }
        let request = json!({ "op": "shapes", "material": material }).to_string();
        let report = doc
            .material_link(&request)
            .map_err(|e| radicle_error("NifMaterialLinkFailed", e))?;
        let report = parse_report(&report)?;
        let relative = report["material"].as_str().unwrap_or_default();
        let read = |rel: &str| {
            extras::read_nif_texture_bytes(&self.runtime, &self.guard, nif_path, rel, texture_root)
        };
        let found = read(relative).or_else(|| read(&format!("materials\\{relative}")));
        let Some(bytes) = found else {
            return Ok(None);
        };
        let staged = NamedTempFile::new().and_then(|mut file| {
            file.write_all(&bytes)?;
            Ok(file.into_temp_path())
        });
        staged
            .map(Some)
            .map_err(|e| RpcError::new("WriteFailed", format!("Could not stage the material file: {e}")))
    }

    fn material_report(&self, args: &[Value], op: &str) -> Result<Value, RpcError> {
        let nif_path = string_arg(args, 0);
        let (path, _, doc) = self.open(nif_path)?;
        let shape = block_arg(args, 1, "shape block")?;
        let material = doc
            .shape_material(shape_index_for_block(&doc, shape)?)
            .map_err(|e| radicle_error("NifParseFailed", e))?;
        let source = require_radicle(&self.runtime)?
            .nif_file_sha256(&path)
            .map_err(|e| radicle_error("NifReadFailed", e))?;
        let Some(file) = self.material_file(&doc, nif_path, &material, string_arg(args, 2))? else {
            return Ok(missing_reply(op, shape, &material, &source));
        };
        let request = json!({ "op": op, "shape": shape, "material_file": file.to_string_lossy() }).to_string();
        let report = doc
            .material_link(&request)
            .map_err(|e| radicle_error("NifMaterialLinkFailed", e))?;
        Ok(link_reply(op, &parse_report(&report)?, shape, &material, &source))
    }

    fn pose_list(&self, args: &[Value]) -> Result<Value, RpcError> {
        let library = self.guard.validate_read_file(string_arg(args, 0))?;
        let nif_path = string_arg(args, 1);
        if nif_path.trim().is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "PoseList needs a NIF path: Radicle lists poses against a loaded NIF",
            ));
        }
        let (_, _, doc) = self.open(nif_path)?;
        let request = json!({ "pose_path": library.to_string_lossy(), "block": arg(args, 2) }).to_string();
        let report = doc.pose_list(&request).map_err(|e| radicle_error("NifReadFailed", e))?;
        parse_report(&report)
    }

    pub(super) fn invoke_material(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(json_text(match method {
            "MaterialShapes" => self.material_shapes(args),
            "MaterialCompare" => self.material_report(args, "compare"),
            "MaterialTextureEdits" => self.material_report(args, "texture_edits"),
            "PoseList" => self.pose_list(args),
            _ => return None,
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::nif_target::studio::tests::target_in;
    use crate::rpc::RpcTarget;

    #[test]
    fn replies_name_the_shapes_material_not_the_staged_file() {
        let compare = json!({ "material": "C:\\tmp\\x", "format": "bgsm", "mismatches": [] });
        assert_eq!(
            link_reply("compare", &compare, 4, "a.bgsm", "sha"),
            json!({ "shape": 4, "material": "a.bgsm", "found": true, "format": "BGSM", "mismatches": [] })
        );
        let edits = json!({ "material": "C:\\tmp\\x", "edits": [], "missing_texture_set_slots": [] });
        assert_eq!(
            link_reply("texture_edits", &edits, 4, "a.bgsm", "sha"),
            json!({ "shape": 4, "material": "a.bgsm", "found": true, "edits": [], "source": "sha" })
        );
    }

    #[test]
    fn pose_list_without_a_nif_says_why() {
        let root = tempfile::tempdir().unwrap();
        let library = root.path().join("poses.xml");
        std::fs::write(&library, b"<poses/>").unwrap();
        let reply = target_in(root.path())
            .invoke("PoseList", &[json!(library.to_string_lossy()), Value::Null])
            .unwrap();
        assert!(reply.as_str().unwrap().contains("PoseList needs a NIF path"), "{reply}");
    }
}
