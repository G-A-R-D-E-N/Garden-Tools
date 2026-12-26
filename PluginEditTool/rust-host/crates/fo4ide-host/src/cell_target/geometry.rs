use std::cmp::Reverse;
use std::collections::{BTreeMap, HashMap, VecDeque};
use std::fs;
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex, OnceLock};
use std::time::Instant;

use radicle_ffi::hkx::AssetStack;
use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::asset_stack_cache::{StackCache, StackKey};
use crate::assets_index::{resolve_roots, roots_by_priority};
use crate::nif_collision::plain_json;
use crate::preview_target::encode_base64;
use crate::rpc::{string_arg, RpcError};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

const MAX_BATCH_MODELS: usize = 256;
const CELL_TEXTURE_MAX_PIXELS: u64 = 1024 * 1024;
const MAX_TEXTURE_CACHE_ENTRIES: usize = 256;
const MAX_TEXTURE_CACHE_BYTES: usize = 96 * 1024 * 1024;

type TextureCacheKey = (Vec<PathBuf>, String);

struct CellTextureCache {
    max_entries: usize,
    max_bytes: usize,
    total_bytes: usize,
    entries: HashMap<TextureCacheKey, String>,
    order: VecDeque<TextureCacheKey>,
}

impl CellTextureCache {
    fn new(max_entries: usize, max_bytes: usize) -> Self {
        Self {
            max_entries,
            max_bytes,
            total_bytes: 0,
            entries: HashMap::new(),
            order: VecDeque::new(),
        }
    }

    fn get(&self, key: &TextureCacheKey) -> Option<String> {
        self.entries.get(key).cloned()
    }

    fn insert(&mut self, key: TextureCacheKey, value: String) {
        let size = value.len();
        if size > self.max_bytes || self.max_entries == 0 {
            return;
        }
        if let Some(prev) = self.entries.insert(key.clone(), value) {
            self.total_bytes = self.total_bytes.saturating_sub(prev.len());
            self.order.retain(|existing| existing != &key);
        }
        self.total_bytes += size;
        self.order.push_back(key);
        while self.entries.len() > self.max_entries || self.total_bytes > self.max_bytes {
            let Some(oldest) = self.order.pop_front() else {
                break;
            };
            if let Some(removed) = self.entries.remove(&oldest) {
                self.total_bytes = self.total_bytes.saturating_sub(removed.len());
            }
        }
    }
}

static CELL_TEXTURE_CACHE: OnceLock<Mutex<CellTextureCache>> = OnceLock::new();

fn cell_texture_cache() -> &'static Mutex<CellTextureCache> {
    CELL_TEXTURE_CACHE.get_or_init(|| {
        Mutex::new(CellTextureCache::new(
            MAX_TEXTURE_CACHE_ENTRIES,
            MAX_TEXTURE_CACHE_BYTES,
        ))
    })
}

#[derive(Default)]
pub(crate) struct CellGeoProgress {
    pub(crate) done: AtomicUsize,
    pub(crate) total: AtomicUsize,
}

impl CellGeoProgress {
    pub(crate) fn reset(&self, total: usize) {
        self.done.store(0, Ordering::Release);
        self.total.store(total, Ordering::Release);
    }

    pub(crate) fn finish_one(&self) {
        self.done.fetch_add(1, Ordering::Release);
    }

    pub(crate) fn snapshot_json(&self) -> Value {
        json!({
            "done": self.done.load(Ordering::Acquire),
            "total": self.total.load(Ordering::Acquire),
        })
    }
}

pub(crate) fn asset_roots_for_runtime(runtime: &RadicleRuntime) -> Vec<PathBuf> {
    let cfg = Settings::default();
    let resolved = resolve_roots(runtime, &cfg);
    roots_by_priority(resolved)
        .into_iter()
        .filter(|r| r.exists)
        .map(|r| r.path)
        .collect()
}

