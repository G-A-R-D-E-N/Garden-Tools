use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::archive::Ba2Reader;
use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::archive_filter::{
    is_official_file, parse_filter_mode, path_matches, ExtractOptions, FilterMode,
};
#[cfg(test)]
pub(crate) use crate::archive_filter::split_part_path;
use crate::base64;
use crate::file_guard::FileGuard;
use crate::folder_files;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{
    display, extension_lower, int_arg, not_yet_migrated, publish, publish_lock, radicle_err,
    same_destination, string_list_arg,
};
use crate::write_guard::is_path_writable_under;

const DEFAULT_LIST_LIMIT: i64 = 2000;
const DEFAULT_EXTRACT_LIMIT: i64 = 5000;
const MAX_PREVIEW_ENTRY_BYTES: u64 = 16 * 1024 * 1024;
const MAX_PREVIEW_TEXT_BYTES: usize = 64 * 1024;
const TEXT_PREVIEW_EXTENSIONS: [&str; 5] = ["txt", "xml", "json", "psc", "ini"];

pub struct ArchiveTarget {
    pub(crate) policy: OutputPolicy,
    pub(crate) guard: FileGuard,
}

impl ArchiveTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            guard: FileGuard::new(runtime.clone(), settings.clone()),
            policy: OutputPolicy::new(runtime, settings),
        }
    }

    pub(crate) fn lib(&self) -> Result<&RadicleLibrary, RpcError> {
        self.policy.require_radicle()
    }

    pub(crate) fn open(&self, archive: &str) -> Result<Ba2Reader, RpcError> {
        if archive.trim().is_empty() {
            return Err(RpcError::new("InvalidArguments", "archivePath is required"));
        }
        self.lib()?
            .ba2_open(Path::new(archive.trim()))
            .map_err(|e| radicle_err("Ba2OpenFailed", e))
    }

    fn archive_name(archive: &str) -> String {
        Path::new(archive.trim())
            .file_name()
            .map(|n| n.to_string_lossy().into_owned())
            .unwrap_or_default()
    }

    fn list(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive = string_arg(args, 0);
        let filter = string_arg(args, 1);
        let limit = int_arg(args, 2, DEFAULT_LIST_LIMIT);
        let mode = parse_filter_mode(string_arg(args, 3))?;
        let reader = self.open(archive)?;
        let (entries, total) = self.matching_entries(&reader, filter, mode, limit)?;
        let rows: Vec<Value> = entries
            .iter()
            .map(|(_, e)| json!({"path": e.path, "size": e.unpacked_size}))
            .collect();
        Ok(json!({
            "archiveName": Self::archive_name(archive),
            "totalCount": total,
            "shownCount": rows.len(),
            "truncated": total > rows.len(),
            "entries": rows,
        }))
    }

    fn matching_entries(
        &self,
        reader: &Ba2Reader,
        filter: &str,
        mode: FilterMode,
        limit: i64,
    ) -> Result<(Vec<(usize, radicle_ffi::archive::Ba2Entry)>, usize), RpcError> {
        let cap = if limit <= 0 { usize::MAX } else { limit as usize };
        let mut out = Vec::new();
        let mut total = 0usize;
        for index in 0..reader.entry_count() {
            let entry = reader.entry(index).map_err(|e| radicle_err("Ba2ReadFailed", e))?;
            if !path_matches(&entry.path, filter, mode) {
                continue;
            }
            total += 1;
            if out.len() < cap {
                out.push((index, entry));
            }
        }
        Ok((out, total))
    }

    fn info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive = string_arg(args, 0);
        let reader = self.open(archive)?;
        let s = reader.summary().map_err(|e| radicle_err("Ba2ReadFailed", e))?;
        Ok(json!({
            "archiveName": Self::archive_name(archive),
            "type": if s.textures { "DX10" } else { "GNRL" },
            "typeLabel": if s.textures { "Textures" } else { "General" },
            "version": s.version,
            "hasNameTable": s.has_name_table,
            "fileSize": s.file_size,
            "entryCount": s.entry_count,
            "chunkCount": s.chunk_count,
            "compressedChunks": s.compressed_chunks,
            "storedChunks": s.stored_chunks,
            "sharedChunks": s.shared_chunks,
            "sharedBytes": s.shared_bytes,
            "packedBytes": s.packed_bytes,
            "unpackedBytes": s.unpacked_bytes,
        }))
    }

    fn compare(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path_a = string_arg(args, 0).trim();
        let path_b = string_arg(args, 1).trim();
        let reader_a = self.open(path_a)?;
        let reader_b = self.open(path_b)?;
        let mut map_a: std::collections::BTreeMap<String, (usize, String, u64)> =
            std::collections::BTreeMap::new();
        for index in 0..reader_a.entry_count() {
            let entry = reader_a
                .entry(index)
                .map_err(|e| radicle_err("Ba2ReadFailed", e))?;
            let key = entry.path.replace('\\', "/").to_ascii_lowercase();
            map_a.insert(key, (index, entry.path, entry.unpacked_size));
        }
        let mut map_b: std::collections::BTreeMap<String, (usize, String, u64)> =
            std::collections::BTreeMap::new();
        for index in 0..reader_b.entry_count() {
            let entry = reader_b
                .entry(index)
                .map_err(|e| radicle_err("Ba2ReadFailed", e))?;
            let key = entry.path.replace('\\', "/").to_ascii_lowercase();
            map_b.insert(key, (index, entry.path, entry.unpacked_size));
        }
        let mut added = Vec::new();
        let mut removed = Vec::new();
        let mut changed = Vec::new();
        let mut identical_count = 0usize;
        for (key, (idx_a, orig_a, size_a)) in &map_a {
            match map_b.get(key) {
                None => removed.push(orig_a.clone()),
                Some((idx_b, _, size_b)) => {
                    if size_a != size_b {
                        changed.push(orig_a.clone());
                    } else {
                        let bytes_a = reader_a
                            .extract(*idx_a)
                            .map_err(|e| radicle_err("Ba2ExtractFailed", e))?;
                        let bytes_b = reader_b
                            .extract(*idx_b)
                            .map_err(|e| radicle_err("Ba2ExtractFailed", e))?;
                        if bytes_a == bytes_b {
                            identical_count += 1;
                        } else {
                            changed.push(orig_a.clone());
                        }
                    }
                }
            }
        }
        for (key, (_, orig_b, _)) in &map_b {
            if !map_a.contains_key(key) {
                added.push(orig_b.clone());
            }
        }
        Ok(Value::String(
            json!({
                "archiveA": Self::archive_name(path_a),
                "archiveB": Self::archive_name(path_b),
                "added": added,
                "removed": removed,
                "changed": changed,
                "identicalCount": identical_count,
            })
            .to_string(),
        ))
    }

    fn find_identical(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive = string_arg(args, 0);
        let reader = self.open(archive)?;
        let groups = reader.find_identical().map_err(|e| radicle_err("Ba2ReadFailed", e))?;
        let mut duplicate_files = 0u64;
        let mut wasted = 0u64;
        let mut rows = Vec::with_capacity(groups.len());
        for group in &groups {
            let mut paths = Vec::with_capacity(group.entries.len());
            for &index in &group.entries {
                paths.push(reader.entry(index).map_err(|e| radicle_err("Ba2ReadFailed", e))?.path);
            }
            let extra = group.entries.len().saturating_sub(1) as u64;
            duplicate_files += extra;
            wasted += extra * group.size;
            rows.push(json!({"size": group.size, "count": paths.len(), "paths": paths}));
        }
        Ok(json!({
            "archiveName": Self::archive_name(archive),
            "groupCount": rows.len(),
            "duplicateFiles": duplicate_files,
            "wastedBytes": wasted,
            "groups": rows,
        }))
    }

    fn preview(&self, args: &[Value]) -> Result<Value, RpcError> {
        let inner = string_arg(args, 1).trim();
        if inner.is_empty() {
            return Err(RpcError::new("InvalidArguments", "innerPath is required"));
        }
        let reader = self.open(string_arg(args, 0))?;
        let Some(index) = reader.find(inner).map_err(|e| radicle_err("Ba2ReadFailed", e))? else {
            return Err(RpcError::new("EntryNotFound", format!("{inner} is not in the archive")));
        };
        let entry = reader.entry(index).map_err(|e| radicle_err("Ba2ReadFailed", e))?;
        let ext = extension_lower(&entry.path);
        let is_text = TEXT_PREVIEW_EXTENSIONS.contains(&ext.as_str());
        if ext != "dds" && !is_text {
            return Ok(json!({"kind": "none", "reason": format!("No preview for .{ext} files")}));
        }
        if entry.unpacked_size > MAX_PREVIEW_ENTRY_BYTES {
            return Ok(json!({"kind": "none", "reason": "Entry is too large to preview"}));
        }
        let bytes = reader.extract(index).map_err(|e| radicle_err("Ba2ExtractFailed", e))?;
        if is_text {
            let truncated = bytes.len() > MAX_PREVIEW_TEXT_BYTES;
            let shown = &bytes[..bytes.len().min(MAX_PREVIEW_TEXT_BYTES)];
            return Ok(json!({
                "kind": "text",
                "text": String::from_utf8_lossy(shown),
                "truncated": truncated,
                "bytes": bytes.len(),
            }));
        }
        match self.lib()?.decode_dds_to_png(&bytes) {
            Ok(png) => Ok(json!({
                "kind": "image",
                "dataUrl": format!("data:image/png;base64,{}", base64::encode(&png.png_bytes)),
                "width": png.width,
                "height": png.height,
                "format": png.format_name,
                "bytes": bytes.len(),
            })),
            Err(e) => Ok(json!({"kind": "none", "reason": e.to_string()})),
        }
    }

    fn extract_entries(
        &self,
        reader: &Ba2Reader,
        entries: &[(usize, String)],
        out_dir: &Path,
        options: ExtractOptions,
        mut guard: Value,
    ) -> Result<Value, RpcError> {
        let lib = self.lib()?;
        let mut planned = Vec::with_capacity(entries.len());
        for (index, path) in entries {
            let sanitized = lib
                .ba2_sanitize_relative_path(path)
                .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
            let relative = sanitized.replace('\\', "/");
            if relative.trim().is_empty() {
                continue;
            }
            let target = out_dir.join(&relative);
            if !is_path_writable_under(&target, out_dir) {
                return Err(RpcError::new(
                    "PathTraversalBlocked",
                    "Refusing to extract outside the target output directory",
                ));
            }
            if options.protect_names {
                let name = target.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
                if is_official_file(lib, &name)? {
                    return Err(RpcError::new(
                        "OfficialFileProtected",
                        format!("{relative} is an official file name; nothing was extracted"),
                    ));
                }
            }
            planned.push((*index, relative, target));
        }
        let mut extracted = Vec::new();
        let mut skipped_existing = 0usize;
        for (index, relative, target) in planned {
            if target.exists() && !options.overwrite {
                skipped_existing += 1;
                continue;
            }
            let verdict = self.policy.check_write_guard(&target, options.force)?;
            if verdict.targets_game_data {
                guard = verdict.to_json();
            }
            let bytes = reader.extract(index).map_err(|e| radicle_err("Ba2ExtractFailed", e))?;
            publish(&target, &bytes, options.overwrite, "OutputExists")?;
            extracted.push(relative);
        }
        Ok(json!({
            "ok": true,
            "outputDir": display(out_dir),
            "extractedCount": extracted.len(),
            "skippedExisting": skipped_existing,
            "extracted": extracted,
            "writeGuard": guard,
        }))
    }

    fn prepare_out_dir(&self, raw: &str, force: bool) -> Result<(PathBuf, Value), RpcError> {
        let dir = self.policy.resolve_output_dir(raw.trim())?;
        let verdict = self.policy.check_write_guard(&dir, force)?;
        Ok((dir, verdict.to_json()))
    }

    fn extract_selected(&self, args: &[Value], protect_names: bool) -> Result<Value, RpcError> {
        let paths = string_list_arg(args, 1, "innerPaths")?;
        let options = ExtractOptions {
            overwrite: bool_arg(args, 3),
            protect_names,
            force: !protect_names && bool_arg(args, 4),
        };
        let reader = self.open(string_arg(args, 0))?;
        let (dir, guard) = self.prepare_out_dir(string_arg(args, 2), options.force)?;
        let mut found = Vec::new();
        let mut missing = Vec::new();
        for path in paths {
            match reader.find(&path).map_err(|e| radicle_err("Ba2ReadFailed", e))? {
                Some(index) => found.push((index, path)),
                None => missing.push(path),
            }
        }
        let mut result = self.extract_entries(&reader, &found, &dir, options, guard)?;
        result["missing"] = json!(missing);
        Ok(result)
    }

    fn extract_all(&self, args: &[Value], protect_names: bool) -> Result<Value, RpcError> {
        let filter = string_arg(args, 2);
        let limit = int_arg(args, 3, DEFAULT_EXTRACT_LIMIT);
        let mode = parse_filter_mode(string_arg(args, 4))?;
        let options = ExtractOptions {
            overwrite: bool_arg(args, 5),
            protect_names,
            force: !protect_names && bool_arg(args, 6),
        };
        let reader = self.open(string_arg(args, 0))?;
        let (dir, guard) = self.prepare_out_dir(string_arg(args, 1), options.force)?;
        let (matched, total) = self.matching_entries(&reader, filter, mode, limit)?;
        let entries: Vec<(usize, String)> = matched.into_iter().map(|(i, e)| (i, e.path)).collect();
        let mut result = self.extract_entries(&reader, &entries, &dir, options, guard)?;
        result["matchedCount"] = json!(total);
        result["truncated"] = json!(total > entries.len());
        Ok(result)
    }

    fn rewrite_version(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive = string_arg(args, 0).trim();
        let version = int_arg(args, 2, 0);
        let overwrite = bool_arg(args, 3);
        if version != 1 && version != 8 {
            return Err(RpcError::new("InvalidArguments", "version must be 1 or 8"));
        }
        if archive.is_empty() {
            return Err(RpcError::new("InvalidArguments", "archivePath is required"));
        }
        let output = self.prepare_ba2_output(string_arg(args, 1), overwrite, false)?;
        if same_destination(&output, Path::new(archive)) {
            return Err(RpcError::new(
                "InvalidArguments",
                "Output must differ from the source archive",
            ));
        }
        if let Some(parent) = output.parent().filter(|p| !p.as_os_str().is_empty()) {
            fs::create_dir_all(parent)
                .map_err(|e| RpcError::new("OutputWriteFailed", format!("{}: {e}", parent.display())))?;
        }
        let lib = self.lib()?;
        let lock = publish_lock();
        let outcome = lib
            .ba2_rewrite_version(Path::new(archive), &output, version as u32, overwrite)
            .map_err(|e| radicle_err("Ba2RewriteFailed", e))?;
        drop(lock);
        Ok(json!({
            "ok": true,
            "outputPath": display(&output),
            "fromVersion": outcome.from_version,
            "toVersion": version,
            "entryCount": outcome.entry_count,
            "bytesWritten": outcome.bytes_written,
        }))
    }

    // Constraint: (rootsLines, modFolder, pluginPath, limit, largeDimension); reads headers only.
    fn scan_textures(&self, args: &[Value]) -> Result<Value, RpcError> {
        let roots = scan_roots(string_arg(args, 0), string_arg(args, 1));
        let limit = int_arg(args, 3, DEFAULT_LIST_LIMIT).clamp(1, 50000) as usize;
        let large = int_arg(args, 4, 4096).clamp(0, 65535) as u32;
        self.lib()?
            .scan_textures_json(&roots, string_arg(args, 2).trim(), limit, large)
            .map(Value::String)
            .map_err(|e| radicle_err("TextureScanFailed", e))
    }

    fn check_integrity(&self, args: &[Value]) -> Result<Value, RpcError> {
        let paths = crate::diagnostics_target::parse_archive_paths_arg(args.first());
        if paths.is_empty() {
            return Err(RpcError::new(
                "InvalidArguments",
                "at least one BA2 archive path is required",
            ));
        }
        let lib = self.lib()?;
        let refs: Vec<&Path> = paths.iter().map(PathBuf::as_path).collect();
        let findings = lib
            .archive_check_integrity(&refs)
            .map_err(|e| radicle_err("Ba2IntegrityCheckFailed", e))?;
        let rows: Vec<Value> = findings
            .iter()
            .map(|f| {
                json!({
                    "code": f.code,
                    "severity": f.severity,
                    "path": f.path,
                    "message": f.message,
                    "rawRow": f.raw_row,
                })
            })
            .collect();
        Ok(json!({
            "checkedCount": paths.len(),
            "corruptCount": rows.len(),
            "ok": rows.is_empty(),
            "findings": rows,
        }))
    }
}

