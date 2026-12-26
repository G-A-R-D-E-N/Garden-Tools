use std::collections::BTreeSet;
use std::io::Write as _;
use std::path::{Path, PathBuf};

use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Value};

use crate::patch_plan::name_list;
use crate::patch_rpc::patch_name;
use crate::plugin_tools::refuse_unsaved_in;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::workspace_copy::CopyMode;
use crate::workspace_plugin_ops::string_list_arg;
use crate::workspace_session::normalize_session_key;
use crate::workspace_target::WorkspaceTarget;

type Reply = Result<Value, RpcError>;

const MERGE_FAILED: &str = "MergePluginsFailed";
const DELTA_FAILED: &str = "DeltaPatchFailed";
const FLAG_FAILED: &str = "SetPluginFlagFailed";
const REPORT_LINES: usize = 50;
const REPLACED_KEYS: usize = 5;
const DISABLED_BIT: u32 = 11;

pub(crate) fn invoke(ws: &WorkspaceTarget, method: &str, args: &[Value]) -> Option<Reply> {
    Some(match method {
        "MergePlugins" => merge_plugins(ws, args),
        "CreateDeltaPatch" => delta_patch(ws, args),
        "FlagEslBatch" => flag_esl_batch(ws, args),
        "CopyAsDisabledOverride" => ws.copy_as_override(args, CopyMode::Disabled).map(|reply| {
            match (reply["message"].as_str(), reply["warning"].as_str()) {
                (Some(done), Some(warning)) if !warning.is_empty() => Value::String(format!("{done} {warning}")),
                _ => reply["message"].clone(),
            }
        }),
        _ => return None,
    })
}

fn failed(kind: &str, detail: impl std::fmt::Display) -> RpcError {
    RpcError::new(kind, detail.to_string())
}

fn loaded_path(ws: &WorkspaceTarget, name: &str) -> Result<Option<PathBuf>, RpcError> {
    match ws.resolve_plugin_path(name) {
        Ok(path) => Ok(Some(path)),
        Err(err) if err.kind == "PluginNotLoaded" => Ok(None),
        Err(err) => Err(err),
    }
}

fn text(value: &Value) -> &str {
    value.as_str().unwrap_or_default()
}

fn rows(value: &Value) -> &[Value] {
    value.as_array().map(Vec::as_slice).unwrap_or_default()
}

fn refusal_lines(report: &Value) -> String {
    let refused = rows(&report["refused"]);
    let mut lines = String::new();
    for item in refused.iter().take(REPORT_LINES) {
        lines.push_str(&format!("\n  {}", text(&item["source"])));
        if !text(&item["record"]).is_empty() {
            lines.push_str(&format!(" {} {}", text(&item["signature"]), text(&item["record"])));
        }
        lines.push_str(&format!(": {}", text(&item["reason"])));
    }
    if refused.len() > REPORT_LINES {
        lines.push_str(&format!("\n  ...and {} more.", refused.len() - REPORT_LINES));
    }
    lines
}

fn summary_lines(report: &Value, target: &str, dry_run: bool) -> String {
    let renumbered = rows(&report["renumbered"]);
    let masters = rows(&report["masters_added"]);
    let replaced = rows(&report["target_replaced"]);
    let mut lines = format!(
        "{} new record(s) copied, {} override record(s) copied ({} replaced earlier copies), {} renumbered, {} master(s) added.",
        report["native_records_copied"],
        report["override_records_copied"],
        report["overrides_replaced"],
        renumbered.len(),
        masters.len()
    );
    if !replaced.is_empty() {
        let verb = if dry_run { "would replace" } else { "replaced" };
        lines.push_str(&format!("\n  {verb} {} record(s) already in {target}:", replaced.len()));
        for key in replaced.iter().take(REPLACED_KEYS) {
            lines.push_str(&format!(" {}", text(key)));
        }
        if replaced.len() > REPLACED_KEYS {
            lines.push_str(" ...");
        }
    }
    for item in renumbered.iter().take(REPORT_LINES) {
        lines.push_str(&format!(
            "\n  renumbered {} {} -> {}",
            text(&item["signature"]),
            text(&item["from"]),
            text(&item["to"])
        ));
    }
    if renumbered.len() > REPORT_LINES {
        lines.push_str(&format!("\n  ...and {} more renumbered.", renumbered.len() - REPORT_LINES));
    }
    for master in masters {
        lines.push_str(&format!("\n  master added {}", text(master)));
    }
    lines
}

