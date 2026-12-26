//! Debug tools: environment facts for Context and Report, and output-folder safety.

use std::io::{Read, Seek, SeekFrom};
use std::path::{Component, Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Map, Value};

use crate::file_guard::FileGuard;
use crate::patcherini_target::game_data_dir;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

const ALLOWED_SETTINGS: [&str; 20] = [
    "AiProvider", "Model", "GeminiModel", "ClaudeCodePath", "OpenCodePath", "OpenCodeModel", "OllamaModel",
    "OutputFolder", "Fallout4Path", "DataFolder", "Mo2InstancePath", "NewPluginFolder", "PrevisOutputFolder",
    "CkWikiPath", "PapyrusCompilerPath", "PapyrusBaseImports", "FfmpegPath", "XwmaEncodePath", "Archive2Path",
    "ReadLargePluginsIntoMemory",
];

pub(crate) struct DebugEnv {
    pub runtime: RadicleRuntime,
    pub settings: Arc<RwLock<Settings>>,
}

impl DebugEnv {
    pub fn data_dir(&self) -> Option<PathBuf> {
        game_data_dir(&self.runtime, &self.settings)
    }

    /// Highest priority first, the order the asset stack takes.
    pub fn asset_roots(&self) -> Vec<PathBuf> {
        FileGuard::new(self.runtime.clone(), self.settings.clone()).asset_roots()
    }

    fn settings_value(&self) -> Value {
        let settings = self.settings.read().expect("settings lock poisoned");
        serde_json::to_value(&*settings).unwrap_or_default()
    }

    pub fn setting_path(&self, key: &str) -> Option<PathBuf> {
        let value = self.settings_value();
        let text = value[key].as_str()?.trim();
        (!text.is_empty()).then(|| PathBuf::from(text))
    }

    pub fn game_root(&self) -> Option<PathBuf> {
        self.setting_path("Fallout4Path")
            .or_else(|| self.data_dir()?.parent().map(Path::to_path_buf))
    }

    /// The build of the exe beside the Data folder, the data the previs baseline diagnoses.
    pub fn game_build_beside_data(&self) -> String {
        self.data_dir()
            .and_then(|data| Some(game_build_of(&data.parent()?.join("Fallout4.exe"))))
            .unwrap_or_default()
    }

    pub fn game_build(&self) -> String {
        let beside_data = self.data_dir().and_then(|data| data.parent().map(Path::to_path_buf));
        [self.setting_path("Fallout4Path"), beside_data]
            .into_iter()
            .flatten()
            .map(|root| game_build_of(&root.join("Fallout4.exe")))
            .find(|build| !build.is_empty())
            .unwrap_or_default()
    }

    pub fn context(&self) -> Value {
        let (load_order, profile) = {
            let state = self.runtime.env_state.read().expect("env_state lock poisoned");
            let names: Vec<String> = state.plugins.iter().map(|p| p.filename.clone()).collect();
            (names, state.profile.clone())
        };
        let mut roots = self.asset_roots();
        roots.reverse();
        let data_dir = self.data_dir();
        if roots.is_empty() {
            roots.extend(data_dir.clone());
        }
        let abi = self
            .runtime
            .library
            .as_ref()
            .map(|library| library.abi_version())
            .map(|abi| format!("{}.{}", abi.major, abi.minor))
            .unwrap_or_default();
        let all = self.settings_value();
        let settings: Map<String, Value> = ALLOWED_SETTINGS
            .iter()
            .filter_map(|key| Some((key.to_string(), Value::String(setting_text(all.get(*key)?)))))
            .collect();
        json!({
            "versions": { "fo4ide": env!("CARGO_PKG_VERSION"), "radicleAbi": abi, "commit": build_commit() },
            "dataDir": data_dir.map(|d| d.to_string_lossy().into_owned()).unwrap_or_default(),
            "mo2Profile": profile,
            "loadOrder": load_order,
            "settings": settings,
            "gameBuild": self.game_build(),
            "assetRootsLowToHigh": roots.iter().map(|r| r.to_string_lossy().into_owned()).collect::<Vec<_>>(),
        })
    }

    /// An absolute path to a file, else the loaded plugin of that name, else the file in Data.
    pub fn resolve_plugin(&self, name: &str) -> Option<PathBuf> {
        if name.is_empty() {
            return None;
        }
        let path = Path::new(name);
        if path.is_absolute() {
            return path.is_file().then(|| path.to_path_buf());
        }
        let loaded = {
            let state = self.runtime.env_state.read().expect("env_state lock poisoned");
            state
                .plugins
                .iter()
                .find(|p| !p.path.is_empty() && p.filename.eq_ignore_ascii_case(name))
                .map(|p| PathBuf::from(&p.path))
        };
        loaded.or_else(|| Some(self.data_dir()?.join(name)).filter(|p| p.is_file()))
    }

