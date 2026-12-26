use std::io::Write;
use std::path::Path;

use serde_json::{json, Value};

use crate::cell_session::form_key_value;
use crate::headless::{error_text, file_name, load_for_edit, select_cells, HeadlessArgs, Outcome};
use crate::headless_env::{data_folder, find_plugin};
use crate::headless_psg::owning_master;
use crate::nif_io::back_up;
use crate::output_policy::OutputPolicy;
use crate::plugin_save_guard::{
    content_hash, game_data_dirs, refuse_official_plugin, refuse_read_only_plugin,
    refuse_running_game_write,
};
use crate::HostServices;

pub(crate) fn build_cdx(
    services: &HostServices,
    args: &HeadlessArgs,
    patch: &str,
) -> Result<Outcome, String> {
    // Constraint: hashed before the load, so a patch changed since then gets no CDX.
    let found = find_plugin(patch, data_folder(services, args.data.as_deref()).as_deref())?;
    let seen_patch = content_hash(&found);
    let target = load_for_edit(services, args, patch)?;
    let data = data_folder(services, args.data.as_deref())
        .ok_or("PrevisDataDir: pass --data <dir> or set the Data folder")?;
    let name = file_name(&target);
    let stem = target.file_stem().unwrap_or_default().to_string_lossy();
    let ledger = target.with_file_name(format!("{stem} - Generated tomes.json"));
    // Constraint: taken before the build reads both files, so a change made during the build is not overwritten.
    let (seen, seen_ledger) = (content_hash(&target.with_extension("cdx")), content_hash(&ledger));
    let (built, skipped) = {
        let guard = services.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or("NoEnvironment: the patch did not load")?;
        let (cells, skipped) = select_cells(env, args)?;
        let keys = cells
            .iter()
            .map(|cell| form_key_value(cell))
            .collect::<Result<Vec<_>, _>>()
            .map_err(error_text)?;
        let options = json!({
            "dataDir": data.to_string_lossy(),
            "patchDir": target.parent().map(Path::to_string_lossy),
            "apply": !args.dry_run,
        });
        let built = env
            .previs_build_cdx(&name, &keys, &options.to_string())
            .map_err(|e| format!("PrevisBuildCdx: {e}"))?;
        (built, skipped)
    };
    let mut body: Value = serde_json::from_str(&built.report)
        .map_err(|e| format!("PrevisBuildCdx: unreadable report: {e}"))?;
    let record = body.as_object_mut().and_then(|report| report.remove("ledger"));
    let applied = !args.dry_run && !built.cdx.is_empty();
    if applied {
        let record = record.as_ref().and_then(Value::as_str);
        if content_hash(&ledger) != seen_ledger {
            return Err(changed_while_built(&ledger));
        }
        let record = record.map(|text| (ledger.as_path(), text));
        publish_cdx(services, &target, &built.cdx, seen_patch, seen, record)?;
    } else if let Some(report) = body.as_object_mut() {
        report.remove("cdx");
    }
    body["applied"] = json!(applied);
    body["skipped"] = json!(skipped);

    let mut lines = Vec::new();
    for row in body["cells"].as_array().into_iter().flatten() {
        let part = |key: &str| row[key].as_str().unwrap_or_default();
        let mut line = format!("{}: {}", part("cell"), part("status"));
        if !part("detail").is_empty() {
            line.push_str(&format!(" ({})", part("detail")));
        }
        lines.push(line);
    }
    if let Some(path) = body["cdx"]["path"].as_str() {
        lines.push(format!("Wrote {path} ({} rows)", body["cdx"]["rows"]));
    }
    let (written, missing) = (&body["written"], &body["missing"]);
    lines.push(format!("{written} cell(s) with a row, {missing} without"));
    if skipped > 0 {
        lines.push(format!("{skipped} unreadable cell(s) skipped"));
    }
    Ok(Outcome {
        exit: i32::from(body["missing"] != 0 || skipped > 0),
        text: lines.join("\n"),
        body,
    })
}

pub(crate) fn publish_cdx(
    services: &HostServices,
    patch: &Path,
    bytes: &[u8],
    seen_patch: Option<u64>,
    seen: Option<u64>,
    ledger: Option<(&Path, &str)>,
) -> Result<(), String> {
    let lib = services
        .runtime
        .library
        .as_ref()
        .ok_or("RadicleUnavailable: radicle.dll is not loaded")?;
    let cfg = services.settings.read().expect("settings lock poisoned").clone();
    let data_dirs = game_data_dirs(&services.runtime, &cfg);
    let cdx = patch.with_extension("cdx");
    refuse_read_only_plugin(lib, patch, &data_dirs).map_err(error_text)?;
    // Constraint: a patch named after an official plugin would replace that plugin's vanilla index.
    refuse_official_plugin(lib, &owning_master(&cdx), "PrevisCdxOutput").map_err(error_text)?;
    OutputPolicy::new(services.runtime.clone(), services.settings.clone())
        .ensure_inside_roots(&cdx)
        .map_err(error_text)?;
    refuse_running_game_write(&cdx, &data_dirs, false).map_err(error_text)?;
    for (path, hash) in [(patch, seen_patch), (cdx.as_path(), seen)] {
        if content_hash(path) != hash {
            return Err(changed_while_built(path));
        }
    }
    // Constraint: the ledger is written first, so a published CDX always has its master table recorded.
    if let Some((path, text)) = ledger {
        write_whole(path, text.as_bytes())
            .map_err(|e| format!("PrevisCdxOutput: {}: {e}", path.display()))?;
    }
    replace_with_backup(&cdx, bytes)
}

fn changed_while_built(path: &Path) -> String {
    format!(
        "PrevisCdxOutput: {} changed while it was built; nothing was written, run it again",
        path.display()
    )
}

/// An existing file is first kept as `<name>.bak` (the first one replaced) and `<name>.bak1` (the last).
pub(crate) fn replace_with_backup(path: &Path, bytes: &[u8]) -> Result<(), String> {
    let failed = |e: std::io::Error| format!("PrevisCdxOutput: {}: {e}", path.display());
    if path.exists() {
        let staging = format!("{}.{}.fo4ide-tmp", file_name(path), std::process::id());
        back_up(path, path, &path.with_file_name(staging)).map_err(failed)?;
    }
    write_whole(path, bytes).map_err(failed)
}

fn write_whole(path: &Path, bytes: &[u8]) -> std::io::Result<()> {
    let folder = path.parent().unwrap_or(Path::new("."));
    let mut file = tempfile::NamedTempFile::new_in(folder)?;
    file.write_all(bytes)?;
    file.persist(path).map(drop).map_err(|e| e.error)
}