fn scan_roots(lines: &str, mod_folder: &str) -> Vec<String> {
    lines
        .lines()
        .chain(std::iter::once(mod_folder))
        .map(str::trim)
        .filter(|root| !root.is_empty())
        .map(str::to_string)
        .collect()
}

impl RpcTarget for ArchiveTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForFile" | "BrowseForFolder" | "BrowseForSave" | "OpenFolder" => {
                Err(not_yet_migrated("archive", method))
            }
            "ListFolderFiles" => folder_files::list_folder_files(args),
            "List" => self.list(args),
            "Info" => self.info(args),
            "Compare" => self.compare(args),
            "CheckIntegrity" => self.check_integrity(args),
            "ScanTextures" => self.scan_textures(args),
            "FindIdentical" => self.find_identical(args),
            "Preview" => self.preview(args),
            "ExtractSelected" => self.extract_selected(args, false),
            "ExtractSelectedForMcp" => self.extract_selected(args, true),
            "ExtractAll" => self.extract_all(args, false),
            "ExtractAllForMcp" => self.extract_all(args, true),
            "RewriteVersion" => self.rewrite_version(args),
            "Pack" => self.pack(args),
            "Edit" => self.edit(args),
            "ExportMod" => self.export_mod(args),
            _ => Err(RpcError::unknown_method("archive", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::archive_filter::{ensure_unique_destinations, PackSettings};
    use radicle_ffi::archive::Ba2PackedPart;

    fn target() -> ArchiveTarget {
        ArchiveTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(Settings::default())))
    }

    #[test]
    fn wildcard_is_anchored_and_supports_question_mark() {
        assert!(path_matches("Textures/Foo/bar.dds", "textures/*.dds", FilterMode::Wildcard));
        assert!(!path_matches("Textures/Foo/bar.dds", "*.nif", FilterMode::Wildcard));
        assert!(!path_matches("a/bar.dds", "bar.dds", FilterMode::Wildcard));
        assert!(path_matches("a/b1.dds", "a/b?.dds", FilterMode::Wildcard));
        assert!(path_matches("A\\Bar.dds", "a/bar", FilterMode::Simple));
        assert!(path_matches("anything", "  ", FilterMode::Simple));
        assert!(path_matches("*ba.txt", "*a.txt", FilterMode::Wildcard));
    }

    #[test]
    fn regex_mode_is_rejected() {
        assert_eq!(parse_filter_mode("regex").unwrap_err().kind, "InvalidFilterMode");
        assert_eq!(parse_filter_mode("").unwrap(), FilterMode::Simple);
    }

    #[test]
    fn split_part_names_follow_radicle_convention() {
        let base = Path::new("out/Mod.ba2");
        assert_eq!(split_part_path(base, 0), PathBuf::from("out/Mod.ba2"));
        assert_eq!(split_part_path(base, 1), PathBuf::from("out/Mod2.ba2"));
        assert_eq!(split_part_path(base, 2), PathBuf::from("out/Mod3.ba2"));
    }

    #[test]
    fn pack_settings_validate_options() {
        let ok = PackSettings::parse(&json!({"splitMb": 10, "compression": "all"}), true).unwrap();
        assert_eq!(ok.options(true).split_bytes, 10 << 20);
        assert!(ok.compress && ok.compression_all);
        assert!(!PackSettings::parse(&json!({"compression": "none"}), true).unwrap().compress);
        assert!(PackSettings::parse(&json!({"splitMb": 2_000_000u64}), true).is_err());
        assert!(PackSettings::parse(&json!({"compression": "x"}), true).is_err());
        assert!(PackSettings::parse(&json!({"version": 4294967297u64}), true).is_err());
        let defaults = PackSettings::parse(&json!({}), true).unwrap();
        assert!(defaults.version == 1 && defaults.share_data);
        assert!(!PackSettings::parse(&json!({}), false).unwrap().compress);
        assert!(PackSettings::parse(&json!({"compressionMode": "perType"}), false).unwrap().compress);
        assert!(PackSettings::parse(&json!({"compressionMode": "all"}), false).unwrap().compression_all);
        assert!(!PackSettings::parse(&json!({"compressionMode": "none"}), true).unwrap().compress);
    }

    #[test]
    fn unknown_method_and_missing_radicle_are_reported() {
        let t = target();
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        assert_eq!(t.invoke("List", &[json!("a.ba2")]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("Info", &[json!("")]).unwrap_err().kind, "InvalidArguments");
        assert_eq!(t.invoke("Compare", &[json!(""), json!("b.ba2")]).unwrap_err().kind, "InvalidArguments");
        assert_eq!(t.invoke("Compare", &[json!("a.ba2"), json!("b.ba2")]).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn edit_in_place_requires_overwrite() {
        let t = target();
        let edits = json!([{"relativePath": "a.txt", "remove": true}]);
        let err = t.invoke("Edit", &[json!("a.ba2"), edits.clone(), json!("")]).unwrap_err();
        assert_eq!(err.kind, "ArchiveOutputExists");
        let allowed = [json!("a.ba2"), edits, json!(""), json!(""), json!(false), json!(true)];
        assert_eq!(t.invoke("Edit", &allowed).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn leftover_split_part_blocks_only_a_split_write() {
        let dir = tempfile::tempdir().unwrap();
        let output = dir.path().join("Mod.ba2");
        fs::write(split_part_path(&output, 1), b"old").unwrap();
        let part = Ba2PackedPart { bytes: b"new".to_vec(), file_count: 1, shared_chunks: 0, shared_bytes: 0 };
        for overwrite in [false, true] {
            let mut outputs = Vec::new();
            let err = target()
                .plan_parts(&output, vec![part.clone()], true, overwrite, &mut outputs)
                .unwrap_err();
            assert_eq!(err.kind, "ArchiveOutputExists");
            assert!(outputs.is_empty());
        }
        let mut outputs = Vec::new();
        target().plan_parts(&output, vec![part], false, false, &mut outputs).unwrap();
        assert_eq!(outputs.len(), 1);
    }

    #[test]
    fn failed_export_keeps_files_that_existed_before() {
        let dir = tempfile::tempdir().unwrap();
        let out = dir.path().join("out");
        fs::create_dir_all(&out).unwrap();
        fs::write(out.join("Old.txt"), b"keep").unwrap();
        let source = dir.path().join("Old.txt");
        fs::write(&source, b"new").unwrap();
        fs::write(dir.path().join("Fresh.txt"), b"fresh").unwrap();
        let settings = Settings { output_folder: dir.path().to_string_lossy().into_owned(), ..Settings::default() };
        let t = ArchiveTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        let spec = json!({
            "modName": "Mod",
            "outputDir": out.to_string_lossy(),
            "overwrite": true,
            "plugins": [
                {"name": "Old.txt", "sourcePath": source.to_string_lossy()},
                {"name": "Fresh.txt", "sourcePath": dir.path().join("Fresh.txt").to_string_lossy()},
                {"name": "Gone.txt", "sourcePath": dir.path().join("missing.txt").to_string_lossy()},
            ],
        });
        assert_eq!(t.invoke("ExportMod", &[spec]).unwrap_err().kind, "SourceReadFailed");
        assert_eq!(fs::read(out.join("Old.txt")).unwrap(), b"keep");
        assert!(!out.join("Fresh.txt").exists());
    }

    #[test]
    fn duplicate_export_destinations_are_rejected() {
        let dir = tempfile::tempdir().unwrap();
        let outputs = vec![
            (dir.path().join("Sample.txt"), b"one".to_vec()),
            (dir.path().join("sample.txt"), b"two".to_vec()),
        ];
        if cfg!(windows) {
            assert_eq!(ensure_unique_destinations(&outputs).unwrap_err().kind, "DuplicateExportDestination");
        }
        let exact = vec![
            (dir.path().join("Sample.txt"), b"one".to_vec()),
            (dir.path().join("Sample.txt"), b"two".to_vec()),
        ];
        assert_eq!(ensure_unique_destinations(&exact).unwrap_err().kind, "DuplicateExportDestination");
    }

    #[test]
    fn duplicate_destinations_under_missing_folders_are_rejected() {
        let dir = tempfile::tempdir().unwrap();
        fs::create_dir(dir.path().join("sub")).unwrap();
        let outputs = vec![
            (dir.path().join("new/deep/a.txt"), b"one".to_vec()),
            (dir.path().join("sub/../new/deep/a.txt"), b"two".to_vec()),
        ];
        assert_eq!(ensure_unique_destinations(&outputs).unwrap_err().kind, "DuplicateExportDestination");
    }

    #[test]
    fn in_place_edit_needs_the_archive_extension() {
        let edits = json!([{"relativePath": "a.txt", "remove": true}]);
        let args = [json!("a"), edits, json!(""), json!(""), json!(false), json!(true)];
        assert_eq!(target().invoke("Edit", &args).unwrap_err().kind, "InvalidArguments");
    }

    #[test]
    fn texture_scan_is_routed_and_takes_one_root_per_line() {
        assert_eq!(scan_roots("C:/a \r\n\n C:/b", "C:/mod"), ["C:/a", "C:/b", "C:/mod"]);
        assert!(scan_roots("", "").is_empty());
        let err = target().invoke("ScanTextures", &[json!("C:/a")]).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
    }

    #[test]
    fn writes_are_refused_outside_configured_roots() {
        let t = target();
        let err = t
            .invoke("Pack", &[json!([]), json!("C:/nowhere/x.ba2")])
            .unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
        let err = t.invoke("ExtractAll", &[json!("a.ba2"), json!("C:/nowhere")]).unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
    }

    #[test]
    fn output_policy_refuses_paths_outside_configured_roots() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path().join("out");
        let settings = Settings { output_folder: root.to_string_lossy().into_owned(), ..Settings::default() };
        let t = ArchiveTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        assert!(t.policy.ensure_inside_roots(&root.join("x.ba2")).is_ok());
        let sibling = dir.path().join("out.ba2");
        assert_eq!(t.policy.ensure_inside_roots(&sibling).unwrap_err().kind, "OutputDirNotAllowed");
    }
}
