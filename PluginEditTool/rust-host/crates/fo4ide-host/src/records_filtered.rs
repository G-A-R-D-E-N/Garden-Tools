use std::path::{Path, PathBuf};

use serde_json::{Map, Value};

use crate::records_target::RecordsTarget;
use crate::rpc::RpcError;
use crate::runtime::LoadedEnvironmentState;

/// Radicle answers `{"rows": [..]}` or `{"error": {..}}`; the UI takes the rows as JSON text.
pub(crate) fn rows_reply(text: &str, failed: &str) -> Result<Value, RpcError> {
    let unreadable = || RpcError::new(failed, "Radicle returned an unreadable reply");
    let mut reply: Map<String, Value> = serde_json::from_str(text).map_err(|_| unreadable())?;
    if let Some(error) = reply.get("error") {
        let part = |key: &str| error.get(key).and_then(Value::as_str).unwrap_or_default().to_string();
        return Err(RpcError::new(part("type"), part("message")));
    }
    let rows = reply.remove("rows").filter(Value::is_array).ok_or_else(unreadable)?;
    Ok(Value::String(rows.to_string()))
}

/// Loose string tables sit under the Data folder, where the masters load from.
fn strings_dir(state: &LoadedEnvironmentState) -> Option<PathBuf> {
    let data = Some(state.data_folder.trim()).filter(|folder| !folder.is_empty()).map(PathBuf::from);
    let data = data.or_else(|| {
        let first = state.plugins.first()?;
        Path::new(&first.path).parent().map(Path::to_path_buf)
    })?;
    Some(data.join("Strings"))
}

impl RecordsTarget {
    pub(crate) fn search_records_filtered(&self, args: &[Value]) -> Result<Value, RpcError> {
        let state = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = state
            .env
            .as_ref()
            .ok_or_else(|| RpcError::new("EnvironmentUnavailable", "Load a game or plugins first."))?;
        let dir = strings_dir(&state);
        let text = env
            .search_records_filtered(&Value::from(args).to_string(), dir.as_deref().and_then(Path::to_str))
            .map_err(|e| RpcError::new("SearchRecordsFailed", e.to_string()))?;
        rows_reply(&text, "SearchRecordsFailed")
    }
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::rows_reply;

    #[test]
    fn rows_become_text_and_refusals_keep_their_type() {
        assert_eq!(rows_reply(r#"{"rows":[]}"#, "X").unwrap(), json!("[]"));
        let refused = rows_reply(r#"{"error":{"type":"InvalidRegex","message":"bad"}}"#, "X").unwrap_err();
        assert_eq!(refused.kind, "InvalidRegex");
        assert_eq!(rows_reply("{}", "X").unwrap_err().kind, "X");
    }
}
