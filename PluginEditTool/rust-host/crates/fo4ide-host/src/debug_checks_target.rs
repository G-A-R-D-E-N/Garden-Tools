//! The Debug Checks panel: a thin wrapper around the machine's rdf.ps1.

use std::io::{BufRead, BufReader, Read};
use std::path::{Path, PathBuf};
use std::process::{Child, Command, Stdio};
use std::sync::mpsc::{channel, Receiver};
use std::sync::{Arc, Mutex, MutexGuard};
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

use serde_json::{json, Value};

use crate::debug_checks_run::{capped, field, read_result_detail, Run};
use crate::rpc::{string_arg, RpcError, RpcTarget};

const MAX_CHECK_NAME_BYTES: usize = 300;
const QUICK_TIMEOUT: Duration = Duration::from_secs(60);
const TESTS_TIMEOUT: Duration = Duration::from_secs(120);
const DEFAULT_SCRIPT: &str = r"C:\ci\real-data-fast\bin\rdf.ps1";

#[derive(Default)]
struct Shared {
    run: Run,
    pid: u32,
}

pub(crate) struct DebugChecksTarget {
    script: PathBuf,
    shared: Arc<Mutex<Shared>>,
    boxes: Mutex<Vec<Value>>,
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

fn refuse(kind: &str, message: impl Into<String>) -> RpcError {
    RpcError::new(kind, message)
}

pub(crate) fn is_safe_check_name(name: &str) -> bool {
    !name.is_empty()
        && name.len() <= MAX_CHECK_NAME_BYTES
        && !name.starts_with('-')
        && name.bytes().all(|c| (0x20..0x7f).contains(&c) && !matches!(c, b'"' | b'`' | b'$'))
}

pub(crate) fn is_safe_base_ref(reference: &str) -> bool {
    reference.len() <= 200
        && reference.bytes().next().is_some_and(|c| c.is_ascii_alphanumeric())
        && !reference.contains("..")
        && reference.bytes().all(|c| c.is_ascii_alphanumeric() || b"._/@~^-".contains(&c))
}

fn resolve_tier(found: &Value, tier: &str) -> Result<String, RpcError> {
    let tiers: Vec<&str> = found["tiers"].as_array().into_iter().flatten().filter_map(Value::as_str).collect();
    let picked = if tier.is_empty() {
        tiers.iter().find(|name| **name == "fast").or_else(|| tiers.first())
    } else {
        tiers.iter().find(|name| name.eq_ignore_ascii_case(tier))
    };
    picked.map(|name| name.to_string()).ok_or_else(|| {
        let message = format!("box '{}' has no tier '{}'", field(found, "id"), capped(tier, 40));
        refuse("UnknownTier", message)
    })
}

fn parse_object(text: &str) -> Option<Value> {
    let (begin, end) = (text.find('{')?, text.rfind('}')?);
    let value: Value = serde_json::from_str(text.get(begin..=end)?).ok()?;
    value.is_object().then_some(value)
}

fn command(script: &Path, extra: &[String]) -> Command {
    let mut command = Command::new("powershell.exe");
    command
        .args(["-NoProfile", "-ExecutionPolicy", "Bypass", "-File"])
        .arg(script)
        .args(extra)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    if let Some(folder) = script.parent() {
        command.current_dir(folder);
    }
    command
}

fn kill_tree(pid: u32) {
    let _ = Command::new("taskkill")
        .args(["/PID", &pid.to_string(), "/T", "/F"])
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status();
}

fn read_in_background(pipe: Option<impl Read + Send + 'static>) -> Receiver<String> {
    let (sender, receiver) = channel();
    std::thread::spawn(move || {
        let mut bytes = Vec::new();
        if let Some(mut pipe) = pipe {
            let _ = pipe.read_to_end(&mut bytes);
        }
        let _ = sender.send(String::from_utf8_lossy(&bytes).into_owned());
    });
    receiver
}

/// Runs the script to completion and returns its exit code, stdout and stderr.
fn capture(mut command: Command, timeout: Duration) -> Result<(i32, String, String), RpcError> {
    let failed = |e: std::io::Error| refuse("ProcessStartFailed", e.to_string());
    let timed_out = || refuse("RdfTimedOut", "rdf.ps1 did not answer in time");
    let mut child = command.spawn().map_err(failed)?;
    let stdout = read_in_background(child.stdout.take());
    let stderr = read_in_background(child.stderr.take());
    let deadline = Instant::now() + timeout;
    let status = loop {
        if let Some(status) = child.try_wait().map_err(failed)? {
            break status;
        }
        if Instant::now() >= deadline {
            kill_tree(child.id());
            let _ = child.kill();
            let _ = child.wait();
            return Err(timed_out());
        }
        std::thread::sleep(Duration::from_millis(25));
    };
    let left = || deadline.saturating_duration_since(Instant::now());
    let out = stdout.recv_timeout(left()).map_err(|_| timed_out())?;
    let err = stderr.recv_timeout(left()).map_err(|_| timed_out())?;
    Ok((status.code().unwrap_or(-1), out, err))
}

fn handle_line(shared: &Mutex<Shared>, from_stderr: bool, line: &str) {
    let event = (!from_stderr && line.starts_with('{'))
        .then(|| serde_json::from_str::<Value>(line).ok())
        .flatten()
        .filter(Value::is_object);
    let Some(event) = event else {
        lock(shared).run.note(line);
        return;
    };
    let path = field(&event, "result_path");
    let detail = if field(&event, "event") == "done" && !path.is_empty() {
        read_result_detail(Path::new(path))
    } else {
        Value::Null
    };
    let mut state = lock(shared);
    state.run.apply(&event, detail);
    if state.run.cancelled {
        state.run.phase = "cancelling".into();
    }
}

fn stream_lines(shared: Arc<Mutex<Shared>>, pipe: impl Read + Send + 'static, from_stderr: bool) -> std::thread::JoinHandle<()> {
    std::thread::spawn(move || {
        for bytes in BufReader::new(pipe).split(b'\n').map_while(Result::ok) {
            handle_line(&shared, from_stderr, String::from_utf8_lossy(&bytes).trim_end_matches('\r'));
        }
    })
}

fn follow(shared: Arc<Mutex<Shared>>, mut child: Child) {
    let readers = [
        child.stdout.take().map(|pipe| stream_lines(shared.clone(), pipe, false)),
        child.stderr.take().map(|pipe| stream_lines(shared.clone(), pipe, true)),
    ];
    for reader in readers.into_iter().flatten() {
        let _ = reader.join();
    }
    let exit = child.wait().map(|status| status.code().unwrap_or(-1)).map_err(|e| e.to_string());
    lock(&shared).run.finish(exit);
}

impl DebugChecksTarget {
    pub fn new(script: PathBuf) -> Self {
        Self { script, shared: Arc::default(), boxes: Mutex::default() }
    }

