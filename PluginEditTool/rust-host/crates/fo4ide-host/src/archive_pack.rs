use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::{Mutex, OnceLock};

use radicle_ffi::archive::{Ba2EditInput, Ba2PackInput, Ba2PackedPart};
use serde_json::{json, Value};

use crate::archive_filter::{
    ensure_unique_destinations, refuse_official_archive, refuse_official_outputs, split_part_path,
    PackSettings,
};
use crate::archive_target::ArchiveTarget;
use crate::file_guard::FileGuard;
use crate::folder_files;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::{
    display, ensure_extension, extension_lower, json_array_arg, json_value_arg, publish_set,
    radicle_err, refuse_link, same_destination, string_list_arg,
};
use crate::write_guard::is_path_writable_under;

const MAX_PACK_INPUT_BYTES: u64 = 2 * 1024 * 1024 * 1024;

fn in_place_edit_lock() -> std::sync::MutexGuard<'static, ()> {
    static LOCK: OnceLock<Mutex<()>> = OnceLock::new();
    LOCK.get_or_init(|| Mutex::new(()))
        .lock()
        .unwrap_or_else(|e| e.into_inner())
}

fn read_within(path: &Path, budget: u64, confine: Option<&FileGuard>) -> Result<Vec<u8>, RpcError> {
    let failed = |e: std::io::Error| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display()));
    let file = match confine {
        Some(guard) => guard.open_confined(path)?,
        None => fs::File::open(path).map_err(failed)?,
    };
    let mut data = Vec::new();
    file.take(budget.saturating_add(1)).read_to_end(&mut data).map_err(failed)?;
    if data.len() as u64 > budget {
        return Err(RpcError::new("PackTooLarge", "Pack inputs exceed the 2 GiB in-memory limit"));
    }
    Ok(data)
}

fn source_name(file: &Path, source: &Path, root: &str) -> Result<String, RpcError> {
    let outside = || {
        RpcError::new("InvalidArguments", format!("{} is not inside rootDirectory", file.display()))
    };
    if root.is_empty() {
        let rel = match file.strip_prefix(source) {
            Ok(rel) if !rel.as_os_str().is_empty() => rel,
            _ => Path::new(file.file_name().ok_or_else(outside)?),
        };
        return Ok(rel.to_string_lossy().into_owned());
    }
    let resolved = match file.strip_prefix(source) {
        Ok(rel) if !rel.as_os_str().is_empty() => fs::canonicalize(source).map(|s| s.join(rel)),
        _ => fs::canonicalize(file),
    };
    let base = fs::canonicalize(root).map_err(|_| outside())?;
    let rel = resolved.map_err(|_| outside())?;
    let rel = rel.strip_prefix(&base).map_err(|_| outside())?;
    Ok(rel.to_string_lossy().into_owned())
}

struct ExportCounts {
    plugins: usize,
    main: usize,
    textures: usize,
    loose: usize,
}

fn written_file(path: &Path, kind: &str, bytes: usize) -> Value {
    json!({"path": display(path), "kind": kind, "bytes": bytes})
}

fn written_part(mut part: Value, kind: &str) -> Value {
    part["kind"] = json!(kind);
    part["entries"] = part["fileCount"].clone();
    part
}

fn export_report(mod_name: &str, loose: bool, out_dir: &Path, counts: ExportCounts, written: Vec<Value>) -> Value {
    let sum = |key: &str| written.iter().filter_map(|row| row[key].as_u64()).sum::<u64>();
    json!({
        "ok": true,
        "modName": mod_name,
        "format": if loose { "loose" } else { "ba2" },
        "outputDir": display(out_dir),
        "pluginCount": counts.plugins,
        "mainArchiveCount": counts.main,
        "textureArchiveCount": counts.textures,
        "looseFileCount": counts.loose,
        "totalBytes": sum("bytes"),
        "sharedBytes": sum("sharedBytes"),
        "writtenFiles": written,
    })
}

