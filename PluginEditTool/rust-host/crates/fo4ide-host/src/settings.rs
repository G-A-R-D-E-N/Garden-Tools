
use std::fs::{self, OpenOptions};
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, RwLock};
use std::time::{Duration, Instant};

use serde::{Deserialize, Serialize};
use serde_json::{json, Map, Value};

use crate::dialogs::{self, FileDialogs};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::write_guard::{detect_running_processes, evaluate_game_data_write_guard};

#[path = "settings_open_code.rs"]
mod open_code;
pub use open_code::{build_opencode_mcp_config, default_opencode_config_path, write_opencode_mcp_config};

static TEMP_FILE_SEQ: AtomicU64 = AtomicU64::new(1);

fn write_private_atomic(target_path: &Path, body: &[u8]) -> Result<(), String> {
    if let Some(parent) = target_path.parent() {
        fs::create_dir_all(parent)
            .map_err(|e| format!("Could not create directory for {}: {e}", target_path.display()))?;
    }
    let seq = TEMP_FILE_SEQ.fetch_add(1, Ordering::Relaxed);
    let temp = PathBuf::from(format!(
        "{}.{}.{}.tmp",
        target_path.display(),
        std::process::id(),
        seq
    ));
    let mut opts = OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    let mut file = opts
        .open(&temp)
        .map_err(|e| format!("Could not create temporary {}: {e}", temp.display()))?;
    if let Err(err) = file.write_all(body).and_then(|()| file.sync_all()) {
        drop(file);
        let _ = fs::remove_file(&temp);
        return Err(format!("Could not write temporary {}: {err}", temp.display()));
    }
    drop(file);
    if let Err(err) = fs::rename(&temp, target_path) {
        let _ = fs::remove_file(&temp);
        return Err(format!("Could not replace {}: {err}", target_path.display()));
    }
    Ok(())
}

fn resolve_absolute_path(path: &Path) -> PathBuf {
    if path.is_absolute() {
        path.to_path_buf()
    } else if let Ok(cwd) = std::env::current_dir() {
        cwd.join(path)
    } else {
        path.to_path_buf()
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "PascalCase")]
pub struct Settings {
    #[serde(default)]
    pub ai_provider: String,
    #[serde(default)]
    pub anthropic_api_key: String,
    #[serde(default)]
    pub model: String,
    #[serde(default)]
    pub gemini_api_key: String,
    #[serde(default)]
    pub gemini_model: String,
    #[serde(default)]
    pub claude_code_path: String,
    #[serde(default)]
    pub open_code_path: String,
    #[serde(default)]
    pub open_code_model: String,
    #[serde(default)]
    pub open_code_mcp_enabled: bool,
    #[serde(default)]
    pub ollama_url: String,
    #[serde(default)]
    pub ollama_model: String,
    #[serde(default)]
    pub output_folder: String,
    #[serde(default)]
    pub fallout4_path: String,
    #[serde(default)]
    pub data_folder: String,
    #[serde(default)]
    pub mo2_instance_path: String,
    #[serde(default)]
    pub new_plugin_folder: String,
    #[serde(default)]
    pub previs_output_folder: String,
    #[serde(default)]
    pub ck_wiki_path: String,
    #[serde(default)]
    pub papyrus_compiler_path: String,
    #[serde(default)]
    pub papyrus_base_imports: String,
    #[serde(default)]
    pub ffmpeg_path: String,
    #[serde(default)]
    pub xwma_encode_path: String,
    #[serde(default)]
    pub pronunciation_dictionary_path: String,
    #[serde(default)]
    pub archive2_path: String,
    #[serde(default)]
    pub image_upscaler_path: String,
    #[serde(default)]
    pub read_large_plugins_into_memory: bool,
    #[serde(default = "default_true")]
    pub auto_check_updates: bool,
    #[serde(default)]
    pub update_repository: String,
    #[serde(flatten)]
    pub extra: Map<String, Value>,
}

