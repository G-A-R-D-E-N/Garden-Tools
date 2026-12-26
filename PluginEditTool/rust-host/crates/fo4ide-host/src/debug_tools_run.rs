//! Debug tools: one tool run on the worker thread.

use std::collections::BTreeMap;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex, MutexGuard};

use serde_json::{json, Value};

use crate::debug_tools_env::DebugEnv;
use crate::debug_tools_table::{How, Tool};
use crate::rpc::RpcDispatcher;

#[derive(Default)]
pub(crate) struct Run {
    pub active: bool,
    pub cancelled: bool,
    pub run_id: u64,
    pub tool_id: String,
    pub done: u64,
    pub total: u64,
    pub text: String,
    pub results: Vec<Value>,
    pub finished_at: String,
}

#[derive(Default)]
pub(crate) struct Shared {
    run: Mutex<Run>,
    pub cancel: AtomicBool,
}

impl Shared {
    pub fn run(&self) -> MutexGuard<'_, Run> {
        self.run.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    pub fn cancelled(&self) -> bool {
        self.cancel.load(Ordering::SeqCst)
    }
}

pub(crate) struct Job {
    pub env: Arc<DebugEnv>,
    pub dispatcher: RpcDispatcher,
    pub shared: Arc<Shared>,
    pub params: BTreeMap<String, String>,
    pub scratch: Option<PathBuf>,
}

/// A result row; a row that ran nothing carries no evidence.
pub(crate) fn row(id: &str, title: &str, status: &str, detail: &str) -> Value {
    json!({
        "id": id, "title": title, "status": status, "evidence": [], "left": null, "right": null,
        "diffs": [], "detail": detail, "durationMs": 0, "outputs": [],
    })
}

fn context_row(job: &Job, tool: &Tool) -> Value {
    let context = job.env.context();
    let data_dir = context["dataDir"].as_str().unwrap_or_default();
    let build = context["gameBuild"].as_str().unwrap_or_default();
    let mut result = row(tool.id, tool.title, "skip", "No Fallout 4 Data folder is configured or found.");
    result["left"] = json!({ "label": "Fallout 4 Data folder", "source": "settings or MO2 profile", "value": data_dir });
    result["right"] = json!({
        "label": "game build", "source": "Fallout4.exe file version",
        "value": if build.is_empty() { "not readable" } else { build },
    });
    if data_dir.is_empty() || !Path::new(data_dir).is_dir() {
        return result;
    }
    let text = |key: &str| context["versions"][key].as_str().unwrap_or_default().to_string();
    result["status"] = json!("pass");
    result["evidence"] = json!([if build.is_empty() { "structural" } else { "real-game-data" }]);
    result["detail"] = json!(format!(
        "FO4IDE {} ({}), Radicle ABI {}, {} plugin(s) in the load order.",
        text("fo4ide"),
        text("commit"),
        text("radicleAbi"),
        context["loadOrder"].as_array().map_or(0, Vec::len),
    ));
    result
}

pub(crate) fn execute(job: &Job, tool: &Tool) -> Result<Vec<Value>, String> {
    match tool.how {
        How::Context => Ok(vec![context_row(job, tool)]),
        How::Host => crate::debug_tools_host::run(job, tool).map(|row| vec![row]),
        How::Asset => crate::debug_tools_host::asset(job, tool).map(|row| vec![row]),
        How::Plugin => crate::debug_tools_host::plugin(job, tool).map(|row| vec![row]),
        How::Environment => crate::debug_tools_host::environment(job, tool).map(|row| vec![row]),
    }
}