fn dry_run_merge_text(report: &Value, sources: usize, target: &str) -> String {
    if report["status"] != "merged" {
        return format!("DRY RUN: REFUSED. {}.{}", text(&report["message"]), refusal_lines(report));
    }
    format!(
        "DRY RUN: would merge {sources} plugin(s) into {target}. {}\n{} record(s) would be listed in a FormID map next to {target}.\nRe-run with apply=true to write them.",
        summary_lines(report, target, true),
        rows(&report["moved"]).len()
    )
}

fn run_merge(plugin: &mut PluginHandle, env: &EnvHandle, sources: &[String], apply: bool) -> Result<Value, String> {
    let report = plugin.merge_plugins(env, sources, apply).map_err(|e| e.to_string())?;
    serde_json::from_str(&report).map_err(|e| e.to_string())
}

fn write_map(path: &Path, map: &str) -> std::io::Result<()> {
    let folder = path.parent().unwrap_or(Path::new("."));
    let mut file = tempfile::NamedTempFile::new_in(folder)?;
    file.write_all(map.as_bytes())?;
    file.persist(path)?;
    Ok(())
}

fn merge_plugins(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let raw_target = string_arg(args, 1).trim();
    if raw_target.is_empty() {
        return Err(RpcError::new("TargetPluginMissing", "Choose a target plugin to merge into."));
    }
    let target = patch_name(raw_target)?;
    let sources = name_list(args.first())
        .iter()
        .map(|name| patch_name(name))
        .collect::<Result<Vec<_>, _>>()?;
    if sources.is_empty() {
        return Err(RpcError::new("MergeNeedsSources", "Choose at least one source plugin to merge."));
    }
    if sources.iter().any(|source| source.eq_ignore_ascii_case(&target)) {
        let message = format!("The target plugin cannot also be a source: {target}");
        return Err(RpcError::new("MergeTargetIsSource", message));
    }
    let apply = bool_arg(args, 2);
    let count = {
        let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
        let mut indexes = BTreeSet::new();
        for source in &sources {
            let index = guard.plugins.iter().position(|info| info.filename.eq_ignore_ascii_case(source));
            indexes.insert(index.ok_or_else(|| {
                RpcError::new("SourcePluginNotLoaded", format!("Source plugin is not loaded: {source}"))
            })?);
        }
        indexes.len()
    };
    let path = loaded_path(ws, &target)?;
    if path.is_none() && apply {
        let message = format!("Target plugin is not loaded yet: {target}");
        return Err(RpcError::new("TargetPluginNotLoaded", message));
    }
    if let Some(path) = &path {
        ws.preflight_plugin_edit(path, MERGE_FAILED)?;
    }
    refuse_unsaved_in(ws, |_| sources.clone())?;
    let no_env = || RpcError::new("EnvironmentNotLoaded", "Load a game or plugins first.");

    let Some(path) = path.filter(|_| apply) else {
        let mut trial = match loaded_path(ws, &target)? {
            Some(path) => ws.read_source_plugin(&path.to_string_lossy())?,
            None => ws
                .require_library()?
                .make_empty_plugin(&target)
                .map_err(|e| failed(MERGE_FAILED, e))?,
        };
        let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(no_env)?;
        let report = run_merge(&mut trial, env, &sources, false).map_err(|e| failed(MERGE_FAILED, e))?;
        return Ok(Value::String(dry_run_merge_text(&report, count, &target)));
    };

    let stem = path.file_stem().and_then(|stem| stem.to_str()).unwrap_or_default();
    let map_path = path.with_file_name(format!("{stem}.formid-map.txt"));
    // Constraint: read before env_state is locked, and env_state is locked before sessions.
    let data_dirs = ws.game_data_dirs();
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let env = guard.env.as_ref().ok_or_else(no_env)?;
    let (report, _) = ws.edit_plugin_at_in(&data_dirs, &path, MERGE_FAILED, |plugin| {
        let report = run_merge(plugin, env, &sources, true)?;
        let merged = report["status"] == "merged";
        if merged {
            write_map(&map_path, text(&report["form_id_map"]))
                .map_err(|e| format!("{}: {e}", map_path.display()))?;
        }
        Ok((report, merged))
    })?;
    if report["status"] != "merged" {
        let message = format!("{}.{}", text(&report["message"]), refusal_lines(&report));
        return Err(RpcError::new("MergePluginsRefused", message));
    }
    Ok(Value::String(format!(
        "Merged plugins into {target}: {}\nFormID map ({} record(s)): {}\nSources were not modified. SavePlugin to persist {target}.",
        summary_lines(&report, &target, false),
        rows(&report["moved"]).len(),
        map_path.display()
    )))
}

