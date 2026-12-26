//! The `debugTools` RPC target: Context, Report, List, Status, Start and Cancel.

use std::collections::BTreeMap;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::path::Path;
use std::sync::atomic::Ordering;
use std::sync::{Arc, RwLock};
use std::time::{Instant, SystemTime, UNIX_EPOCH};

use serde_json::{json, Value};

use crate::debug_tools_env::{scratch_folder, DebugEnv};
use crate::debug_tools_run::{execute, row, Job, Run, Shared};
use crate::debug_tools_table::{self as table, Tool, CANCELLABLE, IN_GAME, WRITES};
use crate::rpc::{string_arg, RpcDispatcher, RpcError, RpcResponse, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

const MAX_PARAM_BYTES: usize = 4096;

pub(crate) struct DebugToolsTarget {
    env: Arc<DebugEnv>,
    dispatcher: RpcDispatcher,
    shared: Arc<Shared>,
    started: Instant,
}

fn bad_params(message: impl Into<String>) -> RpcError {
    RpcError::new("BadParams", message)
}

fn parse_params(tool: &Tool, raw: Option<&Value>) -> Result<BTreeMap<String, String>, RpcError> {
    let value = match raw {
        None | Some(Value::Null) => json!({}),
        Some(Value::String(text)) if text.trim().is_empty() => json!({}),
        Some(Value::String(text)) => {
            serde_json::from_str(text).map_err(|_| bad_params("the params are not valid JSON"))?
        }
        Some(other) => other.clone(),
    };
    let Value::Object(object) = value else {
        return Err(bad_params("the params must be a JSON object"));
    };
    let mut params = BTreeMap::new();
    for (key, value) in object {
        let is_output = key == "outputDir" && tool.has(WRITES);
        if !is_output && !tool.params.iter().any(|p| p.name == key) {
            return Err(bad_params(format!("unknown param '{key}' for {}", tool.id)));
        }
        let Value::String(text) = value else {
            return Err(bad_params(format!("param '{key}' must be text")));
        };
        if text.len() > MAX_PARAM_BYTES || text.bytes().any(|c| c < 0x20 || c == 0x7f) {
            return Err(bad_params(format!("param '{key}' is too long or has control characters")));
        }
        params.insert(key, text);
    }
    let required = tool.params.iter().filter(|p| p.required).map(|p| p.name);
    for name in required.chain(tool.has(WRITES).then_some("outputDir")) {
        if params.get(name).is_none_or(|text| text.trim().is_empty()) {
            return Err(bad_params(format!("{name} is required for {}", tool.id)));
        }
    }
    Ok(params)
}

/// ISO 8601 UTC with milliseconds; the panel parses it with Date.
pub(crate) fn iso_utc(millis: u64) -> String {
    let (seconds, days) = (millis / 1000, millis / 86_400_000);
    let shifted = days + 719_468;
    let era = shifted / 146_097;
    let day_of_era = shifted % 146_097;
    let year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36_524 - day_of_era / 146_096) / 365;
    let day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    let shifted_month = (5 * day_of_year + 2) / 153;
    let day = day_of_year - (153 * shifted_month + 2) / 5 + 1;
    let month = if shifted_month < 10 { shifted_month + 3 } else { shifted_month - 9 };
    let year = year_of_era + era * 400 + u64::from(month <= 2);
    format!(
        "{year:04}-{month:02}-{day:02}T{:02}:{:02}:{:02}.{:03}Z",
        seconds / 3600 % 24,
        seconds / 60 % 60,
        seconds % 60,
        millis % 1000,
    )
}

fn now_millis() -> u64 {
    SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_millis() as u64)
}

fn work(job: &Job, tool: &'static Tool) {
    let started = Instant::now();
    let outcome = catch_unwind(AssertUnwindSafe(|| execute(job, tool)))
        .unwrap_or_else(|_| Err("the tool stopped unexpectedly".to_string()));
    let mut results = match outcome {
        Ok(rows) if !rows.is_empty() => rows,
        Ok(_) => vec![row(tool.id, tool.title, "error", "the tool finished without reporting a result")],
        Err(message) => vec![row(tool.id, tool.title, "error", &message)],
    };
    let elapsed = started.elapsed().as_millis() as u64;
    for result in &mut results {
        result["durationMs"] = json!(elapsed);
    }
    if tool.has(IN_GAME) {
        results.push(row(
            &format!("{}.inGameAcceptance", tool.id),
            "In-game acceptance and RVIS/visibility behaviour",
            "unverified",
            "Nothing here was observed in the game. Radicle/docs/PREVIS.md says in-game previs and RVIS behaviour are not proven, and docs/lodgen-plan.md says in-game load stays the only real acceptance gate.",
        ));
    }
    let cancelled = job.shared.cancelled();
    let mut run = job.shared.run();
    run.cancelled = cancelled;
    run.results = results;
    run.done = run.total;
    run.text = "finished".into();
    run.finished_at = iso_utc(now_millis());
    run.active = false;
}

