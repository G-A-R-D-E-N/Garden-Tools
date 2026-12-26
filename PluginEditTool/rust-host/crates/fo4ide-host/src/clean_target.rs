use std::path::Path;

use radicle_ffi::maintenance::UndeleteCounts;
use radicle_ffi::{EnvHandle, PluginHandle};
use serde_json::{json, Value};

use crate::record_index::FileStamp;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::runtime::LoadedEnvironmentState;
use crate::workspace_plugin_ops::string_list_arg;
use crate::workspace_target::WorkspaceTarget;

const PREVIEW_ROWS: usize = 50;

#[derive(Clone, Copy)]
struct Passes {
    udr: bool,
    itm: bool,
    apply: bool,
    skip_navmeshes: bool,
}

#[derive(Default)]
struct Cleaned {
    plugin: String,
    udr: UndeleteCounts,
    identical: Vec<String>,
    itm_skipped: bool,
}

impl WorkspaceTarget {
    pub(crate) fn clean_plugin(&self, args: &[Value]) -> Result<Value, RpcError> {
        let apply = args.get(1).and_then(Value::as_bool).unwrap_or(true);
        let passes = Passes { udr: true, itm: false, apply, skip_navmeshes: false };
        let done = self.clean(string_arg(args, 0), passes, &[])?;
        Ok(Value::String(udr_message(&done, passes.apply)))
    }

    pub(crate) fn remove_identical_to_master(&self, args: &[Value]) -> Result<Value, RpcError> {
        let apply = bool_arg(args, 1);
        if args.get(2).and_then(Value::as_u64).is_some_and(|limit| limit > 0) {
            return Err(RpcError::new("InvalidArgument", "A removal limit is not supported; leave it at 0"));
        }
        let passes = Passes { udr: false, itm: true, apply, skip_navmeshes: false };
        let done = self.clean(string_arg(args, 0), passes, &[])?;
        Ok(Value::String(itm_message(&done, passes.apply)))
    }

    pub(crate) fn clean_plugins_batch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut names = string_list_arg(args, 0);
        let mut seen = std::collections::HashSet::new();
        names.retain(|name| seen.insert(name.to_ascii_lowercase()));
        if names.is_empty() {
            return Err(RpcError::new("PluginsMissing", "CleanPluginsBatch requires plugin names"));
        }
        let passes = Passes {
            itm: bool_arg(args, 1),
            udr: bool_arg(args, 2),
            apply: bool_arg(args, 3),
            skip_navmeshes: true,
        };
        if !passes.itm && !passes.udr {
            return Err(RpcError::new("NothingToClean", "Choose ITM removal, UDR cleaning or both"));
        }
        let mut cleaned: Vec<String> = Vec::new();
        let mut results = Vec::new();
        for name in &names {
            let was_dirty = self.dirty_plugins();
            let result = self.clean(name, passes, &cleaned);
            if let Ok(done) = &result {
                if !was_dirty.iter().any(|dirty| dirty.eq_ignore_ascii_case(&done.plugin)) {
                    cleaned.push(done.plugin.clone());
                }
            }
            results.push(batch_row(name, result, passes.apply));
        }
        Ok(json!({ "Applied": passes.apply, "Results": results }))
    }

    fn dirty_plugins(&self) -> Vec<String> {
        self.sessions
            .lock()
            .expect("workspace sessions lock poisoned")
            .values()
            .filter(|session| session.dirty_tracker.is_dirty())
            .map(|session| Self::plugin_filename(&session.canonical_path))
            .collect()
    }

    // Constraint: `batch_cleaned` holds plugins only this batch dirtied; the load order still has their disk copy.
    fn clean(&self, name: &str, passes: Passes, batch_cleaned: &[String]) -> Result<Cleaned, RpcError> {
        let path = self.resolve_plugin_path(name)?;
        let filename = Self::plugin_filename(&path);
        // A dry run works on a throwaway copy: no session, history or staged change.
        self.preflight_plugin_change(&path, "CleanPluginFailed", !passes.apply)?;
        let copy = if passes.apply { None } else { Some(self.read_source_plugin(name)?) };
        let data_dirs = self.game_data_dirs();
        // Constraint: env_state is locked before sessions, never after.
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let mut dirty = self.dirty_plugins();
        dirty.retain(|name| !batch_cleaned.iter().any(|done| done.eq_ignore_ascii_case(name)));
        let run = |plugin: &mut PluginHandle| -> Result<(Cleaned, bool), String> {
            if passes.apply {
                check_earlier(&guard, &filename, &dirty)?;
            }
            let mut done = Cleaned { plugin: filename, ..Cleaned::default() };
            if passes.udr {
                let env = master_env(&guard, plugin, &dirty)?;
                done.udr = plugin
                    .undelete_deleted_references(env, passes.skip_navmeshes)
                    .map_err(|e| e.to_string())?;
            }
            // With UDR also asked for, a localized plugin skips only ITM; alone, Radicle's refusal is the answer.
            done.itm_skipped = passes.itm && passes.udr && plugin.is_localized().map_err(|e| e.to_string())?;
            if passes.itm && !done.itm_skipped {
                let env = master_env(&guard, plugin, &dirty)?;
                done.identical = plugin
                    .remove_identical_to_master(env)
                    .map_err(|e| e.to_string())?;
            }
            let changed = done.udr.undeleted > 0 || !done.identical.is_empty();
            Ok((done, changed))
        };
        match copy {
            Some(mut copy) => run(&mut copy)
                .map(|(done, _)| done)
                .map_err(|e| RpcError::new("CleanPluginFailed", e)),
            None => self.edit_plugin_at_in(&data_dirs, &path, "CleanPluginFailed", run).map(|(done, _)| done),
        }
    }
}

