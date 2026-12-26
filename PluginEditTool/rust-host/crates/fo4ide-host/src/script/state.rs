use std::cell::{Cell, RefCell};
use std::collections::{HashSet, VecDeque};
use std::sync::atomic::{AtomicBool, AtomicU64, Ordering};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::{Duration, Instant};

use serde::Deserialize;
use serde_json::{json, Value};

use crate::rpc::RpcError;
use crate::script_target::MAX_SCRIPT_BYTES;

const MAX_LOG_LINES: usize = 20_000;
const TRIM_LOG_LINES: usize = 5_000;
const MAX_LINE_BYTES: usize = 64 * 1024;
const MAX_LOG_BYTES: usize = 16 * 1024 * 1024;
const MEMORY_LIMIT: usize = 256 * 1024 * 1024;

pub(crate) type HostCall = Arc<dyn Fn(&str, &str, &[Value]) -> Result<Value, String> + Send + Sync>;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(crate) enum Halt {
    Stopped,
    TimedOut,
    WriteCap,
    OutOfMemory,
}

impl Halt {
    pub(crate) fn status(self) -> &'static str {
        match self {
            Self::Stopped => "stopped",
            Self::TimedOut => "timedOut",
            Self::WriteCap => "writeCapReached",
            Self::OutOfMemory => "outOfMemory",
        }
    }
}

#[derive(Default, Deserialize)]
#[serde(rename_all = "camelCase")]
struct RawOptions {
    source: Option<String>,
    name: Option<String>,
    target_plugin: Option<String>,
    source_plugin: Option<String>,
    form_keys: Option<Vec<String>>,
    signatures: Option<Vec<String>>,
    dry_run: Option<bool>,
    save: Option<bool>,
    max_writes: Option<i64>,
    time_limit_seconds: Option<i64>,
}

#[derive(Clone, Debug)]
pub(crate) struct RunOptions {
    pub source: String,
    pub chunk_name: String,
    pub target_plugin: String,
    pub source_plugin: String,
    pub form_keys: Vec<String>,
    pub signatures: Vec<String>,
    pub dry_run: bool,
    pub save: bool,
    pub max_writes: u64,
    pub time_limit: Duration,
    pub memory_limit: usize,
}

impl RunOptions {
    pub(crate) fn parse(args: &[Value]) -> Result<Self, RpcError> {
        let invalid = |message: &str| RpcError::new("InvalidScriptOptions", message);
        let object = args
            .first()
            .filter(|value| value.is_object())
            .ok_or_else(|| invalid("Expected one options object"))?;
        let raw = RawOptions::deserialize(object).map_err(|e| invalid(&e.to_string()))?;
        let mut source = raw.source.unwrap_or_default();
        if source.starts_with('\u{feff}') {
            source.remove(0);
        }
        if source.is_empty() {
            return Err(invalid("The script text is empty"));
        }
        if source.len() as u64 > MAX_SCRIPT_BYTES {
            return Err(RpcError::new("ScriptTooLarge", "Script is larger than 1 MiB"));
        }
        let chunk_name = raw
            .name
            .filter(|name| !name.is_empty() && name.len() <= 100)
            .unwrap_or_else(|| "script".to_string());
        Ok(Self {
            source,
            chunk_name,
            target_plugin: raw.target_plugin.unwrap_or_default(),
            source_plugin: raw.source_plugin.unwrap_or_default(),
            form_keys: raw.form_keys.unwrap_or_default(),
            signatures: raw.signatures.unwrap_or_default(),
            dry_run: raw.dry_run.unwrap_or(true),
            save: raw.save.unwrap_or(false),
            max_writes: raw.max_writes.unwrap_or(10_000).clamp(0, 1_000_000) as u64,
            time_limit: Duration::from_secs(raw.time_limit_seconds.unwrap_or(600).clamp(1, 3600) as u64),
            memory_limit: MEMORY_LIMIT,
        })
    }
}

#[derive(Clone, Debug)]
pub(crate) struct RunSummary {
    pub status: &'static str,
    pub error: String,
    pub processed: u64,
    pub writes: u64,
    pub would_change: u64,
    pub dry_run: bool,
    pub saved: Vec<String>,
}

impl RunSummary {
    pub(crate) fn to_json(&self) -> Value {
        json!({
            "status": self.status,
            "error": self.error,
            "processed": self.processed,
            "writes": self.writes,
            "wouldChange": self.would_change,
            "dryRun": self.dry_run,
            "saved": self.saved,
        })
    }
}

#[derive(Default)]
pub(crate) struct RunLog {
    lines: VecDeque<String>,
    dropped: usize,
    bytes: usize,
    progress: (u64, u64, String),
    summary: Option<RunSummary>,
}

pub(crate) fn clipped(mut text: String) -> String {
    if text.len() > MAX_LINE_BYTES {
        let mut end = MAX_LINE_BYTES;
        while !text.is_char_boundary(end) {
            end -= 1;
        }
        text.truncate(end);
        text.shrink_to_fit();
    }
    text
}

