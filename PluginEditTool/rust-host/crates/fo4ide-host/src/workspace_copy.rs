use radicle_ffi::plugin_edit::{CopyAsNewNames, CopyStatus};
use radicle_ffi::PluginHandle;
use serde_json::{json, Value};

use crate::cell_target::geometry::open_asset_stack;
use crate::classic_plugin_ops::{mark_disabled, require_disableable};
use crate::strings_target::DEFAULT_LANGUAGE;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::workspace_records::{format_key, require, OpResult};
use crate::workspace_session::{normalize_session_key, parse_form_key};
use crate::workspace_target::WorkspaceTarget;

const MAX_BATCH_RECORDS: usize = 1000;
const DEFAULT_LINKED_LIMIT: usize = 200;

fn copy_message(status: CopyStatus, form_key: &str, target: &str) -> Result<String, RpcError> {
    match status {
        CopyStatus::Inserted => Ok(format!("Copied {form_key} as override in {target}.")),
        CopyStatus::Replaced => Ok(format!("Replaced {form_key} as override in {target}.")),
        CopyStatus::AlreadyExists => Ok(format!("EXISTS: {target} already contains {form_key}.")),
        CopyStatus::Unknown(code) => Err(RpcError::new(
            "CopyOverrideFailed",
            format!("Radicle returned unknown copy status {code}"),
        )),
    }
}

fn copy_failed(detail: impl std::fmt::Display) -> RpcError {
    RpcError::new("CopyOverrideFailed", detail.to_string())
}

fn listed(keys: &[&str]) -> String {
    let mut text = keys.iter().take(10).copied().collect::<Vec<_>>().join(", ");
    if keys.len() > 10 {
        text.push_str(&format!(" and {} more", keys.len() - 10));
    }
    text
}

fn held_keys<'a>(keys: &[&'a str], held: &[String]) -> Vec<&'a str> {
    keys.iter()
        .copied()
        .filter(|key| held.iter().any(|other| other.eq_ignore_ascii_case(key)))
        .collect()
}

/// `(count, limit)` when a deep copy is too large. Without `maxRecords` only the root and its links count.
fn over_limit(max_records: Option<usize>, total: usize, linked: usize) -> Option<(usize, usize)> {
    let (count, limit) = match max_records {
        Some(limit) => (total, limit),
        None => (linked + 1, DEFAULT_LINKED_LIMIT),
    };
    (count > limit).then_some((count, limit))
}

fn limit_refusal(max_records: Option<usize>, total: usize, linked: usize) -> Option<String> {
    let (count, limit) = over_limit(max_records, total, linked)?;
    Some(match max_records {
        Some(_) => format!("Deep copy would copy {count} records, exceeding max_records={limit}"),
        None => format!("Deep copy would copy {count} records counting linked ones, over the default limit of {limit}. Pass max_records={total} or more to allow it."),
    })
}

fn dry_run_message(form_key: &str, target: &str, keys: &[String], existing: usize) -> String {
    let count = keys.len();
    let listed = listed(&keys.iter().map(String::as_str).collect::<Vec<_>>());
    let held = if existing > 0 {
        format!(" {existing} of them are already in {target}.")
    } else {
        String::new()
    };
    format!("DRY RUN: deep copy of {form_key} would bring {count} record(s) into {target}: {listed}.{held} Nothing was written.")
}

#[derive(Debug)]
struct BatchItem {
    source: String,
    form_key: String,
}

