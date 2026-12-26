use std::fs;
use std::path::Path;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::dialogs::{dialog_result, no_dialogs, non_empty, FileDialogs};
use crate::plugin_save_guard::game_data_dirs;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::target_args::validate_in_roots;
use crate::write_guard::{detect_running_processes, evaluate_game_data_write_guard};

const INI_FILTER: &str = "INI files (*.ini)|*.ini|All files (*.*)|*.*";
const MAX_INI_BYTES: u64 = 16 * 1024 * 1024;
static TEMP_SEQ: AtomicU64 = AtomicU64::new(0);

pub struct PatcherIniTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    dialogs: Arc<dyn FileDialogs>,
}

impl Default for PatcherIniTarget {
    fn default() -> Self {
        Self::new()
    }
}

impl PatcherIniTarget {
    pub fn new() -> Self {
        Self {
            runtime: RadicleRuntime::without_library(),
            settings: Arc::new(RwLock::new(Settings::default())),
            dialogs: no_dialogs(),
        }
    }

    pub fn with_context(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            dialogs: no_dialogs(),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    fn check_write_guard(&self, target: &Path) -> Result<(), RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let running = detect_running_processes();
        for dir in game_data_dirs(&self.runtime, &cfg) {
            let verdict =
                evaluate_game_data_write_guard(target, &dir, false, running.as_deref().map_err(String::as_str));
            if !verdict.allowed {
                return Err(RpcError::new(verdict.code, verdict.message));
            }
        }
        Ok(())
    }

    fn read_ini(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = validate_in_roots(&self.runtime, &self.settings, string_arg(args, 0))?;
        let meta = fs::metadata(&path)
            .map_err(|e| RpcError::new("PatcherIniReadFailed", format!("{}: {e}", path.display())))?;
        if meta.len() > MAX_INI_BYTES {
            return Err(RpcError::new(
                "PatcherIniTooLarge",
                format!("INI file exceeds {} bytes limit", MAX_INI_BYTES),
            ));
        }
        let text = fs::read_to_string(&path)
            .map_err(|e| RpcError::new("PatcherIniReadFailed", format!("{}: {e}", path.display())))?;
        let format = detect_patcher_format(&path, &text);
        Ok(Value::String(
            json!({
                "Path": path.to_string_lossy(),
                "Text": text,
                "Format": format,
            })
            .to_string(),
        ))
    }

    fn write_ini(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = validate_in_roots(&self.runtime, &self.settings, string_arg(args, 0))?;
        if !path.extension().is_some_and(|ext| ext.eq_ignore_ascii_case("ini")) {
            return Err(RpcError::new(
                "InvalidArgument",
                "Patcher INI destination must have an .ini extension",
            ));
        }
        self.check_write_guard(&path)?;
        let Some(text) = args.get(1).and_then(Value::as_str) else {
            return Err(RpcError::new("InvalidArgument", "INI text content is required"));
        };
        if text.len() as u64 > MAX_INI_BYTES {
            return Err(RpcError::new(
                "PatcherIniTooLarge",
                format!("INI file exceeds {} bytes limit", MAX_INI_BYTES),
            ));
        }
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)
                .map_err(|e| RpcError::new("PatcherIniWriteFailed", format!("{}: {e}", parent.display())))?;
        }
        let dir = path.parent().unwrap_or_else(|| Path::new("."));
        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let seq = TEMP_SEQ.fetch_add(1, Ordering::Relaxed);
        let tmp = dir.join(format!(".{name}.{}.{seq}.tmp", std::process::id()));
        let res = fs::write(&tmp, text.as_bytes()).and_then(|()| fs::rename(&tmp, &path));
        if let Err(e) = res {
            let _ = fs::remove_file(&tmp);
            return Err(RpcError::new("PatcherIniWriteFailed", format!("{}: {e}", path.display())));
        }
        Ok(Value::String(
            json!({
                "ok": true,
                "path": path.to_string_lossy(),
            })
            .to_string(),
        ))
    }
}

pub(crate) fn game_data_dir(
    runtime: &RadicleRuntime,
    settings: &Arc<RwLock<Settings>>,
) -> Option<std::path::PathBuf> {
    {
        let env = runtime.env_state.read().expect("env_state lock poisoned");
        if !env.data_folder.trim().is_empty() {
            return Some(std::path::PathBuf::from(env.data_folder.trim()));
        }
    }
    let cfg = settings.read().expect("settings lock poisoned");
    if !cfg.data_folder.trim().is_empty() {
        return Some(std::path::PathBuf::from(cfg.data_folder.trim()));
    }
    (!cfg.fallout4_path.trim().is_empty())
        .then(|| std::path::PathBuf::from(cfg.fallout4_path.trim()).join("Data"))
}