impl DebugToolsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>, dispatcher: RpcDispatcher) -> Self {
        Self {
            env: Arc::new(DebugEnv { runtime, settings }),
            dispatcher,
            shared: Arc::default(),
            started: Instant::now(),
        }
    }

    fn call_part(&self, target: &str, method: &str) -> Value {
        match self.dispatcher.invoke(target, method, &[]) {
            RpcResponse::Ok { value, .. } => {
                value.as_str().and_then(|text| serde_json::from_str(text).ok()).unwrap_or(value)
            }
            RpcResponse::Err { error, r#type, .. } => json!({ "error": format!("{type}: {error}", type = r#type) }),
        }
    }

    fn report(&self) -> Value {
        let mut report = self.env.context();
        report["health"] = self.call_part("app", "GetHealth");
        report["mo2"] = self.call_part("appInterop", "GetMo2Status");
        report["process"] = json!({
            "pid": std::process::id(),
            "uptimeSeconds": self.started.elapsed().as_secs(),
            "workingSetBytes": null,
        });
        report["mcp"] = json!({ "error": "not migrated: MCP status is not in this report" });
        report["log"] = json!({ "error": "no log file: this host logs to its console", "lines": [] });
        report
    }

    fn status(&self) -> Value {
        let run = self.shared.run();
        json!({
            "active": run.active,
            "cancelled": run.cancelled,
            "runId": run.run_id,
            "toolId": run.tool_id,
            "progress": { "done": run.done, "total": run.total, "text": run.text },
            "results": run.results,
            "error": "",
            "finishedAt": run.finished_at,
        })
    }

    fn cancel(&self) -> Value {
        let tool = {
            let run = self.shared.run();
            table::find(&run.tool_id).filter(|tool| run.active && tool.has(CANCELLABLE))
        };
        let Some(tool) = tool else {
            return json!({ "cancelled": false });
        };
        self.shared.cancel.store(true, Ordering::SeqCst);
        if tool.id == "lod.dryRunGenerate" {
            self.dispatcher.invoke("lod", "CancelScoped", &[]);
        }
        json!({ "cancelled": true })
    }

    fn start(&self, tool_id: &str, raw: Option<&Value>) -> Result<Value, RpcError> {
        let tool = table::find(tool_id)
            .ok_or_else(|| RpcError::new("UnknownTool", format!("no debug tool is named '{tool_id}'")))?;
        let reason = table::unavailable_reason(tool, self.env.runtime.library.is_some());
        if !reason.is_empty() {
            return Err(RpcError::new("ToolUnavailable", format!("{} is unavailable: {reason}", tool.id)));
        }
        let mut params = parse_params(tool, raw)?;
        let scratch = match params.remove("outputDir") {
            Some(output) => {
                let source = params.get("plugin").and_then(|name| self.env.resolve_plugin(name));
                let protected = self.env.protected_paths(source.as_deref());
                Some(scratch_folder(Path::new(&output), &protected, &now_millis().to_string())?)
            }
            None => None,
        };
        let job = Job {
            env: self.env.clone(),
            dispatcher: self.dispatcher.clone(),
            shared: self.shared.clone(),
            params,
            scratch,
        };
        let mut run = self.shared.run();
        if run.active {
            return Err(RpcError::new("DebugToolsBusy", "a debug tool is already running"));
        }
        let run_id = run.run_id + 1;
        *run = Run {
            active: true,
            run_id,
            tool_id: tool.id.to_string(),
            total: 1,
            text: format!("starting {}", tool.title),
            ..Run::default()
        };
        self.shared.cancel.store(false, Ordering::SeqCst);
        // Constraint: a worker that fails to start must not leave the run active.
        if let Err(error) = std::thread::Builder::new().spawn(move || work(&job, tool)) {
            *run = Run { run_id, ..Run::default() };
            return Err(RpcError::new("DebugToolsStartFailed", format!("the debug tool could not be started: {error}")));
        }
        Ok(json!({ "runId": run_id }))
    }
}

impl RpcTarget for DebugToolsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let reply = match method {
            "Context" => self.env.context(),
            "Report" => self.report(),
            "List" => table::list_json(self.env.runtime.library.is_some()),
            "Status" => self.status(),
            "Cancel" => self.cancel(),
            "Start" => self.start(string_arg(args, 0), args.get(1))?,
            _ => return Err(RpcError::unknown_method("debugTools", method)),
        };
        Ok(Value::String(reply.to_string()))
    }
}

#[cfg(test)]
#[path = "debug_tools_tests.rs"]
mod tests;
