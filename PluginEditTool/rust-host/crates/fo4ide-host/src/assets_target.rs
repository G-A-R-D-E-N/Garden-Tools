use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, RwLock};

use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::assets_extract::{
    build_text_preview_details, extract_asset_rpc, is_text_preview_ext, read_loose_text_preview,
};
use crate::assets_index::{
    asset_to_json, build_merged_index, build_merged_index_with_archives, classify_asset_path,
    init_category_counts, is_fomod_target, lowercase_extension, matches_asset_filter,
    resolve_fomod_mod_folder, resolve_roots, roots_by_priority, ArchiveEntryStub, AssetRootEntry,
    MergedAssetIndex, RootLayer, DEFAULT_LIST_LIMIT, MAX_LIST_LIMIT, MAX_SCAN_ENTRIES,
};
use crate::record_index::FileStamp;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{publish_lock, refuse_link};
use crate::write_guard::{is_path_writable_under, WriteGuardVerdict};

const MAX_BA2_INSPECT_ENTRIES: usize = 200;
const MAX_CACHE_SCAN_DEPTH: usize = 10;

#[derive(Debug, Clone, PartialEq, Eq)]
struct RootCacheKey {
    path: PathBuf,
    layer: RootLayer,
    exists: bool,
    archive_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct FileCacheKey {
    path: PathBuf,
    stamp: FileStamp,
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct AssetIndexCacheKey {
    env_generation: u64,
    radicle_loaded: bool,
    roots: Vec<RootCacheKey>,
    entries: Vec<FileCacheKey>,
    truncated: bool,
}

#[derive(Debug, Clone)]
struct CachedAssetIndex {
    generation: u64,
    key: AssetIndexCacheKey,
    index: Arc<MergedAssetIndex>,
}

#[derive(Debug, Default)]
struct AssetIndexCacheState {
    generation: u64,
    entry: Option<CachedAssetIndex>,
}

struct RootFileStamps {
    entries: Vec<FileCacheKey>,
    truncated: bool,
    scan_ok: bool,
}

#[derive(Debug, Clone)]
struct CachedAssetIndexResult {
    index: Arc<MergedAssetIndex>,
    skipped_archives: Vec<String>,
    partial: bool,
}

fn sorted_dir_paths(dir: &Path) -> (Vec<PathBuf>, bool) {
    let Ok(read_dir) = fs::read_dir(dir) else { return (Vec::new(), false); };
    let (mut paths, mut ok) = (Vec::new(), true);
    for entry in read_dir {
        match entry {
            Ok(e) => paths.push(e.path()),
            Err(_) => ok = false,
        }
    }
    paths.sort();
    (paths, ok)
}

fn collect_single_root_files(root_path: &Path, remaining: usize) -> (Vec<PathBuf>, bool, bool) {
    let (mut queue, mut root_files, mut scan_ok) = (vec![(root_path.to_path_buf(), 0usize)], Vec::new(), true);
    while let Some((dir, depth)) = queue.pop() {
        let (paths, dir_ok) = sorted_dir_paths(&dir);
        scan_ok &= dir_ok;
        for path in paths {
            if path.is_dir() && depth < MAX_CACHE_SCAN_DEPTH {
                queue.push((path, depth + 1));
                continue;
            }
            if !path.is_file() { continue; }
            if root_files.len() >= remaining { return (root_files, true, scan_ok); }
            root_files.push(path);
        }
    }
    (root_files, false, scan_ok)
}

fn collect_root_file_stamps(roots: &[AssetRootEntry], max_entries: usize) -> RootFileStamps {
    let (mut entries, mut truncated, mut scan_ok) = (Vec::new(), false, true);
    for root in roots_by_priority(roots.to_vec()) {
        if !root.exists { continue; }
        let remaining = max_entries.saturating_sub(entries.len());
        let (mut root_files, root_truncated, root_ok) = collect_single_root_files(&root.path, remaining);
        scan_ok &= root_ok;
        root_files.sort();
        for path in root_files {
            let stamp = FileStamp::capture(&path);
            scan_ok &= stamp.exists;
            entries.push(FileCacheKey { path, stamp });
        }
        if root_truncated { truncated = true; break; }
    }
    RootFileStamps { entries, truncated, scan_ok }
}

fn read_ba2_entries_checked(
    lib: &RadicleLibrary,
    ba2_path: &Path,
    remaining: usize,
) -> (Vec<ArchiveEntryStub>, bool) {
    let Ok(reader) = lib.ba2_open(ba2_path) else {
        return (Vec::new(), false);
    };
    let count = reader.entry_count().min(remaining);
    let mut out = Vec::with_capacity(count);
    let mut ok = true;
    for idx in 0..count {
        let Ok(entry) = reader.entry(idx) else {
            ok = false;
            continue;
        };
        out.push(ArchiveEntryStub {
            relative_path: entry.path,
            size: entry.unpacked_size,
        });
    }
    (out, ok)
}

pub struct AssetsTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    policy: OutputPolicy,
    index_cache: Mutex<AssetIndexCacheState>,
}

impl AssetsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        let policy = OutputPolicy::new(runtime.clone(), settings.clone());
        Self {
            runtime,
            settings,
            policy,
            index_cache: Mutex::new(AssetIndexCacheState::default()),
        }
    }

    fn build_cache_key_checked(&self, roots: &[AssetRootEntry]) -> (AssetIndexCacheKey, bool) {
        let env_generation = self.runtime.env_state.read().map(|g| g.generation).unwrap_or(0);
        let radicle_loaded = self.runtime.library.is_some();
        let root_keys = roots.iter().map(|r| RootCacheKey {
            path: r.path.clone(), layer: r.layer, exists: r.exists, archive_count: r.archive_count,
        }).collect();
        let stamps = collect_root_file_stamps(roots, MAX_SCAN_ENTRIES);
        let key = AssetIndexCacheKey {
            env_generation, radicle_loaded, roots: root_keys, entries: stamps.entries, truncated: stamps.truncated,
        };
        (key, stamps.scan_ok)
    }

    #[cfg(test)]
    fn build_cache_key(&self, roots: &[AssetRootEntry]) -> AssetIndexCacheKey {
        self.build_cache_key_checked(roots).0
    }

    fn publish_cached_index(
        &self,
        generation: u64,
        key: AssetIndexCacheKey,
        built: Arc<MergedAssetIndex>,
    ) -> Arc<MergedAssetIndex> {
        let mut state = self.index_cache.lock().expect("assets index cache lock poisoned");
        let cached_gen = state.entry.as_ref().map_or(0, |c| c.generation);
        if generation >= cached_gen {
            state.generation = generation.max(state.generation);
            state.entry = Some(CachedAssetIndex {
                generation,
                key,
                index: built.clone(),
            });
            built
        } else if let Some(entry) = state.entry.as_ref().filter(|entry| entry.key == key) {
            entry.index.clone()
        } else {
            built
        }
    }

    fn cached_merged_index_report(&self, roots: &[AssetRootEntry], refresh: bool) -> CachedAssetIndexResult {
        let Some(lib) = self.runtime.library.as_ref() else {
            return self.cached_merged_index_using(roots, refresh, || {
                (build_merged_index(roots, None, MAX_SCAN_ENTRIES), Vec::new())
            });
        };
        self.cached_merged_index_with_report(roots, refresh, |p, rem| read_ba2_entries_checked(lib, p, rem))
    }

    #[cfg(test)]
    fn cached_merged_index(&self, roots: &[AssetRootEntry], refresh: bool) -> Arc<MergedAssetIndex> {
        self.cached_merged_index_report(roots, refresh).index
    }

    fn cached_merged_index_with_report<F>(&self, roots: &[AssetRootEntry], refresh: bool, mut archive_lister: F) -> CachedAssetIndexResult
    where
        F: FnMut(&Path, usize) -> (Vec<ArchiveEntryStub>, bool),
    {
        self.cached_merged_index_using(roots, refresh, || {
            let mut skipped_archives = Vec::new();
            let index = build_merged_index_with_archives(
                roots, self.runtime.library.as_ref(), MAX_SCAN_ENTRIES, &[],
                |ba2_path, remaining| {
                    let (entries, ok) = archive_lister(ba2_path, remaining);
                    if !ok {
                        let label = ba2_path.to_string_lossy().into_owned();
                        if !skipped_archives.contains(&label) { skipped_archives.push(label); }
                    }
                    entries
                },
            );
            (index, skipped_archives)
        })
    }

    #[cfg(test)]
    fn cached_merged_index_with<F>(&self, roots: &[AssetRootEntry], refresh: bool, archive_lister: F) -> Arc<MergedAssetIndex>
    where
        F: FnMut(&Path, usize) -> (Vec<ArchiveEntryStub>, bool),
    {
        self.cached_merged_index_with_report(roots, refresh, archive_lister).index
    }

    fn cached_merged_index_using<F>(&self, roots: &[AssetRootEntry], refresh: bool, build_fn: F) -> CachedAssetIndexResult
    where
        F: FnOnce() -> (MergedAssetIndex, Vec<String>),
    {
        let (candidate_key, pre_scan_ok) = self.build_cache_key_checked(roots);
        let current_gen = {
            let mut state = self.index_cache.lock().expect("assets index cache lock poisoned");
            if !refresh && pre_scan_ok {
                if let Some(entry) = state.entry.as_ref().filter(|e| e.key == candidate_key) {
                    return CachedAssetIndexResult { index: entry.index.clone(), skipped_archives: Vec::new(), partial: false };
                }
            }
            state.generation = state.generation.wrapping_add(1).max(1);
            state.generation
        };

        let (built_index, skipped_archives) = build_fn();
        let built = Arc::new(built_index);
        let (post_key, post_scan_ok) = self.build_cache_key_checked(roots);
        let cacheable = skipped_archives.is_empty() && pre_scan_ok && post_scan_ok && post_key == candidate_key;
        let partial = !skipped_archives.is_empty() || !pre_scan_ok || !post_scan_ok;
        let index = if cacheable { self.publish_cached_index(current_gen, candidate_key, built) } else { built };
        CachedAssetIndexResult { index, skipped_archives, partial }
    }

    fn get_asset_roots(&self) -> Value {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let roots = resolve_roots(&self.runtime, &cfg);
        let rows: Vec<Value> = roots
            .iter()
            .map(|root| {
                json!({
                    "path": root.path.to_string_lossy(),
                    "kind": root.kind,
                    "exists": root.exists,
                    "archiveCount": root.archive_count,
                })
            })
            .collect();
        json!({
            "roots": rows,
            "radicleLoaded": self.runtime.library.is_some(),
            "officialPolicyAvailable": self.runtime.library.as_ref().is_some_and(RadicleLibrary::supports_assets),
        })
    }

    fn list_assets(&self, args: &[Value]) -> Value {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let roots = resolve_roots(&self.runtime, &cfg);
        let refresh = bool_arg(args, 4);
        let report = self.cached_merged_index_report(&roots, refresh);
        build_list_assets_json(args, &roots, &report)
    }

    fn extract_ba2_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive_raw = string_arg(args, 0).trim();
        let inner_raw = string_arg(args, 1).trim();
        let output_dir_raw = string_arg(args, 2).trim();
        let overwrite = bool_arg(args, 3);
        let allow_override = bool_arg(args, 4);

        if archive_raw.is_empty() || inner_raw.is_empty() {
            return Err(RpcError::new(
                "InvalidArguments",
                "archivePath and innerPath are required",
            ));
        }

        let output_dir = self.resolve_allowed_output_dir(output_dir_raw)?;
        let lib = self.require_radicle()?;
        let sanitized = lib
            .ba2_sanitize_relative_path(inner_raw)
            .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
        if sanitized.trim().is_empty() {
            return Err(RpcError::new(
                "InvalidArchivePath",
                "Sanitized archive path is empty",
            ));
        }

        let final_output = output_dir.join(sanitized.replace('\\', "/"));
        if !is_path_writable_under(&final_output, &output_dir) {
            return Err(RpcError::new(
                "PathTraversalBlocked",
                "Refusing to extract outside the target output directory",
            ));
        }

        let verdict = self.check_write_guard(&final_output, allow_override)?;
        if let Some(parent) = final_output.parent() {
            fs::create_dir_all(parent).map_err(|e| {
                RpcError::new(
                    "ExtractIoError",
                    format!("Could not create directory {}: {e}", parent.display()),
                )
            })?;
        }
        refuse_link(&final_output)?;
        let _lock = publish_lock();
        lib.ba2_extract_file(Path::new(archive_raw), &sanitized, &final_output, overwrite)
            .map_err(|e| RpcError::new("Ba2ExtractFailed", e.to_string()))?;

        Ok(json!({
            "ok": true,
            "archivePath": archive_raw,
            "innerPath": sanitized,
            "outputPath": final_output.to_string_lossy(),
            "writeGuard": verdict.to_json(),
        }))
    }

    fn inspect_asset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let asset_path = string_arg(args, 0).trim();
        let archive_path = string_arg(args, 1).trim();
        let entry_filter = string_arg(args, 2).trim();
        if asset_path.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Asset path is required"));
        }

        let path_obj = Path::new(asset_path);
        let ext = lowercase_extension(path_obj);
        let category = classify_asset_path(asset_path, &ext);

        if archive_path.is_empty() && ext == "ba2" {
            let filter_opt = (!entry_filter.is_empty()).then_some(entry_filter);
            return self.inspect_ba2_archive(path_obj, filter_opt);
        }
        if archive_path.is_empty() && is_fomod_target(path_obj) {
            return self.inspect_fomod(path_obj);
        }

        if archive_path.is_empty() && is_text_preview_ext(&ext) {
            let (size, details) = read_loose_text_preview(path_obj)?;
            return Ok(json!({
                "path": asset_path,
                "archivePath": Value::Null,
                "source": "loose",
                "category": category,
                "extension": ext,
                "size": size,
                "inspector": "text_preview",
                "details": details,
            }));
        }

        if archive_path.is_empty() && (!needs_radicle_byte_inspection(&ext) || self.runtime.library.is_none()) {
            let meta = fs::metadata(path_obj).map_err(|e| {
                RpcError::new(
                    "AssetReadError",
                    format!("Could not stat {}: {e}", path_obj.display()),
                )
            })?;
            let details = if self.runtime.library.is_none() && needs_radicle_byte_inspection(&ext) {
                json!({
                    "byteLength": meta.len(),
                    "message": "radicle.dll is not loaded; showing file metadata only",
                })
            } else {
                json!({ "byteLength": meta.len() })
            };
            return Ok(json!({
                "path": asset_path,
                "archivePath": Value::Null,
                "source": "loose",
                "category": category,
                "extension": ext,
                "size": meta.len(),
                "inspector": "metadata",
                "details": details,
            }));
        }

        let (bytes, source) = if !archive_path.is_empty() {
            let lib = self.require_radicle()?;
            let data = lib
                .ba2_extract_bytes(Path::new(archive_path), asset_path)
                .map_err(|e| RpcError::new("Ba2ReadFailed", e.to_string()))?;
            (data, "archive")
        } else {
            let data = fs::read(path_obj).map_err(|e| {
                RpcError::new(
                    "AssetReadError",
                    format!("Could not read {}: {e}", path_obj.display()),
                )
            })?;
            (data, "loose")
        };

        let size = bytes.len() as u64;
        let (inspector, details) = if is_text_preview_ext(&ext) {
            ("text_preview", build_text_preview_details(&bytes))
        } else {
            self.run_radicle_inspector(&ext, &bytes)?
        };
        Ok(json!({
            "path": asset_path,
            "archivePath": if archive_path.is_empty() { Value::Null } else { json!(archive_path) },
            "source": source,
            "category": category,
            "extension": ext,
            "size": size,
            "inspector": inspector,
            "details": details,
        }))
    }

    fn inspect_ba2_archive(
        &self,
        path: &Path,
        entry_filter: Option<&str>,
    ) -> Result<Value, RpcError> {
        let meta = fs::metadata(path).map_err(|e| {
            RpcError::new(
                "AssetReadError",
                format!("Could not stat {}: {e}", path.display()),
            )
        })?;
        let file_name = path
            .file_name()
            .and_then(|n| n.to_str())
            .unwrap_or_default();
        let Some(lib) = self.runtime.library.as_ref() else {
            return Ok(json!({
                "path": path.to_string_lossy(),
                "source": "loose",
                "category": "ba2",
                "extension": "ba2",
                "size": meta.len(),
                "inspector": "unavailable",
                "details": { "message": "radicle.dll is not loaded; BA2 entry listing requires Radicle" },
            }));
        };
        let summary = lib
            .ba2_list_entries(path, entry_filter, MAX_BA2_INSPECT_ENTRIES)
            .map_err(|e| RpcError::new("Ba2InspectFailed", e.to_string()))?;
        let is_official = lib.policy_is_official_archive(file_name).unwrap_or(false);
        let entries: Vec<Value> = summary
            .entries
            .iter()
            .map(|entry| {
                json!({
                    "path": entry.path,
                    "unpackedSize": entry.unpacked_size,
                    "width": entry.width,
                    "height": entry.height,
                })
            })
            .collect();
        Ok(json!({
            "path": path.to_string_lossy(),
            "source": "loose",
            "category": "ba2",
            "extension": "ba2",
            "size": meta.len(),
            "inspector": "radicle_ba2",
            "details": {
                "kind": summary.kind,
                "version": summary.version,
                "entryCount": summary.entry_count,
                "totalEntries": summary.entry_count,
                "totalMatched": summary.total_matched,
                "returned": entries.len(),
                "truncated": summary.truncated,
                "isOfficial": is_official,
                "entries": entries,
            },
        }))
    }

    fn inspect_fomod(&self, path: &Path) -> Result<Value, RpcError> {
        let mod_folder = resolve_fomod_mod_folder(path);
        let lib = self.require_radicle()?;
        let doc_json = lib
            .fomod_read_folder_json(&mod_folder)
            .map_err(|e| RpcError::new("FomodReadFailed", e.to_string()))?;
        let validation_json = lib.fomod_validate_json(&mod_folder, None).ok();
        let parsed_doc: Value = serde_json::from_str(&doc_json).unwrap_or(Value::String(doc_json));
        let parsed_validation = validation_json
            .map(|s| serde_json::from_str(&s).unwrap_or(Value::String(s)))
            .unwrap_or(Value::Null);
        Ok(json!({
            "path": path.to_string_lossy(),
            "source": "loose",
            "category": "fomod",
            "extension": lowercase_extension(path),
            "size": fs::metadata(path).map(|m| m.len()).unwrap_or(0),
            "inspector": "radicle_fomod",
            "details": {
                "modFolder": mod_folder.to_string_lossy(),
                "document": parsed_doc,
                "validation": parsed_validation,
            },
        }))
    }

    fn run_radicle_inspector(&self, ext: &str, bytes: &[u8]) -> Result<(&'static str, Value), RpcError> {
        let Some(lib) = self.runtime.library.as_ref() else {
            return Ok((
                "metadata",
                json!({ "message": "radicle.dll is not loaded; showing file metadata only" }),
            ));
        };
        match ext {
            "nif" => inspect_nif_json(lib, bytes),
            "hkx" => inspect_hkx_json(lib, bytes),
            "bgsm" | "bgem" => inspect_material_json(lib, bytes),
            "wav" | "xwm" | "fuz" => inspect_audio_json(lib, bytes),
            _ => Ok(("metadata", json!({ "byteLength": bytes.len() }))),
        }
    }

    fn get_official_policy(&self, args: &[Value]) -> Value {
        let include_ae = bool_arg(args, 0);
        let Some(lib) = self.runtime.library.as_ref() else {
            return json!({
                "available": false,
                "includeAe": include_ae,
                "officialMasterPlugins": [],
                "officialArchiveStems": [],
            });
        };
        let masters = lib.policy_official_master_plugins(include_ae).unwrap_or_default();
        let stems = lib.policy_official_archive_stems(include_ae).unwrap_or_default();
        json!({
            "available": !masters.is_empty() || !stems.is_empty(),
            "includeAe": include_ae,
            "officialMasterPlugins": masters,
            "officialArchiveStems": stems,
        })
    }

    fn require_radicle(&self) -> Result<&RadicleLibrary, RpcError> {
        self.policy.require_radicle()
    }

    fn resolve_allowed_output_dir(&self, explicit: &str) -> Result<PathBuf, RpcError> {
        self.policy.resolve_output_dir(explicit)
    }

    fn check_write_guard(
        &self,
        target: &Path,
        allow_override: bool,
    ) -> Result<WriteGuardVerdict, RpcError> {
        self.policy.check_write_guard(target, allow_override)
    }
}