fn detect_patcher_format(path: &Path, text: &str) -> &'static str {
    let name = path
        .file_name()
        .and_then(|n| n.to_str())
        .unwrap_or_default()
        .to_ascii_lowercase();
    if name.contains("_swap") || text.contains("[Transforms]") || text.contains("[Forms]") {
        "bos"
    } else if name.contains("_distr") {
        "spid"
    } else if text.contains("filterBy") || text.contains("formsToAdd") || text.contains("formsToRemove") {
        "robco"
    } else {
        ""
    }
}

impl RpcTarget for PatcherIniTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForOpen" => dialog_result(self.dialogs.pick_file(
                Some("Open Patcher INI"),
                Some(INI_FILTER),
                None,
            )),
            "BrowseForSave" => dialog_result(self.dialogs.pick_save(
                Some("Save Patcher INI"),
                Some(INI_FILTER),
                non_empty(string_arg(args, 0)),
            )),
            "Read" => self.read_ini(args),
            "Write" => self.write_ini(args),
            _ => Err(RpcError::unknown_method("patcherini", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dialogs::ScriptedDialogs;

    fn target_for(dir: &Path) -> PatcherIniTarget {
        let settings = Settings {
            data_folder: dir.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        PatcherIniTarget::with_context(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(settings)),
        )
    }

    // Constraint: the test binary stands in for the running game, so only Windows finds it as an exe.
    #[cfg(windows)]
    #[test]
    fn write_is_refused_in_the_mo2_game_data_folder_while_the_game_runs() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let (instance, game) = (dir.path().join("inst"), dir.path().join("Game"));
        fs::create_dir_all(&instance).unwrap();
        fs::create_dir_all(game.join("Data")).unwrap();
        let ini = format!("gamePath={}\n", game.to_string_lossy().replace('\\', "/"));
        fs::write(instance.join("ModOrganizer.ini"), ini).unwrap();
        let running = std::env::current_exe().unwrap();
        fs::write(game.join(running.file_name().unwrap()), b"").unwrap();
        // A configured game folder stays guarded beside the MO2 one.
        let other = dir.path().join("Steam");
        fs::create_dir_all(other.join("Data")).unwrap();
        fs::write(other.join(running.file_name().unwrap()), b"").unwrap();
        let settings = Settings {
            data_folder: other.join("Data").to_string_lossy().into_owned(),
            mo2_instance_path: instance.to_string_lossy().into_owned(),
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = PatcherIniTarget::with_context(runtime, Arc::new(RwLock::new(settings)));
        for data in [game.join("Data"), other.join("Data")] {
            let file = data.join("a.ini");
            let error = t.invoke("Write", &[json!(file.to_string_lossy()), json!("x")]).unwrap_err();
            assert_eq!(error.kind, "GameOrCkRunning");
            assert!(!file.exists());
        }
    }

    #[test]
    fn browse_rows_use_injected_dialogs_and_report_unavailable_without_shell() {
        let t = PatcherIniTarget::new();
        for method in ["BrowseForOpen", "BrowseForSave"] {
            assert_eq!(t.invoke(method, &[]).unwrap_err().kind, "FileDialogUnavailable");
        }
        let with_dialog = t.with_dialogs(Arc::new(ScriptedDialogs {
            folder: None,
            file: Some("C:/Data/F4SE/Plugins/test_SWAP.ini".to_string()),
        }));
        assert_eq!(
            with_dialog.invoke("BrowseForOpen", &[]).unwrap(),
            json!("C:/Data/F4SE/Plugins/test_SWAP.ini")
        );
        assert_eq!(
            with_dialog.invoke("BrowseForSave", &[json!("suggested.ini")]).unwrap(),
            json!("C:/Data/F4SE/Plugins/test_SWAP.ini")
        );
        assert_eq!(with_dialog.invoke("Unknown", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn read_and_write_roundtrip_and_detect_format() {
        let dir = tempfile::tempdir().unwrap();
        let t = target_for(dir.path());
        let file = dir.path().join("MyMod_SWAP.ini");
        let content = "[Transforms]\n0x123~Fallout4.esm|0x456~Fallout4.esm\n";

        let wrote = t
            .invoke("Write", &[json!(file.to_string_lossy()), json!(content)])
            .unwrap();
        let wrote_json: Value = serde_json::from_str(wrote.as_str().unwrap()).unwrap();
        assert_eq!(wrote_json["ok"], true);

        let read = t.invoke("Read", &[json!(file.to_string_lossy())]).unwrap();
        let read_json: Value = serde_json::from_str(read.as_str().unwrap()).unwrap();
        assert_eq!(read_json["Text"], content);
        assert_eq!(read_json["Format"], "bos");

        let bad_ext = dir.path().join("MyMod.esp");
        assert_eq!(
            t.invoke("Write", &[json!(bad_ext.to_string_lossy()), json!("x")])
                .unwrap_err()
                .kind,
            "InvalidArgument"
        );
        let outside = dir.path().parent().unwrap().join("Outside.ini");
        assert_eq!(
            t.invoke("Read", &[json!(outside.to_string_lossy())])
                .unwrap_err()
                .kind,
            "PathOutsideAllowedRoots"
        );
    }
}
