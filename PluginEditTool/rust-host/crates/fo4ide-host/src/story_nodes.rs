use std::collections::{BTreeMap, BTreeSet};

use radicle_ffi::cells::RecordSummary;
use serde_json::{json, Map, Value};

use crate::backend_target::{find_plugin_index, page, BackendTarget, Winner};
use crate::rpc::RpcError;
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_session::parse_form_key;

const LINKS: [&str; 2] = ["ParentNode", "PreviousNode"];

/// Winning version per record: load order, holding plugin, summary.
type Rows = BTreeMap<(String, u32), (usize, String, RecordSummary)>;

/// Removes every saved row held by an open plugin and returns the records those rows named.
fn drop_open_rows(rows: &mut Rows, open: &BTreeSet<String>) -> Vec<(String, u32)> {
    let mut removed = Vec::new();
    rows.retain(|_, row| {
        let stale = open.contains(&row.1.to_ascii_lowercase());
        if stale {
            removed.push((row.2.owner_plugin.clone(), row.2.local_id));
        }
        !stale
    });
    removed
}

fn fail(detail: impl std::fmt::Display) -> RpcError {
    RpcError::new("StoryNodesFailed", detail.to_string())
}

fn loaded_name<'a>(loaded: &[&'a str], owner: &'a str) -> &'a str {
    loaded.iter().find(|name| name.eq_ignore_ascii_case(owner)).copied().unwrap_or(owner)
}

fn loaded_names(saved: &LoadedEnvironmentState) -> Vec<&str> {
    saved.plugins.iter().map(|info| info.filename.as_str()).collect()
}

fn link_columns(cells: &[Value], signature: &str, loaded: &[&str]) -> Result<Map<String, Value>, RpcError> {
    LINKS
        .iter()
        .map(|link| {
            let path = format!("{signature}\\{link}");
            let cell = cells.iter().find(|cell| cell["path"] == path.as_str());
            if cell.is_some_and(|cell| cell["editable"] == false) {
                return Err(fail(format!("{path} cannot be read, so the node order is unknown")));
            }
            let text = cell.and_then(|cell| cell["value"].as_str()).unwrap_or_default();
            let value = match parse_form_key(text) {
                Ok((id, owner)) => format!("{id:06X}:{}", loaded_name(loaded, &owner)),
                Err(_) => text.to_string(),
            };
            Ok((path, Value::String(value)))
        })
        .collect()
}

impl BackendTarget {
    /// The plugin's story nodes with their link fields, including unsaved edits.
    pub(crate) fn story_grid(
        &self,
        plugin: &str,
        signature: &str,
        offset: Option<usize>,
        limit: Option<usize>,
    ) -> Result<Value, RpcError> {
        self.with_env(|saved, env| {
            let lib = self.workspace.require_library()?;
            let views = self.workspace.session_views(lib, saved, plugin, false)?;
            let (name, source, index) = match views.iter().find(|(name, _)| name.eq_ignore_ascii_case(plugin)) {
                Some((name, view)) => (name.as_str(), view, 0),
                None => {
                    let index = find_plugin_index(saved, plugin)?;
                    (saved.plugins[index].filename.as_str(), env, index)
                }
            };
            let mut nodes = source.plugin_records(index).map_err(fail)?;
            nodes.retain(|info| info.signature == signature);
            let mut loaded = loaded_names(saved);
            loaded.push(name);
            let rows = nodes[page(nodes.len(), offset, limit)]
                .iter()
                .map(|info| {
                    let key = format!("{:06X}:{}", info.local_id, loaded_name(&loaded, &info.owner_plugin));
                    let cells = source.record_fields(name, &key, signature).map_err(fail)?;
                    Ok(json!({
                        "formKey": key,
                        "signature": info.signature,
                        "editorId": info.editor_id,
                        "name": info.name_text,
                        "flags": info.record_flags,
                        "deleted": info.deleted,
                        "links": link_columns(&cells, signature, &loaded)?,
                    }))
                })
                .collect::<Result<Vec<_>, RpcError>>()?;
            Ok(Value::String(json!({ "total": nodes.len(), "rows": rows }).to_string()))
        })
    }

