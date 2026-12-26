use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, RwLock};
use std::time::SystemTime;

use radicle_ffi::localization::StringsSnapshot;
use radicle_ffi::records::{
    ConflictRow, RadicleNameKind, RecordInfo, RecordSearchQuery, ReferenceHit,
};
use serde_json::{json, Value};

use crate::cell_target::geometry::{asset_roots_for_runtime, open_asset_stack};
use crate::record_index::{RecordIndex, RecordIndexError};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
use crate::settings::Settings;
use crate::workspace_session::SessionStore;

pub struct RecordsTarget {
    pub(crate) runtime: RadicleRuntime,
    record_index: Option<Arc<RecordIndex>>,
    pub(crate) sessions: Option<Arc<SessionStore>>,
    pub(crate) settings: Arc<RwLock<Settings>>,
    // Lock order: env_state before this.
    names: Mutex<Option<NameTables>>,
}

/// The string tables of one env, and the loose and archive files they were read over.
struct NameTables {
    env: u64,
    loose: Vec<LooseStrings>,
    strings: StringsSnapshot,
}

type LooseStrings = (PathBuf, u64, Option<SystemTime>);

const NAME_LANGUAGE: &str = "en";

impl RecordsTarget {
    pub fn new(runtime: RadicleRuntime) -> Self {
        Self {
            runtime,
            record_index: None,
            sessions: None,
            settings: Arc::default(),
            names: Mutex::default(),
        }
    }

    pub(crate) fn with_settings(mut self, settings: Arc<RwLock<Settings>>) -> Self {
        self.settings = settings;
        self
    }

    pub(crate) fn with_sessions(mut self, sessions: Arc<SessionStore>) -> Self {
        self.sessions = Some(sessions);
        self
    }

    pub fn with_record_index(mut self, record_index: Option<Arc<RecordIndex>>) -> Self {
        self.record_index = record_index;
        self
    }

    fn search_records(&self, args: &[Value]) -> Result<Value, RpcError> {
        let query = parse_search_query_args(args)?;
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;

        // The index and the plain env search see inline names only.
        if needs_string_tables(&guard, &query) {
            let result = self.search_by_name(&guard, env, &query)?;
            return Ok(hits_value(&guard, result));
        }

        if let Some(index) = self.record_index.as_ref() {
            if RecordIndex::can_handle_query(&query) {
                match try_indexed_search(index, &guard, &query) {
                    Ok(Some(value)) => return Ok(value),
                    Ok(None) => {}
                    Err(err) => {
                        tracing::warn!(
                            error = %err,
                            "SQLite record index search failed; falling back to direct Radicle search"
                        );
                    }
                }
            }
        }

        let result = direct_search_records(env, &query, None)?;

        Ok(hits_value(&guard, result))
    }

    fn search_by_name(
        &self,
        guard: &LoadedEnvironmentState,
        env: &radicle_ffi::EnvHandle,
        query: &RecordSearchQuery,
    ) -> Result<radicle_ffi::records::RecordSearchResult, RpcError> {
        let roots = self.string_roots(guard);
        let loose = loose_string_files(&roots);
        let mut cache = self.names.lock().expect("name table lock poisoned");
        let current = cache
            .as_ref()
            .is_some_and(|tables| tables.env == env.instance_id() && tables.loose == loose);
        if !current {
            *cache = None;
            match self.load_string_tables(env, &roots) {
                Ok(strings) => {
                    *cache = Some(NameTables {
                        env: env.instance_id(),
                        loose,
                        strings,
                    });
                }
                Err(err) => tracing::warn!(
                    error = %err.message,
                    "string tables unavailable; searching without localized names"
                ),
            }
        }
        direct_search_records(env, query, cache.as_ref().map(|tables| &tables.strings))
    }

    fn string_roots(&self, guard: &LoadedEnvironmentState) -> Vec<PathBuf> {
        let folders = guard
            .plugins
            .iter()
            .filter_map(|p| Path::new(&p.path).parent().map(PathBuf::from));
        let mut roots: Vec<PathBuf> = Vec::new();
        for root in folders.chain(asset_roots_for_runtime(&self.runtime)) {
            if root.is_dir() && !roots.contains(&root) {
                roots.push(root);
            }
        }
        roots
    }

