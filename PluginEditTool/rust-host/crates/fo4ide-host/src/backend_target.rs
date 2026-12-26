use std::collections::BTreeMap;
use std::path::PathBuf;
use std::sync::atomic::AtomicU64;
use std::sync::Arc;

use radicle_ffi::cells::RecordSummary;
use radicle_ffi::maintenance::UnusedMastersReport;
use radicle_ffi::{EnvPluginInfo, RadiclePluginKind};
use serde_json::{json, Value};

use crate::record_index::RecordIndex;
use crate::records_target::parse_form_key_args;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
use crate::workspace_target::WorkspaceTarget;

const STORY_NODES: [&str; 3] = ["SMQN", "SMBN", "SMEN"];

/// A record with the plugin that holds this version, named only for story nodes.
pub(crate) type Winner = (Option<String>, RecordSummary);

fn is_story_node(signature: &str) -> bool {
    STORY_NODES.contains(&signature)
}

pub struct BackendTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) workspace: Arc<WorkspaceTarget>,
    record_index: Option<Arc<RecordIndex>>,
    pub(crate) find_cancelled: AtomicU64,
}

fn usize_arg(args: &[Value], index: usize) -> Option<usize> {
    args.get(index)
        .and_then(Value::as_u64)
        .and_then(|v| usize::try_from(v).ok())
}

pub(crate) fn wrap(rows: Vec<Value>) -> Value {
    Value::String(Value::Array(rows).to_string())
}

pub(crate) fn page(len: usize, offset: Option<usize>, limit: Option<usize>) -> std::ops::Range<usize> {
    let start = offset.unwrap_or(0).min(len);
    let end = limit
        .filter(|&limit| limit > 0)
        .map_or(len, |limit| start.saturating_add(limit).min(len));
    start..end
}

fn signature_counts(signatures: impl Iterator<Item = String>) -> Vec<Value> {
    let mut counts: BTreeMap<String, usize> = BTreeMap::new();
    for signature in signatures.filter(|signature| signature != "TES4") {
        *counts.entry(signature).or_default() += 1;
    }
    counts
        .into_iter()
        .map(|(signature, count)| json!({ "signature": signature, "count": count }))
        .collect()
}

fn breadcrumb(signature: &str, editor_id: Option<&str>, name: Option<&str>, form_key: &str) -> Value {
    let label = [editor_id, name]
        .into_iter()
        .flatten()
        .find(|text| !text.is_empty())
        .unwrap_or(form_key);
    json!({ "Kind": signature, "Label": label, "FormKey": form_key })
}

/// A record outside any cell or world is shown as held by its winning plugin and record type.
fn file_containment(file: &str, record: Value) -> Vec<Value> {
    vec![
        json!({ "Kind": "Plugin", "Label": file, "FormKey": "" }),
        json!({ "Kind": "RecordType", "Label": record["Kind"], "FormKey": "" }),
        record,
    ]
}

/// Adds the record history's counts to a load order row; the winner has no version above it to lose to.
fn with_change_stats(mut row: Value, history: &[Value]) -> Value {
    let Some(entry) = history.iter().find(|entry| entry["LoadOrder"] == row["LoadOrder"]) else {
        return row;
    };
    let winner = row["IsWinner"] == true;
    row["Changes"] = entry["ChangedFields"].clone();
    row["Conflicts"] = if winner { json!(0) } else { entry["ChangedFields"].clone() };
    row["LastModified"] = entry["LastModified"].clone();
    row
}

/// Size on disk of a loaded master; a master that is not loaded has none.
fn master_size(plugins: &[EnvPluginInfo], name: &str) -> Option<u64> {
    let info = plugins.iter().find(|info| info.filename.eq_ignore_ascii_case(name))?;
    std::fs::metadata(&info.path).ok().map(|meta| meta.len())
}