/// One list, last wins: official, then creation club, then mods; within a group, roots listed first win.
pub(crate) fn discover_ba2_archives(lib: &RadicleLibrary, roots: &[PathBuf]) -> Result<Vec<PathBuf>, RadicleError> {
    order_ba2_archives(roots, |name| {
        if lib.policy_is_creation_club_archive(name)? {
            Ok(ArchiveGroup::CreationClub)
        } else if lib.policy_is_official_archive(name)? {
            Ok(ArchiveGroup::Official)
        } else {
            Ok(ArchiveGroup::Mod)
        }
    })
}

#[derive(PartialEq, Eq, PartialOrd, Ord)]
enum ArchiveGroup {
    Official,
    CreationClub,
    Mod,
}

fn order_ba2_archives(
    roots: &[PathBuf],
    group_of: impl Fn(&str) -> Result<ArchiveGroup, RadicleError>,
) -> Result<Vec<PathBuf>, RadicleError> {
    let mut archives = Vec::new();
    for (root_rank, root) in roots.iter().enumerate() {
        let Ok(entries) = fs::read_dir(root) else {
            continue;
        };
        for path in entries.flatten().map(|e| e.path()) {
            let is_ba2 = path.is_file()
                && path
                    .extension()
                    .and_then(|e| e.to_str())
                    .is_some_and(|e| e.eq_ignore_ascii_case("ba2"));
            if !is_ba2 {
                continue;
            }
            let name = path.file_name().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
            archives.push((group_of(name.as_str())?, Reverse(root_rank), name, path));
        }
    }
    archives.sort();
    Ok(archives.into_iter().map(|(_, _, _, path)| path).collect())
}

static ASSET_STACKS: StackCache<AssetStack> = StackCache::new();

/// Opening reads every archive's index, so stacks are shared until the roots or an archive change.
pub(crate) fn open_asset_stack(lib: &RadicleLibrary, roots: &[PathBuf]) -> Result<Arc<AssetStack>, RpcError> {
    if roots.is_empty() {
        return Err(RpcError::new(
            "NoAllowedRoots",
            "Load a Fallout 4 Data folder or MO2 profile before reading assets",
        ));
    }
    let failed = |e: RadicleError| RpcError::new("AssetStackFailed", e.to_string());
    let archives = discover_ba2_archives(lib, roots).map_err(failed)?;
    open_shared_stack(lib, roots, &archives).map_err(failed)
}

pub(crate) fn open_shared_stack(
    lib: &RadicleLibrary,
    roots: &[PathBuf],
    archives: &[PathBuf],
) -> Result<Arc<AssetStack>, RadicleError> {
    ASSET_STACKS.get_or_open(StackKey::new(roots, archives), || lib.asset_stack_open(roots, archives))
}

pub(crate) fn normalize_asset_rel_path(raw: &str, default_prefix: &str) -> String {
    let cleaned = raw
        .trim()
        .replace('\\', "/")
        .trim_start_matches('/')
        .to_string();
    if cleaned.is_empty() || default_prefix.is_empty() {
        return cleaned;
    }
    let lower = cleaned.to_ascii_lowercase();
    let prefix_lower = default_prefix.to_ascii_lowercase();
    if lower.starts_with(&prefix_lower) {
        cleaned
    } else {
        format!("{default_prefix}{cleaned}")
    }
}

pub(crate) fn is_safe_rel_asset_path(rel: &str) -> bool {
    let raw = rel.trim();
    if raw.is_empty() || raw.starts_with('/') || raw.starts_with('\\') {
        return false;
    }
    let bytes = raw.as_bytes();
    if (bytes.len() >= 2 && bytes[0].is_ascii_alphabetic() && bytes[1] == b':') || raw.contains(':') {
        return false;
    }
    let trimmed = raw.replace('\\', "/");
    let path = Path::new(&trimmed);
    if path.is_absolute() {
        return false;
    }
    path.components()
        .all(|c| matches!(c, Component::Normal(_)))
}