    /// Load-order winners with the open sessions' unsaved story nodes laid over them.
    pub(crate) fn story_winners(
        &self,
        saved: &LoadedEnvironmentState,
        env: &radicle_ffi::EnvHandle,
        signature: &str,
        winners: Vec<RecordSummary>,
    ) -> Result<Vec<Winner>, RpcError> {
        let loaded = loaded_names(saved);
        let key = |owner: &str, id: u32| (owner.to_ascii_lowercase(), id);
        let mut rows = Rows::new();
        for mut info in winners {
            let Some(plugin) = saved.plugins.get(info.plugin_index) else {
                continue;
            };
            info.owner_plugin = loaded_name(&loaded, &info.owner_plugin).to_string();
            let row = (info.plugin_index, plugin.filename.clone(), info);
            rows.insert(key(&row.2.owner_plugin, row.2.local_id), row);
        }
        let lib = self.workspace.require_library()?;
        let mut views = self.workspace.session_views(lib, saved, "", false)?;
        // Constraint: unloaded plugins tie on load order, so overlay them in name order, not session map order.
        views.sort_by_key(|(name, _)| name.to_ascii_lowercase());
        let open: BTreeSet<String> = views.iter().map(|(name, _)| name.to_ascii_lowercase()).collect();
        for (owner, local_id) in drop_open_rows(&mut rows, &open) {
            let below = env
                .record_versions(&owner, local_id)
                .map_err(fail)?
                .into_iter()
                .filter_map(|info| Some((saved.plugins.get(info.plugin_index)?, info)))
                .filter(|(plugin, _)| !open.contains(&plugin.filename.to_ascii_lowercase()))
                .max_by_key(|(_, info)| info.plugin_index);
            if let Some((plugin, info)) = below {
                let summary = RecordSummary {
                    owner_plugin: owner.clone(),
                    local_id,
                    signature: info.signature,
                    plugin_index: info.plugin_index,
                    record_flags: info.record_flags,
                    deleted: info.deleted,
                    editor_id: info.editor_id,
                    name_text: info.name_text,
                };
                rows.insert(key(&owner, local_id), (info.plugin_index, plugin.filename.clone(), summary));
            }
        }
        for (name, view) in views {
            let order = loaded
                .iter()
                .position(|plugin| plugin.eq_ignore_ascii_case(&name))
                .unwrap_or(loaded.len());
            for info in view.plugin_records(0).map_err(fail)? {
                let id = key(&info.owner_plugin, info.local_id);
                if info.signature != signature || rows.get(&id).is_some_and(|row| row.0 > order) {
                    continue;
                }
                let summary = RecordSummary {
                    owner_plugin: loaded_name(&loaded, &info.owner_plugin).to_string(),
                    local_id: info.local_id,
                    signature: info.signature,
                    plugin_index: order,
                    record_flags: info.record_flags,
                    deleted: info.deleted,
                    editor_id: info.editor_id,
                    name_text: info.name_text,
                };
                rows.insert(id, (order, name.clone(), summary));
            }
        }
        Ok(rows.into_values().map(|(_, plugin, info)| (Some(plugin), info)).collect())
    }
}

#[cfg(test)]
mod tests {
    use std::path::Path;
    use std::sync::{Arc, RwLock};

