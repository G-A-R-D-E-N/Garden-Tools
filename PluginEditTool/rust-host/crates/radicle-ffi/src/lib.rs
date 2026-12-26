pub mod archive;
mod archive_raw;
pub mod assets;
mod assets_raw;
pub mod audio;
mod audio_raw;
pub mod cell_edit;
mod cell_edit_raw;
pub mod cell_land;
pub mod cell_ops;
pub mod cell_read;
mod cell_read_raw;
pub mod placed_scripts;
pub mod cell_tools;
mod cell_tools_raw;
pub mod cell_world;
pub mod cell_writes;
pub mod cells;
mod cells_raw;
mod classic_ops;
mod conditions;
pub mod destructible;
mod destructible_raw;
pub mod dialogue;
pub mod dialogue_files;
mod editor_reports;
pub mod element_ops;
pub mod env_nav;
mod env_nav_raw;
pub mod error;
mod ffi_util;
mod filtered;
pub mod fragment;
pub mod graph;
mod graph_raw;
mod handles;
pub mod hkx;
mod hkx_graph_edit;

mod hkx_inspect;
mod hkx_library;
mod hkx_project;
pub mod hkx_raw;
mod hkx_retarget;
mod hkx_scene;
pub mod image_tools;
pub mod host_ports;
mod load_order;
pub mod localization;
mod localization_raw;
pub mod lod;
mod lod_raw;
pub mod maintenance;
mod maintenance_raw;
pub mod material;
mod material_raw;
pub mod mod_groups;
mod mod_project;
mod mods;
pub mod nif;
pub mod nif_raw;
pub mod nif_studio;
pub mod nif_vehicle;
pub mod nif_uv;
mod nif_uv_raw;
pub mod package;
pub mod papyrus;
pub mod papyrus_analysis;
mod papyrus_analysis_raw;
pub mod papyrus_lsp;
pub mod papyrus_raw;
pub mod papyrus_types;
pub mod patch_build;
pub mod plugin_edit;
mod plugin_edit_raw;
pub mod plugin_ops;
mod plugin_ops_raw;
mod plugin_references;
pub mod plugin_tools;
pub mod preview;
pub mod preview_raw;
pub mod previs;
mod previs_raw;
pub mod quest;
pub mod raw;
pub mod read;
mod read_dialogue;
mod read_raw;
mod record_fields;
pub mod records;
pub mod records_filter;
pub mod save;
mod save_raw;
pub mod scene;
pub mod string_edit;
pub mod swf;
mod swf_raw;
mod sym_table;
pub mod translation;
mod typed_records;
pub mod vmad;
pub mod voice_studio;
pub mod weapon;
pub mod workspace;
pub mod workspace_raw;
mod write_support;

use std::ffi::{c_char, CStr, CString};
use std::path::{Path, PathBuf};
use std::ptr;
use std::sync::atomic::AtomicI32;
use std::sync::Arc;

use libloading::Library;

