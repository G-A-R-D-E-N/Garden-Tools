use std::collections::{BTreeMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

use radicle_ffi::nif::NifDoc;
use radicle_ffi::nif_studio::NifGltfExport;
use radicle_ffi::{PluginHandle, RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use super::state::NifReportProgress;
use super::studio::refuse_inputs;
use crate::cell_target::geometry::{
    decode_dds_data_url, discover_ba2_archives, is_safe_rel_asset_path, normalize_asset_rel_path,
    open_asset_stack, read_loose_case_insensitive, read_stack_asset,
};
use crate::file_guard::FileGuard;
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;
use crate::nif_io::{radicle_error, require_radicle, text_value};
use crate::records_flags::ini_archives;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::tool_util::refuse_link;
use crate::write_guard::is_path_inside_directory;

const MAX_REPORT_SCAN: usize = 500;

fn push_mesh_ancestor_root(parent: &Path, search_roots: &mut Vec<PathBuf>) {
    for anc in parent.ancestors().take(6) {
        if !anc
            .file_name()
            .is_some_and(|n| n.eq_ignore_ascii_case("meshes"))
        {
            continue;
        }
        if let Some(data_root) = anc.parent() {
            search_roots.push(data_root.to_path_buf());
        }
        break;
    }
}

fn texture_allowed_roots(guard: &FileGuard) -> Vec<PathBuf> {
    let mut roots = guard.read_roots();
    roots.extend(guard.asset_roots());
    roots
}

fn is_allowed_texture_path(path: &Path, roots: &[PathBuf]) -> bool {
    roots
        .iter()
        .any(|root| is_path_inside_directory(path, root))
}

fn texture_search_roots(
    nif_path: &str,
    texture_root: &str,
    allowed_roots: &[PathBuf],
    search_roots: &mut Vec<PathBuf>,
) {
    let tex_root = texture_root.trim();
    if !tex_root.is_empty() {
        let candidate = PathBuf::from(tex_root);
        if is_allowed_texture_path(&candidate, allowed_roots) {
            search_roots.push(candidate);
        } else {
            tracing::warn!(root = tex_root, "Ignoring texture root outside allowed asset roots");
        }
    }
    let nif_trimmed = nif_path.trim();
    if let Some(parent) = Path::new(nif_trimmed)
        .parent()
        .filter(|_| !nif_trimmed.is_empty())
    {
        if is_allowed_texture_path(parent, allowed_roots) {
            search_roots.push(parent.to_path_buf());
        }
        push_mesh_ancestor_root(parent, search_roots);
    }
}

pub(super) fn read_nif_texture_bytes(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    nif_path: &str,
    rel_tex: &str,
    texture_root: &str,
) -> Option<Vec<u8>> {
    let raw_tex = rel_tex.trim();
    if raw_tex.is_empty() || !is_safe_rel_asset_path(raw_tex) {
        return None;
    }
    let normalized = normalize_asset_rel_path(raw_tex, "");
    if normalized.is_empty() {
        return None;
    }
    let with_prefix = normalize_asset_rel_path(&normalized, "textures/");
    let allowed_roots = texture_allowed_roots(guard);
    let mut search_roots: Vec<PathBuf> = Vec::new();
    texture_search_roots(nif_path, texture_root, &allowed_roots, &mut search_roots);

    for root in &search_roots {
        if !is_allowed_texture_path(root, &allowed_roots) {
            continue;
        }
        if let Some(bytes) = read_loose_case_insensitive(root, &normalized)
            .or_else(|| read_loose_case_insensitive(root, &with_prefix))
        {
            return Some(bytes);
        }
    }

    let asset_roots = guard.asset_roots();
    if asset_roots.is_empty() {
        return None;
    }
    let lib = runtime.library.as_ref()?;
    let stack = match open_asset_stack(lib, &asset_roots) {
        Ok(stack) => Some(stack),
        Err(err) => {
            tracing::warn!(error = %err.message, "Asset stack unavailable while resolving a NIF texture");
            None
        }
    };
    match read_stack_asset(stack.as_deref(), &asset_roots, &normalized, "textures/") {
        Ok(bytes) => Some(bytes),
        Err(msg) => {
            if !msg.starts_with("Asset not found:") {
                tracing::warn!(texture = normalized, error = %msg, "Texture asset lookup failed");
            }
            None
        }
    }
}

fn is_nif_file(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("nif"))
}

fn file_key(path: &Path) -> String {
    path.to_string_lossy()
        .replace('\\', "/")
        .to_ascii_lowercase()
}

fn collect_nif_files(
    dir: &Path,
    root: &Path,
    limit: usize,
    scan: &mut ReportScan,
    seen: &mut HashSet<String>,
) {
    if scan.truncated {
        return;
    }
    // Constraint: each real folder is walked once; a junction back up the tree would never end.
    if fs::canonicalize(dir).is_ok_and(|real| !scan.walked.insert(real)) {
        return;
    }
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    let mut dirs = Vec::new();
    let mut files = Vec::new();
    for entry in entries.flatten() {
        let path = entry.path();
        let linked = entry.file_type().is_ok_and(|kind| kind.is_symlink());
        if linked && !is_path_inside_directory(&path, root) {
            scan.skipped_links.insert(file_key(&path), path.to_string_lossy().into_owned());
            continue;
        }
        if path.is_dir() {
            dirs.push(path);
        } else if is_nif_file(&path) {
            files.push(path);
        }
    }
    dirs.sort();
    files.sort();
    for dir in dirs {
        collect_nif_files(&dir, root, limit, scan, seen);
        if scan.truncated {
            return;
        }
    }
    for file in files {
        if !seen.insert(file_key(&file)) {
            continue;
        }
        if scan.files.len() >= limit {
            scan.truncated = true;
            return;
        }
        scan.files.push(file);
    }
}

struct ReportScan {
    files: Vec<PathBuf>,
    truncated: bool,
    missing_meshes_dir: bool,
    linked_meshes: BTreeMap<String, String>,
    skipped_links: BTreeMap<String, String>,
    walked: HashSet<PathBuf>,
}

fn collect_root_files(
    root: &Path,
    limit: usize,
    scan: &mut ReportScan,
    seen: &mut HashSet<String>,
) {
    for dir in [root.join("meshes"), root.join("Meshes")] {
        if !dir.is_dir() {
            continue;
        }
        scan.missing_meshes_dir = false;
        if !is_path_inside_directory(&dir, root) {
            scan.linked_meshes.insert(file_key(&dir), dir.to_string_lossy().into_owned());
            continue;
        }
        collect_nif_files(&dir, root, limit, scan, seen);
        if scan.truncated {
            return;
        }
    }
}

fn collect_report_files(roots: &[PathBuf], limit: usize) -> ReportScan {
    let mut scan = ReportScan {
        files: Vec::new(),
        truncated: false,
        missing_meshes_dir: true,
        linked_meshes: BTreeMap::new(),
        skipped_links: BTreeMap::new(),
        walked: HashSet::new(),
    };
    let mut seen = HashSet::new();
    for root in roots {
        collect_root_files(root, limit, &mut scan, &mut seen);
        if scan.truncated {
            break;
        }
    }
    scan.files.sort();
    scan.files.truncate(limit);
    scan
}

fn push_link_rows(rows: &mut Vec<Value>, scan: &ReportScan) {
    for path in scan.linked_meshes.values() {
        rows.push(json!({
            "severity": "warning",
            "code": "LINKED_MESHES_SKIPPED",
            "plugin": "",
            "message": format!("{path} links outside its asset root; no NIF files in it were scanned."),
            "count": 1,
            "examples": [path],
        }));
    }
    if scan.skipped_links.is_empty() {
        return;
    }
    let count = scan.skipped_links.len();
    rows.push(json!({
        "severity": "warning",
        "code": "LINKS_SKIPPED",
        "plugin": "",
        "message": format!("{count} link(s) under meshes point outside the asset root and were not scanned."),
        "count": count,
        "examples": scan.skipped_links.values().take(10).collect::<Vec<_>>(),
    }));
}

struct ReportLimits {
    full_plugins: usize,
    light_plugins: usize,
    ba2_archives: usize,
    model_checks: usize,
}

fn report_limits(args: &[Value]) -> ReportLimits {
    let full_plugins = args.first().and_then(Value::as_u64).unwrap_or(254) as usize;
    let light_plugins = args.get(1).and_then(Value::as_u64).unwrap_or(4096) as usize;
    let ba2_archives = args.get(2).and_then(Value::as_u64).unwrap_or(0) as usize;
    let model_checks = args
        .get(3)
        .and_then(Value::as_u64)
        .map(|n| match n as usize {
            0 => usize::MAX,
            n => n.min(MAX_REPORT_SCAN),
        })
        .unwrap_or(200);
    ReportLimits {
        full_plugins,
        light_plugins,
        ba2_archives,
        model_checks,
    }
}

fn plugin_kind_counts(runtime: &RadicleRuntime) -> (usize, usize) {
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    let mut full = 0usize;
    let mut light = 0usize;
    for plugin in &guard.plugins {
        if plugin.kind == radicle_ffi::RadiclePluginKind::Light {
            light += 1;
        } else {
            full += 1;
        }
    }
    (full, light)
}

fn push_limit_row(
    rows: &mut Vec<Value>,
    code: &str,
    what: &str,
    used: usize,
    limit: usize,
    over_severity: &str,
) {
    if limit == 0 || used < limit {
        return;
    }
    let (severity, state) = if used == limit {
        ("warning", "reached")
    } else {
        (over_severity, "exceeded")
    };
    rows.push(json!({
        "severity": severity,
        "code": code,
        "plugin": "",
        "message": format!(
            "{used} {what} loaded against a configured limit of {limit}; the limit is {state}"
        ),
        "count": 1,
        "examples": [],
    }));
}

fn push_limit_rows(
    rows: &mut Vec<Value>,
    full_plugins: usize,
    light_plugins: usize,
    ba2_archives: usize,
    limits: &ReportLimits,
) {
    push_limit_row(
        rows,
        "LIMIT_FULL_PLUGINS",
        "full plugins",
        full_plugins,
        limits.full_plugins,
        "error",
    );
    push_limit_row(
        rows,
        "LIMIT_LIGHT_PLUGINS",
        "light plugins",
        light_plugins,
        limits.light_plugins,
        "error",
    );
    push_limit_row(
        rows,
        "LIMIT_BA2_ARCHIVES",
        "BA2 archives",
        ba2_archives,
        limits.ba2_archives,
        "warning",
    );
}

fn scan_report_files(
    lib: &RadicleLibrary,
    files: &[PathBuf],
    progress: &NifReportProgress,
    rows: &mut Vec<Value>,
) {
    for file in files {
        let result = fs::read(file)
            .map_err(|e| e.to_string())
            .and_then(|bytes| lib.nif_header(&bytes).map_err(|e| e.to_string()));
        if let Err(msg) = result {
            rows.push(json!({
                "severity": "error",
                "code": "NIF_READ_FAILED",
                "plugin": "",
                "message": msg,
                "count": 1,
                "examples": [file.to_string_lossy()],
            }));
        }
        progress.finish_one();
    }
}

fn severity_counts(rows: &[Value]) -> (usize, usize, usize) {
    let count = |severity: &str| {
        rows.iter()
            .filter(|row| row["severity"] == severity)
            .count()
    };
    (count("error"), count("warning"), count("info"))
}

pub(crate) fn get_texture(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    args: &[Value],
) -> Result<Value, RpcError> {
    let nif_path = string_arg(args, 0);
    let rel_tex = string_arg(args, 1);
    let tex_root = string_arg(args, 2);
    if rel_tex.trim().is_empty() {
        return Ok(Value::String(String::new()));
    }
    let Some(lib) = runtime.library.as_ref() else {
        return Ok(Value::String(String::new()));
    };
    let Some(bytes) = read_nif_texture_bytes(runtime, guard, nif_path, rel_tex, tex_root) else {
        return Ok(Value::String(String::new()));
    };
    decode_dds_data_url(lib, &bytes)
        .map(Value::String)
        .map_err(|err| RpcError::new("TextureDecodeFailed", format!("{rel_tex}: {err}")))
}

pub(crate) fn load_order_report_progress(
    progress: &NifReportProgress,
) -> Result<Value, RpcError> {
    Ok(text_value(&progress.snapshot_json()))
}

pub(crate) fn load_order_report(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    progress: &NifReportProgress,
    args: &[Value],
) -> Result<Value, RpcError> {
    let limits = report_limits(args);
    let lib = require_radicle(runtime)?;
    let roots = guard.asset_roots();
    if roots.is_empty() {
        return Err(RpcError::new(
            "NoAllowedRoots",
            "Configure a Data folder or MO2 instance before scanning NIFs",
        ));
    }

    let (full_plugins, light_plugins) = plugin_kind_counts(runtime);
    let ba2_archives = discover_ba2_archives(lib, &roots)
        .map_err(|e| RpcError::new("AssetStackFailed", e.to_string()))?
        .len();
    let scan = collect_report_files(&roots, limits.model_checks);
    progress.reset(scan.files.len());

    let mut rows: Vec<Value> = Vec::new();
    push_limit_rows(
        &mut rows,
        full_plugins,
        light_plugins,
        ba2_archives,
        &limits,
    );
    if scan.missing_meshes_dir {
        rows.push(json!({
            "severity": "warning",
            "code": "MISSING_MESHES_DIR",
            "plugin": "",
            "message": "No meshes directory was found under the configured asset roots; no NIF files were scanned.",
            "count": 1,
            "examples": [],
        }));
    }
    push_link_rows(&mut rows, &scan);
    scan_report_files(lib, &scan.files, progress, &mut rows);
    rows.push(json!({
        "severity": "info",
        "code": "TEXTURES_NOT_CHECKED",
        "plugin": "",
        "message": "Textures were not checked: this scan only reads NIF headers, so the texture check limit has no effect.",
        "count": 0,
        "examples": [],
    }));
    let (errors, warnings, infos) = severity_counts(&rows);

    Ok(text_value(&json!({
        "counts": {
            "fullPlugins": full_plugins,
            "lightPlugins": light_plugins,
            "ba2Archives": ba2_archives,
        },
        "limits": {
            "fullPlugins": limits.full_plugins,
            "lightPlugins": limits.light_plugins,
            "ba2Archives": limits.ba2_archives,
        },
        "errors": errors,
        "warnings": warnings,
        "infos": infos,
        "truncated": scan.truncated,
        "skippedArchives": 0,
        "rows": rows,
    })))
}

fn measure_bound_key(
    lib: &RadicleLibrary,
    stack: Option<&radicle_ffi::hkx::AssetStack>,
    roots: &[PathBuf],
    key: &str,
) -> Value {
    let bytes = read_stack_asset(stack, roots, key, "meshes/");
    match bytes
        .and_then(|b| lib.nif_open(&b).map_err(|e| e.to_string()))
        .and_then(|doc| compute_doc_bounds(&doc).map_err(|e| e.to_string()))
    {
        Ok(Some((min, max))) => {
            json!({ "target": key, "min": min, "max": max, "applied": false })
        }
        Ok(None) => json!({ "target": key, "error": "No geometry vertices found" }),
        Err(err) => json!({ "target": key, "error": err }),
    }
}

fn recalculate_record_bounds(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    workspace: Option<&WorkspaceTarget>,
    plugin: &str,
    keys: &[String],
    apply: bool,
) -> Result<Value, RpcError> {
    for key in keys {
        parse_form_key(key)?;
    }
    let workspace =
        workspace.ok_or_else(|| RpcError::new("HistoryUnavailable", "Edit sessions are not available"))?;
    let failed = |e: RadicleError| RpcError::new("ObjectBoundsFailed", e.to_string());
    let lib = require_radicle(runtime)?;
    let path = workspace.resolve_plugin_path(plugin)?;
    let file_name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let env_plugins: Vec<String> = runtime
        .env_state
        .read()
        .expect("env_state lock poisoned")
        .plugins
        .iter()
        .map(|info| info.filename.clone())
        .collect();
    let ini = ini_archives(runtime, lib).map_err(failed)?;
    let mut roots = guard.asset_roots();
    let no_data_roots = roots.is_empty();
    if let Some(folder) = path.parent().filter(|folder| !roots.iter().any(|r| r == folder)) {
        roots.push(folder.to_path_buf());
    }
    // Constraint: no env_state reads in here; apply calls it under the sessions lock.
    let request = |handle: &PluginHandle| -> Result<String, String> {
        let known = |list: &[String], name: &str| list.iter().any(|item| item.eq_ignore_ascii_case(name));
        let mut loaded = handle.masters().map_err(|e| e.to_string())?;
        loaded.retain(|master| !known(&env_plugins, master));
        loaded.extend(env_plugins.iter().cloned());
        if !known(&loaded, &file_name) {
            loaded.push(file_name.clone());
        }
        let archives = lib.archive_load_order_roots(&roots, &ini, &loaded).map_err(|e| e.to_string())?;
        Ok(json!({
            "form_keys": keys,
            "apply": apply,
            "roots": roots.iter().map(|r| r.to_string_lossy()).collect::<Vec<_>>(),
            "archives": archives,
        })
        .to_string())
    };
    let parse = |reply: &str| serde_json::from_str::<Value>(reply).map_err(|e| e.to_string());
    let reply = if apply {
        workspace
            .edit_plugin(plugin, "ObjectBoundsFailed", |handle| {
                let request = request(&*handle)?;
                let reply = handle.recalculate_object_bounds(&request).map_err(|e| e.to_string())?;
                let written = parse(&reply)?["written"].as_u64().unwrap_or(0) > 0;
                Ok((reply, written))
            })?
            .0
    } else {
        // Constraint: a preview mutates nothing, so it skips the write guards.
        let mut sessions = workspace.sessions.lock().expect("workspace sessions lock poisoned");
        let session = workspace.ensure_session_open(&mut sessions, &path)?;
        let request = request(&session.plugin).map_err(|e| RpcError::new("ObjectBoundsFailed", e))?;
        session.plugin.recalculate_object_bounds(&request).map_err(failed)?
    };
    let mut report = parse(&reply).map_err(|e| RpcError::new("ObjectBoundsFailed", e))?;
    if no_data_roots {
        report["note"] = json!(
            "No data roots are known; only the plugin's own folder was searched. Load a modlist or set a Data folder."
        );
    }
    Ok(text_value(&report))
}

pub(crate) fn recalculate_object_bounds(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    workspace: Option<&WorkspaceTarget>,
    args: &[Value],
) -> Result<Value, RpcError> {
    let plugin = string_arg(args, 0).trim();
    let raw_keys = string_arg(args, 1).trim();
    let apply = bool_arg(args, 2);
    if plugin.is_empty() {
        return Err(RpcError::new("InvalidArgument", "plugin is required"));
    }
    let keys: Vec<String> = if raw_keys.is_empty() {
        Vec::new()
    } else {
        serde_json::from_str(raw_keys)
            .map_err(|e| RpcError::new("InvalidArgument", format!("formKeys JSON invalid: {e}")))?
    };
    let measurable = !keys.is_empty() && keys.iter().all(|key| key.to_ascii_lowercase().ends_with(".nif"));
    if apply || !measurable {
        return recalculate_record_bounds(runtime, guard, workspace, plugin, &keys, apply);
    }
    let lib = require_radicle(runtime)?;
    let roots = guard.asset_roots();
    let stack = if roots.is_empty() {
        None
    } else {
        match open_asset_stack(lib, &roots) {
            Ok(stack) => Some(stack),
            Err(err) => {
                tracing::warn!(error = %err.message, "Asset stack unavailable while measuring object bounds");
                None
            }
        }
    };

    let results: Vec<Value> = keys
        .iter()
        .map(|key| measure_bound_key(lib, stack.as_deref(), &roots, key))
        .collect();
    Ok(text_value(&json!({
        "plugin": plugin,
        "applyRequested": apply,
        "results": results,
    })))
}

fn parse_gltf_texture_mode(raw: &str) -> Result<String, RpcError> {
    match raw.trim().to_ascii_lowercase().as_str() {
        mode @ ("" | "png" | "copy" | "embed" | "uri") => Ok(mode.to_string()),
        other => Err(RpcError::new(
            "InvalidTextureMode",
            format!("textures must be copy, png, embed or uri (got {other})"),
        )),
    }
}

pub(crate) fn export_gltf(
    runtime: &RadicleRuntime,
    guard: &FileGuard,
    args: &[Value],
) -> Result<Value, RpcError> {
    let flag = |index: usize| args.get(index).and_then(Value::as_bool).unwrap_or(true);
    let materials = flag(3);
    let options = json!({
        "materials": materials,
        "textures": parse_gltf_texture_mode(string_arg(args, 4))?,
        "tangents": flag(5),
        "vertex_colours": flag(6),
    });
    let (path, bytes) = guard.read_input(string_arg(args, 0))?;
    let lib = require_radicle(runtime)?;
    let doc = lib
        .nif_open(&bytes)
        .map_err(|e| radicle_error("NifParseFailed", e))?;
    let roots = guard.asset_roots();
    let assets = if materials && !roots.is_empty() {
        Some(open_asset_stack(lib, &roots)?)
    } else {
        None
    };
    let made = doc
        .export_gltf(assets.as_deref(), &options.to_string())
        .map_err(|e| radicle_error("NifExportFailed", e))?;
    publish_gltf(guard, &path, string_arg(args, 1).trim(), &made, bool_arg(args, 2))
}

// Constraint: `existed` outputs were replaced by `write_output`, so their `.bak1` holds the original.
fn roll_back(written: &[(&Path, bool)], mut err: RpcError) -> RpcError {
    for &(path, existed) in written.iter().rev() {
        let undone = if existed {
            let mut backup = path.as_os_str().to_os_string();
            backup.push(".bak1");
            fs::copy(backup, path).map(drop)
        } else {
            fs::remove_file(path)
        };
        if let Err(e) = undone {
            err.message += &format!("\nCould not restore {}: {e}", path.display());
        }
    }
    err
}

fn publish_gltf(
    guard: &FileGuard,
    input: &Path,
    out_path: &str,
    made: &NifGltfExport,
    overwrite: bool,
) -> Result<Value, RpcError> {
    let folder = Path::new(out_path).parent().unwrap_or(Path::new(""));
    let mut items: Vec<(PathBuf, &[u8])> = Vec::new();
    for (file, bytes) in &made.files {
        if !is_safe_rel_asset_path(file) {
            return Err(RpcError::new("NifExportFailed", format!("unsafe texture path in the export: {file}")));
        }
        items.push((folder.join(file), bytes));
    }
    // Invariant: textures are written before the .glb that references them.
    items.push((PathBuf::from(out_path), &made.glb));
    let mut outputs = Vec::new();
    let mut conflicts = String::new();
    for (target, bytes) in items {
        refuse_inputs(&target, &[input])?;
        // Constraint: nothing from the output folder down to a written file may be a link.
        for part in target.ancestors().take_while(|part| *part != folder) {
            refuse_link(part)?;
        }
        let target = target.to_string_lossy().into_owned();
        match guard.prepare_output(&target, Some(input), overwrite) {
            Ok(out) => outputs.push((out, bytes)),
            Err(err) if err.kind == "OutputExists" => conflicts = format!("{conflicts}\n{target}"),
            Err(err) => return Err(err),
        }
    }
    if !conflicts.is_empty() {
        return Ok(Value::String(format!("EXISTS: Refusing to replace existing files without overwrite:{conflicts}")));
    }
    let mut written = Vec::new();
    for (out, bytes) in &outputs {
        let existed = out.exists();
        if let Err(err) = guard.write_output(out, bytes, overwrite) {
            return Err(roll_back(&written, err));
        }
        written.push((out.as_path(), existed));
    }
    let mut text = format!("RESULT: gltf export OK\nSaved: {out_path}\nBytes: {}", made.glb.len());
    if !made.files.is_empty() {
        text += &format!("\nTextures: {}", made.files.len());
    }
    for warning in &made.warnings {
        text += &format!("\nWarning: {warning}");
    }
    Ok(Value::String(text))
}

fn compute_doc_bounds(doc: &NifDoc) -> Result<Option<([f32; 3], [f32; 3])>, RadicleError> {
    let mut min = [f32::INFINITY; 3];
    let mut max = [f32::NEG_INFINITY; 3];
    let mut found = false;
    for i in 0..doc.shape_count()? {
        let verts = doc.shape_positions(i)?;
        for chunk in verts.chunks_exact(3) {
            if chunk[0].is_finite() && chunk[1].is_finite() && chunk[2].is_finite() {
                for axis in 0..3 {
                    min[axis] = min[axis].min(chunk[axis]);
                    max[axis] = max[axis].max(chunk[axis]);
                }
                found = true;
            }
        }
    }
    Ok(found.then_some((min, max)))
}

#[cfg(test)]
#[path = "extras_gltf_tests.rs"]
mod gltf_tests;

#[cfg(test)]
mod tests {
    use super::*;

    pub(super) use crate::write_guard::link_dir;

    #[test]
    fn report_scan_counts_links_that_leave_the_root() {
        let tmp = tempfile::tempdir().unwrap();
        let outside = tmp.path().join("outside");
        let data = tmp.path().join("data");
        let linked_data = tmp.path().join("linked_data");
        fs::create_dir_all(&outside).unwrap();
        fs::create_dir_all(data.join("meshes")).unwrap();
        fs::create_dir_all(&linked_data).unwrap();
        link_dir(&outside, &data.join("meshes").join("away"));
        link_dir(&outside, &linked_data.join("meshes"));

        let scan = collect_report_files(&[data, linked_data], 10);

        assert_eq!(scan.skipped_links.len(), 1);
        assert_eq!(scan.linked_meshes.len(), 1);
        assert!(!scan.missing_meshes_dir);
    }

    #[test]
    fn report_scan_walks_a_looped_folder_once() {
        let tmp = tempfile::tempdir().unwrap();
        let meshes = tmp.path().join("meshes");
        fs::create_dir_all(&meshes).unwrap();
        fs::write(meshes.join("thing.nif"), b"nif").unwrap();
        link_dir(&meshes, &meshes.join("a"));
        link_dir(&meshes, &meshes.join("b"));

        // A finite cap makes a missing loop check fail instead of hanging.
        let scan = collect_report_files(&[tmp.path().to_path_buf()], 10);

        assert_eq!(scan.files.len(), 1);
    }

    #[test]
    fn model_scan_cap_does_not_borrow_the_plugin_limit() {
        assert_eq!(report_limits(&[json!(10)]).model_checks, 200);
    }

    #[test]
    fn zero_model_checks_scans_every_file() {
        let args = [json!(0), json!(0), json!(0), json!(0)];
        assert_eq!(report_limits(&args).model_checks, usize::MAX);
    }
}