fn default_true() -> bool {
    true
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            ai_provider: String::new(),
            anthropic_api_key: String::new(),
            model: String::new(),
            gemini_api_key: String::new(),
            gemini_model: String::new(),
            claude_code_path: String::new(),
            open_code_path: String::new(),
            open_code_model: String::new(),
            open_code_mcp_enabled: false,
            ollama_url: String::new(),
            ollama_model: String::new(),
            output_folder: String::new(),
            fallout4_path: String::new(),
            data_folder: String::new(),
            mo2_instance_path: String::new(),
            new_plugin_folder: String::new(),
            previs_output_folder: String::new(),
            ck_wiki_path: String::new(),
            papyrus_compiler_path: String::new(),
            papyrus_base_imports: String::new(),
            ffmpeg_path: String::new(),
            xwma_encode_path: String::new(),
            pronunciation_dictionary_path: String::new(),
            archive2_path: String::new(),
            image_upscaler_path: String::new(),
            read_large_plugins_into_memory: false,
            auto_check_updates: true,
            update_repository: String::new(),
            extra: Map::new(),
        }
    }
}

impl Settings {
    pub fn normalize_with_env(&mut self) {
        if !self.previs_output_folder.is_empty()
            && !Path::new(&self.previs_output_folder).is_absolute()
        {
            self.previs_output_folder.clear();
        }
        apply_env(&mut self.fallout4_path, "FALLOUT4_PATH");
        apply_env(&mut self.data_folder, "FO4_DATA_PATH");
        apply_env(&mut self.ck_wiki_path, "CK_WIKI_PATH");
        apply_env(&mut self.papyrus_compiler_path, "PAPYRUS_COMPILER_PATH");
        apply_env(&mut self.papyrus_base_imports, "PAPYRUS_BASE_IMPORTS");
        apply_env(&mut self.ffmpeg_path, "FFMPEG_PATH");
        apply_env(&mut self.xwma_encode_path, "XWMAENCODE_PATH");
        apply_env(&mut self.archive2_path, "ARCHIVE2_PATH");
        apply_env(&mut self.open_code_path, "OPENCODE_PATH");
    }

    pub fn redacted_json(&self) -> Value {
        let mut value = serde_json::to_value(self).unwrap_or_else(|_| json!({}));
        if let Some(obj) = value.as_object_mut() {
            obj.remove("AnthropicApiKey");
            obj.remove("GeminiApiKey");
            obj.insert(
                "hasAnthropicApiKey".to_string(),
                Value::Bool(!self.anthropic_api_key.is_empty()),
            );
            obj.insert(
                "hasGeminiApiKey".to_string(),
                Value::Bool(!self.gemini_api_key.is_empty()),
            );
        }
        value
    }
}

fn apply_env(target: &mut String, key: &str) {
    if let Ok(val) = std::env::var(key) {
        if !val.trim().is_empty() {
            *target = val;
        }
    }
}

#[derive(Clone)]
pub struct SettingsStore {
    path: PathBuf,
}

impl SettingsStore {
    pub fn new(path: PathBuf) -> Self {
        Self { path }
    }

    pub fn path(&self) -> &Path {
        &self.path
    }

    pub fn load(&self) -> Result<Settings, String> {
        if !self.path.exists() {
            let mut defaults = Settings::default();
            defaults.normalize_with_env();
            return Ok(defaults);
        }
        let raw = fs::read_to_string(&self.path)
            .map_err(|e| format!("Could not open settings file: {e}"))?;
        let raw = raw.trim_start_matches('\u{feff}');
        let mut parsed: Settings = serde_json::from_str(raw)
            .map_err(|e| format!("Could not parse settings file: {e}"))?;
        parsed.normalize_with_env();
        Ok(parsed)
    }

    pub fn save(&self, settings: &Settings) -> Result<(), String> {
        let text = serde_json::to_string_pretty(settings)
            .map_err(|e| format!("Could not serialize settings: {e}"))?;
        write_private_atomic(&self.path, text.as_bytes())
    }
}

pub struct SettingsTarget {
    store: SettingsStore,
    current: Arc<RwLock<Settings>>,
    runtime: RadicleRuntime,
    config_dir: PathBuf,
    host_exe: PathBuf,
    load_error: Option<String>,
    dialogs: Arc<dyn FileDialogs>,
}

