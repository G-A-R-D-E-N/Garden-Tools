use std::path::{Path, PathBuf};

use radicle_ffi::EnvHandle;
use serde_json::{json, Value};

use crate::cell_target::CellTarget;
use crate::cli::Cli;
use crate::headless_catalog;
use crate::headless_cdx;
use crate::headless_env::{data_folder, find_plugin, full_path, load, LoadRequest};
use crate::headless_inspect;
use crate::headless_psg;
use crate::headless_shape::{self, OutputFormat, OutputShape};
use crate::nif_io::back_up;
use crate::plugin_save_guard::{game_data_dirs, refuse_running_game_write};
use crate::rpc::{RpcError, RpcResponse};
use crate::HostServices;

const EXIT_OK: i32 = 0;
const EXIT_FINDINGS: i32 = 1;
const EXIT_CANNOT_RUN: i32 = 2;

#[derive(Debug, Clone, Default, clap::Args)]
pub struct HeadlessArgs {
    /// Validate one plugin.
    #[arg(long, value_name = "PLUGIN", group = "headless")]
    pub check: Option<String>,
    /// Undelete-and-disable references and remove identical-to-master records, then save.
    #[arg(long, value_name = "PLUGIN", group = "headless")]
    pub quick_auto_clean: Option<String>,
    /// Bake precombines and previs into a patch for --cell or --worldspace.
    #[arg(long, value_name = "PATCH", group = "headless", alias = "generate-precombined")]
    pub generate_previs: Option<String>,
    /// Write the patch's .cdx rows for --cell or --worldspace (default: every patch cell with precombine data), copied from the last-loaded index that has them.
    #[arg(long, value_name = "PATCH", group = "headless")]
    pub build_cdx: Option<String>,
    /// Compile a .psc file or a folder of scripts.
    #[arg(long, value_name = "SOURCE", group = "headless")]
    pub compile_papyrus: Option<PathBuf>,
    /// Compress a .psg, or a plugin's "<name> - Geometry.psg", to .csg.
    #[arg(long, value_name = "PLUGIN|PSG", group = "headless")]
    pub compress_psg: Option<String>,
    /// Scan one plugin for record shapes the game mishandles at runtime.
    #[arg(long, value_name = "PLUGIN", group = "headless", alias = "check-runtime-hazards")]
    pub hazards: Option<String>,
    /// Follow the --record's references, scripts and assets in one plugin.
    #[arg(long, value_name = "PLUGIN", group = "headless")]
    pub explain: Option<String>,
    /// Report how each quest in a plugin starts and what is missing; --record picks one quest.
    #[arg(long, value_name = "PLUGIN", group = "headless")]
    pub quest_status: Option<String>,
    /// Print every switch and MCP tool with its parameters.
    #[arg(long, group = "headless")]
    pub capabilities: bool,
    /// List the switches and MCP tools whose name or help holds every word.
    #[arg(long, value_name = "WORDS", group = "headless")]
    pub help_search: Option<String>,
    /// Open the window on the conflicts view.
    #[arg(long, alias = "conflicts")]
    pub vqsc: bool,

    #[arg(long)]
    pub json: bool,
    #[arg(long)]
    pub dry_run: bool,
    #[arg(long)]
    pub data: Option<PathBuf>,
    #[arg(long)]
    pub plugins: Option<PathBuf>,
    #[arg(long)]
    pub contract: Option<PathBuf>,
    #[arg(long)]
    pub strict: bool,
    #[arg(long)]
    pub scripts: Option<PathBuf>,
    #[arg(long)]
    pub cell: Vec<String>,
    #[arg(long)]
    pub worldspace: Option<String>,
    #[arg(long)]
    pub source: Option<String>,
    #[arg(long)]
    pub imports: Option<String>,
    #[arg(long)]
    pub output: Option<PathBuf>,
    #[arg(long)]
    pub flags: Option<PathBuf>,
    #[arg(long)]
    pub release: bool,
    #[arg(long)]
    pub no_debug_info: bool,
    /// FormKey or EditorID for --explain and --quest-status.
    #[arg(long)]
    pub record: Option<String>,
    /// Reference levels --explain follows, 1 to 4.
    #[arg(long)]
    pub depth: Option<u8>,
    #[command(flatten)]
    pub shape: OutputShape,
}

