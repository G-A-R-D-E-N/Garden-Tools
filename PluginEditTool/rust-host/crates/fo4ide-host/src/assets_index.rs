use std::collections::{BTreeMap, HashSet};
use std::fs;
use std::path::{Path, PathBuf};

use radicle_ffi::RadicleLibrary;

use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
use crate::settings::Settings;

#[path = "assets_index_model.rs"]
mod model;
pub(crate) use model::*;

pub(crate) const MAX_SCAN_ENTRIES: usize = 20_000;
pub(crate) const DEFAULT_LIST_LIMIT: usize = 500;
pub(crate) const MAX_LIST_LIMIT: usize = 2_000;
const MAX_SCAN_DEPTH: usize = 10;

struct VirtualBucket {
    relative_path: String,
    name: String,
    extension: String,
    category: &'static str,
    providers: Vec<AssetProvider>,
}

pub(crate) fn resolve_roots(runtime: &RadicleRuntime, settings: &Settings) -> Vec<AssetRootEntry> {
    let mut seen = HashSet::new();
    let mut roots = Vec::new();
    let (instance_path, profile, env_data_folder) = {
        let guard = runtime.env_state.read().expect("env_state lock poisoned");
        (
            guard.instance_path.clone(),
            guard.profile.clone(),
            guard.data_folder.clone(),
        )
    };

    if let Some(lib) = runtime.library.as_ref() {
        if !instance_path.trim().is_empty() {
            let profile_opt = (!profile.trim().is_empty()).then_some(profile.as_str());
            if let Ok(mo2_roots) = lib.mo2_asset_roots(Path::new(&instance_path), profile_opt) {
                for raw in mo2_roots {
                    push_unique_root(&mut roots, &mut seen, PathBuf::from(raw), RootLayer::Mo2);
                }
            }
        }
    }

    if !env_data_folder.trim().is_empty() {
        push_unique_root(
            &mut roots,
            &mut seen,
            PathBuf::from(env_data_folder),
            RootLayer::Data,
        );
    }
    if !settings.data_folder.trim().is_empty() {
        push_unique_root(
            &mut roots,
            &mut seen,
            PathBuf::from(&settings.data_folder),
            RootLayer::Data,
        );
    } else if !settings.fallout4_path.trim().is_empty() {
        push_unique_root(
            &mut roots,
            &mut seen,
            PathBuf::from(&settings.fallout4_path).join("Data"),
            RootLayer::Data,
        );
    }
    roots
}

pub(crate) fn resolve_data_dir(runtime: &RadicleRuntime, settings: &Settings) -> Option<PathBuf> {
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    resolve_data_dir_from_state(&guard, runtime.library.as_ref(), settings)
}

pub(crate) fn resolve_data_dir_from_state(
    state: &LoadedEnvironmentState,
    library: Option<&RadicleLibrary>,
    settings: &Settings,
) -> Option<PathBuf> {
    if !state.data_folder.trim().is_empty() {
        return Some(PathBuf::from(state.data_folder.trim()));
    }
    let mo2_instance = if state.instance_path.trim().is_empty() {
        settings.mo2_instance_path.as_str()
    } else {
        state.instance_path.as_str()
    };
    if let (Some(lib), false) = (library, mo2_instance.trim().is_empty()) {
        if let Ok(fields) = lib.mo2_instance_read(Path::new(mo2_instance.trim())) {
            if let Some(mo2_data) = fields.get(2).map(|s| s.trim()).filter(|s| !s.is_empty()) {
                return Some(PathBuf::from(mo2_data));
            }
        }
    }
    if !settings.data_folder.trim().is_empty() {
        return Some(PathBuf::from(settings.data_folder.trim()));
    }
    if !settings.fallout4_path.trim().is_empty() {
        return Some(PathBuf::from(settings.fallout4_path.trim()).join("Data"));
    }
    None
}

pub(crate) fn roots_by_priority(roots: Vec<AssetRootEntry>) -> Vec<AssetRootEntry> {
    let (mut mo2, data): (Vec<_>, Vec<_>) = roots
        .into_iter()
        .partition(|root| root.layer == RootLayer::Mo2);
    mo2.reverse();
    mo2.extend(data);
    mo2
}

pub(crate) fn normalize_virtual_key(relative_path: &str) -> String {
    relative_path
        .trim()
        .replace('\\', "/")
        .trim_start_matches('/')
        .to_ascii_lowercase()
}

