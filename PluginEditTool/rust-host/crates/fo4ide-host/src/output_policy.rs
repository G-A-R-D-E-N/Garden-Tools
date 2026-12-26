use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::RadicleLibrary;

use crate::assets_index::resolve_roots;
use crate::plugin_save_guard::{game_data_dirs, refuse_running_game_write};
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_create::{is_plugin_file_name, new_plugin_folder};
use crate::write_guard::{is_path_writable_under, WriteGuardVerdict};

#[derive(Clone)]
pub(crate) struct OutputPolicy {
    runtime: RadicleRuntime,
    pub(crate) settings: Arc<RwLock<Settings>>,
}

impl OutputPolicy {
    pub(crate) fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self { runtime, settings }
    }

    pub(crate) fn require_radicle(&self) -> Result<&RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            )
        })
    }

    pub(crate) fn allowed_roots(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let mut allowed = Vec::new();
        for raw in [
            cfg.output_folder.as_str(),
            cfg.previs_output_folder.as_str(),
            cfg.mo2_instance_path.as_str(),
        ] {
            if !raw.trim().is_empty() {
                allowed.push(PathBuf::from(raw.trim()));
            }
        }
        allowed.extend(new_plugin_folder(&self.runtime, &cfg));
        for root in resolve_roots(&self.runtime, &cfg) {
            allowed.push(root.path);
        }
        allowed
    }

    pub(crate) fn resolve_output_dir(&self, explicit: &str) -> Result<PathBuf, RpcError> {
        let candidate = if !explicit.is_empty() {
            PathBuf::from(explicit)
        } else {
            let configured = self
                .settings
                .read()
                .expect("settings lock poisoned")
                .output_folder
                .clone();
            if configured.trim().is_empty() {
                return Err(RpcError::new(
                    "OutputDirRequired",
                    "Specify an output directory or configure OutputFolder in Settings",
                ));
            }
            PathBuf::from(configured.trim())
        };
        self.ensure_inside_roots(&candidate)?;
        Ok(candidate)
    }

    pub(crate) fn resolve_output_file(&self, raw: &str) -> Result<PathBuf, RpcError> {
        let trimmed = raw.trim();
        if trimmed.is_empty() {
            return Err(RpcError::new("OutputPathRequired", "An output path is required"));
        }
        let candidate = PathBuf::from(trimmed);
        self.ensure_inside_roots(&candidate)?;
        let name = candidate.file_name().and_then(|name| name.to_str()).unwrap_or_default();
        if is_plugin_file_name(name.trim_end_matches(['.', ' '])) {
            return Err(RpcError::new("InvalidArguments", "An export cannot be written over a plugin file"));
        }
        Ok(candidate)
    }

    pub(crate) fn ensure_inside_roots(&self, candidate: &Path) -> Result<(), RpcError> {
        let allowed_roots = self.allowed_roots();
        if allowed_roots.is_empty() {
            return Err(RpcError::new(
                "OutputDirNotAllowed",
                "Configure OutputFolder or a workspace Data/MO2 root before writing files",
            ));
        }
        if allowed_roots
            .iter()
            .any(|root| is_path_writable_under(candidate, root))
        {
            return Ok(());
        }
        Err(RpcError::new(
            "OutputDirNotAllowed",
            format!(
                "Refusing to write outside configured workspace/output roots: {}",
                candidate.display()
            ),
        ))
    }

    pub(crate) fn check_write_guard(
        &self,
        target: &Path,
        allow_override: bool,
    ) -> Result<WriteGuardVerdict, RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        refuse_running_game_write(target, &game_data_dirs(&self.runtime, &cfg), allow_override)
    }

    pub(crate) fn active_game_data_dir(&self) -> Option<PathBuf> {
        let (env_dir, env_mo2) = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            (guard.data_folder.clone(), guard.instance_path.clone())
        };
        if !env_dir.trim().is_empty() {
            return Some(PathBuf::from(env_dir));
        }
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let mo2_instance = if !env_mo2.trim().is_empty() {
            env_mo2
        } else {
            cfg.mo2_instance_path.clone()
        };
        if let Some(mo2_data) = resolve_mo2_data_dir(self.runtime.library.as_ref(), &mo2_instance) {
            return Some(mo2_data);
        }
        if !cfg.data_folder.trim().is_empty() {
            return Some(PathBuf::from(&cfg.data_folder));
        }
        if !cfg.fallout4_path.trim().is_empty() {
            return Some(PathBuf::from(&cfg.fallout4_path).join("Data"));
        }
        None
    }
}

pub(crate) fn resolve_mo2_data_dir(
    lib: Option<&RadicleLibrary>,
    mo2_instance: &str,
) -> Option<PathBuf> {
    if mo2_instance.trim().is_empty() {
        return None;
    }
    let fields = lib?.mo2_instance_read(Path::new(mo2_instance)).ok()?;
    let mo2_data = fields.get(2)?.trim();
    (!mo2_data.is_empty()).then(|| PathBuf::from(mo2_data))
}