pub use error::{RadicleError, Result};
pub use handles::{EnvHandle, PluginHandle};
pub use load_order::LoadOrderAssembly;
pub use raw::{
    RadicleOfficialTable, RadiclePluginKind, RadicleStatus, RADICLE_ABI_MAJOR, RADICLE_ABI_MINOR,
    RADICLE_ABI_VERSION,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AbiVersion {
    pub major: u32,
    pub minor: u32,
    pub packed: u32,
}

impl std::fmt::Display for AbiVersion {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{}.{} ({})", self.major, self.minor, self.packed)
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EnvPluginInfo {
    pub filename: String,
    pub path: String,
    pub kind: RadiclePluginKind,
    pub master_flag: bool,
    pub localized: bool,
    pub master_count: usize,
    pub unresolved_master_count: usize,
}

struct CoreFns {
    abi_version: raw::FnAbiVersion,
    abi_major: raw::FnAbiMajor,
    abi_minor: raw::FnAbiMinor,
    plugin_read_file: raw::FnPluginReadFile,
    plugin_destroy: raw::FnPluginDestroy,
    plugin_write_file: raw::FnPluginWriteFile,
    plugin_write_bytes: raw::FnPluginWriteBytes,
    free_bytes: raw::FnFreeBytes,
    plugin_masters: raw::FnPluginMasters,
    plugin_add_master: raw::FnPluginAddMaster,
    plugin_set_author: raw::FnPluginSetStr,
    plugin_set_description: raw::FnPluginSetStr,
    plugin_set_master_flag: raw::FnPluginSetFlag,
    plugin_set_localized_flag: raw::FnPluginSetFlag,
    plugin_collect_form_keys: raw::FnPluginCollectStrings,
    plugin_collect_form_links: raw::FnPluginCollectStrings,
    free_string_array: raw::FnFreeStringArray,
    last_error: raw::FnLastError,
}

struct EnvFns {
    env_load: raw::FnEnvLoadCancellable,
    env_destroy: raw::FnEnvDestroy,
    env_plugin_count: raw::FnEnvPluginCount,
    env_get_plugin_info: raw::FnEnvGetPluginInfo,
    env_check_errors: raw::FnEnvCheckErrors,
}

struct LoadOrderFns {
    official_plugins: Option<raw::FnOfficialPlugins>,
    ccc_read: Option<raw::FnCccRead>,
    assemble: raw::FnLoadOrderAssemble,
    mo2_instance_read: raw::FnMo2InstanceRead,
    mo2_profile_read: raw::FnMo2ProfileRead,
    mo2_plugin_paths: raw::FnMo2PluginPaths,
    mo2_active_plugin_paths: Option<raw::FnMo2ActivePluginPaths>,
    mo2_asset_roots: raw::FnMo2AssetRoots,
}

pub(crate) struct LoadedInner {
    _library: Library,
    path: PathBuf,
    abi: AbiVersion,
    core: CoreFns,
    env: Option<EnvFns>,
    load_order: Option<LoadOrderFns>,
    pub(crate) records: records::RecordsFns,
    pub(crate) cells: Option<cells::CellFns>,
    pub(crate) cell_edit: cell_edit_raw::CellEditFns,
    pub(crate) cell_read: cell_read_raw::CellReadFns,
    pub(crate) papyrus: papyrus::PapyrusFns,
    pub(crate) papyrus_analysis: papyrus_analysis::PapyrusAnalysisFns,
    pub(crate) papyrus_lsp: papyrus_lsp::PapyrusLspFns,
    pub(crate) assets: assets::AssetsFns,
    pub(crate) preview: preview::PreviewFns,
    pub(crate) workspace: workspace::WorkspaceFns,
    pub(crate) graph: Option<graph_raw::GraphFns>,
    pub(crate) previs: Option<previs_raw::PrevisFns>,
    pub(crate) lod: Option<lod_raw::LodFns>,
    pub(crate) destructible: Option<destructible_raw::DestructibleFns>,
    pub(crate) swf: Option<swf_raw::SwfFns>,
    pub(crate) archive_pack: Option<archive::ArchiveFns>,
    pub(crate) audio_tools: Option<audio::AudioToolFns>,
    pub(crate) material_edit: Option<material::MaterialEditFns>,
    pub(crate) save: Option<save::SaveFns>,
    pub(crate) localization: Option<localization::LocalizationFns>,
    pub(crate) env_nav: env_nav::EnvNavFns,
    pub(crate) cell_tools: cell_tools_raw::CellToolsFns,
    pub(crate) cell_writes: cell_writes::CellWriteFns,
    pub(crate) plugin_edit: plugin_edit::PluginEditFns,
    pub(crate) plugin_ops: plugin_ops::PluginOpsFns,
    pub(crate) maintenance: maintenance::MaintenanceFns,
    pub(crate) nif: Option<nif::NifFns>,
    pub(crate) nif_uv: Option<nif_uv::NifUvFns>,
    pub(crate) hkx_doc: Option<hkx::HkxFns>,
    pub(crate) hkx_race: Option<hkx::RaceFns>,
}

unsafe impl Send for LoadedInner {}
unsafe impl Sync for LoadedInner {}

#[derive(Clone)]
pub struct RadicleLibrary {
    pub(crate) inner: Arc<LoadedInner>,
}

impl std::fmt::Debug for RadicleLibrary {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("RadicleLibrary")
            .field("path", &self.inner.path)
            .field("abi", &self.inner.abi)
            .field("has_env", &self.inner.env.is_some())
            .field("has_load_order", &self.inner.load_order.is_some())
            .field("has_cells", &self.inner.cells.is_some())
            .finish()
    }
}

unsafe fn load_sym<T: Copy>(lib: &Library, symbol: &'static str) -> Result<T> {
    let mut bytes = Vec::with_capacity(symbol.len() + 1);
    bytes.extend_from_slice(symbol.as_bytes());
    bytes.push(0);
    lib.get::<T>(&bytes)
        .map(|s| *s)
        .map_err(|source| RadicleError::MissingSymbol { symbol, source })
}

pub(crate) unsafe fn try_load_sym<T: Copy>(lib: &Library, symbol: &'static str) -> Option<T> {
    load_sym::<T>(lib, symbol).ok()
}

pub const fn default_library_filename() -> &'static str {
    if cfg!(target_os = "windows") {
        "radicle.dll"
    } else if cfg!(target_os = "macos") {
        "libradicle.dylib"
    } else {
        "libradicle.so"
    }
}

