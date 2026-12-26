use std::collections::VecDeque;
use std::path::PathBuf;
use std::sync::atomic::{AtomicI32, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{SystemTime, UNIX_EPOCH};

use radicle_ffi::lod::{LodHandle, LodRun};
use serde_json::{json, Value};

use crate::file_guard::lod_preview_dir;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::target_args::{i32_arg, json_or_text, require_library, validate_in_roots};

const PREVIEW_FILES_KEPT: usize = 8;

struct LodSession {
    key: String,
    handle: LodHandle,
}

pub struct LodTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    session: Mutex<Option<LodSession>>,
    previews: Mutex<VecDeque<PathBuf>>,
    cancel_requested: AtomicI32,
    progress_done: AtomicUsize,
    progress_total: AtomicUsize,
    progress_phase: Mutex<String>,
}

impl LodTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            session: Mutex::new(None),
            previews: Mutex::new(VecDeque::new()),
            cancel_requested: AtomicI32::new(0),
            progress_done: AtomicUsize::new(0),
            progress_total: AtomicUsize::new(0),
            progress_phase: Mutex::new("idle".to_string()),
        }
    }

    fn set_progress(&self, phase: &str, done: usize, total: usize) {
        self.progress_done.store(done, Ordering::Release);
        self.progress_total.store(total, Ordering::Release);
        if let Ok(mut guard) = self.progress_phase.lock() {
            guard.clear();
            guard.push_str(phase);
        }
    }

    fn progress_json(&self) -> Value {
        let phase = self
            .progress_phase
            .lock()
            .map(|g| g.clone())
            .unwrap_or_else(|_| "idle".to_string());
        Value::String(
            json!({
                "done": self.progress_done.load(Ordering::Acquire),
                "total": self.progress_total.load(Ordering::Acquire),
                "phase": phase,
                "cancelled": self.cancel_requested.load(Ordering::Acquire) != 0,
            })
            .to_string(),
        )
    }

    fn validated_lines(&self, text: &str) -> Result<String, RpcError> {
        let mut out = Vec::new();
        for line in text.lines().map(str::trim).filter(|l| !l.is_empty()) {
            out.push(
                validate_in_roots(&self.runtime, &self.settings, line)?
                    .to_string_lossy()
                    .into_owned(),
            );
        }
        Ok(out.join("\n"))
    }

    fn session_inputs(&self, args: &[Value]) -> Result<(String, String, String), RpcError> {
        let plugins = self.validated_lines(string_arg(args, 0))?;
        if plugins.is_empty() {
            return Err(RpcError::new("InvalidArgument", "Plugin paths are required"));
        }
        Ok((
            plugins,
            self.validated_lines(string_arg(args, 1))?,
            self.validated_lines(string_arg(args, 2))?,
        ))
    }

    fn with_session<T>(
        &self,
        args: &[Value],
        call: impl FnOnce(&LodHandle) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let lib = require_library(&self.runtime)?;
        let (plugins, data, archives) = self.session_inputs(args)?;
        let key = [&plugins, &data, &archives].map(|lines| fingerprint(lines)).join("\n--\n");
        let mut slot = self.session.lock().expect("lod session lock poisoned");
        if slot.as_ref().is_none_or(|s| s.key != key) {
            *slot = None;
            let handle = lib
                .lod_open(&plugins, &data, &archives)
                .map_err(|e| RpcError::new("LodOpenFailed", e.to_string()))?;
            *slot = Some(LodSession { key, handle });
        }
        call(&slot.as_ref().expect("session just opened").handle)
    }

    fn run_tracked(
        &self,
        label: &str,
        args: &[Value],
        run: impl FnOnce(&LodHandle) -> Result<LodRun, radicle_ffi::RadicleError>,
    ) -> Result<Value, RpcError> {
        self.cancel_requested.store(0, Ordering::Release);
        self.set_progress(label, 0, 1);
        let res = self.with_session(args, |h| {
            if self.cancel_requested.load(Ordering::Acquire) != 0 {
                return Err(RpcError::new("LodCancelled", "LOD generation was cancelled"));
            }
            run(h).map(run_json).map_err(lod_failed)
        });
        self.set_progress(run_phase(&res), 1, 1);
        res
    }

    fn preview(&self, args: &[Value]) -> Result<Value, RpcError> {
        let world = string_arg(args, 3).to_owned();
        let coords = (i32_arg(args, 4)?, i32_arg(args, 5)?, i32_arg(args, 6)?);
        let object = args.get(7).and_then(Value::as_bool).unwrap_or(false);
        let bytes = self.with_session(args, |h| {
            h.preview(&world, coords.0, coords.1, coords.2, object)
                .map_err(|e| RpcError::new("LodFailed", e.to_string()))
        })?;
        let stamp = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map(|d| d.as_nanos())
            .unwrap_or(0);
        let folder = lod_preview_dir();
        std::fs::create_dir_all(&folder)
            .map_err(|e| RpcError::new("LodPreviewFailed", format!("creating the preview folder failed: {e}")))?;
        let path = folder.join(format!(
            "garden-lod-{stamp}.{}",
            if object { "bto" } else { "btr" }
        ));
        std::fs::write(&path, &bytes)
            .map_err(|e| RpcError::new("LodPreviewFailed", format!("writing the preview NIF failed: {e}")))?;
        let mut kept = self.previews.lock().expect("lod preview lock poisoned");
        kept.push_back(path.clone());
        while kept.len() > PREVIEW_FILES_KEPT {
            if let Some(old) = kept.pop_front() {
                let _ = std::fs::remove_file(old);
            }
        }
        Ok(Value::String(path.to_string_lossy().into_owned()))
    }
}

