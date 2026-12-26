use std::path::Path;
use std::sync::{Arc, Mutex};

use radicle_ffi::destructible::DestructibleGroup;
use serde_json::{json, Value};

use crate::destructible_actions::{stage_values, ActionCtx, Handler, ACTIONS};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::workspace_session::normalize_session_key;
use crate::workspace_target::WorkspaceTarget;

const NO_PLUGIN: &str = "no plugin is open in the destructible group editor";
const LOCAL_ID_MAX: u32 = 0x00FF_FFFF;
const LOCAL_ID_MAX_DIGITS: usize = 8;

pub struct DestructibleTarget {
    workspace: Arc<WorkspaceTarget>,
    plugin_path: Mutex<String>,
}

struct RecordRef {
    hex: String,
    local_id: u32,
    owner: Option<String>,
}

fn error_only(message: impl Into<String>) -> Value {
    json!({ "error": message.into() })
}

fn plugin_name(path: &str) -> String {
    path.rsplit(['/', '\\']).next().unwrap_or(path).to_owned()
}

fn record_ref(args: &[Value]) -> Result<RecordRef, String> {
    let raw = string_arg(args, 0).trim();
    let (id, owner) = raw.split_once(':').unwrap_or((raw, ""));
    let id = id.trim().trim_start_matches("0x").trim_start_matches("0X");
    let local_id = u32::from_str_radix(id, 16)
        .ok()
        .filter(|v| !id.is_empty() && id.len() <= LOCAL_ID_MAX_DIGITS && *v <= LOCAL_ID_MAX)
        .ok_or_else(|| {
            if id.is_empty() {
                "A record form ID is required.".to_owned()
            } else {
                format!("Not a record form ID: {id}")
            }
        })?;
    Ok(RecordRef {
        hex: format!("{local_id:06X}"),
        local_id,
        owner: Some(owner.trim()).filter(|o| !o.is_empty()).map(str::to_owned),
    })
}

fn group_json(group: &DestructibleGroup) -> Value {
    let hex = |bytes: &[u8]| bytes.iter().map(|b| format!("{b:02X}")).collect::<String>();
    json!({
        "status": "Present",
        "error": null,
        "header": { "health": group.health, "stageCount": group.stage_count, "flags": group.flags },
        "resistances": group.resistances.iter()
            .map(|r| json!({ "damageType": r.damage_type, "value": r.value }))
            .collect::<Vec<_>>(),
        "stages": group.stages.iter().map(|members| json!({
            "members": members.iter()
                .map(|m| json!({ "signature": m.signature, "size": m.data.len(), "hex": hex(&m.data) }))
                .collect::<Vec<_>>(),
        })).collect::<Vec<_>>(),
    })
}

fn refusal_json(status: &str) -> Value {
    let text = match status {
        "HeaderMissing" => "The record has no DEST header, so it has no destructible group.",
        "Interleaved" => "A destructible stage member sits outside every DSTD..DSTF run, so the group cannot be read.",
        "Malformed" => "The DEST stage count and the DSTD runs disagree, so the group cannot be read.",
        _ => "The destructible group cannot be read.",
    };
    json!({ "status": status, "error": text, "header": null, "resistances": null, "stages": null })
}

type Method = fn(&DestructibleTarget, &[Value]) -> Result<Value, RpcError>;

const METHODS: [(&str, Method); 6] = [
    ("OpenGroupEditor", DestructibleTarget::open),
    ("CloseGroupEditor", DestructibleTarget::close),
    ("GroupState", DestructibleTarget::state),
    ("ReadGroup", DestructibleTarget::read),
    ("SaveGroup", DestructibleTarget::save),
    ("CreateGroupRecord", DestructibleTarget::create),
];

impl DestructibleTarget {
    pub fn new(workspace: Arc<WorkspaceTarget>) -> Self {
        Self {
            workspace,
            plugin_path: Mutex::new(String::new()),
        }
    }

    fn current(&self) -> String {
        self.plugin_path.lock().expect("destructible lock poisoned").clone()
    }

