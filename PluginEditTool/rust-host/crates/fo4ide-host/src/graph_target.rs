use std::path::Path;
use std::sync::{Arc, RwLock};

use radicle_ffi::RadicleLibrary;
use serde_json::Value;

use crate::dialogs::{dialog_result, no_dialogs, FileDialogs};
use crate::plugin_save_guard::{game_data_dirs, refuse_game_data_write};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::target_args::{i64_arg, json_or_text, papyrus_base_roots, require_library, validate_in_roots};
use crate::tool_util::names_stream;

const PLUGIN_EXTENSIONS: [&str; 3] = ["esm", "esp", "esl"];
const GRAPH_EXTENSIONS: [&str; 2] = ["fograph", "json"];

pub struct GraphTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    dialogs: Arc<dyn FileDialogs>,
    active_script_folder: RwLock<Option<String>>,
}

impl GraphTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            dialogs: no_dialogs(),
            active_script_folder: RwLock::new(None),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    fn active_imports(&self) -> Option<String> {
        self.active_script_folder
            .read()
            .expect("active_script_folder lock poisoned")
            .clone()
    }

    fn set_active_script_folder(&self, path: &Path) {
        let folder = path
            .parent()
            .and_then(|parent| {
                let raw = parent.to_string_lossy();
                validate_in_roots(&self.runtime, &self.settings, &raw)
                    .ok()
                    .map(|p| p.to_string_lossy().into_owned())
            });
        *self
            .active_script_folder
            .write()
            .expect("active_script_folder lock poisoned") = folder;
    }

    fn run(
        &self,
        what: &str,
        call: impl FnOnce(&radicle_ffi::RadicleLibrary, Option<&str>, &[String]) -> radicle_ffi::Result<String>,
    ) -> Result<Value, RpcError> {
        let lib = require_library(&self.runtime)?;
        let imports = self.active_imports();
        let base = papyrus_base_roots(&self.settings);
        call(lib, imports.as_deref(), &base)
            .map(json_or_text)
            .map_err(|e| RpcError::new(format!("Graph{what}Failed"), e.to_string()))
    }

    fn document_arg(args: &[Value], index: usize) -> Result<&str, RpcError> {
        let doc = string_arg(args, index);
        if doc.trim().is_empty() {
            return Err(RpcError::new("InvalidArgument", "Graph document JSON is required"));
        }
        Ok(doc)
    }

    fn compile(&self, args: &[Value], source_only: bool) -> Result<Value, RpcError> {
        let doc = Self::document_arg(args, 0)?;
        let folder = if source_only || string_arg(args, 1).trim().is_empty() {
            None
        } else {
            Some(validate_in_roots(&self.runtime, &self.settings, string_arg(args, 1))?)
        };
        let folder = folder.as_ref().map(|p| p.to_string_lossy().into_owned());
        self.run("Compile", |lib, imports, base| {
            lib.graph_compile(doc, folder.as_deref(), imports, source_only, base)
        })
    }
}

#[cfg(unix)]
fn has_multiple_hard_links(path: &Path) -> bool {
    use std::os::unix::fs::MetadataExt;
    std::fs::symlink_metadata(path).is_ok_and(|meta| meta.nlink() > 1)
}