// Constraint: the load order holds the masters as read at load time, so a changed or unsaved master is refused.
fn master_env<'a>(
    state: &'a LoadedEnvironmentState,
    plugin: &PluginHandle,
    dirty: &[String],
) -> Result<&'a EnvHandle, String> {
    let env = state.env.as_ref().ok_or("Load a game or plugins first.")?;
    check_masters(state, &plugin.masters().map_err(|e| e.to_string())?, dirty)?;
    Ok(env)
}

// Constraint: the passes read every earlier plugin's records, not only the masters'.
fn check_earlier(state: &LoadedEnvironmentState, target: &str, dirty: &[String]) -> Result<(), String> {
    for (index, info) in state.plugins.iter().enumerate() {
        if info.filename.eq_ignore_ascii_case(target) {
            break;
        }
        check_saved(&info.filename, dirty)?;
        check_unchanged(state, index)?;
    }
    Ok(())
}

fn check_saved(name: &str, dirty: &[String]) -> Result<(), String> {
    if dirty.iter().any(|changed| changed.eq_ignore_ascii_case(name)) {
        return Err(format!("Save or discard the changes to {name} first"));
    }
    Ok(())
}

fn check_unchanged(state: &LoadedEnvironmentState, index: usize) -> Result<(), String> {
    let info = &state.plugins[index];
    let now = FileStamp::capture(Path::new(&info.path));
    if state.plugin_stamps.get(index).and_then(Option::as_ref) != Some(&now) {
        return Err(format!("{} changed on disk since it was loaded; reload the load order first", info.filename));
    }
    Ok(())
}

fn check_masters(state: &LoadedEnvironmentState, masters: &[String], dirty: &[String]) -> Result<(), String> {
    for master in masters {
        check_saved(master, dirty)?;
        let index = state
            .plugins
            .iter()
            .position(|info| info.filename.eq_ignore_ascii_case(master))
            .ok_or_else(|| format!("Master {master} is not loaded"))?;
        check_unchanged(state, index)?;
    }
    Ok(())
}