impl ArchiveTarget {
    pub(crate) fn prepare_ba2_output(
        &self,
        raw: &str,
        overwrite: bool,
        force: bool,
    ) -> Result<PathBuf, RpcError> {
        let lib = self.lib()?;
        let output = ensure_extension(self.policy.resolve_output_file(raw)?, "ba2");
        self.policy.ensure_inside_roots(&output)?;
        refuse_official_archive(lib, &output)?;
        refuse_link(&output)?;
        self.policy.check_write_guard(&output, force)?;
        if output.exists() && !overwrite {
            return Err(RpcError::new(
                "ArchiveOutputExists",
                format!("{} already exists", output.display()),
            ));
        }
        Ok(output)
    }

    pub(crate) fn plan_parts(
        &self,
        output: &Path,
        parts: Vec<Ba2PackedPart>,
        split: bool,
        overwrite: bool,
        outputs: &mut Vec<(PathBuf, Vec<u8>)>,
    ) -> Result<Vec<Value>, RpcError> {
        if parts.is_empty() {
            return Err(RpcError::new("NothingToPack", "No files to write to the archive"));
        }
        let leftover = split_part_path(output, parts.len());
        if split && leftover.exists() {
            return Err(RpcError::new(
                "ArchiveOutputExists",
                format!(
                    "{} is left over from an earlier split; remove it or choose another name",
                    leftover.display()
                ),
            ));
        }
        let mut rows = Vec::with_capacity(parts.len());
        for (index, part) in parts.into_iter().enumerate() {
            let target = split_part_path(output, index);
            if !overwrite && target.exists() {
                return Err(RpcError::new(
                    "ArchiveOutputExists",
                    format!("{} already exists", target.display()),
                ));
            }
            if index > 0 {
                refuse_official_archive(self.lib()?, &target)?;
            }
            rows.push(json!({
                "path": display(&target),
                "bytes": part.bytes.len(),
                "fileCount": part.file_count,
                "sharedChunks": part.shared_chunks,
                "sharedBytes": part.shared_bytes,
            }));
            outputs.push((target, part.bytes));
        }
        Ok(rows)
    }

    fn collect_pack_inputs(
        &self,
        sources: &[String],
        root: &str,
        settings: &PackSettings,
        confine: Option<&FileGuard>,
    ) -> Result<Vec<Ba2PackInput>, RpcError> {
        let root = root.trim();
        let mut files: Vec<(PathBuf, String)> = Vec::new();
        for source in sources {
            let path = PathBuf::from(source.trim());
            if path.is_dir() {
                let mut found = Vec::new();
                if folder_files::collect_regular_files(&path, &mut found)? {
                    return Err(RpcError::new(
                        "FolderTooLarge",
                        format!("{} has more files than one pack can scan", path.display()),
                    ));
                }
                for file in found {
                    let rel = source_name(&file, &path, root)?;
                    files.push((file, rel));
                }
            } else if path.is_file() {
                let rel = source_name(&path, &path, root)?;
                files.push((path, rel));
            } else {
                return Err(RpcError::new("SourceMissing", format!("{source} does not exist")));
            }
        }
        let lib = self.lib()?;
        let mut total = 0u64;
        let mut inputs = Vec::with_capacity(files.len());
        for (path, rel) in files {
            let sanitized = lib
                .ba2_sanitize_relative_path(&rel)
                .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
            let data = read_within(&path, MAX_PACK_INPUT_BYTES - total, confine)?;
            total += data.len() as u64;
            inputs.push(Ba2PackInput {
                path: sanitized,
                data,
                compression: settings.file_compression(),
            });
        }
        Ok(inputs)
    }