    fn status(&self, path: &str) -> Value {
        self.workspace
            .invoke("GetHistoryStatus", &[json!(path)])
            .unwrap_or(Value::Null)
    }

    fn require_open(&self) -> Result<(String, String), Value> {
        let path = self.current();
        if !path.is_empty() {
            let status = self.status(&path);
            if status["open"] == true {
                let plugin = status["name"].as_str().unwrap_or_default().to_owned();
                return Ok((path, plugin));
            }
        }
        Err(error_only(NO_PLUGIN))
    }

    // Constraint: runs before `with_session`, which holds env_state.
    fn refused_edit(&self, path: &str) -> Option<Value> {
        let checked = self.workspace.resolve_plugin_path(path).and_then(|path| {
            self.workspace.preflight_plugin_edit(&path, "DestructibleFailed").map(drop)
        });
        checked.err().map(|e| error_only(format!("{}: {}", e.kind, e.message)))
    }

    fn dirty(&self, path: &str) -> bool {
        self.status(path)["dirty"] == true
    }

    fn unsaved(&self, path: &str, action: &str) -> Value {
        json!({
            "error": format!("{} has unsaved edits; save them before {action}.", plugin_name(path)),
            "path": path, "plugin": plugin_name(path), "dirty": true,
        })
    }

    fn snapshot(&self, path: &str, plugin: &str, form_id: Value, group: Value, error: Value) -> Value {
        json!({
            "path": path, "plugin": plugin, "formId": form_id,
            "dirty": self.dirty(path), "error": error, "group": group,
        })
    }

    fn open(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = string_arg(args, 0).trim().to_owned();
        if path.is_empty() {
            return Ok(error_only("A plugin path is required."));
        }
        let current = self.current();
        let key = |p: &str| normalize_session_key(Path::new(p));
        if !current.is_empty() && key(&current) != key(&path) && self.dirty(&current) {
            return Ok(self.unsaved(&current, "opening another plugin"));
        }
        let status = self.workspace.invoke("OpenPlugin", &[json!(path)])?;
        *self.plugin_path.lock().expect("destructible lock poisoned") = path.clone();
        let plugin = status["name"].as_str().unwrap_or_default();
        Ok(self.snapshot(&path, plugin, Value::Null, Value::Null, Value::Null))
    }

    fn close(&self, _args: &[Value]) -> Result<Value, RpcError> {
        let current = self.current();
        if !current.is_empty() && self.dirty(&current) {
            return Ok(self.unsaved(&current, "closing it"));
        }
        self.plugin_path.lock().expect("destructible lock poisoned").clear();
        Ok(json!({ "plugin": "", "dirty": false, "error": null, "group": null }))
    }

    fn state(&self, _args: &[Value]) -> Result<Value, RpcError> {
        match self.require_open() {
            Ok((path, plugin)) => Ok(self.snapshot(&path, &plugin, Value::Null, Value::Null, Value::Null)),
            Err(error) => Ok(error),
        }
    }

