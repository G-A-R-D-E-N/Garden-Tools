mod api;
mod convert;
mod edits;
mod gate;
mod ops;
mod run;
mod runs;
mod sandbox;
mod state;
#[cfg(test)]
mod tests;

use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::Arc;

use serde_json::Value;

use crate::rpc::{RpcDispatcher, RpcTarget};

use state::HostCall;

pub(crate) use runs::ScriptRuns;

/// Scripts reach the editor through the same targets the UI calls, so their checks still apply.
pub(crate) fn dispatcher_host(dispatcher: &RpcDispatcher) -> HostCall {
    let targets: Vec<(&'static str, Arc<dyn RpcTarget>)> = ["backend", "records"]
        .into_iter()
        .filter_map(|name| Some((name, dispatcher.target(name)?)))
        .collect();
    Arc::new(move |target: &str, method: &str, args: &[Value]| -> Result<Value, String> {
        let (_, found) = targets
            .iter()
            .find(|(name, _)| *name == target)
            .ok_or_else(|| format!("host target is not available: {target}"))?;
        catch_unwind(AssertUnwindSafe(|| found.invoke(method, args)))
            .map_err(|_| format!("{target}.{method} stopped unexpectedly"))?
            .map_err(|e| format!("{}: {}", e.kind, e.message))
    })
}