impl SettingsTarget {
    pub fn new(
        store: SettingsStore,
        current: Arc<RwLock<Settings>>,
        runtime: RadicleRuntime,
        config_dir: PathBuf,
        host_exe: PathBuf,
        load_error: Option<String>,
    ) -> Self {
        Self {
            store,
            current,
            runtime,
            config_dir,
            host_exe,
            load_error,
            dialogs: dialogs::no_dialogs(),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub fn snapshot(&self) -> Settings {
        self.current.read().expect("settings lock poisoned").clone()
    }

    fn effective_data_dir(&self) -> PathBuf {
        let s = self.snapshot();
        if !s.data_folder.is_empty() {
            PathBuf::from(&s.data_folder)
        } else if !s.fallout4_path.is_empty() {
            PathBuf::from(&s.fallout4_path).join("Data")
        } else {
            PathBuf::new()
        }
    }

    fn save_settings_json(&self, raw: &str) -> String {
        if let Some(err) = &self.load_error {
            return format!(
                "Save blocked: settings.json failed to parse at startup ({err}). Fix or remove {} and restart FO4IDE before saving.",
                self.store.path().display()
            );
        }
        let Ok(payload) = serde_json::from_str::<Value>(raw) else {
            return "Invalid settings payload.".to_string();
        };
        let Some(obj) = payload.as_object() else {
            return "Invalid settings payload.".to_string();
        };
        if let Some(err) = validate_full_path_field(obj, "NewPluginFolder")
            .or_else(|| validate_full_path_field(obj, "PrevisOutputFolder"))
            .or_else(|| validate_update_repo(obj))
        {
            return err;
        }

        let mut guard = self.current.write().expect("settings lock poisoned");
        let mut candidate = guard.clone();
        apply_settings_patch(&mut candidate, obj);
        match self.store.save(&candidate) {
            Ok(()) => {
                *guard = candidate;
                "Settings saved.".to_string()
            }
            Err(err) => format!("Save failed: {err}"),
        }
    }

    fn install_open_code_mcp(&self, model: Option<&str>) -> Value {
        let target = default_opencode_config_path(&self.config_dir);
        let data_dir = self.effective_data_dir();
        let guard_dir = (!data_dir.as_os_str().is_empty()).then_some(data_dir.as_path());
        let saved = self.snapshot().open_code_model;
        let model = model.unwrap_or(&saved).trim();
        open_code::install_mcp(&target, &self.host_exe, &self.config_dir, guard_dir, model)
    }

    fn detect_tool_locations(&self) -> Value {
        let s = self.snapshot();
        let data_derived = if !s.fallout4_path.is_empty() {
            Path::new(&s.fallout4_path)
                .join("Data")
                .to_string_lossy()
                .into_owned()
        } else {
            String::new()
        };
        let effective_data = if !s.data_folder.is_empty() {
            s.data_folder.clone()
        } else {
            data_derived.clone()
        };
        json!({
            "fallout4Path": location_entry(&s.fallout4_path, &s.fallout4_path, "auto"),
            "dataFolder": location_entry(&s.data_folder, &effective_data, "derived"),
            "mo2Instance": location_entry(&s.mo2_instance_path, &s.mo2_instance_path, "auto"),
            "newPluginFolder": location_entry(&s.new_plugin_folder, &s.new_plugin_folder, "derived"),
            "previsOutputFolder": location_entry(&s.previs_output_folder, &s.previs_output_folder, "derived"),
            "ckWikiPath": location_entry(&s.ck_wiki_path, &s.ck_wiki_path, "auto"),
            "ffmpegPath": location_entry(&s.ffmpeg_path, &s.ffmpeg_path, "auto"),
            "xwmaEncodePath": location_entry(&s.xwma_encode_path, &s.xwma_encode_path, "auto"),
            "pronunciationDictionaryPath": if s.pronunciation_dictionary_path.trim().is_empty() {
                json!({
                    "configured": "",
                    "detected": "",
                    "effective": "(bundled CMUdict)",
                    "exists": true,
                    "source": "bundled",
                })
            } else {
                location_entry(&s.pronunciation_dictionary_path, &s.pronunciation_dictionary_path, "auto")
            },
            "papyrusCompilerPath": location_entry(&s.papyrus_compiler_path, &s.papyrus_compiler_path, "auto"),
            "archive2Path": location_entry(&s.archive2_path, &s.archive2_path, "auto"),
            "imageUpscalerPath": location_entry(&s.image_upscaler_path, &s.image_upscaler_path, "auto"),
            "openCodePath": location_entry(&s.open_code_path, &detect_cli_or_default(&s.open_code_path, "opencode"), "auto"),
        })
    }

    fn check_write_guard(&self, target_path: &str, allow_override: bool) -> Value {
        let data_dir = self.effective_data_dir();
        let running = detect_running_processes();
        let running_ref = running.as_deref().map_err(String::as_str);
        evaluate_game_data_write_guard(Path::new(target_path), &data_dir, allow_override, running_ref)
            .to_json()
    }

    fn run_doctor(&self) -> Value {
        let locations = self.detect_tool_locations();
        let radicle_loaded = self.runtime.library.is_some();
        let data_folder_exists = self.effective_data_dir().is_dir();
        let settings_ok = self.load_error.is_none();
        let healthy = radicle_loaded && data_folder_exists && settings_ok;
        json!({
            "healthy": healthy,
            "host": "rust-tauri-waiter",
            "configDir": self.config_dir.to_string_lossy(),
            "radicleLoaded": radicle_loaded,
            "radicleLoadError": self.runtime.load_error,
            "settingsLoadError": self.load_error,
            "locations": locations,
        })
    }
}

impl RpcTarget for SettingsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetSettings" => Ok(Value::String(self.snapshot().redacted_json().to_string())),
            "SaveSettings" => Ok(Value::String(self.save_settings_json(string_arg(args, 0)))),
            "DetectToolLocations" => Ok(Value::String(self.detect_tool_locations().to_string())),
            "TestClaude" => Ok(Value::String(probe_cli_version(
                string_arg(args, 0),
                "claude",
            ))),
            "TestOpenCode" => Ok(Value::String(probe_cli_version(
                string_arg(args, 0),
                "opencode",
            ))),
            "OpenCodeAuthStatus" => Ok(Value::String(open_code::auth_status(string_arg(args, 0)).to_string())),
            "ListOpenCodeModels" => Ok(Value::String(open_code::list_models(string_arg(args, 0)).to_string())),
            "LoginOpenCode" => Ok(Value::String(open_code::login(string_arg(args, 0)).to_string())),
            "InstallOpenCodeMcp" => {
                let model = args.first().and_then(Value::as_str);
                Ok(Value::String(self.install_open_code_mcp(model).to_string()))
            }
            "GetPapyrusLspCommand" => Ok(Value::String(
                crate::papyrus_lsp::client_command(&self.host_exe, &self.config_dir).to_string(),
            )),
            "GetOpenCodeMcpConfig" => {
                let cfg = build_opencode_mcp_config(&self.host_exe, &self.config_dir);
                Ok(Value::String(cfg.to_string()))
            }
            "WriteOpenCodeMcpConfig" => {
                let custom = string_arg(args, 0).trim();
                let target = if custom.is_empty() {
                    default_opencode_config_path(&self.config_dir)
                } else {
                    PathBuf::from(custom)
                };
                let data_dir = self.effective_data_dir();
                let guard_dir = (!data_dir.as_os_str().is_empty()).then_some(data_dir.as_path());
                match write_opencode_mcp_config(&target, &self.host_exe, &self.config_dir, guard_dir)
                {
                    Ok(written) => {
                        let entry = written
                            .get("mcp")
                            .and_then(|m| m.get("fo4editor").or_else(|| m.get("fo4ide")))
                            .cloned()
                            .unwrap_or(Value::Null);
                        Ok(Value::String(
                            json!({
                                "ok": true,
                                "path": target.to_string_lossy(),
                                "server": entry
                            })
                            .to_string(),
                        ))
                    }
                    Err(err) => Err(RpcError::new("OpenCodeConfigFailed", err)),
                }
            }
            "RunDoctor" => Ok(Value::String(self.run_doctor().to_string())),
            "CheckWriteGuard" => {
                let verdict = self.check_write_guard(string_arg(args, 0), bool_arg(args, 1));
                Ok(Value::String(verdict.to_string()))
            }
            "BrowseFolder" => {
                let title = dialogs::non_empty(string_arg(args, 0)).unwrap_or("Choose a folder");
                let current = Path::new(string_arg(args, 1).trim());
                let initial = current.is_dir().then(|| current.to_string_lossy().into_owned());
                dialogs::dialog_result(self.dialogs.pick_folder(Some(title), initial.as_deref()))
            }
            "BrowseFile" => {
                let current = Path::new(string_arg(args, 2).trim());
                let initial = current.is_file().then(|| current.to_string_lossy().into_owned());
                dialogs::dialog_result(self.dialogs.pick_file(
                    dialogs::non_empty(string_arg(args, 0)),
                    dialogs::non_empty(string_arg(args, 1)),
                    initial.as_deref(),
                ))
            }
            _ => Err(RpcError::unknown_method("settings", method)),
        }
    }
}