impl HeadlessArgs {
    pub(crate) const MODES: [&'static str; 11] = [
        "check",
        "quick-auto-clean",
        "generate-previs",
        "build-cdx",
        "compile-papyrus",
        "compress-psg",
        "hazards",
        "explain",
        "quest-status",
        "capabilities",
        "help-search",
    ];

    pub fn mode(&self) -> Option<&'static str> {
        let given = [
            self.check.is_some(),
            self.quick_auto_clean.is_some(),
            self.generate_previs.is_some(),
            self.build_cdx.is_some(),
            self.compile_papyrus.is_some(),
            self.compress_psg.is_some(),
            self.hazards.is_some(),
            self.explain.is_some(),
            self.quest_status.is_some(),
            self.capabilities,
            self.help_search.is_some(),
        ];
        Self::MODES.into_iter().zip(given).find_map(|(name, set)| set.then_some(name))
    }
}

pub(crate) struct Outcome {
    pub exit: i32,
    pub text: String,
    pub body: Value,
}

/// Runs the requested switch, prints its result and returns the process exit code.
pub fn run(cli: &Cli) -> i32 {
    let args = &cli.headless;
    let mode = args.mode().unwrap_or_default();
    let format = args.shape.format_for(args.json);
    let result = args.shape.validate(mode, args.json).and_then(|()| {
        let mut outcome = match catalog(args) {
            Some(listed) => listed?,
            None => {
                let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-host"));
                let services = HostServices::build(cli.resolved_config_dir(), cli.radicle_dll.as_deref(), host_exe)?;
                dispatch(&services, args)?
            }
        };
        headless_shape::apply(&args.shape, mode, &mut outcome)?;
        Ok::<_, String>(outcome)
    });
    match result {
        Ok(mut outcome) => {
            match format {
                OutputFormat::Text => {
                    if args.shape.reshapes() {
                        print_diagnostics(&outcome.body);
                    }
                    println!("{}", outcome.text);
                }
                OutputFormat::Json => {
                    outcome.body["ok"] = json!(outcome.exit == EXIT_OK);
                    outcome.body["exit"] = json!(outcome.exit);
                    outcome.body["mode"] = json!(mode);
                    println!("{:#}", outcome.body);
                }
                OutputFormat::Jsonl => print_lines(mode, &outcome.body),
            }
            outcome.exit
        }
        Err(message) => {
            let body = json!({"ok": false, "exit": EXIT_CANNOT_RUN, "mode": mode, "error": message});
            match format {
                OutputFormat::Text => eprintln!("{message}"),
                OutputFormat::Json => println!("{body:#}"),
                OutputFormat::Jsonl => println!("{body}"),
            }
            EXIT_CANNOT_RUN
        }
    }
}

// Constraint: stdout holds only rows, so warnings and truncation notices go to stderr.
fn print_diagnostics(body: &Value) {
    for warning in body["warnings"].as_array().into_iter().flatten() {
        eprintln!("warning: {}", warning.as_str().unwrap_or_default());
    }
    if body["truncated"] == true {
        eprintln!("truncated: lower --depth to see a complete list");
    }
}

fn print_lines(mode: &str, body: &Value) {
    print_diagnostics(body);
    match headless_shape::row_key(mode).and_then(|key| body[key].as_array()) {
        Some(rows) => rows.iter().for_each(|row| println!("{row}")),
        None => println!("{}", json!({"count": body["count"]})),
    }
}

