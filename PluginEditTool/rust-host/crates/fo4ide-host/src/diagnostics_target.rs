use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::EnvPluginInfo;
use serde_json::{json, Value};

use crate::assets_index::{resolve_data_dir_from_state, resolve_roots};
use crate::diagnostics::{analyze_crash_report_text, Ba2FindingSummary};
use crate::records_filtered::rows_reply;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::target_args::i64_arg;
use crate::tool_util::radicle_err;
use crate::workspace_session::parse_form_key;
use crate::write_guard::is_path_inside_directory;

const DEFAULT_LIMIT: usize = 500;
const MAX_LIMIT: usize = 100_000;
const MAX_REPORT_FILE_BYTES: u64 = 16 * 1024 * 1024;

pub struct DiagnosticsTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
}

impl DiagnosticsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self { runtime, settings }
    }

    fn findings(&self, plugin: Option<&str>, limit: usize) -> Result<Vec<Value>, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "PluginBackendUnavailable",
                "Load a game or plugins first.",
            ));
        };
        let rows = env
            .check_errors(plugin, limit)
            .map_err(|e| RpcError::new("CheckForErrorsFailed", e.to_string()))?;
        Ok(rows.iter().map(|row| finding_row(row)).collect())
    }

    fn check_for_errors(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let limit = match i64_arg(args, 1) {
            Some(raw) if raw > 0 => (raw as usize).min(MAX_LIMIT),
            _ => DEFAULT_LIMIT,
        };
        let (form_key, signature) = (string_arg(args, 2).trim(), string_arg(args, 3));
        if !form_key.is_empty() || !signature.is_empty() {
            let text = self.with_env(|env| {
                env.check_errors_scoped(plugin, form_key, signature, limit)
                    .map_err(|e| radicle_err("CheckForErrorsFailed", e))
            })?;
            return rows_reply(&text, "CheckForErrorsFailed");
        }
        let rows = self.findings((!plugin.is_empty()).then_some(plugin), limit)?;
        Ok(Value::String(Value::Array(rows).to_string()))
    }

    fn get_problems(&self, args: &[Value]) -> Result<Value, RpcError> {
        let form_key = string_arg(args, 0).trim();
        if !form_key.split_once(':').is_some_and(|(id, owner)| !id.is_empty() && !owner.is_empty()) {
            return Err(RpcError::new(
                "InvalidFormKey",
                "FormKey must look like <local id>:<plugin>",
            ));
        }
        // Constraint: scoped to this record so it never checks the whole load order; limit 0 is unlimited.
        let text = self.with_env(|env| {
            env.check_errors_scoped("", form_key, "", 0)
                .map_err(|e| radicle_err("CheckForErrorsFailed", e))
        })?;
        problem_rows(&text)
    }

    fn analyze_crash_report(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw_input = string_arg(args, 0);
        if raw_input.trim().is_empty() {
            return Err(RpcError::new(
                "InvalidArguments",
                "report content or file path is required",
            ));
        }
        let check_ba2 = bool_arg(args, 1);
        let content = load_report_input(raw_input)?;
        let loaded_plugins = self.loaded_plugin_names();
        let official_plugins = self.official_plugin_names();
        let ba2_findings = if check_ba2 {
            self.collect_ba2_findings(&[])?
        } else {
            Vec::new()
        };
        let analysis = analyze_crash_report_text(
            &content,
            &loaded_plugins,
            official_plugins.as_deref(),
            &ba2_findings,
        );
        serde_json::to_value(analysis)
            .map_err(|e| RpcError::new("SerializationFailed", e.to_string()))
    }

    fn check_ba2_integrity(&self, args: &[Value]) -> Result<Value, RpcError> {
        let explicit_paths = parse_archive_paths_arg(args.first());
        let paths = if explicit_paths.is_empty() {
            self.discover_ba2_paths()
        } else {
            explicit_paths
        };
        let findings = self.collect_ba2_findings(&paths)?;
        Ok(json!({
            "checkedCount": paths.len(),
            "corruptCount": findings.len(),
            "ok": findings.is_empty(),
            "findings": findings,
        }))
    }

    fn loaded_plugin_names(&self) -> Vec<String> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Vec::new();
        };
        env.all_plugins()
            .map(|list| list.into_iter().map(|p| p.filename).collect())
            .unwrap_or_default()
    }

    fn official_plugin_names(&self) -> Option<Vec<String>> {
        let lib = self.runtime.library.as_ref()?;
        lib.policy_official_master_plugins(true)
            .or_else(|_| lib.official_plugins(radicle_ffi::RadicleOfficialTable::Ae))
            .ok()
            .filter(|list| !list.is_empty())
    }

    fn discover_ba2_paths(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let mut out = Vec::new();
        for root in resolve_roots(&self.runtime, &cfg) {
            let Ok(entries) = fs::read_dir(&root.path) else {
                continue;
            };
            for entry in entries.flatten() {
                let path = entry.path();
                if path
                    .extension()
                    .and_then(|e| e.to_str())
                    .map(|e| e.eq_ignore_ascii_case("ba2"))
                    .unwrap_or(false)
                {
                    out.push(path);
                }
            }
        }
        out
    }

    fn collect_ba2_findings(&self, paths: &[PathBuf]) -> Result<Vec<Ba2FindingSummary>, RpcError> {
        let lib = self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            )
        })?;
        let target_paths = if paths.is_empty() {
            self.discover_ba2_paths()
        } else {
            paths.to_vec()
        };
        if target_paths.is_empty() {
            return Ok(Vec::new());
        }
        let refs: Vec<&Path> = target_paths.iter().map(PathBuf::as_path).collect();
        let findings = lib
            .archive_check_integrity(&refs)
            .map_err(|err| radicle_err("Ba2IntegrityCheckFailed", err))?;
        Ok(findings.iter().map(Ba2FindingSummary::from).collect())
    }

    fn with_env<T>(&self, f: impl FnOnce(&radicle_ffi::EnvHandle) -> Result<T, RpcError>) -> Result<T, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "PluginBackendUnavailable",
                "Load a game or plugins first.",
            ));
        };
        f(env)
    }

    fn require_plugin_arg(&self, args: &[Value]) -> Result<String, RpcError> {
        let plugin = string_arg(args, 0).trim();
        if plugin.is_empty() {
            return Err(RpcError::new("InvalidArguments", "plugin filename is required"));
        }
        Ok(plugin.to_string())
    }

    fn parse_limit_arg(args: &[Value], index: usize) -> usize {
        match i64_arg(args, index) {
            Some(raw) if raw > 0 => (raw as usize).min(MAX_LIMIT),
            _ => DEFAULT_LIMIT,
        }
    }

    fn parse_json_text(raw: &str, err_kind: &'static str) -> Result<Value, RpcError> {
        serde_json::from_str(raw).map_err(|e| RpcError::new(err_kind, e.to_string()))
    }

    fn get_identical_to_master(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let limit = Self::parse_limit_arg(args, 1);
        let rows = self.with_env(|env| {
            env.identical_to_master(&plugin, limit.saturating_add(1))
                .map_err(|e| radicle_err("IdenticalToMasterFailed", e))
        })?;
        Ok(format_capped_records(&plugin, rows, limit))
    }

    fn get_identical_to_previous_override(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let limit = Self::parse_limit_arg(args, 1);
        let rows = self.with_env(|env| {
            env.identical_to_previous_override(&plugin, limit.saturating_add(1))
                .map_err(|e| radicle_err("IdenticalToPreviousOverrideFailed", e))
        })?;
        Ok(format_capped_records(&plugin, rows, limit))
    }

    fn get_deleted_counts(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let counts = self.with_env(|env| {
            env.deleted_counts(&plugin)
                .map_err(|e| radicle_err("DeletedCountsFailed", e))
        })?;
        Ok(json!({
            "plugin": plugin,
            "records": counts.records,
            "references": counts.references,
            "navmeshes": counts.navmeshes,
        }))
    }

    fn get_unused_masters(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let report = self.with_env(|env| {
            env.unused_masters(&plugin)
                .map_err(|e| radicle_err("UnusedMastersFailed", e))
        })?;
        Ok(json!({
            "plugin": plugin,
            "complete": report.complete,
            "masters": report.masters,
        }))
    }

    fn check_esl_eligibility(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let info = self.with_env(|env| {
            env.esl_eligibility(&plugin)
                .map_err(|e| radicle_err("EslEligibilityFailed", e))
        })?;
        Ok(json!({
            "plugin": plugin,
            "eligible": info.out_of_range == 0 && info.native_records <= info.capacity,
            "nativeRecords": info.native_records,
            "outOfRange": info.out_of_range,
            "capacity": info.capacity,
        }))
    }

    fn find_unreachable(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = self.require_plugin_arg(args)?;
        let raw = self.with_env(|env| {
            env.find_unreachable_json(&plugin)
                .map_err(|e| radicle_err("FindUnreachableFailed", e))
        })?;
        Self::parse_json_text(&raw, "FindUnreachableFailed")
    }

    fn check_circular_leveled_lists(&self) -> Result<Value, RpcError> {
        let raw = self.with_env(|env| {
            env.leveled_list_cycles_json()
                .map_err(|e| radicle_err("LeveledListCyclesFailed", e))
        })?;
        Self::parse_json_text(&raw, "LeveledListCyclesFailed")
    }

    fn scan_load_order_health(&self) -> Result<Value, RpcError> {
        let lib = self.runtime.library.as_ref();
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "PluginBackendUnavailable",
                "Load a game or plugins first.",
            ));
        };
        let data_dir = resolve_data_dir_from_state(&guard, lib, &cfg);
        let plugins = env
            .all_plugins()
            .map_err(|e| radicle_err("LoadOrderHealthFailed", e))?;
        let writable = build_writable_mask(&plugins, data_dir.as_deref(), |name| {
            is_protected_master(lib, name)
        })?;
        let raw = env
            .load_order_health_json(Some(&writable))
            .map_err(|e| radicle_err("LoadOrderHealthFailed", e))?;
        Self::parse_json_text(&raw, "LoadOrderHealthFailed")
    }

    fn get_record_use_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, plugin) = parse_form_key(string_arg(args, 0))?;
        let raw = self.with_env(|env| {
            env.record_use_info_json(&plugin, local_id)
                .map_err(|e| radicle_err("RecordUseInfoFailed", e))
        })?;
        Self::parse_json_text(&raw, "RecordUseInfoFailed")
    }

    fn get_record_dependencies(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, plugin) = parse_form_key(string_arg(args, 0))?;
        let raw = self.with_env(|env| {
            env.record_dependencies_json(&plugin, local_id)
                .map_err(|e| radicle_err("RecordDependenciesFailed", e))
        })?;
        Self::parse_json_text(&raw, "RecordDependenciesFailed")
    }

    fn get_record_history(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, plugin) = parse_form_key(string_arg(args, 0))?;
        let raw = self.with_env(|env| {
            env.record_history_json(&plugin, local_id)
                .map_err(|e| radicle_err("RecordHistoryFailed", e))
        })?;
        Self::parse_json_text(&raw, "RecordHistoryFailed")
    }

    fn get_version_stack(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (local_id, plugin) = parse_form_key(string_arg(args, 0))?;
        let rows = self.with_env(|env| {
            env.version_stack(&plugin, local_id)
                .map_err(|e| radicle_err("VersionStackFailed", e))
        })?;
        let items: Vec<Value> = rows
            .into_iter()
            .map(|row| {
                json!({
                    "plugin": row.plugin,
                    "pluginIndex": row.plugin_index,
                    "role": row.role,
                })
            })
            .collect();
        Ok(json!({ "formKey": format!("{local_id:06X}:{plugin}"), "versions": items }))
    }
}