impl RpcTarget for AssetsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetAssetRoots" => Ok(self.get_asset_roots()),
            "ListAssets" => Ok(self.list_assets(args)),
            "ExtractBa2File" => self.extract_ba2_file(args),
            "ExtractAsset" => extract_asset_rpc(&self.policy, &self.runtime, &self.settings, args),
            "InspectAsset" => self.inspect_asset(args),
            "GetOfficialPolicy" => Ok(self.get_official_policy(args)),
            _ => Err(RpcError::unknown_method("assets", method)),
        }
    }
}

fn build_list_assets_json(
    args: &[Value],
    roots: &[AssetRootEntry],
    report: &CachedAssetIndexResult,
) -> Value {
    let category_filter = string_arg(args, 0).trim().to_ascii_lowercase();
    let query = string_arg(args, 1).trim().to_ascii_lowercase();
    let limit = args
        .get(2)
        .and_then(Value::as_u64)
        .map(|n| (n as usize).clamp(1, MAX_LIST_LIMIT))
        .unwrap_or(DEFAULT_LIST_LIMIT);
    let conflicts_only = bool_arg(args, 3);
    let merged = &report.index;

    let mut counts = init_category_counts();
    for item in &merged.items {
        *counts.entry("all").or_insert(0) += 1;
        *counts.entry(item.category).or_insert(0) += 1;
    }

    let mut matched_total = 0usize;
    let mut filtered = Vec::new();
    for item in &merged.items {
        if matches_asset_filter(item, &category_filter, &query, conflicts_only) {
            matched_total += 1;
            if filtered.len() < limit {
                filtered.push(asset_to_json(item));
            }
        }
    }

    json!({
        "roots": roots.iter().map(|r| r.path.to_string_lossy().into_owned()).collect::<Vec<_>>(),
        "total": matched_total,
        "returned": filtered.len(),
        "truncated": merged.truncated || matched_total > filtered.len(),
        "partial": report.partial,
        "skippedArchives": report.skipped_archives,
        "conflictCount": merged.conflict_count,
        "providerCount": merged.provider_count,
        "categoryCounts": counts,
        "items": filtered,
    })
}