fn validate_full_path_field(obj: &Map<String, Value>, key: &str) -> Option<String> {
    let raw = obj.get(key)?.as_str()?.trim();
    if raw.is_empty() || Path::new(raw).is_absolute() {
        None
    } else {
        Some(format!("Invalid {key}: must be a full path or blank: {raw}"))
    }
}

fn validate_update_repo(obj: &Map<String, Value>) -> Option<String> {
    let raw = obj.get("UpdateRepository")?.as_str()?.trim();
    if raw.is_empty() {
        return None;
    }
    let valid_chars = raw
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'/' | b'-' | b'_' | b'.'));
    let parts: Vec<&str> = raw.split('/').collect();
    if valid_chars && parts.len() == 2 && !parts[0].is_empty() && !parts[1].is_empty() && !raw.contains("..") {
        None
    } else {
        Some(format!(
            "Invalid UpdateRepository: must be owner/repo or blank: {raw}"
        ))
    }
}

fn apply_settings_patch(current: &mut Settings, obj: &Map<String, Value>) {
    patch_str(obj, "AiProvider", &mut current.ai_provider);
    patch_secret(obj, "AnthropicApiKey", &mut current.anthropic_api_key);
    patch_str(obj, "Model", &mut current.model);
    patch_secret(obj, "GeminiApiKey", &mut current.gemini_api_key);
    patch_str(obj, "GeminiModel", &mut current.gemini_model);
    patch_trimmed(obj, "ClaudeCodePath", &mut current.claude_code_path);
    patch_trimmed(obj, "OpenCodePath", &mut current.open_code_path);
    patch_str(obj, "OpenCodeModel", &mut current.open_code_model);
    patch_bool(obj, "OpenCodeMcpEnabled", &mut current.open_code_mcp_enabled);
    patch_str(obj, "OllamaUrl", &mut current.ollama_url);
    patch_str(obj, "OllamaModel", &mut current.ollama_model);
    patch_trimmed(obj, "OutputFolder", &mut current.output_folder);
    patch_trimmed(obj, "Fallout4Path", &mut current.fallout4_path);
    patch_trimmed(obj, "DataFolder", &mut current.data_folder);
    patch_trimmed(obj, "Mo2InstancePath", &mut current.mo2_instance_path);
    patch_trimmed(obj, "NewPluginFolder", &mut current.new_plugin_folder);
    patch_trimmed(obj, "PrevisOutputFolder", &mut current.previs_output_folder);
    patch_trimmed(obj, "CkWikiPath", &mut current.ck_wiki_path);
    patch_trimmed(obj, "PapyrusCompilerPath", &mut current.papyrus_compiler_path);
    patch_trimmed(obj, "PapyrusBaseImports", &mut current.papyrus_base_imports);
    patch_trimmed(obj, "FfmpegPath", &mut current.ffmpeg_path);
    patch_trimmed(obj, "XwmaEncodePath", &mut current.xwma_encode_path);
    patch_trimmed(obj, "PronunciationDictionaryPath", &mut current.pronunciation_dictionary_path);
    patch_trimmed(obj, "Archive2Path", &mut current.archive2_path);
    patch_trimmed(obj, "ImageUpscalerPath", &mut current.image_upscaler_path);
    patch_bool(
        obj,
        "ReadLargePluginsIntoMemory",
        &mut current.read_large_plugins_into_memory,
    );
    patch_bool(obj, "AutoCheckUpdates", &mut current.auto_check_updates);
    patch_trimmed(obj, "UpdateRepository", &mut current.update_repository);
}

