use std::path::{Path, PathBuf};
use std::sync::atomic::Ordering;

use serde_json::Value;

use crate::backend_target::BackendTarget;
use crate::cell_target::geometry::{asset_roots_for_runtime, open_asset_stack};
use crate::rpc::{string_arg, RpcError};

const MAX_TEXT_BYTES: usize = 256;

impl BackendTarget {
    pub(crate) fn find_text(&self, args: &[Value]) -> Result<Value, RpcError> {
        let text = string_arg(args, 0);
        if text.is_empty() {
            return Err(RpcError::new("InvalidSearch", "text to find is empty"));
        }
        if text.len() > MAX_TEXT_BYTES {
            return Err(RpcError::new("InvalidSearch", "text to find is longer than 256 characters"));
        }
        let search_id = args.get(1).and_then(Value::as_u64).unwrap_or(0);
        let limit = args.get(2).and_then(Value::as_u64).unwrap_or(0) as usize;
        let language = Some(string_arg(args, 3).trim()).filter(|value| !value.is_empty()).unwrap_or("en");
        let lib = self.workspace.require_library()?;
        let data = self.workspace.active_game_data_dir();
        let game_roots: Vec<PathBuf> = asset_roots_for_runtime(&self.runtime).into_iter().chain(data).collect();
        self.with_env(|guard, saved| {
            let newer = self.workspace.session_load_order(lib, guard, "", false)?;
            let folders = guard.plugins.iter().filter_map(|p| Path::new(&p.path).parent().map(PathBuf::from));
            let mut roots: Vec<PathBuf> = Vec::new();
            for root in folders.chain(game_roots) {
                if root.is_dir() && !roots.contains(&root) {
                    roots.push(root);
                }
            }
            let assets = open_asset_stack(lib, &roots)?;
            newer
                .as_ref()
                .unwrap_or(saved)
                .find_text(text, limit, &assets, language, &self.find_cancelled, search_id)
                .map(Value::String)
                .map_err(|e| RpcError::new("FindTextFailed", e.to_string()))
        })
    }

    /// Cancels every search up to the given id, including one that has not started.
    pub(crate) fn cancel_find_text(&self, args: &[Value]) -> Result<Value, RpcError> {
        if let Some(id) = args.first().and_then(Value::as_u64) {
            self.find_cancelled.fetch_max(id, Ordering::SeqCst);
        }
        Ok(Value::String(String::new()))
    }
}

#[cfg(test)]
mod tests {
    use std::sync::atomic::Ordering;
    use std::sync::{Arc, RwLock};

    use serde_json::{json, Value};

    use crate::backend_target::BackendTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;

    fn target() -> BackendTarget {
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(Settings::default()));
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), settings));
        BackendTarget::new(runtime, workspace)
    }

    #[test]
    fn find_text_checks_the_text_before_the_library() {
        let target = target();
        for args in [vec![], vec![json!("")], vec![Value::String("a".repeat(257))]] {
            assert_eq!(target.invoke("FindText", &args).unwrap_err().kind, "InvalidSearch");
        }
        assert_eq!(target.invoke("FindText", &[json!("gun"), json!(1)]).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn cancel_keeps_the_highest_search_id() {
        let target = target();
        for id in [7, 3] {
            assert_eq!(target.invoke("CancelFindText", &[json!(id)]).unwrap(), json!(""));
        }
        assert_eq!(target.find_cancelled.load(Ordering::SeqCst), 7);
    }
}
