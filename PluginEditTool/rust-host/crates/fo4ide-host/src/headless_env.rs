use std::collections::HashSet;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use radicle_ffi::{RadicleLibrary, RadicleOfficialTable};

use crate::app_interop::{
    find_ccc_file, find_data_plugins_txt, resolve_data_dir, select_active_data_plugins,
};
use crate::runtime::{capture_plugin_stamps, resolve_loaded_plugin_stamps};
use crate::HostServices;

pub(crate) struct LoadRequest<'a> {
    pub data: Option<&'a Path>,
    pub plugins_txt: Option<&'a Path>,
    pub target: &'a Path,
    /// Start from the active plugin list; otherwise only the target is listed.
    pub use_list: bool,
    /// Add the target's masters that the list leaves out.
    pub pull_masters: bool,
}

pub(crate) fn full_path(path: &Path) -> PathBuf {
    std::path::absolute(path).unwrap_or_else(|_| path.to_path_buf())
}

pub(crate) fn data_folder(services: &HostServices, explicit: Option<&Path>) -> Option<PathBuf> {
    if let Some(dir) = explicit {
        return Some(full_path(dir));
    }
    let cfg = services.settings.read().expect("settings lock poisoned");
    resolve_data_dir("", &cfg.data_folder, &cfg.fallout4_path).ok()
}

pub(crate) fn find_plugin(raw: &str, data: Option<&Path>) -> Result<PathBuf, String> {
    let direct = full_path(Path::new(raw));
    if direct.is_file() {
        return Ok(direct);
    }
    data.map(|dir| dir.join(raw))
        .filter(|path| path.is_file())
        .ok_or_else(|| format!("PluginUnreadable: {raw} was not found"))
}

fn name_key(path: &Path) -> String {
    path.file_name()
        .map(|name| name.to_string_lossy().to_ascii_lowercase())
        .unwrap_or_default()
}

/// Cuts the list after the target, appending it when the list does not name it.
pub(crate) fn place_target(paths: &mut Vec<PathBuf>, target: &Path) {
    match paths.iter().position(|path| name_key(path) == name_key(target)) {
        Some(at) => {
            paths.truncate(at);
            paths.push(target.to_path_buf());
        }
        None => paths.push(target.to_path_buf()),
    }
}

/// Inserts the unlisted masters found in `dirs` ahead of the target, each after its own masters.
pub(crate) fn add_masters(
    paths: &mut Vec<PathBuf>,
    dirs: &[&Path],
    masters_of: &dyn Fn(&Path) -> Result<Vec<String>, String>,
) -> Result<(), String> {
    let Some(target) = paths.pop() else {
        return Ok(());
    };
    let mut seen: HashSet<String> = paths.iter().map(|path| name_key(path)).collect();
    seen.insert(name_key(&target));
    let mut missing = Vec::new();
    visit_masters(&target, dirs, masters_of, &mut seen, paths, &mut missing)?;
    // Constraint: the target's own missing masters are left for the check to report.
    let target_name = name_key(&target);
    if let Some((master, needed_by)) = missing
        .iter()
        .find(|(_, needed_by)| !needed_by.eq_ignore_ascii_case(&target_name))
    {
        return Err(format!("MasterMissing: {master}, needed by {needed_by}, was not found"));
    }
    paths.push(target);
    Ok(())
}

fn visit_masters(
    plugin: &Path,
    dirs: &[&Path],
    masters_of: &dyn Fn(&Path) -> Result<Vec<String>, String>,
    seen: &mut HashSet<String>,
    out: &mut Vec<PathBuf>,
    missing: &mut Vec<(String, String)>,
) -> Result<(), String> {
    for master in &masters_of(plugin)? {
        // Constraint: an unfound master is recorded for every plugin that needs it, so this precedes `seen`.
        let Some(path) = dirs.iter().map(|dir| dir.join(master)).find(|p| p.is_file()) else {
            let needed_by = plugin.file_name().unwrap_or_default().to_string_lossy();
            missing.push((master.clone(), needed_by.into_owned()));
            continue;
        };
        if seen.insert(master.to_ascii_lowercase()) {
            visit_masters(&path, dirs, masters_of, seen, out, missing)?;
            out.push(path);
        }
    }
    Ok(())
}

fn active_plugins(
    lib: &RadicleLibrary,
    data: &Path,
    plugins_txt: Option<&Path>,
) -> Result<Vec<PathBuf>, String> {
    let ccc = find_ccc_file(data);
    let list = match plugins_txt {
        Some(path) if !path.is_file() => {
            return Err(format!("PluginsFileNotFound: {}", path.display()));
        }
        Some(path) => Some(path.to_path_buf()),
        None => find_data_plugins_txt(data, ccc.as_deref()),
    };
    let assembly = lib
        .load_order_assemble(data, list.as_deref(), ccc.as_deref(), RadicleOfficialTable::OgNg)
        .map_err(|e| format!("LoadOrderInvalid: {e}"))?;
    if assembly.failed {
        return Err(format!("LoadOrderInvalid: {}", assembly.findings.join("; ")));
    }
    Ok(select_active_data_plugins(data, &assembly.rows).0)
}

/// Replaces the host environment with the load order a headless switch works on.
pub(crate) fn load(services: &HostServices, request: LoadRequest<'_>) -> Result<(), String> {
    let lib = services.runtime.library.as_ref().ok_or(
        "RadicleUnavailable: radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
    )?;
    let data = match data_folder(services, request.data) {
        Some(dir) => dir,
        None if !request.use_list => request
            .target
            .parent()
            .map(Path::to_path_buf)
            .unwrap_or_default(),
        None => return Err("DataNotFound: pass --data <dir> or set the Data folder".to_string()),
    };
    if !data.is_dir() {
        return Err(format!("DataNotFound: {}", data.display()));
    }
    let plugins_txt = request.plugins_txt.map(full_path);
    let mut paths = if request.use_list {
        active_plugins(lib, &data, plugins_txt.as_deref())?
    } else {
        Vec::new()
    };
    place_target(&mut paths, request.target);
    if request.pull_masters {
        let beside = request.target.parent().unwrap_or(&data);
        add_masters(&mut paths, &[&data, beside], &|path| {
            lib.read_plugin(path)
                .and_then(|plugin| plugin.masters())
                .map_err(|e| format!("PluginUnreadable: {}: {e}", path.display()))
        })?;
    }

    let stamps = capture_plugin_stamps(&paths);
    let env = lib
        .load_env(&paths)
        .map_err(|e| format!("PluginUnreadable: {e}"))?;
    let plugins = env
        .all_plugins()
        .map_err(|e| format!("EnvInspectFailed: {e}"))?;
    let plugin_stamps = resolve_loaded_plugin_stamps(&stamps, &plugins);
    let mut guard = services.runtime.env_state.write().expect("env_state lock poisoned");
    guard.env = Some(env);
    guard.generation = guard.generation.wrapping_add(1);
    guard.plugins = plugins;
    guard.plugin_stamps = plugin_stamps;
    guard.data_folder = data.to_string_lossy().into_owned();
    guard.loaded_at_unix_ms = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map_or(0, |d| d.as_millis() as u64);
    Ok(())
}