fn patch_str(obj: &Map<String, Value>, key: &str, dst: &mut String) {
    if let Some(s) = obj.get(key).and_then(Value::as_str) {
        *dst = s.to_string();
    }
}

fn patch_trimmed(obj: &Map<String, Value>, key: &str, dst: &mut String) {
    if let Some(s) = obj.get(key).and_then(Value::as_str) {
        *dst = s.trim().to_string();
    }
}

fn patch_secret(obj: &Map<String, Value>, key: &str, dst: &mut String) {
    if let Some(s) = obj.get(key).and_then(Value::as_str) {
        let trimmed = s.trim();
        if !trimmed.is_empty() {
            *dst = trimmed.to_string();
        }
    }
}

fn patch_bool(obj: &Map<String, Value>, key: &str, dst: &mut bool) {
    if let Some(b) = obj.get(key).and_then(Value::as_bool) {
        *dst = b;
    }
}

fn location_entry(configured: &str, effective: &str, fallback_source: &str) -> Value {
    let exists = !effective.is_empty() && Path::new(effective).exists();
    let source = if effective.is_empty() {
        "missing"
    } else if !configured.is_empty() && effective == configured {
        "custom"
    } else {
        fallback_source
    };
    json!({
        "configured": configured,
        "detected": effective,
        "effective": effective,
        "exists": exists,
        "source": source,
    })
}