    fn load_string_tables(
        &self,
        env: &radicle_ffi::EnvHandle,
        roots: &[PathBuf],
    ) -> Result<StringsSnapshot, RpcError> {
        let lib = self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new("RadicleUnavailable", "Radicle native library is not loaded")
        })?;
        let assets = open_asset_stack(lib, roots)?;
        lib.strings_snapshot_from_assets(env, NAME_LANGUAGE, &assets)
            .map_err(|e| RpcError::new("StringsUnavailable", e.to_string()))
    }

    fn get_record_json(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let form_key = string_arg(args, 1).trim();
        let include_raw = bool_arg(args, 2);
        if plugin.is_empty() || form_key.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "GetRecordJson requires plugin and formKey arguments",
            ));
        }
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let raw_json = env
            .record_json(plugin, form_key, include_raw)
            .map_err(|e| RpcError::new("GetRecordJsonFailed", e.to_string()))?;
        serde_json::from_str(&raw_json)
            .map_err(|e| RpcError::new("RecordJsonDecodeFailed", e.to_string()))
    }

    fn get_record_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (owner_plugin, local_id, version_plugin) = parse_record_info_args(args)?;
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let info = match version_plugin.as_deref() {
            Some(vp) => env.record_info_in_plugin(&owner_plugin, local_id, vp),
            None => env.winner_info(&owner_plugin, local_id),
        }
        .map_err(|e| RpcError::new("GetRecordInfoFailed", e.to_string()))?;
        Ok(record_info_to_json(&info))
    }

    fn find_by_editor_id(&self, args: &[Value]) -> Result<Value, RpcError> {
        let editor_id = string_arg(args, 0).trim();
        if editor_id.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "FindByEditorId requires an editorId argument",
            ));
        }
        let sig = string_arg(args, 1).trim();
        let sig_opt = (!sig.is_empty()).then_some(sig);
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let info = env
            .find_editor_id_info(editor_id, sig_opt)
            .map_err(|e| RpcError::new("FindByEditorIdFailed", e.to_string()))?;
        Ok(record_info_to_json(&info))
    }

    fn scan_conflicts(&self, args: &[Value]) -> Result<Value, RpcError> {
        let level_filter = string_arg(args, 0).trim().to_ascii_lowercase();
        let category_filter = string_arg(args, 1).trim().to_ascii_lowercase();
        let limit = usize_arg(args, 2).unwrap_or(0);

        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let all_rows = env
            .classify_conflicts()
            .map_err(|e| RpcError::new("ScanConflictsFailed", e.to_string()))?;
        let plugin_names: Vec<&str> = guard.plugins.iter().map(|p| p.filename.as_str()).collect();
        let (filtered, total, truncated) =
            filter_conflict_rows(all_rows, &level_filter, &category_filter, limit);

        let rows: Vec<Value> = filtered.into_iter().map(conflict_row_to_json).collect();
        Ok(json!({
            "plugins": plugin_names,
            "rows": rows,
            "total": total,
            "truncated": truncated,
        }))
    }

    fn get_schema_tables(&self) -> Result<Value, RpcError> {
        let Some(lib) = self.runtime.library.as_ref() else {
            return Err(RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            ));
        };
        let raw_json = lib
            .schema_tables_json()
            .map_err(|e| RpcError::new("GetSchemaTablesFailed", e.to_string()))?;
        serde_json::from_str(&raw_json)
            .map_err(|e| RpcError::new("SchemaJsonDecodeFailed", e.to_string()))
    }

    fn get_referenced_by(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let hits = env
            .referenced_by(&plugin, local_id)
            .map_err(|e| RpcError::new("GetReferencedByFailed", e.to_string()))?;
        let rows = hits.into_iter().map(|hit| {
            let source = guard.plugins.get(hit.plugin_index).map(|info| info.filename.as_str());
            let info = source.and_then(|name| env.record_info_in_plugin(&hit.plugin, hit.local_id, name).ok());
            let mut row = ref_hit_to_json(hit);
            row["sourcePlugin"] = json!(source);
            row["editorId"] = json!(info.as_ref().and_then(|info| info.editor_id.as_deref()));
            row["signature"] = json!(info.as_ref().map(|info| info.signature.as_str()));
            row
        });
        Ok(Value::Array(rows.collect()))
    }

    fn get_references_from(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let env = require_env(&guard)?;
        let hits = env
            .references_from(&plugin, local_id)
            .map_err(|e| RpcError::new("GetReferencesFromFailed", e.to_string()))?;
        Ok(Value::Array(hits.into_iter().map(ref_hit_to_json).collect()))
    }
}

