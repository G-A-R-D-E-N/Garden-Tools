use std::path::{Path, PathBuf};

use radicle_ffi::element_ops::{ElementEdit, ElementOp, RecordCopy};
use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::{PluginHandle, RadiclePluginKind};
use serde_json::{json, Value};

use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::workspace_elements::{edit_reply, element_failed};
use crate::workspace_session::{normalize_session_key, parse_form_key};
use crate::workspace_target::WorkspaceTarget;

#[derive(Debug)]
pub(crate) struct BulkTarget {
    pub(crate) plugin: String,
    pub(crate) form_key: String,
}

#[derive(Debug, PartialEq, Eq)]
pub(crate) struct BulkElement {
    pub(crate) signature: String,
    pub(crate) occurrence: usize,
}

#[derive(Default)]
struct BulkTally {
    applied: usize,
    skipped: Vec<Value>,
    failures: Vec<Value>,
}

enum BulkOutcome {
    Applied,
    Skipped(&'static str),
    Failed(String),
}

impl BulkTally {
    fn add(&mut self, target: &BulkTarget, outcome: BulkOutcome) {
        match outcome {
            BulkOutcome::Applied => self.applied += 1,
            BulkOutcome::Skipped(reason) => self.skipped.push(bulk_row(target, reason)),
            BulkOutcome::Failed(reason) => self.failures.push(bulk_row(target, &reason)),
        }
    }

    fn reply(self) -> Value {
        let body = json!({ "applied": self.applied, "skipped": self.skipped, "failures": self.failures });
        Value::String(body.to_string())
    }
}

fn bulk_row(target: &BulkTarget, reason: &str) -> Value {
    json!({ "plugin": target.plugin, "formKey": target.form_key, "reason": reason })
}

/// `Authoring\SIG` or `Authoring\SIG[n]`; a missing index means the first occurrence.
pub(crate) fn bulk_element(path: &str) -> Option<BulkElement> {
    let rest = path.strip_prefix("Authoring\\")?;
    let signature = rest.get(..4)?;
    let tail = &rest[4..];
    let occurrence = if tail.is_empty() {
        0
    } else {
        let digits = tail.strip_prefix('[')?.strip_suffix(']')?;
        if !digits.bytes().all(|b| b.is_ascii_digit()) {
            return None;
        }
        digits.parse().ok()?
    };
    Some(BulkElement { signature: signature.to_string(), occurrence })
}

/// Entries that cannot name a record go straight to `failures`.
pub(crate) fn bulk_targets(text: &str, failures: &mut Vec<Value>) -> Result<Vec<BulkTarget>, RpcError> {
    let invalid = || RpcError::new("InvalidBulkTargets", "Targets must be a JSON array of {plugin, formKey}");
    let parsed: Value = serde_json::from_str(text).map_err(|_| invalid())?;
    let mut targets = Vec::new();
    for entry in parsed.as_array().ok_or_else(invalid)? {
        let field = |key: &str| entry.get(key).and_then(Value::as_str).unwrap_or_default().to_string();
        let target = BulkTarget { plugin: field("plugin"), form_key: field("formKey") };
        if target.plugin.is_empty() || target.form_key.is_empty() {
            failures.push(bulk_row(&target, "plugin and formKey are required"));
        } else if let Err(error) = parse_form_key(&target.form_key) {
            failures.push(bulk_row(&target, &error.message));
        } else {
            targets.push(target);
        }
    }
    Ok(targets)
}

fn check_source(source: &mut PluginHandle, record: &str, path: &str, element: &BulkElement) -> Result<(), RpcError> {
    let probe = format!("Authoring\\{}", element.signature);
    let text = source.describe_element(record, &probe, false).map_err(element_failed)?;
    let reply: Value = serde_json::from_str(&text).map_err(element_failed)?;
    if reply["error"].as_str().is_some_and(|error| error.ends_with("not found.")) {
        return Err(RpcError::new("RecordNotFound", format!("Record is not present: {record}")));
    }
    // A signature the record cannot author has no count; each target reports that itself.
    let count = reply["count"].as_u64();
    if count.is_some_and(|count| count <= element.occurrence as u64) {
        return Err(RpcError::new("ElementIndexOutOfRange", format!("Source record has no {path}")));
    }
    Ok(())
}

fn copy_one(
    destination: &mut PluginHandle,
    source: &mut PluginHandle,
    target: &BulkTarget,
    source_record: &str,
    element: &BulkElement,
    load_order: &[(String, RadiclePluginKind)],
) -> Result<(), String> {
    let (local_id, owner) = parse_form_key(&target.form_key).map_err(|e| e.message)?;
    let (source_id, source_owner) = parse_form_key(source_record).map_err(|e| e.message)?;
    let copy = RecordCopy {
        key: FormKeyRef { plugin: &owner, local_id },
        source_key: FormKeyRef { plugin: &source_owner, local_id: source_id },
        signature: &element.signature,
        occurrence: element.occurrence,
        load_order,
    };
    let failed = |cause: String| format!("ElementCopyFailed: {cause}");
    let text = destination.copy_record_subrecord(source, &copy).map_err(|e| failed(e.to_string()))?;
    let reply: Value = serde_json::from_str(&text).map_err(|e| failed(e.to_string()))?;
    if reply["copied"] == true {
        return Ok(());
    }
    Err(reply["reason"].as_str().unwrap_or("ElementCopyFailed: Unknown copy status").to_string())
}

fn remove_one(handle: &mut PluginHandle, name: &str, target: &BulkTarget, element: &BulkElement) -> BulkOutcome {
    // Constraint: these paths mean object template combinations to RemoveElement, never a bulk subrecord.
    if matches!(element.signature.as_str(), "OBTE" | "OBTS") {
        return BulkOutcome::Failed(
            "ElementNotAuthorable: Subrecord is coupled or has no independent authoring rule".to_string(),
        );
    }
    let path = format!("Authoring\\{}[{}]", element.signature, element.occurrence);
    let edit = ElementEdit {
        op: ElementOp::Remove,
        plugin_name: name,
        record: &target.form_key,
        path: &path,
        template: "",
        delta: 0,
    };
    let reply = handle.edit_element(&edit).map_err(element_failed).and_then(|text| edit_reply(&text));
    match reply {
        Ok((_, true)) => BulkOutcome::Applied,
        Ok((message, false)) => BulkOutcome::Failed(message),
        Err(error) if error.kind == "ElementIndexOutOfRange" => BulkOutcome::Skipped("Element is not present"),
        Err(error) => BulkOutcome::Failed(format!("{}: {}", error.kind, error.message)),
    }
}

impl WorkspaceTarget {
    pub(crate) fn loaded_order(&self) -> Vec<(String, RadiclePluginKind)> {
        let state = self.runtime.env_state.read().expect("env_state lock poisoned");
        state.plugins.iter().map(|p| (p.filename.clone(), p.kind)).collect()
    }