fn format_capped_records(plugin: &str, mut rows: Vec<String>, limit: usize) -> Value {
    let truncated = rows.len() > limit;
    if truncated {
        rows.truncate(limit);
    }
    let returned_count = rows.len();
    json!({
        "plugin": plugin,
        "count": returned_count,
        "returnedCount": returned_count,
        "cap": limit,
        "truncated": truncated,
        "records": rows,
    })
}

pub(crate) fn is_protected_master(
    lib: Option<&radicle_ffi::RadicleLibrary>,
    name: &str,
) -> Result<bool, RpcError> {
    let Some(lib) = lib else {
        return Ok(false);
    };
    let policy_err = |e| radicle_err("PolicyCheckFailed", e);
    Ok(lib.policy_is_official_plugin(name).map_err(policy_err)?
        || lib.policy_is_official_master_plugin(name).map_err(policy_err)?
        || lib.policy_is_creation_club_plugin(name).map_err(policy_err)?)
}

pub(crate) fn is_inside_data_dir(path: &str, data_dir: Option<&Path>) -> bool {
    let Some(data_dir) = data_dir else {
        return true;
    };
    let trimmed = path.trim();
    !trimmed.is_empty() && is_path_inside_directory(Path::new(trimmed), data_dir)
}

pub(crate) fn build_writable_mask(
    plugins: &[EnvPluginInfo],
    data_dir: Option<&Path>,
    is_protected: impl Fn(&str) -> Result<bool, RpcError>,
) -> Result<Vec<i32>, RpcError> {
    plugins
        .iter()
        .map(|plugin| -> Result<i32, RpcError> {
            let protected = is_protected(&plugin.filename)?
                || is_inside_data_dir(&plugin.path, data_dir);
            Ok(i32::from(!protected))
        })
        .collect()
}