    pub(crate) fn pack(&self, args: &[Value]) -> Result<Value, RpcError> {
        let sources = string_list_arg(args, 0, "sources")?;
        let format = string_arg(args, 2).trim().to_ascii_lowercase();
        let textures = match format.as_str() {
            "" | "general" => false,
            "dds" | "textures" => true,
            other => {
                return Err(RpcError::new(
                    "InvalidArguments",
                    format!("format must be General or DDS, got {other}"),
                ))
            }
        };
        let compress = args.get(4).and_then(Value::as_bool).unwrap_or(true);
        let force = bool_arg(args, 5);
        let overwrite = bool_arg(args, 6);
        let settings = PackSettings::parse(&json_value_arg(args, 7)?, compress)?;
        // Constraint: the MCP layer confines no paths, so a call it marks is checked here.
        let confine = bool_arg(args, 8).then_some(&self.guard);
        if let Some(guard) = confine {
            for source in &sources {
                guard.validate_read_path(source)?;
            }
        }
        let output = self.prepare_ba2_output(string_arg(args, 1), overwrite, force)?;
        let inputs = self.collect_pack_inputs(&sources, string_arg(args, 3), &settings, confine)?;
        if inputs.is_empty() {
            return Err(RpcError::new("NothingToPack", "No files found in the sources"));
        }
        let parts = self
            .lib()?
            .ba2_pack_files(&inputs, &settings.options(textures))
            .map_err(|e| radicle_err("Ba2PackFailed", e))?;
        let mut outputs = Vec::new();
        let written = self.plan_parts(&output, parts, settings.split_mb != 0, overwrite, &mut outputs)?;
        publish_set(&outputs, overwrite, "ArchiveOutputExists")?;
        Ok(json!({"ok": true, "fileCount": inputs.len(), "parts": written}))
    }

    pub(crate) fn edit(&self, args: &[Value]) -> Result<Value, RpcError> {
        let archive = string_arg(args, 0).trim();
        let edits = json_array_arg(args, 1, "edits")?;
        let force = bool_arg(args, 4);
        let overwrite = bool_arg(args, 5);
        let output_raw = string_arg(args, 2).trim();
        // Constraint: the MCP layer confines no paths, so a call it marks is checked here.
        let confine = bool_arg(args, 6).then_some(&self.guard);
        if let Some(guard) = confine {
            guard.validate_read_path(archive)?;
            for edit in edits.iter().filter(|edit| edit.get("remove").and_then(Value::as_bool) != Some(true)) {
                guard.validate_read_path(edit.get("sourcePath").and_then(Value::as_str).unwrap_or(""))?;
            }
        }
        let in_place = output_raw.is_empty()
            || same_destination(
                &ensure_extension(self.policy.resolve_output_file(output_raw)?, "ba2"),
                Path::new(archive),
            );
        if in_place && !overwrite {
            return Err(RpcError::new(
                "ArchiveOutputExists",
                "Replacing the archive in place requires overwrite=true",
            ));
        }
        if in_place && extension_lower(archive) != "ba2" {
            return Err(RpcError::new(
                "InvalidArguments",
                "In-place edits need an archive with the .ba2 extension",
            ));
        }
        let _in_place_guard = if in_place { Some(in_place_edit_lock()) } else { None };
        let reader = self.open(archive)?;
        let textures = reader.summary().map_err(|e| radicle_err("Ba2ReadFailed", e))?.textures;
        drop(reader);
        let settings = PackSettings::parse(&json_value_arg(args, 3)?, true)?;
        let output = self.prepare_ba2_output(if in_place { archive } else { output_raw }, overwrite, force)?;
        let lib = self.lib()?;
        let mut inputs = Vec::with_capacity(edits.len());
        for edit in &edits {
            let relative = edit.get("relativePath").and_then(Value::as_str).unwrap_or("").trim();
            if relative.is_empty() {
                return Err(RpcError::new("InvalidArguments", "Every edit needs a relativePath"));
            }
            let path = lib
                .ba2_sanitize_relative_path(relative)
                .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
            let remove = edit.get("remove").and_then(Value::as_bool).unwrap_or(false);
            let data = if remove {
                Vec::new()
            } else {
                let source = edit.get("sourcePath").and_then(Value::as_str).unwrap_or("").trim();
                read_within(Path::new(source), u64::MAX, confine)?
            };
            inputs.push(Ba2EditInput {
                path,
                data,
                remove,
                compression: settings.file_compression(),
            });
        }
        let parts = lib
            .ba2_repack(Path::new(archive), &inputs, &settings.options(textures))
            .map_err(|e| radicle_err("Ba2PackFailed", e))?;
        let mut outputs = Vec::new();
        let written = self.plan_parts(&output, parts, settings.split_mb != 0, overwrite, &mut outputs)?;
        publish_set(&outputs, overwrite, "ArchiveOutputExists")?;
        Ok(json!({"ok": true, "editCount": inputs.len(), "inPlace": in_place, "parts": written}))
    }