pub(crate) fn read_loose_case_insensitive(root: &Path, rel: &str) -> Option<Vec<u8>> {
    let cleaned = rel.trim().replace('\\', "/");
    if !is_safe_rel_asset_path(&cleaned) {
        return None;
    }
    let root_canon = fs::canonicalize(root).ok()?;
    let direct = root.join(&cleaned);
    if direct.is_file() {
        let direct_canon = fs::canonicalize(&direct).ok()?;
        if !direct_canon.starts_with(&root_canon) {
            return None;
        }
        return fs::read(&direct_canon).ok();
    }
    let mut current = root.to_path_buf();
    for segment in cleaned.split('/').filter(|s| !s.is_empty()) {
        let entries = fs::read_dir(&current).ok()?;
        let next = entries
            .flatten()
            .find(|entry| entry.file_name().to_string_lossy().eq_ignore_ascii_case(segment))?
            .path();
        current = next;
    }
    if !current.is_file() {
        return None;
    }
    let current_canon = fs::canonicalize(&current).ok()?;
    if !current_canon.starts_with(&root_canon) {
        return None;
    }
    fs::read(&current_canon).ok()
}

pub(crate) fn read_stack_asset(
    stack: Option<&AssetStack>,
    roots: &[PathBuf],
    rel_path: &str,
    default_prefix: &str,
) -> Result<Vec<u8>, String> {
    let raw = rel_path.trim();
    if raw.is_empty() {
        return Err("Asset path is empty".to_string());
    }
    if !is_safe_rel_asset_path(raw) {
        return Err(format!(
            "Asset path is not allowed: {}",
            raw.replace('\\', "/")
        ));
    }
    let normalized = normalize_asset_rel_path(raw, "");
    if normalized.is_empty() {
        return Err("Asset path is empty".to_string());
    }
    let prefixed = normalize_asset_rel_path(&normalized, default_prefix);
    let mut candidates = vec![normalized.clone()];
    if !prefixed.eq_ignore_ascii_case(&normalized) {
        candidates.push(prefixed);
    }

    for candidate in &candidates {
        if let Some(s) = stack {
            if let Ok(Some((bytes, _))) = s.read(candidate) {
                return Ok(bytes);
            }
        }
        for root in roots {
            if let Some(bytes) = read_loose_case_insensitive(root, candidate) {
                return Ok(bytes);
            }
        }
    }
    Err(format!("Asset not found: {normalized}"))
}

pub(crate) fn decode_nif_geometry_json(
    lib: &RadicleLibrary,
    bytes: &[u8],
    stack: Option<&AssetStack>,
) -> Result<String, RadicleError> {
    lib.nif_open(bytes)?.geometry_json(stack)
}

// Constraint: each value is already JSON text, so it is spliced in without being parsed again.
fn batch_payload(geometry: &BTreeMap<String, String>, timings: &Value) -> String {
    let size: usize = geometry.iter().map(|(k, v)| k.len() + v.len() + 4).sum();
    let mut out = String::with_capacity(size + 128);
    out.push_str(&format!("{{\"count\":{},\"geometry\":{{", geometry.len()));
    for (index, (path, entry)) in geometry.iter().enumerate() {
        if index > 0 {
            out.push(',');
        }
        out.push_str(&Value::from(path.as_str()).to_string());
        out.push(':');
        out.push_str(entry);
    }
    out.push_str(&format!("}},\"timings\":{timings}}}"));
    out
}

