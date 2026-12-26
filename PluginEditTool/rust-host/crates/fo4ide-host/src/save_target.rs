use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::output_policy::OutputPolicy;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::save_load_order;
use crate::settings::Settings;
use crate::tool_util::{
    display, extension_lower, json_value_arg, not_yet_migrated, radicle_err, string_list_arg,
};
use crate::write_guard::detect_running_processes;
use crate::update_install::sha256_hex;
use radicle_ffi::save::{SaveCleanOutcome, SaveCleanRequest, SavePluginCheck};
use radicle_ffi::RadicleLibrary;

const MAX_SAVE_BYTES: u64 = 1024 * 1024 * 1024;
const GAME_PROCESS: &str = "fallout4.exe";

pub struct SaveTarget {
    policy: OutputPolicy,
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
}

/// What a save's plugins were compared against.
struct PluginCheck {
    /// The load order for Radicle; empty when there is none that fits this save, so nothing counts as removed.
    load_order: Vec<String>,
    source: String,
    problem: Option<String>,
    found: SavePluginCheck,
}

impl PluginCheck {
    fn json(&self) -> Value {
        json!({
            "available": self.problem.is_none(),
            "source": self.source,
            "reason": self.problem,
            "loadOrder": self.load_order,
        })
    }
}

fn parse_request(args: &[Value], options_index: usize, plugins: Vec<String>) -> Result<SaveCleanRequest, RpcError> {
    let options = json_value_arg(args, options_index)?;
    let flag = |key: &str, default: bool| options.get(key).and_then(Value::as_bool).unwrap_or(default);
    let threads = options
        .get("terminateThreadIds")
        .and_then(Value::as_array)
        .map(|a| a.iter().filter_map(|v| v.as_u64().and_then(|n| u32::try_from(n).ok())).collect())
        .unwrap_or_default();
    let mut edits = Vec::new();
    for edit in options.get("globalEdits").and_then(Value::as_array).into_iter().flatten() {
        let form_id = edit.get("formId").and_then(|v| match v {
            Value::Number(n) => n.as_u64().and_then(|n| u32::try_from(n).ok()),
            Value::String(s) => u32::from_str_radix(s.trim_start_matches("0x").trim_start_matches("0X"), 16).ok(),
            _ => None,
        });
        let value = edit.get("value").and_then(Value::as_f64);
        match (form_id, value) {
            (Some(id), Some(v)) => edits.push((id, v as f32)),
            _ => return Err(RpcError::new("InvalidArguments", "globalEdits entries need formId and value")),
        }
    }
    Ok(SaveCleanRequest {
        purge_unattached_instances: flag("purgeUnattachedInstances", true),
        purge_undefined_elements: flag("purgeUndefinedElements", true),
        purge_orphan_change_forms: flag("purgeOrphanChangeForms", false),
        terminate_thread_ids: threads,
        active_plugins: plugins,
        global_edits: edits,
        create_backup: flag("createBackup", true),
    })
}

fn outcome_json(o: &SaveCleanOutcome) -> Value {
    json!({
        "dryRun": o.dry_run,
        "removedUnattachedInstances": o.removed_unattached_instances,
        "removedUndefinedElements": o.removed_undefined_elements,
        "terminatedThreads": o.terminated_threads,
        "removedOrphanChangeForms": o.removed_orphan_change_forms,
        "editedGlobals": o.edited_globals,
        "originalSize": o.original_size,
        "cleanedSize": o.cleaned_size,
        "bytesSaved": o.original_size as i64 - o.cleaned_size as i64,
    })
}

fn game_is_running() -> Result<bool, RpcError> {
    detect_running_processes()
        .map(|list| list.iter().any(|p| p.eq_ignore_ascii_case(GAME_PROCESS)))
        .map_err(|e| RpcError::new("ProcessCheckFailed", format!("Could not verify Fallout4.exe is closed: {e}")))
}