// These two switches read no plugin, so they need no host services.
fn catalog(args: &HeadlessArgs) -> Option<Result<Outcome, String>> {
    if args.capabilities {
        Some(Ok(headless_catalog::capabilities()))
    } else {
        args.help_search.as_deref().map(headless_catalog::help_search)
    }
}

pub(crate) fn dispatch(services: &HostServices, args: &HeadlessArgs) -> Result<Outcome, String> {
    if let Some(listed) = catalog(args) {
        listed
    } else if let Some(plugin) = &args.check {
        check(services, args, plugin)
    } else if let Some(plugin) = &args.quick_auto_clean {
        quick_auto_clean(services, args, plugin)
    } else if let Some(patch) = &args.generate_previs {
        generate_previs(services, args, patch)
    } else if let Some(patch) = &args.build_cdx {
        headless_cdx::build_cdx(services, args, patch)
    } else if let Some(source) = &args.compile_papyrus {
        compile_papyrus(services, args, source)
    } else if let Some(subject) = &args.compress_psg {
        headless_psg::compress(services, args, subject)
    } else if let Some(plugin) = &args.hazards {
        headless_inspect::hazards(services, args, plugin)
    } else if let Some(plugin) = &args.explain {
        headless_inspect::explain(services, args, plugin)
    } else if let Some(plugin) = &args.quest_status {
        headless_inspect::quest_status(services, args, plugin)
    } else {
        Err("NoMode: no headless switch was given".to_string())
    }
}

pub(crate) fn error_text(error: RpcError) -> String {
    format!("{}: {}", error.kind, error.message)
}

