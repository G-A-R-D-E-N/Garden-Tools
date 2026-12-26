//! Debug tools that ask another host target and let Radicle judge the reply.

use std::path::{Path, PathBuf};

use radicle_ffi::EnvHandle;
use serde_json::{json, Map, Value};

use crate::cell_target::geometry::discover_ba2_archives;
use crate::debug_tools_env::is_inside;
use crate::debug_tools_run::{row, Job};
use crate::debug_tools_table::Tool;
use crate::record_index::FileStamp;
use crate::rpc::RpcResponse;
use crate::runtime::LoadedEnvironmentState;

impl Job {
    pub(crate) fn param(&self, name: &str) -> &str {
        self.params.get(name).map(String::as_str).unwrap_or_default()
    }

    /// A target's reply, with text replies that hold JSON parsed. The error is `{type, message}`.
    fn call(&self, target: &str, method: &str, args: &[Value]) -> Result<Value, Value> {
        match self.dispatcher.invoke(target, method, args) {
            RpcResponse::Ok { value, .. } => {
                Ok(value.as_str().and_then(|text| serde_json::from_str(text).ok()).unwrap_or(value))
            }
            RpcResponse::Err { error, r#type, .. } => Err(json!({ "type": r#type, "message": error })),
        }
    }

    /// A step without progress is an error, so a bad reply cannot loop for ever.
    fn progress(&self, step: &Value) -> Result<(), String> {
        let mut run = self.shared.run();
        let done = step["done"].as_u64().unwrap_or(0);
        if done <= run.done {
            return Err("the check reported no progress".to_string());
        }
        run.done = done;
        run.total = step["total"].as_u64().unwrap_or(done);
        run.text = step["text"].as_str().unwrap_or_default().to_string();
        Ok(())
    }

    /// Runs one Radicle debug-tool entry point.
    pub(crate) fn radicle(&self, method: &str, args: Value) -> Result<Value, String> {
        self.report(None, None, method, args)
    }

    fn report(
        &self,
        env: Option<&EnvHandle>,
        data: Option<&Path>,
        method: &str,
        args: Value,
    ) -> Result<Value, String> {
        let library = self.env.runtime.library.as_ref().ok_or("Radicle is not loaded")?;
        let reply = library
            .editor_report(env, None, data, method, &args.to_string())
            .map_err(|error| error.to_string())?;
        crate::plugin_reports::decode(&reply).map_err(|error| error.message)
    }
}

/// Load order plugin paths, Data folder and archives, as the LOD target takes them.
fn lod_args(job: &Job, data_dir: &str) -> Option<Vec<Value>> {
    let plugins: Vec<String> = {
        let state = job.env.runtime.env_state.read().expect("env_state lock poisoned");
        state.plugins.iter().filter(|p| !p.path.is_empty()).map(|p| p.path.clone()).collect()
    };
    if plugins.is_empty() {
        return None;
    }
    let archives = archive_paths(job, &job.env.asset_roots());
    Some(vec![json!(plugins.join("\n")), json!(data_dir), json!(archives.join("\n"))])
}

fn lod(job: &Job, id: &str, data_dir: &str) -> Option<Result<Value, Value>> {
    let mut args = lod_args(job, data_dir)?;
    let (world, ledger) = (job.param("world"), job.param("ledger"));
    let method = match id {
        "lod.worlds" => "Worlds",
        "lod.plan" => {
            args.push(json!(ledger));
            "Plan"
        }
        "lod.dryRunGenerate" => {
            // The LOD target clears its own flag when the call starts, so an earlier Cancel is checked here.
            if job.shared.cancelled() {
                return Some(Err(json!({ "type": "LodCancelled", "message": "cancelled before start" })));
            }
            args.extend([json!(world), json!(ledger), json!(false), json!(0), json!(0)]);
            "GenerateScoped"
        }
        _ => {
            args.extend([json!(world), json!(ledger)]);
            "VerifyWorld"
        }
    };
    Some(job.call("lod", method, &args))
}

fn nif_verify(job: &Job, context: &mut Map<String, Value>) -> Result<Value, Value> {
    let resolved = job.call("nif", "ResolveAsset", &[json!(job.param("asset")), json!(false)])?;
    let winner = &resolved["Winner"];
    let loose = (winner["Kind"] == "loose").then(|| winner["Container"].clone());
    context.insert("resolved".into(), resolved);
    match loose {
        Some(file) => job.call("nif", "Verify", &[file]),
        None => Ok(Value::Null),
    }
}

pub(crate) fn run(job: &Job, tool: &Tool) -> Result<Value, String> {
    let skip = |detail: &str| Ok(row(tool.id, tool.title, "skip", detail));
    let data_dir = job
        .env
        .data_dir()
        .filter(|dir| dir.is_dir())
        .map(|dir| dir.to_string_lossy().into_owned())
        .unwrap_or_default();
    if data_dir.is_empty() && (tool.id.starts_with("lod.") || tool.id == "previs.scan") {
        return skip("No Fallout 4 Data folder is configured or found, so there is no game data to check.");
    }
    let mut context = base_context(job, tool);
    context.insert("dataDir".into(), json!(data_dir));
    let plugin = job.param("plugin");
    let reply = match tool.id {
        "env.assetPrecedence" => job.call("nif", "ResolveAsset", &[json!(job.param("asset")), json!(false)]),
        "plugin.checkErrors" => job.call("diagnostics", "CheckForErrors", &[json!(plugin), json!(200)]),
        "strings.pluginTables" => job.call("strings", "ListStringTables", &[json!(plugin), json!("en")]),
        "nif.verify" => nif_verify(job, &mut context),
        "previs.scan" => job.call("previs", "Scan", &[json!(data_dir)]),
        id => match lod(job, id, &data_dir) {
            Some(reply) => reply,
            None => return skip("The load order has no resolved plugin files, so there is nothing to open."),
        },
    };
    let reply = reply.unwrap_or_else(|error| {
        context.insert("error".into(), error);
        Value::Null
    });
    job.radicle("DebugToolVerdict", json!([tool.id, reply, context]))
}

fn lossy(paths: Vec<PathBuf>) -> Vec<String> {
    paths.iter().map(|path| path.to_string_lossy().into_owned()).collect()
}

// Constraint: without Radicle the list is empty, and judging the context then fails for the same reason.
fn archive_paths(job: &Job, roots: &[PathBuf]) -> Vec<String> {
    let library = job.env.runtime.library.as_ref();
    library.and_then(|lib| discover_ba2_archives(lib, roots).ok()).map(lossy).unwrap_or_default()
}

fn insert_assets(context: &mut Map<String, Value>, job: &Job, roots: Vec<PathBuf>) {
    context.insert("archives".into(), json!(archive_paths(job, &roots)));
    context.insert("roots".into(), json!(lossy(roots)));
}

fn base_context(job: &Job, tool: &Tool) -> Map<String, Value> {
    let mut context: Map<String, Value> =
        job.params.iter().map(|(key, value)| (key.clone(), json!(value))).collect();
    context.insert("title".into(), json!(tool.title));
    context.insert("evidence".into(), json!(tool.evidence));
    context
}

/// A plugin round trip or the previs baseline inside Radicle. A plugin inside the Data folder is real game data.
pub(crate) fn plugin(job: &Job, tool: &Tool) -> Result<Value, String> {
    let mut context = base_context(job, tool);
    let data_dir = job.env.data_dir();
    let source = job.env.resolve_plugin(job.param("plugin"));
    if let Some(source) = &source {
        let real = data_dir.as_deref().is_some_and(|dir| is_inside(source, dir));
        let evidence: &[&str] = if real { &["structural", "real-game-data"] } else { &["structural"] };
        context.insert("evidence".into(), json!(evidence));
    }
    let exe_dir = std::env::current_exe().ok().and_then(|exe| exe.parent().map(Path::to_path_buf));
    let paths = [("source", source), ("scratch", job.scratch.clone()), ("dataDir", data_dir), ("exeDir", exe_dir)];
    for (key, path) in paths {
        if let Some(path) = path {
            context.insert(key.into(), json!(path.to_string_lossy()));
        }
    }
    context.insert("gameBuild".into(), json!(job.env.game_build_beside_data()));
    let mut reply = job.radicle("DebugToolPlugin", json!([tool.id, context]))?;
    Ok(reply["row"].take())
}

/// Loaded plugins whose file no longer matches the stamp taken at load, or that have no stamp.
pub(crate) fn changed_since_load(state: &LoadedEnvironmentState) -> Vec<String> {
    let changed = |index: usize, path: &str| {
        let stamp = state.plugin_stamps.get(index).and_then(Option::as_ref);
        stamp != Some(&FileStamp::capture(Path::new(path)))
    };
    let loaded = state.plugins.iter().enumerate();
    loaded.filter(|(index, plugin)| changed(*index, &plugin.path)).map(|(_, plugin)| plugin.filename.clone()).collect()
}

/// A check on the loaded environment. Radicle is told which loaded copies are behind the file or the editor.
pub(crate) fn environment(job: &Job, tool: &Tool) -> Result<Value, String> {
    let listed = job.call("workspace", "ListDirtyPlugins", &[]).map_err(|error| error.to_string())?;
    let mut unsaved: Vec<String> = listed["plugins"]
        .as_array()
        .into_iter()
        .flatten()
        .filter(|plugin| plugin["dirty"] == true)
        .filter_map(|plugin| plugin["path"].as_str().map(str::to_string))
        .collect();
    let mut context = base_context(job, tool);
    if tool.id == "assets.audit" {
        insert_assets(&mut context, job, job.env.asset_roots());
    }
    if let Some(root) = job.env.setting_path("PrevisOutputFolder") {
        context.insert("outputRoot".into(), json!(root.to_string_lossy()));
    }
    let data_dir = job.env.data_dir();
    let state = job.env.runtime.env_state.read().expect("env_state lock poisoned");
    unsaved.extend(changed_since_load(&state));
    context.insert("unsaved".into(), json!(unsaved));
    job.report(state.env.as_ref(), data_dir.as_deref(), "DebugToolEnvironment", json!([tool.id, context]))
}

/// Calls Radicle until it returns a row; a long check returns a tally and progress in between.
pub(crate) fn asset(job: &Job, tool: &Tool) -> Result<Value, String> {
    let roots = job.env.asset_roots();
    if roots.is_empty() {
        return Ok(row(tool.id, tool.title, "skip", "No Data folder or MO2 profile provides assets."));
    }
    let mut context = base_context(job, tool);
    insert_assets(&mut context, job, roots);
    loop {
        context.insert("cancelled".into(), json!(job.shared.cancelled()));
        let mut reply = job.radicle("DebugToolAsset", json!([tool.id, context]))?;
        if !reply["row"].is_null() {
            return Ok(reply["row"].take());
        }
        job.progress(&reply)?;
        context.insert("tally".into(), reply["tally"].take());
    }
}