fn delta_patch(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let [older, newer, target] = [0, 1, 2].map(|index| string_arg(args, index).trim());
    let apply = bool_arg(args, 3);
    if older.is_empty() || newer.is_empty() || target.is_empty() {
        return Err(RpcError::new(
            "DeltaPatchArgumentsMissing",
            "CreateDeltaPatch requires the older plugin, the newer plugin and the target patch plugin",
        ));
    }
    if older.eq_ignore_ascii_case(newer) {
        return Err(RpcError::new("DeltaPatchSamePlugin", "The older and newer plugin must differ"));
    }
    let older_path = ws.resolve_plugin_path(older)?;
    let newer_path = ws.resolve_plugin_path(newer)?;
    let target_path = loaded_path(ws, target)?.ok_or_else(|| {
        let message = format!("Target patch plugin is not loaded yet: {target}");
        RpcError::new("TargetPluginNotLoaded", message)
    })?;
    let target_key = normalize_session_key(&target_path);
    if [&older_path, &newer_path].into_iter().any(|path| normalize_session_key(path) == target_key) {
        return Err(RpcError::new(
            "DeltaPatchTargetIsSource",
            "The target patch must be neither the older nor the newer plugin",
        ));
    }
    let fail = |e: RadicleError| failed(DELTA_FAILED, e);
    let held = ws.read_source_plugin(target)?.collect_form_keys().map_err(fail)?;
    if !held.is_empty() {
        let message = format!("The target patch already has records; use an empty plugin: {target}");
        return Err(RpcError::new("DeltaPatchTargetNotEmpty", message));
    }
    if apply {
        ws.preflight_plugin_edit(&target_path, DELTA_FAILED)?;
    }
    let newer_plugin = ws.read_source_plugin(newer)?;
    if newer_plugin.is_localized().map_err(fail)? {
        let message = format!("{newer} is localized; a delta patch of it is not supported yet");
        return Err(RpcError::new("LocalizedStringsUnsupported", message));
    }
    let (patch, [identical, deleted, skipped]) =
        ws.read_source_plugin(older)?.delta_to(&newer_plugin).map_err(fail)?;
    let kept = patch.collect_form_keys().map_err(fail)?.len();
    let summary = format!(
        "{kept} record(s) kept, {identical} identical to {older} removed, {deleted} deleted record(s) added, {skipped} removal(s) left without a deleted record"
    );
    if !apply {
        return Ok(Value::String(format!("DRY RUN: delta of {newer} against {older} into {target}: {summary}")));
    }
    let folder = tempfile::tempdir().map_err(|e| failed(DELTA_FAILED, e))?;
    let copy = folder.path().join(WorkspaceTarget::plugin_filename(&target_path));
    patch.write_file(&copy).map_err(fail)?;
    let renamed = ws.require_library()?.read_plugin(&copy).map_err(fail)?;
    ws.edit_plugin_at(&target_path, DELTA_FAILED, |plugin| {
        // Records may have arrived since the emptiness check above, which held no lock across the delta.
        if !plugin.collect_form_keys().map_err(|e| e.to_string())?.is_empty() {
            return Err(format!("The target patch already has records; use an empty plugin: {target}"));
        }
        *plugin = renamed;
        Ok(((), true))
    })?;
    Ok(Value::String(format!("Created delta patch {target}: {summary}. SavePlugin to persist it.")))
}