pub(crate) fn find_plugin_index(
    guard: &LoadedEnvironmentState,
    name: &str,
) -> Result<usize, RpcError> {
    let name = name.trim();
    guard
        .plugins
        .iter()
        .position(|info| info.filename.eq_ignore_ascii_case(name))
        .ok_or_else(|| RpcError::new("PluginNotLoaded", format!("Plugin is not loaded: {name}")))
}

/// A master counts as used unless a complete usage report names it.
fn master_used(report: Option<&UnusedMastersReport>, name: &str) -> bool {
    let Some(report) = report else {
        return true;
    };
    !report.complete || !report.masters.iter().any(|unused| unused.eq_ignore_ascii_case(name))
}

impl BackendTarget {
    pub fn new(runtime: RadicleRuntime, workspace: Arc<WorkspaceTarget>) -> Self {
        Self {
            runtime,
            workspace,
            record_index: None,
            find_cancelled: AtomicU64::new(0),
        }
    }

    pub fn with_record_index(mut self, record_index: Option<Arc<RecordIndex>>) -> Self {
        self.record_index = record_index;
        self
    }

    fn cached_plugin_index(
        &self,
        guard: &LoadedEnvironmentState,
        plugin_index: usize,
    ) -> Option<(&RecordIndex, PathBuf)> {
        let index = self.record_index.as_deref()?;
        let stamp = guard.plugin_stamps.get(plugin_index)?.as_ref()?;
        let plugin = &guard.plugins[plugin_index];
        let path = PathBuf::from(&plugin.path);
        match index.try_is_plugin_indexed_with_stamp(&path, stamp) {
            Ok(Some(true)) => Some((index, path)),
            Ok(Some(false)) => {
                tracing::debug!(
                    plugin = %plugin.filename,
                    "SQLite record index missing or stale; using direct Radicle records"
                );
                None
            }
            Ok(None) => {
                tracing::debug!(
                    plugin = %plugin.filename,
                    "SQLite record index busy; using direct Radicle records"
                );
                None
            }
            Err(err) => {
                tracing::warn!(
                    plugin = %plugin.filename,
                    error = %err,
                    "SQLite record index check failed; using direct Radicle records"
                );
                None
            }
        }
    }

    pub(crate) fn with_env<T>(
        &self,
        read: impl FnOnce(&LoadedEnvironmentState, &radicle_ffi::EnvHandle) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(|| {
            RpcError::new("PluginBackendUnavailable", "Load a game or plugins first.")
        })?;
        read(&guard, env)
    }

    fn plugin_signature_counts(
        &self,
        guard: &LoadedEnvironmentState,
        env: &radicle_ffi::EnvHandle,
        index: usize,
    ) -> Result<BTreeMap<String, usize>, RpcError> {
        if let Some((db, path)) = self.cached_plugin_index(guard, index) {
            match db.signature_counts(&path) {
                Ok(counts) => return Ok(counts.into_iter().collect()),
                Err(err) => {
                    tracing::warn!(error = %err, "SQLite record index signature_counts failed; falling back");
                }
            }
        }
        let records = env
            .plugin_records(index)
            .map_err(|e| RpcError::new("GetPluginRecordTypesFailed", e.to_string()))?;
        let mut counts: BTreeMap<String, usize> = BTreeMap::new();
        for info in records {
            if info.signature != "TES4" {
                *counts.entry(info.signature).or_default() += 1;
            }
        }
        Ok(counts)
    }

