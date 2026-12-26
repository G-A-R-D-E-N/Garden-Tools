use std::{
    cmp::Reverse,
    collections::HashMap,
    path::{Path, PathBuf},
};

use radicle_ffi::localization::StringSource;
use serde_json::{json, Value};

use super::types::{SkippedArchive, TempStageDir};
use crate::rpc::RpcError;
use crate::runtime::LoadedEnvironmentState;
use crate::tool_util::{display, radicle_err};

pub(super) struct StagedBa2Source { archive_path: String, inner_path: String }

pub(super) struct SnapshotPaths {
    pub(super) effective_dir: PathBuf,
    pub(super) _stage_guard: Option<TempStageDir>,
    pub(super) ba2_sources: HashMap<String, StagedBa2Source>,
    pub(super) loose_sources: HashMap<String, String>,
    pub(super) skipped_archives: Vec<SkippedArchive>,
    pub(super) pending: bool,
}

impl SnapshotPaths {
    // Constraint: unsaved edits replace what is read, while every kind still reports where it will be saved.
    pub(super) fn read_from(&mut self, stage: TempStageDir, loose_dir: &Path, plugin_name: &str, language: &str) {
        self.effective_dir = stage.0.join("Strings");
        self._stage_guard = Some(stage);
        self.pending = true;
        for source in StringSource::ALL {
            if !self.ba2_sources.contains_key(source.kind()) {
                let path = loose_dir.join(string_table_filename(plugin_name, language, source));
                self.loose_sources.entry(source.kind().to_string()).or_insert_with(|| display(&path));
            }
        }
    }
}

