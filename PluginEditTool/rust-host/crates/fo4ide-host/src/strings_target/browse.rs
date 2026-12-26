use std::path::{Path, PathBuf};

use radicle_ffi::localization::StringSource;
use radicle_ffi::{EnvHandle, RadicleLibrary};
use serde_json::{json, Value};

use super::resolve::{apply_table_source_metadata, format_listed_table_row, resolve_strings_dir_with_ba2, GameArchives};
use super::types::SkippedArchive;
use super::{language_arg, StringsTarget, DEFAULT_LANGUAGE};
use crate::output_policy::OutputPolicy;
use crate::plugin_save_guard::refuse_game_data_write;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::{display, names_stream, publish, radicle_err};
use crate::workspace_hook::plugin_key;
use crate::write_guard::WriteGuardVerdict;

/// The English .STRINGS bytes of `id` in a loaded plugin, loose or archived, from the first root that has it.
// ponytail: only the plugin's own and the base game's archives; pass the environment's GameArchives if others matter.
pub(crate) fn plugin_string(
    lib: &RadicleLibrary,
    env: &EnvHandle,
    plugin_index: usize,
    plugin_name: &str,
    roots: &[PathBuf],
    id: u32,
) -> Result<Option<Vec<u8>>, RpcError> {
    let game = GameArchives::base_game(lib);
    for root in roots {
        let strings_dir = root.join("Strings");
        let resolved = resolve_strings_dir_with_ba2(lib, root, &strings_dir, plugin_name, DEFAULT_LANGUAGE, &game)?;
        let text = lib
            .strings_snapshot(env, &resolved.effective_dir, DEFAULT_LANGUAGE)
            .and_then(|snapshot| snapshot.lookup_bytes(plugin_index, StringSource::Normal, id))
            .map_err(|e| radicle_err("StringTablesLoadFailed", e))?;
        if text.is_some() {
            return Ok(text);
        }
    }
    Ok(None)
}

pub(super) fn parse_source_arg(args: &[Value], index: usize) -> Result<StringSource, RpcError> {
    let raw = string_arg(args, index).trim();
    if raw.is_empty() {
        return Ok(StringSource::Normal);
    }
    StringSource::from_kind(raw).ok_or_else(|| {
        RpcError::new(
            "InvalidStringKind",
            format!("Expected STRINGS, DLSTRINGS, or ILSTRINGS, got '{raw}'"),
        )
    })
}

fn optional_filter_arg(args: &[Value], index: usize) -> Option<&str> {
    let raw = string_arg(args, index).trim();
    (!raw.is_empty()).then_some(raw)
}

fn parse_page_arg(args: &[Value], index: usize, default: usize, label: &str) -> Result<usize, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(default),
        Some(value) => {
            let raw = value
                .as_i64()
                .ok_or_else(|| RpcError::new("InvalidArguments", format!("{label} must be an integer")))?;
            usize::try_from(raw)
                .map_err(|_| RpcError::new("InvalidArguments", format!("{label} must be non-negative")))
        }
    }
}

fn resolve_export_destination(
    policy: &OutputPolicy,
    output_path_raw: &str,
    force: bool,
    data_dirs: &[PathBuf],
    new_file_only: bool,
) -> Result<(PathBuf, WriteGuardVerdict), RpcError> {
    let out_path = policy.resolve_output_file(output_path_raw)?;
    if !out_path.extension().is_some_and(|e| e.eq_ignore_ascii_case("json")) {
        return Err(RpcError::new("InvalidArguments", "A string export is written to a .json file"));
    }
    if names_stream(&out_path) {
        return Err(RpcError::new("InvalidArguments", "A file name cannot contain ':'"));
    }
    if new_file_only && out_path.symlink_metadata().is_ok() {
        return Err(RpcError::new(
            "OutputExists",
            format!("Refusing to replace {}; export to a new file name", out_path.display()),
        ));
    }
    refuse_game_data_write(&out_path, data_dirs)?;
    let verdict = policy.check_write_guard(&out_path, force)?;
    Ok((out_path, verdict))
}