fn finding_row(row: &str) -> Value {
    let mut cols = row.splitn(8, '\t');
    let mut next = || cols.next().unwrap_or("");
    let (code, severity, plugin, record) = (next(), next(), next(), next());
    let (subrecord, _offset, target, message) = (next(), next(), next(), next());
    json!({
        "Code": code,
        "Detail": "",
        "Severity": severity,
        "Plugin": plugin,
        "FormKey": record,
        "Subrecord": subrecord,
        "Target": target,
        "Message": message,
    })
}

/// Scoped rows keep `Detail` apart; the record view reads it as part of the message, under `Description` too.
fn problem_rows(reply: &str) -> Result<Value, RpcError> {
    const FAILED: &str = "CheckForErrorsFailed";
    let rows = rows_reply(reply, FAILED)?;
    let mut rows: Vec<Value> = serde_json::from_str(rows.as_str().unwrap_or_default())
        .map_err(|e| RpcError::new(FAILED, e.to_string()))?;
    for row in &mut rows {
        let message = row["Message"].as_str().unwrap_or_default();
        let text = match row["Detail"].as_str().filter(|detail| !detail.is_empty()) {
            Some(detail) => format!("{message} ({detail})"),
            None => message.to_string(),
        };
        row["Message"] = json!(text);
        row["Description"] = json!(text);
        row["Detail"] = json!("");
    }
    Ok(Value::String(Value::Array(rows).to_string()))
}