    fn read(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, plugin) = match self.require_open() {
            Ok(open) => open,
            Err(error) => return Ok(error),
        };
        let record = match record_ref(args) {
            Ok(r) => r,
            Err(e) => return Ok(error_only(e)),
        };
        let owner = record.owner.unwrap_or(plugin);
        match self.read_group(&path, &owner, record.local_id) {
            Ok(group) => Ok(self.snapshot(&path, &owner, json!(record.hex), group, Value::Null)),
            Err(e) => Ok(error_only(e.message)),
        }
    }

    fn save(&self, _args: &[Value]) -> Result<Value, RpcError> {
        let (path, plugin) = match self.require_open() {
            Ok(open) => open,
            Err(error) => return Ok(error),
        };
        match self.workspace.invoke("SavePlugin", &[json!(path), json!(true), json!(false)]) {
            Ok(result) => Ok(json!({
                "saved": path, "reloaded": result["envRefreshed"].as_bool().unwrap_or(false),
                "envRefreshWarning": result["envRefreshWarning"].clone(), "path": path,
                "plugin": plugin, "dirty": self.dirty(&path),
            })),
            Err(e) => Ok(error_only(e.message)),
        }
    }

    fn read_group(&self, path: &str, owner: &str, local_id: u32) -> Result<Value, RpcError> {
        self.workspace.with_session(path, |_, _, session| {
            let fail = |e: radicle_ffi::RadicleError| RpcError::new("DestructibleReadFailed", e.to_string());
            let read = session.plugin.destructible_group_read(owner, local_id).map_err(fail)?;
            let Some(group) = read.group else {
                return Ok(refusal_json(read.status));
            };
            let mut reply = group_json(&group);
            for index in 0..group.stages.len() {
                reply["stages"][index]["values"] =
                    stage_values(&session.plugin, owner, local_id, index).map_err(fail)?;
            }
            Ok(reply)
        })
    }

    fn edit(&self, args: &[Value], handler: Handler) -> Result<Value, RpcError> {
        let (path, plugin) = match self.require_open() {
            Ok(open) => open,
            Err(error) => return Ok(error),
        };
        let record = match record_ref(args) {
            Ok(r) => r,
            Err(e) => return Ok(error_only(e)),
        };
        let owner = record.owner.unwrap_or(plugin);
        if let Some(refused) = self.refused_edit(&path) {
            return Ok(refused);
        }
        let status = self.workspace.with_session(&path, |lib, env, session| {
            let ctx = ActionCtx {
                owner: &owner,
                local_id: record.local_id,
                args,
                env,
            };
            handler(&ctx, lib, session)
        });
        let status = match status {
            Ok(status) => status,
            Err(e) => return Ok(error_only(e.message)),
        };
        let group = self.read_group(&path, &owner, record.local_id).unwrap_or(Value::Null);
        let error = (!matches!(status.as_str(), "Updated" | "Present" | "Unchanged")).then(|| status.clone());
        Ok(self.snapshot(&path, &owner, json!(record.hex), group, json!(error)))
    }

    fn create(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, _) = match self.require_open() {
            Ok(open) => open,
            Err(error) => return Ok(error),
        };
        let (signature, editor_id) = (string_arg(args, 0).to_owned(), string_arg(args, 1).to_owned());
        if let Some(refused) = self.refused_edit(&path) {
            return Ok(refused);
        }
        let created = self.workspace.with_session(&path, |lib, _, session| {
            session.run_transactional(lib, "DestructibleCreateFailed", |plugin| {
                let key = plugin.create_record(&signature, &editor_id).map_err(|e| e.to_string())?;
                Ok((key, true))
            })
        });
        let (owner, local_id) = match created {
            Ok(key) => (key.plugin, key.local_id),
            Err(e) => return Ok(error_only(e.message)),
        };
        let group = self.read_group(&path, &owner, local_id).unwrap_or(Value::Null);
        Ok(self.snapshot(&path, &owner, json!(format!("{local_id:06X}")), group, Value::Null))
    }
}