pub(crate) fn resolve_winner_for_path(
    roots: &[AssetRootEntry],
    lib: Option<&RadicleLibrary>,
    relative_path: &str,
) -> Option<WinnerSource> {
    let ordered = roots_by_priority(roots.to_vec());
    let mut archives = Vec::new();
    for root in &ordered {
        if !root.exists {
            continue;
        }
        let root_archives = discover_root_archives(root, lib);
        sort_and_append_archives(&mut archives, root_archives);
    }
    resolve_winner_for_path_with_archives(&ordered, &archives, relative_path, |ba2_path, key| {
        ba2_contains_entry(lib, ba2_path, key)
    })
}

pub(crate) fn resolve_winner_for_path_with_archives<F>(
    ordered_roots: &[AssetRootEntry],
    ordered_archives: &[DiscoveredArchive],
    relative_path: &str,
    mut archive_has_entry: F,
) -> Option<WinnerSource>
where
    F: FnMut(&Path, &str) -> bool,
{
    let target_key = normalize_virtual_key(relative_path);
    if target_key.is_empty() {
        return None;
    }

    for root in ordered_roots {
        if !root.exists {
            continue;
        }
        if let Some(found) = find_loose_file_in_root(&root.path, &target_key) {
            return Some(WinnerSource::Loose(found));
        }
    }

    for archive in ordered_archives {
        if archive_has_entry(&archive.path, &target_key) {
            return Some(WinnerSource::Archive(archive.path.clone()));
        }
    }

    None
}

fn find_loose_file_in_root(root: &Path, normalized_rel: &str) -> Option<PathBuf> {
    let direct = root.join(normalized_rel);
    if direct.is_file() {
        return Some(direct);
    }
    let mut current = root.to_path_buf();
    for segment in normalized_rel.split('/').filter(|s| !s.is_empty()) {
        let entries = fs::read_dir(&current).ok()?;
        let next = entries
            .flatten()
            .find(|entry| entry.file_name().to_string_lossy().eq_ignore_ascii_case(segment))?
            .path();
        current = next;
    }
    current.is_file().then_some(current)
}

fn discover_root_archives(
    root: &AssetRootEntry,
    lib: Option<&RadicleLibrary>,
) -> Vec<DiscoveredArchive> {
    let Ok(entries) = fs::read_dir(&root.path) else {
        return Vec::new();
    };
    let root_str = root.path.to_string_lossy().into_owned();
    let mut out = Vec::new();
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() || lowercase_extension(&path) != "ba2" {
            continue;
        }
        let file_name = path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or_default()
            .to_string();
        let is_official = lib
            .and_then(|l| l.policy_is_official_archive(&file_name).ok())
            .unwrap_or(false);
        out.push(DiscoveredArchive {
            path,
            file_name,
            root_path: root_str.clone(),
            root_layer: root.layer.label(),
            is_official,
        });
    }
    out
}

fn ba2_contains_entry(lib: Option<&RadicleLibrary>, ba2_path: &Path, target_key: &str) -> bool {
    let Some(lib) = lib else {
        return false;
    };
    let Ok(reader) = lib.ba2_open(ba2_path) else {
        return false;
    };
    for idx in 0..reader.entry_count() {
        if let Ok(entry) = reader.entry(idx) {
            if normalize_virtual_key(&entry.path) == target_key {
                return true;
            }
        }
    }
    false
}

pub(crate) fn build_merged_index(
    roots: &[AssetRootEntry],
    lib: Option<&RadicleLibrary>,
    max_entries: usize,
) -> MergedAssetIndex {
    build_merged_index_with_archives(roots, lib, max_entries, &[], |ba2_path, remaining| {
        read_ba2_entries_from_lib(lib, ba2_path, remaining)
    })
}

pub(crate) fn build_merged_index_with_archives<F>(
    roots: &[AssetRootEntry],
    lib: Option<&RadicleLibrary>,
    max_entries: usize,
    extra_archives: &[DiscoveredArchive],
    mut archive_lister: F,
) -> MergedAssetIndex
where
    F: FnMut(&Path, usize) -> Vec<ArchiveEntryStub>,
{
    let ordered = roots_by_priority(roots.to_vec());
    let mut buckets: BTreeMap<String, VirtualBucket> = BTreeMap::new();
    let mut archives: Vec<DiscoveredArchive> = Vec::new();
    let mut scanned = 0usize;
    let mut truncated = false;

    for root in &ordered {
        if !root.exists || scanned >= max_entries {
            continue;
        }
        if scan_root_into_buckets(
            root,
            lib,
            &mut buckets,
            &mut archives,
            &mut scanned,
            max_entries,
        ) {
            truncated = true;
        }
    }

    archives.extend(extra_archives.iter().cloned());

    for archive in &archives {
        if scanned >= max_entries {
            truncated = true;
            break;
        }
        let remaining = max_entries.saturating_sub(scanned);
        let entries = archive_lister(&archive.path, remaining);
        if entries.len() >= remaining && remaining > 0 {
            truncated = true;
        }
        for entry in entries {
            if scanned >= max_entries {
                truncated = true;
                break;
            }
            scanned += 1;
            insert_archive_entry(&mut buckets, archive, &entry);
        }
    }

    finalize_merged_index(buckets, truncated)
}

