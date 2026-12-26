use radicle_ffi::element_ops::{ElementEdit, ElementOp};
use radicle_ffi::workspace::FormKeyRef;
use serde_json::{json, Value};

use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::workspace_records::{require, write_link, OpResult};
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

fn element_op_named(method: &str) -> Option<ElementOp> {
    Some(match method {
        "AddElement" => ElementOp::Add,
        "RemoveElement" => ElementOp::Remove,
        "MoveElement" => ElementOp::Move,
        "ClearElement" => ElementOp::Clear,
        "ResetElement" => ElementOp::Reset,
        "ChangeElementMember" => ElementOp::ChangeMember,
        _ => return None,
    })
}

pub(crate) fn element_failed(cause: impl std::fmt::Display) -> RpcError {
    RpcError::new("ElementMutationFailed", cause.to_string())
}

pub(crate) fn typed_refusal(reply: &Value) -> Option<RpcError> {
    let error = reply.get("error")?.as_object()?;
    let text = |key: &str| error.get(key).and_then(Value::as_str).unwrap_or_default().to_string();
    Some(RpcError::new(text("type"), text("message")))
}

/// Splits an edit reply into the classic message and whether the plugin changed.
pub(crate) fn edit_reply(text: &str) -> Result<(String, bool), RpcError> {
    let reply: Value = serde_json::from_str(text).map_err(element_failed)?;
    if let Some(refusal) = typed_refusal(&reply) {
        return Err(refusal);
    }
    match (reply["message"].as_str(), reply["changed"].as_bool()) {
        (Some(message), Some(changed)) => Ok((message.to_string(), changed)),
        _ => Err(element_failed("Radicle returned an unreadable element reply")),
    }
}

fn read_only_actions() -> Value {
    let actions = json!({
        "canAdd": false, "canRemove": false, "canCreate": false, "templates": [],
        "elementType": "", "canMoveUp": false, "canMoveDown": false, "canClear": false,
        "canReset": false, "canChangeMember": false, "count": 0,
    });
    Value::String(actions.to_string())
}

impl WorkspaceTarget {
    pub(crate) fn element_op(&self, method: &str, args: &[Value]) -> OpResult {
        if let Some(op) = element_op_named(method) {
            return Some(self.write_element(op, args));
        }
        Some(match method {
            "AddLinkedElement" => self.add_linked_element(args),
            "DescribeElement" => self.describe_element(args),
            "CopyElementToSelected" => self.copy_element_to_selected(args),
            "RemoveElementFromSelected" => self.remove_element_from_selected(args),
            _ => return None,
        })
    }

    fn describe_element(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let path = match self.resolve_plugin_path(plugin) {
            Ok(path) => path,
            Err(error) if error.kind == "PluginNotLoaded" => {
                let reply = json!({ "error": format!("Plugin is not loaded: {plugin}") });
                return Ok(Value::String(reply.to_string()));
            }
            Err(error) => return Err(error),
        };
        let writable = match self.preflight_plugin_change(&path, "ElementMutationFailed", false) {
            Ok(_) => true,
            // Constraint: a read-only plugin is answered without loading it a second time.
            Err(error) if error.kind == "PluginReadOnly" || error.kind == "HistoryUnavailable" => {
                return Ok(read_only_actions());
            }
            Err(error) => return Err(error),
        };
        // Constraint: a read must not cache a session.
        let text = self
            .source_snapshot(&path)?
            .describe_element(string_arg(args, 1), string_arg(args, 2), writable)
            .map_err(element_failed)?;
        let reply: Value = serde_json::from_str(&text).map_err(element_failed)?;
        match typed_refusal(&reply) {
            Some(refusal) => Err(refusal),
            None => Ok(Value::String(text)),
        }
    }

    fn write_element(&self, op: ElementOp, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim();
        let delta = match op {
            ElementOp::Move | ElementOp::ChangeMember => args.get(3).and_then(Value::as_i64).unwrap_or(0),
            _ => 0,
        };
        let path = self.resolve_plugin_path(plugin)?;
        let (lib, filename) = self.preflight_plugin_change(&path, "ElementMutationFailed", bool_arg(args, 4))?;
        let edit = ElementEdit {
            op,
            plugin_name: &filename,
            record: string_arg(args, 1),
            path: string_arg(args, 2),
            template: string_arg(args, 3),
            delta,
        };
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.ensure_session_open(&mut sessions, &path)?;
        let message = session.run_transactional_rpc(lib, |handle| {
            edit_reply(&handle.edit_element(&edit).map_err(element_failed)?)
        })?;
        Ok(Value::String(message))
    }

    // Args: plugin, record, element path, template, field path, index, target FormKey.
    fn add_linked_element(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin_arg = string_arg(args, 0).trim();
        let record = string_arg(args, 1).trim();
        let field_path = string_arg(args, 4).trim();
        require(field_path, "InvalidArgument", "Field path")?;
        let index = args
            .get(5)
            .and_then(Value::as_u64)
            .ok_or_else(|| RpcError::new("InvalidArgument", "A list index is required"))? as usize;
        let target = string_arg(args, 6);
        let (local_id, owner) = parse_form_key(record)?;
        let (_, target_owner) = parse_form_key(target)?;
        let filename = Self::plugin_filename(&self.resolve_plugin_path(plugin_arg)?);
        let edit = ElementEdit {
            op: ElementOp::Add,
            plugin_name: &filename,
            record,
            path: string_arg(args, 2),
            template: string_arg(args, 3),
            delta: 0,
        };
        let master = self.link_master(plugin_arg, &target_owner);
        let mut refusal: Option<RpcError> = None;
        self.edit_link(plugin_arg, "AddLinkedElementFailed", master.is_some(), |plugin, env| {
            let reply = plugin.edit_element(&edit).map_err(|e| e.to_string())?;
            match edit_reply(&reply) {
                Ok((_, true)) => {}
                // Constraint: without a new element the index would name an existing link.
                Ok((message, false)) => return Err(message),
                Err(error) => {
                    let message = error.message.clone();
                    refusal = Some(error);
                    return Err(message);
                }
            }
            write_link(plugin, env, master.as_deref(), |plugin| {
                let key = FormKeyRef { plugin: &owner, local_id };
                plugin.set_record_field(key, field_path, index, target)
            })
        })
        .map_err(|error| refusal.unwrap_or(error))
    }
}
