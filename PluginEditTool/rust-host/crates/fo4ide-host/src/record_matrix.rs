use std::path::{Path, PathBuf};

use radicle_ffi::records::RecordInfo;
use radicle_ffi::{EnvHandle, RadicleLibrary};
use serde_json::{json, Value};

use crate::app_interop::NON_CONFLICT_CATEGORIES;
use crate::backend_target::{wrap, BackendTarget};
use crate::plugin_save_guard::refuse_game_data_write;
use crate::records_target::parse_form_key_args;
use crate::rpc::RpcError;
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

fn fail(detail: impl std::fmt::Display) -> RpcError {
    RpcError::new("GetRecordPluginMatrixFailed", detail.to_string())
}

fn conflicts_fail(detail: impl std::fmt::Display) -> RpcError {
    RpcError::new("GetConflictsFailed", detail.to_string())
}

/// Classic `ConflictEntry`; `versions` is (plugin, official, record), lowest priority first.
fn conflict_entry(form_key: &str, versions: &[(&str, bool, RecordInfo)]) -> Option<Value> {
    let (winner, _, info) = versions.last()?;
    Some(json!({
        "FormKey": form_key,
        "EditorID": info.editor_id.as_deref().unwrap_or_default(),
        "Type": info.signature,
        "Plugins": versions.iter().map(|(name, _, _)| *name).collect::<Vec<_>>(),
        "Winner": winner,
        "InvolvesMod": versions.iter().any(|(_, official, _)| !official),
    }))
}

/// The EDID cell plus the record's projected cells, and its raw subrecord rows.
pub(crate) fn record_cells(
    env: &EnvHandle,
    name: &str,
    form_key: &str,
    signature: &str,
    editor_id: Option<&str>,
    locked: bool,
) -> Result<(Vec<Value>, Vec<Value>), String> {
    let editor_id = editor_id.unwrap_or_default();
    let mut cells = vec![json!({ "path": "EDID", "value": editor_id, "editable": true, "ref": false })];
    let (projected, raw) =
        env.record_matrix(name, form_key, signature).map_err(|error| error.to_string())?;
    cells.extend(projected);
    lock_cells(&mut cells, locked);
    Ok((cells, raw))
}

fn lock_cells(cells: &mut [Value], locked: bool) {
    if locked {
        for cell in cells {
            cell["editable"] = Value::Bool(false);
        }
    }
}

fn version_row(
    lib: &RadicleLibrary,
    env: &EnvHandle,
    name: &str,
    order: usize,
    info: &RecordInfo,
    form_key: &str,
    in_game_data: bool,
) -> Result<Value, RpcError> {
    let locked = in_game_data || lib.is_official_plugin_name(name).map_err(fail)?;
    let (fields, raw) =
        record_cells(env, name, form_key, &info.signature, info.editor_id.as_deref(), locked).map_err(fail)?;
    Ok(json!({
        "plugin": name,
        "pluginIndex": order,
        "signature": info.signature,
        "editorId": info.editor_id,
        "name": info.name_text,
        "flags": info.record_flags,
        "deleted": info.deleted,
        "fields": fields,
        "raw": raw,
    }))
}

impl BackendTarget {
    /// Adds each grid row's cells, read from the plugin version the rows were listed from.
    // Constraint: the caller holds the env_state guard, and `data_dirs` was read before it was taken.
    pub(crate) fn add_grid_fields(
        &self,
        saved: &LoadedEnvironmentState,
        env: &EnvHandle,
        name: &str,
        unsaved: bool,
        data_dirs: &[PathBuf],
        rows: &mut [Value],
    ) -> Result<(), RpcError> {
        let grid_fail = |detail: String| RpcError::new("GetRecordsGridFailed", detail);
        let lib = self.workspace.require_library()?;
        let paths: Vec<PathBuf> = if unsaved {
            let sessions = self.workspace.sessions.lock().expect("workspace sessions lock poisoned");
            sessions.values().map(|session| session.canonical_path.clone()).collect()
        } else {
            saved.plugins.iter().map(|plugin| PathBuf::from(&plugin.path)).collect()
        };
        let in_data = paths.iter().any(|path| {
            WorkspaceTarget::plugin_filename(path).eq_ignore_ascii_case(name)
                && refuse_game_data_write(path, data_dirs).is_err()
        });
        let locked = in_data || lib.is_official_plugin_name(name).map_err(|e| grid_fail(e.to_string()))?;
        for row in rows {
            let form_key = row["formKey"].as_str().unwrap_or_default().to_string();
            let signature = row["signature"].as_str().unwrap_or_default().to_string();
            let editor_id = row["editorId"].as_str();
            let (cells, _) =
                record_cells(env, name, &form_key, &signature, editor_id, locked).map_err(grid_fail)?;
            row["fields"] = Value::Array(cells);
        }
        Ok(())
    }