fn read_ba2_entries_from_lib(
    lib: Option<&RadicleLibrary>,
    ba2_path: &Path,
    remaining: usize,
) -> Vec<ArchiveEntryStub> {
    let Some(lib) = lib else {
        return Vec::new();
    };
    let Ok(reader) = lib.ba2_open(ba2_path) else {
        return Vec::new();
    };
    let count = reader.entry_count().min(remaining);
    let mut out = Vec::with_capacity(count);
    for idx in 0..count {
        if let Ok(entry) = reader.entry(idx) {
            out.push(ArchiveEntryStub {
                relative_path: entry.path,
                size: entry.unpacked_size,
            });
        }
    }
    out
}

fn scan_root_into_buckets(
    root: &AssetRootEntry,
    lib: Option<&RadicleLibrary>,
    buckets: &mut BTreeMap<String, VirtualBucket>,
    archives: &mut Vec<DiscoveredArchive>,
    scanned: &mut usize,
    max_entries: usize,
) -> bool {
    let mut stack = vec![(root.path.clone(), 0usize)];
    let root_str = root.path.to_string_lossy().into_owned();
    let loose_label = format_loose_label(&root.path, root.layer);
    let mut root_archives = Vec::new();

    while let Some((dir, depth)) = stack.pop() {
        let Ok(read_dir) = fs::read_dir(&dir) else {
            continue;
        };
        let mut children: Vec<PathBuf> = read_dir.flatten().map(|e| e.path()).collect();
        children.sort();
        for path in children {
            if *scanned >= max_entries {
                sort_and_append_archives(archives, root_archives);
                return true;
            }
            if path.is_dir() {
                if depth < MAX_SCAN_DEPTH {
                    stack.push((path, depth + 1));
                }
                continue;
            }
            if !path.is_file() {
                continue;
            }
            *scanned += 1;
            record_disk_file(
                root,
                &root_str,
                &loose_label,
                &path,
                lib,
                buckets,
                &mut root_archives,
            );
        }
    }

    sort_and_append_archives(archives, root_archives);
    false
}

fn sort_and_append_archives(out: &mut Vec<DiscoveredArchive>, mut root_archives: Vec<DiscoveredArchive>) {
    // Non-official mod archives override official game archives; within each tier sort deterministically.
    root_archives.sort_by(|a, b| {
        a.is_official
            .cmp(&b.is_official)
            .then_with(|| a.file_name.to_ascii_lowercase().cmp(&b.file_name.to_ascii_lowercase()))
    });
    out.extend(root_archives);
}

fn record_disk_file(
    root: &AssetRootEntry,
    root_str: &str,
    loose_label: &str,
    path: &Path,
    lib: Option<&RadicleLibrary>,
    buckets: &mut BTreeMap<String, VirtualBucket>,
    root_archives: &mut Vec<DiscoveredArchive>,
) {
    let rel = path
        .strip_prefix(&root.path)
        .unwrap_or(path)
        .to_string_lossy()
        .replace('\\', "/");
    let name = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or_default()
        .to_string();
    let ext = lowercase_extension(path);
    let category = classify_asset_path(&rel, &ext);
    let size = fs::metadata(path).map(|m| m.len()).unwrap_or(0);
    let is_ba2 = ext == "ba2";
    let is_official = if is_ba2 {
        lib.and_then(|l| l.policy_is_official_archive(&name).ok())
            .unwrap_or(false)
    } else {
        false
    };
    let full_path = path.to_string_lossy().into_owned();
    let key = normalize_virtual_key(&rel);

    let provider = AssetProvider {
        id: format!("{}::{rel}", root_str),
        kind: if is_ba2 { "archive" } else { "loose" },
        label: if is_ba2 { name.clone() } else { loose_label.to_string() },
        root_path: root_str.to_string(),
        root_layer: root.layer.label(),
        full_path: full_path.clone(),
        archive_path: None,
        size,
        priority: 0,
        is_official,
        is_winner: false,
    };

    buckets
        .entry(key)
        .or_insert_with(|| VirtualBucket {
            relative_path: rel,
            name: name.clone(),
            extension: ext,
            category,
            providers: Vec::new(),
        })
        .providers
        .push(provider);

    if is_ba2 {
        root_archives.push(DiscoveredArchive {
            path: path.to_path_buf(),
            file_name: name,
            root_path: root_str.to_string(),
            root_layer: root.layer.label(),
            is_official,
        });
    }
}

