//! Navmesh reads overlay the patch being written; a write is refused unless the caller read what it changes.

use std::collections::{HashMap, HashSet};
use std::path::Path;
use std::sync::{Mutex, MutexGuard};

use radicle_ffi::cells::{FormKeyData, NavmeshData, RecordSummary};
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError, RadicleStatus};

use crate::cell_session::session_key;
use crate::cell_target::CellTarget;

type CellMeshes = Vec<(RecordSummary, NavmeshData)>;

#[derive(Default)]
struct Seen {
    patch: Option<String>,
    meshes: HashMap<String, NavmeshData>,
    cells: HashMap<String, HashSet<String>>,
}

#[derive(Default)]
pub(crate) struct NavmeshView(Mutex<Seen>);

fn id(plugin: &str, local_id: u32) -> String {
    format!("{local_id:06X}:{plugin}").to_ascii_lowercase()
}

fn found<T>(read: Result<T, RadicleError>) -> Result<Option<T>, RadicleError> {
    match read {
        Err(RadicleError::Api {
            status: RadicleStatus::NotFound,
            ..
        }) => Ok(None),
        other => other.map(Some),
    }
}

fn file_name(patch: &str) -> &str {
    let name = Path::new(patch).file_name().and_then(|n| n.to_str());
    name.unwrap_or(patch)
}

/// A navmesh the patch owns but its open session does not hold was deleted there.
fn current_navmesh(
    env: &EnvHandle,
    patch: Option<(&EnvHandle, &str)>,
    mesh: &FormKeyData,
) -> Result<NavmeshData, RadicleError> {
    if let Some((patch, name)) = patch {
        if let Some(data) = found(patch.decode_navmesh(&mesh.plugin, mesh.local_id))? {
            return Ok(data);
        }
        if mesh.plugin.eq_ignore_ascii_case(name) {
            return Err(RadicleError::Api {
                status: RadicleStatus::NotFound,
                detail: "the navmesh was deleted in the patch".to_string(),
            });
        }
    }
    env.decode_navmesh(&mesh.plugin, mesh.local_id)
}

/// Puts the patch's rows over the load order's and drops the ones deleted in its session.
fn overlay_meshes(meshes: &mut CellMeshes, held: CellMeshes, patch: &str) {
    let key = |s: &RecordSummary| id(&s.owner_plugin, s.local_id);
    let kept: HashSet<String> = held.iter().map(|(s, _)| key(s)).collect();
    meshes.retain(|(s, _)| !s.owner_plugin.eq_ignore_ascii_case(patch) || kept.contains(&key(s)));
    for row in held {
        match meshes.iter().position(|(s, _)| key(s) == key(&row.0)) {
            Some(at) => meshes[at] = row,
            None => meshes.push(row),
        }
    }
}

impl NavmeshView {
    fn seen(&self) -> MutexGuard<'_, Seen> {
        self.0.lock().expect("navmesh view lock poisoned")
    }

    pub(crate) fn writing(&self, patch: &str) {
        self.seen().patch = Some(patch.to_string());
    }

    fn shows(&self, mesh: &FormKeyData, data: &NavmeshData) -> bool {
        self.seen().meshes.get(&id(&mesh.plugin, mesh.local_id)) == Some(data)
    }

    fn lists_all(&self, cell: &FormKeyData, held: &CellMeshes) -> bool {
        let seen = self.seen();
        let listed = seen.cells.get(&id(&cell.plugin, cell.local_id));
        held.iter().all(|(s, _)| {
            listed.is_some_and(|keys| keys.contains(&id(&s.owner_plugin, s.local_id)))
        })
    }

    /// Call before the write, on the plugin it will change.
    pub(crate) fn check(
        &self,
        plugin: &PluginHandle,
        env: &EnvHandle,
        op: &str,
        cell: Option<&FormKeyData>,
        navmesh: Option<&FormKeyData>,
    ) -> Result<(), RadicleError> {
        let patch = plugin.as_env()?;
        let name = self.seen().patch.clone().unwrap_or_default();
        let current = match (op, cell, navmesh) {
            ("create", Some(cell), _) => {
                let held = found(patch.cell_navmeshes(&cell.plugin, cell.local_id))?;
                self.lists_all(cell, &held.unwrap_or_default())
            }
            ("create", None, _) | (_, _, None) => true,
            (_, _, Some(mesh)) => {
                let overlay = Some((&patch, file_name(&name)));
                self.shows(mesh, &current_navmesh(env, overlay, mesh)?)
            }
        };
        if current {
            return Ok(());
        }
        Err(RadicleError::Refused {
            code: "NavmeshStale",
            detail: "The patch plugin holds navmesh data that is not what is shown. Nothing was written. \
                     Discard any unsaved edits, reload the navmesh and try again."
                .to_string(),
        })
    }
}