    /// The session's unsaved state when the plugin is open, otherwise the file.
    pub(crate) fn source_snapshot(&self, path: &Path) -> Result<PluginHandle, RpcError> {
        let lib = self.require_library()?;
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        match sessions.get(&normalize_session_key(path)) {
            Some(session) => session.snapshot_plugin(lib),
            None => lib
                .read_plugin(path)
                .map_err(|e| RpcError::new("SourcePluginUnreadable", e.to_string())),
        }
    }

    /// One transaction, so one undo entry, per destination plugin.
    fn each_target_plugin(
        &self,
        targets: &[BulkTarget],
        tally: &mut BulkTally,
        allow_override: bool,
        mut apply: impl FnMut(&mut PluginHandle, &str, &BulkTarget) -> BulkOutcome,
    ) {
        let mut groups: Vec<(PathBuf, Vec<&BulkTarget>)> = Vec::new();
        for target in targets {
            match self.resolve_plugin_path(&target.plugin) {
                Ok(path) => match groups.iter_mut().find(|(known, _)| *known == path) {
                    Some((_, members)) => members.push(target),
                    None => groups.push((path, vec![target])),
                },
                Err(error) => tally.add(target, BulkOutcome::Failed(format!("{}: {}", error.kind, error.message))),
            }
        }
        for (path, members) in groups {
            match self.apply_to_plugin(&path, &members, allow_override, &mut apply) {
                Ok(outcomes) => members.iter().zip(outcomes).for_each(|(t, o)| tally.add(t, o)),
                Err(error) => members.iter().for_each(|target| {
                    tally.add(target, BulkOutcome::Failed(format!("{}: {}", error.kind, error.message)));
                }),
            }
        }
    }

