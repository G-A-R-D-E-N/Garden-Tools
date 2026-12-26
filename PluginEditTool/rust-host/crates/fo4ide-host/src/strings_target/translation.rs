use std::collections::hash_map::Entry;
use std::path::{Path, PathBuf};

use radicle_ffi::string_edit::TranslationDictionary;
use radicle_ffi::translation::TranslationQuery;
use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::{json, Value};

use super::{language_arg, request, Request, StringsTarget};
use crate::cell_target::geometry::open_shared_stack;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::radicle_err;
use crate::workspace_session::normalize_session_key;

fn count_arg(args: &[Value], index: usize, default: usize) -> usize {
    args.get(index)
        .and_then(Value::as_u64)
        .and_then(|v| usize::try_from(v).ok())
        .unwrap_or(default)
}

// Constraint: (plugin, source, target, filter, state, offset, limit, dictionary, format), as the panel sends them.
fn query_args(args: &[Value]) -> Result<TranslationQuery, RpcError> {
    let target_language = if string_arg(args, 2).trim().is_empty() {
        String::new()
    } else {
        language_arg(args, 2)?
    };
    Ok(TranslationQuery {
        source_language: language_arg(args, 1)?,
        target_language,
        filter: string_arg(args, 3).to_string(),
        state: string_arg(args, 4).trim().to_string(),
        offset: count_arg(args, 5, 0),
        limit: count_arg(args, 6, 200),
        format: string_arg(args, 8).trim().to_ascii_lowercase(),
    })
}

// Constraint: the panel sends rows as a document string; other callers send the array or object itself.
fn rows_arg(args: &[Value]) -> Result<String, RpcError> {
    match args.get(1) {
        Some(Value::String(text)) if !text.trim().is_empty() => Ok(text.clone()),
        Some(value @ (Value::Array(_) | Value::Object(_))) => Ok(value.to_string()),
        _ => Err(RpcError::new("TranslationRowsMissing", "There are no translation rows to apply")),
    }
}

fn check_languages(args: &[Value], source: usize, target: usize) -> Result<(String, String), RpcError> {
    if string_arg(args, target).trim().is_empty() {
        return Err(RpcError::new("TargetLanguageMissing", "A target language is required"));
    }
    Ok((language_arg(args, source)?, language_arg(args, target)?))
}

fn apply_report(raw: &str) -> Result<Value, String> {
    serde_json::from_str(raw).map_err(|e| format!("Invalid JSON returned by Radicle: {e}"))
}

fn apply_failed(e: impl ToString) -> RpcError {
    RpcError::new("TranslationApplyFailed", e.to_string())
}

impl StringsTarget {
    pub(super) fn translation_collect(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let query = query_args(args)?;
        let path = self.loaded_plugin(string_arg(args, 0).trim())?;
        let mut source = self.current_plugin(lib, &path)?;
        let mut target = None;
        let mut pending = false;
        if source.is_localized().map_err(|e| radicle_err("TranslationCollectFailed", e))? {
            self.load_tables(lib, &mut source, &path, &query.source_language)?;
            if !query.target_language.is_empty() {
                let mut handle = self.current_plugin(lib, &path)?;
                pending = self.load_tables(lib, &mut handle, &path, &query.target_language)?;
                target = Some(handle);
            }
        }
        let dictionaries = self.dictionaries.lock().expect("translation dictionaries lock poisoned");
        let name = string_arg(args, 7).trim();
        let dictionary = match name {
            "" => None,
            _ => Some(dictionaries.get(name).ok_or_else(|| {
                RpcError::new("TranslationDictionaryMissing", format!("No dictionary named {name}"))
            })?),
        };
        let page = source
            .translation_page(target.as_ref(), &query, dictionary)
            .map_err(|e| radicle_err("TranslationCollectFailed", e))?;
        let mut page = serde_json::from_str::<Value>(&page)
            .map_err(|e| RpcError::new("TranslationCollectFailed", e.to_string()))?;
        if pending {
            page["pending"] = Value::Bool(true);
        }
        let pair = format!("{}>{}", query.source_language, query.target_language);
        page["hasDictionary"] = Value::Bool(dictionaries.contains_key(&pair));
        Ok(page)
    }

