use serde_json::{json, Value};

use crate::audio_target::pronunciation_dictionary;
use crate::backend_target::BackendTarget;
use crate::base64;
use crate::rpc::{string_arg, RpcError};
use crate::workspace_session::parse_form_key;

const KIND: &str = "GenerateLipFailed";

fn is_line(line: &Value, response: u64, local_id: u32, owner: &str) -> bool {
    line["response"].as_u64() == Some(response)
        && line["infoFormKey"]
            .as_str()
            .and_then(|key| parse_form_key(key).ok())
            .is_some_and(|(id, plugin)| id == local_id && plugin.eq_ignore_ascii_case(owner))
}

impl BackendTarget {
    pub(crate) fn generate_lip(&self, args: &[Value]) -> Result<Value, RpcError> {
        if string_arg(args, 0).is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        let info = string_arg(args, 1);
        if info.is_empty() {
            return Err(RpcError::new("RecordMissing", "Record is empty"));
        }
        let response = args.get(2).and_then(Value::as_u64).filter(|n| (1..=255).contains(n)).ok_or_else(|| {
            RpcError::new("InvalidLipArgument", "response must be a response number from 1 to 255")
        })?;
        let requested = args.get(3).and_then(Value::as_f64).unwrap_or(0.0);
        let timed = requested > 0.0;
        let (local_id, owner) = parse_form_key(info)?;
        let lib = self.workspace.require_library()?;
        let (report, assets) = self.dialogue_rows(&args[..1], KIND)?;
        let line = report["lines"]
            .as_array()
            .into_iter()
            .flatten()
            .find(|line| is_line(line, response, local_id, &owner))
            .ok_or_else(|| RpcError::new("RecordNotFound", format!("No response {response} on {info}")))?;
        let field = |name: &str| {
            line[name]
                .as_str()
                .ok_or_else(|| RpcError::new(KIND, "radicle.dll is older than this host and names no LIP file"))
        };
        let (filename, lip_path) = (field("filename")?, field("lipPath")?);
        let wav = match line["wavPath"].as_str() {
            Some(path) if !timed && line["wavFound"] == true => assets
                .read(path)
                .map_err(|e| RpcError::new(KIND, e.to_string()))?
                .map(|(bytes, _)| bytes)
                .unwrap_or_default(),
            _ => Vec::new(),
        };
        let text = line["text"].as_str().unwrap_or("");
        let dictionary = pronunciation_dictionary(&self.workspace.settings)?;
        let lip = lib
            .audio_generate_dialogue_lip_with_pronunciations(text, requested, &wav, &dictionary)
            .map_err(|e| RpcError::new(KIND, e.to_string()))?;
        Ok(json!({
            "fileName": format!("{filename}.lip"),
            "lipBase64": base64::encode(&lip.lip),
            "frames": lip.frame_count,
            "seconds": lip.seconds,
            "durationSource": lip.source,
            "lipPath": lip_path,
        }))
    }
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use serde_json::{json, Value};

    use super::is_line;
    use crate::backend_target::BackendTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;

    fn kind(args: &[Value]) -> String {
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(Settings::default()));
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), settings));
        BackendTarget::new(runtime, workspace).invoke("GenerateLip", args).unwrap_err().kind
    }

    #[test]
    fn generate_lip_checks_arguments_before_the_library() {
        let key = json!("00000803:Patch.esp");
        assert_eq!(kind(&[]), "PluginMissing");
        assert_eq!(kind(&[json!("Patch.esp")]), "RecordMissing");
        for response in [json!(0), json!(256), json!("1")] {
            assert_eq!(kind(&[json!("Patch.esp"), key.clone(), response]), "InvalidLipArgument");
        }
        assert_eq!(kind(&[json!("Patch.esp"), json!("nonsense"), json!(1)]), "InvalidFormKey");
        assert_eq!(kind(&[json!("Patch.esp"), key, json!(1), json!(0)]), "RadicleUnavailable");
    }

    #[test]
    fn a_line_matches_by_form_key_and_response() {
        let line = json!({ "infoFormKey": "00000803:Patch.esp", "response": 2 });
        assert!(is_line(&line, 2, 0x803, "patch.ESP"));
        assert!(!is_line(&line, 1, 0x803, "Patch.esp"));
        assert!(!is_line(&line, 2, 0x804, "Patch.esp"));
        assert!(!is_line(&line, 2, 0x803, "Base.esm"));
    }
}