impl RunLog {
    fn push(&mut self, text: String) {
        let text = clipped(text);
        self.bytes += text.len();
        self.lines.push_back(text);
        let mut excess = if self.lines.len() > MAX_LOG_LINES { TRIM_LOG_LINES } else { 0 };
        while excess > 0 || self.bytes > MAX_LOG_BYTES {
            let Some(line) = self.lines.pop_front() else { break };
            self.bytes -= line.len();
            self.dropped += 1;
            excess = excess.saturating_sub(1);
        }
    }
}

#[derive(Default)]
pub(crate) struct RunControl {
    pub stop: AtomicBool,
    pub processed: AtomicU64,
    pub writes: AtomicU64,
    pub would_change: AtomicU64,
    log: Mutex<RunLog>,
}

impl RunControl {
    fn locked(&self) -> MutexGuard<'_, RunLog> {
        self.log.lock().unwrap_or_else(PoisonError::into_inner)
    }

    pub(crate) fn log(&self, text: String) {
        self.locked().push(text);
    }

    pub(crate) fn progress(&self, done: u64, total: u64, text: String) {
        self.locked().progress = (done, total, clipped(text));
    }

    pub(crate) fn finish(&self, summary: RunSummary) {
        self.locked().summary = Some(summary);
    }

    pub(crate) fn finished(&self) -> bool {
        self.locked().summary.is_some()
    }

    pub(crate) fn poll(&self, run_id: &str, cursor: usize) -> Value {
        let log = self.locked();
        let from = cursor.saturating_sub(log.dropped).min(log.lines.len());
        let lines: Vec<&String> = log.lines.iter().skip(from).collect();
        let mut out = json!({
            "runId": run_id,
            "running": log.summary.is_none(),
            "cursor": log.dropped + log.lines.len(),
            "lines": lines,
            "progress": { "done": log.progress.0, "total": log.progress.1, "text": log.progress.2 },
        });
        if let Some(summary) = &log.summary {
            out["summary"] = summary.to_json();
        }
        out
    }
}

pub(crate) fn file_key(name: &str) -> String {
    let lower = name.to_lowercase();
    if [".esp", ".esm", ".esl"].iter().any(|ext| lower.ends_with(ext)) {
        lower
    } else {
        lower + ".esp"
    }
}

fn decode(value: Value) -> Result<Value, String> {
    let value = match value {
        Value::String(text) if text.starts_with(['{', '[']) => {
            serde_json::from_str(&text).unwrap_or(Value::String(text))
        }
        other => other,
    };
    match value.get("error").and_then(Value::as_str) {
        Some(error) if !error.is_empty() => Err(error.to_string()),
        _ => Ok(value),
    }
}

// Constraint: one run lives on one thread; no RefCell borrow is held across a host or Lua call.
pub(crate) struct RunContext {
    pub options: RunOptions,
    pub control: Arc<RunControl>,
    host: HostCall,
    deadline: Instant,
    halted: Cell<Option<Halt>>,
    pub writable: RefCell<HashSet<String>>,
    pub editable: RefCell<Option<HashSet<String>>>,
    pub added: RefCell<Vec<String>>,
    pub written: RefCell<Vec<String>>,
}

impl RunContext {
    pub(crate) fn new(options: RunOptions, host: HostCall, control: Arc<RunControl>) -> Self {
        let writable = (!options.target_plugin.is_empty())
            .then(|| file_key(&options.target_plugin))
            .into_iter()
            .collect();
        Self {
            deadline: Instant::now() + options.time_limit,
            options,
            control,
            host,
            halted: Cell::new(None),
            writable: RefCell::new(writable),
            editable: RefCell::new(None),
            added: RefCell::new(Vec::new()),
            written: RefCell::new(Vec::new()),
        }
    }

    pub(crate) fn halt(&self, reason: Halt) {
        if self.halted.get().is_none() {
            self.halted.set(Some(reason));
        }
    }

    pub(crate) fn check(&self) -> Option<Halt> {
        if self.control.stop.load(Ordering::SeqCst) {
            self.halt(Halt::Stopped);
        } else if Instant::now() >= self.deadline {
            self.halt(Halt::TimedOut);
        }
        self.halted.get()
    }

    pub(crate) fn halt_message(&self, reason: Halt) -> String {
        match reason {
            Halt::Stopped => "script stopped".to_string(),
            Halt::TimedOut => "script time limit reached".to_string(),
            Halt::WriteCap => format!("write limit of {} reached", self.options.max_writes),
            Halt::OutOfMemory => "script memory limit reached".to_string(),
        }
    }

    pub(crate) fn alive(&self) -> Result<(), String> {
        self.check().map_or(Ok(()), |reason| Err(self.halt_message(reason)))
    }

    pub(crate) fn host(&self, target: &str, method: &str, args: &[Value]) -> Result<Value, String> {
        (self.host)(target, method, args).and_then(decode)
    }

    pub(crate) fn backend(&self, method: &str, args: &[Value]) -> Result<Value, String> {
        self.host("backend", method, args)
    }
}
