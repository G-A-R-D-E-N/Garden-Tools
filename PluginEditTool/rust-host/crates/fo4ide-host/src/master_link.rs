use radicle_ffi::{EnvHandle, PluginHandle, RadicleError};
use serde_json::{json, Value};

/// The master is added only after a write is refused for it, so other writes leave the header alone.
pub(crate) fn write_link(
    plugin: &mut PluginHandle,
    env: Option<&EnvHandle>,
    master: Option<&str>,
    mut write: impl FnMut(&mut PluginHandle) -> Result<(), RadicleError>,
) -> Result<(), String> {
    let mut outcome = write(plugin);
    if let (Err(error), Some(name)) = (&outcome, master) {
        if error.to_string().contains("is not in the destination master table") {
            let env = env.ok_or_else(|| format!("Load order is not loaded, so master {name} cannot be added"))?;
            add_master(plugin, env, name).map_err(|error| match error {
                RadicleError::Refused { detail, .. } => detail,
                other => other.to_string(),
            })?;
            outcome = write(plugin);
        }
    }
    outcome.map_err(|e| e.to_string())
}

// Constraint: goes through the typed edit because only it has the environment that types owned COED entries.
pub(crate) fn add_master(plugin: &mut PluginHandle, env: &EnvHandle, name: &str) -> Result<(), RadicleError> {
    let failed = |detail| RadicleError::Refused { code: "AddMasterFailed", detail };
    let request = json!({ "method": "AddMaster", "args": [name] }).to_string();
    let reply = plugin.typed_edit_json(env, &request).map_err(|e| failed(e.to_string()))?;
    let reply: Value = serde_json::from_str(&reply).map_err(|e| failed(e.to_string()))?;
    let Some(message) = reply["error"]["message"].as_str() else { return Ok(()) };
    let code = if reply["error"]["code"] == "MasterOrder" { "MasterOrder" } else { "AddMasterFailed" };
    Err(RadicleError::Refused { code, detail: message.to_string() })
}