    use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};

    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;

    fn loaded(path: &Path) -> EnvPluginInfo {
        EnvPluginInfo {
            filename: path.file_name().unwrap().to_string_lossy().into_owned(),
            path: path.to_string_lossy().into_owned(),
            kind: RadiclePluginKind::Full,
            master_flag: false,
            localized: false,
            master_count: 0,
            unresolved_master_count: 0,
        }
    }

    // story_winners does not depend on the signature, so FLST stands in for a story node type.
    #[test]
    #[cfg_attr(not(radicle_dll), ignore = "needs RADICLE_DLL_PATH at build time")]
    fn an_unsaved_record_wins_only_over_plugins_at_or_below_its_load_order() {
        let dll = std::env::var("RADICLE_DLL_PATH").expect("RADICLE_DLL_PATH must be set");
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let lib = runtime.library.clone().expect("RADICLE_DLL_PATH must load");
        let dir = tempfile::tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        let path = data.join("Patch.esp");
        let mut cfg = Settings::default();
        cfg.output_folder = data.to_string_lossy().into_owned();
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(cfg))));
        let full = json!(path.to_string_lossy());
        workspace.invoke("CreateEmptyPlugin", &[full.clone()]).unwrap();
        let env = lib.load_env(&[path.clone()]).unwrap();
        workspace.invoke("OpenPlugin", &[full.clone()]).unwrap();
        let made = workspace
            .invoke("CreateRecord", &[full, json!("FLST"), json!({ "editorId": "Links" })])
            .unwrap();
        let (local_id, _) = parse_form_key(made["formKey"].as_str().unwrap()).unwrap();
        let saved = LoadedEnvironmentState {
            plugins: vec![loaded(&path), loaded(&data.join("Later.esp"))],
            ..Default::default()
        };
        let target = BackendTarget::new(runtime, workspace);
        let held_by = |plugin_index: usize| RecordSummary {
            owner_plugin: "Patch.esp".into(),
            local_id,
            signature: "FLST".into(),
            plugin_index,
            record_flags: 0,
            deleted: false,
            editor_id: Some("Saved".into()),
            name_text: None,
        };
        let winners = |rows: Vec<RecordSummary>| {
            target
                .story_winners(&saved, &env, "FLST", rows)
                .unwrap()
                .into_iter()
                .map(|(plugin, info)| (plugin.unwrap(), info.editor_id.unwrap()))
                .collect::<Vec<_>>()
        };
        let row = |plugin: &str, editor_id: &str| (plugin.to_string(), editor_id.to_string());

        assert_eq!(winners(Vec::new()), [row("Patch.esp", "Links")]);
        assert_eq!(winners(vec![held_by(0)]), [row("Patch.esp", "Links")]);
        assert_eq!(winners(vec![held_by(1)]), [row("Later.esp", "Saved")]);
    }

    #[test]
    fn dll_tests_are_ignored_only_with_no_dll_path() {
        assert_eq!(cfg!(radicle_dll), std::env::var_os("RADICLE_DLL_PATH").is_some());
    }

    #[test]
    fn link_columns_keep_absent_links_empty_and_use_loaded_plugin_names() {
        let cells = [json!({ "path": "SMQN\\ParentNode", "value": "000801:base.esm", "editable": true })];
        let links = link_columns(&cells, "SMQN", &["Base.esm"]).unwrap();
        assert_eq!(links["SMQN\\ParentNode"], "000801:Base.esm");
        assert_eq!(links["SMQN\\PreviousNode"], "");
    }

    #[test]
    fn saved_rows_of_every_open_plugin_are_dropped_together() {
        let row = |plugin: &str, local_id: u32| {
            let summary = RecordSummary {
                owner_plugin: "Master.esm".into(),
                local_id,
                signature: "SMQN".into(),
                plugin_index: 0,
                record_flags: 0,
                deleted: false,
                editor_id: None,
                name_text: None,
            };
            (("master.esm".to_string(), local_id), (0, plugin.to_string(), summary))
        };
        let mut rows = Rows::from([row("Master.esm", 1), row("A.esp", 2), row("B.esp", 3)]);
        let open = BTreeSet::from(["a.esp".to_string(), "b.esp".to_string()]);
        let removed = drop_open_rows(&mut rows, &open);
        assert_eq!(removed, [("Master.esm".to_string(), 2), ("Master.esm".to_string(), 3)]);
        assert_eq!(rows.keys().map(|key| key.1).collect::<Vec<_>>(), [1]);
    }

    #[test]
    fn an_unreadable_link_refuses_the_grid() {
        let cells = [json!({ "path": "SMBN\\PreviousNode", "value": "<opaque>", "editable": false })];
        assert_eq!(link_columns(&cells, "SMBN", &[]).unwrap_err().kind, "StoryNodesFailed");
    }
}