// Constraint: the CLI's own writes (plugin backup, .cdx, ledger, .csg) skip this and must run their own write guards.
pub(crate) fn rpc(
    services: &HostServices,
    target: &str,
    method: &str,
    args: &[Value],
) -> Result<Value, RpcError> {
    match services.dispatcher.invoke(target, method, args) {
        RpcResponse::Ok { value, .. } => Ok(value),
        RpcResponse::Err { error, r#type, .. } => Err(RpcError::new(r#type, error)),
    }
}

fn rpc_string(
    services: &HostServices,
    target: &str,
    method: &str,
    args: &[Value],
) -> Result<String, String> {
    rpc(services, target, method, args)
        .map(|value| value.as_str().map(str::to_string).unwrap_or_else(|| value.to_string()))
        .map_err(error_text)
}

pub(crate) fn file_name(path: &Path) -> String {
    path.file_name()
        .map(|name| name.to_string_lossy().into_owned())
        .unwrap_or_default()
}

pub(crate) fn load_for_edit(
    services: &HostServices,
    args: &HeadlessArgs,
    plugin: &str,
) -> Result<PathBuf, String> {
    let data = data_folder(services, args.data.as_deref());
    let target = find_plugin(plugin, data.as_deref())?;
    load(
        services,
        LoadRequest {
            data: args.data.as_deref(),
            plugins_txt: args.plugins.as_deref(),
            target: &target,
            use_list: true,
            pull_masters: true,
        },
    )?;
    Ok(target)
}

pub(crate) fn save_with_backup(services: &HostServices, target: &Path) -> Result<(), String> {
    let cfg = services.settings.read().expect("settings lock poisoned").clone();
    // Constraint: a refused save must leave the folder untouched, so this precedes the backup.
    refuse_running_game_write(target, &game_data_dirs(&services.runtime, &cfg), false)
        .map_err(error_text)?;
    let staging = format!("{}.{}.fo4ide-tmp", file_name(target), std::process::id());
    back_up(target, target, &target.with_file_name(staging))
        .map_err(|e| format!("BackupFailed: {}: {e}", target.display()))?;
    rpc(services, "workspace", "SavePlugin", &[json!(target.to_string_lossy())])
        .map(|_| ())
        .map_err(error_text)
}

/// Loads a plugin to read it: beside the active list when --data or --plugins is given, else with its masters.
pub(crate) fn load_for_report(
    services: &HostServices,
    args: &HeadlessArgs,
    plugin: &str,
) -> Result<PathBuf, String> {
    let data = data_folder(services, args.data.as_deref());
    let target = find_plugin(plugin, data.as_deref())?;
    let listed = args.data.is_some() || args.plugins.is_some();
    load(
        services,
        LoadRequest {
            data: args.data.as_deref(),
            plugins_txt: args.plugins.as_deref(),
            target: &target,
            use_list: listed,
            pull_masters: !listed,
        },
    )?;
    Ok(target)
}

fn check(services: &HostServices, args: &HeadlessArgs, plugin: &str) -> Result<Outcome, String> {
    let data = data_folder(services, args.data.as_deref());
    let target = find_plugin(plugin, data.as_deref())?;
    let contract = match &args.contract {
        Some(path) => {
            let text = std::fs::read_to_string(path)
                .map_err(|e| format!("ContractNotFound: {}: {e}", path.display()))?;
            if !serde_json::from_str::<Value>(&text).is_ok_and(|value| value.is_object()) {
                return Err(format!("InvalidContract: {} is not a JSON object", path.display()));
            }
            Some(text)
        }
        None => None,
    };
    let scripts: Vec<PathBuf> = match &args.scripts {
        Some(dir) if !dir.is_dir() => {
            return Err(format!("ScriptsNotFound: {}", dir.display()));
        }
        Some(dir) => vec![full_path(dir)],
        None => target
            .parent()
            .map(|dir| dir.join("Scripts"))
            .filter(|dir| dir.is_dir())
            .into_iter()
            .collect(),
    };
    load_for_report(services, args, plugin)?;
    let guard = services.runtime.env_state.read().expect("env_state lock poisoned");
    let env = guard.env.as_ref().ok_or("NoEnvironment: the plugin did not load")?;
    let name = file_name(&target);
    let report = env
        .validate_plugin(&name, contract.as_deref(), &scripts)
        .map_err(|e| format!("CheckFailed: {e}"))?;
    check_outcome(&name, &report, args.strict)
}

pub(crate) fn check_outcome(name: &str, report: &str, strict: bool) -> Result<Outcome, String> {
    let mut body: Value =
        serde_json::from_str(report).map_err(|e| format!("CheckFailed: {e}"))?;
    let count = |key: &str| body[key].as_u64().unwrap_or(0);
    let (errors, warnings, infos) = (count("errors"), count("warnings"), count("infos"));
    let mut text = format!("{name}: {errors} error(s), {warnings} warning(s), {infos} note(s)");
    for finding in body["findings"].as_array().into_iter().flatten() {
        let part = |key: &str| finding[key].as_str().unwrap_or_default();
        text.push_str(&format!("\n{} {}", part("severity"), part("code")));
        if !part("formKey").is_empty() {
            text.push_str(&format!(" {}", part("formKey")));
        }
        if !part("editorId").is_empty() {
            text.push_str(&format!(" ({})", part("editorId")));
        }
        if !part("field").is_empty() {
            text.push_str(&format!(" [{}]", part("field")));
        }
        text.push_str(&format!(": {}", part("message")));
    }
    if strict && errors == 0 && warnings > 0 {
        text.push_str("\n--strict: warnings fail the check");
    }
    let exit = if errors > 0 || (strict && warnings > 0) {
        EXIT_FINDINGS
    } else {
        EXIT_OK
    };
    body["plugin"] = json!(name);
    body["severityFilter"] = json!("info");
    body["strict"] = json!(strict);
    Ok(Outcome { exit, text, body })
}

pub(crate) fn count_after(text: &str, marker: &str) -> usize {
    text.split_once(marker).map_or(0, |(_, rest)| {
        let digits: String = rest.chars().take_while(char::is_ascii_digit).collect();
        digits.parse().unwrap_or(0)
    })
}

fn quick_auto_clean(
    services: &HostServices,
    args: &HeadlessArgs,
    plugin: &str,
) -> Result<Outcome, String> {
    let target = load_for_edit(services, args, plugin)?;
    let name = file_name(&target);
    // Constraint: Radicle refuses the identical-record pass for a localized plugin.
    let localized = services
        .runtime
        .env_state
        .read()
        .expect("env_state lock poisoned")
        .plugins
        .iter()
        .any(|info| info.localized && info.filename.eq_ignore_ascii_case(&name));
    let clean = |method: &str| {
        let call = [json!(target.to_string_lossy()), json!(!args.dry_run)];
        rpc_string(services, "workspace", method, &call)
    };
    let mut lines = Vec::new();
    let mut changed = false;
    let passes = if args.dry_run { 1 } else { 3 };
    for pass in 1..=passes {
        let udr = clean("CleanPlugin")?;
        let itm = if localized {
            format!("skipped, {name} is localized")
        } else {
            clean("RemoveIdenticalToMaster")?
        };
        lines.push(format!("Pass {pass} UDR: {udr}"));
        lines.push(format!("Pass {pass} ITM: {itm}"));
        if count_after(&udr, "undeleted + disabled ") == 0 && count_after(&itm, "Removed ") == 0 {
            break;
        }
        changed = true;
    }
    if !args.dry_run {
        if changed {
            save_with_backup(services, &target)?;
            lines.push(format!(
                "Saved {name}; {name}.bak keeps the first version replaced, {name}.bak1 the last"
            ));
        } else {
            lines.push(format!("{name}: nothing to clean"));
        }
    }
    Ok(Outcome {
        exit: EXIT_OK,
        text: lines.join("\n"),
        body: json!({
            "plugin": name,
            "saved": changed,
            "dryRun": args.dry_run,
            "itmSkipped": localized,
            "passes": lines,
        }),
    })
}

fn cell_id(plugin: &str, local_id: u32) -> String {
    format!("{local_id:06X}:{plugin}")
}

/// The chosen cells, and how many cell records a --worldspace listing could not read.
pub(crate) fn select_cells(env: &EnvHandle, args: &HeadlessArgs) -> Result<(Vec<String>, usize), String> {
    let mut cells = Vec::new();
    let mut skipped = 0;
    for id in &args.cell {
        let key = CellTarget::cell_from_id(env, id).map_err(error_text)?;
        cells.push(cell_id(&key.plugin, key.local_id));
    }
    if let Some(id) = &args.worldspace {
        let world = CellTarget::world_from_id(env, id).map_err(error_text)?;
        let (entries, unreadable) = env
            .list_cells_with_info()
            .map_err(|e| format!("CellListFailed: {e}"))?;
        skipped = unreadable;
        let before = cells.len();
        for (summary, info) in &entries {
            let inside = info.worldspace.as_ref().is_some_and(|key| {
                key.local_id == world.local_id && key.plugin.eq_ignore_ascii_case(&world.plugin)
            });
            if inside && !info.is_interior && info.has_grid {
                cells.push(cell_id(&summary.owner_plugin, summary.local_id));
            }
        }
        if cells.len() == before {
            return Err(format!(
                "WorldspaceNotFound: {id} has no exterior cells in the loaded load order \
                 ({skipped} unreadable cell(s) skipped)"
            ));
        }
    }
    Ok((cells, skipped))
}

pub(crate) fn partial_exit(done: usize, total: usize, skipped: usize) -> i32 {
    if done == total && skipped == 0 {
        EXIT_OK
    } else if done > 0 {
        EXIT_FINDINGS
    } else {
        EXIT_CANNOT_RUN
    }
}

// Constraint: a dry run always reports ok false, so its plan is judged by planOk.
pub(crate) fn generate_succeeded(reply: &Value, apply: bool) -> bool {
    reply[if apply { "ok" } else { "planOk" }] == true
}

fn generate_previs(
    services: &HostServices,
    args: &HeadlessArgs,
    patch: &str,
) -> Result<Outcome, String> {
    if args.cell.is_empty() && args.worldspace.is_none() {
        return Err("NoCells: give --cell <FormKey> or --worldspace <key|EditorID>".to_string());
    }
    let target = load_for_edit(services, args, patch)?;
    let (cells, skipped) = {
        let guard = services.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or("NoEnvironment: the patch did not load")?;
        select_cells(env, args)?
    };
    let path = target.to_string_lossy();
    let source = args.source.as_deref().unwrap_or_default();
    let apply = !args.dry_run;
    let mut rows = Vec::new();
    let mut lines = Vec::new();
    let mut done = 0;
    let mut incomplete = false;
    for cell in &cells {
        let call = [json!(path), json!(cell), json!(source), json!(""), Value::Null, json!(apply)];
        let (ok, row) = match rpc(services, "previs", "Generate", &call) {
            Ok(reply) => {
                let ok = generate_succeeded(&reply, apply);
                (ok, json!({"cell": cell, "ok": ok, "result": reply}))
            }
            Err(e) => (false, json!({"cell": cell, "ok": false, "error": error_text(e)})),
        };
        let detail = row.get("result").or_else(|| row.get("error"));
        let detail = detail.map(Value::to_string).unwrap_or_default();
        lines.push(format!("{cell} {}: {detail}", if ok { "ok" } else { "failed" }));
        done += usize::from(ok);
        incomplete |= apply && row["result"]["complete"] == false;
        rows.push(row);
    }
    if apply && done > 0 {
        save_with_backup(services, &target)?;
    }
    let verb = if apply { "generated" } else { "planned" };
    lines.push(format!("{done} of {} cell(s) {verb}", cells.len()));
    if skipped > 0 {
        lines.push(format!("{skipped} unreadable cell(s) skipped"));
    }
    let exit = match partial_exit(done, cells.len(), skipped) {
        EXIT_OK if incomplete => EXIT_FINDINGS,
        exit => exit,
    };
    Ok(Outcome {
        exit,
        text: lines.join("\n"),
        body: json!({"patch": path, "applied": apply, "cells": rows, "skipped": skipped}),
    })
}

pub(crate) fn compile_args(args: &HeadlessArgs, source: &Path) -> Vec<Value> {
    let text = |path: Option<&PathBuf>| {
        path.map(|p| full_path(p).to_string_lossy().into_owned())
            .unwrap_or_default()
    };
    let imports: Vec<String> = args
        .imports
        .as_deref()
        .unwrap_or_default()
        .split(';')
        .filter(|dir| !dir.trim().is_empty())
        .map(|dir| full_path(Path::new(dir.trim())).to_string_lossy().into_owned())
        .collect();
    vec![
        json!(full_path(source).to_string_lossy()),
        json!(text(args.output.as_ref())),
        json!(imports.join(";")),
        json!(text(args.flags.as_ref())),
        Value::Null,
        Value::Null,
        json!(args.release),
        Value::Null,
        Value::Null,
        json!(!args.no_debug_info),
    ]
}

fn compile_papyrus(
    services: &HostServices,
    args: &HeadlessArgs,
    source: &Path,
) -> Result<Outcome, String> {
    if args.dry_run || args.data.is_some() {
        return Err(
            "UnsupportedSwitch: --compile-papyrus writes the .pex and takes neither --dry-run nor --data"
                .to_string(),
        );
    }
    let (exit, report) = match rpc(services, "papyrus", "Compile", &compile_args(args, source)) {
        Ok(value) => (EXIT_OK, value.as_str().unwrap_or_default().to_string()),
        Err(e) if e.kind == "PapyrusCompileFailed" => (EXIT_FINDINGS, e.message),
        Err(e) => return Err(error_text(e)),
    };
    Ok(Outcome {
        exit,
        body: json!({"report": report}),
        text: report,
    })
}
