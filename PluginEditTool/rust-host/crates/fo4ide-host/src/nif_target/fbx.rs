use std::path::Path;

use serde_json::{json, Value};

use super::state::NifTarget;
use super::studio::{arg, parse_report, refuse_inputs, require_extension, saved_reply};
use crate::file_guard::read_bounded_file;
use crate::nif_io::{radicle_error, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};

pub(super) fn warning_lines(report: &str) -> Result<String, RpcError> {
    let report = parse_report(report)?;
    Ok(report["warnings"]
        .as_array()
        .into_iter()
        .flatten()
        .filter_map(Value::as_str)
        .map(|warning| format!("\nWarning: {warning}"))
        .collect())
}

impl NifTarget {
    pub(super) fn import_fbx(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output = string_arg(args, 1).trim();
        require_extension(output, "nif")?;
        let (fbx_path, fbx) = self.guard.read_input(string_arg(args, 0))?;
        let skeleton_path = self.optional_input(args, 6)?;
        let skeleton = match &skeleton_path {
            Some(path) => read_bounded_file(path)?,
            None => Vec::new(),
        };
        let overwrite = bool_arg(args, 7);
        let out = self.guard.prepare_output(output, Some(&fbx_path), overwrite)?;
        let inputs: Vec<&Path> = std::iter::once(fbx_path.as_path()).chain(skeleton_path.as_deref()).collect();
        refuse_inputs(&out, &inputs)?;
        let options = json!({
            "material": arg(args, 2),
            "tex_diffuse": arg(args, 3),
            "tex_normal": arg(args, 4),
            "collision": arg(args, 5),
            "up_axis": arg(args, 8),
            "yaw": arg(args, 9),
            "drop_to_ground": bool_arg(args, 10),
        })
        .to_string();
        let (bytes, report) = require_radicle(&self.runtime)?
            .nif_fbx_import(&fbx, &skeleton, &options)
            .map_err(|e| radicle_error("NifImportFailed", e))?;
        let warnings = warning_lines(&report)?;
        let (verify, failed) = self.write_and_verify(&out, &bytes, None, overwrite)?;
        Ok(saved_reply("import FBX", &out, &format!("{verify}{warnings}"), failed))
    }

    pub(super) fn export_fbx(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output = string_arg(args, 1).trim();
        require_extension(output, "fbx")?;
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let overwrite = bool_arg(args, 2);
        let out = self.guard.prepare_output(output, Some(&path), overwrite)?;
        refuse_inputs(&out, &[&path])?;
        let lib = require_radicle(&self.runtime)?;
        let doc = lib.nif_open(&bytes).map_err(|e| radicle_error("NifParseFailed", e))?;
        let (fbx, report) = doc.export_fbx().map_err(|e| radicle_error("NifExportFailed", e))?;
        let warnings = warning_lines(&report)?;
        self.guard.write_output(&out, &fbx, overwrite)?;
        Ok(Value::String(format!(
            "RESULT: fbx export OK\nSaved: {}\nBytes: {}{warnings}",
            out.display(),
            fbx.len()
        )))
    }
}

#[cfg(test)]
mod tests {
    use std::fs;

    use serde_json::json;

    use super::super::studio::tests::target_in;
    use crate::rpc::RpcTarget;

    // Regression: an FBX method that writes a wrong extension or replaces a file without overwrite.
    #[test]
    fn fbx_import_and_export_refuse_other_extensions_and_existing_files() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let fbx = root.path().join("a.fbx");
        let nif = root.path().join("a.nif");
        fs::write(&fbx, b"fbx bytes").unwrap();
        fs::write(&nif, b"nif bytes").unwrap();
        let fbx_arg = json!(fbx.to_string_lossy());
        let nif_arg = json!(nif.to_string_lossy());

        let err = target.invoke("ImportFbx", &[fbx_arg.clone(), fbx_arg.clone()]).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");
        let err = target.invoke("ExportFbx", &[nif_arg.clone(), nif_arg.clone()]).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");

        let reply = target.invoke("ImportFbx", &[fbx_arg.clone(), nif_arg.clone()]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
        let reply = target.invoke("ExportFbx", &[nif_arg, fbx_arg]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
        assert_eq!(fs::read(&nif).unwrap(), b"nif bytes");
        assert_eq!(fs::read(&fbx).unwrap(), b"fbx bytes");
    }
}