impl RpcTarget for DiagnosticsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "CheckForErrors" => self.check_for_errors(args),
            "GetProblems" => self.get_problems(args),
            "AnalyzeCrashReport" => self.analyze_crash_report(args),
            "CheckBa2Integrity" => self.check_ba2_integrity(args),
            "GetIdenticalToMaster" => self.get_identical_to_master(args),
            "GetIdenticalToPreviousOverride" => self.get_identical_to_previous_override(args),
            "GetDeletedCounts" => self.get_deleted_counts(args),
            "GetUnusedMasters" => self.get_unused_masters(args),
            "CheckEslEligibility" => self.check_esl_eligibility(args),
            "FindUnreachable" => self.find_unreachable(args),
            "CheckCircularLeveledLists" => self.check_circular_leveled_lists(),
            "ScanLoadOrderHealth" => self.scan_load_order_health(),
            "GetRecordUseInfo" => self.get_record_use_info(args),
            "GetRecordDependencies" => self.get_record_dependencies(args),
            "GetRecordHistory" => self.get_record_history(args),
            "GetVersionStack" => self.get_version_stack(args),
            _ => Err(RpcError::unknown_method("diagnostics", method)),
        }
    }
}

pub(crate) fn parse_archive_paths_arg(arg: Option<&Value>) -> Vec<PathBuf> {
    let Some(val) = arg else {
        return Vec::new();
    };
    if let Some(s) = val.as_str() {
        let trimmed = s.trim();
        return if trimmed.is_empty() {
            Vec::new()
        } else {
            vec![PathBuf::from(trimmed)]
        };
    }
    val.as_array()
        .map(|arr| {
            arr.iter()
                .filter_map(|v| v.as_str())
                .map(str::trim)
                .filter(|s| !s.is_empty())
                .map(PathBuf::from)
                .collect()
        })
        .unwrap_or_default()
}