impl Drop for LodTarget {
    fn drop(&mut self) {
        if let Ok(kept) = self.previews.get_mut() {
            for path in kept.drain(..) {
                let _ = std::fs::remove_file(path);
            }
        }
    }
}

fn fingerprint(paths: &str) -> String {
    paths
        .lines()
        .map(|path| {
            let meta = std::fs::metadata(path).ok();
            let modified = meta.as_ref().and_then(|m| m.modified().ok());
            format!("{path}@{modified:?}+{}", meta.map_or(0, |m| m.len()))
        })
        .collect::<Vec<_>>()
        .join("\n")
}

fn run_json(run: LodRun) -> Value {
    json!({ "report": json_or_text(run.report), "ledger": run.ledger })
}

fn run_phase(res: &Result<Value, RpcError>) -> &'static str {
    match res {
        Ok(run) if run["report"]["cancelled"] == true => "cancelled",
        Ok(_) => "done",
        Err(e) if e.kind == "LodCancelled" => "cancelled",
        Err(_) => "error",
    }
}

fn lod_failed(e: radicle_ffi::RadicleError) -> RpcError {
    RpcError::new("LodFailed", e.to_string())
}

impl RpcTarget for LodTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let ledger = |i| string_arg(args, i).to_owned();
        let apply = |i| args.get(i).and_then(Value::as_bool).unwrap_or(false);
        match method {
            "Commit" => require_library(&self.runtime)?
                .lod_commit(string_arg(args, 0), string_arg(args, 1))
                .map(Value::String)
                .map_err(lod_failed),
            "Worlds" => self.with_session(args, |h| h.worlds().map(json_or_text).map_err(lod_failed)),
            "Plan" => self.with_session(args, |h| {
                let plan = h.plan(&ledger(3)).map_err(lod_failed)?;
                Ok(json!({
                    "plan": json_or_text(plan.plan),
                    "ledger": plan.ledger,
                    "commit": plan.commit,
                }))
            }),
            "Preview" => self.preview(args),
            "Candidates" => {
                let level = i32_arg(args, 4)?;
                self.with_session(args, |h| {
                    h.candidates(string_arg(args, 3), level).map(json_or_text).map_err(lod_failed)
                })
            }
            "Generate" => self.run_tracked("generate", args, |h| {
                h.generate_scoped(None, &ledger(3), apply(4), 0, 0, &self.cancel_requested)
            }),
            "GenerateWorld" => self.run_tracked("generateWorld", args, |h| {
                h.generate_scoped(Some(string_arg(args, 3)), &ledger(4), apply(5), 0, 0, &self.cancel_requested)
            }),
            "GenerateScoped" => {
                let (from, to) = (i32_arg(args, 6)?, i32_arg(args, 7)?);
                self.run_tracked("generateScoped", args, |h| {
                    let world = Some(string_arg(args, 3));
                    h.generate_scoped(world, &ledger(4), apply(5), from, to, &self.cancel_requested)
                })
            }
            "Progress" => Ok(self.progress_json()),
            "CancelScoped" => {
                self.cancel_requested.store(1, Ordering::Release);
                Ok(Value::String(json!({ "ok": true }).to_string()))
            }
            "Verify" => self.with_session(args, |h| {
                h.verify(&ledger(3)).map(json_or_text).map_err(lod_failed)
            }),
            "VerifyWorld" => self.with_session(args, |h| {
                h.verify_world(string_arg(args, 3), &ledger(4))
                    .map(json_or_text)
                    .map_err(lod_failed)
            }),
            _ => Err(RpcError::unknown_method("lod", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn target() -> LodTarget {
        LodTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn fingerprint_tracks_file_changes() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("a.esp");
        std::fs::write(&file, b"one").unwrap();
        let path = file.to_string_lossy().into_owned();
        let before = fingerprint(&path);
        std::fs::write(&file, b"three").unwrap();
        assert_ne!(before, fingerprint(&path));
    }

    #[test]
    fn rejects_bad_input_and_missing_radicle() {
        let t = target();
        assert_eq!(t.invoke("Worlds", &[json!("a.esp")]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("Commit", &[json!(""), json!("")]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn rejects_integer_arguments_outside_i32() {
        let t = target();
        let too_big = json!(i64::from(i32::MAX) + 1);
        let candidates = [json!(""), json!(""), json!(""), json!("w"), too_big.clone()];
        assert_eq!(t.invoke("Candidates", &candidates).unwrap_err().kind, "InvalidArgument");
        let preview = [json!(""), json!(""), json!(""), json!("w"), json!(0), too_big];
        assert_eq!(t.invoke("Preview", &preview).unwrap_err().kind, "InvalidArgument");
    }

    #[test]
    fn run_phase_reads_cancelled_only_from_the_run_itself() {
        assert_eq!(run_phase(&Ok(json!({ "report": { "cancelled": true } }))), "cancelled");
        assert_eq!(run_phase(&Ok(json!({ "report": {} }))), "done");
        assert_eq!(run_phase(&Err(RpcError::new("LodCancelled", ""))), "cancelled");
        assert_eq!(run_phase(&Err(RpcError::new("LodFailed", ""))), "error");
    }

    #[test]
    fn progress_and_cancel_scoped_report_atomic_state() {
        let t = target();
        let initial: Value =
            serde_json::from_str(t.invoke("Progress", &[]).unwrap().as_str().unwrap()).unwrap();
        assert_eq!(initial["done"], 0);
        assert_eq!(initial["total"], 0);
        assert_eq!(initial["phase"], "idle");
        assert_eq!(initial["cancelled"], false);

        let cancel: Value =
            serde_json::from_str(t.invoke("CancelScoped", &[]).unwrap().as_str().unwrap()).unwrap();
        assert_eq!(cancel["ok"], true);

        let after: Value =
            serde_json::from_str(t.invoke("Progress", &[]).unwrap().as_str().unwrap()).unwrap();
        assert_eq!(after["cancelled"], true);
    }
}