impl RpcTarget for RecordsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SearchRecords" => self.search_records(args),
            "SearchRecordsFiltered" => self.search_records_filtered(args),
            "GetRecordJson" => self.get_record_json(args),
            "GetRecordInfo" => self.get_record_info(args),
            "FindByEditorId" => self.find_by_editor_id(args),
            "ScanConflicts" => self.scan_conflicts(args),
            "GetSchemaTables" => self.get_schema_tables(),
            "GetReferencedBy" => self.get_referenced_by(args),
            "GetReferencesFrom" => self.get_references_from(args),
            "GetRecordFlags" => self.get_record_flags(args),
            "SetRecordFlagBits" => self.set_record_flag_bits(args),
            "SetVwdFromMeshes" => self.set_vwd_from_meshes(args),
            _ => Err(RpcError::unknown_method("records", method)),
        }
    }
}

const MULTIWORD_TOKEN_LIMIT: usize = 50_000;

fn intersect_token_hits(
    token_results: Vec<radicle_ffi::records::RecordSearchResult>,
    limit: usize,
) -> radicle_ffi::records::RecordSearchResult {
    let mut any_truncated = token_results.iter().any(|r| r.truncated);
    let mut iter = token_results.into_iter();
    let Some(first) = iter.next() else {
        return radicle_ffi::records::RecordSearchResult {
            hits: Vec::new(),
            truncated: false,
        };
    };
    let mut allowed: std::collections::HashSet<(usize, String)> = first
        .hits
        .iter()
        .map(|h| (h.plugin_index, h.form_key.clone()))
        .collect();
    for res in iter {
        let keys: std::collections::HashSet<(usize, String)> = res
            .hits
            .into_iter()
            .map(|h| (h.plugin_index, h.form_key))
            .collect();
        allowed.retain(|k| keys.contains(k));
    }
    let mut matched: Vec<_> = first
        .hits
        .into_iter()
        .filter(|h| allowed.contains(&(h.plugin_index, h.form_key.clone())))
        .collect();
    if limit > 0 && matched.len() > limit {
        matched.truncate(limit);
        any_truncated = true;
    }
    radicle_ffi::records::RecordSearchResult {
        hits: matched,
        truncated: any_truncated,
    }
}

fn needs_string_tables(guard: &LoadedEnvironmentState, query: &RecordSearchQuery) -> bool {
    let by_name = [&query.text, &query.display_name]
        .into_iter()
        .any(|term| term.as_deref().is_some_and(|t| !t.trim().is_empty()));
    by_name && guard.plugins.iter().any(|plugin| plugin.localized)
}

fn loose_string_files(roots: &[PathBuf]) -> Vec<LooseStrings> {
    let mut files: Vec<LooseStrings> = Vec::new();
    for root in roots {
        if let Ok(entries) = fs::read_dir(root.join("Strings")) {
            for entry in entries.flatten() {
                if let Ok(meta) = entry.metadata() {
                    files.push((entry.path(), meta.len(), meta.modified().ok()));
                }
            }
        }
        if let Ok(entries) = fs::read_dir(root) {
            for entry in entries.flatten() {
                let path = entry.path();
                if path.extension().is_some_and(|ext| ext.eq_ignore_ascii_case("ba2")) {
                    if let Ok(meta) = entry.metadata() {
                        files.push((path, meta.len(), meta.modified().ok()));
                    }
                }
            }
        }
    }
    files.sort();
    files
}