    // Constraint: (plugin, rows, source, target, fillUntranslated, dryRun), as the panel sends them.
    pub(super) fn translation_apply(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let rows = rows_arg(args)?;
        let mut req = request(self, args, 3)?;
        let dry_run = bool_arg(args, 5);
        if !dry_run {
            self.refuse_official(&req, "PluginReadOnly")?;
            self.refuse_game_data(&mut req)?;
        }
        self.ensure_open(&req)?;
        let localized = {
            let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            Self::open_session(&mut sessions, &req)?.plugin.is_localized().map_err(apply_failed)?
        };
        let mut report = if localized {
            let fill = args.get(4).and_then(Value::as_bool).unwrap_or(true);
            self.apply_to_stage(args, &req, &rows, fill, dry_run)?
        } else {
            let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            let session = if dry_run {
                Self::open_session(&mut sessions, &req)?
            } else {
                self.writable_session(&mut sessions, &req)?
            };
            if dry_run {
                let raw = session.plugin.translation_apply_inline(&rows, "en", true).map_err(apply_failed)?;
                apply_report(&raw).map_err(apply_failed)?
            } else {
                session.run_transactional(lib, "TranslationApplyFailed", |plugin| {
                    let raw = plugin.translation_apply_inline(&rows, "en", false).map_err(|e| e.to_string())?;
                    let report = apply_report(&raw)?;
                    let changed = report["applied"].as_u64().unwrap_or(0) > 0;
                    Ok((report, changed))
                })?
            }
        };
        let changed = report["applied"].as_u64().unwrap_or(0) + report["filled"].as_u64().unwrap_or(0) > 0;
        report["plugin"] = json!(string_arg(args, 0).trim());
        report["dryRun"] = json!(dry_run);
        report["pending"] = json!(changed && !dry_run);
        Ok(report)
    }

    fn apply_to_stage(
        &self,
        args: &[Value],
        req: &Request,
        rows: &str,
        fill: bool,
        dry_run: bool,
    ) -> Result<Value, RpcError> {
        let (source_language, target_language) = check_languages(args, 2, 3)?;
        if source_language == target_language {
            return Err(RpcError::new("TranslationSameLanguage", "Source and target language must differ"));
        }
        self.edit_stage(req, |target, scope| {
            let source = scope.current(&source_language)?;
            let raw = scope.plugins[0]
                .translation_apply_tables(rows, &source, target, &target_language, fill, dry_run)
                .map_err(apply_failed)?;
            let report = apply_report(&raw).map_err(apply_failed)?;
            let changed = !dry_run && report["tables"].as_array().is_some_and(|tables| !tables.is_empty());
            Ok((report, changed))
        })
    }

    // Constraint: (plugin, source, target, targetPlugin, offset, limit); the dictionary lives as long as the host.
    pub(super) fn dictionary_build(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let (source_language, target_language) = check_languages(args, 1, 2)?;
        let path = self.loaded_plugin(string_arg(args, 0).trim())?;
        let other = string_arg(args, 3).trim();
        let target_path = if other.is_empty() { path.clone() } else { self.loaded_plugin(other)? };
        let mut source = self.current_plugin(lib, &path)?;
        let mut target = self.current_plugin(lib, &target_path)?;
        let localized = |plugin: &PluginHandle| {
            plugin.is_localized().map_err(|e| radicle_err("TranslationCollectFailed", e))
        };
        if path == target_path {
            if !localized(&source)? {
                return Err(RpcError::new(
                    "TranslationDictionarySourceMissing",
                    "A plugin that is not localized needs a target plugin to build a dictionary from",
                ));
            }
            if source_language == target_language {
                return Err(RpcError::new("TranslationSameLanguage", "Source and target language must differ"));
            }
        }
        if localized(&source)? {
            self.load_tables(lib, &mut source, &path, &source_language)?;
        }
        if localized(&target)? {
            self.load_tables(lib, &mut target, &target_path, &target_language)?;
        }
        let name = format!("{source_language}>{target_language}");
        let mut dictionaries = self.dictionaries.lock().expect("translation dictionaries lock poisoned");
        let dictionary = match dictionaries.entry(name.clone()) {
            Entry::Occupied(found) => found.into_mut(),
            Entry::Vacant(empty) => empty.insert(
                TranslationDictionary::create(lib).map_err(|e| radicle_err("TranslationCollectFailed", e))?,
            ),
        };
        let raw = dictionary
            .add(&source, &target, count_arg(args, 4, 0), count_arg(args, 5, 100).clamp(1, 2000))
            .map_err(|e| radicle_err("TranslationCollectFailed", e))?;
        let mut report = serde_json::from_str::<Value>(&raw)
            .map_err(|e| RpcError::new("TranslationCollectFailed", e.to_string()))?;
        report["name"] = json!(name);
        report["sourceLanguage"] = json!(source_language);
        report["targetLanguage"] = json!(target_language);
        Ok(report)
    }