pub(crate) fn parse_model_paths_arg(arg: Option<&Value>) -> Result<Vec<String>, RpcError> {
    let parsed: Value = match arg {
        Some(Value::String(raw)) => serde_json::from_str(raw)
            .map_err(|e| RpcError::new("InvalidArgument", format!("model paths JSON is invalid: {e}")))?,
        Some(v @ Value::Array(_)) => v.clone(),
        Some(Value::Null) | None => {
            return Err(RpcError::new("InvalidArgument", "model paths array is required"));
        }
        _ => {
            return Err(RpcError::new(
                "InvalidArgument",
                "model paths must be a JSON array or JSON array string",
            ));
        }
    };
    let arr = parsed
        .as_array()
        .ok_or_else(|| RpcError::new("InvalidArgument", "model paths must be a JSON array"))?;
    if arr.len() > MAX_BATCH_MODELS {
        return Err(RpcError::new(
            "InvalidArgument",
            format!("at most {MAX_BATCH_MODELS} model paths are read per call, got {}", arr.len()),
        ));
    }
    let mut out = Vec::with_capacity(arr.len());
    for item in arr {
        if let Some(s) = item.as_str() {
            let trimmed = s.trim();
            if !trimmed.is_empty() {
                out.push(trimmed.to_string());
            }
        }
    }
    Ok(out)
}

pub(crate) fn decode_dds_data_url(lib: &RadicleLibrary, bytes: &[u8]) -> Result<String, String> {
    let decoded = lib
        .decode_dds_to_png_capped(bytes, CELL_TEXTURE_MAX_PIXELS)
        .map_err(|e| e.to_string())?;
    Ok(format!("data:image/png;base64,{}", encode_base64(&decoded.png_bytes)))
}

pub(crate) fn get_geometry_batch(
    runtime: &RadicleRuntime,
    geo_progress: &CellGeoProgress,
    args: &[Value],
) -> Result<Value, RpcError> {
    let paths = parse_model_paths_arg(args.first())?;
    if paths.is_empty() {
        geo_progress.reset(0);
        let payload = json!({ "count": 0, "geometry": {} });
        return Ok(Value::String(payload.to_string()));
    }

    let Some(lib) = runtime.library.as_ref() else {
        return Err(RpcError::new(
            "RadicleUnavailable",
            "radicle.dll is not loaded; geometry decoding requires Radicle C ABI",
        ));
    };

    let start = Instant::now();
    let roots = asset_roots_for_runtime(runtime);
    if roots.is_empty() {
        return Err(RpcError::new(
            "EnvironmentNotLoaded",
            "Load a Fallout 4 Data folder or MO2 profile before loading cell geometry",
        ));
    }

    geo_progress.reset(paths.len());
    let stack = match open_asset_stack(lib, &roots) {
        Ok(stack) => Some(stack),
        Err(err) => {
            tracing::warn!(error = %err.message, "Asset stack unavailable; reading loose geometry files only");
            None
        }
    };
    let mut geometry = BTreeMap::new();
    let mut read_ms = 0u64;
    let mut decode_ms = 0u64;

    for rel in &paths {
        let t_read = Instant::now();
        let bytes = read_stack_asset(stack.as_deref(), &roots, rel, "meshes/");
        read_ms += t_read.elapsed().as_millis() as u64;

        let entry = match bytes {
            Ok(data) => {
                let t_dec = Instant::now();
                let decoded = decode_nif_geometry_json(lib, &data, stack.as_deref());
                decode_ms += t_dec.elapsed().as_millis() as u64;
                match decoded {
                    Ok(text) => text,
                    Err(err) => json!({ "error": err.to_string() }).to_string(),
                }
            }
            Err(msg) => json!({ "error": msg }).to_string(),
        };
        geometry.insert(rel.clone(), entry);
        geo_progress.finish_one();
    }

    let timings = json!({
        "totalMs": start.elapsed().as_millis() as u64,
        "readMs": read_ms,
        "decodeMs": decode_ms,
    });
    Ok(Value::String(batch_payload(&geometry, &timings)))
}

pub(crate) fn get_geometry_batch_progress(geo_progress: &CellGeoProgress) -> Result<Value, RpcError> {
    Ok(Value::String(geo_progress.snapshot_json().to_string()))
}

