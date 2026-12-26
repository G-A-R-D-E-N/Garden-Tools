use serde_json::{json, Value};

use super::fbx::warning_lines;
use super::state::NifTarget;
use super::studio::{arg, refuse_inputs, require_extension, saved_reply};
use crate::nif_io::{radicle_error, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};

impl NifTarget {
    pub(super) fn turn_model(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output = string_arg(args, 1).trim();
        require_extension(output, "nif")?;
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let overwrite = bool_arg(args, 2);
        let out = self.guard.prepare_output(output, Some(&path), overwrite)?;
        refuse_inputs(&out, &[&path])?;
        let options = json!({
            "yaw": arg(args, 3),
            "drawn_y_up": bool_arg(args, 4),
            "drop_to_ground": bool_arg(args, 5),
        })
        .to_string();
        let lib = require_radicle(&self.runtime)?;
        let doc = lib.nif_open(&bytes).map_err(|e| radicle_error("NifParseFailed", e))?;
        let (turned, report) = doc.turn(&options).map_err(|e| radicle_error("NifTurnFailed", e))?;
        let warnings = warning_lines(&report)?;
        let (verify, failed) = self.write_and_verify(&out, &turned, None, overwrite)?;
        Ok(saved_reply("turn model", &out, &format!("{verify}{warnings}"), failed))
    }
}

#[cfg(test)]
mod tests {
    use std::fs;

    use serde_json::json;

    use super::super::studio::tests::target_in;
    use crate::rpc::RpcTarget;

    // Regression: a turn that writes over an existing file without overwrite.
    #[test]
    fn turn_model_refuses_other_extensions_and_existing_files() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let source = root.path().join("a.nif");
        let other = root.path().join("b.nif");
        fs::write(&source, b"source bytes").unwrap();
        fs::write(&other, b"other bytes").unwrap();
        let source_arg = json!(source.to_string_lossy());
        let other_arg = json!(other.to_string_lossy());

        let bad = json!(root.path().join("a.txt").to_string_lossy());
        let err = target.invoke("TurnModel", &[source_arg.clone(), bad]).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");
        let reply = target.invoke("TurnModel", &[source_arg, other_arg]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
        assert_eq!(fs::read(&other).unwrap(), b"other bytes");
    }
}
