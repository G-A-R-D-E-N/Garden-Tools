use serde_json::{json, Value};

use crate::rpc::{string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::typed_records::{read, write};
use crate::workspace_target::WorkspaceTarget;

pub(crate) fn invoke(
    runtime: &RadicleRuntime,
    workspace: &WorkspaceTarget,
    method: &str,
    args: &[Value],
) -> Option<Result<Value, RpcError>> {
    let request = || json!({ "method": method, "args": args });
    Some(match method {
        "GetFormVisual" => read(runtime, workspace, "", request()),
        "GetMaterialSwap" => read(runtime, workspace, string_arg(args, 0), request()),
        "SetMaterialSwap" => write(runtime, workspace, string_arg(args, 0), &request().to_string()),
        "MergeInnr" | "ImportInnr" => match string_arg(args, 1) {
            "" => Err(RpcError::new("PatchPluginMissing", "Choose the patch plugin to write into.")),
            patch => write(runtime, workspace, patch, &request().to_string()),
        },
        _ => return None,
    })
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use super::*;
    use crate::settings::Settings;

    #[test]
    fn the_calls_are_routed_and_refuse_without_a_load_order_or_a_patch() {
        let runtime = RadicleRuntime::unavailable();
        let workspace = WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default())));
        let kind = |method: &str, args: &[Value]| {
            invoke(&runtime, &workspace, method, args).expect(method).unwrap_err().kind
        };
        for method in ["GetFormVisual", "GetMaterialSwap", "SetMaterialSwap"] {
            assert_eq!(kind(method, &[]), "PluginBackendUnavailable", "{method}");
        }
        for method in ["MergeInnr", "ImportInnr"] {
            assert_eq!(kind(method, &[]), "PatchPluginMissing", "{method}");
            assert_eq!(kind(method, &[json!("a"), json!("Patch.esp")]), "PluginBackendUnavailable", "{method}");
        }
        assert!(invoke(&runtime, &workspace, "ExportInnr", &[]).is_none());
    }
}