pub(crate) fn get_cell_texture(runtime: &RadicleRuntime, args: &[Value]) -> Result<Value, RpcError> {
    let rel_tex = string_arg(args, 1).trim();
    if rel_tex.is_empty() {
        return Ok(Value::String(String::new()));
    }
    let Some(lib) = runtime.library.as_ref() else {
        return Ok(Value::String(String::new()));
    };
    let roots = asset_roots_for_runtime(runtime);
    if roots.is_empty() {
        return Ok(Value::String(String::new()));
    }
    let cache_key = is_safe_rel_asset_path(rel_tex).then(|| {
        (
            roots.clone(),
            normalize_asset_rel_path(rel_tex, "textures/").to_ascii_lowercase(),
        )
    });
    if let Some(ref key) = cache_key {
        if let Ok(cache) = cell_texture_cache().lock() {
            if let Some(hit) = cache.get(key) {
                return Ok(Value::String(hit));
            }
        }
    }
    let stack = match open_asset_stack(lib, &roots) {
        Ok(stack) => Some(stack),
        Err(err) => {
            tracing::warn!(error = %err.message, "Asset stack unavailable; reading loose texture files only");
            None
        }
    };
    let bytes = match read_stack_asset(stack.as_deref(), &roots, rel_tex, "textures/") {
        Ok(bytes) => bytes,
        Err(msg) => {
            if !msg.starts_with("Asset not found:") {
                tracing::warn!(texture = rel_tex, error = %msg, "Texture asset lookup failed");
            }
            return Ok(Value::String(String::new()));
        }
    };
    match decode_dds_data_url(lib, &bytes) {
        Ok(url) => {
            if let Some(key) = cache_key {
                if let Ok(mut cache) = cell_texture_cache().lock() {
                    cache.insert(key, url.clone());
                }
            }
            Ok(Value::String(url))
        }
        Err(err) => {
            tracing::warn!(texture = rel_tex, error = %err, "Texture decode failed");
            Ok(Value::String(String::new()))
        }
    }
}

