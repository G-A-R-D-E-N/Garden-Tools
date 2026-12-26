use std::path::{Path, PathBuf};

use radicle_ffi::{EnvHandle, RadicleLibrary};

use crate::rpc::RpcError;
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_session::normalize_session_key;
use crate::workspace_target::WorkspaceTarget;

// Constraint: by_name callers write to the session matching the filename, wherever it was opened from.
fn session_is_newer(loaded_path: Option<&str>, session_path: &Path, dirty: bool, named: bool, by_name: bool) -> bool {
    match loaded_path {
        None => dirty || named,
        Some(loaded) if normalize_session_key(Path::new(loaded)) == normalize_session_key(session_path) => dirty,
        Some(_) => by_name,
    }
}

fn refuse_ambiguous(plugin: &str, open: impl Iterator<Item = String>) -> Result<(), RpcError> {
    if open.filter(|name| name.eq_ignore_ascii_case(plugin)).count() > 1 {
        return Err(RpcError::new(
            "AmbiguousPlugin",
            format!("More than one open plugin is named {plugin}; pass the full path"),
        ));
    }
    Ok(())
}

impl WorkspaceTarget {
    // Constraint: the caller holds the env_state guard, which is always locked before sessions.
    // ponytail: every read rewrites and reparses each such plugin; cache by edit state if large plugins are slow.
    pub(crate) fn session_views(
        &self,
        lib: &RadicleLibrary,
        saved: &LoadedEnvironmentState,
        plugin: &str,
        only: bool,
    ) -> Result<Vec<(String, EnvHandle)>, RpcError> {
        let fail = |detail: String| RpcError::new("SessionViewFailed", detail);
        let dir = tempfile::tempdir().map_err(|e| fail(e.to_string()))?;
        self.write_session_copies(saved, plugin, only, only, false, dir.path())?
            .into_iter()
            .map(|(name, copy)| {
                let env = lib.load_env(&[copy]).map_err(|e| fail(e.to_string()))?;
                Ok((name, env))
            })
            .collect()
    }

    /// The folder of the open session named `plugin`; `session_views` has already refused two.
    pub(crate) fn session_folder(&self, plugin: &str) -> Option<PathBuf> {
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        sessions
            .values()
            .find(|s| Self::plugin_filename(&s.canonical_path).eq_ignore_ascii_case(plugin))
            .and_then(|s| s.canonical_path.parent().map(Path::to_path_buf))
    }

    /// The whole load order with newer session copies in place, or `None` when the saved view is current.
    // Constraint: the caller holds the env_state guard, which is always locked before sessions.
    // Constraint: a delete scan passes `every_open`, so clean plugins outside the load order can block it.
    pub(crate) fn session_load_order(
        &self,
        lib: &RadicleLibrary,
        saved: &LoadedEnvironmentState,
        plugin: &str,
        every_open: bool,
    ) -> Result<Option<EnvHandle>, RpcError> {
        let fail = |detail: String| RpcError::new("SessionViewFailed", detail);
        let dir = tempfile::tempdir().map_err(|e| fail(e.to_string()))?;
        let copies = self.write_session_copies(saved, plugin, false, true, every_open, dir.path())?;
        if copies.is_empty() {
            return Ok(None);
        }
        let mut paths: Vec<PathBuf> = saved.plugins.iter().map(|p| PathBuf::from(&p.path)).collect();
        for (name, copy) in copies {
            match saved.plugins.iter().position(|p| p.filename.eq_ignore_ascii_case(&name)) {
                Some(index) => paths[index] = copy,
                None => paths.push(copy),
            }
        }
        lib.load_env(&paths).map(Some).map_err(|e| fail(e.to_string()))
    }

    fn write_session_copies(
        &self,
        saved: &LoadedEnvironmentState,
        plugin: &str,
        only: bool,
        named_wins: bool,
        every_open: bool,
        dir: &Path,
    ) -> Result<Vec<(String, PathBuf)>, RpcError> {
        let fail = |detail: String| RpcError::new("SessionViewFailed", detail);
        let mut copies = Vec::new();
        {
            let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            if named_wins {
                refuse_ambiguous(plugin, sessions.values().map(|s| Self::plugin_filename(&s.canonical_path)))?;
            }
            for session in sessions.values() {
                let name = Self::plugin_filename(&session.canonical_path);
                let named = name.eq_ignore_ascii_case(plugin);
                if only && !named {
                    continue;
                }
                let loaded = saved.plugins.iter().find(|p| p.filename.eq_ignore_ascii_case(&name));
                let dirty = session.dirty_tracker.is_dirty();
                let loaded = loaded.map(|p| p.path.as_str());
                let outside = every_open && loaded.is_none();
                if !outside && !session_is_newer(loaded, &session.canonical_path, dirty, named, only || (named_wins && named)) {
                    continue;
                }
                if outside && copies.iter().any(|(taken, _): &(String, PathBuf)| taken.eq_ignore_ascii_case(&name)) {
                    return Err(RpcError::new(
                        "AmbiguousPlugin",
                        format!("More than one open plugin is named {name}; the delete scan cannot load both"),
                    ));
                }
                let folder = dir.join(copies.len().to_string());
                std::fs::create_dir(&folder).map_err(|e| fail(e.to_string()))?;
                let copy = folder.join(&name);
                session.plugin.write_file(&copy).map_err(|e| fail(e.to_string()))?;
                copies.push((name, copy));
            }
        }
        Ok(copies)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_sessions_ahead_of_the_saved_view_replace_it() {
        let path = Path::new("/mods/Patch.esp");
        let same = Some("/mods/Patch.esp");
        let other = Some("/other/Patch.esp");
        assert!(session_is_newer(same, path, true, false, false));
        assert!(!session_is_newer(same, path, false, true, true));
        assert!(!session_is_newer(other, path, true, true, false));
        assert!(session_is_newer(other, path, false, true, true));
    }

    #[test]
    fn a_plugin_outside_the_load_order_shows_only_when_dirty_or_the_records_owner() {
        let path = Path::new("/mods/Patch.esp");
        assert!(!session_is_newer(None, path, false, false, false));
        assert!(session_is_newer(None, path, true, false, false));
        assert!(session_is_newer(None, path, false, true, false));
    }

    #[test]
    fn two_open_plugins_with_one_name_are_ambiguous() {
        let open = |names: &[&str]| refuse_ambiguous("Patch.esp", names.iter().map(|n| n.to_string()));
        assert_eq!(open(&["Patch.esp", "patch.ESP"]).unwrap_err().kind, "AmbiguousPlugin");
        assert!(open(&["Patch.esp", "Other.esp"]).is_ok());
        assert!(open(&[]).is_ok());
    }
}