    pub(super) fn loaded_plugin(&self, name: &str) -> Result<PathBuf, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        guard
            .plugins
            .iter()
            .find(|p| p.filename.eq_ignore_ascii_case(name))
            .map(|p| PathBuf::from(&p.path))
            .ok_or_else(|| RpcError::new("PluginNotLoaded", format!("Plugin is not loaded: {name}")))
    }

    fn current_plugin(&self, lib: &RadicleLibrary, path: &Path) -> Result<PluginHandle, RpcError> {
        let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        if let Some(session) = sessions.get(&normalize_session_key(path)) {
            return session.snapshot_plugin(lib);
        }
        lib.read_plugin(path).map_err(|e| radicle_err("SourcePluginUnreadable", e))
    }

    // Constraint: unsaved staged tables are what the user sees; true when this read them.
    fn load_tables(
        &self,
        lib: &RadicleLibrary,
        plugin: &mut PluginHandle,
        path: &Path,
        language: &str,
    ) -> Result<bool, RpcError> {
        let folder = path.parent().map(Path::to_path_buf).unwrap_or_default();
        let data = self.policy.active_game_data_dir().unwrap_or_else(|| folder.clone());
        let loaded: Vec<String> = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            guard.plugins.iter().map(|p| p.filename.clone()).collect()
        };
        let load_order = |dir: &Path, plugins: &[String]| {
            lib.archive_load_order(dir, &[], plugins).map_err(|e| radicle_err("StringTablesLoadFailed", e))
        };
        // Constraint: the last archive wins, so the plugin folder's follow the Data ones.
        let mut archives = load_order(&data, &loaded)?;
        if data != folder {
            let own: Vec<String> = path.file_name().iter().map(|n| n.to_string_lossy().into_owned()).collect();
            archives.extend(load_order(&folder, &own)?);
        }
        let archives: Vec<PathBuf> = archives.into_iter().map(PathBuf::from).collect();
        let assets = open_shared_stack(lib, &[folder.clone(), data], &archives)
            .map_err(|e| radicle_err("StringTablesLoadFailed", e))?;
        let overlay = self.stage_overlay(path, language)?;
        let strings = overlay.as_ref().map_or(&folder, |stage| &stage.0).join("Strings");
        plugin
            .load_strings(&strings, language, &assets)
            .map_err(|e| radicle_err("StringTablesLoadFailed", e))?;
        Ok(overlay.is_some())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn panel_arguments_become_a_query() {
        let args = [
            json!("A.esp"), json!("EN"), json!("fr"), json!("sword"), json!("all"),
            json!(500), json!(500), json!(""), json!("CSV"),
        ];
        let query = query_args(&args).unwrap();
        assert_eq!((query.source_language.as_str(), query.target_language.as_str()), ("en", "fr"));
        assert_eq!((query.offset, query.limit, query.format.as_str()), (500, 500, "csv"));
        assert!(query_args(&[json!("A.esp"), json!("en")]).unwrap().target_language.is_empty());
    }

    #[test]
    fn apply_arguments_need_rows_and_a_target_language() {
        let text = json!("[{}]");
        assert_eq!(rows_arg(&[json!("A.esp"), text]).unwrap(), "[{}]");
        assert_eq!(rows_arg(&[json!("A.esp"), json!([{"key": "k"}])]).unwrap(), r#"[{"key":"k"}]"#);
        assert_eq!(rows_arg(&[json!("A.esp"), json!(" ")]).unwrap_err().kind, "TranslationRowsMissing");
        let missing = check_languages(&[json!("en"), json!("")], 0, 1).unwrap_err();
        assert_eq!(missing.kind, "TargetLanguageMissing");
        assert_eq!(check_languages(&[json!("EN"), json!("fr")], 0, 1).unwrap(), ("en".into(), "fr".into()));
    }
}