fn load_report_input(raw: &str) -> Result<String, RpcError> {
    let trimmed = raw.trim().trim_matches('"');
    if !trimmed.contains('\n') && !trimmed.starts_with('{') {
        let candidate = Path::new(trimmed);
        if candidate.is_file() {
            let meta = fs::metadata(candidate)
                .map_err(|e| RpcError::new("ReportReadFailed", format!("{trimmed}: {e}")))?;
            if meta.len() > MAX_REPORT_FILE_BYTES {
                return Err(RpcError::new(
                    "ReportTooLarge",
                    format!("Crash report exceeds {MAX_REPORT_FILE_BYTES} bytes"),
                ));
            }
            return fs::read_to_string(candidate)
                .map_err(|e| RpcError::new("ReportReadFailed", format!("{trimmed}: {e}")));
        }
        let extension = candidate.extension().and_then(|e| e.to_str()).unwrap_or_default();
        if candidate.is_absolute() || ["log", "txt", "json"].iter().any(|known| extension.eq_ignore_ascii_case(known)) {
            return Err(RpcError::new("ReportReadFailed", format!("{trimmed}: file not found")));
        }
    }
    Ok(raw.to_string())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn key(id: u32, plugin: &str) -> String {
        format!("{id:06X}:{plugin}")
    }

    fn target() -> DiagnosticsTarget {
        DiagnosticsTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn a_mistyped_report_path_is_not_analysed_as_log_text() {
        assert!(super::load_report_input("Z:\\missing\\crash-1.log").is_err());
    }

    #[test]
    fn finding_row_splits_tab_columns() {
        let (record, link) = (key(8, "A.esp"), key(9, "B.esp"));
        let row = finding_row(&format!(
            "unresolved_link\tcritical\tA.esp\t{record}\tNAME\t12\t{link}\tmissing link (detail)"
        ));
        assert_eq!(row["Code"], "unresolved_link");
        assert_eq!(row["Severity"], "critical");
        assert_eq!(row["FormKey"], record.as_str());
        assert_eq!(row["Target"], link.as_str());
        assert_eq!(row["Message"], "missing link (detail)");
    }

    // Regression: the record view loses its problem text or the check detail when the scoped reply is passed through.
    #[test]
    fn scoped_problem_rows_read_like_finding_rows() {
        let reply = r#"{"rows":[{"Code":"unresolved_link","Message":"missing link","Detail":"d"},{"Message":"bare","Detail":""}]}"#;
        let text = problem_rows(reply).unwrap();
        let rows: Value = serde_json::from_str(text.as_str().unwrap()).unwrap();
        assert_eq!(rows[0]["Description"], "missing link (d)");
        assert_eq!((&rows[0]["Message"], &rows[0]["Detail"]), (&json!("missing link (d)"), &json!("")));
        assert_eq!(rows[0]["Code"], "unresolved_link");
        assert_eq!(rows[1]["Description"], "bare");
        let refused = problem_rows(r#"{"error":{"type":"PluginNotLoaded","message":"no"}}"#).unwrap_err();
        assert_eq!(refused.kind, "PluginNotLoaded");
    }

    #[test]
    fn get_problems_requires_plugin_qualified_key() {
        let err = target().invoke("GetProblems", &[json!(format!("{:06X}", 8))]).unwrap_err();
        assert_eq!(err.kind, "InvalidFormKey");
    }

    #[test]
    fn checks_need_a_loaded_environment() {
        let err = target().invoke("CheckForErrors", &[json!("A.esp"), json!(10)]).unwrap_err();
        assert_eq!(err.kind, "PluginBackendUnavailable");
        let err = target().invoke("GetProblems", &[json!(key(8, "A.esp"))]).unwrap_err();
        assert_eq!(err.kind, "PluginBackendUnavailable");
        assert_eq!(target().invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn maintenance_rpcs_validate_args_and_require_env() {
        let t = target();
        for method in [
            "GetIdenticalToMaster",
            "GetIdenticalToPreviousOverride",
            "GetDeletedCounts",
            "GetUnusedMasters",
            "CheckEslEligibility",
            "FindUnreachable",
        ] {
            let err = t.invoke(method, &[json!("  ")]).unwrap_err();
            assert_eq!(err.kind, "InvalidArguments", "{method}");
            let err = t.invoke(method, &[json!("A.esp")]).unwrap_err();
            assert_eq!(err.kind, "PluginBackendUnavailable", "{method}");
        }
        for method in ["CheckCircularLeveledLists", "ScanLoadOrderHealth"] {
            let err = t.invoke(method, &[]).unwrap_err();
            assert_eq!(err.kind, "PluginBackendUnavailable", "{method}");
        }
        for method in [
            "GetRecordUseInfo",
            "GetRecordDependencies",
            "GetRecordHistory",
            "GetVersionStack",
        ] {
            let err = t.invoke(method, &[json!("bad-key")]).unwrap_err();
            assert_eq!(err.kind, "InvalidFormKey", "{method}");
            let err = t.invoke(method, &[json!(key(8, "A.esp"))]).unwrap_err();
            assert_eq!(err.kind, "PluginBackendUnavailable", "{method}");
        }
    }

    #[test]
    fn parse_limit_arg_uses_default_and_clamps_max() {
        assert_eq!(DiagnosticsTarget::parse_limit_arg(&[], 1), DEFAULT_LIMIT);
        assert_eq!(DiagnosticsTarget::parse_limit_arg(&[json!("A.esp"), json!(0)], 1), DEFAULT_LIMIT);
        assert_eq!(DiagnosticsTarget::parse_limit_arg(&[json!("A.esp"), json!(-5)], 1), DEFAULT_LIMIT);
        assert_eq!(DiagnosticsTarget::parse_limit_arg(&[json!("A.esp"), json!(42)], 1), 42);
        assert_eq!(
            DiagnosticsTarget::parse_limit_arg(&[json!("A.esp"), json!(MAX_LIMIT as i64 + 50)], 1),
            MAX_LIMIT
        );
    }

    #[test]
    fn format_capped_records_reports_truncation_accurately() {
        let complete = format_capped_records("A.esp", vec!["r1".into(), "r2".into()], 2);
        assert_eq!(complete["plugin"], "A.esp");
        assert_eq!(complete["count"], 2);
        assert_eq!(complete["returnedCount"], 2);
        assert_eq!(complete["cap"], 2);
        assert_eq!(complete["truncated"], false);
        assert_eq!(complete["records"], json!(["r1", "r2"]));

        let capped = format_capped_records("A.esp", vec!["r1".into(), "r2".into(), "r3".into()], 2);
        assert_eq!(capped["count"], 2);
        assert_eq!(capped["returnedCount"], 2);
        assert_eq!(capped["cap"], 2);
        assert_eq!(capped["truncated"], true);
        assert_eq!(capped["records"], json!(["r1", "r2"]));
    }

    fn plugin_info(name: &str, path: impl AsRef<Path>) -> EnvPluginInfo {
        EnvPluginInfo {
            filename: name.to_string(),
            path: path.as_ref().to_string_lossy().into_owned(),
            kind: radicle_ffi::RadiclePluginKind::Full,
            master_flag: false,
            localized: false,
            master_count: 0,
            unresolved_master_count: 0,
        }
    }

    #[test]
    fn build_writable_mask_marks_protected_masters_and_data_dir_plugins_read_only() {
        let dir = tempfile::tempdir().unwrap();
        let data_dir = dir.path().join("Data");
        let mods_dir = dir.path().join("Mods");
        let plugins = vec![
            plugin_info("Base.esm", data_dir.join("Base.esm")),
            plugin_info("Expansion.esm", mods_dir.join("Expansion.esm")),
            plugin_info("LightMod.esl", mods_dir.join("LightMod.esl")),
            plugin_info("PluginA.esp", mods_dir.join("PluginA.esp")),
        ];
        let mask = build_writable_mask(&plugins, Some(&data_dir), |name| {
            Ok(name.eq_ignore_ascii_case("Expansion.esm")
                || name.eq_ignore_ascii_case("LightMod.esl"))
        })
        .unwrap();
        assert_eq!(mask, vec![0, 0, 0, 1]);
        let unknown_data_dir_mask = build_writable_mask(
            &[plugin_info("PluginA.esp", mods_dir.join("PluginA.esp"))],
            None,
            |_| Ok(false),
        )
        .unwrap();
        assert_eq!(unknown_data_dir_mask, vec![0]);
        assert!(!is_protected_master(None, "PluginA.esp").unwrap());
    }

    #[test]
    fn build_writable_mask_propagates_policy_check_errors() {
        let plugins = vec![plugin_info("Base.esm", Path::new("Mods").join("Base.esm"))];
        let err = build_writable_mask(&plugins, None, |_| {
            Err(RpcError::new("PolicyCheckFailed", "policy export unavailable"))
        })
        .unwrap_err();
        assert_eq!(err.kind, "PolicyCheckFailed");
    }
}
