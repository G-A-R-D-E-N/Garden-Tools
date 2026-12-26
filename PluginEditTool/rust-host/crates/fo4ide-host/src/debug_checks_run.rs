//! State of one streamed rdf.ps1 run, built from its JSON event lines.

use std::path::Path;

use serde_json::{json, Value};

const MAX_RESULT_FILE_BYTES: u64 = 8 * 1024 * 1024;
const MAX_EXCERPT_BYTES: usize = 20 * 1024;
const MAX_DETAIL_ROWS: usize = 200;
const MAX_LOG_LINES: usize = 40;
const MAX_LOG_LINE_BYTES: usize = 500;

pub(crate) fn capped(text: &str, limit: usize) -> String {
    if text.len() <= limit {
        return text.to_string();
    }
    let mut end = limit;
    while !text.is_char_boundary(end) {
        end -= 1;
    }
    format!("{}...", &text[..end])
}

pub(crate) fn field<'a>(object: &'a Value, key: &str) -> &'a str {
    object[key].as_str().unwrap_or_default()
}

fn is_passing(status: &str) -> bool {
    ["pass", "passed", "skip", "skipped"].iter().any(|known| status.eq_ignore_ascii_case(known))
}

pub(crate) fn read_result_detail(result_path: &Path) -> Value {
    let path = if result_path.is_dir() { result_path.join("result.json") } else { result_path.to_path_buf() };
    let readable = path.file_name().is_some_and(|name| name == "result.json")
        && std::fs::metadata(&path).is_ok_and(|meta| meta.is_file() && meta.len() <= MAX_RESULT_FILE_BYTES);
    if !readable {
        return Value::Null;
    }
    let parsed = std::fs::read(&path).ok().and_then(|bytes| serde_json::from_slice::<Value>(&bytes).ok());
    let Some(parsed) = parsed.filter(Value::is_object) else {
        return Value::Null;
    };
    let mut detail = serde_json::Map::new();
    for key in ["status", "box", "tier", "sha", "passed", "failed", "skipped", "total", "seconds"] {
        if let Some(value) = parsed.get(key).filter(|value| !value.is_object() && !value.is_array()) {
            detail.insert(key.to_string(), value.clone());
        }
    }
    let rows = |key: &str| parsed[key].as_array().cloned().unwrap_or_default();
    let failures: Vec<Value> = rows("failures")
        .into_iter()
        .take(MAX_DETAIL_ROWS)
        .map(|item| match item.as_str() {
            Some(text) => Value::String(capped(text, MAX_LOG_LINE_BYTES)),
            None => item,
        })
        .collect();
    let failed: Vec<Value> = rows("tests")
        .into_iter()
        .filter(|item| item.is_object() && !is_passing(field(item, "status")))
        .take(MAX_DETAIL_ROWS)
        .collect();
    detail.insert("failures".into(), Value::Array(failures));
    detail.insert("failedTests".into(), Value::Array(failed));
    detail.insert("excerpt".into(), json!(capped(field(&parsed, "excerpt"), MAX_EXCERPT_BYTES)));
    Value::Object(detail)
}

#[derive(Default)]
pub(crate) struct Run {
    pub active: bool,
    pub cancelled: bool,
    pub kind: String,
    pub target_box: String,
    pub tier: String,
    pub test: String,
    pub phase: String,
    pub error: String,
    pub current_box: String,
    pub plan: Vec<String>,
    pub plan_seen: bool,
    pub unknown: bool,
    pub started_ms: u64,
    pub exit_code: Option<i32>,
    pub tests: Vec<Value>,
    pub results: Vec<Value>,
    pub log: Vec<String>,
}

impl Run {
    pub fn note(&mut self, line: &str) {
        if line.is_empty() {
            return;
        }
        self.log.push(capped(line, MAX_LOG_LINE_BYTES));
        if self.log.len() > MAX_LOG_LINES {
            self.log.remove(0);
        }
    }

    // Invariant: unknown events are ignored, so a newer rdf cannot break an older panel.
    pub fn apply(&mut self, event: &Value, detail: Value) {
        match field(event, "event") {
            "start" if !field(event, "box").is_empty() => self.current_box = field(event, "box").to_string(),
            "phase" => self.phase = field(event, "name").to_string(),
            "test" => self.apply_test(event),
            "plan" => {
                self.plan_seen = true;
                let boxes = event["boxes"].as_array().into_iter().flatten();
                self.plan = boxes.filter_map(Value::as_str).map(str::to_string).collect();
                self.unknown = event["unknown"].as_bool().unwrap_or(false);
            }
            "error" => self.error = field(event, "error").to_string(),
            "done" => {
                let done_box = field(event, "box");
                self.results.push(json!({
                    "box": if done_box.is_empty() { self.current_box.as_str() } else { done_box },
                    "status": field(event, "status"),
                    "exitCode": event["exit_code"].as_i64().unwrap_or(-1),
                    "sha": field(event, "sha"),
                    "resultPath": field(event, "result_path"),
                    "line": field(event, "line"),
                    "detail": detail,
                }));
            }
            _ => {}
        }
    }

    fn apply_test(&mut self, event: &Value) {
        let name = field(event, "name");
        if name.is_empty() {
            return;
        }
        let row = json!({
            "box": self.current_box,
            "name": name,
            "status": field(event, "status"),
            "seconds": if event["seconds"].is_number() { event["seconds"].clone() } else { json!(0) },
        });
        let same = self
            .tests
            .iter_mut()
            .find(|test| field(test, "box") == self.current_box && field(test, "name") == name);
        match same {
            Some(existing) => *existing = row,
            None => self.tests.push(row),
        }
    }

    /// Settles the run once the script has exited, or could not be run.
    pub fn finish(&mut self, exit: Result<i32, String>) {
        self.active = false;
        if self.cancelled {
            self.phase = "cancelled".into();
        }
        let code = match exit {
            Ok(code) => code,
            Err(message) => {
                self.error = message;
                return;
            }
        };
        self.exit_code = Some(code);
        if !self.cancelled && code != 0 && self.plan_seen && self.results.len() < self.plan.len() {
            let missing = self.plan.len() - self.results.len();
            let prefix = if self.error.is_empty() { String::new() } else { format!("{}: ", self.error) };
            self.error = format!("{prefix}{missing} of {} boxes did not report", self.plan.len());
            return;
        }
        if self.cancelled || !self.results.is_empty() {
            return;
        }
        if code == 0 && self.plan_seen && self.plan.is_empty() {
            self.results.push(json!({"box": "", "status": "PASS", "exitCode": 0, "sha": "", "resultPath": "",
                "line": "No checks affected.", "detail": null}));
            return;
        }
        if !self.error.is_empty() {
            if self.error == "lock-timeout" {
                self.error.push_str(": another run is using the data host");
            }
            return;
        }
        let tail = self.log[self.log.len().saturating_sub(3)..].join(" ");
        let reason = if code == 3 {
            "rdf could not take the run lock: another run is using the data host".to_string()
        } else {
            format!("rdf exited with code {code} without reporting a result")
        };
        self.error = if tail.is_empty() { reason } else { format!("{reason}: {tail}") };
    }

    pub fn to_json(&self) -> Value {
        json!({"active": self.active, "cancelled": self.cancelled, "kind": self.kind, "box": self.target_box,
            "tier": self.tier, "test": self.test, "phase": self.phase, "error": self.error, "plan": self.plan,
            "planSeen": self.plan_seen, "unknown": self.unknown, "startedMs": self.started_ms,
            "exitCode": self.exit_code.unwrap_or(-1), "tests": self.tests, "results": self.results,
            "log": self.log})
    }
}
