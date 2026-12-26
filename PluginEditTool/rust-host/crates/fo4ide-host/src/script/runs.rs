use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::thread::JoinHandle;

use serde_json::{json, Value};

use crate::events::{EventBus, HostEvent};
use crate::rpc::{string_arg, RpcError};
use crate::script::run::execute;
use crate::script::state::{HostCall, RunControl, RunOptions, RunSummary};

const SYNC_LOG_LINES: usize = 2_000;

struct Run {
    id: String,
    control: Arc<RunControl>,
    worker: Option<JoinHandle<()>>,
}

/// One script at a time, each on its own thread.
pub(crate) struct ScriptRuns {
    host: HostCall,
    events: EventBus,
    busy: Arc<AtomicBool>,
    counter: AtomicU64,
    current: Mutex<Option<Run>>,
}

fn run_to_end(options: RunOptions, host: HostCall, events: EventBus, busy: &AtomicBool, control: Arc<RunControl>) {
    let dry_run = options.dry_run;
    let target = options.target_plugin.clone();
    let shared = control.clone();
    let summary = catch_unwind(AssertUnwindSafe(|| execute(options, host, shared))).unwrap_or_else(|_| {
        RunSummary {
            status: "failed",
            error: "the script runner stopped unexpectedly".to_string(),
            processed: control.processed.load(Ordering::SeqCst),
            writes: control.writes.load(Ordering::SeqCst),
            would_change: control.would_change.load(Ordering::SeqCst),
            dry_run,
            saved: Vec::new(),
        }
    });
    if !summary.dry_run && summary.writes > 0 {
        let mut payload = json!({ "Type": "PluginChanged", "Target": "script", "Method": "Start" });
        if !target.is_empty() {
            payload["Plugin"] = Value::String(target);
        }
        events.publish(HostEvent::new("PluginChanged", payload));
    }
    busy.store(false, Ordering::SeqCst);
    control.finish(summary);
}

impl ScriptRuns {
    pub(crate) fn new(host: HostCall, events: EventBus) -> Self {
        Self {
            host,
            events,
            busy: Arc::default(),
            counter: AtomicU64::new(0),
            current: Mutex::new(None),
        }
    }

    fn current(&self) -> MutexGuard<'_, Option<Run>> {
        self.current.lock().unwrap_or_else(PoisonError::into_inner)
    }

    pub(crate) fn start(&self, args: &[Value]) -> Result<Value, RpcError> {
        let options = RunOptions::parse(args)?;
        let mut current = self.current();
        if self.busy.swap(true, Ordering::SeqCst) {
            return Err(RpcError::new("ScriptBusy", "A script is already running"));
        }
        if let Some(worker) = current.take().and_then(|run| run.worker) {
            let _ = worker.join();
        }
        let id = format!("run-{}", self.counter.fetch_add(1, Ordering::SeqCst) + 1);
        let control = Arc::new(RunControl::default());
        let (host, events, busy, shared) =
            (self.host.clone(), self.events.clone(), self.busy.clone(), control.clone());
        let worker = std::thread::Builder::new()
            .name("fo4ide-script".to_string())
            .spawn(move || run_to_end(options, host, events, &busy, shared))
            .map_err(|e| {
                self.busy.store(false, Ordering::SeqCst);
                RpcError::new("ScriptStartFailed", e.to_string())
            })?;
        let reply = json!({ "runId": id });
        *current = Some(Run { id, control, worker: Some(worker) });
        Ok(reply)
    }

    /// Runs on the calling thread and returns the summary with the log, for MCP clients.
    pub(crate) fn run_sync(&self, args: &[Value]) -> Result<Value, RpcError> {
        let options = RunOptions::parse(args)?;
        if self.busy.swap(true, Ordering::SeqCst) {
            return Err(RpcError::new("ScriptBusy", "A script is already running"));
        }
        let control = Arc::new(RunControl::default());
        run_to_end(options, self.host.clone(), self.events.clone(), &self.busy, control.clone());
        let mut reply = control.poll("", 0);
        let mut lines = reply["lines"].as_array().cloned().unwrap_or_default();
        lines.truncate(SYNC_LOG_LINES);
        let omitted = reply["cursor"].as_u64().unwrap_or_default().saturating_sub(lines.len() as u64);
        let mut out = reply["summary"].take();
        out["log"] = Value::Array(lines);
        out["logOmitted"] = Value::from(omitted);
        Ok(out)
    }

    fn control(&self, run_id: &str) -> Result<Arc<RunControl>, RpcError> {
        self.current()
            .as_ref()
            .filter(|run| run.id == run_id)
            .map(|run| run.control.clone())
            .ok_or_else(|| RpcError::new("UnknownScriptRun", "No such script run"))
    }

    pub(crate) fn poll(&self, args: &[Value]) -> Result<Value, RpcError> {
        let run_id = string_arg(args, 0);
        let cursor = args.get(1).and_then(Value::as_u64).unwrap_or(0) as usize;
        Ok(self.control(run_id)?.poll(run_id, cursor))
    }

    pub(crate) fn stop(&self, args: &[Value]) -> Result<Value, RpcError> {
        let control = self.control(string_arg(args, 0))?;
        control.stop.store(true, Ordering::SeqCst);
        Ok(json!({ "stopping": !control.finished() }))
    }
}

impl Drop for ScriptRuns {
    fn drop(&mut self) {
        let run = self.current().take();
        if let Some(run) = run {
            run.control.stop.store(true, Ordering::SeqCst);
            if let Some(worker) = run.worker {
                let _ = worker.join();
            }
        }
    }
}
