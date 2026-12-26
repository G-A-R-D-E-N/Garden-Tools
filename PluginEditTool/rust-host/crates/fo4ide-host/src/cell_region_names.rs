use std::path::PathBuf;

use radicle_ffi::cells::FormKeyData;
use radicle_ffi::PluginHandle;
use serde_json::{json, Map, Value};

use crate::cell_read_target::needs_env;
use crate::cell_session::session_key;
use crate::cell_target::CellTarget;
use crate::rpc::RpcError;
use crate::strings_target::browse::plugin_string;
use crate::workspace_target::WorkspaceTarget;

/// A winning region's localized plugin, whose string IDs mean nothing in the non-localized patch.
pub(crate) struct LocalizedRegion {
    index: usize,
    pub(crate) name: String,
    path: PathBuf,
    patch_path: PathBuf,
}

impl CellTarget {
    pub(crate) fn localized_region(&self, region: &FormKeyData, patch: &str) -> Result<Option<LocalizedRegion>, RpcError> {
        let winner = self.with_state(|env, state| {
            let winner = env.winner_info(&region.plugin, region.local_id).ok();
            Ok(winner.and_then(|winner| {
                let info = state.plugins.get(winner.plugin_index).filter(|info| info.localized)?;
                Some((winner.plugin_index, info.filename.clone(), PathBuf::from(&info.path)))
            }))
        })?;
        let Some((index, name, path)) = winner else {
            return Ok(None);
        };
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = &sessions[&session_key(&sessions, patch)?];
        let localized = session.plugin.is_localized();
        if localized.map_err(|e| RpcError::new("RegionWriteFailed", e.to_string()))? {
            return Ok(None);
        }
        let patch_path = session.canonical_path.clone();
        Ok(Some(LocalizedRegion { index, name, path, patch_path }))
    }

    fn workspace(&self) -> WorkspaceTarget {
        WorkspaceTarget::with_sessions(self.runtime.clone(), self.settings.clone(), self.sessions.clone())
    }

    /// The winning plugin with its string tables loaded, so that a copy from it carries inline text.
    pub(crate) fn region_copy_source(&self, origin: &LocalizedRegion) -> Result<PluginHandle, RpcError> {
        self.workspace().read_copy_source(&origin.name, &origin.patch_path)
    }

    pub(crate) fn inline_map_names(
        &self,
        origin: &LocalizedRegion,
        changes: &mut Map<String, Value>,
    ) -> Result<(), RpcError> {
        let lib = self.runtime.library.as_ref().ok_or_else(needs_env)?;
        let folder = origin.path.parent().map(std::path::Path::to_path_buf).unwrap_or_default();
        let mut roots = vec![folder.clone()];
        // Constraint: resolved before with_state, because it reads env_state itself.
        roots.extend(self.workspace().active_game_data_dir().filter(|data| *data != folder));
        self.with_state(|env, _| {
            inline_names(changes, &origin.name, |id| {
                plugin_string(lib, env, origin.index, &origin.name, &roots, id)
            })
        })
    }
}

/// Replaces each entry's map name string ID with the string's bytes; an unresolved ID refuses the edit.
fn inline_names(
    changes: &mut Map<String, Value>,
    plugin: &str,
    mut bytes_of: impl FnMut(u32) -> Result<Option<Vec<u8>>, RpcError>,
) -> Result<(), RpcError> {
    let Some(entries) = changes.get_mut("entries").and_then(Value::as_array_mut) else {
        return Ok(());
    };
    for entry in entries {
        let id = entry["mapName"]["stringId"].as_u64().and_then(|id| u32::try_from(id).ok());
        let Some(id) = id else {
            continue;
        };
        // Constraint: ID 0 is Radicle's empty string and has no table entry.
        let mut name = Vec::new();
        if id != 0 {
            name = bytes_of(id)?.unwrap_or_default();
            name.truncate(name.iter().position(|byte| *byte == 0).unwrap_or(name.len()));
            if name.is_empty() {
                return Err(RpcError::new(
                    "RegionMapNameUnresolved",
                    format!(
                        "Map name string ID {id} has no text in the English strings of {plugin}, \
                         so it cannot be written to a non-localized patch"
                    ),
                ));
            }
        }
        entry["mapName"] = json!({ "bytes": name });
    }
    Ok(())
}

#[cfg(test)]
#[path = "cell_region_names_tests.rs"]
mod tests;