fn esl_verdict(ws: &WorkspaceTarget, path: &Path) -> Result<(String, String), RpcError> {
    let fail = |e: RadicleError| failed(FLAG_FAILED, e);
    let lib = ws.require_library()?;
    let folder = tempfile::tempdir().map_err(|e| failed(FLAG_FAILED, e))?;
    let copy = folder.path().join(WorkspaceTarget::plugin_filename(path));
    ws.read_source_plugin(&path.to_string_lossy())?.write_file(&copy).map_err(fail)?;
    let env = lib.load_env(&[&copy]).map_err(fail)?;
    let report = env.load_order_health_json(Some(&[0])).map_err(fail)?;
    let report: Value = serde_json::from_str(&report).map_err(|e| failed(FLAG_FAILED, e))?;
    let row = &report["Plugins"][0];
    let reason = [&row["EslReason"], &row["Error"]].into_iter().map(text).find(|r| !r.is_empty());
    Ok((text(&row["EslVerdict"]).to_string(), reason.unwrap_or_default().to_string()))
}

fn flag_light(ws: &WorkspaceTarget, name: &str) -> (&'static str, String) {
    let path = match loaded_path(ws, name) {
        Ok(Some(path)) => path,
        Ok(None) => return ("refused", "Plugin is not loaded".to_string()),
        Err(err) => return ("refused", err.message),
    };
    if let Err(err) = ws.preflight_plugin_edit(&path, FLAG_FAILED) {
        return ("refused", err.message);
    }
    match esl_verdict(ws, &path) {
        Err(err) => return ("refused", err.message),
        Ok((verdict, reason)) => match verdict.as_str() {
            "eligible" => {}
            "already_light" => return ("skipped", "Already light".to_string()),
            "needs_compaction" => {
                let message = format!("Needs compaction before it can be flagged ({reason}); run Compact to ESL first");
                return ("refused", message);
            }
            _ => return ("refused", format!("Cannot be an ESL: {reason}")),
        },
    }
    let flagged = ws.edit_plugin_at(&path, FLAG_FAILED, |plugin| {
        plugin.set_light_flag(true).map_err(|e| e.to_string())?;
        Ok(((), true))
    });
    match flagged {
        Ok(_) => ("flagged", format!("Set the ESL flag on {name}. Save Plugin to persist it.")),
        Err(err) => ("failed", err.message),
    }
}

fn flag_esl_batch(ws: &WorkspaceTarget, args: &[Value]) -> Reply {
    let names = string_list_arg(args, 0);
    if names.is_empty() {
        return Err(RpcError::new("PluginsMissing", "FlagEslBatch requires plugin names"));
    }
    let results: Vec<Value> = names
        .iter()
        .map(|name| {
            let (status, message) = flag_light(ws, name);
            json!({ "Plugin": name, "Status": status, "Message": message })
        })
        .collect();
    Ok(Value::String(json!({ "Results": results }).to_string()))
}

pub(crate) fn require_disableable(
    ws: &WorkspaceTarget,
    source: &PluginHandle,
    target: &Path,
    (owner, local_id): (&str, u32),
    form_key: &str,
) -> Result<(), RpcError> {
    let fail = |e: RadicleError| failed("CopyOverrideFailed", e);
    let lib = ws.require_library()?;
    let target_file = WorkspaceTarget::plugin_filename(target);
    let mut probe = lib.make_empty_plugin(&target_file).map_err(fail)?;
    probe.copy_record(source, false, owner, local_id, true).map_err(fail)?;
    let folder = tempfile::tempdir().map_err(|e| failed("CopyOverrideFailed", e))?;
    let copy = folder.path().join(&target_file);
    probe.write_file(&copy).map_err(fail)?;
    let env = lib.load_env(&[&copy]).map_err(fail)?;
    let signature = env.record_info_in_plugin(owner, local_id, &target_file).map_err(fail)?.signature;
    let renamed = lib
        .record_flag_table(&signature)
        .map_err(fail)?
        .iter()
        .any(|row| row.bit == DISABLED_BIT && row.name != "Initially Disabled");
    let record = FormKeyRef { plugin: owner, local_id };
    if renamed || !probe.set_record_flag_bit(record, DISABLED_BIT).map_err(fail)? {
        let message =
            format!("Initially Disabled applies only to placed references and NAVM, not {signature}: {form_key}");
        return Err(RpcError::new("DisabledOverrideUnsupported", message));
    }
    Ok(())
}

