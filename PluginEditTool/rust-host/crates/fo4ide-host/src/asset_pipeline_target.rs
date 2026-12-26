//! `assetPipeline` target: plugin asset collection and folder optimizing through Radicle.

use std::path::Path;
use std::sync::Arc;

use serde_json::{json, Value};

use crate::archive_target::ArchiveTarget;
use crate::cell_target::geometry::discover_ba2_archives;
use crate::file_guard::FileGuard;
use crate::output_policy::OutputPolicy;
use crate::rpc::{RpcError, RpcTarget};
use crate::tool_util::{display, int_arg};
use crate::workspace_target::WorkspaceTarget;

const DEFAULT_ROWS: i64 = 200;
const MAX_ROWS: i64 = 5000;
const ACTIONS: [(&str, &str); 6] = [
    ("unchanged", "unchanged"),
    ("fixed", "fixed"),
    ("generatedMips", "generated_mips"),
    ("converted", "converted"),
    ("needsMips", "needs_mips"),
    ("failed", "failed"),
];

pub struct AssetPipelineTarget {
    policy: OutputPolicy,
    workspace: Arc<WorkspaceTarget>,
    archive: ArchiveTarget,
    guard: FileGuard,
}

impl AssetPipelineTarget {
    pub(crate) fn new(workspace: Arc<WorkspaceTarget>) -> Self {
        let (runtime, settings) = (workspace.runtime.clone(), workspace.settings.clone());
        Self {
            policy: OutputPolicy::new(runtime.clone(), settings.clone()),
            archive: ArchiveTarget::new(runtime.clone(), settings.clone()),
            guard: FileGuard::new(runtime, settings),
            workspace,
        }
    }

    fn collect_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let text = |i: usize| args.get(i).and_then(Value::as_str).unwrap_or("").trim();
        let flag = |i: usize| args.get(i).and_then(Value::as_bool).unwrap_or(false);
        let (plugin, output, apply) = (text(0), text(1), flag(3));
        if plugin.is_empty() {
            return Err(RpcError::new("PluginMissing", "Plugin name is empty"));
        }
        if apply && output.is_empty() {
            return Err(RpcError::new("OutputMissing", "Choose an output folder before packing"));
        }
        let path = self.workspace.resolve_plugin_path(plugin)?;
        let source = self.workspace.read_source_plugin(plugin)?;
        let roots = self.guard.asset_roots();
        let shown = |paths: &[std::path::PathBuf]| paths.iter().map(|p| display(p)).collect::<Vec<_>>();
        let lib = self.policy.require_radicle()?;
        let failed = |e: String| RpcError::new("AssetCollectFailed", e);
        let archives = discover_ba2_archives(lib, &roots).map_err(|e| failed(e.to_string()))?;
        let request = json!({
            "pluginFolder": path.parent().map(display).unwrap_or_default(),
            "roots": shown(&roots),
            "archives": shown(&archives),
            "includeOtherRoots": flag(4),
            "modName": text(2),
            "limit": int_arg(args, 5, DEFAULT_ROWS).clamp(1, MAX_ROWS),
        });
        let raw = lib
            .asset_collect_plugin(&source, &request.to_string())
            .map_err(|e| failed(e.to_string()))?;
        let mut report: Value = serde_json::from_str(&raw).map_err(|e| failed(e.to_string()))?;
        let pack = report.as_object_mut().and_then(|fields| fields.remove("pack")).unwrap_or_default();
        report["applied"] = json!(apply);
        if !apply {
            return Ok(report);
        }
        if pack.as_array().is_none_or(Vec::is_empty) {
            report["exported"] = json!(false);
            report["exportSkipped"] = json!("No loose asset inside the plugin folder can be packed");
            return Ok(report);
        }
        // Constraint: no overwrite flag, so the export refuses to replace any existing file.
        let spec = json!({ "modName": report["modName"], "outputDir": output, "shareData": true, "assets": pack });
        let exported = self.archive.export_mod(&[spec])?;
        report["exported"] = json!(true);
        report["export"] = json!({ "writtenFiles": written_files(&exported) });
        Ok(report)
    }

    fn optimize_folder(&self, args: &[Value]) -> Result<Value, RpcError> {
        let text = |i: usize| args.get(i).and_then(Value::as_str).unwrap_or("").trim();
        let flag = |i: usize, default: bool| args.get(i).and_then(Value::as_bool).unwrap_or(default);
        let (input, output) = (text(0), text(1));
        if input.is_empty() {
            return Err(RpcError::new("InputMissing", "Choose a folder to optimize"));
        }
        if output.is_empty() {
            return Err(RpcError::new("OutputMissing", "Choose an output folder; files are never changed in place"));
        }
        let (nif, dds, apply) = (flag(2, true), flag(3, true), flag(4, false));
        if !nif && !dds {
            return Err(RpcError::new("NothingSelected", "Enable nif or dds"));
        }
        if apply {
            self.policy.ensure_inside_roots(Path::new(output))?;
            self.policy.check_write_guard(Path::new(output), false)?;
        }
        let request = json!({
            "inputDir": input, "outputDir": output, "nif": nif, "dds": dds,
            "apply": apply, "compressTextures": flag(6, false),
        });
        let failed = |e: String| RpcError::new("OptimizeFailed", e);
        let raw = self
            .policy
            .require_radicle()?
            .asset_optimize_folder(&request.to_string())
            .map_err(|e| failed(e.to_string()))?;
        let report = serde_json::from_str(&raw).map_err(|e| failed(e.to_string()))?;
        let limit = int_arg(args, 5, DEFAULT_ROWS).clamp(1, MAX_ROWS) as usize;
        Ok(summarize(report, &request, limit))
    }
}