/// Every deleted record the pass refused or left, so nothing stays deleted silently.
fn udr_notes(counts: &UndeleteCounts) -> String {
    [
        (counts.injected, "refused", "injected"),
        (counts.incomplete, "refused", "incomplete"),
        (counts.undecodable, "skipped", "undecodable"),
        (counts.non_reference, "left", "deleted non-reference"),
    ]
    .iter()
    .filter(|(count, ..)| *count > 0)
    .map(|(count, verb, kind)| format!(", {verb} {count} {kind} record(s)"))
    .collect()
}

fn udr_message(done: &Cleaned, apply: bool) -> String {
    let (plugin, count, notes) = (&done.plugin, done.udr.undeleted, udr_notes(&done.udr));
    if apply {
        return format!("Cleaned {plugin}: undeleted + disabled {count} record(s){notes}.");
    }
    format!("DRY RUN: would undelete + disable {count} record(s) in {plugin}{notes}.")
}

fn itm_message(done: &Cleaned, apply: bool) -> String {
    let (plugin, count) = (&done.plugin, done.identical.len());
    if count == 0 {
        return format!("No identical-to-master records in {plugin}.");
    }
    if apply {
        return format!("Removed {count} identical-to-master record(s) from {plugin}.");
    }
    let mut preview = format!("DRY RUN: {count} identical-to-master record(s) in {plugin}.");
    for row in done.identical.iter().take(PREVIEW_ROWS) {
        let mut parts = row.split('\t');
        let (key, signature, previous) = (
            parts.next().unwrap_or_default(),
            parts.next().unwrap_or_default(),
            parts.next().unwrap_or_default(),
        );
        preview.push_str(&format!("\n  {signature} {key} -- identical to {previous}"));
    }
    if count > PREVIEW_ROWS {
        preview.push_str(&format!("\n  ... and {} more", count - PREVIEW_ROWS));
    }
    preview
}

fn batch_message(done: &Cleaned, verb: &str) -> String {
    let (itm, udr) = (done.identical.len(), done.udr.undeleted);
    let skipped = if done.itm_skipped {
        " ITM skipped: the plugin is localized."
    } else {
        ""
    };
    let notes = udr_notes(&done.udr);
    let udr = match done.udr.navmeshes {
        // The batch skips UDR for a plugin with deleted navmeshes; the other counts still stand.
        navmeshes if navmeshes > 0 => {
            format!("UDR skipped: {navmeshes} deleted navmesh(es) need manual cleaning in the Creation Kit{notes}")
        }
        _ => format!("undelete {udr}{notes}"),
    };
    format!("{verb} {itm} identical-to-master, {udr}.{skipped}")
}