fn direct_search_records(
    env: &radicle_ffi::EnvHandle,
    query: &RecordSearchQuery,
    names: Option<&StringsSnapshot>,
) -> Result<radicle_ffi::records::RecordSearchResult, RpcError> {
    let search = |query: &RecordSearchQuery| {
        match names {
            Some(strings) => env.search_records_with_strings(query, strings),
            None => env.search_records(query),
        }
        .map_err(|e| RpcError::new("SearchRecordsFailed", e.to_string()))
    };
    let tokens: Vec<&str> = query
        .text
        .as_deref()
        .unwrap_or("")
        .split_whitespace()
        .collect();
    if tokens.len() <= 1 {
        return search(query);
    }
    let token_limit = query.limit.max(MULTIWORD_TOKEN_LIMIT);
    let mut results = Vec::with_capacity(tokens.len());
    for token in tokens {
        let mut token_query = query.clone();
        token_query.text = Some(token.to_string());
        token_query.limit = token_limit;
        results.push(search(&token_query)?);
    }
    Ok(intersect_token_hits(results, query.limit))
}

fn try_indexed_search(
    index: &RecordIndex,
    guard: &LoadedEnvironmentState,
    query: &RecordSearchQuery,
) -> Result<Option<Value>, RecordIndexError> {
    let mut plugin_entries = Vec::with_capacity(guard.plugins.len());
    for (idx, plugin) in guard.plugins.iter().enumerate() {
        let Some(stamp) = guard.plugin_stamps.get(idx).and_then(Option::as_ref) else {
            tracing::debug!(
                plugin = %plugin.filename,
                "Loaded snapshot stamp unavailable; using direct Radicle search"
            );
            return Ok(None);
        };
        let path = PathBuf::from(&plugin.path);
        // Intentionally non-blocking: use try_lock inside the index check so foreground
        // search never waits on a background SQLite FTS5 write and falls straight through
        // to Radicle's direct in-memory search (~3 ms on vanilla Fallout 4).
        match index.try_is_plugin_indexed_with_stamp(&path, stamp)? {
            Some(true) => {}
            Some(false) => {
                tracing::debug!(
                    plugin = %plugin.filename,
                    "SQLite record index missing or stale; using direct Radicle search"
                );
                return Ok(None);
            }
            None => {
                tracing::debug!(
                    plugin = %plugin.filename,
                    "SQLite record index busy; using direct Radicle search"
                );
                return Ok(None);
            }
        }
        plugin_entries.push((idx, path, plugin.filename.clone()));
    }
    let result = index.search(&plugin_entries, query)?;
    let hits: Vec<Value> = result
        .hits
        .into_iter()
        .map(|hit| {
            json!({
                "formKey": hit.form_key,
                "signature": hit.signature,
                "pluginIndex": hit.plugin_index,
                "plugin": hit.plugin,
                "editorId": hit.editor_id,
            })
        })
        .collect();
    Ok(Some(json!({
        "hits": hits,
        "truncated": result.truncated,
    })))
}

pub(crate) fn hits_value(
    guard: &LoadedEnvironmentState,
    result: radicle_ffi::records::RecordSearchResult,
) -> Value {
    let hits: Vec<Value> = result
        .hits
        .into_iter()
        .map(|hit| {
            let plugin_name = guard
                .plugins
                .get(hit.plugin_index)
                .map(|p| p.filename.as_str())
                .unwrap_or("");
            json!({
                "formKey": hit.form_key,
                "signature": hit.signature,
                "pluginIndex": hit.plugin_index,
                "plugin": plugin_name,
                "editorId": hit.editor_id,
            })
        })
        .collect();
    json!({
        "hits": hits,
        "truncated": result.truncated,
    })
}