fn needs_radicle_byte_inspection(ext: &str) -> bool {
    matches!(ext, "nif" | "hkx" | "bgsm" | "bgem" | "wav" | "xwm" | "fuz")
}

fn inspect_nif_json(lib: &RadicleLibrary, bytes: &[u8]) -> Result<(&'static str, Value), RpcError> {
    let info = lib
        .inspect_nif_bytes(bytes)
        .map_err(|e| RpcError::new("NifInspectFailed", e.to_string()))?;
    let shapes: Vec<Value> = info
        .shapes
        .iter()
        .map(|s| json!({ "name": s.name, "vertexCount": s.vertex_count, "material": s.material }))
        .collect();
    Ok((
        "radicle_nif",
        json!({
            "fileVersion": info.file_version,
            "userVersion": info.user_version,
            "blockCount": info.block_count,
            "hasSkin": info.has_skin,
            "nodeCount": info.node_count,
            "shapeCount": info.shape_count,
            "collisionCount": info.collision_count,
            "lightCount": info.light_count,
            "shapes": shapes,
            "auditLines": info.audit_lines,
        }),
    ))
}

fn inspect_hkx_json(lib: &RadicleLibrary, bytes: &[u8]) -> Result<(&'static str, Value), RpcError> {
    let info = lib
        .inspect_hkx_bytes(bytes)
        .map_err(|e| RpcError::new("HkxInspectFailed", e.to_string()))?;
    Ok((
        "radicle_hkx",
        json!({
            "skeletonName": info.skeleton_name,
            "boneCount": info.bone_count,
            "animationClass": info.animation_class,
            "animationDuration": info.animation_duration,
            "animationFrames": info.animation_frames,
            "animationTracks": info.animation_tracks,
            "motionKind": info.motion_kind,
            "motionDuration": info.motion_duration,
            "projectCharacterCount": info.project_character_count,
            "characterAnimationCount": info.character_animation_count,
        }),
    ))
}