impl SaveTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            policy: OutputPolicy::new(runtime.clone(), settings.clone()),
            runtime,
            settings,
        }
    }

    fn save_path(args: &[Value]) -> Result<PathBuf, RpcError> {
        let raw = string_arg(args, 0).trim();
        if raw.is_empty() {
            return Err(RpcError::new("InvalidArguments", "savePath is required"));
        }
        let path = PathBuf::from(raw);
        let len = fs::metadata(&path)
            .map_err(|e| RpcError::new("SourceReadFailed", format!("{raw}: {e}")))?
            .len();
        if len > MAX_SAVE_BYTES {
            return Err(RpcError::new("SourceTooLarge", "Save file is larger than 1 GiB"));
        }
        Ok(path)
    }

    /// Checks the save against the `activeLoadOrder` argument, or else against the installed load order.
    fn check_plugins(
        &self,
        lib: &RadicleLibrary,
        args: &[Value],
        index: usize,
        bytes: &[u8],
    ) -> Result<PluginCheck, RpcError> {
        let resolved = match json_value_arg(args, index)? {
            Value::Null => save_load_order::resolve(lib, &self.runtime, &self.settings),
            _ => Ok(save_load_order::Reference {
                source: "the given load order".to_string(),
                names: string_list_arg(args, index, "activeLoadOrder")?,
            }),
        };
        let reference = match resolved {
            Ok(reference) => reference,
            Err(problem) => {
                return Ok(PluginCheck {
                    load_order: Vec::new(),
                    source: String::new(),
                    problem: Some(problem),
                    found: SavePluginCheck::default(),
                })
            }
        };
        let found = lib
            .save_missing_plugins(bytes, &reference.names)
            .map_err(|e| radicle_err("SaveParseFailed", e))?;
        let problem = (!found.comparable).then(|| {
            format!(
                "{} does not contain the save's first plugin (the game master), so it is not this save's load order.",
                reference.source
            )
        });
        Ok(PluginCheck {
            load_order: if found.comparable { reference.names } else { Vec::new() },
            source: reference.source,
            problem,
            found,
        })
    }

    /// The list a clean removes by: only one the caller passes back from a report on these bytes.
    fn clean_load_order(
        &self,
        lib: &RadicleLibrary,
        args: &[Value],
        bytes: &[u8],
    ) -> Result<Vec<String>, RpcError> {
        if json_value_arg(args, 2)?.is_null() {
            return Ok(Vec::new());
        }
        let options = json_value_arg(args, 1)?;
        if options.get("expectedFingerprint").and_then(Value::as_str) != Some(sha256_hex(bytes).as_str()) {
            return Err(RpcError::new(
                "SaveChanged",
                "The save changed since it was analyzed. Analyze it again before cleaning.",
            ));
        }
        let given = self.check_plugins(lib, args, 2, bytes)?;
        let from_install = options.get("loadOrderIsInstalled").and_then(Value::as_bool).unwrap_or(false);
        if from_install && !given.load_order.is_empty() {
            let now = self.check_plugins(lib, &[], 0, bytes)?;
            if now.problem.is_some()
                || now.found.missing_plugins != given.found.missing_plugins
                || now.found.missing_light_plugins != given.found.missing_light_plugins
            {
                return Err(RpcError::new(
                    "LoadOrderChanged",
                    "The installed load order changed since the save was analyzed. Analyze it again before cleaning.",
                ));
            }
        }
        Ok(given.load_order)
    }

    fn analyze(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let path = Self::save_path(args)?;
        let bytes = fs::read(&path).map_err(|e| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display())))?;
        let header = lib.save_header(&bytes).map_err(|e| radicle_err("SaveParseFailed", e))?;
        let check = self.check_plugins(lib, args, 1, &bytes)?;
        let health = lib
            .save_analyze_file(&path, &check.load_order)
            .map_err(|e| radicle_err("SaveAnalyzeFailed", e))?;
        let missing_full: HashSet<&str> = check.found.missing_plugins.iter().map(String::as_str).collect();
        let missing_light: HashSet<&str> = check.found.missing_light_plugins.iter().map(String::as_str).collect();
        let mut plugins = Vec::new();
        for (index, name) in header.plugins.iter().enumerate() {
            let missing = missing_full.contains(name.as_str());
            plugins.push(json!({"name": name, "isLight": false, "index": index, "missing": missing}));
        }
        for (index, name) in header.light_plugins.iter().enumerate() {
            let missing = missing_light.contains(name.as_str());
            plugins.push(json!({"name": name, "isLight": true, "index": index, "missing": missing}));
        }
        Ok(json!({
            "path": display(&path),
            "fileSize": bytes.len(),
            "fingerprint": sha256_hex(&bytes),
            "activeLoadOrderCount": check.load_order.len(),
            "pluginCheck": check.json(),
            "header": {
                "version": header.version,
                "saveNumber": header.save_number,
                "playerName": header.player_name,
                "level": header.level,
                "location": header.location,
                "playtime": header.playtime,
                "race": header.race,
                "sex": header.sex,
                "currentXp": header.current_xp,
                "requiredXp": header.required_xp,
                "filetime": header.filetime,
                "screenshotWidth": header.screenshot_width,
                "screenshotHeight": header.screenshot_height,
                "formVersion": header.form_version,
                "gameVersion": header.game_version,
            },
            "health": {
                "saveVersion": health.save_version,
                "saveNumber": health.save_number,
                "playerLevel": health.player_level,
                "stringTableCount": health.string_table_count,
                "stringTableCap": health.string_table_cap,
                "stringTableUsageRatio": health.string_table_usage_ratio,
                "stringTableBloated": health.string_table_bloated,
                "pluginCount": health.plugin_count,
                "lightPluginCount": health.light_plugin_count,
                "missingPluginCount": health.missing_plugin_count,
                "missingLightPluginCount": health.missing_light_plugin_count,
                "scriptDefCount": health.script_def_count,
                "scriptInstanceCount": health.script_instance_count,
                "unattachedInstanceCount": health.unattached_instance_count,
                "undefinedElementCount": health.undefined_element_count,
                "activeThreadCount": health.active_thread_count,
                "changeFormCount": health.change_form_count,
                "orphanChangeFormCount": health.orphan_change_form_count,
                "globalVariableCount": health.global_variable_count,
            },
            "f4se": {
                "status": health.f4se_status,
                "version": health.f4se_version,
                "runtimeVersion": health.f4se_runtime_version,
                "pluginCount": health.f4se_plugin_count,
                "chunkCount": health.f4se_chunk_count,
            },
            "plugins": plugins,
            "unavailableSections": ["scripts", "activeThreads", "globals", "changeForms"],
        }))
    }

    fn preview_clean(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let path = Self::save_path(args)?;
        let bytes = fs::read(&path).map_err(|e| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display())))?;
        let request = parse_request(args, 1, self.clean_load_order(lib, args, &bytes)?)?;
        let outcome = lib.save_preview_clean(&bytes, &request).map_err(|e| radicle_err("SaveCleanFailed", e))?;
        Ok(outcome_json(&outcome))
    }

    fn apply_clean(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let path = Self::save_path(args)?;
        let bytes = fs::read(&path).map_err(|e| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display())))?;
        let request = parse_request(args, 1, self.clean_load_order(lib, args, &bytes)?)?;
        let output_raw = string_arg(args, 3).trim();
        let output = self
            .policy
            .resolve_output_file(if output_raw.is_empty() { string_arg(args, 0) } else { output_raw })?;
        if extension_lower(&display(&output)) != "fos" {
            return Err(RpcError::new("InvalidArguments", "Cleaned saves must be written to a .fos file"));
        }
        let force = args.get(4).and_then(Value::as_bool).unwrap_or(false);
        self.policy.check_write_guard(&output, force)?;
        if game_is_running()? {
            return Err(RpcError::new("GameRunning", "Close Fallout4.exe before cleaning a save"));
        }
        // The native cleaner owns backup rotation when `create_backup` is set.
        let outcome = lib
            .save_apply_clean_file(&path, &bytes, &output, &request)
            .map_err(|e| radicle_err("SaveCleanFailed", e))?;
        let mut result = outcome_json(&outcome);
        result["backupCreated"] = json!(request.create_backup && backup_path(&output).exists());
        result["outputPath"] = json!(display(&output));
        Ok(result)
    }
}