fn parse_batch_items(raw: &str) -> Result<(Vec<BatchItem>, Vec<Value>), RpcError> {
    if raw.trim().is_empty() {
        return Err(RpcError::new("BatchItemsMissing", "Batch override item list is empty"));
    }
    let parsed: Value =
        serde_json::from_str(raw).map_err(|e| RpcError::new("InvalidBatchItems", e.to_string()))?;
    let Some(entries) = parsed.as_array() else {
        return Err(RpcError::new(
            "InvalidBatchItems",
            "Batch override items must be a JSON array",
        ));
    };
    if entries.len() > MAX_BATCH_RECORDS {
        return Err(RpcError::new(
            "BatchTooLarge",
            format!("Batch override accepts at most {MAX_BATCH_RECORDS} records"),
        ));
    }
    let mut items = Vec::new();
    let mut failures = Vec::new();
    let mut seen = std::collections::HashSet::new();
    for entry in entries {
        let source = entry.get("source").and_then(Value::as_str).unwrap_or("").trim();
        let form_key = entry.get("formKey").and_then(Value::as_str).unwrap_or("").trim();
        let reason = if source.is_empty() || form_key.is_empty() {
            Some("source and formKey are required".to_string())
        } else {
            match parse_form_key(form_key) {
                Err(err) => Some(err.message),
                Ok((local_id, owner)) if !seen.insert((local_id, owner.to_ascii_lowercase())) => {
                    Some("duplicate FormKey in batch".to_string())
                }
                Ok(_) => None,
            }
        };
        match reason {
            Some(reason) => failures.push(json!({
                "formKey": form_key,
                "source": source,
                "reason": reason,
            })),
            None => items.push(BatchItem {
                source: source.to_string(),
                form_key: form_key.to_string(),
            }),
        }
    }
    Ok((items, failures))
}

fn form_key_id(raw: &str) -> Option<(u32, String)> {
    parse_form_key(raw).ok().map(|(local_id, owner)| (local_id, owner.to_ascii_lowercase()))
}

/// The classic `CopyAsOverrideMany` reply, a JSON string.
fn batch_reply(
    total: usize,
    ok: usize,
    failures: Vec<Value>,
    existing: Vec<Value>,
    losing: Vec<Value>,
) -> Value {
    Value::String(
        json!({
            "total": total,
            "ok": ok,
            "failed": failures.len(),
            "failures": failures,
            "requiresOverwrite": !existing.is_empty(),
            "existing": existing,
            "requiresLoadOrderConfirmation": !losing.is_empty(),
            "losing": losing,
        })
        .to_string(),
    )
}

struct DeepKeys {
    /// Everything written, containing parents included.
    keys: Vec<String>,
    linked: Vec<String>,
    /// Child-group and linked records: what is checked along with the root.
    extra: Vec<String>,
    probe: PluginHandle,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum CopyMode {
    Override,
    Deep,
    Disabled,
}

struct CopyRequest<'a> {
    mode: CopyMode,
    source_name: &'a str,
    target_name: &'a str,
    form_key: &'a str,
    key: (&'a str, u32),
    overwrite: bool,
    allow_losing: bool,
    max_records: Option<usize>,
}

fn parse_max_records(args: &[Value], index: usize) -> Result<Option<usize>, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(None),
        Some(raw) => match raw.as_u64().and_then(|v| usize::try_from(v).ok()) {
            Some(n) if n > 0 => Ok(Some(n)),
            _ => Err(RpcError::new(
                "InvalidArgument",
                "max_records must be a positive integer",
            )),
        },
    }
}

impl WorkspaceTarget {
    pub(crate) fn copy_op(&self, method: &str, args: &[Value]) -> OpResult {
        Some(match method {
            "CopyAsOverride" => self.copy_as_override(args, CopyMode::Override),
            "DeepCopyAsOverride" => self.copy_as_override(args, CopyMode::Deep),
            "CopyAsOverrideMany" => self.copy_as_override_many(args),
            "CopyAsNewRecord" => self.copy_as_new_record(args),
            _ => return None,
        })
    }

    pub(crate) fn load_index(&self, plugin_arg: &str) -> usize {
        let Ok(path) = self.resolve_plugin_path(plugin_arg) else {
            return usize::MAX;
        };
        let file = Self::plugin_filename(&path);
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        guard
            .plugins
            .iter()
            .position(|info| info.filename.eq_ignore_ascii_case(&file))
            .unwrap_or(usize::MAX)
    }

    fn is_localized(&self, filename: &str) -> bool {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        guard
            .plugins
            .iter()
            .any(|info| info.localized && info.filename.eq_ignore_ascii_case(filename))
    }

    /// The load order's entry can be older than the target: its own header flag counts too.
    fn target_is_localized(&self, target: &std::path::Path) -> Result<bool, RpcError> {
        if self.is_localized(&Self::plugin_filename(target)) {
            return Ok(true);
        }
        let lib = self.require_library()?;
        let fail = |e: radicle_ffi::RadicleError| RpcError::new("TargetPluginUnreadable", e.to_string());
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        match sessions.get(&normalize_session_key(target)) {
            Some(session) => session.plugin.is_localized().map_err(fail),
            None if target.is_file() => lib.read_plugin(target).and_then(|plugin| plugin.is_localized()).map_err(fail),
            None => Ok(false),
        }
    }

