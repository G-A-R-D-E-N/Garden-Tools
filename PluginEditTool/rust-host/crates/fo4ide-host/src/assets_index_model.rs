use std::collections::BTreeMap;
use std::path::{Path, PathBuf};

use serde_json::{json, Value};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum RootLayer {
    Mo2,
    Data,
}

impl RootLayer {
    pub(crate) fn label(self) -> &'static str {
        match self {
            Self::Mo2 => "mo2",
            Self::Data => "data",
        }
    }
}

#[derive(Debug, Clone)]
pub(crate) struct AssetRootEntry {
    pub(crate) path: PathBuf,
    pub(crate) kind: &'static str,
    pub(crate) layer: RootLayer,
    pub(crate) exists: bool,
    pub(crate) archive_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) struct AssetProvider {
    pub(crate) id: String,
    pub(crate) kind: &'static str,
    pub(crate) label: String,
    pub(crate) root_path: String,
    pub(crate) root_layer: &'static str,
    pub(crate) full_path: String,
    pub(crate) archive_path: Option<String>,
    pub(crate) size: u64,
    pub(crate) priority: usize,
    pub(crate) is_official: bool,
    pub(crate) is_winner: bool,
}

#[derive(Debug, Clone)]
pub(crate) struct IndexedAsset {
    pub(crate) id: String,
    pub(crate) name: String,
    pub(crate) relative_path: String,
    pub(crate) full_path: String,
    pub(crate) archive_path: Option<String>,
    pub(crate) root_path: String,
    pub(crate) category: &'static str,
    pub(crate) extension: String,
    pub(crate) size: u64,
    pub(crate) source: &'static str,
    pub(crate) is_official: bool,
    pub(crate) providers: Vec<AssetProvider>,
}

#[derive(Debug, Clone)]
pub(crate) struct MergedAssetIndex {
    pub(crate) items: Vec<IndexedAsset>,
    pub(crate) truncated: bool,
    pub(crate) provider_count: usize,
    pub(crate) conflict_count: usize,
}

#[derive(Debug, Clone)]
pub(crate) struct ArchiveEntryStub {
    pub(crate) relative_path: String,
    pub(crate) size: u64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) enum WinnerSource {
    Loose(PathBuf),
    Archive(PathBuf),
}

#[derive(Debug, Clone)]
pub(crate) struct DiscoveredArchive {
    pub(crate) path: PathBuf,
    pub(crate) file_name: String,
    pub(crate) root_path: String,
    pub(crate) root_layer: &'static str,
    pub(crate) is_official: bool,
}

pub(crate) fn classify_asset_path(relative_path: &str, ext: &str) -> &'static str {
    let lower_rel = relative_path.to_ascii_lowercase().replace('\\', "/");
    if lower_rel.starts_with("fomod/") || lower_rel.contains("/fomod/") {
        return "fomod";
    }
    match ext {
        "nif" | "tri" => "nif",
        "swf" => "swf",
        "dds" | "png" | "tga" => "textures",
        "bgsm" | "bgem" => "materials",
        "wav" | "xwm" | "fuz" | "lip" | "mp3" | "ogg" => "audio",
        "hkx" => "hkx",
        "psc" | "pex" => "scripts",
        "ba2" => "ba2",
        _ => "other",
    }
}

pub(crate) fn lowercase_extension(path: &Path) -> String {
    path.extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .unwrap_or_default()
}

pub(crate) fn is_fomod_target(path: &Path) -> bool {
    if path.is_dir() && path.join("fomod").join("ModuleConfig.xml").is_file() {
        return true;
    }
    let lower = path.to_string_lossy().to_ascii_lowercase().replace('\\', "/");
    lower.ends_with("/fomod/moduleconfig.xml") || lower.ends_with("/fomod/info.xml")
}

pub(crate) fn resolve_fomod_mod_folder(path: &Path) -> PathBuf {
    if path.is_dir() {
        return path.to_path_buf();
    }
    path.parent()
        .and_then(Path::parent)
        .unwrap_or(path)
        .to_path_buf()
}

pub(crate) fn init_category_counts() -> BTreeMap<&'static str, usize> {
    let mut map = BTreeMap::new();
    for key in [
        "all",
        "nif",
        "swf",
        "textures",
        "materials",
        "audio",
        "hkx",
        "scripts",
        "ba2",
        "fomod",
        "other",
    ] {
        map.insert(key, 0);
    }
    map
}

pub(crate) fn matches_asset_filter(
    item: &IndexedAsset,
    category: &str,
    query: &str,
    conflicts_only: bool,
) -> bool {
    if conflicts_only && item.providers.len() <= 1 {
        return false;
    }
    let cat_ok = category.is_empty() || category == "all" || item.category == category;
    if !cat_ok {
        return false;
    }
    if query.is_empty() {
        return true;
    }
    item.name.to_ascii_lowercase().contains(query)
        || item.relative_path.to_ascii_lowercase().contains(query)
        || item
            .providers
            .iter()
            .any(|p| p.label.to_ascii_lowercase().contains(query))
}

pub(crate) fn provider_to_json(provider: &AssetProvider) -> Value {
    json!({
        "id": provider.id,
        "kind": provider.kind,
        "label": provider.label,
        "rootPath": provider.root_path,
        "rootLayer": provider.root_layer,
        "fullPath": provider.full_path,
        "archivePath": provider.archive_path,
        "size": provider.size,
        "priority": provider.priority,
        "isOfficial": provider.is_official,
        "isWinner": provider.is_winner,
    })
}

pub(crate) fn asset_to_json(item: &IndexedAsset) -> Value {
    let providers: Vec<Value> = item.providers.iter().map(provider_to_json).collect();
    let winner = item
        .providers
        .first()
        .map(provider_to_json)
        .unwrap_or(Value::Null);
    let overridden_count = item.providers.len().saturating_sub(1);
    json!({
        "id": item.id,
        "name": item.name,
        "relativePath": item.relative_path,
        "fullPath": item.full_path,
        "archivePath": item.archive_path,
        "rootPath": item.root_path,
        "category": item.category,
        "extension": item.extension,
        "size": item.size,
        "source": item.source,
        "isOfficial": item.is_official,
        "winner": winner,
        "providers": providers,
        "overriddenCount": overridden_count,
        "hasConflict": overridden_count > 0,
    })
}