pub(crate) fn require_env(
    guard: &crate::runtime::LoadedEnvironmentState,
) -> Result<&radicle_ffi::EnvHandle, RpcError> {
    guard.env.as_ref().ok_or_else(|| {
        RpcError::new(
            "EnvironmentUnavailable",
            "Load a game or plugins first.",
        )
    })
}

fn usize_arg(args: &[Value], index: usize) -> Option<usize> {
    args.get(index)
        .and_then(Value::as_u64)
        .and_then(|v| usize::try_from(v).ok())
}

fn opt_str_field(obj: &serde_json::Map<String, Value>, key: &str) -> Option<String> {
    obj.get(key)
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_string)
}

fn parse_search_query_args(args: &[Value]) -> Result<RecordSearchQuery, RpcError> {
    if let Some(obj) = args.first().and_then(Value::as_object) {
        let signatures = obj
            .get("signatures")
            .and_then(Value::as_array)
            .map(|items| {
                items
                    .iter()
                    .filter_map(Value::as_str)
                    .map(str::trim)
                    .filter(|s| !s.is_empty())
                    .map(str::to_string)
                    .collect()
            })
            .unwrap_or_default();
        return Ok(RecordSearchQuery {
            text: opt_str_field(obj, "text").or_else(|| opt_str_field(obj, "query")),
            form_id: opt_str_field(obj, "formId"),
            signatures,
            editor_id: opt_str_field(obj, "editorId"),
            editor_id_pattern: opt_str_field(obj, "editorIdPattern"),
            display_name: opt_str_field(obj, "displayName"),
            field_value: opt_str_field(obj, "fieldValue"),
            conflict_category_mask: obj
                .get("conflictCategoryMask")
                .and_then(Value::as_u64)
                .unwrap_or(0) as u32,
            limit: obj
                .get("limit")
                .and_then(Value::as_u64)
                .unwrap_or(200) as usize,
        });
    }

    let text = string_arg(args, 0).trim();
    let sig_raw = string_arg(args, 1).trim();
    let limit = usize_arg(args, 2).unwrap_or(200);
    let signatures: Vec<String> = sig_raw
        .split(',')
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_string)
        .collect();
    Ok(RecordSearchQuery {
        text: (!text.is_empty()).then(|| text.to_string()),
        signatures,
        limit,
        ..RecordSearchQuery::default()
    })
}

pub(crate) fn parse_local_id(value: &Value) -> Result<u32, RpcError> {
    if let Some(num) = value.as_u64() {
        return u32::try_from(num).map_err(|_| {
            RpcError::new("InvalidArgument", "localId exceeds u32 range")
        });
    }
    if let Some(raw) = value.as_str() {
        let trimmed = raw.trim();
        let hex = trimmed
            .strip_prefix("0x")
            .or_else(|| trimmed.strip_prefix("0X"))
            .unwrap_or(trimmed);
        return u32::from_str_radix(hex, 16).map_err(|_| {
            RpcError::new("InvalidArgument", format!("Invalid localId hex: {trimmed}"))
        });
    }
    Err(RpcError::new(
        "InvalidArgument",
        "localId must be an integer or hex string",
    ))
}

fn parse_record_info_args(args: &[Value]) -> Result<(String, u32, Option<String>), RpcError> {
    let first = string_arg(args, 0).trim();
    if let Some((id_part, plugin_part)) = first.split_once(':') {
        let local_id = parse_local_id(&Value::String(id_part.to_string()))?;
        let owner = plugin_part.trim();
        if owner.is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "Expected 'HEXID:Plugin.esm'",
            ));
        }
        let version_plugin = args
            .get(1)
            .and_then(Value::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(str::to_string);
        return Ok((owner.to_string(), local_id, version_plugin));
    }
    let (owner, local_id) = parse_form_key_args(args)?;
    let version_plugin = args
        .get(2)
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(str::to_string);
    Ok((owner, local_id, version_plugin))
}