    pub(crate) fn read_source_plugin(&self, plugin_arg: &str) -> Result<PluginHandle, RpcError> {
        let path = self.resolve_plugin_path(plugin_arg)?;
        let lib = self.require_library()?;
        {
            let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            if let Some(session) = sessions.get(&normalize_session_key(&path)).filter(|s| !s.is_stale()) {
                return session.snapshot_plugin(lib);
            }
        }
        lib.read_plugin(&path)
            .map_err(|e| RpcError::new("SourcePluginUnreadable", e.to_string()))
    }

    /// A localized source is read with its string tables, so the copy carries inline text.
    /// Constraint: Radicle refuses a copy whose text is missing, and nothing writes string IDs into a localized target.
    pub(crate) fn read_copy_source(&self, source_name: &str, target: &std::path::Path) -> Result<PluginHandle, RpcError> {
        if self.target_is_localized(target)? {
            let target_file = Self::plugin_filename(target);
            return Err(RpcError::new(
                "LocalizedStringsUnsupported",
                format!("{target_file} is localized; records cannot be copied into it yet"),
            ));
        }
        let path = self.resolve_plugin_path(source_name)?;
        let mut source = self.read_source_plugin(source_name)?;
        if self.is_localized(&Self::plugin_filename(&path)) {
            let folder = path.parent().map(std::path::Path::to_path_buf).unwrap_or_default();
            let mut roots = vec![folder.clone()];
            roots.extend(self.active_game_data_dir().filter(|data| *data != folder));
            let assets = open_asset_stack(self.require_library()?, &roots)?;
            source
                .load_strings(&folder.join("Strings"), DEFAULT_LANGUAGE, &assets)
                .map_err(|e| RpcError::new("StringTablesLoadFailed", e.to_string()))?;
        }
        Ok(source)
    }