pub(super) fn plugin_stem(plugin_name: &str) -> &str {
    Path::new(plugin_name)
        .file_stem()
        .and_then(|s| s.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or(plugin_name)
}

pub(super) fn string_table_filename(plugin_name: &str, language: &str, kind: StringSource) -> String {
    format!("{}_{}.{}", plugin_stem(plugin_name), language, kind.kind())
}

pub(super) fn apply_table_source_metadata(
    obj: &mut serde_json::Map<String, Value>,
    source: StringSource,
    snapshot_path: &str,
    resolved: &SnapshotPaths,
) {
    if let Some(ba2) = resolved.ba2_sources.get(source.kind()) {
        let virtual_path = format!("{}::{}", ba2.archive_path, ba2.inner_path);
        obj.insert("path".into(), json!(virtual_path));
        obj.insert("source".into(), json!("ba2"));
        obj.insert("archivePath".into(), json!(ba2.archive_path));
        obj.insert("innerPath".into(), json!(ba2.inner_path));
    } else {
        let real_path = resolved
            .loose_sources
            .get(source.kind())
            .cloned()
            .unwrap_or_else(|| snapshot_path.to_string());
        obj.insert("path".into(), json!(real_path));
        obj.insert("source".into(), json!("loose"));
    }
    if resolved.pending {
        obj.insert("pending".into(), json!(true));
    }
}

pub(super) fn format_listed_table_row(source: StringSource, snapshot_path: &str, resolved: &SnapshotPaths) -> Value {
    let mut obj = serde_json::Map::new();
    obj.insert("kind".into(), json!(source.kind()));
    apply_table_source_metadata(&mut obj, source, snapshot_path, resolved);
    Value::Object(obj)
}

pub(super) fn select_unique_loose_match(
    loose_dir: &Path,
    expected_name: &str,
    mut matches: Vec<PathBuf>,
) -> Result<Option<PathBuf>, RpcError> {
    matches.sort();
    if matches.len() > 1 {
        let names: Vec<String> = matches
            .iter()
            .filter_map(|p| p.file_name().and_then(|n| n.to_str()).map(str::to_string))
            .collect();
        return Err(RpcError::new(
            "StringTablesLoadFailed",
            format!(
                "Ambiguous loose string tables matching {expected_name} in {}: {}",
                loose_dir.display(),
                names.join(", ")
            ),
        ));
    }
    Ok(matches.into_iter().next())
}

fn find_loose_table_path(loose_dir: &Path, expected_name: &str) -> Result<Option<PathBuf>, RpcError> {
    if !loose_dir.exists() {
        return Ok(None);
    }
    let entries = std::fs::read_dir(loose_dir)
        .map_err(|e| RpcError::new("StringTablesLoadFailed", format!("Failed to read {}: {e}", loose_dir.display())))?;
    let mut matches: Vec<PathBuf> = Vec::new();
    for entry_res in entries {
        let path = entry_res.map_err(|e| RpcError::new("StringTablesLoadFailed", format!("Failed to inspect {}: {e}", loose_dir.display())))?.path();
        let is_match = path.is_file()
            && path
                .file_name()
                .and_then(|n| n.to_str())
                .is_some_and(|n| n.eq_ignore_ascii_case(expected_name));
        if is_match {
            matches.push(path);
        }
    }
    select_unique_loose_match(loose_dir, expected_name, matches)
}

/// The archives the game loads besides those of the edited plugin and the base game.
#[derive(Default)]
pub(super) struct GameArchives {
    pub(super) plugins: Vec<String>,
    // Constraint: loaded even without its master in `plugins`, and never ranks the candidates.
    pub(super) base: Option<String>,
    pub(super) ini: Vec<String>,
    pub(super) ini_error: Option<String>,
    // Constraint: the game Data folder, read after the plugin's own folder and never written.
    pub(super) fallback: Option<PathBuf>,
}

impl GameArchives {
    pub(super) fn base_game(lib: &radicle_ffi::RadicleLibrary) -> Self {
        // Radicle lists the base game's archive stem first.
        let base = lib.policy_official_archive_stems(false).ok().and_then(|stems| stems.into_iter().next());
        Self { base, ..Self::default() }
    }

    pub(super) fn of(lib: &radicle_ffi::RadicleLibrary, env: &LoadedEnvironmentState) -> Self {
        let instance = (!env.instance_path.is_empty()).then(|| Path::new(&env.instance_path));
        let profile = (!env.profile.is_empty()).then_some(env.profile.as_str());
        let (ini, ini_error) = match lib.ini_archive_list(instance, profile) {
            Ok(ini) => (ini, None),
            Err(e) => (Vec::new(), Some(e.to_string())),
        };
        let plugins = env.plugins.iter().map(|p| p.filename.clone()).collect();
        Self { plugins, ini, ini_error, ..Self::base_game(lib) }
    }

    pub(super) fn require_ini(&self) -> Result<(), RpcError> {
        self.ini_error.as_ref().map_or(Ok(()), |e| {
            let message = format!("Refusing to edit: the INI archive lists could not be read: {e}");
            Err(RpcError::new("StringTablesLoadFailed", message))
        })
    }

    // Constraint: Radicle's plugin archive rule, `<stem>.ba2` or `<stem> - <suffix>.ba2`.
    fn loads(&self, archive: &str, stem: &str) -> bool {
        if self.ini.iter().any(|name| name.eq_ignore_ascii_case(archive)) {
            return true;
        }
        let lower = archive.to_ascii_lowercase();
        let Some(base) = lower.strip_suffix(".ba2") else { return false };
        let owner = base.rsplit_once(" - ").map_or(base, |(owner, _)| owner);
        [Some(stem), self.base.as_deref()]
            .into_iter()
            .flatten()
            .chain(self.plugins.iter().map(|plugin| plugin_stem(plugin)))
            .any(|name| name.eq_ignore_ascii_case(base) || name.eq_ignore_ascii_case(owner))
    }
}

pub(super) fn candidate_string_archives(data_dir: &Path, stem: &str, game: &GameArchives) -> Vec<PathBuf> {
    let Ok(entries) = std::fs::read_dir(data_dir) else { return Vec::new(); };
    let (mut stem_match, mut interface_or_main, mut others) = (Vec::new(), Vec::new(), Vec::new());
    let (p_iface, p_main) = (format!("{stem} - interface.ba2").to_ascii_lowercase(), format!("{stem} - main.ba2").to_ascii_lowercase());
    for path in entries.flatten().map(|e| e.path()) {
        if !path.is_file() || !path.extension().and_then(|e| e.to_str()).is_some_and(|e| e.eq_ignore_ascii_case("ba2")) { continue; }
        let name = path.file_name().and_then(|n| n.to_str()).unwrap_or("").to_ascii_lowercase();
        if !game.loads(&name, stem) { continue; }
        if name == p_iface || name == p_main { stem_match.push(path); }
        else if name.ends_with(" - interface.ba2") || name.ends_with(" - main.ba2") || name.contains("interface") { interface_or_main.push(path); }
        else { others.push(path); }
    }
    stem_match.sort();
    interface_or_main.sort();
    others.sort();
    stem_match.extend(interface_or_main);
    stem_match.extend(others);
    // Later plugins win; archives no loaded plugin owns keep their order behind them.
    let mut stems: Vec<String> = game.plugins.iter().map(|plugin| plugin_stem(plugin).to_ascii_lowercase()).collect();
    let own = stem.to_ascii_lowercase();
    if !stems.contains(&own) { stems.push(own); }
    stem_match.sort_by_cached_key(|path| {
        let name = lower_file_name(path);
        Reverse(stems.iter().rposition(|stem| owns_archive(stem, &name)))
    });
    stem_match
}

fn lower_file_name(path: &Path) -> String {
    path.file_name().and_then(|n| n.to_str()).unwrap_or("").to_ascii_lowercase()
}

// A plugin owns `<stem>.ba2` and `<stem> - *.ba2`; both arguments are lowercase.
fn owns_archive(stem: &str, name: &str) -> bool {
    name.strip_prefix(stem).is_some_and(|rest| rest == ".ba2" || rest.starts_with(" - "))
}

// Only these unreadable archives can block a load.
fn could_hold_strings(archive: &str, stem: &str) -> bool {
    let name = lower_file_name(Path::new(archive));
    name.contains(&stem.to_ascii_lowercase()) || name.contains("interface") || name.ends_with(" - main.ba2")
}

// Scanning stops once every kind is found, so a skipped archive outranks a source or a kind is missing.
pub(super) fn refuse_unreadable_archives(
    skipped: &[SkippedArchive], plugin_name: &str, language: &str,
) -> Result<(), RpcError> {
    let stem = plugin_stem(plugin_name);
    let blocking: Vec<String> = skipped
        .iter()
        .filter(|a| could_hold_strings(&a.path, stem))
        .map(|a| format!("{}: {}", a.path, a.reason))
        .collect();
    if blocking.is_empty() {
        return Ok(());
    }
    Err(RpcError::new(
        "StringTablesLoadFailed",
        format!(
            "Cannot tell which string tables {plugin_name} ({language}) uses; unreadable archives: {}",
            blocking.join("; ")
        ),
    ))
}

fn archive_entry_paths(lib: &radicle_ffi::RadicleLibrary, ba2_path: &Path) -> Result<Vec<String>, String> {
    let reader = lib.ba2_open(ba2_path).map_err(|e| e.to_string())?;
    (0..reader.entry_count())
        .map(|idx| reader.entry(idx).map(|entry| entry.path).map_err(|e| format!("entry {idx}: {e}")))
        .collect()
}

pub(super) fn archived_language(entry: &str, stem: &str) -> Option<String> {
    let lower = entry.replace('\\', "/").to_ascii_lowercase();
    let prefix = format!("strings/{}_", stem.to_ascii_lowercase());
    let (language, kind) = lower.strip_prefix(&prefix)?.rsplit_once('.')?;
    let letters = !language.is_empty() && language.chars().all(|c| c.is_ascii_alphabetic());
    (letters && StringSource::from_kind(kind).is_some()).then(|| language.to_string())
}

/// Languages of the plugin that archives hold; one that cannot be read could hide a language, so it fails.
pub(super) fn archived_languages(
    lib: &radicle_ffi::RadicleLibrary, data_dir: &Path, stem: &str, game: &GameArchives,
) -> Result<Vec<String>, RpcError> {
    game.require_ini()?;
    let mut languages = Vec::new();
    let owner = stem.to_ascii_lowercase();
    let fallback = game.fallback.as_deref().filter(|dir| *dir != data_dir);
    let mut archives = candidate_string_archives(data_dir, stem, game);
    // ponytail: only the plugin's own archives in the game Data folder name sibling languages.
    if let Some(dir) = fallback {
        let owned = candidate_string_archives(dir, stem, game);
        archives.extend(owned.into_iter().filter(|path| owns_archive(&owner, &lower_file_name(path))));
    }
    for ba2_path in archives {
        let entries = archive_entry_paths(lib, &ba2_path).map_err(|e| {
            let message = format!("Refusing to edit: {}: {e}", display(&ba2_path));
            RpcError::new("StringTablesLoadFailed", message)
        })?;
        languages.extend(entries.iter().filter_map(|entry| archived_language(entry, stem)));
    }
    Ok(languages)
}

pub(super) fn resolve_strings_dir_with_ba2(
    lib: &radicle_ffi::RadicleLibrary, data_dir: &Path, loose_dir: &Path, plugin_name: &str, language: &str,
    game: &GameArchives,
) -> Result<SnapshotPaths, RpcError> {
    resolve_strings_dir_with_ba2_ops(
        data_dir, loose_dir, plugin_name, language, game,
        |ba2_path, missing| {
            let mut matched = Vec::new();
            for path in archive_entry_paths(lib, ba2_path)? {
                let norm = path.replace('\\', "/").to_ascii_lowercase();
                if missing.iter().any(|(_, target)| norm == *target) { matched.push((norm, path)); }
            }
            Ok(matched)
        },
        |ba2_path, inner_path, dest| lib.ba2_extract_file(ba2_path, inner_path, dest, true).map_err(|e| radicle_err("StringTablesSnapshotFailed", e)),
    )
}

pub(super) fn resolve_strings_dir_with_ba2_ops<FScan, FExtract>(
    data_dir: &Path, loose_dir: &Path, plugin_name: &str, language: &str, game: &GameArchives,
    mut scan_archive: FScan, mut extract_entry: FExtract,
) -> Result<SnapshotPaths, RpcError>
where
    FScan: FnMut(&Path, &[(StringSource, String)]) -> Result<Vec<(String, String)>, String>,
    FExtract: FnMut(&Path, &str, &Path) -> Result<(), RpcError>,
{
    let stem = plugin_name.rsplit_once('.').map_or(plugin_name, |(s, _)| s);
    let fallback = game.fallback.as_deref().filter(|dir| *dir != data_dir);
    let (mut missing, mut existing_loose, mut loose_sources) = (Vec::new(), Vec::new(), HashMap::new());
    let mut outside_folder = false;
    for source in StringSource::ALL {
        let out_name = format!("{stem}_{language}.{}", source.kind());
        let mut found_path = find_loose_table_path(loose_dir, &out_name)?;
        if let (None, Some(dir)) = (&found_path, fallback) {
            found_path = find_loose_table_path(&dir.join("Strings"), &out_name)?;
            outside_folder |= found_path.is_some();
        }
        if let Some(found_path) = found_path {
            loose_sources.insert(source.kind().to_string(), display(&found_path));
            existing_loose.push((out_name, found_path));
        } else {
            missing.push((source, format!("strings/{}", out_name.to_ascii_lowercase())));
        }
    }
    if missing.is_empty() && !outside_folder {
        return Ok(SnapshotPaths { effective_dir: loose_dir.to_path_buf(), _stage_guard: None, ba2_sources: HashMap::new(), loose_sources, skipped_archives: Vec::new(), pending: false });
    }
    let (mut found, mut skipped_archives) = (Vec::new(), Vec::new());
    let mut archives = candidate_string_archives(data_dir, stem, game);
    if let Some(dir) = fallback {
        archives.extend(candidate_string_archives(dir, stem, game));
    }
    for ba2_path in archives {
        if missing.is_empty() { break; }
        match scan_archive(&ba2_path, &missing) {
            Ok(entries) => for (norm, inner_path) in entries {
                if let Some(pos) = missing.iter().position(|(_, target)| norm == *target) {
                    let (src, _) = missing.remove(pos);
                    found.push((src, ba2_path.clone(), inner_path, format!("{stem}_{language}.{}", src.kind())));
                }
            },
            Err(reason) => skipped_archives.push(SkippedArchive { path: display(&ba2_path), reason }),
        }
    }
    if found.is_empty() && !outside_folder {
        return Ok(SnapshotPaths { effective_dir: loose_dir.to_path_buf(), _stage_guard: None, ba2_sources: HashMap::new(), loose_sources, skipped_archives, pending: false });
    }
    let stage = TempStageDir::create()?;
    let stage_strings = stage.0.join("Strings");
    for (out_name, loose_path) in existing_loose {
        std::fs::copy(&loose_path, stage_strings.join(&out_name))
            .map_err(|e| RpcError::new("StringTablesSnapshotFailed", format!("Failed to stage {}: {e}", loose_path.display())))?;
    }
    let mut ba2_sources = HashMap::new();
    for (src, ba2_path, inner_path, out_name) in found {
        extract_entry(&ba2_path, &inner_path, &stage_strings.join(&out_name))?;
        ba2_sources.insert(src.kind().to_string(), StagedBa2Source { archive_path: display(&ba2_path), inner_path });
    }
    Ok(SnapshotPaths { effective_dir: stage_strings, _stage_guard: Some(stage), ba2_sources, loose_sources, skipped_archives, pending: false })
}