fn parse_radicle_json(raw: &str, err_kind: &str) -> Result<Value, RpcError> {
    serde_json::from_str(raw)
        .map_err(|e| RpcError::new(err_kind, format!("Invalid JSON returned by Radicle: {e}")))
}

fn ensure_export_complete(value: &Value) -> Result<(), RpcError> {
    if value.get("truncated").and_then(Value::as_bool).unwrap_or(false) {
        let matched = value.get("total").and_then(Value::as_u64).unwrap_or(0);
        let collected = value.get("returned").and_then(Value::as_u64).unwrap_or(0);
        return Err(RpcError::new(
            "StringExportTruncated",
            format!(
                "String export scan was truncated after collecting {collected} of {matched} matches; \
                 the table exceeds the scan limit and cannot be exported completely"
            ),
        ));
    }
    Ok(())
}

fn missing_table_error(
    label: &str,
    plugin: &str,
    language: &str,
    skipped_archives: &[SkippedArchive],
) -> RpcError {
    if !skipped_archives.is_empty() {
        let failures: Vec<String> = skipped_archives.iter().map(|a| format!("{}: {}", a.path, a.reason)).collect();
        return RpcError::new(
            "StringTablesLoadFailed",
            format!(
                "No {label} found for {plugin} ({language}), and {} archive(s) failed to read: {}",
                skipped_archives.len(),
                failures.join("; ")
            ),
        );
    }
    RpcError::new(
        "StringTableNotFound",
        format!("No {label} found for {plugin} ({language})"),
    )
}

impl StringsTarget {
    /// A plugin and language with a staged entry that was never written reports `pending`.
    pub(super) fn list_tables(&self, args: &[Value]) -> Result<Value, RpcError> {
        let language = language_arg(args, 1)?;
        let plugin = string_arg(args, 0);
        let lib = self.policy.require_radicle()?;
        let key = (plugin_key(&self.runtime, &self.sessions, plugin.trim())?, language.clone());
        let pending = self
            .staged
            .lock()
            .expect("staged string tables lock poisoned")
            .get(&key)
            .is_some_and(|entry| !entry.saved);
        self.with_snapshot(plugin, &language, |snapshot, index, resolved| {
            let mut tables = Vec::new();
            for source in StringSource::ALL {
                let failed = |e| radicle_err("StringTablesLoadFailed", e);
                let Some(path) = snapshot.table_path(index, source).map_err(failed)? else {
                    continue;
                };
                let raw = lib
                    .string_table_entries_json(Path::new(&path), source, None, 0, 1)
                    .map_err(failed)?;
                let mut row = format_listed_table_row(source, &path, resolved);
                row["count"] = parse_radicle_json(&raw, "StringTablesLoadFailed")?["total"].clone();
                if pending {
                    row["pending"] = json!(true);
                }
                tables.push(row);
            }
            Ok(json!({"tables": tables, "skippedArchives": resolved.skipped_archives}))
        })
    }

    pub(super) fn get_strings(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim().to_string();
        let language = language_arg(args, 1)?;
        let source = parse_source_arg(args, 2)?;
        let filter = optional_filter_arg(args, 3);
        let offset = parse_page_arg(args, 4, 0, "offset")?;
        let limit = parse_page_arg(args, 5, 0, "limit")?;
        let lib = self.policy.require_radicle()?;

        self.with_snapshot(&plugin, &language, |snapshot, index, resolved| {
            let Some(snapshot_path) = snapshot
                .table_path(index, source)
                .map_err(|e| radicle_err("StringTablesLoadFailed", e))?
            else {
                if !resolved.skipped_archives.is_empty() {
                    return Err(missing_table_error(
                        &format!("{} table", source.kind()),
                        &plugin,
                        &language,
                        &resolved.skipped_archives,
                    ));
                }
                return Ok(json!({
                    "plugin": plugin,
                    "language": language,
                    "kind": source.kind(),
                    "path": Value::Null,
                    "total": 0,
                    "offset": offset,
                    "limit": limit,
                    "returned": 0,
                    "rows": [],
                    "skippedArchives": resolved.skipped_archives,
                }));
            };
            let raw = lib
                .string_table_entries_json(Path::new(&snapshot_path), source, filter, offset, limit)
                .map_err(|e| radicle_err("StringTableReadFailed", e))?;
            let mut value = parse_radicle_json(&raw, "StringTableReadFailed")?;
            if let Some(obj) = value.as_object_mut() {
                let rows = obj.remove("entries").unwrap_or_else(|| json!([]));
                obj.insert("rows".into(), rows);
                obj.insert("limit".into(), json!(limit));
                obj.insert("plugin".into(), json!(plugin));
                obj.insert("language".into(), json!(language));
                apply_table_source_metadata(obj, source, &snapshot_path, resolved);
                obj.insert("skippedArchives".into(), json!(resolved.skipped_archives));
            }
            Ok(value)
        })
    }