pub(crate) fn parse_form_key_args(args: &[Value]) -> Result<(String, u32), RpcError> {
    let first = string_arg(args, 0).trim();
    if args.get(1).is_none_or(Value::is_null) {
        if let Some((id_part, plugin_part)) = first.split_once(':') {
            let local_id = parse_local_id(&Value::String(id_part.to_string()))?;
            let plugin = plugin_part.trim();
            if !plugin.is_empty() {
                return Ok((plugin.to_string(), local_id));
            }
        }
        return Err(RpcError::new(
            "InvalidArgument",
            "Expected (plugin, localId) or 'HEXID:Plugin.esm'",
        ));
    }
    if first.is_empty() {
        return Err(RpcError::new("InvalidArgument", "plugin argument is empty"));
    }
    let local_id = parse_local_id(&args[1])?;
    Ok((first.to_string(), local_id))
}

fn name_kind_str(kind: RadicleNameKind) -> &'static str {
    match kind {
        RadicleNameKind::Absent => "absent",
        RadicleNameKind::Inline => "inline",
        RadicleNameKind::StringId => "string_id",
        RadicleNameKind::Malformed => "malformed",
    }
}

fn format_form_key(plugin: &str, local_id: u32) -> String {
    format!("{local_id:06X}:{plugin}")
}

fn record_info_to_json(info: &RecordInfo) -> Value {
    json!({
        "ownerPlugin": info.owner_plugin,
        "localId": info.local_id,
        "formKey": format_form_key(&info.owner_plugin, info.local_id),
        "signature": info.signature,
        "pluginIndex": info.plugin_index,
        "recordFlags": info.record_flags,
        "deleted": info.deleted,
        "editorId": info.editor_id,
        "nameKind": name_kind_str(info.name_kind),
        "nameText": info.name_text,
        "nameStringId": info.name_string_id,
        "modelPath": info.model_path,
        "hasBounds": info.has_bounds,
        "boundsMin": info.bounds_min,
        "boundsMax": info.bounds_max,
    })
}

fn ref_hit_to_json(hit: ReferenceHit) -> Value {
    let form_key = format_form_key(&hit.plugin, hit.local_id);
    json!({
        "plugin": hit.plugin,
        "localId": hit.local_id,
        "formKey": form_key,
        "pluginIndex": hit.plugin_index,
        "subrecord": hit.subrecord,
        "offset": hit.offset,
    })
}

fn conflict_row_to_json(row: ConflictRow) -> Value {
    json!({
        "record": row.record,
        "level": row.level,
        "path": row.path,
        "category": row.category,
        "roles": row.roles,
    })
}