pub fn candidate_library_paths(exe_dir: Option<&Path>) -> Vec<PathBuf> {
    let name = default_library_filename();
    let mut candidates = Vec::new();
    if let Ok(env_path) = std::env::var("RADICLE_DLL_PATH") {
        let trimmed = env_path.trim();
        if !trimmed.is_empty() {
            candidates.push(PathBuf::from(trimmed));
        }
    }
    if let Some(dir) = exe_dir {
        candidates.push(dir.join(name));
        candidates.push(dir.join("lib").join(name));
    }
    candidates
}

fn path_to_cstring(path: &Path) -> Result<CString> {
    #[cfg(unix)]
    {
        use std::os::unix::ffi::OsStrExt;
        CString::new(path.as_os_str().as_bytes()).map_err(RadicleError::from)
    }
    #[cfg(not(unix))]
    {
        let s = path.to_str().ok_or_else(|| RadicleError::InvalidPath {
            path: path.to_path_buf(),
        })?;
        CString::new(s.as_bytes()).map_err(RadicleError::from)
    }
}

fn load_core_fns(library: &Library) -> Result<CoreFns> {
    unsafe {
        Ok(CoreFns {
            abi_version: load_sym(library, "radicle_abi_version")?,
            abi_major: load_sym(library, "radicle_abi_major")?,
            abi_minor: load_sym(library, "radicle_abi_minor")?,
            plugin_read_file: load_sym(library, "radicle_plugin_read_file")?,
            plugin_destroy: load_sym(library, "radicle_plugin_destroy")?,
            plugin_write_file: load_sym(library, "radicle_plugin_write_file")?,
            plugin_write_bytes: load_sym(library, "radicle_plugin_write_bytes")?,
            free_bytes: load_sym(library, "radicle_free_bytes")?,
            plugin_masters: load_sym(library, "radicle_plugin_masters")?,
            plugin_add_master: load_sym(library, "radicle_plugin_add_master")?,
            plugin_set_author: load_sym(library, "radicle_plugin_set_author")?,
            plugin_set_description: load_sym(library, "radicle_plugin_set_description")?,
            plugin_set_master_flag: load_sym(library, "radicle_plugin_set_master_flag")?,
            plugin_set_localized_flag: load_sym(library, "radicle_plugin_set_localized_flag")?,
            plugin_collect_form_keys: load_sym(library, "radicle_plugin_collect_form_keys")?,
            plugin_collect_form_links: load_sym(library, "radicle_plugin_collect_form_links")?,
            free_string_array: load_sym(library, "radicle_free_string_array")?,
            last_error: load_sym(library, "radicle_last_error")?,
        })
    }
}

fn try_load_env_fns(library: &Library) -> Option<EnvFns> {
    unsafe {
        Some(EnvFns {
            env_load: try_load_sym(library, "radicle_env_load_cancellable")?,
            env_destroy: try_load_sym(library, "radicle_env_destroy")?,
            env_plugin_count: try_load_sym(library, "radicle_env_plugin_count")?,
            env_get_plugin_info: try_load_sym(library, "radicle_env_get_plugin_info")?,
            env_check_errors: try_load_sym(library, "radicle_env_check_errors")?,
        })
    }
}

fn try_load_order_fns(library: &Library) -> Option<LoadOrderFns> {
    unsafe {
        Some(LoadOrderFns {
            official_plugins: try_load_sym(library, "radicle_official_plugins"),
            ccc_read: try_load_sym(library, "radicle_ccc_read"),
            assemble: try_load_sym(library, "radicle_load_order_assemble")?,
            mo2_instance_read: try_load_sym(library, "radicle_mo2_instance_read")?,
            mo2_profile_read: try_load_sym(library, "radicle_mo2_profile_read")?,
            mo2_plugin_paths: try_load_sym(library, "radicle_mo2_plugin_paths")?,
            mo2_active_plugin_paths: try_load_sym(library, "radicle_mo2_active_plugin_paths"),
            mo2_asset_roots: try_load_sym(library, "radicle_mo2_asset_roots")?,
        })
    }
}