fn backup_path(output: &Path) -> PathBuf {
    let mut name = output.as_os_str().to_os_string();
    name.push(".bak");
    PathBuf::from(name)
}

impl RpcTarget for SaveTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForSave" => Err(not_yet_migrated("save", method)),
            "AnalyzeSave" => self.analyze(args),
            "PreviewClean" => self.preview_clean(args),
            "ApplyClean" => self.apply_clean(args),
            _ => Err(RpcError::unknown_method("save", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target() -> SaveTarget {
        SaveTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(Settings::default())))
    }

    #[test]
    fn request_defaults_and_overrides() {
        let defaults = parse_request(&[], 1, vec!["A.esp".into()]).unwrap();
        assert!(defaults.purge_unattached_instances && defaults.purge_undefined_elements);
        assert!(!defaults.purge_orphan_change_forms && defaults.create_backup);
        let custom = parse_request(
            &[json!(""), json!({"purgeOrphanChangeForms": true, "createBackup": false, "terminateThreadIds": [3, 9],
                "globalEdits": [{"formId": "0x3B", "value": 2.5}, {"formId": 7, "value": 1}]})],
            1,
            vec![],
        )
        .unwrap();
        assert!(custom.purge_orphan_change_forms && !custom.create_backup);
        assert_eq!(custom.terminate_thread_ids, [3, 9]);
        assert_eq!(custom.global_edits, [(0x3B, 2.5), (7, 1.0)]);
        assert!(parse_request(&[json!(""), json!({"globalEdits": [{"formId": 1}]})], 1, vec![]).is_err());
    }

    #[test]
    fn apply_requires_save_file_and_radicle() {
        let t = target();
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        assert_eq!(t.invoke("ApplyClean", &[json!("a.fos")]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("AnalyzeSave", &[json!("a.fos")]).unwrap_err().kind, "RadicleUnavailable");
    }

    /// Only the header of a save, which is all the plugin check reads.
    fn save_header_bytes(plugins: &[&str]) -> Vec<u8> {
        fn text(out: &mut Vec<u8>, value: &str) {
            out.extend((value.len() as u16).to_le_bytes());
            out.extend(value.as_bytes());
        }
        let mut header = [15u32.to_le_bytes(), 1u32.to_le_bytes()].concat();
        text(&mut header, "Nora");
        header.extend(1u32.to_le_bytes());
        for value in ["Here", "0d", "HumanRace"] {
            text(&mut header, value);
        }
        header.extend([0u8; 26]); // sex, two XP floats, file time, empty screenshot
        let mut list = vec![plugins.len() as u8];
        for plugin in plugins {
            text(&mut list, plugin);
        }
        list.extend(0u16.to_le_bytes());
        let mut file = b"FO4_SAVEGAME".to_vec();
        file.extend((header.len() as u32).to_le_bytes());
        file.extend(header);
        file.push(68);
        text(&mut file, "1.10.984");
        file.extend((list.len() as u32).to_le_bytes());
        file.extend(list);
        file
    }

    /// Regression: cleaning compared the save against a list other than the one the screen showed, or removed by a
    /// list from another game.
    #[test]
    fn check_compares_against_the_given_list_and_removes_nothing_by_a_foreign_one() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let t = SaveTarget::new(runtime, Arc::new(RwLock::new(Settings::default())));
        let lib = t.policy.require_radicle().expect("RADICLE_DLL_PATH must load");
        let bytes = save_header_bytes(&["Fallout4.esm", "Gone.esp"]);

        let shown = t.check_plugins(lib, &[json!(["Fallout4.esm"])], 0, &bytes).unwrap();
        assert_eq!(shown.json()["loadOrder"], json!(["Fallout4.esm"]));
        assert_eq!(shown.found.missing_plugins, ["Gone.esp"]);

        for foreign in [json!(["Skyrim.esm"]), json!([])] {
            let check = t.check_plugins(lib, &[foreign], 0, &bytes).unwrap();
            assert_eq!(check.json()["available"], json!(false));
            assert!(check.load_order.is_empty() && check.found.missing_plugins.is_empty());
        }

        // A clean that passes no list back removes nothing by plugin, although one is installed.
        let instance = tempfile::tempdir().unwrap();
        for (file, text) in [
            ("ModOrganizer.ini", "selected_profile=Test\n"),
            ("profiles/Test/modlist.txt", ""),
            ("profiles/Test/plugins.txt", ""),
            ("Stock Game/Data/Fallout4.esm", ""),
        ] {
            let path = instance.path().join(file);
            fs::create_dir_all(path.parent().unwrap()).unwrap();
            fs::write(path, text).unwrap();
        }
        t.settings.write().unwrap().mo2_instance_path = instance.path().to_string_lossy().into_owned();
        assert_eq!(t.check_plugins(lib, &[], 0, &bytes).unwrap().load_order, ["Fallout4.esm"]);
        assert!(t.clean_load_order(lib, &[], &bytes).unwrap().is_empty());

        // Regression: a save overwritten after the report was cleaned by the list confirmed for the old one.
        let clean = |fingerprint: Value| {
            let options = json!({"expectedFingerprint": fingerprint});
            t.clean_load_order(lib, &[json!("a.fos"), options, json!(["Fallout4.esm"])], &bytes)
        };
        assert_eq!(clean(json!(sha256_hex(&bytes))).unwrap(), ["Fallout4.esm"]);
        for stale in [json!(sha256_hex(b"another save")), Value::Null] {
            assert_eq!(clean(stale).unwrap_err().kind, "SaveChanged");
        }

        // Regression: a plugin installed after the report was still removed from the save by the older list.
        fs::write(instance.path().join("profiles/Test/plugins.txt"), "*Gone.esp\n").unwrap();
        let installed = |from_install: bool| {
            let options =
                json!({"expectedFingerprint": sha256_hex(&bytes), "loadOrderIsInstalled": from_install});
            t.clean_load_order(lib, &[json!("a.fos"), options, json!(["Fallout4.esm"])], &bytes)
        };
        assert_eq!(installed(true).unwrap(), ["Fallout4.esm"]);
        fs::write(instance.path().join("Stock Game/Data/Gone.esp"), "").unwrap();
        assert_eq!(installed(true).unwrap_err().kind, "LoadOrderChanged");
        assert_eq!(installed(false).unwrap(), ["Fallout4.esm"]);
    }

    #[test]
    fn backup_path_appends_suffix() {
        assert_eq!(backup_path(Path::new("x/Save1.fos")), PathBuf::from("x/Save1.fos.bak"));
    }
}