impl RpcTarget for DestructibleTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        if let Some((_, call)) = METHODS.iter().find(|(name, _)| *name == method) {
            return call(self, args);
        }
        match ACTIONS.iter().find(|(name, _)| *name == method) {
            Some((_, handler)) => self.edit(args, *handler),
            None => Err(RpcError::unknown_method("destructible", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::RwLock;

    const SAMPLE_ID: u32 = 4096;
    const SAMPLE_OWNER: &str = "Patch.esp";

    fn target() -> DestructibleTarget {
        let ws = Arc::new(WorkspaceTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        ));
        DestructibleTarget::new(ws)
    }

    fn target_in(settings: Settings) -> (DestructibleTarget, Arc<WorkspaceTarget>, RadicleRuntime) {
        let runtime = RadicleRuntime::from_discovery(None, None);
        let ws = Arc::new(WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(settings))));
        (DestructibleTarget::new(ws.clone()), ws, runtime)
    }

    fn sample_key() -> Value {
        json!(format!("{SAMPLE_ID:06X}"))
    }

    #[test]
    fn record_ref_parses_hex_and_rejects_bad_ids() {
        let r = record_ref(&[json!(format!("{SAMPLE_ID:#x}:{SAMPLE_OWNER}"))]).unwrap();
        assert_eq!((r.hex, r.local_id), (format!("{SAMPLE_ID:06X}"), SAMPLE_ID));
        assert!(record_ref(&[json!("")]).is_err());
        assert!(record_ref(&[json!(format!("{:08X}", LOCAL_ID_MAX + SAMPLE_ID))]).is_err());
        assert!(record_ref(&[json!("zz")]).is_err());
    }

    #[test]
    fn record_ref_keeps_the_owner_plugin() {
        let owned = record_ref(&[json!(format!("{SAMPLE_ID:06X}:{SAMPLE_OWNER}"))]).unwrap();
        assert_eq!(owned.owner.as_deref(), Some(SAMPLE_OWNER));
        assert_eq!(record_ref(&[sample_key()]).unwrap().owner, None);
    }

    #[test]
    fn calls_without_open_plugin_report_error_objects() {
        let t = target();
        for method in ["GroupState", "ReadGroup", "SaveGroup", "InsertGroupHeader", "CreateGroupRecord"] {
            assert_eq!(t.invoke(method, &[sample_key()]).unwrap()["error"], NO_PLUGIN);
        }
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn edits_track_the_workspace_session() {
        let dir = tempfile::tempdir().unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let (t, ws, runtime) = target_in(settings);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let file = dir.path().join(SAMPLE_OWNER);
        lib.make_empty_plugin(SAMPLE_OWNER).unwrap().write_file(&file).unwrap();
        let path = json!(file.to_string_lossy());
        let call = |method: &str, args: &[Value]| t.invoke(method, args).unwrap();

        assert_eq!(call("OpenGroupEditor", std::slice::from_ref(&path))["plugin"], SAMPLE_OWNER);
        let created = call("CreateGroupRecord", &[json!("ARMO"), json!("Sample")]);
        let id = created["formId"].clone();
        assert_eq!(call("InsertGroupHeader", std::slice::from_ref(&id))["error"], Value::Null);
        let header = [id.clone(), json!(SAMPLE_ID), json!(1)];
        let edited = call("SetGroupHeader", &header);
        assert_eq!(edited["plugin"], SAMPLE_OWNER);
        assert_eq!(edited["group"]["header"]["health"], SAMPLE_ID);
        assert_eq!(call("CloseGroupEditor", &[])["dirty"], true);
        assert_eq!(call("SaveGroup", &[])["dirty"], false);
        assert_eq!(call("SetGroupHeader", &header)["dirty"], false);
        ws.invoke("DiscardPlugin", std::slice::from_ref(&path)).unwrap();
        assert_eq!(call("GroupState", &[])["error"], NO_PLUGIN);
        assert_eq!(call("CloseGroupEditor", &[])["error"], Value::Null);
    }

    #[test]
    fn stage_values_come_back_with_the_group() {
        let dir = tempfile::tempdir().unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let (t, _, runtime) = target_in(settings);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let file = dir.path().join(SAMPLE_OWNER);
        lib.make_empty_plugin(SAMPLE_OWNER).unwrap().write_file(&file).unwrap();
        let call = |method: &str, args: &[Value]| t.invoke(method, args).unwrap();

        call("OpenGroupEditor", &[json!(file.to_string_lossy())]);
        let id = call("CreateGroupRecord", &[json!("ARMO"), json!("Sample")])["formId"].clone();
        call("InsertGroupHeader", std::slice::from_ref(&id));
        call("InsertGroupStage", &[id.clone(), json!(0)]);
        let edited = call("SetGroupStageValue", &[id.clone(), json!(0), json!("healthPercent"), json!("75")]);
        assert_eq!(edited["group"]["stages"][0]["values"]["healthPercent"], "75");
        assert_eq!(call("ReadGroup", &[id])["group"]["stages"][0]["values"]["healthPercent"], "75");
    }

    #[test]
    fn dispatch_tables_do_not_overlap() {
        for (name, _) in ACTIONS.iter() {
            assert!(METHODS.iter().all(|(m, _)| m != name), "{name} is in both tables");
        }
    }
}