pub(crate) fn mark_disabled(plugin: &mut PluginHandle, (owner, local_id): (&str, u32)) -> Result<(), String> {
    let record = FormKeyRef { plugin: owner, local_id };
    match plugin.set_record_flag_bit(record, DISABLED_BIT) {
        Ok(true) => Ok(()),
        Ok(false) => Err("Radicle refused to set Initially Disabled on the copy".to_string()),
        Err(err) => Err(err.to_string()),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord, navmesh_plugin};
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    fn target(runtime: RadicleRuntime) -> WorkspaceTarget {
        WorkspaceTarget::new(runtime, Arc::new(RwLock::new(Settings::default())))
    }

    fn real(folder: &Path) -> Option<WorkspaceTarget> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let settings = Settings { output_folder: folder.to_string_lossy().into_owned(), ..Settings::default() };
        runtime.library.is_some().then(move || WorkspaceTarget::new(runtime, Arc::new(RwLock::new(settings))))
    }

    fn kind(ws: &WorkspaceTarget, method: &str, args: &[Value]) -> String {
        invoke(ws, method, args).unwrap().unwrap_err().kind
    }

    fn write_plugin(folder: &Path, name: &str, groups: Vec<u8>) -> String {
        let hedr = [1.0f32.to_le_bytes(), 1u32.to_le_bytes(), 0x801u32.to_le_bytes()].concat();
        let header = fixture_record(b"TES4", 0, 0, &fixture_subrecord(b"HEDR", &hedr));
        let path = folder.join(name);
        std::fs::write(&path, [header, groups].concat()).unwrap();
        path.to_string_lossy().into_owned()
    }

    fn one_record(signature: &[u8; 4]) -> Vec<u8> {
        let body = fixture_subrecord(b"EDID", b"Thing\0");
        fixture_group(*signature, 0, fixture_record(signature, 0, 0x800, &body))
    }

    #[test]
    fn arguments_are_checked_before_any_plugin_is_read() {
        let ws = target(RadicleRuntime::without_library());
        let merge = |sources: &str, target: &str| kind(&ws, "MergePlugins", &[json!(sources), json!(target), json!(true)]);
        assert_eq!(merge("A.esp", ""), "TargetPluginMissing");
        assert_eq!(merge("", "Out.esp"), "MergeNeedsSources");
        assert_eq!(merge("A.esp,Out", "out.ESP"), "MergeTargetIsSource");
        assert_eq!(merge("A.esp", "..\\Out.esp"), "InvalidArgument");
        assert_eq!(merge("A.esp", "Out.esp"), "SourcePluginNotLoaded");
        let delta = |older: &str, newer: &str, patch: &str| {
            kind(&ws, "CreateDeltaPatch", &[json!(older), json!(newer), json!(patch), json!(false)])
        };
        assert_eq!(delta("Old.esp", "New.esp", ""), "DeltaPatchArgumentsMissing");
        assert_eq!(delta("A.esp", "a.esp", "Out.esp"), "DeltaPatchSamePlugin");
        assert_eq!(delta("Old.esp", "New.esp", "Out.esp"), "PluginNotLoaded");
        assert_eq!(kind(&ws, "FlagEslBatch", &[json!([])]), "PluginsMissing");
        assert_eq!(kind(&ws, "CopyAsDisabledOverride", &[json!("")]), "SourcePluginMissing");
        assert!(invoke(&ws, "SetLight", &[]).is_none());
    }

    #[test]
    fn a_plugin_that_is_not_loaded_gets_a_refused_row() {
        let ws = target(RadicleRuntime::without_library());
        let reply = invoke(&ws, "FlagEslBatch", &[json!(["Gone.esp"])]).unwrap().unwrap();
        let reply: Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
        let row = json!({ "Plugin": "Gone.esp", "Status": "refused", "Message": "Plugin is not loaded" });
        assert_eq!(reply, json!({ "Results": [row] }));
    }

    #[test]
    fn merge_reports_read_like_the_classic_host() {
        let report = json!({
            "status": "merged", "message": "", "native_records_copied": 1, "override_records_copied": 2,
            "overrides_replaced": 0, "target_replaced": [], "masters_added": ["B.esm"], "refused": [],
            "renumbered": [{ "signature": "MISC", "from": "000800:A.esp", "to": "000801:Out.esp" }],
            "moved": [{}, {}],
        });
        let text = dry_run_merge_text(&report, 2, "Out.esp");
        assert!(text.starts_with("DRY RUN: would merge 2 plugin(s) into Out.esp. 1 new record(s) copied"), "{text}");
        assert!(text.contains("\n  renumbered MISC 000800:A.esp -> 000801:Out.esp\n  master added B.esm"), "{text}");
        assert!(text.contains("\n2 record(s) would be listed"), "{text}");
        let refused = json!({
            "status": "refused", "message": "Nothing was merged",
            "refused": [{ "source": "A.esp", "record": "", "signature": "", "reason": "localized" }],
        });
        assert_eq!(dry_run_merge_text(&refused, 1, "Out.esp"), "DRY RUN: REFUSED. Nothing was merged.\n  A.esp: localized");
    }

    #[test]
    fn a_delta_patch_owns_the_new_records_and_refuses_a_used_target() {
        let dir = tempfile::tempdir().unwrap();
        let Some(ws) = real(dir.path()) else { return; };
        let older = write_plugin(dir.path(), "Old.esp", Vec::new());
        let newer = write_plugin(dir.path(), "New.esp", one_record(b"WEAP"));
        let patch = dir.path().join("Delta.esp").to_string_lossy().into_owned();
        ws.invoke("CreateEmptyPlugin", &[json!(patch)]).unwrap();

        let args = [json!(older), json!(newer), json!(patch), json!(true)];
        let reply = invoke(&ws, "CreateDeltaPatch", &args).unwrap().unwrap();
        assert!(reply.as_str().unwrap().contains("1 record(s) kept"), "{reply}");
        let keys = ws.read_source_plugin(&patch).unwrap().collect_form_keys().unwrap();
        assert_eq!(keys, ["000800:Delta.esp"]);
        assert_eq!(kind(&ws, "CreateDeltaPatch", &args), "DeltaPatchTargetNotEmpty");
    }

    #[test]
    fn a_light_flag_batch_flags_once() {
        let dir = tempfile::tempdir().unwrap();
        let Some(ws) = real(dir.path()) else { return; };
        let plugin = write_plugin(dir.path(), "Small.esp", one_record(b"WEAP"));
        let status = || {
            let reply = invoke(&ws, "FlagEslBatch", &[json!([plugin])]).unwrap().unwrap();
            let reply: Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
            reply["Results"][0]["Status"].clone()
        };
        assert_eq!(status(), "flagged");
        assert_eq!(status(), "skipped");
    }

    #[test]
    fn a_disabled_copy_is_refused_for_a_base_record_and_flags_a_navmesh() {
        let dir = tempfile::tempdir().unwrap();
        let Some(ws) = real(dir.path()) else { return; };
        let patch = dir.path().join("Patch.esp").to_string_lossy().into_owned();
        ws.invoke("CreateEmptyPlugin", &[json!(patch)]).unwrap();
        let held = || ws.read_source_plugin(&patch).unwrap().collect_form_keys().unwrap();

        let base = write_plugin(dir.path(), "Base.esp", one_record(b"STAT"));
        let args = [json!(base), json!("000800:Base.esp"), json!(patch), json!(false)];
        assert_eq!(kind(&ws, "CopyAsDisabledOverride", &args), "DisabledOverrideUnsupported");
        assert!(held().is_empty());

        let nav = dir.path().join("Nav.esm");
        std::fs::write(&nav, navmesh_plugin()).unwrap();
        // Radicle rebuilds a navmesh override only from a temporary cell group, which holds 0x802.
        let args = [json!(nav.to_string_lossy()), json!("000802:Nav.esm"), json!(patch), json!(false)];
        let reply = invoke(&ws, "CopyAsDisabledOverride", &args).unwrap().unwrap();
        assert_eq!(reply, "Copied 000802:Nav.esm as override in Patch.esp.");

        let copy = tempfile::tempdir().unwrap();
        let path = copy.path().join("Patch.esp");
        ws.read_source_plugin(&patch).unwrap().write_file(&path).unwrap();
        let env = ws.require_library().unwrap().load_env(&[&path]).unwrap();
        let info = env.record_info_in_plugin("Nav.esm", 0x802, "Patch.esp").unwrap();
        assert_ne!(info.record_flags & (1 << DISABLED_BIT), 0);
    }
}
