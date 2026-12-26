use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::{EnvHandle, EnvPluginInfo, RadicleLibrary};
use serde_json::{json, Value};

use crate::record_index::normalize_path_key;
pub use crate::record_index::FileStamp;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum WatchKind {
    Config,
    LoadOrder,
}

#[derive(Debug, Clone)]
pub struct WatchedFile {
    pub path: PathBuf,
    pub stamp: FileStamp,
    pub kind: WatchKind,
}

impl WatchedFile {
    pub fn capture(path: PathBuf, kind: WatchKind) -> Self {
        let stamp = FileStamp::capture(&path);
        Self { path, stamp, kind }
    }

    pub fn is_stale(&self) -> bool {
        FileStamp::capture(&self.path) != self.stamp
    }
}

#[derive(Default)]
pub struct LoadedEnvironmentState {
    pub env: Option<EnvHandle>,
    pub plugins: Vec<EnvPluginInfo>,
    pub plugin_stamps: Vec<Option<FileStamp>>,
    pub instance_path: String,
    pub profile: String,
    pub data_folder: String,
    pub loaded_at_unix_ms: u64,
    pub generation: u64,
    pub env_revision: u64,
    pub watched_files: Vec<WatchedFile>,
    /// Lowercased names of load-order plugins the user closed; the Records tree leaves them out.
    pub closed: HashSet<String>,
}

pub fn capture_plugin_stamps<P: AsRef<Path>>(paths: &[P]) -> HashMap<String, FileStamp> {
    let mut stamps = HashMap::with_capacity(paths.len());
    for path in paths {
        let p = path.as_ref();
        stamps.insert(normalize_path_key(p), FileStamp::capture(p));
    }
    stamps
}

pub fn resolve_loaded_plugin_stamps(
    before: &HashMap<String, FileStamp>,
    plugins: &[EnvPluginInfo],
) -> Vec<Option<FileStamp>> {
    plugins
        .iter()
        .map(|plugin| {
            let path = Path::new(&plugin.path);
            let after = FileStamp::capture(path);
            if !after.exists {
                return None;
            }
            let key = normalize_path_key(path);
            before
                .get(&key)
                .filter(|prev| *prev == &after)
                .cloned()
        })
        .collect()
}

impl LoadedEnvironmentState {
    pub fn is_closed(&self, name: &str) -> bool {
        !self.closed.is_empty() && self.closed.contains(&name.to_ascii_lowercase())
    }

    pub fn is_watch_kind_stale(&self, kind: WatchKind) -> bool {
        self.watched_files
            .iter()
            .any(|file| file.kind == kind && file.is_stale())
    }
}

#[derive(Clone)]
pub struct RadicleRuntime {
    pub library: Option<RadicleLibrary>,
    pub load_error: Option<String>,
    pub env_state: Arc<RwLock<LoadedEnvironmentState>>,
}

impl RadicleRuntime {
    pub fn without_library() -> Self {
        Self {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
        }
    }

    pub fn from_discovery(explicit_dll: Option<&Path>, exe_dir: Option<&Path>) -> Self {
        match RadicleLibrary::discover_and_load(explicit_dll, exe_dir) {
            Some(Ok(lib)) => Self {
                library: Some(lib),
                load_error: None,
                env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
            },
            Some(Err(err)) => Self {
                library: None,
                load_error: Some(err.to_string()),
                env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
            },
            None => Self {
                library: None,
                load_error: None,
                env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
            },
        }
    }

    #[cfg(test)]
    pub(crate) fn unavailable() -> Self {
        Self {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
        }
    }

    pub fn health_json(&self) -> Value {
        let abi = self.library.as_ref().map(|lib| lib.abi_version().to_string());
        let env_loaded = self
            .env_state
            .read()
            .expect("env_state lock poisoned")
            .env
            .is_some();
        json!({
            "ok": true,
            "native": true,
            "host": "rust-tauri-waiter",
            "fileDialogsSupported": false,
            "pluginBackend": self.library.is_some(),
            "pluginRead": self.library.is_some(),
            "pluginWrite": self.library.is_some(),
            "radicleAbi": abi,
            "radicleEnvSupported": self.library.as_ref().is_some_and(RadicleLibrary::supports_env),
            "radicleLoadOrderSupported": self.library.as_ref().is_some_and(RadicleLibrary::supports_load_order),
            "radicleQuestAuthoringSupported": self.library.as_ref().is_some_and(RadicleLibrary::supports_quest_authoring),
            "radiclePapyrusAnalysisSupported": self.library.as_ref().is_some_and(RadicleLibrary::supports_papyrus_analysis),
            "radicleLoadError": self.load_error,
            "environmentLoaded": env_loaded,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // Constraint: DLL-backed tests across this crate return early, so a set path that fails to load must fail here.
    #[test]
    fn a_set_radicle_dll_path_loads() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        assert!(runtime.library.is_some(), "{dll}: {:?}", runtime.load_error);
    }
}