    pub(crate) fn get_conflicts(&self) -> Result<Value, RpcError> {
        self.with_env(|saved, env| {
            let lib = self.workspace.require_library()?;
            let official = saved
                .plugins
                .iter()
                .map(|p| lib.is_official_plugin_name(&p.filename))
                .collect::<Result<Vec<_>, _>>()
                .map_err(conflicts_fail)?;
            let mut entries = Vec::new();
            for row in env.classify_conflicts().map_err(conflicts_fail)? {
                let category = row.category.as_str();
                if row.level != "record" || NON_CONFLICT_CATEGORIES.contains(&category) {
                    continue;
                }
                let (local_id, owner) = parse_form_key(&row.record)?;
                let versions: Vec<_> = env
                    .record_versions(&owner, local_id)
                    .map_err(conflicts_fail)?
                    .into_iter()
                    .filter_map(|info| {
                        let name = saved.plugins.get(info.plugin_index)?.filename.as_str();
                        Some((name, official[info.plugin_index], info))
                    })
                    .collect();
                entries.extend(conflict_entry(&row.record, &versions));
            }
            Ok(wrap(entries))
        })
    }

    pub(crate) fn get_conflict_matrix(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        let form_key = format!("{local_id:06X}:{plugin}");
        let data_dirs = self.workspace.game_data_dirs();
        let in_data = |path: &Path| refuse_game_data_write(path, &data_dirs).is_err();
        self.with_env(|saved, env| {
            let lib = self.workspace.require_library()?;
            let views = self.workspace.session_views(lib, saved, &plugin, false)?;
            let mut rows = Vec::new();
            for info in env.record_versions(&plugin, local_id).map_err(fail)? {
                let Some(loaded) = saved.plugins.get(info.plugin_index) else {
                    continue;
                };
                let name = loaded.filename.as_str();
                if !views.iter().any(|(viewed, _)| viewed.eq_ignore_ascii_case(name)) {
                    let locked = in_data(Path::new(&loaded.path));
                    let row = version_row(lib, env, name, info.plugin_index, &info, &form_key, locked)?;
                    rows.push((info.plugin_index, row));
                }
            }
            let open: Vec<PathBuf> = {
                let sessions = self.workspace.sessions.lock().expect("workspace sessions lock poisoned");
                sessions.values().map(|session| session.canonical_path.clone()).collect()
            };
            for (name, view) in &views {
                let locked = open
                    .iter()
                    .any(|path| WorkspaceTarget::plugin_filename(path).eq_ignore_ascii_case(name) && in_data(path));
                let order = saved
                    .plugins
                    .iter()
                    .position(|p| p.filename.eq_ignore_ascii_case(name))
                    .unwrap_or(saved.plugins.len());
                for info in view.record_versions(&plugin, local_id).map_err(fail)? {
                    rows.push((order, version_row(lib, view, name, order, &info, &form_key, locked)?));
                }
            }
            rows.sort_by_key(|(order, _)| *order);
            Ok(wrap(rows.into_iter().map(|(_, row)| row).collect()))
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use radicle_ffi::records::RadicleNameKind;

    fn version(editor_id: &str) -> RecordInfo {
        RecordInfo {
            owner_plugin: "Base.esm".to_string(),
            local_id: 0x801,
            signature: "WEAP".to_string(),
            plugin_index: 0,
            record_flags: 0,
            deleted: false,
            editor_id: Some(editor_id.to_string()),
            name_kind: RadicleNameKind::Absent,
            name_text: None,
            name_string_id: 0,
            model_path: None,
            has_bounds: false,
            bounds_min: [0; 3],
            bounds_max: [0; 3],
        }
    }

    // Regression: an official or game-Data version offering edits, the Editor ID included.
    #[test]
    fn a_locked_version_has_no_editable_cell() {
        let mut cells = vec![json!({ "path": "EDID", "editable": true }), json!({ "path": "WEAP\\Full" })];
        lock_cells(&mut cells, false);
        assert_eq!(cells[0]["editable"], true);
        lock_cells(&mut cells, true);
        assert!(cells.iter().all(|cell| cell["editable"] == false));
    }

    #[test]
    fn conflict_entries_take_the_classic_shape_from_the_winning_version() {
        let key = "000801:Base.esm";
        let versions = [
            ("Base.esm", true, version("Base")),
            ("Mod.esp", false, version("Tweaked")),
        ];
        assert_eq!(
            conflict_entry(key, &versions).unwrap(),
            json!({
                "FormKey": key,
                "EditorID": "Tweaked",
                "Type": "WEAP",
                "Plugins": ["Base.esm", "Mod.esp"],
                "Winner": "Mod.esp",
                "InvolvesMod": true,
            })
        );
        assert_eq!(conflict_entry(key, &versions[..1]).unwrap()["InvolvesMod"], false);
        assert_eq!(conflict_entry(key, &[]), None);
    }
}