    fn apply_to_plugin(
        &self,
        path: &Path,
        members: &[&BulkTarget],
        allow_override: bool,
        apply: &mut impl FnMut(&mut PluginHandle, &str, &BulkTarget) -> BulkOutcome,
    ) -> Result<Vec<BulkOutcome>, RpcError> {
        let (lib, filename) = self.preflight_plugin_change(path, "ElementMutationFailed", allow_override)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.ensure_session_open(&mut sessions, path)?;
        session.run_transactional_rpc(lib, |handle| {
            let outcomes: Vec<_> = members.iter().map(|target| apply(handle, &filename, target)).collect();
            let changed = outcomes.iter().any(|o| matches!(o, BulkOutcome::Applied));
            Ok((outcomes, changed))
        })
    }

    pub(crate) fn copy_element_to_selected(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (record, path) = (string_arg(args, 1), string_arg(args, 2));
        let element = bulk_element(path).ok_or_else(|| {
            RpcError::new("ElementPathUnsupported", "Bulk copy requires an Authoring\\SIG or Authoring\\SIG[n] path")
        })?;
        let mut tally = BulkTally::default();
        let targets = bulk_targets(string_arg(args, 3), &mut tally.failures)?;
        parse_form_key(record)?;
        let mut source = self.source_snapshot(&self.resolve_plugin_path(string_arg(args, 0))?)?;
        check_source(&mut source, record, path, &element)?;
        let load_order = self.loaded_order();
        self.each_target_plugin(&targets, &mut tally, bool_arg(args, 4), |handle, _, target| {
            match copy_one(handle, &mut source, target, record, &element, &load_order) {
                Ok(()) => BulkOutcome::Applied,
                Err(reason) => BulkOutcome::Failed(reason),
            }
        });
        Ok(tally.reply())
    }

    pub(crate) fn remove_element_from_selected(&self, args: &[Value]) -> Result<Value, RpcError> {
        let element = bulk_element(string_arg(args, 0)).ok_or_else(|| {
            RpcError::new("ElementPathUnsupported", "Bulk removal requires an Authoring\\SIG or Authoring\\SIG[n] path")
        })?;
        let mut tally = BulkTally::default();
        let targets = bulk_targets(string_arg(args, 1), &mut tally.failures)?;
        self.each_target_plugin(&targets, &mut tally, bool_arg(args, 2), |handle, name, target| {
            remove_one(handle, name, target, &element)
        });
        Ok(tally.reply())
    }
}

#[cfg(test)]
mod tests {
    use super::{bulk_element, bulk_targets, BulkElement};
    use crate::workspace_elements::edit_reply;

    #[test]
    fn bulk_paths_are_authoring_subrecords_only() {
        let parsed = |path| bulk_element(path);
        assert_eq!(parsed("Authoring\\KWDA"), Some(BulkElement { signature: "KWDA".into(), occurrence: 0 }));
        assert_eq!(parsed("Authoring\\KWDA[2]"), Some(BulkElement { signature: "KWDA".into(), occurrence: 2 }));
        for refused in ["KWDA", "Authoring\\KWD", "Authoring\\KWDA[x]", "Authoring\\KWDA[+1]", "Authoring\\KWDA\\X"] {
            assert_eq!(parsed(refused), None, "{refused}");
        }
    }

    #[test]
    fn unusable_targets_become_failures_and_non_arrays_are_refused() {
        let mut failures = Vec::new();
        let text = r#"[{"plugin":"A.esp","formKey":"000800:A.esp"},{"plugin":"A.esp"},{"plugin":"A.esp","formKey":"zz"}]"#;
        assert_eq!(bulk_targets(text, &mut failures).unwrap().len(), 1);
        assert_eq!(failures.len(), 2);
        assert_eq!(bulk_targets("{}", &mut failures).unwrap_err().kind, "InvalidBulkTargets");
    }

    #[test]
    fn a_refusal_keeps_its_type_and_an_unchanged_reply_stages_nothing() {
        let refused = edit_reply(r#"{"error":{"type":"ElementBelowMinimum","message":"no"}}"#).unwrap_err();
        assert_eq!((refused.kind.as_str(), refused.message.as_str()), ("ElementBelowMinimum", "no"));
        let same = edit_reply(r#"{"changed":false,"message":"Subrecord is already present."}"#).unwrap();
        assert_eq!(same, ("Subrecord is already present.".to_string(), false));
        assert!(edit_reply("{}").is_err());
    }
}