    pub(crate) fn later_overrides(
        &self,
        target_filename: &str,
        plugin: &str,
        local_id: u32,
    ) -> (Vec<String>, Option<String>) {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return (Vec::new(), None);
        };
        let Some(target_index) = guard
            .plugins
            .iter()
            .position(|info| info.filename.eq_ignore_ascii_case(target_filename))
        else {
            return (Vec::new(), None);
        };
        match env.record_versions(plugin, local_id) {
            Ok(versions) => (
                versions
                    .into_iter()
                    .filter(|version| version.plugin_index > target_index)
                    .filter_map(|version| guard.plugins.get(version.plugin_index))
                    .map(|info| info.filename.clone())
                    .collect(),
                None,
            ),
            Err(err) => (
                Vec::new(),
                Some(format!("Override-order check skipped: {err}")),
            ),
        }
    }

    /// Probes the copy on empty plugins; a shallow one brings only the root and its parents.
    fn deep_copy_keys(
        &self,
        source: &PluginHandle,
        target_file: &str,
        (owner, local_id): (&str, u32),
    ) -> Result<DeepKeys, RpcError> {
        let lib = self.require_library()?;
        let copied = |deep: bool| -> Result<(PluginHandle, Vec<String>), RpcError> {
            let mut probe = lib.make_empty_plugin(target_file).map_err(copy_failed)?;
            probe.copy_record(source, deep, owner, local_id, true).map_err(copy_failed)?;
            let keys = probe.collect_form_keys().map_err(copy_failed)?;
            Ok((probe, keys))
        };
        let (probe, mut keys) = copied(true)?;
        let (_, parents) = copied(false)?;
        let linked = source.deep_copy_links(owner, local_id).map_err(copy_failed)?;
        let mut extra: Vec<String> = keys.iter().filter(|key| !parents.contains(key)).cloned().collect();
        extra.extend(linked.iter().cloned());
        for key in &linked {
            if !keys.iter().any(|other| other.eq_ignore_ascii_case(key)) {
                keys.push(key.clone());
            }
        }
        Ok(DeepKeys { keys, linked, extra, probe })
    }

    /// The `LOSES:` or `EXISTS:` answer that stops a copy before anything is written, else any warning.
    fn copy_refusal(
        &self,
        request: &CopyRequest<'_>,
        target_file: &str,
        extra: &[String],
    ) -> Result<(Option<Value>, Option<String>), RpcError> {
        let keys: Vec<&str> = std::iter::once(request.form_key)
            .chain(extra.iter().map(String::as_str))
            .collect();
        let mut warning = None;
        if !request.allow_losing {
            let mut later: Vec<String> = Vec::new();
            let mut lost = Vec::new();
            for key in &keys {
                let (local_id, owner) = parse_form_key(key)?;
                let (names, skipped) = self.later_overrides(target_file, &owner, local_id);
                warning = warning.or(skipped);
                if !names.is_empty() {
                    lost.push(*key);
                }
                let unseen: Vec<String> = names.into_iter().filter(|name| !later.contains(name)).collect();
                later.extend(unseen);
            }
            if !later.is_empty() {
                let message = format!(
                    "LOSES: {target_file} loads before {}, which also override {}. The copied override will not win until {target_file} loads after them.",
                    later.join(", "),
                    listed(&lost)
                );
                return Ok((Some(json!({ "ok": false, "message": message })), warning));
            }
        }
        if !request.overwrite && request.mode == CopyMode::Deep {
            let held = self
                .read_source_plugin(request.target_name)?
                .collect_form_keys()
                .map_err(copy_failed)?;
            let present = held_keys(&keys, &held);
            if !present.is_empty() {
                let message = format!(
                    "EXISTS: {target_file} already contains {} of these record(s): {}. Nothing was written.",
                    present.len(),
                    listed(&present)
                );
                return Ok((Some(json!({ "ok": false, "message": message })), warning));
            }
        }
        Ok((None, warning))
    }

    /// Why applying would stop.
    fn apply_blocker(
        &self,
        source: &PluginHandle,
        request: &CopyRequest<'_>,
        target_file: &str,
        deep: &mut DeepKeys,
    ) -> Result<Option<String>, RpcError> {
        if let Some(reason) = limit_refusal(request.max_records, deep.keys.len(), deep.linked.len()) {
            return Ok(Some(reason));
        }
        for key in &deep.linked {
            let (local_id, owner) = parse_form_key(key)?;
            if let Err(err) = deep.probe.copy_record(source, false, &owner, local_id, true) {
                return Ok(Some(format!("{key}: {err}")));
            }
        }
        let (refusal, _) = self.copy_refusal(request, target_file, &deep.extra)?;
        Ok(refusal.and_then(|reply| reply["message"].as_str().map(str::to_owned)))
    }

    /// The classic deep-copy dry run. Reads only.
    fn preview_deep_copy(&self, source: &PluginHandle, request: &CopyRequest<'_>) -> Result<Value, RpcError> {
        let target_path = self.resolve_plugin_path(request.target_name)?;
        let (_, target_file) = self.preflight_plugin_edit(&target_path, "CopyOverrideFailed")?;
        let mut deep = self.deep_copy_keys(source, &target_file, request.key)?;
        let held = self
            .read_source_plugin(request.target_name)?
            .collect_form_keys()
            .map_err(copy_failed)?;
        let existing = held_keys(&deep.keys.iter().map(String::as_str).collect::<Vec<_>>(), &held).len();
        let mut message = dry_run_message(request.form_key, &target_file, &deep.keys, existing);
        if let Some(reason) = self.apply_blocker(source, request, &target_file, &mut deep)? {
            message.push_str(&format!(" Applying as asked would be refused: {reason}"));
        }
        Ok(json!({ "ok": true, "message": message }))
    }

    pub(crate) fn copy_as_override(&self, args: &[Value], mode: CopyMode) -> Result<Value, RpcError> {
        let source_name = string_arg(args, 0).trim();
        let form_key = string_arg(args, 1).trim();
        let target_name = string_arg(args, 2).trim();
        require(source_name, "SourcePluginMissing", "Source plugin name")?;
        require(form_key, "FormKeyMissing", "Record FormKey")?;
        require(target_name, "TargetPluginMissing", "Target plugin name")?;
        let (local_id, owner) = parse_form_key(form_key)?;
        // Deep args: source, formKey, target, apply, overwrite, maxRecords, allowLosing.
        let (overwrite, allow_losing, max_records) = match mode {
            CopyMode::Override | CopyMode::Disabled => (bool_arg(args, 3), bool_arg(args, 4), None),
            CopyMode::Deep => (bool_arg(args, 4), bool_arg(args, 6), parse_max_records(args, 5)?),
        };
        let target_path = self.resolve_plugin_path(target_name)?;
        let source = self.read_copy_source(source_name, &target_path)?;
        if mode == CopyMode::Disabled {
            require_disableable(self, &source, &target_path, (&owner, local_id), form_key)?;
        }
        let request = CopyRequest {
            mode,
            source_name,
            target_name,
            form_key,
            key: (&owner, local_id),
            overwrite,
            allow_losing,
            max_records,
        };
        if mode == CopyMode::Deep && !bool_arg(args, 3) {
            return self.preview_deep_copy(&source, &request);
        }
        self.copy_one(&source, &request)
    }

    fn copy_one(&self, source: &PluginHandle, request: &CopyRequest<'_>) -> Result<Value, RpcError> {
        let target_path = self.resolve_plugin_path(request.target_name)?;
        let target_file = Self::plugin_filename(&target_path);
        let (mut linked, mut extra) = (Vec::new(), Vec::new());
        if request.mode == CopyMode::Deep {
            let deep = self.deep_copy_keys(source, &target_file, request.key)?;
            if let Some(reason) = limit_refusal(request.max_records, deep.keys.len(), deep.linked.len()) {
                return Err(RpcError::new("DeepCopyLimitExceeded", reason));
            }
            (linked, extra) = (deep.linked, deep.extra);
        }
        let (refusal, warning) = self.copy_refusal(request, &target_file, &extra)?;
        if let Some(reply) = refusal {
            return Ok(reply);
        }
        let (outcome, mut status) =
            self.edit_plugin_at(&target_path, "CopyOverrideFailed", |plugin| {
                let outcome = plugin
                    .copy_record(
                        source,
                        request.mode == CopyMode::Deep,
                        request.key.0,
                        request.key.1,
                        request.overwrite,
                    )
                    .map_err(|e| e.to_string())?;
                let changed = matches!(outcome, CopyStatus::Inserted | CopyStatus::Replaced);
                if changed && request.mode == CopyMode::Disabled {
                    mark_disabled(plugin, request.key)?;
                }
                for key in linked.iter().filter(|_| changed) {
                    let (local_id, owner) = parse_form_key(key).map_err(|e| e.message)?;
                    plugin
                        .copy_record(source, false, &owner, local_id, request.overwrite)
                        .map_err(|e| format!("{key}: {e}"))?;
                }
                Ok((outcome, changed))
            })?;
        let mut message = copy_message(outcome, request.form_key, &target_file)?;
        if !linked.is_empty() && outcome != CopyStatus::AlreadyExists {
            message.push_str(&format!(" {} linked record(s) came with it.", linked.len()));
        }
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(outcome != CopyStatus::AlreadyExists));
            obj.insert("message".to_string(), Value::String(message));
            obj.insert("formKey".to_string(), Value::String(request.form_key.to_string()));
            if let Some(warning) = warning {
                obj.insert("warning".to_string(), Value::String(warning));
            }
        }
        Ok(status)
    }

    pub(crate) fn copy_as_override_many(&self, args: &[Value]) -> Result<Value, RpcError> {
        let target_name = string_arg(args, 1).trim();
        require(target_name, "TargetPluginMissing", "Target plugin name")?;
        let (mut items, mut failures) = parse_batch_items(string_arg(args, 0))?;
        items.sort_by_cached_key(|item| self.load_index(&item.source));
        let target_path = self.resolve_plugin_path(target_name)?;
        // Items are sorted by source, so one parsed source (and its string tables) serves a whole run.
        let mut cached: Option<(String, PluginHandle)> = None;
        let overwrite = bool_arg(args, 2);
        let allow_losing = bool_arg(args, 3);
        let total = items.len() + failures.len();
        let (existing, losing) =
            self.batch_confirmations(target_name, &items, overwrite, allow_losing)?;
        if !existing.is_empty() || !losing.is_empty() {
            return Ok(batch_reply(total, 0, failures, existing, losing));
        }
        let mut copied = 0;
        for item in items {
            let (local_id, owner) = parse_form_key(&item.form_key)?;
            if !cached.as_ref().is_some_and(|(name, _)| name.eq_ignore_ascii_case(&item.source)) {
                cached = None;
            }
            let outcome = match cached.take() {
                Some(hit) => Ok(hit),
                None => self
                    .read_copy_source(&item.source, &target_path)
                    .map(|source| (item.source.clone(), source)),
            }
            .and_then(|entry| {
                let source = &cached.insert(entry).1;
                self.copy_one(
                    source,
                    &CopyRequest {
                        mode: CopyMode::Override,
                        source_name: &item.source,
                        target_name,
                        form_key: &item.form_key,
                        key: (&owner, local_id),
                        overwrite,
                        allow_losing,
                        max_records: None,
                    },
                )
            });
            match outcome {
                Ok(result) if result.get("ok") == Some(&Value::Bool(true)) => copied += 1,
                Ok(result) => failures.push(json!({
                    "formKey": item.form_key,
                    "source": item.source,
                    "reason": result.get("message").cloned().unwrap_or(Value::Null),
                })),
                Err(err) => failures.push(json!({
                    "formKey": item.form_key,
                    "source": item.source,
                    "reason": err.message,
                })),
            }
        }
        Ok(batch_reply(total, copied, failures, Vec::new(), Vec::new()))
    }

    /// The (existing, losing) rows the user has to confirm before anything is copied.
    fn batch_confirmations(
        &self,
        target_name: &str,
        items: &[BatchItem],
        overwrite: bool,
        allow_losing: bool,
    ) -> Result<(Vec<Value>, Vec<Value>), RpcError> {
        let mut existing = Vec::new();
        if !overwrite {
            let held = self
                .read_source_plugin(target_name)?
                .collect_form_keys()
                .map_err(|e| RpcError::new("CopyOverrideFailed", e.to_string()))?;
            let held: std::collections::HashSet<_> =
                held.iter().filter_map(|key| form_key_id(key)).collect();
            existing = items
                .iter()
                .filter(|item| form_key_id(&item.form_key).is_some_and(|id| held.contains(&id)))
                .map(|item| json!({ "formKey": item.form_key, "source": item.source }))
                .collect();
        }
        if !existing.is_empty() || allow_losing {
            return Ok((existing, Vec::new()));
        }
        let target_file = Self::plugin_filename(&self.resolve_plugin_path(target_name)?);
        let mut losing = Vec::new();
        for item in items {
            losing.extend(self.losing_row(&target_file, item)?);
        }
        Ok((existing, losing))
    }

    fn losing_row(&self, target_file: &str, item: &BatchItem) -> Result<Option<Value>, RpcError> {
        let Ok((local_id, owner)) = parse_form_key(&item.form_key) else { return Ok(None) };
        let (loads_after, unchecked) = self.later_overrides(target_file, &owner, local_id);
        if let Some(reason) = unchecked {
            let detail = format!("Nothing was copied. {}: {reason}", item.form_key);
            return Err(RpcError::new("CopyOverrideFailed", detail));
        }
        Ok((!loads_after.is_empty())
            .then(|| json!({ "formKey": item.form_key, "source": item.source, "loadsAfter": loads_after })))
    }

    pub(crate) fn copy_as_new_record(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source_name = string_arg(args, 0).trim();
        let form_key = string_arg(args, 1).trim();
        let target_name = string_arg(args, 2).trim();
        let new_editor_id = string_arg(args, 3).trim();
        require(source_name, "SourcePluginMissing", "Source plugin name")?;
        require(form_key, "FormKeyMissing", "Record FormKey")?;
        require(target_name, "TargetPluginMissing", "Target plugin name")?;
        let (local_id, owner) = parse_form_key(form_key)?;
        let target_path = self.resolve_plugin_path(target_name)?;
        let source = self.read_copy_source(source_name, &target_path)?;
        let (key, mut status) = self.edit_plugin_at(&target_path, "CopyAsNewFailed", |plugin| {
            let names = CopyAsNewNames {
                editor_id: new_editor_id,
                remove_prefix: "",
                remove_suffix: "",
                prefix: "",
                suffix: "",
            };
            let key = plugin
                .copy_record_as_new(&source, &owner, local_id, names)
                .map_err(|e| e.to_string())?;
            Ok((key, true))
        })?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("formKey".to_string(), format_key(&key.plugin, key.local_id));
        }
        Ok(status)
    }
}

#[cfg(test)]
#[path = "workspace_copy_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "workspace_copy_link_tests.rs"]
mod link_tests;