#[cfg(windows)]
fn has_multiple_hard_links(path: &Path) -> bool {
    use std::ffi::c_void;
    use std::os::windows::ffi::OsStrExt;
    use std::ptr;

    #[repr(C)]
    struct FileTime {
        low: u32,
        high: u32,
    }
    #[repr(C)]
    struct ByHandleFileInformation {
        file_attributes: u32,
        creation_time: FileTime,
        last_access_time: FileTime,
        last_write_time: FileTime,
        volume_serial_number: u32,
        file_size_high: u32,
        file_size_low: u32,
        number_of_links: u32,
        file_index_high: u32,
        file_index_low: u32,
    }
    const FILE_SHARE_ALL: u32 = 0x1 | 0x2 | 0x4;
    const OPEN_EXISTING: u32 = 3;
    const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
    const INVALID_HANDLE: *mut c_void = -1isize as *mut c_void;

    extern "system" {
        fn CreateFileW(
            name: *const u16,
            access: u32,
            share: u32,
            security: *const c_void,
            disposition: u32,
            flags: u32,
            template: *mut c_void,
        ) -> *mut c_void;
        fn GetFileInformationByHandle(handle: *mut c_void, info: *mut ByHandleFileInformation) -> i32;
        fn CloseHandle(handle: *mut c_void) -> i32;
    }

    let wide: Vec<u16> = path.as_os_str().encode_wide().chain(std::iter::once(0)).collect();
    let handle = unsafe {
        CreateFileW(
            wide.as_ptr(),
            0,
            FILE_SHARE_ALL,
            ptr::null(),
            OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT,
            ptr::null_mut(),
        )
    };
    if handle == INVALID_HANDLE {
        return false;
    }
    let mut info = std::mem::MaybeUninit::<ByHandleFileInformation>::zeroed();
    let ok = unsafe { GetFileInformationByHandle(handle, info.as_mut_ptr()) } != 0;
    unsafe { CloseHandle(handle) };
    ok && unsafe { info.assume_init() }.number_of_links > 1
}

#[cfg(not(any(unix, windows)))]
fn has_multiple_hard_links(_path: &Path) -> bool {
    false
}

fn refuse_protected_destination(lib: Option<&RadicleLibrary>, path: &Path) -> Result<(), RpcError> {
    let name = path.file_name().and_then(|n| n.to_str()).unwrap_or_default();
    let is_plugin = path
        .extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| PLUGIN_EXTENSIONS.iter().any(|p| p.eq_ignore_ascii_case(e)));
    let is_locked = lib.is_some_and(|l| {
        l.policy_is_official_plugin(name).unwrap_or(false) || l.policy_is_creation_club_plugin(name).unwrap_or(false)
    });
    if is_plugin || is_locked {
        return Err(RpcError::new(
            "ProtectedDestination",
            format!("Refusing to save a graph document over the plugin {name}"),
        ));
    }
    if has_multiple_hard_links(path) {
        return Err(RpcError::new(
            "ProtectedDestination",
            format!("Refusing to save a graph document over multiply linked file {name}"),
        ));
    }
    Ok(())
}

// Constraint: Radicle's loader accepts any JSON object, so it cannot tell a graph from another file.
fn is_graph_document(path: &Path) -> bool {
    let Ok(bytes) = std::fs::read(path) else {
        return false;
    };
    let text = bytes.strip_prefix(b"\xEF\xBB\xBF".as_slice()).unwrap_or(&bytes);
    serde_json::from_slice::<Value>(text).is_ok_and(|doc| doc["schema"].is_i64() && doc["nodes"].is_array())
}

fn refuse_foreign_destination(path: &Path) -> Result<(), RpcError> {
    let graph_name = path
        .extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| GRAPH_EXTENSIONS.iter().any(|g| g.eq_ignore_ascii_case(e)));
    if !graph_name {
        return Err(RpcError::new("InvalidArguments", "A graph document is saved as a .fograph or .json file"));
    }
    if names_stream(path) {
        return Err(RpcError::new("InvalidArguments", "A file name cannot contain ':'"));
    }
    if path.exists() && !is_graph_document(path) {
        return Err(RpcError::new(
            "ProtectedDestination",
            format!("Refusing to replace {}: it is not a graph document", path.display()),
        ));
    }
    Ok(())
}