fn written_files(exported: &Value) -> Vec<Value> {
    let row = |a: &Value| json!({ "path": a["path"], "kind": "ba2", "entries": a["fileCount"], "bytes": a["bytes"] });
    exported["archives"].as_array().into_iter().flatten().map(row).collect()
}

/// Adds the per-action counts and keeps at most `limit` rows that have something to say.
fn summarize(mut report: Value, request: &Value, limit: usize) -> Value {
    let items = match report["items"].take() {
        Value::Array(items) => items,
        _ => Vec::new(),
    };
    for (key, action) in ACTIONS {
        report[key] = json!(items.iter().filter(|i| i["action"] == action).count());
    }
    let mut rows: Vec<Value> = items
        .into_iter()
        .filter(|i| i["action"] != "unchanged" || i["checks"].as_array().is_some_and(|c| !c.is_empty()))
        .collect();
    report["truncated"] = json!(rows.len() > limit);
    rows.truncate(limit);
    report["items"] = Value::Array(rows);
    report["input"] = request["inputDir"].clone();
    report["output"] = request["outputDir"].clone();
    report["applied"] = request["apply"].clone();
    report
}

impl RpcTarget for AssetPipelineTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "OptimizeFolder" => self.optimize_folder(args),
            "CollectPlugin" => self.collect_plugin(args),
            _ => Err(RpcError::new("UnknownMethod", format!("Unknown assetPipeline method: {method}"))),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn collecting_needs_a_plugin_and_packing_needs_an_output_folder() {
        let workspace = WorkspaceTarget::new(
            crate::runtime::RadicleRuntime::without_library(),
            Arc::new(std::sync::RwLock::new(crate::settings::Settings::default())),
        );
        let target = AssetPipelineTarget::new(Arc::new(workspace));
        let kind = |args: Value| target.invoke("CollectPlugin", args.as_array().unwrap()).unwrap_err().kind;
        assert_eq!(kind(json!(["", ""])), "PluginMissing");
        assert_eq!(kind(json!(["Mod.esp", "", "", true])), "OutputMissing");
    }

    fn target(output_dir: Option<&Path>) -> AssetPipelineTarget {
        let mut cfg = crate::settings::Settings::default();
        if let Some(dir) = output_dir {
            cfg.output_folder = dir.to_string_lossy().into_owned();
        }
        let runtime = crate::runtime::RadicleRuntime::without_library();
        let workspace = WorkspaceTarget::new(runtime, Arc::new(std::sync::RwLock::new(cfg)));
        AssetPipelineTarget::new(Arc::new(workspace))
    }

    #[test]
    fn refuses_incomplete_requests() {
        let kind = |args: Value| target(None).invoke("OptimizeFolder", args.as_array().unwrap()).unwrap_err().kind;
        assert_eq!(kind(json!(["", "out"])), "InputMissing");
        assert_eq!(kind(json!(["in", ""])), "OutputMissing");
        assert_eq!(kind(json!(["in", "out", false, false])), "NothingSelected");
    }

    #[test]
    fn applying_outside_the_configured_roots_is_refused_before_anything_is_written() {
        let allowed = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        let output = outside.path().join("out");
        let args = [
            json!(allowed.path().to_string_lossy()),
            json!(output.to_string_lossy()),
            json!(true),
            json!(true),
            json!(true),
        ];
        let err = target(Some(allowed.path())).invoke("OptimizeFolder", &args).unwrap_err();
        assert_eq!(err.kind, "OutputDirNotAllowed");
        assert!(!output.exists());
    }

    #[test]
    fn summary_counts_every_item_and_caps_only_the_interesting_rows() {
        let report = json!({ "items": [
            { "action": "unchanged", "checks": [] },
            { "action": "fixed", "checks": [] },
            { "action": "unchanged", "checks": ["note"] },
        ] });
        let request = json!({ "inputDir": "in", "outputDir": "out", "apply": false });
        let out = summarize(report, &request, 1);
        assert_eq!((out["unchanged"].as_u64(), out["fixed"].as_u64()), (Some(2), Some(1)));
        assert_eq!(out["truncated"], true);
        assert_eq!(out["items"].as_array().map(Vec::len), Some(1));
        assert_eq!(out["items"][0]["action"], "fixed");
    }
}