    pub(super) fn export_strings(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = string_arg(args, 0).trim().to_string();
        let language = language_arg(args, 1)?;
        let source = parse_source_arg(args, 2)?;
        let output_path_raw = string_arg(args, 3).trim().to_string();
        let filter = optional_filter_arg(args, 4);
        let force = bool_arg(args, 5);
        let new_file_only = bool_arg(args, 6);
        let lib = self.policy.require_radicle()?;
        let destination = (!output_path_raw.is_empty())
            .then(|| {
                let data_dirs = self.workspace.game_data_dirs();
                resolve_export_destination(&self.policy, &output_path_raw, force, &data_dirs, new_file_only)
            })
            .transpose()?;

        self.with_snapshot(&plugin, &language, |snapshot, index, resolved| {
            let snapshot_path = snapshot
                .table_path(index, source)
                .map_err(|e| radicle_err("StringTablesLoadFailed", e))?
                .ok_or_else(|| {
                    missing_table_error(
                        &format!("{} table", source.kind()),
                        &plugin,
                        &language,
                        &resolved.skipped_archives,
                    )
                })?;
            let raw = lib
                .string_table_entries_json(Path::new(&snapshot_path), source, filter, 0, 0)
                .map_err(|e| radicle_err("StringTableReadFailed", e))?;
            let value = parse_radicle_json(&raw, "StringTableReadFailed")?;
            ensure_export_complete(&value)?;
            let pretty = serde_json::to_string_pretty(&value)
                .map_err(|e| RpcError::new("StringExportFailed", format!("Failed to serialize strings: {e}")))?;
            let Some((out_path, verdict)) = &destination else {
                return Ok(Value::String(pretty));
            };
            if let Some(parent) = out_path.parent().filter(|p| !p.as_os_str().is_empty()) {
                std::fs::create_dir_all(parent).map_err(|e| {
                    RpcError::new("StringExportFailed", format!("Failed to create {}: {e}", parent.display()))
                })?;
            }
            if new_file_only {
                publish(out_path, pretty.as_bytes(), false, "OutputExists")?;
            } else {
                std::fs::write(out_path, pretty).map_err(|e| {
                    RpcError::new("StringExportFailed", format!("Failed to write {}: {e}", out_path.display()))
                })?;
            }
            let exported = value.get("returned").and_then(Value::as_u64).unwrap_or(0);
            let total = value.get("total").and_then(Value::as_u64).unwrap_or(exported);
            Ok(json!({
                "ok": true,
                "path": display(out_path),
                "plugin": plugin,
                "language": language,
                "kind": source.kind(),
                "total": total,
                "exported": exported,
                "skippedArchives": resolved.skipped_archives,
                "writeGuard": verdict.to_json(),
            }))
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use crate::workspace_target::WorkspaceTarget;
    use std::sync::{Arc, RwLock};

    fn empty_target() -> StringsTarget {
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(Settings::default()));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        StringsTarget::new(runtime, settings, &workspace)
    }

    #[test]
    fn parse_source_arg_defaults_and_rejects_unknown_kind() {
        assert_eq!(parse_source_arg(&[], 0).unwrap(), StringSource::Normal);
        assert_eq!(
            parse_source_arg(&[json!("dlstrings")], 0).unwrap(),
            StringSource::Dl
        );
        assert_eq!(
            parse_source_arg(&[json!("ILSTRINGS")], 0).unwrap(),
            StringSource::Il
        );
        assert_eq!(
            parse_source_arg(&[json!("BADKIND")], 0).unwrap_err().kind,
            "InvalidStringKind"
        );
    }

    #[test]
    fn browse_rpcs_fail_cleanly_without_radicle_dll() {
        let target = empty_target();
        let err_get = target
            .invoke("GetStrings", &[json!("Sample.esp"), json!("en"), json!("STRINGS")])
            .unwrap_err();
        assert_eq!(err_get.kind, "RadicleUnavailable");

        let err_export = target
            .invoke(
                "ExportStrings",
                &[json!("Sample.esp"), json!("en"), json!("STRINGS"), json!("out.json")],
            )
            .unwrap_err();
        assert_eq!(err_export.kind, "RadicleUnavailable");

        let err_collect = target
            .invoke("TranslationCollect", &[json!("Sample.esp"), json!("en")])
            .unwrap_err();
        assert_eq!(err_collect.kind, "RadicleUnavailable");
    }

    #[test]
    fn export_strings_without_an_output_path_passes_argument_checks() {
        let target = empty_target();
        let err = target
            .invoke("ExportStrings", &[json!("Sample.esp"), json!("en"), json!("STRINGS")])
            .unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");
    }

    #[test]
    fn parse_page_arg_defaults_and_rejects_non_integers() {
        assert_eq!(parse_page_arg(&[], 0, 5, "limit").unwrap(), 5);
        assert_eq!(parse_page_arg(&[Value::Null], 0, 5, "limit").unwrap(), 5);
        assert_eq!(parse_page_arg(&[json!(42)], 0, 0, "offset").unwrap(), 42);
        for bad in [json!("abc"), json!(1.5), json!(true), json!({}), json!(-1)] {
            let err = parse_page_arg(&[bad.clone()], 0, 0, "offset").unwrap_err();
            assert_eq!(err.kind, "InvalidArguments", "expected rejection for {bad}");
        }
    }

    #[test]
    fn get_strings_rejects_non_integer_paging_before_radicle_check() {
        let target = empty_target();
        let err = target
            .invoke(
                "GetStrings",
                &[json!("Sample.esp"), json!("en"), json!("STRINGS"), json!(""), json!("bad"), json!(10)],
            )
            .unwrap_err();
        assert_eq!(err.kind, "InvalidArguments");
    }

    #[test]
    fn export_destination_rejects_paths_outside_configured_roots() {
        let target = empty_target();
        let err_no_root = resolve_export_destination(&target.policy, "out.json", false, &[], false).unwrap_err();
        assert_eq!(err_no_root.kind, "OutputDirNotAllowed");

        let runtime = RadicleRuntime::without_library();
        let allowed_root = std::env::temp_dir().join("fo4ide_strings_allowed_root");
        let outside = std::env::temp_dir().join("fo4ide_strings_outside").join("out.json");
        let mut cfg = Settings::default();
        cfg.output_folder = allowed_root.to_string_lossy().into_owned();
        let settings = Arc::new(RwLock::new(cfg));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        let scoped_target = StringsTarget::new(runtime, settings, &workspace);

        let err_outside = resolve_export_destination(
            &scoped_target.policy,
            &outside.to_string_lossy(),
            false,
            &[],
            false,
        )
        .unwrap_err();
        assert_eq!(err_outside.kind, "OutputDirNotAllowed");

        let inside = allowed_root.join("out.json");
        let (resolved_path, verdict) = resolve_export_destination(
            &scoped_target.policy,
            &inside.to_string_lossy(),
            false,
            &[],
            false,
        )
        .unwrap();
        assert_eq!(resolved_path, inside);
        assert!(verdict.allowed);

        for name in ["Mod.esp", "Mod.ESM", "Mod.esl. "] {
            let plugin = allowed_root.join(name);
            let err = resolve_export_destination(&scoped_target.policy, &plugin.to_string_lossy(), true, &[], false)
                .unwrap_err();
            assert_eq!(err.kind, "InvalidArguments", "{name}");
        }
    }

    #[test]
    fn export_destination_takes_only_json_and_can_refuse_existing_files() {
        let root = tempfile::tempdir().unwrap();
        let cfg = Settings { output_folder: root.path().to_string_lossy().into_owned(), ..Settings::default() };
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(cfg));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        let target = StringsTarget::new(runtime, settings, &workspace);
        let resolve = |name: &str, new_file_only: bool| {
            let path = root.path().join(name);
            resolve_export_destination(&target.policy, &path.to_string_lossy(), false, &[], new_file_only)
        };
        for name in ["modlist.txt", "Textures.ba2", "noextension"] {
            assert_eq!(resolve(name, false).unwrap_err().kind, "InvalidArguments", "{name}");
        }
        std::fs::write(root.path().join("taken.json"), b"{}").unwrap();
        assert_eq!(resolve("taken.json", true).unwrap_err().kind, "OutputExists");
        assert_eq!(resolve("taken.json:x.json", true).unwrap_err().kind, "InvalidArguments");
        resolve("taken.json", false).unwrap();
        resolve("new.JSON", true).unwrap();
    }

    #[test]
    fn missing_table_error_surfaces_skipped_archives() {
        let err_skipped = missing_table_error(
            "STRINGS table",
            "Sample.esp",
            "en",
            &[SkippedArchive { path: "bad.ba2".into(), reason: "corrupt archive".into() }],
        );
        assert_eq!(err_skipped.kind, "StringTablesLoadFailed");
        assert!(err_skipped.message.contains("1 archive(s) failed to read"));
        assert!(err_skipped.message.contains("bad.ba2: corrupt archive"));

        let err_missing = missing_table_error("STRINGS table", "Sample.esp", "en", &[]);
        assert_eq!(err_missing.kind, "StringTableNotFound");
    }

    #[test]
    fn export_refuses_truncated_filtered_scan() {
        let truncated = json!({
            "kind": "STRINGS",
            "total": 12,
            "offset": 0,
            "returned": 12,
            "truncated": true,
            "entries": [],
        });
        let err = ensure_export_complete(&truncated).unwrap_err();
        assert_eq!(err.kind, "StringExportTruncated");
        assert!(err.message.contains("truncated"));
        assert!(
            !err.message.contains("filter"),
            "truncated export must not suggest narrowing the filter: {}",
            err.message
        );

        let complete = json!({
            "kind": "STRINGS",
            "total": 2,
            "offset": 0,
            "returned": 2,
            "entries": [],
        });
        assert!(ensure_export_complete(&complete).is_ok());
        assert!(ensure_export_complete(&json!({"truncated": false})).is_ok());
    }

    #[cfg(windows)]
    #[test]
    fn export_destination_rejects_write_guard_blocking_process() {
        let root = tempfile::tempdir().unwrap();
        let game_root = root.path().join("Game");
        let data = game_root.join("Data");
        std::fs::create_dir_all(&data).unwrap();
        let exe_name = std::env::current_exe()
            .ok()
            .and_then(|path| path.file_name().map(|name| name.to_string_lossy().into_owned()))
            .expect("test executable should have a file name");
        std::fs::write(game_root.join(exe_name), b"").unwrap();

        let runtime = RadicleRuntime::without_library();
        runtime.env_state.write().unwrap().data_folder = data.to_string_lossy().into_owned();
        let mut cfg = Settings::default();
        cfg.output_folder = data.to_string_lossy().into_owned();
        let settings = Arc::new(RwLock::new(cfg));
        let workspace = WorkspaceTarget::new(runtime.clone(), settings.clone());
        let target = StringsTarget::new(runtime, settings, &workspace);
        let out_path = data.join("export.json");

        let err = resolve_export_destination(&target.policy, &out_path.to_string_lossy(), false, &[], false)
            .unwrap_err();
        assert_eq!(err.kind, "GameOrCkRunning");
        assert!(!out_path.exists());

        let (resolved, verdict) =
            resolve_export_destination(&target.policy, &out_path.to_string_lossy(), true, &[], false).unwrap();
        assert_eq!(resolved, out_path);
        assert!(verdict.allowed);
        assert!(verdict.overridden);

        let refused =
            resolve_export_destination(&target.policy, &out_path.to_string_lossy(), true, std::slice::from_ref(&data), false)
                .unwrap_err();
        assert_eq!(refused.kind, "PluginReadOnly");
    }
}
