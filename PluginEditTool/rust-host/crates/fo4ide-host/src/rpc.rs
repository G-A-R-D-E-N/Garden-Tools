
use std::collections::BTreeMap;
use std::sync::{Arc, RwLock};

use serde::{Deserialize, Serialize};
use serde_json::Value;

#[derive(Debug, Clone, Deserialize, Serialize)]
pub struct RpcRequest {
    pub target: String,
    pub method: String,
    #[serde(default)]
    pub args: Vec<Value>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RpcError {
    pub kind: String,
    pub message: String,
}

impl RpcError {
    pub fn new(kind: impl Into<String>, message: impl Into<String>) -> Self {
        Self {
            kind: kind.into(),
            message: message.into(),
        }
    }

    pub fn unknown_method(target: &str, method: &str) -> Self {
        Self::new(
            "UnknownMethod",
            format!("Unknown {target} RPC method: {method}"),
        )
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(untagged)]
pub enum RpcResponse {
    Ok { ok: bool, value: Value },
    Err { ok: bool, error: String, r#type: String },
}

impl RpcResponse {
    pub fn ok(value: Value) -> Self {
        Self::Ok { ok: true, value }
    }

    pub fn err(kind: impl Into<String>, message: impl Into<String>) -> Self {
        Self::Err {
            ok: false,
            error: message.into(),
            r#type: kind.into(),
        }
    }

    pub fn is_ok(&self) -> bool {
        matches!(self, Self::Ok { ok: true, .. })
    }
}

pub trait RpcTarget: Send + Sync {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError>;
}

#[derive(Clone, Default)]
pub struct RpcDispatcher {
    targets: Arc<RwLock<BTreeMap<String, Arc<dyn RpcTarget>>>>,
}

impl RpcDispatcher {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn register_target(
        &self,
        name: impl Into<String>,
        target: Arc<dyn RpcTarget>,
    ) -> Result<(), RpcError> {
        let name = name.into();
        if name.is_empty() {
            return Err(RpcError::new("InvalidTarget", "RPC target name is empty"));
        }
        let mut guard = self.targets.write().expect("rpc targets lock poisoned");
        if guard.contains_key(&name) {
            return Err(RpcError::new(
                "DuplicateTarget",
                format!("RPC target is already registered: {name}"),
            ));
        }
        guard.insert(name, target);
        Ok(())
    }

    pub(crate) fn target(&self, name: &str) -> Option<Arc<dyn RpcTarget>> {
        let guard = self.targets.read().expect("rpc targets lock poisoned");
        guard.get(name).cloned()
    }

    pub fn target_names(&self) -> Vec<String> {
        let guard = self.targets.read().expect("rpc targets lock poisoned");
        guard.keys().cloned().collect()
    }

    pub fn invoke(&self, target_name: &str, method: &str, args: &[Value]) -> RpcResponse {
        let target = {
            let guard = self.targets.read().expect("rpc targets lock poisoned");
            guard.get(target_name).cloned()
        };
        let Some(target) = target else {
            return RpcResponse::err("UnknownTarget", format!("Unknown RPC target: {target_name}"));
        };
        match target.invoke(method, args) {
            Ok(value) => RpcResponse::ok(value),
            Err(err) => RpcResponse::err(err.kind, err.message),
        }
    }

    pub fn invoke_json(&self, raw: &Value) -> RpcResponse {
        let Some(obj) = raw.as_object() else {
            return RpcResponse::err("InvalidRequest", "RPC request must be an object");
        };
        let target = obj.get("target").and_then(Value::as_str).unwrap_or("");
        let method = obj.get("method").and_then(Value::as_str).unwrap_or("");
        if target.is_empty() || method.is_empty() {
            return RpcResponse::err("InvalidRequest", "RPC target and method are required");
        }
        let args = match obj.get("args") {
            None => Vec::new(),
            Some(Value::Array(items)) => items.clone(),
            Some(_) => return RpcResponse::err("InvalidRequest", "RPC args must be an array"),
        };
        self.invoke(target, method, &args)
    }
}

pub fn string_arg(args: &[Value], index: usize) -> &str {
    args.get(index).and_then(Value::as_str).unwrap_or("")
}

pub fn bool_arg(args: &[Value], index: usize) -> bool {
    args.get(index).and_then(Value::as_bool).unwrap_or(false)
}