    fn get_record_type_index(&self) -> Result<Value, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        if let Some(env) = guard.env.as_ref() {
            let mut totals: BTreeMap<String, usize> = BTreeMap::new();
            for index in 0..guard.plugins.len() {
                let counts = self.plugin_signature_counts(&guard, env, index)?;
                for (sig, count) in counts {
                    *totals.entry(sig).or_default() += count;
                }
            }
            let rows = totals
                .into_iter()
                .map(|(sig, count)| {
                    let friendly = crate::backend_reads::friendly_record_name(&sig);
                    json!({
                        "Type": sig,
                        "FriendlyName": friendly,
                        "Count": count,
                    })
                })
                .collect();
            return Ok(wrap(rows));
        }
        let lib = self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new("RadicleUnavailable", "radicle.dll is not loaded")
        })?;
        let signatures = lib
            .schema_record_signatures()
            .map_err(|e| RpcError::new("GetRecordTypeIndexFailed", e.to_string()))?;
        let rows = signatures
            .into_iter()
            .map(|sig| {
                let friendly = crate::backend_reads::friendly_record_name(&sig);
                json!({
                    "Type": sig,
                    "FriendlyName": friendly,
                    "Count": 0,
                })
            })
            .collect();
        Ok(wrap(rows))
    }

    fn get_plugin_record_types(&self, args: &[Value]) -> Result<Value, RpcError> {
        self.with_env(|guard, env| {
            let index = find_plugin_index(guard, string_arg(args, 0))?;
            if let Some((db, path)) = self.cached_plugin_index(guard, index) {
                match db.signature_counts(&path) {
                    Ok(counts) => {
                        let rows = counts
                            .into_iter()
                            .map(|(signature, count)| json!({ "signature": signature, "count": count }))
                            .collect();
                        return Ok(wrap(rows));
                    }
                    Err(err) => {
                        tracing::warn!(error = %err, "SQLite record index signature_counts failed; falling back");
                    }
                }
            }
            let records = env
                .plugin_records(index)
                .map_err(|e| RpcError::new("GetPluginRecordTypesFailed", e.to_string()))?;
            Ok(wrap(signature_counts(records.into_iter().map(|info| info.signature))))
        })
    }

    fn get_records_grid(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0);
        let signature = string_arg(args, 1).trim();
        let limit = usize_arg(args, 2);
        let offset = usize_arg(args, 3);
        if is_story_node(signature) {
            return self.story_grid(plugin, signature, offset, limit);
        }
        let data_dirs = self.workspace.game_data_dirs();
        self.with_env(|guard, env| {
            // A signature grid shows field cells, so it reads the plugin's unsaved view when there is one.
            let views = if signature.is_empty() {
                Vec::new()
            } else {
                let lib = self.workspace.require_library()?;
                self.workspace.session_views(lib, guard, plugin, false)?
            };
            let view = views.iter().find(|(name, _)| name.eq_ignore_ascii_case(plugin));
            let (name, source, index) = match view {
                Some((name, view)) => (name.as_str(), view, 0),
                None => {
                    let index = find_plugin_index(guard, plugin)?;
                    (guard.plugins[index].filename.as_str(), env, index)
                }
            };
            let reply = |total: usize, mut rows: Vec<Value>| -> Result<Value, RpcError> {
                if !signature.is_empty() {
                    self.add_grid_fields(guard, source, name, view.is_some(), &data_dirs, &mut rows)?;
                }
                Ok(Value::String(json!({ "total": total, "rows": rows }).to_string()))
            };
            if let Some((db, path)) = view.is_none().then(|| self.cached_plugin_index(guard, index)).flatten() {
                let sig_opt = (!signature.is_empty()).then_some(signature);
                match db.list_plugin_records(&path, sig_opt, offset.unwrap_or(0), limit) {
                    Ok((total, records)) => {
                        let rows = records
                            .into_iter()
                            .map(|rec| {
                                json!({
                                    "formKey": rec.form_key,
                                    "signature": rec.signature,
                                    "editorId": rec.editor_id,
                                    "name": rec.name_text,
                                    "flags": rec.record_flags,
                                    "deleted": rec.deleted,
                                })
                            })
                            .collect::<Vec<_>>();
                        return reply(total, rows);
                    }
                    Err(err) => {
                        tracing::warn!(error = %err, "SQLite record index list_plugin_records failed; falling back");
                    }
                }
            }
            let records = source
                .plugin_records(index)
                .map_err(|e| RpcError::new("GetRecordsGridFailed", e.to_string()))?;
            let matching: Vec<_> = records
                .into_iter()
                .filter(|info| info.signature != "TES4")
                .filter(|info| signature.is_empty() || info.signature == signature)
                .collect();
            let window = page(matching.len(), offset, limit);
            let rows = matching[window]
                .iter()
                .map(|info| {
                    json!({
                        "formKey": format!("{:06X}:{}", info.local_id, info.owner_plugin),
                        "signature": info.signature,
                        "editorId": info.editor_id,
                        "name": info.name_text,
                        "flags": info.record_flags,
                        "deleted": info.deleted,
                    })
                })
                .collect::<Vec<_>>();
            reply(matching.len(), rows)
        })
    }

    fn get_records_of_type(&self, args: &[Value]) -> Result<Value, RpcError> {
        let signature = string_arg(args, 0).trim();
        let filter = string_arg(args, 1).trim().to_ascii_lowercase();
        self.with_env(|saved, env| {
            let winners = env
                .winners_of(signature)
                .map_err(|e| RpcError::new("GetRecordsOfTypeFailed", e.to_string()))?;
            let winners: Vec<Winner> = if is_story_node(signature) {
                self.story_winners(saved, env, signature, winners)?
            } else {
                winners.into_iter().map(|info: RecordSummary| (None, info)).collect()
            };
            let matching: Vec<_> = winners
                .into_iter()
                .filter(|(_, info)| {
                    filter.is_empty()
                        || info.editor_id.as_deref().is_some_and(|id| id.to_ascii_lowercase().contains(&filter))
                        || info.name_text.as_deref().is_some_and(|name| name.to_ascii_lowercase().contains(&filter))
                })
                .collect();
            let window = page(matching.len(), usize_arg(args, 3), usize_arg(args, 2));
            let rows = matching[window]
                .iter()
                .map(|(plugin, info)| {
                    json!({
                        "formKey": format!("{:06X}:{}", info.local_id, info.owner_plugin),
                        "signature": info.signature,
                        "editorId": info.editor_id,
                        "name": info.name_text,
                        "pluginIndex": info.plugin_index,
                        "plugin": plugin,
                    })
                })
                .collect::<Vec<_>>();
            Ok(Value::String(
                json!({ "total": matching.len(), "rows": rows }).to_string(),
            ))
        })
    }

    fn get_containment_path(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        let fail = |e: radicle_ffi::RadicleError| RpcError::new("GetContainmentPathFailed", e.to_string());
        self.with_env(|guard, env| {
            let container = env.record_container(&plugin, local_id).map_err(fail)?;
            let mut nodes = [container.worldspace, container.cell]
                .into_iter()
                .flatten()
                .filter(|(owner, id)| *id != local_id || !owner.eq_ignore_ascii_case(&plugin))
                .chain([(plugin.clone(), local_id)])
                .map(|(owner, id)| {
                    let info = env.winner_info(&owner, id).map_err(fail)?;
                    let form_key = format!("{id:06X}:{owner}");
                    Ok(breadcrumb(&info.signature, info.editor_id.as_deref(), info.name_text.as_deref(), &form_key))
                })
                .collect::<Result<Vec<_>, RpcError>>()?;
            if nodes.len() == 1 {
                let index = env.winner_info(&plugin, local_id).map_err(fail)?.plugin_index;
                if let Some(loaded) = guard.plugins.get(index) {
                    nodes = file_containment(&loaded.filename, nodes.remove(0));
                }
            }
            Ok(wrap(nodes))
        })
    }

    fn get_record_plugin_matrix(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        self.with_env(|guard, env| {
            let versions = env
                .record_versions(&plugin, local_id)
                .map_err(|e| RpcError::new("GetRecordPluginMatrixFailed", e.to_string()))?;
            let winner = versions.iter().map(|info| info.plugin_index).max();
            // The counts are extra: the stack still lists its plugins when the history cannot be read.
            let history: Vec<Value> = env
                .record_history_json(&plugin, local_id)
                .ok()
                .and_then(|raw| serde_json::from_str(&raw).ok())
                .unwrap_or_default();
            let rows = versions
                .iter()
                .filter_map(|info| {
                    let loaded = guard.plugins.get(info.plugin_index)?;
                    Some(json!({
                        "Plugin": loaded.filename,
                        "LoadOrder": info.plugin_index,
                        "Kind": crate::backend_reads::plugin_kind_label(loaded.kind, loaded.master_flag),
                        "IsOverride": !loaded.filename.eq_ignore_ascii_case(&plugin),
                        "IsWinner": Some(info.plugin_index) == winner,
                    }))
                })
                .map(|row| with_change_stats(row, &history))
                .collect::<Vec<_>>();
            Ok(wrap(rows))
        })
    }

    fn list_masters(&self, args: &[Value]) -> Result<Value, RpcError> {
        let requested = string_arg(args, 0);
        let staged = self.workspace.staged_header(requested)?;
        self.with_env(|guard, env| {
            let index = find_plugin_index(guard, requested)?;
            let info = &guard.plugins[index];
            let names: Vec<(String, bool)> = match &staged {
                Some(header) => header
                    .masters
                    .iter()
                    .map(|name| (name.clone(), find_plugin_index(guard, name).is_ok()))
                    .collect(),
                None => (0..info.master_count)
                    .map(|master_index| {
                        env.plugin_master(index, master_index)
                            .map(|master| (master.filename, master.resolved))
                            .map_err(|e| RpcError::new("ListMastersFailed", e.to_string()))
                    })
                    .collect::<Result<Vec<_>, _>>()?,
            };
            // The usage report reads the saved plugin, so it says nothing about unsaved edits.
            let dirty = staged.as_ref().is_some_and(|header| header.dirty);
            let unused = (!dirty).then(|| env.unused_masters(&info.filename).ok()).flatten();
            let masters: Vec<Value> = names
                .into_iter()
                .enumerate()
                .map(|(master_index, (name, resolved))| {
                    json!({
                        "index": master_index,
                        "size": master_size(&guard.plugins, &name),
                        "used": master_used(unused.as_ref(), &name),
                        "name": name,
                        "resolved": resolved,
                    })
                })
                .collect();
            let header = staged.as_ref().map_or(info, |staged| &staged.info);
            Ok(Value::String(
                json!({
                    "pluginName": info.filename,
                    "masters": masters,
                    "light": header.kind == RadiclePluginKind::Light,
                    "master": header.master_flag,
                    "localized": header.localized,
                    "dirty": dirty,
                })
                .to_string(),
            ))
        })
    }

    fn get_active_plugins(&self) -> Value {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        wrap(
            guard
                .plugins
                .iter()
                .map(|info| Value::String(info.filename.clone()))
                .collect(),
        )
    }

    fn get_load_order_summary(&self) -> Result<Value, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let light = guard
            .plugins
            .iter()
            .filter(|info| info.kind == RadiclePluginKind::Light)
            .count();
        let masters = guard.plugins.iter().filter(|info| info.master_flag).count();
        let unresolved: usize = guard
            .plugins
            .iter()
            .map(|info| info.unresolved_master_count)
            .sum();
        let plugin_names: Vec<String> = guard
            .plugins
            .iter()
            .map(|info| info.filename.clone())
            .collect();
        let mut total_records = 0usize;
        let mut plugin_details = Vec::with_capacity(guard.plugins.len());
        for (index, info) in guard.plugins.iter().enumerate() {
            let record_count = match guard.env.as_ref() {
                Some(env) => self
                    .plugin_signature_counts(&guard, env, index)?
                    .values()
                    .sum(),
                None => 0,
            };
            total_records = total_records.saturating_add(record_count);
            plugin_details.push(json!({
                "Name": info.filename,
                "Kind": crate::backend_reads::plugin_kind_label(info.kind, info.master_flag),
                "RecordCount": record_count,
                "LoadOrder": index,
                "Localized": info.localized,
            }));
        }
        Ok(Value::String(
            json!({
                "TotalRecords": total_records,
                "PluginCount": guard.plugins.len(),
                "Plugins": plugin_names,
                "pluginDetails": plugin_details,
                "pluginCount": guard.plugins.len(),
                "lightCount": light,
                "masterCount": masters,
                "unresolvedMasters": unresolved,
                "instancePath": guard.instance_path,
                "profile": guard.profile,
            })
            .to_string(),
        ))
    }
}