impl CellTarget {
    /// The open patch session as an environment, with the patch's file name.
    fn navmesh_patch_env(&self) -> Result<Option<(EnvHandle, String)>, RadicleError> {
        let Some(patch) = self.navmesh_view.seen().patch.clone() else {
            return Ok(None);
        };
        let sessions = self
            .sessions
            .lock()
            .expect("workspace sessions lock poisoned");
        match session_key(&sessions, &patch) {
            Ok(key) => {
                let env = sessions[&key].plugin.as_env()?;
                Ok(Some((env, file_name(&patch).to_string())))
            }
            Err(_) => Ok(None),
        }
    }

    pub(crate) fn read_current_navmesh(
        &self,
        env: &EnvHandle,
        mesh: &FormKeyData,
    ) -> Result<NavmeshData, RadicleError> {
        let patch = self.navmesh_patch_env()?;
        let overlay = patch.as_ref().map(|(env, name)| (env, name.as_str()));
        let data = current_navmesh(env, overlay, mesh)?;
        let key = id(&mesh.plugin, mesh.local_id);
        self.navmesh_view.seen().meshes.insert(key, data.clone());
        Ok(data)
    }

    pub(crate) fn read_current_cell_navmeshes(
        &self,
        env: &EnvHandle,
        cell: &FormKeyData,
    ) -> Result<CellMeshes, RadicleError> {
        let mut meshes = env.cell_navmeshes(&cell.plugin, cell.local_id)?;
        if let Some((patch, name)) = self.navmesh_patch_env()? {
            let held = found(patch.cell_navmeshes(&cell.plugin, cell.local_id))?;
            overlay_meshes(&mut meshes, held.unwrap_or_default(), &name);
        }
        let keys = meshes
            .iter()
            .map(|(s, _)| id(&s.owner_plugin, s.local_id))
            .collect();
        let cell = id(&cell.plugin, cell.local_id);
        self.navmesh_view.seen().cells.insert(cell, keys);
        Ok(meshes)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn mesh(version: u32) -> NavmeshData {
        NavmeshData {
            has_geometry: false,
            version,
            parent_crc: 0,
            parent_world: None,
            parent_cell: None,
            grid_x: 0,
            grid_y: 0,
            vertices: Vec::new(),
            triangles: Vec::new(),
            edges: Vec::new(),
            doors: Vec::new(),
            precut_count: 0,
        }
    }

    #[test]
    fn a_navmesh_deleted_in_the_patch_leaves_the_list() {
        let row = |owner: &str, local_id: u32| {
            let summary = RecordSummary {
                owner_plugin: owner.to_string(),
                local_id,
                signature: "NAVM".to_string(),
                plugin_index: 0,
                record_flags: 0,
                deleted: false,
                editor_id: None,
                name_text: None,
            };
            (summary, mesh(1))
        };
        let mut meshes = vec![row("Base.esm", 1), row("Patch.esp", 2), row("Patch.esp", 3)];
        overlay_meshes(&mut meshes, vec![row("Patch.esp", 3)], "patch.esp");
        let ids: Vec<u32> = meshes.iter().map(|(s, _)| s.local_id).collect();
        assert_eq!(ids, [1, 3]);
    }

    #[test]
    fn a_write_needs_the_data_that_was_read() {
        let view = NavmeshView::default();
        let key = FormKeyData {
            plugin: "Patch.esp".to_string(),
            local_id: 0x800,
        };
        assert!(!view.shows(&key, &mesh(1)));
        view.seen().meshes.insert(id("patch.ESP", 0x800), mesh(1));
        assert!(view.shows(&key, &mesh(1)));
        assert!(!view.shows(&key, &mesh(2)));
    }
}