impl RadicleLibrary {
    pub fn load(path: impl AsRef<Path>) -> Result<Self> {
        let raw_path = path.as_ref();
        let path = if raw_path.is_absolute() {
            raw_path.to_path_buf()
        } else if let Ok(cwd) = std::env::current_dir() {
            cwd.join(raw_path)
        } else {
            raw_path.to_path_buf()
        };
        let library = unsafe { Library::new(&path) }.map_err(|source| RadicleError::LibraryLoad {
            path: path.clone(),
            source,
        })?;

        let core = load_core_fns(&library)?;

        let major = unsafe { (core.abi_major)() };
        let minor = unsafe { (core.abi_minor)() };
        let packed = unsafe { (core.abi_version)() };
        if major != RADICLE_ABI_MAJOR {
            return Err(RadicleError::AbiMismatch {
                expected_major: RADICLE_ABI_MAJOR,
                actual_major: major,
                actual_minor: minor,
            });
        }

        let env = try_load_env_fns(&library);
        let load_order = try_load_order_fns(&library);

        let records = unsafe { records::RecordsFns::load(&library) };
        let cells = cells::CellFns::try_load(&library);
        let cell_edit = cell_edit_raw::CellEditFns::load(&library);
        let cell_read = cell_read_raw::CellReadFns::load(&library);
        let papyrus = unsafe { papyrus::load_papyrus_fns(&library) };
        let papyrus_analysis = papyrus_analysis::PapyrusAnalysisFns::load(&library);
        let papyrus_lsp = papyrus_lsp::PapyrusLspFns::load(&library);
        let assets = assets::AssetsFns::load(&library);
        let preview = preview::PreviewFns::load(&library);
        let workspace = workspace::WorkspaceFns::load(&library);
        let graph = graph_raw::GraphFns::load(&library);
        let previs = previs_raw::PrevisFns::load(&library);
        let lod = lod_raw::LodFns::load(&library);
        let destructible = destructible_raw::DestructibleFns::load(&library);
        let swf = swf_raw::SwfFns::load(&library);
        let archive_pack = archive::ArchiveFns::load(&library);
        let audio_tools = audio::AudioToolFns::load(&library);
        let material_edit = material::MaterialEditFns::load(&library);
        let save = save::SaveFns::load(&library);
        let localization = localization::LocalizationFns::load(&library);
        let env_nav = env_nav::EnvNavFns::load(&library);
        let cell_tools = cell_tools_raw::CellToolsFns::load(&library);
        let cell_writes = cell_writes::CellWriteFns::load(&library);
        let plugin_edit = plugin_edit::PluginEditFns::load(&library);
        let plugin_ops = plugin_ops::PluginOpsFns::load(&library);
        let maintenance = maintenance::MaintenanceFns::load(&library);
        let nif = nif::NifFns::load(&library);
        let nif_uv = nif_uv::NifUvFns::load(&library);
        let hkx_doc = hkx::HkxFns::load(&library);
        let hkx_race = hkx::RaceFns::load(&library);

        Ok(Self {
            inner: Arc::new(LoadedInner {
                _library: library,
                path,
                abi: AbiVersion {
                    major,
                    minor,
                    packed,
                },
                core,
                env,
                load_order,
                records,
                cells,
                cell_edit,
                cell_read,
                papyrus,
                papyrus_analysis,
                papyrus_lsp,
                assets,
                preview,
                workspace,
                graph,
                previs,
                lod,
                destructible,
                swf,
                archive_pack,
                audio_tools,
                material_edit,
                save,
                localization,
                env_nav,
                cell_tools,
                cell_writes,
                plugin_edit,
                plugin_ops,
                maintenance,
                nif,
                nif_uv,
                hkx_doc,
                hkx_race,
            }),
        })
    }

    pub fn discover_and_load(explicit: Option<&Path>, exe_dir: Option<&Path>) -> Option<Result<Self>> {
        if let Some(path) = explicit {
            return Some(Self::load(path));
        }
        for candidate in candidate_library_paths(exe_dir) {
            if candidate.is_file() {
                return Some(Self::load(candidate));
            }
        }
        None
    }

    pub fn path(&self) -> &Path {
        &self.inner.path
    }

