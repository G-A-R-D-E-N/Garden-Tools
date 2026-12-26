use std::io::Write;
use std::path::{Component, Path, PathBuf};

use serde_json::json;

use crate::headless::{HeadlessArgs, Outcome};
use crate::headless_env::{data_folder, full_path};
use crate::plugin_save_guard::{game_data_dirs, refuse_official_plugin, refuse_running_game_write};
use crate::write_guard::is_path_writable_under;
use crate::HostServices;

fn has_extension(path: &Path, expected: &str) -> bool {
    path.extension()
        .is_some_and(|ext| ext.eq_ignore_ascii_case(expected))
}

fn stem_of(path: &Path) -> String {
    path.file_stem()
        .map(|stem| stem.to_string_lossy().into_owned())
        .unwrap_or_default()
}

/// `subject` is a .psg, or a plugin whose `<stem> - Geometry.psg` is under `root`.
pub(crate) fn psg_paths(
    subject: &str,
    root: &Path,
    output: Option<&Path>,
) -> Result<(PathBuf, PathBuf), String> {
    let named = Path::new(subject);
    let source = if has_extension(named, "psg") {
        root.join(named)
    } else {
        root.join(format!("{} - Geometry.psg", stem_of(named)))
    };
    let destination = match output {
        None => source.with_extension("csg"),
        Some(out) if out.components().any(|part| part == Component::ParentDir) => {
            return Err("PrevisPsgOutput: the output path must not contain '..'".to_string());
        }
        Some(out) if has_extension(out, "csg") => full_path(out),
        Some(out) => full_path(out).join(format!("{}.csg", stem_of(&source))),
    };
    Ok((source, destination))
}

/// The plugin a geometry file belongs to, for the official-content refusal.
pub(crate) fn owning_master(file: &Path) -> String {
    let stem = stem_of(file);
    let end = stem
        .to_ascii_lowercase()
        .strip_suffix(" - geometry")
        .map_or(stem.len(), str::len);
    format!("{}.esm", &stem[..end])
}

pub(crate) fn compress(
    services: &HostServices,
    args: &HeadlessArgs,
    subject: &str,
) -> Result<Outcome, String> {
    let lib = services
        .runtime
        .library
        .as_ref()
        .ok_or("RadicleUnavailable: radicle.dll is not loaded")?;
    let cfg = services.settings.read().expect("settings lock poisoned").clone();
    let data = data_folder(services, args.data.as_deref());
    let previs = Some(cfg.previs_output_folder.trim())
        .filter(|folder| !folder.is_empty())
        .map(PathBuf::from);
    let root = previs
        .clone()
        .or_else(|| data.clone())
        .ok_or("PrevisDataDir: pass --data <dir> or set the Data folder")?;
    let (source, destination) = psg_paths(subject, &root, args.output.as_deref())?;

    let allowed: Vec<PathBuf> = previs.into_iter().chain(data.clone()).collect();
    let inside = |path: &Path| allowed.iter().any(|dir| is_path_writable_under(path, dir));
    if !inside(&source) {
        return Err(format!(
            "PrevisPsgSource: {} is outside the previs output folder and Data",
            source.display()
        ));
    }
    if !inside(&destination) {
        return Err(format!(
            "PrevisPsgOutput: {} is outside the previs output folder and Data",
            destination.display()
        ));
    }
    refuse_official_plugin(lib, &owning_master(&destination), "PrevisPsgOutput")
        .map_err(|e| format!("{}: {}", e.kind, e.message))?;
    let mut data_dirs = game_data_dirs(&services.runtime, &cfg);
    data_dirs.extend(data);
    refuse_running_game_write(&destination, &data_dirs, false)
        .map_err(|e| format!("{}: {}", e.kind, e.message))?;

    let psg = std::fs::read(&source)
        .map_err(|e| format!("PsgNotFound: {}: {e}", source.display()))?;
    let built = lib
        .previs_compress_psg(&psg)
        .map_err(|e| format!("PrevisPsgInvalid: {e}"))?;
    if !args.dry_run {
        let failed = |e: std::io::Error| format!("PrevisPsgOutput: {}: {e}", destination.display());
        let folder = destination.parent().unwrap_or(Path::new("."));
        std::fs::create_dir_all(folder).map_err(failed)?;
        let mut file = tempfile::NamedTempFile::new_in(folder).map_err(failed)?;
        file.write_all(&built.csg).map_err(failed)?;
        file.persist(&destination).map_err(|e| failed(e.error))?;
    }
    let verb = if args.dry_run { "Would write" } else { "Wrote" };
    Ok(Outcome {
        exit: 0,
        text: format!(
            "{verb} {} ({} rows, {} chunks, {} bytes) from {}",
            destination.display(),
            built.rows,
            built.chunks,
            built.csg.len(),
            source.display()
        ),
        body: json!({
            "source": source.to_string_lossy(),
            "destination": destination.to_string_lossy(),
            "rows": built.rows,
            "chunks": built.chunks,
            "csgBytes": built.csg.len(),
            "applied": !args.dry_run,
        }),
    })
}