    pub(crate) fn export_mod(&self, args: &[Value]) -> Result<Value, RpcError> {
        let spec = json_value_arg(args, 0)?;
        let text = |key: &str| spec.get(key).and_then(Value::as_str).unwrap_or("").trim().to_string();
        let flag = |key: &str, default: bool| spec.get(key).and_then(Value::as_bool).unwrap_or(default);
        let mod_name = text("modName");
        if !crate::tool_util::is_plain_file_name(&mod_name) {
            return Err(RpcError::new("InvalidArguments", "modName must be a plain file name"));
        }
        let loose = match text("format").to_ascii_lowercase().as_str() {
            "" | "ba2" => false,
            "loose" => true,
            other => return Err(RpcError::new("InvalidArguments", format!("format must be ba2 or loose, got {other}"))),
        };
        let overwrite = flag("overwrite", false);
        let force = flag("forceGameDataOverride", false);
        let out_dir = self.policy.resolve_output_dir(&text("outputDir"))?;
        self.policy.check_write_guard(&out_dir, force)?;
        let settings = PackSettings::parse(
            &json!({
                "shareData": flag("shareData", false),
                "splitMb": spec.get("splitMb").and_then(Value::as_u64).unwrap_or(0),
                "compressionMode": spec.get("compressionMode"),
            }),
            flag("compress", true),
        )?;
        let plugins = spec.get("plugins").and_then(Value::as_array).cloned().unwrap_or_default();
        let assets = spec.get("assets").and_then(Value::as_array).cloned().unwrap_or_default();
        let mut outputs: Vec<(PathBuf, Vec<u8>)> = Vec::new();
        let mut written = Vec::new();
        for plugin in &plugins {
            let name = plugin.get("name").and_then(Value::as_str).unwrap_or("").trim();
            let source = plugin.get("sourcePath").and_then(Value::as_str).unwrap_or("").trim();
            if !crate::tool_util::is_plain_file_name(name) {
                return Err(RpcError::new("InvalidArguments", "plugin name must be a plain file name"));
            }
            let target = out_dir.join(name);
            let bytes = fs::read(source)
                .map_err(|e| RpcError::new("SourceReadFailed", format!("{source}: {e}")))?;
            if target.exists() && !overwrite {
                return Err(RpcError::new("ArchiveOutputExists", format!("{} already exists", target.display())));
            }
            self.policy.check_write_guard(&target, force)?;
            written.push(written_file(&target, "plugin", bytes.len()));
            outputs.push((target, bytes));
        }
        let lib = self.lib()?;
        let mut general = Vec::new();
        let mut textures = Vec::new();
        let mut total = 0u64;
        for asset in &assets {
            let source = asset.get("sourcePath").and_then(Value::as_str).unwrap_or("").trim();
            let relative = asset.get("relativePath").and_then(Value::as_str).unwrap_or("").trim();
            let sanitized = lib
                .ba2_sanitize_relative_path(relative)
                .map_err(|e| RpcError::new("InvalidArchivePath", e.to_string()))?;
            if sanitized.trim().is_empty() {
                return Err(RpcError::new("InvalidArchivePath", format!("{relative} is not a valid path")));
            }
            let data = read_within(Path::new(source), MAX_PACK_INPUT_BYTES - total, None)?;
            total += data.len() as u64;
            if loose {
                let target = out_dir.join(sanitized.replace('\\', "/"));
                if !is_path_writable_under(&target, &out_dir) {
                    return Err(RpcError::new("PathTraversalBlocked", "Asset path escapes the output directory"));
                }
                if target.exists() && !overwrite {
                    return Err(RpcError::new("ArchiveOutputExists", format!("{} already exists", target.display())));
                }
                self.policy.check_write_guard(&target, force)?;
                written.push(written_file(&target, "loose", data.len()));
                outputs.push((target, data));
                continue;
            }
            let input = Ba2PackInput { path: sanitized, data, compression: settings.file_compression() };
            if extension_lower(relative) == "dds" {
                textures.push(input);
            } else {
                general.push(input);
            }
        }
        let counts = ExportCounts {
            plugins: plugins.len(),
            main: general.len(),
            textures: textures.len(),
            loose: if loose { assets.len() } else { 0 },
        };
        for (suffix, kind, is_textures, inputs) in [("Main", "ba2-main", false, general), ("Textures", "ba2-textures", true, textures)] {
            if inputs.is_empty() {
                continue;
            }
            let output = self.prepare_ba2_output(
                &display(&out_dir.join(format!("{mod_name} - {suffix}.ba2"))),
                overwrite,
                force,
            )?;
            let parts = lib
                .ba2_pack_files(&inputs, &settings.options(is_textures))
                .map_err(|e| radicle_err("Ba2PackFailed", e))?;
            let rows = self.plan_parts(&output, parts, settings.split_mb != 0, overwrite, &mut outputs)?;
            written.extend(rows.into_iter().map(|row| written_part(row, kind)));
        }
        refuse_official_outputs(lib, &outputs)?;
        ensure_unique_destinations(&outputs)?;
        publish_set(&outputs, overwrite, "ArchiveOutputExists")?;
        Ok(export_report(&mod_name, loose, &out_dir, counts, written))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::write_guard::link_dir;
    use std::sync::{Arc, RwLock};

    #[test]
    fn reads_stop_at_the_remaining_budget() {
        let dir = tempfile::tempdir().unwrap();
        let file = dir.path().join("a.txt");
        fs::write(&file, b"1234").unwrap();
        assert_eq!(read_within(&file, 4, None).unwrap(), b"1234");
        assert_eq!(read_within(&file, 3, None).unwrap_err().kind, "PackTooLarge");
    }

    // Regression: a source folder swapped for a link after the path check was packed from outside the roots.
    #[test]
    fn a_confined_source_is_judged_by_the_file_that_opens() {
        let (data, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        fs::write(outside.path().join("secret.txt"), b"s").unwrap();
        fs::write(data.path().join("a.txt"), b"a").unwrap();
        link_dir(outside.path(), &data.path().join("swapped"));
        let settings = Settings { data_folder: data.path().to_string_lossy().into_owned(), ..Settings::default() };
        let target = ArchiveTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let swapped = data.path().join("swapped").join("secret.txt");
        let read = |path: &Path| read_within(path, 16, Some(&target.guard));
        assert_eq!(read(&swapped).unwrap_err().kind, "PathOutsideAllowedRoots");
        assert_eq!(read(&data.path().join("a.txt")).unwrap(), b"a");
    }

    #[test]
    fn a_confined_pack_or_edit_reads_only_inside_the_roots() {
        let (root, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (data, linked) = (root.path().join("Data"), root.path().join("DataLink"));
        fs::create_dir_all(data.join("mod")).unwrap();
        fs::write(data.join("mod/a.txt"), b"a").unwrap();
        let secret = outside.path().join("secret.txt");
        fs::write(&secret, b"s").unwrap();
        link_dir(&data, &linked);
        link_dir(outside.path(), &data.join("escape"));
        let settings = Settings { data_folder: linked.to_string_lossy().into_owned(), ..Settings::default() };
        let target = ArchiveTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let out = data.join("out.ba2");

        let pack = |source: &Path, confine: bool| {
            let args = [
                json!([source]), json!(&out), json!(""), json!(""),
                json!(true), json!(false), json!(false), Value::Null, json!(confine),
            ];
            target.invoke("Pack", &args).unwrap_err().kind
        };
        for source in [secret.clone(), outside.path().to_path_buf(), data.join("escape"), data.join("escape/secret.txt")] {
            assert_eq!(pack(&source, true), "PathOutsideAllowedRoots", "{}", source.display());
        }
        for source in [data.join("mod/a.txt"), linked.join("mod")] {
            assert_eq!(pack(&source, true), "RadicleUnavailable", "{}", source.display());
        }
        assert_eq!(pack(&secret, false), "RadicleUnavailable");

        let edit = |archive: &Path, source: &Path, confine: bool| {
            let edits = json!([
                {"relativePath": "a.txt", "sourcePath": source},
                {"relativePath": "b.txt", "remove": true},
            ]);
            let args = [json!(archive), edits, json!(&out), Value::Null, json!(false), json!(false), json!(confine)];
            target.invoke("Edit", &args).unwrap_err().kind
        };
        let (inside, good) = (data.join("mod/in.ba2"), data.join("mod/a.txt"));
        assert_eq!(edit(&outside.path().join("in.ba2"), &good, true), "PathOutsideAllowedRoots");
        assert_eq!(edit(&data.join("escape/in.ba2"), &good, true), "PathOutsideAllowedRoots");
        assert_eq!(edit(&inside, &secret, true), "PathOutsideAllowedRoots");
        assert_eq!(edit(&inside, &data.join("escape/secret.txt"), true), "PathOutsideAllowedRoots");
        assert_eq!(edit(&linked.join("mod/in.ba2"), &good, true), "RadicleUnavailable");
        assert_eq!(edit(&inside, &secret, false), "RadicleUnavailable");
    }

    #[test]
    fn export_report_carries_the_fields_the_panel_reads() {
        let part = json!({"path": "out/Mod - Main.ba2", "bytes": 10, "fileCount": 2, "sharedBytes": 4});
        let written = vec![written_file(Path::new("out/Mod.esp"), "plugin", 3), written_part(part, "ba2-main")];
        let counts = ExportCounts { plugins: 1, main: 2, textures: 0, loose: 0 };
        let report = export_report("Mod", false, Path::new("out"), counts, written);
        assert_eq!(report["format"], "ba2");
        assert_eq!(report["outputDir"], "out");
        assert_eq!(report["pluginCount"], 1);
        assert_eq!(report["mainArchiveCount"], 2);
        assert_eq!(report["totalBytes"], 13);
        assert_eq!(report["sharedBytes"], 4);
        assert_eq!(report["writtenFiles"][1]["kind"], "ba2-main");
        assert_eq!(report["writtenFiles"][1]["entries"], 2);
    }

    #[test]
    fn source_names_compare_resolved_paths_against_the_root() {
        let dir = tempfile::tempdir().unwrap();
        fs::create_dir_all(dir.path().join("assets/sub")).unwrap();
        fs::write(dir.path().join("assets/sub/x.txt"), b"1").unwrap();
        let root = dir.path().join("assets/sub/..");
        let root = root.to_str().unwrap();
        let source = dir.path().join("assets/sub");
        let file = source.join("x.txt");
        assert_eq!(Path::new(&source_name(&file, &source, root).unwrap()), Path::new("sub/x.txt"));
        assert_eq!(Path::new(&source_name(&file, &file, root).unwrap()), Path::new("sub/x.txt"));
        assert_eq!(source_name(&file, &source, "").unwrap(), "x.txt");
        assert_eq!(source_name(&file, &file, "").unwrap(), "x.txt");
    }
}
