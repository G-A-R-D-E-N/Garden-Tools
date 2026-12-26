use std::path::Path;

use serde_json::{json, Value};

use crate::nif_io::{json_arg, json_text, radicle_error, radicle_json, whole_number};
use crate::nif_target::studio::refuse_inputs;
use crate::nif_target::NifTarget;
use crate::rpc::{bool_arg, string_arg, RpcError};

fn cloth_index(args: &[Value], at: usize) -> Result<usize, RpcError> {
    whole_number(args.get(at), "cloth block", "InvalidArgument").map(|n| n as usize)
}

impl NifTarget {
    fn cloth_view(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text(self.open(string_arg(args, 0)).and_then(|(_, bytes, doc)| {
            let count = doc.cloth_count().map_err(|e| radicle_error("NifClothFailed", e))?;
            let mut view = if count == 0 {
                json!({ "cloths": [], "collidables": [] })
            } else {
                let ops = json_arg(args, 2, "cloth ops")?.to_string();
                radicle_json(doc.cloth_describe(cloth_index(args, 1)?, &ops), "NifClothFailed")?
            };
            view["blocks"] = json!(count);
            view["source"] = json!(crate::update_install::sha256_hex(&bytes));
            Ok(view)
        }))
    }

    fn cloth_simulate(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text(self.open(string_arg(args, 0)).and_then(|(_, _, doc)| {
            let ops = json_arg(args, 2, "cloth ops")?.to_string();
            let options = json_arg(args, 3, "preview options")?.to_string();
            radicle_json(doc.cloth_simulate(cloth_index(args, 1)?, &ops, &options), "NifClothFailed")
        }))
    }

    fn cloth_apply(&self, args: &[Value]) -> Result<Value, RpcError> {
        let index = cloth_index(args, 2)?;
        let ops = json_arg(args, 3, "cloth ops")?.to_string();
        let overwrite = bool_arg(args, 4);
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 1), overwrite)?;
        let bytes = doc.cloth_edit(index, &ops).map_err(|e| radicle_error("NifClothFailed", e))?;
        let source = Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 5))?;
        self.write_nif(&out, &bytes, Some(source), overwrite)?;
        Ok(json!({ "saved": out.to_string_lossy() }))
    }

    fn cloth_attach(&self, args: &[Value]) -> Result<Value, RpcError> {
        let overwrite = bool_arg(args, 3);
        let (donor_path, _, donor) = self.open(string_arg(args, 1))?;
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 2), overwrite)?;
        refuse_inputs(&out, &[&donor_path])?;
        let bytes = doc.cloth_attach(&donor).map_err(|e| radicle_error("NifClothFailed", e))?;
        let source = Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 4))?;
        self.write_nif(&out, &bytes, Some(source), overwrite)?;
        Ok(json!({ "saved": out.to_string_lossy() }))
    }

    fn cloth_generate(&self, args: &[Value]) -> Result<Value, RpcError> {
        let options = json_arg(args, 3, "cloth options")?.to_string();
        let overwrite = bool_arg(args, 5);
        let (donor_path, _, donor) = self.open(string_arg(args, 1))?;
        let (mesh_path, _, mesh) = self.open(string_arg(args, 2))?;
        let (out, doc) = self.open_for_write(string_arg(args, 0), string_arg(args, 4), overwrite)?;
        refuse_inputs(&out, &[&donor_path, &mesh_path])?;
        let bytes = doc.cloth_generate(&donor, &mesh, &options).map_err(|e| radicle_error("NifClothFailed", e))?;
        let source = Path::new(string_arg(args, 0).trim());
        self.require_unchanged(source, string_arg(args, 6))?;
        self.write_nif(&out, &bytes, Some(source), overwrite)?;
        Ok(json!({ "saved": out.to_string_lossy() }))
    }

    pub(crate) fn invoke_cloth(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "ClothView" => self.cloth_view(args),
            "ClothSimulate" => self.cloth_simulate(args),
            "ClothApply" => json_text(self.cloth_apply(args)),
            "ClothAttach" => json_text(self.cloth_attach(args)),
            "ClothGenerate" => json_text(self.cloth_generate(args)),
            _ => return None,
        })
    }
}