impl RpcTarget for GraphTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Refresh" => Ok(Value::Null),
            "GetCorePalette" => self.run("Palette", |lib, imports, base| lib.graph_core_palette(imports, base)),
            "SearchPalette" => {
                let limit = i64_arg(args, 3).unwrap_or(0).clamp(0, i64::from(i32::MAX)) as i32;
                let (kind, query, filter) = (string_arg(args, 0), string_arg(args, 1), string_arg(args, 2));
                self.run("Palette", |lib, imports, base| {
                    lib.graph_palette_search(kind, query, filter.trim(), limit, imports, base)
                })
            }
            "GetNodeSignature" => {
                let node_type = string_arg(args, 0);
                if node_type.trim().is_empty() {
                    return Err(RpcError::new("InvalidArgument", "Node type is required"));
                }
                self.run("Palette", |lib, imports, base| lib.graph_describe_node(node_type, imports, base))
            }
            "ValidateGraph" => {
                let doc = Self::document_arg(args, 0)?;
                self.run("Validate", |lib, imports, base| lib.graph_validate(doc, imports, base))
            }
            "CompileToSource" => self.compile(args, true),
            "CompileToPex" => self.compile(args, false),
            "LoadGraph" => {
                let path = validate_in_roots(&self.runtime, &self.settings, string_arg(args, 0))?;
                let path_str = path.to_string_lossy().into_owned();
                let result = self.run("Load", |lib, _, _| lib.graph_document_load(&path_str))?;
                self.set_active_script_folder(&path);
                Ok(result)
            }
            "LoadScript" => {
                let path = validate_in_roots(&self.runtime, &self.settings, string_arg(args, 0))?;
                let path_str = path.to_string_lossy().into_owned();
                let result = self.run("Load", |lib, _, base| lib.graph_load_script(&path_str, None, base))?;
                self.set_active_script_folder(&path);
                Ok(result)
            }
            "SaveGraph" => {
                let doc = Self::document_arg(args, 1)?;
                let path = validate_in_roots(&self.runtime, &self.settings, string_arg(args, 0))?;
                refuse_protected_destination(self.runtime.library.as_ref(), &path)?;
                refuse_foreign_destination(&path)?;
                let cfg = self.settings.read().expect("settings lock poisoned").clone();
                refuse_game_data_write(&path, &game_data_dirs(&self.runtime, &cfg))?;
                let path = path.to_string_lossy().into_owned();
                require_library(&self.runtime)?
                    .graph_document_save(doc, &path)
                    .map_err(|e| RpcError::new("GraphSaveFailed", e.to_string()))?;
                Ok(Value::String(String::new()))
            }
            "BrowseForGraph" => {
                let save = bool_arg(args, 0);
                let title = if save { "Save graph" } else { "Open graph" };
                let filter = Some("FO4 Graph (*.fograph;*.json)|*.fograph;*.json|All files (*.*)|*.*");
                let picked = if save {
                    self.dialogs.pick_save(Some(title), filter, None)
                } else {
                    self.dialogs.pick_file(Some(title), filter, None)
                };
                dialog_result(picked)
            }
            "BrowseForScript" => dialog_result(self.dialogs.pick_file(
                Some("Open Papyrus script"),
                Some("Papyrus script (*.psc)|*.psc|All files (*.*)|*.*"),
                None,
            )),
            _ => Err(RpcError::unknown_method("graph", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn target() -> GraphTarget {
        GraphTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn rejects_missing_arguments_before_loading_radicle() {
        let t = target();
        assert_eq!(t.invoke("ValidateGraph", &[json!("  ")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(t.invoke("GetNodeSignature", &[]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(t.invoke("LoadGraph", &[json!("")]).unwrap_err().kind, "InvalidArguments");
        assert_eq!(
            t.invoke("LoadGraph", &[json!("C:/a/../b.fograph")]).unwrap_err().kind,
            "PathOutsideAllowedRoots"
        );
    }

    #[test]
    fn refuses_to_save_a_graph_over_a_plugin_file() {
        let dir = tempfile::tempdir().unwrap();
        let settings = Settings {
            data_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = GraphTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        for name in ["Base.esm", "Patch.ESP", "Light.esl"] {
            let dest = dir.path().join(name).to_string_lossy().into_owned();
            let err = t.invoke("SaveGraph", &[json!(dest), json!("{}")]).unwrap_err();
            assert_eq!(err.kind, "ProtectedDestination");
        }
    }

    #[test]
    fn refuses_to_save_a_graph_over_a_hard_linked_file() {
        let dir = tempfile::tempdir().unwrap();
        let plugin = dir.path().join("Base.esm");
        std::fs::write(&plugin, b"TES4").unwrap();
        let alias = dir.path().join("alias.fograph");
        std::fs::hard_link(&plugin, &alias).unwrap();
        let settings = Settings {
            data_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = GraphTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let err = t
            .invoke("SaveGraph", &[json!(alias.to_string_lossy()), json!("{}")])
            .unwrap_err();
        assert_eq!(err.kind, "ProtectedDestination");
        assert_eq!(std::fs::read(&plugin).unwrap(), b"TES4");
    }

    #[test]
    fn saves_only_graph_names_over_graph_documents_outside_game_data() {
        let (root, data) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let settings = Settings {
            output_folder: root.path().to_string_lossy().into_owned(),
            data_folder: data.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = GraphTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let save = |path: std::path::PathBuf| {
            t.invoke("SaveGraph", &[json!(path.to_string_lossy()), json!("{}")]).unwrap_err().kind
        };
        for name in ["modlist.txt", "Textures.ba2", "noextension"] {
            assert_eq!(save(root.path().join(name)), "InvalidArguments", "{name}");
        }
        let other = root.path().join("settings.json");
        std::fs::write(&other, br#"{"nodes": "none"}"#).unwrap();
        assert_eq!(save(other), "ProtectedDestination");
        assert_eq!(save(root.path().join("settings.json:x.json")), "InvalidArguments");
        assert_eq!(save(data.path().join("new.fograph")), "PluginReadOnly");

        let graph = root.path().join("kept.JSON");
        std::fs::write(&graph, b"\xEF\xBB\xBF{\"schema\": 1, \"nodes\": []}").unwrap();
        assert_eq!(save(graph), "RadicleUnavailable");
        assert_eq!(save(root.path().join("new.fograph")), "RadicleUnavailable");
    }

    #[test]
    fn reports_unavailable_radicle_and_dialogs() {
        let t = target();
        assert_eq!(t.invoke("GetCorePalette", &[]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(
            t.invoke("ValidateGraph", &[json!("{}")]).unwrap_err().kind,
            "RadicleUnavailable"
        );
        assert_eq!(t.invoke("BrowseForGraph", &[json!(true)]).unwrap_err().kind, "FileDialogUnavailable");
        let with_dialog = target().with_dialogs(Arc::new(crate::dialogs::ScriptedDialogs {
            folder: None,
            file: Some("C:/Data/Scripts/test.fograph".to_string()),
        }));
        assert_eq!(
            with_dialog.invoke("BrowseForGraph", &[json!(true)]).unwrap(),
            json!("C:/Data/Scripts/test.fograph")
        );
        assert_eq!(
            with_dialog.invoke("BrowseForScript", &[]).unwrap(),
            json!("C:/Data/Scripts/test.fograph")
        );
        assert_eq!(t.invoke("Refresh", &[]).unwrap(), Value::Null);
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
    }

    #[test]
    fn tracks_active_script_folder_within_allowed_roots() {
        let dir = tempfile::tempdir().unwrap();
        let scripts_dir = dir.path().join("Scripts").join("Source");
        std::fs::create_dir_all(&scripts_dir).unwrap();
        let script = scripts_dir.join("Example.psc");
        std::fs::write(&script, "Scriptname Example").unwrap();
        let settings = Settings {
            data_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = GraphTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        assert_eq!(t.active_imports(), None);
        t.set_active_script_folder(&script);
        let expected = validate_in_roots(&t.runtime, &t.settings, &scripts_dir.to_string_lossy())
            .unwrap()
            .to_string_lossy()
            .into_owned();
        assert_eq!(t.active_imports().as_deref(), Some(expected.as_str()));
        t.set_active_script_folder(dir.path());
        assert_eq!(t.active_imports(), None);
    }
}
