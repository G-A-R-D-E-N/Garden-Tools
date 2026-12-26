use std::sync::Mutex;

use radicle_ffi::mod_groups::{MOD_GROUP_CRC_ADD, MOD_GROUP_CRC_UPDATE};
use radicle_ffi::{EnvHandle, RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::settings::SettingsStore;
use crate::workspace_target::WorkspaceTarget;

const SETTINGS_KEY: &str = "modGroups";
const FAILED: &str = "ModGroupsFailed";

fn failed(error: impl std::fmt::Display) -> RpcError {
    RpcError::new(FAILED, error.to_string())
}

fn with_env<T>(
    ws: &WorkspaceTarget,
    f: impl FnOnce(&RadicleLibrary, &EnvHandle, &str) -> Result<T, RadicleError>,
) -> Result<T, RpcError> {
    let lib = ws.require_library()?;
    let guard = ws.runtime.env_state.read().expect("env_state lock poisoned");
    let env = guard.env.as_ref().ok_or_else(|| {
        RpcError::new("EnvironmentNotLoaded", "Load a Fallout 4 Data folder or MO2 profile before using ModGroups")
    })?;
    let profile = if guard.profile.is_empty() { "default" } else { guard.profile.as_str() };
    f(lib, env, profile).map_err(failed)
}

fn stored(ws: &WorkspaceTarget, profile: &str) -> String {
    let settings = ws.settings.read().expect("settings lock poisoned");
    let groups = settings.extra.get(SETTINGS_KEY).and_then(|all| all.get(profile));
    groups.map(Value::to_string).unwrap_or_default()
}

fn unreadable() -> RpcError {
    RpcError::new(
        "ModGroupsStoreUnreadable",
        "The ModGroups stored in settings.json are unreadable; fix or remove them before saving",
    )
}

// Constraint: Radicle reads an entry it cannot parse as no groups, so a save over it would drop them.
fn refuse_unreadable(kept: &str, parses: impl FnOnce(&str) -> bool) -> Result<(), RpcError> {
    if kept.is_empty() || (kept.starts_with('[') && parses(kept)) {
        return Ok(());
    }
    Err(unreadable())
}

fn check_store(lib: &RadicleLibrary, kept: &str) -> Result<(), RpcError> {
    refuse_unreadable(kept, |text| lib.mod_groups_stored_from_rows(text).is_ok())
}

// Constraint: anything but an array is refused, because Radicle reads empty or null as "store nothing".
fn rows_argument(value: Option<&Value>) -> Result<String, RpcError> {
    let rows = match value {
        Some(Value::String(text)) => serde_json::from_str::<Value>(text).unwrap_or_default(),
        other => other.cloned().unwrap_or_default(),
    };
    if !rows.is_array() {
        return Err(RpcError::new("InvalidModGroup", "ModGroups must be an array"));
    }
    Ok(rows.to_string())
}

fn has_items(stored: &str) -> bool {
    serde_json::from_str::<Vec<Value>>(stored)
        .is_ok_and(|groups| groups.iter().any(|group| group["items"].as_array().is_some_and(|items| !items.is_empty())))
}

fn refuse_clearing(kept: &str, next: &str, may_clear: bool) -> Result<(), RpcError> {
    if may_clear || !has_items(kept) || has_items(next) {
        return Ok(());
    }
    Err(RpcError::new("InvalidModGroup", "Refusing to remove every stored ModGroup; delete them in the editor"))
}

pub(crate) struct ModGroups {
    store: SettingsStore,
    load_error: Option<String>,
    writes: Mutex<()>,
}

impl ModGroups {
    pub(crate) fn new(store: SettingsStore, load_error: Option<String>) -> Self {
        Self { store, load_error, writes: Mutex::new(()) }
    }

    pub(crate) fn invoke(&self, ws: &WorkspaceTarget, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "GetModGroups" => self.describe(ws),
            "SetModGroups" => self.set(ws, args),
            "ImportModGroups" => self.import(ws, args),
            "UpdateModGroupCrcs" => self.update_crcs(ws, args),
            _ => return None,
        })
    }

    fn describe(&self, ws: &WorkspaceTarget) -> Result<Value, RpcError> {
        let (profile, text) = with_env(ws, |_, env, profile| {
            Ok((profile.to_string(), env.describe_mod_groups(&stored(ws, profile))?))
        })?;
        let mut reply: Value = serde_json::from_str(&text).map_err(failed)?;
        reply["profile"] = Value::String(profile);
        Ok(reply)
    }

    fn set(&self, ws: &WorkspaceTarget, args: &[Value]) -> Result<Value, RpcError> {
        let rows = rows_argument(args.first())?;
        let may_clear = args.get(1).and_then(Value::as_bool).unwrap_or(true);
        let _writes = self.writes.lock().expect("mod groups lock poisoned");
        let (profile, groups, kept) = with_env(ws, |lib, _, profile| {
            let kept = stored(ws, profile);
            let kept = check_store(lib, &kept).map(|()| kept);
            Ok((profile.to_string(), lib.mod_groups_stored_from_rows(&rows)?, kept))
        })?;
        refuse_clearing(&kept?, &groups, may_clear)?;
        self.save(ws, &profile, &groups)?;
        self.describe(ws)
    }

    fn import(&self, ws: &WorkspaceTarget, args: &[Value]) -> Result<Value, RpcError> {
        let (text, replace) = (string_arg(args, 0), bool_arg(args, 1));
        let _writes = self.writes.lock().expect("mod groups lock poisoned");
        let (profile, done) = with_env(ws, |lib, _, profile| {
            let kept = stored(ws, profile);
            let done = match check_store(lib, &kept) {
                Ok(()) => Ok(lib.mod_groups_import(text, replace, &kept)?),
                Err(error) => Err(error),
            };
            Ok((profile.to_string(), done))
        })?;
        let (groups, imported) = done?;
        self.save(ws, &profile, &groups)?;
        let mut reply = self.describe(ws)?;
        reply["imported"] = json!(imported);
        Ok(reply)
    }

    fn update_crcs(&self, ws: &WorkspaceTarget, args: &[Value]) -> Result<Value, RpcError> {
        let name = string_arg(args, 0);
        let flag = |index: usize| args.get(index).and_then(Value::as_bool).unwrap_or(true);
        let mut mode = 0;
        if flag(1) {
            mode |= MOD_GROUP_CRC_ADD;
        }
        if flag(2) {
            mode |= MOD_GROUP_CRC_UPDATE;
        }
        let _writes = self.writes.lock().expect("mod groups lock poisoned");
        let (profile, (groups, changed)) = with_env(ws, |_, env, profile| {
            Ok((profile.to_string(), env.update_mod_group_crcs(&stored(ws, profile), name, mode)?))
        })?;
        if changed != 0 {
            self.save(ws, &profile, &groups)?;
        }
        let mut reply = self.describe(ws)?;
        reply["changedGroups"] = json!(changed);
        Ok(reply)
    }

    fn save(&self, ws: &WorkspaceTarget, profile: &str, groups: &str) -> Result<(), RpcError> {
        if let Some(err) = &self.load_error {
            return Err(RpcError::new(
                "ModGroupsStoreUnavailable",
                format!("settings.json failed to parse at startup ({err}); fix it and restart before saving ModGroups"),
            ));
        }
        let groups: Value = serde_json::from_str(groups).map_err(failed)?;
        let mut current = ws.settings.write().expect("settings lock poisoned");
        let mut candidate = current.clone();
        let all = candidate.extra.entry(SETTINGS_KEY).or_insert_with(|| json!({}));
        if !all.is_object() {
            return Err(unreadable());
        }
        all[profile] = groups;
        self.store.save(&candidate).map_err(failed)?;
        *current = candidate;
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    #[test]
    fn set_refuses_arguments_that_would_wipe_the_groups() {
        for bad in [None, Some(json!(null)), Some(json!("")), Some(json!("null")), Some(json!({}))] {
            assert_eq!(rows_argument(bad.as_ref()).unwrap_err().kind, "InvalidModGroup", "{bad:?}");
        }
        assert_eq!(rows_argument(Some(&json!([]))).unwrap(), "[]");
        assert_eq!(rows_argument(Some(&json!("[]"))).unwrap(), "[]");
    }

    #[test]
    fn only_the_editor_may_remove_every_stored_group() {
        let custom = r#"[{"name":"a","enabled":true,"items":[{"file":"A.esp"}]}]"#;
        let disabled = r#"[{"name":"f","enabled":false,"items":[]}]"#;
        assert!(refuse_clearing(custom, "[]", true).is_ok());
        assert!(refuse_clearing(custom, custom, false).is_ok());
        for next in ["[]", disabled] {
            assert_eq!(refuse_clearing(custom, next, false).unwrap_err().kind, "InvalidModGroup", "{next}");
        }
    }

    #[test]
    fn a_store_without_group_items_may_be_emptied() {
        for kept in ["", "[]", r#"[{"name":"f","enabled":false,"items":[]}]"#] {
            assert!(refuse_clearing(kept, "[]", false).is_ok(), "{kept}");
        }
    }

    #[test]
    fn unreadable_stored_groups_are_never_replaced() {
        assert!(refuse_unreadable("", |_| false).is_ok());
        assert!(refuse_unreadable("[]", |_| true).is_ok());
        for (kept, parses) in [("{}", true), ("null", true), ("\"x\"", true), ("[1]", false)] {
            assert_eq!(refuse_unreadable(kept, |_| parses).unwrap_err().kind, "ModGroupsStoreUnreadable", "{kept}");
        }

        let dir = tempfile::tempdir().unwrap();
        let store = SettingsStore::new(dir.path().join("settings.json"));
        let mut settings = Settings::default();
        settings.extra.insert(SETTINGS_KEY.to_string(), json!(["hand edited"]));
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let groups = ModGroups::new(store.clone(), None);
        assert_eq!(groups.save(&ws, "A", "[]").unwrap_err().kind, "ModGroupsStoreUnreadable");
        assert!(!store.path().exists());
    }

    #[test]
    fn import_never_replaces_unreadable_stored_groups() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(std::path::Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.as_ref() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let plugin = dir.path().join("Patch.esp");
        lib.make_empty_plugin("Patch.esp").unwrap().write_file(&plugin).unwrap();
        let env = lib.load_env(&[&plugin]).unwrap();
        runtime.env_state.write().unwrap().env = Some(env);
        let mut settings = Settings::default();
        settings.extra.insert(SETTINGS_KEY.to_string(), json!({"default": {}}));
        let ws = WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(settings)));
        let store = SettingsStore::new(dir.path().join("settings.json"));
        let groups = ModGroups::new(store.clone(), None);
        let error = groups.import(&ws, &[json!(""), json!(false)]).unwrap_err();
        assert_eq!(error.kind, "ModGroupsStoreUnreadable");
        assert!(!store.path().exists());
    }

    #[test]
    fn save_is_per_profile_and_blocked_after_a_settings_parse_error() {
        let dir = tempfile::tempdir().unwrap();
        let store = SettingsStore::new(dir.path().join("settings.json"));
        let settings = Arc::new(RwLock::new(Settings::default()));
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), settings);

        let blocked = ModGroups::new(store.clone(), Some("bad json".into()));
        assert_eq!(blocked.save(&ws, "A", "[]").unwrap_err().kind, "ModGroupsStoreUnavailable");
        assert!(!store.path().exists());

        let groups = ModGroups::new(store.clone(), None);
        groups.save(&ws, "A", r#"[{"name":"a"}]"#).unwrap();
        groups.save(&ws, "B", "[]").unwrap();
        let saved = store.load().unwrap();
        assert_eq!(saved.extra[SETTINGS_KEY], json!({"A": [{"name": "a"}], "B": []}));
        assert_eq!(stored(&ws, "A"), r#"[{"name":"a"}]"#);
        assert_eq!(stored(&ws, "C"), "");
    }
}