    pub fn protected_paths(&self, source: Option<&Path>) -> Vec<PathBuf> {
        let mut paths = self.asset_roots();
        paths.extend(self.data_dir());
        paths.extend(self.game_root());
        for key in ["Fallout4Path", "DataFolder", "PrevisOutputFolder", "NewPluginFolder", "Mo2InstancePath"] {
            paths.extend(self.setting_path(key));
        }
        let mut instances: Vec<PathBuf> = self.setting_path("Mo2InstancePath").into_iter().collect();
        {
            let state = self.runtime.env_state.read().expect("env_state lock poisoned");
            for text in [&state.instance_path, &state.data_folder] {
                if !text.is_empty() {
                    paths.push(PathBuf::from(text));
                }
            }
            if !state.instance_path.is_empty() {
                instances.push(PathBuf::from(&state.instance_path));
            }
        }
        if let Some(library) = &self.runtime.library {
            for instance in instances {
                // Fields 4 and 5 are the mods and overwrite directories, which may sit outside the instance.
                let fields = library.mo2_instance_read(&instance).unwrap_or_default();
                paths.extend(fields.into_iter().skip(4).take(2).map(PathBuf::from));
            }
        }
        paths.extend(source.and_then(Path::parent).map(Path::to_path_buf));
        paths
    }
}

fn setting_text(value: &Value) -> String {
    match value {
        Value::String(text) => text.clone(),
        Value::Null => String::new(),
        other => other.to_string(),
    }
}

fn build_commit() -> String {
    let text = std::env::current_exe()
        .ok()
        .and_then(|exe| std::fs::read_to_string(exe.parent()?.join("build-info.txt")).ok())
        .unwrap_or_default();
    crate::update_target::parse_build_info(&text, "").commit
}

/// The file version from the VS_FIXEDFILEINFO block, searched from the end of the exe.
fn game_build_of(exe: &Path) -> String {
    const CHUNK: u64 = 1 << 20;
    let Ok(mut file) = std::fs::File::open(exe) else {
        return String::new();
    };
    let Ok(size) = file.seek(SeekFrom::End(0)) else {
        return String::new();
    };
    let mut end = size;
    while end > 0 {
        let start = end.saturating_sub(CHUNK);
        let mut buffer = vec![0u8; (size.min(end + 16) - start) as usize];
        if file.seek(SeekFrom::Start(start)).is_err() || file.read_exact(&mut buffer).is_err() {
            break;
        }
        let word = |at: usize| u32::from_le_bytes([buffer[at], buffer[at + 1], buffer[at + 2], buffer[at + 3]]);
        for at in (0..buffer.len().saturating_sub(15)).rev() {
            if word(at) == 0xFEEF_04BD && word(at + 4) == 0x0001_0000 {
                let (ms, ls) = (word(at + 8), word(at + 12));
                return format!("{}.{}.{}.{}", ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF);
            }
        }
        end = start;
    }
    String::new()
}

fn folded(path: &Path) -> String {
    let mut text = path.to_string_lossy().replace('\\', "/").to_lowercase();
    if let Some(rest) = text.strip_prefix("//?/unc/") {
        text = format!("//{rest}");
    } else if let Some(rest) = text.strip_prefix("//?/").or_else(|| text.strip_prefix("//./")) {
        text = rest.to_string();
    }
    while text.len() > 1 && text.ends_with('/') {
        text.pop();
    }
    text
}

fn folded_inside(child: &str, parent: &str) -> bool {
    !parent.is_empty()
        && child
            .strip_prefix(parent)
            .is_some_and(|rest| rest.is_empty() || parent.ends_with('/') || rest.starts_with('/'))
}

pub(crate) fn is_inside(child: &Path, parent: &Path) -> bool {
    let real = |path: &Path| folded(&std::fs::canonicalize(path).unwrap_or_else(|_| path.to_path_buf()));
    folded_inside(&real(child), &real(parent))
}

/// The fresh folder a writing tool may create. It is never reused and never inside a protected folder.
pub(crate) fn scratch_folder(output: &Path, protected: &[PathBuf], stamp: &str) -> Result<PathBuf, RpcError> {
    let unsafe_dir = |message: String| Err(RpcError::new("UnsafeOutputDir", message));
    if !output.is_absolute() {
        return unsafe_dir("the output folder must be an absolute path".into());
    }
    if output.components().any(|part| part == Component::ParentDir) {
        return unsafe_dir("the output folder must not contain '..'".into());
    }
    if !output.is_dir() {
        return unsafe_dir("the output folder must be an existing folder".into());
    }
    let Ok(canonical) = std::fs::canonicalize(output) else {
        return unsafe_dir("the output folder could not be resolved".into());
    };
    let text = canonical.to_string_lossy();
    let plain = match text.strip_prefix(r"\\?\") {
        Some(rest) if !rest.starts_with("UNC\\") => PathBuf::from(rest),
        _ => canonical.clone(),
    };
    let target = plain.join(format!("debugtools-{stamp}"));
    if target.symlink_metadata().is_ok() {
        return unsafe_dir(format!("the scratch folder already exists and is never reused: {}", target.display()));
    }
    let wanted = folded(&target);
    for guarded in protected.iter().filter(|g| !g.as_os_str().is_empty()) {
        let real = std::fs::canonicalize(guarded).unwrap_or_else(|_| guarded.clone());
        if folded_inside(&wanted, &folded(&real)) || folded_inside(&folded(output), &folded(guarded)) {
            return unsafe_dir(format!("the output folder is inside a protected folder: {}", guarded.display()));
        }
    }
    Ok(target)
}