    pub fn from_environment() -> Self {
        let configured = std::env::var_os("RDF_SCRIPT").filter(|value| !value.is_empty());
        Self::new(configured.map_or_else(|| PathBuf::from(DEFAULT_SCRIPT), PathBuf::from))
    }

    fn require_script(&self) -> Result<(), RpcError> {
        if self.script.is_file() {
            return Ok(());
        }
        let message = format!(
            "rdf.ps1 was not found at '{}'; set RDF_SCRIPT to its full path",
            self.script.display()
        );
        Err(refuse("RdfMissing", message))
    }

    fn run_rdf(&self, extra: &[&str], timeout: Duration) -> Result<Value, RpcError> {
        self.require_script()?;
        let extra: Vec<String> = extra.iter().map(|item| item.to_string()).collect();
        let (code, out, err) = capture(command(&self.script, &extra), timeout)?;
        let Some(parsed) = parse_object(&out) else {
            let text = format!("{out}{err}");
            let message = format!("rdf.ps1 printed no JSON (exit {code}): {}", capped(text.trim(), 300));
            return Err(refuse("RdfBadOutput", message));
        };
        if field(&parsed, "event") == "error" {
            let message = format!("rdf.ps1 failed: {}", capped(field(&parsed, "error"), 200));
            return Err(refuse("RdfFailed", message));
        }
        Ok(parsed)
    }

    fn fetch_boxes(&self) -> Result<Value, RpcError> {
        let list = self.run_rdf(&["-List", "-Json"], QUICK_TIMEOUT)?;
        let Some(boxes) = list["boxes"].as_array() else {
            return Err(refuse("RdfBadOutput", "rdf.ps1 -List -Json returned no boxes array"));
        };
        lock(&self.boxes).clone_from(boxes);
        Ok(list)
    }

    fn find_box(&self, name: &str) -> Result<Value, RpcError> {
        let cached = || {
            let boxes = lock(&self.boxes);
            boxes.iter().find(|item| field(item, "id").eq_ignore_ascii_case(name)).cloned()
        };
        if let Some(found) = cached() {
            return Ok(found);
        }
        self.fetch_boxes()?;
        cached().ok_or_else(|| {
            refuse("UnknownBox", format!("rdf does not list a box named '{}'", capped(name, 60)))
        })
    }

    fn tests(&self, name: &str, tier: &str) -> Result<Value, RpcError> {
        let found = self.find_box(name)?;
        let tier = resolve_tier(&found, tier)?;
        let args = ["-Tests", "-Box", field(&found, "id"), "-Tier", &tier, "-Json"];
        let mut document = self.run_rdf(&args, TESTS_TIMEOUT)?;
        if !document["available"].is_boolean() {
            return Err(refuse("RdfBadOutput", "rdf.ps1 -Tests -Json returned no available flag"));
        }
        if !document["tests"].is_array() {
            document["tests"] = json!([]);
        }
        Ok(document)
    }

