use std::sync::{Arc, Mutex, MutexGuard, RwLock};
use std::time::SystemTime;

use radicle_ffi::swf::{SwfHistory, SwfMovie, SwfPlanResult};
use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::dialogs::{dialog_result, no_dialogs, non_empty, FileDialogs};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

mod archives;
mod args;
mod dispatch;
mod edit_ops;
mod query;
mod roots;
mod save;
mod session;
#[cfg(test)]
mod tests;

#[derive(Debug)]
struct SwfError {
    message: String,
    status: Option<String>,
}

impl SwfError {
    fn text(message: impl Into<String>) -> Self {
        Self {
            message: message.into(),
            status: None,
        }
    }
}

impl From<RadicleError> for SwfError {
    fn from(err: RadicleError) -> Self {
        match err {
            RadicleError::Api { status, detail } => Self {
                message: detail,
                status: Some(format!("{status:?}")),
            },
            other => Self::text(other.to_string()),
        }
    }
}

type Out = Result<Value, SwfError>;

struct Document {
    history: SwfHistory,
    movie: SwfMovie,
    path: Option<String>,
    archived: bool,
    saved: Vec<u8>,
    disk: Option<(u64, SystemTime)>,
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum Step {
    Edit,
    Undo,
    Redo,
}

struct Call<'a> {
    target: &'a SwfTarget,
    lib: &'a RadicleLibrary,
    args: &'a [Value],
}

impl Call<'_> {
    fn text(&self, index: usize) -> &str {
        string_arg(self.args, index)
    }

    fn edited(
        &self,
        doc: &mut Document,
        result: Result<SwfPlanResult, RadicleError>,
    ) -> Out {
        self.target.edited(self.lib, doc, result)
    }
}

pub struct SwfTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    dialogs: Arc<dyn FileDialogs>,
    document: Mutex<Option<Document>>,
}

fn swf_json(value: Value) -> Value {
    Value::String(value.to_string())
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex
        .lock()
        .unwrap_or_else(|poisoned| poisoned.into_inner())
}

impl SwfTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            dialogs: no_dialogs(),
            document: Mutex::new(None),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    fn library(&self) -> Result<&RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; the SWF studio requires the Radicle C ABI",
            )
        })
    }

    fn settings_snapshot(&self) -> Settings {
        self.settings
            .read()
            .expect("settings lock poisoned")
            .clone()
    }

    fn reply(&self, lib: &RadicleLibrary, method: &str, args: &[Value]) -> Value {
        swf_json(match self.dispatch(lib, method, args) {
            Ok(value) => value,
            Err(err) => {
                let mut body = json!({ "error": err.message });
                if let Some(status) = err.status {
                    body["status"] = Value::String(status);
                }
                body
            }
        })
    }

    fn save_as(&self, args: &[Value]) -> Result<Value, RpcError> {
        let title = non_empty(string_arg(args, 0)).or(Some("Save the SWF movie"));
        let filter = non_empty(string_arg(args, 1))
            .or(Some("SWF movie (*.swf)|*.swf|All files|*.*"));
        let picked = match self.dialogs.pick_save(title, filter, None) {
            Ok(Some(path)) if !path.trim().is_empty() => path,
            Ok(_) => return Ok(swf_json(json!({ "saved": "" }))),
            Err(message) => return Err(RpcError::new("FileDialogUnavailable", message)),
        };
        Ok(self.reply(self.library()?, "SaveTo", &[Value::String(picked)]))
    }
}

impl RpcTarget for SwfTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        if method == "BrowseForFile" {
            let title = non_empty(string_arg(args, 0)).or(Some("Open SWF movie"));
            let filter = non_empty(string_arg(args, 1))
                .or(Some("SWF movie (*.swf)|*.swf|All files|*.*"));
            return dialog_result(self.dialogs.pick_file(title, filter, None));
        }
        if method == "SaveAs" {
            return self.save_as(args);
        }
        let Some(kinds) = args::expected_arguments(method) else {
            return Err(RpcError::unknown_method("swf", method));
        };
        if let Some(refusal) = args::argument_refusal(kinds, args) {
            return Ok(swf_json(json!({ "error": refusal })));
        }
        Ok(self.reply(self.library()?, method, args))
    }
}