fn inspect_material_json(
    lib: &RadicleLibrary,
    bytes: &[u8],
) -> Result<(&'static str, Value), RpcError> {
    let info = lib
        .inspect_material_bytes(bytes)
        .map_err(|e| RpcError::new("MaterialInspectFailed", e.to_string()))?;
    let parsed: Value = serde_json::from_str(&info.json).unwrap_or(Value::String(info.json));
    Ok((
        "radicle_material",
        json!({
            "format": info.format,
            "version": info.version,
            "fieldCount": info.field_count,
            "fields": parsed,
        }),
    ))
}

fn inspect_audio_json(
    lib: &RadicleLibrary,
    bytes: &[u8],
) -> Result<(&'static str, Value), RpcError> {
    let info = lib
        .inspect_audio_bytes(bytes)
        .map_err(|e| RpcError::new("AudioInspectFailed", e.to_string()))?;
    Ok((
        "radicle_audio",
        json!({
            "container": info.container,
            "sampleRate": info.sample_rate,
            "channels": info.channels,
            "bitsPerSample": info.bits_per_sample,
            "pcmBytes": info.pcm_bytes,
            "durationSeconds": info.duration_seconds,
            "badPackets": info.bad_packets,
            "isPcmWav": info.is_pcm_wav,
        }),
    ))
}


#[cfg(test)]
#[path = "assets_target_tests.rs"]
mod tests;