    fn require_listed_test(&self, name: &str, tier: &str, test: &str) -> Result<(), RpcError> {
        if !is_safe_check_name(test) {
            return Err(refuse("UnsafeTestName", "the test name is not allowed"));
        }
        let listed = self.tests(name, tier)?;
        if !listed["available"].as_bool().unwrap_or(false) {
            let reason = field(&listed, "reason");
            let reason = if reason.is_empty() { "tests are unavailable" } else { reason };
            return Err(refuse("TestsUnavailable", reason));
        }
        if !listed["tests"].as_array().is_some_and(|all| all.iter().any(|item| item.as_str() == Some(test))) {
            return Err(refuse("UnknownTest", format!("rdf does not list that test for {name}/{tier}")));
        }
        Ok(())
    }

    fn refuse_busy(state: &Shared) -> Result<(), RpcError> {
        if state.run.active {
            return Err(refuse("DebugChecksBusy", "a check run is already active"));
        }
        Ok(())
    }

    fn start(&self, args: &[Value]) -> Result<Value, RpcError> {
        let [kind, name, tier, test, base] = std::array::from_fn(|index| string_arg(args, index));
        self.require_script()?;
        if !["box", "all", "changed"].contains(&kind) {
            return Err(refuse("InvalidArgument", "kind must be box, all or changed"));
        }
        Self::refuse_busy(&lock(&self.shared))?;
        let mut run = Run {
            active: true,
            kind: kind.into(),
            target_box: name.into(),
            tier: tier.into(),
            test: test.into(),
            ..Run::default()
        };
        let mut extra: Vec<String> = Vec::new();
        if kind == "box" {
            let found = self.find_box(name)?;
            run.tier = resolve_tier(&found, tier)?;
            run.target_box = field(&found, "id").into();
            extra.extend(["-Box".into(), run.target_box.clone(), "-Tier".into(), run.tier.clone()]);
            if !test.is_empty() {
                self.require_listed_test(&run.target_box, &run.tier, test)?;
                extra.extend(["-Test".into(), test.into()]);
            }
        } else {
            extra.push(if kind == "all" { "-All" } else { "-Changed" }.into());
            if kind == "changed" && !base.is_empty() {
                if !is_safe_base_ref(base) {
                    return Err(refuse("UnsafeBaseRef", "the base ref is not allowed"));
                }
                extra.extend(["-Base".into(), base.into()]);
            }
        }
        extra.push("-Json".into());
        self.launch(run, &extra)?;
        Ok(json!({"started": true}))
    }

    fn launch(&self, mut run: Run, extra: &[String]) -> Result<(), RpcError> {
        // Invariant: spawn under the lock, so a cancel always sees the pid of the run it cancels.
        let mut state = lock(&self.shared);
        Self::refuse_busy(&state)?;
        run.current_box.clone_from(&run.target_box);
        run.started_ms = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_or(0, |elapsed| elapsed.as_millis() as u64);
        state.run = run;
        match command(&self.script, extra).spawn() {
            Ok(child) => {
                state.pid = child.id();
                let shared = self.shared.clone();
                std::thread::spawn(move || follow(shared, child));
            }
            Err(err) => state.run.finish(Err(err.to_string())),
        }
        Ok(())
    }

    fn cancel(&self) -> Value {
        let mut state = lock(&self.shared);
        if !state.run.active {
            return json!({"cancelled": false});
        }
        state.run.cancelled = true;
        state.run.phase = "cancelling".into();
        kill_tree(state.pid);
        json!({"cancelled": true})
    }

    fn status(&self) -> Value {
        let found = self.script.is_file();
        let state = lock(&self.shared);
        json!({"script": self.script.display().to_string(), "scriptFound": found, "run": state.run.to_json()})
    }
}

impl Drop for DebugChecksTarget {
    fn drop(&mut self) {
        self.cancel();
    }
}

impl RpcTarget for DebugChecksTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let result = match method {
            "Status" => self.status(),
            "Cancel" => self.cancel(),
            "List" => self.fetch_boxes()?,
            "Results" => self.run_rdf(&["-Results", "-Json"], QUICK_TIMEOUT)?,
            "Tests" => self.tests(string_arg(args, 0), string_arg(args, 1))?,
            "Start" => self.start(args)?,
            _ => return Err(RpcError::unknown_method("debugChecks", method)),
        };
        Ok(Value::String(result.to_string()))
    }
}

#[cfg(test)]
#[path = "debug_checks_tests.rs"]
mod tests;
