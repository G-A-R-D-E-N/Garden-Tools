use std::collections::HashSet;
use std::path::{Path, PathBuf};

use radicle_ffi::archive::{Ba2Compression, Ba2PackOptions};
use radicle_ffi::RadicleLibrary;
use serde_json::Value;

use crate::rpc::RpcError;
use crate::tool_util::{destination_key, radicle_err};

const MAX_SPLIT_MB: u64 = 1 << 20;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum FilterMode {
    Simple,
    Wildcard,
}

#[derive(Debug, Clone, Copy)]
pub(crate) struct ExtractOptions {
    pub(crate) overwrite: bool,
    pub(crate) protect_names: bool,
    pub(crate) force: bool,
}

pub(crate) fn parse_filter_mode(raw: &str) -> Result<FilterMode, RpcError> {
    match raw.trim().to_ascii_lowercase().as_str() {
        "" | "simple" => Ok(FilterMode::Simple),
        "wildcard" => Ok(FilterMode::Wildcard),
        other => Err(RpcError::new(
            "InvalidFilterMode",
            format!("Filter mode '{other}' is not supported; use simple or wildcard"),
        )),
    }
}

fn wildcard_match(pattern: &[u8], text: &[u8]) -> bool {
    let (mut p, mut t) = (0usize, 0usize);
    let mut star: Option<(usize, usize)> = None;
    while t < text.len() {
        if p < pattern.len() && pattern[p] == b'*' {
            star = Some((p, t));
            p += 1;
        } else if p < pattern.len() && (pattern[p] == b'?' || pattern[p] == text[t]) {
            p += 1;
            t += 1;
        } else if let Some((sp, st)) = star {
            p = sp + 1;
            t = st + 1;
            star = Some((sp, st + 1));
        } else {
            return false;
        }
    }
    while p < pattern.len() && pattern[p] == b'*' {
        p += 1;
    }
    p == pattern.len()
}

pub(crate) fn path_matches(path: &str, filter: &str, mode: FilterMode) -> bool {
    let filter = filter.trim();
    if filter.is_empty() {
        return true;
    }
    let path = path.replace('\\', "/").to_ascii_lowercase();
    let filter = filter.replace('\\', "/").to_ascii_lowercase();
    match mode {
        FilterMode::Simple => path.contains(&filter),
        FilterMode::Wildcard => wildcard_match(filter.as_bytes(), path.as_bytes()),
    }
}

pub(crate) fn split_part_path(base: &Path, index: usize) -> PathBuf {
    if index == 0 {
        return base.to_path_buf();
    }
    let stem = base.file_stem().map(|s| s.to_string_lossy().into_owned()).unwrap_or_default();
    let name = match base.extension() {
        Some(ext) => format!("{stem}{}.{}", index + 1, ext.to_string_lossy()),
        None => format!("{stem}{}", index + 1),
    };
    base.with_file_name(name)
}

#[derive(Debug, Clone)]
pub(crate) struct PackSettings {
    pub(crate) version: u32,
    pub(crate) share_data: bool,
    pub(crate) split_mb: u64,
    pub(crate) compress: bool,
    pub(crate) compression_all: bool,
}

impl PackSettings {
    pub(crate) fn parse(options: &Value, compress: bool) -> Result<Self, RpcError> {
        let split_mb = options.get("splitMb").and_then(Value::as_u64).unwrap_or(0);
        if split_mb > MAX_SPLIT_MB {
            return Err(RpcError::new(
                "InvalidArguments",
                format!("splitMb must be at most {MAX_SPLIT_MB}"),
            ));
        }
        let mode = options
            .get("compressionMode")
            .or_else(|| options.get("compression"))
            .and_then(Value::as_str)
            .map(str::to_ascii_lowercase);
        if mode.as_deref().is_some_and(|m| !["pertype", "all", "none"].contains(&m)) {
            return Err(RpcError::new(
                "InvalidArguments",
                "compressionMode must be perType, all or none",
            ));
        }
        let version = match options.get("version") {
            None | Some(Value::Null) => 1,
            Some(raw) => raw.as_u64().and_then(|v| u32::try_from(v).ok()).ok_or_else(|| {
                RpcError::new("InvalidArguments", "version must be an unsigned 32-bit integer")
            })?,
        };
        Ok(Self {
            version,
            share_data: options.get("shareData").and_then(Value::as_bool).unwrap_or(true),
            split_mb,
            compress: mode.as_deref().map_or(compress, |m| m != "none"),
            compression_all: mode.as_deref() == Some("all"),
        })
    }

    pub(crate) fn options(&self, textures: bool) -> Ba2PackOptions {
        Ba2PackOptions {
            textures,
            version: self.version,
            compress: self.compress,
            share_data: self.share_data,
            split_bytes: self.split_mb << 20,
        }
    }

    pub(crate) fn file_compression(&self) -> Ba2Compression {
        if self.compression_all {
            Ba2Compression::Deflate
        } else {
            Ba2Compression::Auto
        }
    }
}

pub(crate) fn refuse_official_archive(lib: &RadicleLibrary, output: &Path) -> Result<(), RpcError> {
    let name = output.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let policy_err = |e| radicle_err("PolicyCheckFailed", e);
    if lib.policy_is_official_archive(&name).map_err(policy_err)?
        || lib.policy_is_creation_club_archive(&name).map_err(policy_err)?
    {
        return Err(RpcError::new(
            "OfficialArchiveProtected",
            format!("{name} is an official archive name and cannot be written"),
        ));
    }
    Ok(())
}

pub(crate) fn is_official_file(lib: &RadicleLibrary, name: &str) -> Result<bool, RpcError> {
    let policy_err = |e| radicle_err("PolicyCheckFailed", e);
    Ok(lib.policy_is_official_plugin(name).map_err(policy_err)?
        || lib.policy_is_official_archive(name).map_err(policy_err)?
        || lib.policy_is_creation_club_archive(name).map_err(policy_err)?)
}

pub(crate) fn refuse_official_outputs(
    lib: &RadicleLibrary,
    outputs: &[(PathBuf, Vec<u8>)],
) -> Result<(), RpcError> {
    for (path, _) in outputs {
        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        if is_official_file(lib, &name)? {
            return Err(RpcError::new(
                "OfficialFileProtected",
                format!("{name} is an official file name and cannot be written"),
            ));
        }
    }
    Ok(())
}

pub(crate) fn ensure_unique_destinations(outputs: &[(PathBuf, Vec<u8>)]) -> Result<(), RpcError> {
    let mut seen = HashSet::with_capacity(outputs.len());
    for (path, _) in outputs {
        if !seen.insert(destination_key(path)) {
            return Err(RpcError::new(
                "DuplicateExportDestination",
                format!("{} appears more than once in the export plan", path.display()),
            ));
        }
    }
    Ok(())
}