    pub fn abi_version(&self) -> AbiVersion {
        self.inner.abi
    }

    pub fn supports_env(&self) -> bool {
        self.inner.env.is_some()
    }

    pub fn supports_load_order(&self) -> bool {
        self.inner.load_order.is_some()
    }

    pub fn supports_assets(&self) -> bool {
        self.inner.assets.any_supported()
    }

    pub(crate) fn assets_fns(&self) -> &assets::AssetsFns {
        &self.inner.assets
    }

    fn last_error_string(&self) -> String {
        let ptr = unsafe { (self.inner.core.last_error)() };
        if ptr.is_null() {
            return String::new();
        }
        unsafe { CStr::from_ptr(ptr) }
            .to_string_lossy()
            .into_owned()
    }

    pub(crate) fn ensure_same_library(&self, owner: &RadicleLibrary) -> Result<()> {
        if Arc::ptr_eq(&self.inner, &owner.inner) {
            Ok(())
        } else {
            Err(crate::ffi_util::invalid("handle was created by a different loaded Radicle library"))
        }
    }

    pub(crate) fn check_status(&self, raw_status: i32) -> Result<()> {
        let status = RadicleStatus::from_raw(raw_status);
        if status == RadicleStatus::Ok {
            return Ok(());
        }
        let detail = self.last_error_string();
        Err(RadicleError::Api {
            status,
            detail: if detail.is_empty() {
                format!("{status:?}")
            } else {
                detail
            },
        })
    }

    pub(crate) unsafe fn take_string_array(&self, ptr: *mut *mut c_char, count: usize) -> Vec<String> {
        if ptr.is_null() || count == 0 {
            if !ptr.is_null() {
                (self.inner.core.free_string_array)(ptr, count);
            }
            return Vec::new();
        }
        let slice = std::slice::from_raw_parts(ptr, count);
        let mut out = Vec::with_capacity(count);
        for &item in slice {
            if item.is_null() {
                out.push(String::new());
            } else {
                out.push(CStr::from_ptr(item).to_string_lossy().into_owned());
            }
        }
        (self.inner.core.free_string_array)(ptr, count);
        out
    }

    pub(crate) unsafe fn free_bytes_raw(&self, ptr: *mut u8) {
        if !ptr.is_null() {
            (self.inner.core.free_bytes)(ptr);
        }
    }

    pub(crate) unsafe fn take_bytes(&self, ptr: *mut u8, size: usize) -> Vec<u8> {
        if ptr.is_null() || size == 0 {
            self.free_bytes_raw(ptr);
            return Vec::new();
        }
        let out = std::slice::from_raw_parts(ptr, size).to_vec();
        (self.inner.core.free_bytes)(ptr);
        out
    }

    pub fn read_plugin(&self, path: &Path) -> Result<PluginHandle> {
        let c_path = path_to_cstring(path)?;
        let mut raw_plugin: *mut raw::RadiclePlugin = ptr::null_mut();
        let status = unsafe { (self.inner.core.plugin_read_file)(c_path.as_ptr(), &mut raw_plugin) };
        self.check_status(status)?;
        Ok(PluginHandle {
            lib: self.clone(),
            raw: raw_plugin,
        })
    }

    pub fn load_env<P: AsRef<Path>>(&self, paths: &[P]) -> Result<EnvHandle> {
        self.load_env_cancellable(paths, &AtomicI32::new(0))
    }

    pub fn load_env_cancellable<P: AsRef<Path>>(
        &self,
        paths: &[P],
        cancel: &AtomicI32,
    ) -> Result<EnvHandle> {
        let env_fns = self.inner.env.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_env",
        })?;
        let c_strings: Vec<CString> = paths
            .iter()
            .map(|p| path_to_cstring(p.as_ref()))
            .collect::<Result<_>>()?;
        let ptrs: Vec<*const c_char> = c_strings.iter().map(|s| s.as_ptr()).collect();
        let mut raw_env: *mut raw::RadicleEnv = ptr::null_mut();
        let status = unsafe {
            (env_fns.env_load)(ptrs.as_ptr(), ptrs.len(), cancel.as_ptr(), &mut raw_env)
        };
        self.check_status(status)?;
        Ok(EnvHandle {
            lib: self.clone(),
            raw: raw_env,
            instance: handles::next_env_instance(),
        })
    }
}

#[cfg(test)]
mod header_symbols_tests;
#[cfg(test)]
mod tests;