fn insert_archive_entry(
    buckets: &mut BTreeMap<String, VirtualBucket>,
    archive: &DiscoveredArchive,
    entry: &ArchiveEntryStub,
) {
    let rel = entry
        .relative_path
        .trim()
        .replace('\\', "/")
        .trim_start_matches('/')
        .to_string();
    if rel.is_empty() {
        return;
    }
    let key = normalize_virtual_key(&rel);
    let rel_path = Path::new(&rel);
    let name = rel_path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or(&rel)
        .to_string();
    let ext = lowercase_extension(rel_path);
    let category = classify_asset_path(&rel, &ext);
    let archive_path_str = archive.path.to_string_lossy().into_owned();

    let provider = AssetProvider {
        id: format!("{}::{rel}", archive_path_str),
        kind: "archive",
        label: archive.file_name.clone(),
        root_path: archive.root_path.clone(),
        root_layer: archive.root_layer,
        full_path: rel.clone(),
        archive_path: Some(archive_path_str),
        size: entry.size,
        priority: 0,
        is_official: archive.is_official,
        is_winner: false,
    };

    buckets
        .entry(key)
        .or_insert_with(|| VirtualBucket {
            relative_path: rel,
            name,
            extension: ext,
            category,
            providers: Vec::new(),
        })
        .providers
        .push(provider);
}

fn finalize_merged_index(
    buckets: BTreeMap<String, VirtualBucket>,
    truncated: bool,
) -> MergedAssetIndex {
    let mut items = Vec::with_capacity(buckets.len());
    let mut provider_count = 0usize;
    let mut conflict_count = 0usize;

    for (key, mut bucket) in buckets {
        if bucket.providers.is_empty() {
            continue;
        }
        provider_count += bucket.providers.len();
        if bucket.providers.len() > 1 {
            conflict_count += 1;
        }
        for (idx, provider) in bucket.providers.iter_mut().enumerate() {
            provider.priority = idx;
            provider.is_winner = idx == 0;
        }
        let winner = &bucket.providers[0];
        items.push(IndexedAsset {
            id: format!("vfs::{key}"),
            name: bucket.name,
            relative_path: bucket.relative_path,
            full_path: winner.full_path.clone(),
            archive_path: winner.archive_path.clone(),
            root_path: winner.root_path.clone(),
            category: bucket.category,
            extension: bucket.extension,
            size: winner.size,
            source: winner.kind,
            is_official: winner.is_official,
            providers: bucket.providers,
        });
    }

    MergedAssetIndex {
        items,
        truncated,
        provider_count,
        conflict_count,
    }
}

fn format_loose_label(root: &Path, layer: RootLayer) -> String {
    let folder = root
        .file_name()
        .and_then(|n| n.to_str())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| layer.label());
    format!("Loose ({folder})")
}

fn push_unique_root(
    roots: &mut Vec<AssetRootEntry>,
    seen: &mut HashSet<String>,
    path: PathBuf,
    layer: RootLayer,
) {
    let raw = path.to_string_lossy();
    let key = if cfg!(windows) { raw.to_ascii_lowercase() } else { raw.into_owned() };
    if key.is_empty() || !seen.insert(key) {
        return;
    }
    let exists = path.is_dir();
    let archive_count = if exists { count_ba2_files(&path) } else { 0 };
    roots.push(AssetRootEntry {
        path,
        kind: layer.label(),
        layer,
        exists,
        archive_count,
    });
}

fn count_ba2_files(dir: &Path) -> usize {
    let Ok(entries) = fs::read_dir(dir) else {
        return 0;
    };
    entries
        .flatten()
        .filter(|entry| lowercase_extension(&entry.path()) == "ba2")
        .count()
}

#[cfg(test)]
#[path = "assets_index_tests.rs"]
mod tests;