fn batch_row(name: &str, result: Result<Cleaned, RpcError>, apply: bool) -> Value {
    match result {
        Ok(done) => {
            let (itm, udr) = (done.identical.len(), done.udr.undeleted);
            let verb = if apply { "Removed" } else { "Would remove" };
            json!({
                "Plugin": done.plugin,
                "Status": if apply { "applied" } else { "preview" },
                "Message": batch_message(&done, verb),
                "Itm": itm,
                "Udr": udr,
                "DeletedNavmeshes": done.udr.navmeshes,
                "Pending": apply && itm + udr > 0,
            })
        }
        Err(err) => json!({
            "Plugin": name,
            "Status": if err.kind == "PluginReadOnly" { "refused" } else { "failed" },
            "Message": err.message,
        }),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use std::sync::{Arc, RwLock};

    #[test]
    fn an_unsaved_changed_or_unloaded_master_is_refused() {
        let dir = tempfile::tempdir().unwrap();
        let base = dir.path().join("Base.esm");
        std::fs::write(&base, b"x").unwrap();
        let state = LoadedEnvironmentState {
            plugins: vec![radicle_ffi::EnvPluginInfo {
                filename: "Base.esm".to_string(),
                path: base.to_string_lossy().into_owned(),
                kind: radicle_ffi::RadiclePluginKind::Full,
                master_flag: true,
                localized: false,
                master_count: 0,
                unresolved_master_count: 0,
            }],
            plugin_stamps: vec![Some(FileStamp::capture(&base))],
            ..Default::default()
        };
        let check = |master: &str, dirty: &[String]| check_masters(&state, &[master.to_string()], dirty);

        assert_eq!(check("base.esm", &[]), Ok(()));
        assert!(check("Base.esm", &["BASE.esm".to_string()]).unwrap_err().starts_with("Save or discard"));
        assert!(check("Other.esm", &[]).unwrap_err().ends_with("is not loaded"));
        assert_eq!(check_earlier(&state, "Patch.esp", &[]), Ok(()));
        let unsaved = check_earlier(&state, "Patch.esp", &["base.esm".to_string()]);
        assert!(unsaved.unwrap_err().starts_with("Save or discard"));
        std::fs::write(&base, b"changed").unwrap();
        assert!(check("Base.esm", &[]).unwrap_err().contains("changed on disk"));
        assert!(check_earlier(&state, "Patch.esp", &[]).unwrap_err().starts_with("Base.esm changed"));
        assert_eq!(check_earlier(&state, "base.esm", &[]), Ok(()));
    }

    #[test]
    fn cleaning_stages_one_undoable_edit_and_refuses_unsafe_plugins() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = crate::runtime::RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.clone() else {
            return;
        };
        let env_state = runtime.env_state.clone();
        let root = tempfile::tempdir().unwrap();
        let data = root.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        let mut cfg = crate::settings::Settings::default();
        cfg.data_folder = data.to_string_lossy().into_owned();
        let output = root.path().join("Output");
        std::fs::create_dir_all(&output).unwrap();
        cfg.output_folder = output.to_string_lossy().into_owned();
        let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
        let call = |method: &str, args: &[Value]| target.invoke(method, args);
        let paths = ["Base.esm", "Patch.esp", "Second.esp"].map(|name| output.join(name));
        let [base, patch, second] = [0, 1, 2].map(|index| json!(paths[index].to_string_lossy()));
        for plugin in [&base, &patch, &second] {
            call("CreateEmptyPlugin", &[plugin.clone()]).unwrap();
        }
        let made = call("CreateRecord", &[base.clone(), json!("KYWD"), json!("CleanTest")]).unwrap();
        call("SavePlugin", &[base.clone()]).unwrap();
        call("CopyAsOverride", &[base.clone(), made["formKey"].clone(), patch.clone()]).unwrap();
        call("SavePlugin", &[patch.clone()]).unwrap();
        call("CopyAsOverride", &[base.clone(), made["formKey"].clone(), second.clone()]).unwrap();
        call("SavePlugin", &[second.clone()]).unwrap();
        {
            let env = lib.load_env(&paths).unwrap();
            let mut state = env_state.write().unwrap();
            state.plugins = env.all_plugins().unwrap();
            state.plugin_stamps = paths.iter().map(|path| Some(FileStamp::capture(path))).collect();
            state.env = Some(env);
        }

        let history = || call("GetHistoryStatus", &[patch.clone()]).unwrap();
        let remove = |apply: bool| call("RemoveIdenticalToMaster", &[patch.clone(), json!(apply)]);
        let found_one = || remove(false).unwrap().as_str().unwrap().starts_with("DRY RUN: 1 ");
        let before = history();
        let on_disk = std::fs::read(&paths[1]).unwrap();
        assert!(found_one());
        let udr = call("CleanPlugin", &[patch.clone(), json!(false)]).unwrap();
        assert!(udr.as_str().unwrap().starts_with("DRY RUN: would undelete + disable 0 "));
        assert_eq!(history(), before);
        remove(true).unwrap();
        assert_eq!(history()["undoCount"], before["undoCount"].as_u64().unwrap() + 1);
        assert_eq!(history()["dirty"], true);
        assert_eq!(std::fs::read(&paths[1]).unwrap(), on_disk);
        call("Undo", &[patch.clone()]).unwrap();
        assert!(found_one());

        let batch = call("CleanPluginsBatch", &[json!([patch, second]), json!(true), json!(false), json!(true)]).unwrap();
        assert_eq!(batch["Results"][0]["Status"], "applied", "{batch}");
        assert_eq!(batch["Results"][1]["Status"], "applied", "{batch}");
        call("Undo", &[patch.clone()]).unwrap();

        call("CreateRecord", &[base.clone(), json!("KYWD"), json!("Unsaved")]).unwrap();
        assert!(remove(true).unwrap_err().message.contains("Save or discard"));
        call("SavePlugin", &[base.clone()]).unwrap();
        let mut bytes = std::fs::read(&paths[0]).unwrap();
        bytes.push(0);
        std::fs::write(&paths[0], bytes).unwrap();
        assert!(remove(true).unwrap_err().message.contains("changed on disk"));

        let official = data.join("Fallout4.esm");
        std::fs::write(&official, b"x").unwrap();
        for method in ["CleanPlugin", "RemoveIdenticalToMaster"] {
            let args = [json!(official.to_string_lossy()), json!(false)];
            assert_eq!(call(method, &args).unwrap_err().kind, "PluginReadOnly", "{method}");
        }
    }

    #[test]
    fn an_empty_batch_selection_is_refused_and_a_navmesh_skip_says_why() {
        let runtime = crate::runtime::RadicleRuntime {
            library: None,
            load_error: None,
            env_state: Default::default(),
        };
        let target = WorkspaceTarget::new(runtime, Default::default());
        let kind = |args: Value| target.clean_plugins_batch(args.as_array().unwrap()).unwrap_err().kind;
        assert_eq!(kind(json!([[], true, true, false])), "PluginsMissing");
        assert_eq!(kind(json!([["Patch.esp"], false, false, false])), "NothingToClean");

        let done = Cleaned {
            udr: UndeleteCounts { navmeshes: 2, ..UndeleteCounts::default() },
            ..Cleaned::default()
        };
        assert_eq!(
            batch_message(&done, "Would remove"),
            "Would remove 0 identical-to-master, UDR skipped: 2 deleted navmesh(es) need manual cleaning in the Creation Kit."
        );
    }

    #[test]
    fn a_batch_reports_each_plugin_once_whatever_its_case() {
        let target = WorkspaceTarget::new(crate::runtime::RadicleRuntime::without_library(), Default::default());
        let args = [json!(["Patch.esp", "PATCH.ESP", "Other.esp", "patch.esp"]), json!(true), json!(false), json!(false)];
        let reply = target.clean_plugins_batch(&args).unwrap();
        let names: Vec<_> = reply["Results"].as_array().unwrap().iter().map(|row| row["Plugin"].clone()).collect();
        assert_eq!(names, [json!("Patch.esp"), json!("Other.esp")]);
    }

    #[test]
    fn messages_keep_the_counts_the_classic_ui_reads() {
        let done = Cleaned {
            plugin: "Patch.esp".to_string(),
            udr: UndeleteCounts { undeleted: 2, injected: 1, non_reference: 3, ..UndeleteCounts::default() },
            identical: vec!["000800:Base.esm\tKYWD\tBase.esm".to_string()],
            ..Cleaned::default()
        };
        assert_eq!(
            udr_message(&done, true),
            "Cleaned Patch.esp: undeleted + disabled 2 record(s), refused 1 injected record(s), left 3 deleted non-reference record(s)."
        );
        assert_eq!(
            udr_message(&done, false),
            "DRY RUN: would undelete + disable 2 record(s) in Patch.esp, refused 1 injected record(s), left 3 deleted non-reference record(s)."
        );
        assert_eq!(
            itm_message(&done, true),
            "Removed 1 identical-to-master record(s) from Patch.esp."
        );
        assert_eq!(
            itm_message(&done, false),
            "DRY RUN: 1 identical-to-master record(s) in Patch.esp.\n  KYWD 000800:Base.esm -- identical to Base.esm"
        );
    }
}