impl RpcTarget for BackendTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetRecordTypeIndex" => self.get_record_type_index(),
            "GetPluginRecordTypes" => self.get_plugin_record_types(args),
            "GetRecordsGrid" => self.get_records_grid(args),
            "GetRecordsOfType" => self.get_records_of_type(args),
            "GetContainmentPath" => self.get_containment_path(args),
            "GetRecordPluginMatrix" => self.get_record_plugin_matrix(args),
            "GetConflictMatrix" => self.get_conflict_matrix(args),
            "GetRecordDetails" => self.get_record_details(args),
            "GetConflicts" => self.get_conflicts(),
            "List" | "ListMasters" => self.list_masters(args),
            "GetActivePlugins" | "GetPlugins" => Ok(self.get_active_plugins()),
            "GetLoadOrderSummary" => self.get_load_order_summary(),
            _ => match self.invoke_read(method, args) {
                Some(result) => result,
                None => self.workspace.invoke(method, args),
            },
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::settings::Settings;
    use std::sync::RwLock;

    fn target() -> BackendTarget {
        let runtime = RadicleRuntime::without_library();
        let workspace = Arc::new(WorkspaceTarget::new(
            runtime.clone(),
            Arc::new(RwLock::new(Settings::default())),
        ));
        BackendTarget::new(runtime, workspace)
    }

    #[test]
    fn paging_clamps_offset_and_treats_zero_limit_as_unbounded() {
        assert_eq!(page(10, None, None), 0..10);
        assert_eq!(page(10, Some(4), Some(3)), 4..7);
        assert_eq!(page(10, Some(8), Some(5)), 8..10);
        assert_eq!(page(10, Some(99), Some(5)), 10..10);
        assert_eq!(page(10, Some(2), Some(0)), 2..10);
    }

    #[test]
    fn signature_counts_skip_the_header_and_sort() {
        let rows = signature_counts(
            ["WEAP", "TES4", "ARMO", "WEAP"].into_iter().map(str::to_string),
        );
        assert_eq!(rows[0], json!({"signature": "ARMO", "count": 1}));
        assert_eq!(rows[1], json!({"signature": "WEAP", "count": 2}));
    }

    #[test]
    fn breadcrumbs_label_by_editor_id_then_name_then_form_key() {
        let label = |editor_id, name| breadcrumb("CELL", editor_id, name, "000001:A.esm")["Label"].clone();
        assert_eq!(label(Some("Vault"), Some("Vault 111")), "Vault");
        assert_eq!(label(Some(""), Some("Vault 111")), "Vault 111");
        assert_eq!(label(None, None), "000001:A.esm");
    }

    // Regression: the load order stack shows no counts, or blames the winning plugin for losing its own changes.
    #[test]
    fn load_order_rows_take_the_history_counts() {
        let history = [
            json!({ "LoadOrder": 0, "ChangedFields": 0, "LastModified": "a" }),
            json!({ "LoadOrder": 2, "ChangedFields": 3, "LastModified": "b" }),
        ];
        let row = |order: usize, winner: bool| {
            with_change_stats(json!({ "LoadOrder": order, "IsWinner": winner }), &history)
        };
        let beaten = row(2, false);
        assert_eq!((&beaten["Changes"], &beaten["Conflicts"], &beaten["LastModified"]), (&json!(3), &json!(3), &json!("b")));
        let wins = row(2, true);
        assert_eq!((&wins["Changes"], &wins["Conflicts"]), (&json!(3), &json!(0)));
        assert_eq!(row(1, false).get("Changes"), None);
    }

    // Regression: the File Header lists every master size as unknown, and ordinary records lose "Contained in".
    #[test]
    fn masters_have_a_size_and_loose_records_a_containing_file() {
        let dir = tempfile::tempdir().unwrap();
        let path = dir.path().join("Base.esm");
        std::fs::write(&path, b"TES4").unwrap();
        let plugins = [EnvPluginInfo {
            filename: "Base.esm".into(),
            path: path.to_string_lossy().into_owned(),
            kind: RadiclePluginKind::Full,
            master_flag: true,
            localized: false,
            master_count: 0,
            unresolved_master_count: 0,
        }];
        assert_eq!(master_size(&plugins, "base.ESM"), Some(4));
        assert_eq!(master_size(&plugins, "Gone.esm"), None);

        let record = breadcrumb("WEAP", Some("Gun"), None, "000800:Base.esm");
        let chain = file_containment("Base.esm", record.clone());
        assert_eq!((&chain[0]["Label"], &chain[1]["Label"], &chain[2]), (&json!("Base.esm"), &json!("WEAP"), &record));
    }

    #[test]
    fn reads_without_an_environment_report_unavailable() {
        let target = target();
        for method in ["GetConflicts", "GetRecordsOfType", "GetPluginRecordTypes", "List"] {
            let err = target
                .invoke(method, &[json!("Mod.esp"), json!("WEAP")])
                .unwrap_err();
            assert_eq!(err.kind, "PluginBackendUnavailable", "{method}");
        }
        assert_eq!(
            target.invoke("GetRecordTypeIndex", &[]).unwrap_err().kind,
            "RadicleUnavailable"
        );
        assert_eq!(target.invoke("GetActivePlugins", &[]).unwrap(), "[]");
        assert_eq!(target.invoke("GetPlugins", &[]).unwrap(), "[]");
        let summary_raw = target.invoke("GetLoadOrderSummary", &[]).unwrap();
        let summary: Value = serde_json::from_str(summary_raw.as_str().unwrap()).unwrap();
        assert_eq!(summary["TotalRecords"], 0);
        assert_eq!(summary["PluginCount"], 0);
        assert_eq!(summary["Plugins"], json!([]));
        assert_eq!(summary["pluginDetails"], json!([]));
    }

    #[test]
    fn only_a_complete_usage_report_marks_a_master_unused() {
        let report = |complete| UnusedMastersReport { masters: vec!["Spare.esm".to_string()], complete };
        assert!(!master_used(Some(&report(true)), "spare.ESM"));
        assert!(master_used(Some(&report(true)), "Fallout4.esm"));
        assert!(master_used(Some(&report(false)), "Spare.esm"));
        assert!(master_used(None, "Spare.esm"));
    }

    #[test]
    fn write_methods_route_to_the_workspace_target() {
        let target = target();
        let err = target
            .invoke("DeleteRecord", &[json!("Mod.esp"), json!("")])
            .unwrap_err();
        assert_eq!(err.kind, "FormKeyMissing");
        assert_eq!(target.invoke("NoSuchOp", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn host_services_register_backend_aliases_without_duplicates() {
        let dir = tempfile::tempdir().unwrap();
        let services = crate::HostServices::build(
            dir.path().to_path_buf(),
            None,
            dir.path().join("fo4ide-host.exe"),
        )
        .unwrap();
        let names = services.dispatcher.target_names();
        for name in ["backend", "masters", "plugin", "workspace"] {
            assert!(names.iter().any(|n| n == name), "{name}");
        }
        let response = services.dispatcher.invoke("backend", "GetActivePlugins", &[]);
        assert!(format!("{response:?}").contains("[]"));
    }
}
