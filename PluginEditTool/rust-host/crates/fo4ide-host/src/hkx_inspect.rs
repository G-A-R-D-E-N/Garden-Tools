use std::path::Path;

use radicle_ffi::RadicleError;
use serde_json::{json, Value};

use crate::hkx_target::{hkx_fail, limit_arg, HkxTarget, DEFAULT_LIMIT};
use crate::nif_io::radicle_json;
use crate::rpc::{string_arg, RpcError};

fn count_arg(args: &[Value], index: usize) -> usize {
    args.get(index).and_then(Value::as_u64).map_or(0, |n| n as usize)
}

fn with_path(reply: Result<String, RadicleError>, path: &Path) -> Result<Value, RpcError> {
    let mut value = radicle_json(reply, "HkxRead")?;
    value["path"] = json!(path.to_string_lossy());
    Ok(value)
}

impl HkxTarget {
    pub(crate) fn inspect_behavior(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let limit = limit_arg(args, 1, DEFAULT_LIMIT);
        let reply = self.lib()?.hkx_inspect_behavior(&bytes, limit).map_err(hkx_fail)?;
        serde_json::from_str(&reply).map_err(|e| RpcError::new("HkxFailed", e.to_string()))
    }

    pub(crate) fn inspect_objects(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let known = args.get(2).and_then(Value::as_bool).unwrap_or(false);
        let reply = self.lib()?.hkx_inspect_objects(&bytes, string_arg(args, 1), known, count_arg(args, 3));
        radicle_json(reply, "HkxRead")
    }

    pub(crate) fn inspect_object(&self, args: &[Value]) -> Result<Value, RpcError> {
        let object = args
            .get(1)
            .and_then(Value::as_u64)
            .ok_or_else(|| RpcError::new("InvalidObject", "object must be zero or more"))?;
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_inspect_object(&bytes, object as usize, count_arg(args, 2)), &path)
    }

    pub(crate) fn object_tree(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_object_tree(&bytes, count_arg(args, 1), count_arg(args, 2)), &path)
    }

    pub(crate) fn packfile_diagnostics(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_packfile_diagnostics(&bytes), &path)
    }

    pub(crate) fn repack_check(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_repack_check(&bytes), &path)
    }

    pub(crate) fn symbol_usage(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes) = self.guard.read_input(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_symbol_usage(&bytes, count_arg(args, 1)), &path)
    }

    pub(crate) fn search_hkx(&self, args: &[Value]) -> Result<Value, RpcError> {
        let target = self.guard.validate_read_path(string_arg(args, 0))?;
        with_path(self.lib()?.hkx_search(&target, string_arg(args, 1), count_arg(args, 2)), &target)
    }

    pub(crate) fn audit_channels(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, skeleton) = self.guard.read_input(string_arg(args, 0))?;
        let animations = self.guard.validate_read_path(string_arg(args, 1))?;
        with_path(self.lib()?.hkx_audit_channels(&skeleton, &animations, count_arg(args, 2)), &animations)
    }
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use serde_json::json;
    use tempfile::tempdir;

    use crate::hkx_target::HkxTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
    use crate::settings::Settings;

    #[test]
    fn inspection_calls_are_routed_and_read_guarded() {
        let (allowed, outside) = (tempdir().unwrap(), tempdir().unwrap());
        let stray = outside.path().join("stray.hkx");
        std::fs::write(&stray, b"x").unwrap();
        let inside = allowed.path().join("inside.hkx");
        std::fs::write(&inside, b"x").unwrap();
        let mut settings = Settings::default();
        settings.data_folder = allowed.path().to_string_lossy().into_owned();
        let runtime = RadicleRuntime {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
        };
        let target = HkxTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let stray = json!(stray.to_string_lossy());
        let inside = json!(inside.to_string_lossy());

        for method in
            ["InspectObjects", "InspectObject", "ObjectTree", "PackfileDiagnostics", "RepackCheck", "SearchHkx", "SymbolUsage", "AuditChannels"]
        {
            let err = target.invoke(method, &[stray.clone(), json!(0)]).unwrap_err();
            assert_eq!(err.kind, "PathOutsideAllowedRoots", "{method}");
        }
        let err = target.invoke("AuditChannels", &[inside.clone(), stray]).unwrap_err();
        assert_eq!(err.kind, "PathOutsideAllowedRoots");
        let err = target.invoke("InspectObject", &[inside, json!(-1)]).unwrap_err();
        assert_eq!(err.kind, "InvalidObject");
    }
}
