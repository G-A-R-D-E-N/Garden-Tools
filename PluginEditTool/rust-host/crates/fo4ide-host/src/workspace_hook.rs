use std::collections::HashMap;
use std::path::Path;

use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::Value;

use crate::plugin_save_guard::refuse_read_only_plugin;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::workspace_session::{normalize_session_key, SessionStore, WorkspaceSession};
use crate::workspace_target::WorkspaceTarget;

fn is_bare_filename(raw: &str) -> bool {
    if raw.contains('/') || raw.contains('\\') {
        return false;
    }
    let mut components = Path::new(raw).components();
    matches!(
        (components.next(), components.next()),
        (Some(std::path::Component::Normal(_)), None)
    )
}

fn session_key(sessions: &HashMap<String, WorkspaceSession>, raw: &str) -> Result<String, RpcError> {
    let raw = raw.trim();
    if raw.is_empty() {
        return Err(RpcError::new("InvalidArgument", "A plugin path or open plugin file name is required"));
    }
    let not_open = || RpcError::new("PluginNotOpen", format!("Open the plugin in workspace before editing: {raw}"));
    // Constraint: check bare filenames against all open sessions before path canonicalization,
    // so a matching file in the process working directory does not hide an AmbiguousPlugin conflict.
    if is_bare_filename(raw) {
        let mut matches = sessions.iter().filter(|(_, s)| {
            s.canonical_path
                .file_name()
                .is_some_and(|n| n.to_string_lossy().eq_ignore_ascii_case(raw))
        });
        return match (matches.next(), matches.next()) {
            (Some((key, _)), None) => Ok(key.clone()),
            (None, _) => Err(not_open()),
            _ => Err(RpcError::new(
                "AmbiguousPlugin",
                format!("More than one open plugin is named {raw}; pass the full path"),
            )),
        };
    }
    let direct = normalize_session_key(Path::new(raw));
    if sessions.contains_key(&direct) {
        Ok(direct)
    } else {
        Err(not_open())
    }
}

pub(crate) fn plugin_key(runtime: &RadicleRuntime, sessions: &SessionStore, raw: &str) -> Result<String, RpcError> {
    if is_bare_filename(raw) {
        let guard = runtime.env_state.read().expect("env_state lock poisoned");
        if let Some(info) = guard.plugins.iter().find(|p| p.filename.eq_ignore_ascii_case(raw)) {
            return Ok(normalize_session_key(Path::new(&info.path)));
        }
    }
    match session_key(&sessions.lock().expect("workspace sessions lock poisoned"), raw) {
        Err(err) if err.kind == "AmbiguousPlugin" => Err(err),
        other => Ok(other.unwrap_or_else(|_| normalize_session_key(Path::new(raw)))),
    }
}

impl WorkspaceTarget {
    pub(crate) fn edit_open_plugin<T, F>(
        &self,
        lib: &RadicleLibrary,
        plugin: &str,
        error_kind: &str,
        mutate: F,
    ) -> Result<(T, Value), RpcError>
    where
        F: FnOnce(&mut PluginHandle) -> Result<T, String>,
    {
        let data_dirs = self.game_data_dirs();
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let key = session_key(&sessions, plugin)?;
        let session = sessions.get_mut(&key).expect("session key resolved above");
        refuse_read_only_plugin(lib, &session.canonical_path, &data_dirs)?;
        let value = session.run_transactional(lib, error_kind, |p| {
            let before = p.write_bytes().map_err(|e| e.to_string())?;
            let out = mutate(p)?;
            let changed = p.write_bytes().map_err(|e| e.to_string())? != before;
            Ok((out, changed))
        })?;
        Ok((value, session.status_json()?))
    }

    pub(crate) fn read_open_plugin<T, F>(&self, plugin: &str, read: F) -> Result<T, RpcError>
    where
        F: FnOnce(&mut PluginHandle) -> Result<T, String>,
    {
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let key = session_key(&sessions, plugin)?;
        let session = sessions.get_mut(&key).expect("session key resolved above");
        read(&mut session.plugin).map_err(|e| RpcError::new("QuestReadFailed", e))
    }
}

#[cfg(test)]
mod tests {
    use super::is_bare_filename;

    #[test]
    fn bare_filename_detection_excludes_paths() {
        assert!(is_bare_filename("Mod.esp"));
        assert!(!is_bare_filename("./Mod.esp"));
        assert!(!is_bare_filename("sub/Mod.esp"));
        assert!(!is_bare_filename(r"sub\Mod.esp"));
        assert!(!is_bare_filename(r"C:\Data\Mod.esp"));
    }
}