fn detect_cli_or_default(configured: &str, default_cmd: &str) -> String {
    if !configured.trim().is_empty() {
        return configured.trim().to_string();
    }
    default_cmd.to_string()
}

fn probe_cli_version(configured: &str, default_cmd: &str) -> String {
    const PROBE_TIMEOUT: Duration = Duration::from_secs(5);
    let cmd = if configured.trim().is_empty() {
        default_cmd
    } else {
        configured.trim()
    };
    let mut child = match Command::new(cmd)
        .arg("--version")
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
    {
        Ok(child) => child,
        Err(err) => return format!("Not found: {err}"),
    };

    let (tx, rx) = std::sync::mpsc::channel();
    if let Some(mut out) = child.stdout.take() {
        std::thread::spawn(move || {
            let mut buf = Vec::new();
            let _ = out.read_to_end(&mut buf);
            let _ = tx.send(buf);
        });
    } else {
        let _ = tx.send(Vec::new());
    }

    let deadline = Instant::now() + PROBE_TIMEOUT;
    loop {
        match child.try_wait() {
            Ok(Some(status)) => {
                if !status.success() {
                    return format!("{default_cmd} ran but returned an error.");
                }
                let remaining = deadline.saturating_duration_since(Instant::now());
                let Ok(buf) = rx.recv_timeout(remaining) else {
                    return format!("Timed out waiting for {default_cmd} --version.");
                };
                let stdout = String::from_utf8_lossy(&buf).trim().to_string();
                return format!("Found: {stdout}");
            }
            Ok(None) => {
                if Instant::now() >= deadline {
                    let _ = child.kill();
                    let _ = child.wait();
                    return format!("Timed out waiting for {default_cmd} --version.");
                }
                std::thread::sleep(Duration::from_millis(25));
            }
            Err(err) => {
                let _ = child.kill();
                let _ = child.wait();
                return format!("Not found: {err}");
            }
        }
    }
}

#[cfg(test)]
#[path = "settings_tests.rs"]
mod tests;