pub(crate) fn get_cell_collision_geometry(
    runtime: &RadicleRuntime,
    args: &[Value],
) -> Result<Value, RpcError> {
    let model_path = string_arg(args, 0).trim();
    if model_path.is_empty() {
        return Ok(Value::String(json!({ "error": "modelPath is required" }).to_string()));
    }
    let Some(lib) = runtime.library.as_ref() else {
        return Err(RpcError::new(
            "RadicleUnavailable",
            "radicle.dll is not loaded; collision decoding requires Radicle C ABI",
        ));
    };
    let roots = asset_roots_for_runtime(runtime);
    if roots.is_empty() {
        return Err(RpcError::new(
            "EnvironmentNotLoaded",
            "Load a Fallout 4 Data folder or MO2 profile before reading collision geometry",
        ));
    }
    let stack = match open_asset_stack(lib, &roots) {
        Ok(stack) => Some(stack),
        Err(err) => {
            tracing::warn!(error = %err.message, "Asset stack unavailable; reading loose collision files only");
            None
        }
    };
    let bytes = match read_stack_asset(stack.as_deref(), &roots, model_path, "meshes/") {
        Ok(b) => b,
        Err(msg) => return Ok(Value::String(json!({ "error": msg }).to_string())),
    };
    let doc = match lib.nif_open(&bytes) {
        Ok(d) => d,
        Err(e) => return Ok(Value::String(json!({ "error": e.to_string() }).to_string())),
    };
    match doc.collision_plain() {
        Ok(plain) => Ok(Value::String(plain_json(&plain, &doc).to_string())),
        Err(e) => Ok(Value::String(json!({ "error": e.to_string() }).to_string())),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;

    fn runtime() -> RadicleRuntime {
        RadicleRuntime::without_library()
    }

    #[test]
    fn progress_starts_at_zero_and_tracks_updates() {
        let progress = CellGeoProgress::default();
        let raw = get_geometry_batch_progress(&progress).unwrap();
        let parsed: Value = serde_json::from_str(raw.as_str().unwrap()).unwrap();
        assert_eq!(parsed["done"], 0);
        assert_eq!(parsed["total"], 0);

        progress.reset(3);
        progress.finish_one();
        let raw2 = get_geometry_batch_progress(&progress).unwrap();
        let parsed2: Value = serde_json::from_str(raw2.as_str().unwrap()).unwrap();
        assert_eq!(parsed2["done"], 1);
        assert_eq!(parsed2["total"], 3);
    }

    #[test]
    fn parse_model_paths_accepts_json_string_and_array() {
        let from_str = parse_model_paths_arg(Some(&json!(r#"["meshes/a.nif", " ", "b.nif"]"#))).unwrap();
        assert_eq!(from_str, vec!["meshes/a.nif", "b.nif"]);
        let from_arr = parse_model_paths_arg(Some(&json!(["c.nif"]))).unwrap();
        assert_eq!(from_arr, vec!["c.nif"]);
        assert!(parse_model_paths_arg(Some(&json!("not-json"))).is_err());
        assert!(parse_model_paths_arg(None).is_err());
    }

    #[test]
    fn parse_model_paths_refuses_a_batch_it_would_have_to_cut() {
        let paths = |count: usize| json!(vec!["a.nif"; count]);
        assert_eq!(parse_model_paths_arg(Some(&paths(MAX_BATCH_MODELS))).unwrap().len(), MAX_BATCH_MODELS);
        let error = parse_model_paths_arg(Some(&paths(MAX_BATCH_MODELS + 1))).unwrap_err();
        assert_eq!(error.kind, "InvalidArgument");
    }

    #[test]
    fn empty_geometry_batch_returns_valid_envelope_without_env() {
        let progress = CellGeoProgress::default();
        let raw = get_geometry_batch(&runtime(), &progress, &[json!("[]")]).unwrap();
        let parsed: Value = serde_json::from_str(raw.as_str().unwrap()).unwrap();
        assert_eq!(parsed["count"], 0);
        assert_eq!(parsed["geometry"], json!({}));
    }

    // Detects a spliced reply that is not JSON: a path with quotes or backslashes, or a lost separator.
    #[test]
    fn batch_payload_is_valid_json_around_entries_spliced_as_text() {
        let geometry = BTreeMap::from([
            (r#"meshes\a "b".nif"#.to_owned(), r#"{"shapes":[]}"#.to_owned()),
            ("meshes/c.nif".to_owned(), r#"{"editorOnly":true,"shapes":[]}"#.to_owned()),
        ]);
        let payload = batch_payload(&geometry, &json!({ "totalMs": 1 }));
        let parsed: Value = serde_json::from_str(&payload).unwrap();
        assert_eq!(parsed["count"], 2);
        assert_eq!(parsed["geometry"][r#"meshes\a "b".nif"#], json!({ "shapes": [] }));
        assert_eq!(parsed["geometry"]["meshes/c.nif"]["editorOnly"], true);
        assert_eq!(parsed["timings"]["totalMs"], 1);
    }

    #[test]
    fn normalize_asset_rel_path_adds_default_prefix_once() {
        assert_eq!(
            normalize_asset_rel_path(r"\actors\chair.nif", "meshes/"),
            "meshes/actors/chair.nif"
        );
        assert_eq!(
            normalize_asset_rel_path("Meshes/actors/chair.nif", "meshes/"),
            "Meshes/actors/chair.nif"
        );
    }

    #[test]
    fn get_cell_texture_returns_empty_string_when_unloaded_or_blank() {
        assert_eq!(get_cell_texture(&runtime(), &[json!(""), json!("")]).unwrap(), json!(""));
        assert_eq!(
            get_cell_texture(&runtime(), &[json!("meshes/a.nif"), json!("textures/a.dds")]).unwrap(),
            json!("")
        );
    }

    #[test]
    fn cell_texture_cache_enforces_entry_and_byte_limits() {
        let mut cache = CellTextureCache::new(2, 10);
        let root = vec![PathBuf::from("data")];
        let k1 = (root.clone(), "textures/a.dds".to_owned());
        let k2 = (root.clone(), "textures/b.dds".to_owned());
        let k3 = (root.clone(), "textures/c.dds".to_owned());

        cache.insert(k1.clone(), "12345".to_owned());
        cache.insert(k2.clone(), "67890".to_owned());
        assert_eq!(cache.get(&k1).as_deref(), Some("12345"));
        assert_eq!(cache.get(&k2).as_deref(), Some("67890"));

        // Inserting k3 evicts oldest entry k1 to stay within both entry and byte caps.
        cache.insert(k3.clone(), "abcde".to_owned());
        assert!(cache.get(&k1).is_none());
        assert_eq!(cache.get(&k2).as_deref(), Some("67890"));
        assert_eq!(cache.get(&k3).as_deref(), Some("abcde"));

        // Oversized values are ignored without disturbing existing entries.
        cache.insert((root, "textures/huge.dds".to_owned()), "01234567890".to_owned());
        assert_eq!(cache.get(&k2).as_deref(), Some("67890"));
        assert_eq!(cache.get(&k3).as_deref(), Some("abcde"));
    }

    #[test]
    fn get_collision_geometry_validates_args_and_handles_missing_runtime() {
        let rt = runtime();
        let blank = get_cell_collision_geometry(&rt, &[json!(" ")]).unwrap();
        let parsed: Value = serde_json::from_str(blank.as_str().unwrap()).unwrap();
        assert!(parsed["error"].as_str().unwrap().contains("required"));
        let err = get_cell_collision_geometry(&rt, &[json!("meshes/a.nif")]).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
    }

    #[test]
    fn rejects_path_traversal_and_absolute_asset_paths() {
        let root = tempfile::tempdir().unwrap();
        assert!(!is_safe_rel_asset_path("../secret.nif"));
        assert!(!is_safe_rel_asset_path("meshes/../../secret.nif"));
        assert!(!is_safe_rel_asset_path("/etc/passwd"));
        assert!(!is_safe_rel_asset_path("C:\\Windows\\system32"));
        assert!(is_safe_rel_asset_path("meshes/actors/chair.nif"));
        assert!(read_loose_case_insensitive(root.path(), "../secret.nif").is_none());
        assert!(read_stack_asset(None, &[root.path().to_path_buf()], "../secret.nif", "meshes/").is_err());
        assert!(read_stack_asset(None, &[root.path().to_path_buf()], "/etc/passwd", "meshes/").is_err());
        assert!(read_stack_asset(None, &[root.path().to_path_buf()], r"C:\Windows\system32", "meshes/").is_err());
        assert!(read_stack_asset(None, &[root.path().to_path_buf()], r"..\secret.nif", "meshes/").is_err());
    }

    #[test]
    fn archives_order_official_then_creation_club_then_mods() {
        let high = tempfile::tempdir().unwrap();
        let low = tempfile::tempdir().unwrap();
        for name in ["dlcworkshop03.ba2", "Aardvark.ba2"] {
            std::fs::write(high.path().join(name), b"").unwrap();
        }
        for name in [
            "Fallout4 - Main.ba2",
            "ccBGSFO4044-HellfirePowerArmor - Main.ba2",
            "MyMod - Main.ba2",
        ] {
            std::fs::write(low.path().join(name), b"").unwrap();
        }
        let roots = [high.path().to_path_buf(), low.path().to_path_buf()];
        let found = order_ba2_archives(&roots, |name| {
            Ok(match name {
                "fallout4 - main.ba2" | "dlcworkshop03.ba2" => ArchiveGroup::Official,
                "ccbgsfo4044-hellfirepowerarmor - main.ba2" => ArchiveGroup::CreationClub,
                _ => ArchiveGroup::Mod,
            })
        })
        .unwrap();
        let names: Vec<String> = found
            .iter()
            .map(|p| p.file_name().unwrap().to_string_lossy().into_owned())
            .collect();
        assert_eq!(
            names,
            [
                "Fallout4 - Main.ba2",
                "dlcworkshop03.ba2",
                "ccBGSFO4044-HellfirePowerArmor - Main.ba2",
                "MyMod - Main.ba2",
                "Aardvark.ba2",
            ]
        );
    }
}