fn filter_conflict_rows(
    rows: Vec<ConflictRow>,
    level_filter: &str,
    category_filter: &str,
    limit: usize,
) -> (Vec<ConflictRow>, usize, bool) {
    let matching: Vec<ConflictRow> = rows
        .into_iter()
        .filter(|row| {
            let level_ok =
                level_filter.is_empty() || row.level.eq_ignore_ascii_case(level_filter);
            let cat_ok =
                category_filter.is_empty() || row.category.eq_ignore_ascii_case(category_filter);
            level_ok && cat_ok
        })
        .collect();
    let total = matching.len();
    if limit > 0 && total > limit {
        (matching.into_iter().take(limit).collect(), total, true)
    } else {
        (matching, total, false)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_form_key_pairs_and_combined_string() {
        let first_id: u32 = 4660;
        let second_id: u32 = 43981;
        let hex_arg = format!("0x{first_id:06X}");
        let combined_arg = format!("{second_id:06X}:SamplePatch.esp");

        let (plugin, id) = parse_form_key_args(&[json!("SampleMaster.esm"), json!(hex_arg)]).unwrap();
        assert_eq!(plugin, "SampleMaster.esm");
        assert_eq!(id, first_id);

        let (plugin2, id2) = parse_form_key_args(&[json!(combined_arg)]).unwrap();
        assert_eq!(plugin2, "SamplePatch.esp");
        assert_eq!(id2, second_id);

        assert!(parse_form_key_args(&[json!("invalid")]).is_err());

        let (owner, id3, vp) =
            parse_record_info_args(&[json!(combined_arg), json!("Override.esp")]).unwrap();
        assert_eq!(owner, "SamplePatch.esp");
        assert_eq!(id3, second_id);
        assert_eq!(vp.as_deref(), Some("Override.esp"));

        let (owner2, id4, vp2) =
            parse_record_info_args(&[json!("SampleMaster.esm"), json!(hex_arg), json!("Override.esp")])
                .unwrap();
        assert_eq!(owner2, "SampleMaster.esm");
        assert_eq!(id4, first_id);
        assert_eq!(vp2.as_deref(), Some("Override.esp"));
    }

    #[test]
    fn parses_search_query_object_and_positional_args() {
        let q1 = parse_search_query_args(&[json!({
            "text": "pistol",
            "signatures": ["WEAP", "AMMO"],
            "limit": 25
        })])
        .unwrap();
        assert_eq!(q1.text.as_deref(), Some("pistol"));
        assert_eq!(q1.signatures, vec!["WEAP", "AMMO"]);
        assert_eq!(q1.limit, 25);

        let q2 = parse_search_query_args(&[json!("sanctuary"), json!("CELL,WRLD"), json!(50)])
            .unwrap();
        assert_eq!(q2.text.as_deref(), Some("sanctuary"));
        assert_eq!(q2.signatures, vec!["CELL", "WRLD"]);
        assert_eq!(q2.limit, 50);
    }

    #[test]
    fn filters_conflict_rows_and_tracks_truncation() {
        let key_a = format!("{:06X}:SampleA.esm", 1u32);
        let key_b = format!("{:06X}:SampleA.esm", 2u32);
        let rows = vec![
            ConflictRow {
                record: key_a.clone(),
                level: "record".into(),
                path: "".into(),
                category: "conflict".into(),
                roles: vec!["master".into(), "winner".into()],
            },
            ConflictRow {
                record: key_a,
                level: "field".into(),
                path: "DATA.value".into(),
                category: "conflict".into(),
                roles: vec!["master".into(), "winner".into()],
            },
            ConflictRow {
                record: key_b,
                level: "record".into(),
                path: "".into(),
                category: "override".into(),
                roles: vec!["master".into(), "winner".into()],
            },
        ];
        let (out, total, truncated) = filter_conflict_rows(rows, "record", "", 1);
        assert_eq!(total, 2);
        assert!(truncated);
        assert_eq!(out.len(), 1);
    }

    #[test]
    fn intersect_token_hits_preserves_order_and_respects_limit() {
        use radicle_ffi::records::{RecordSearchHit, RecordSearchResult};
        let hit = |form_key: &str, plugin_index: usize| RecordSearchHit {
            form_key: form_key.to_string(),
            signature: "WEAP".to_string(),
            plugin_index,
            editor_id: form_key.to_string(),
        };
        let r1 = RecordSearchResult {
            hits: vec![hit("A", 0), hit("B", 0), hit("C", 1), hit("D", 0)],
            truncated: false,
        };
        let r2 = RecordSearchResult {
            hits: vec![hit("C", 1), hit("A", 0), hit("D", 0)],
            truncated: false,
        };
        let out = intersect_token_hits(vec![r1, r2], 2);
        let keys: Vec<&str> = out.hits.iter().map(|h| h.form_key.as_str()).collect();
        assert_eq!(keys, vec!["A", "C"]);
        assert!(out.truncated);
    }

    #[test]
    fn records_target_returns_clean_errors_without_loaded_env() {
        let target = RecordsTarget::new(RadicleRuntime::without_library());
        assert_eq!(
            target.invoke("SearchRecords", &[json!("test")]).unwrap_err().kind,
            "EnvironmentUnavailable"
        );
        assert_eq!(
            target.invoke("GetSchemaTables", &[]).unwrap_err().kind,
            "RadicleUnavailable"
        );
        assert_eq!(
            target.invoke("UnknownOp", &[]).unwrap_err().kind,
            "UnknownMethod"
        );
    }
}
