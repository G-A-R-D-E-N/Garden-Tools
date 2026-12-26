use std::ffi::{c_char, CString};
use std::path::Path;
use std::ptr;

use crate::error::Result;
use crate::raw;
use crate::{EnvHandle, PluginHandle, RadicleLibrary};

type Out = *mut *mut u8;
type Env = *const raw::RadicleEnv;
type Plugin = *mut raw::RadiclePlugin;
type OnamFn = unsafe extern "C" fn(Plugin, Out, *mut usize) -> i32;
type AddMastersFn = unsafe extern "C" fn(Plugin, Env, *const c_char, Out, *mut usize) -> i32;
type RenumberFn = unsafe extern "C" fn(Plugin, *const c_char, i32, Out, *mut usize) -> i32;
type InjectFn =
    unsafe extern "C" fn(Plugin, Env, *const c_char, *const c_char, i32, Out, *mut usize) -> i32;
type LocationFn = unsafe extern "C" fn(Plugin, Env, Out, *mut usize) -> i32;
type SeqFn = unsafe extern "C" fn(Plugin, Env, *const c_char, Out, *mut usize) -> i32;
type InnrFn = unsafe extern "C" fn(Env, *const c_char, Out, *mut usize) -> i32;
type SorterFn = unsafe extern "C" fn(Env, *const RawSorter, Plugin, Out, *mut usize) -> i32;
type FaceGenFn = unsafe extern "C" fn(Env, *const RawFaceGen, i32, Out, *mut usize) -> i32;
type WorklistFn =
    unsafe extern "C" fn(Env, usize, *const RawWorklist, Out, *mut usize) -> i32;
type ExportTextFn = unsafe extern "C" fn(Plugin, *const c_char, i32, *mut *mut c_char) -> i32;
type ImportTextFn = unsafe extern "C" fn(*const c_char, *mut Plugin) -> i32;
type FreeTextFn = unsafe extern "C" fn(*mut c_char);

#[repr(C)]
struct RawSorter {
    fields: [*const c_char; 7],
}

#[repr(C)]
struct RawFaceGen {
    fields: [*const c_char; 4],
}

#[repr(C)]
struct RawWorklist {
    kind: *const c_char,
    signature: *const c_char,
    limit: usize,
    offset: usize,
}

pub struct SorterRequest<'a> {
    pub patch_name: &'a str,
    pub style: &'a str,
    pub plugins_csv: &'a str,
    pub excluded_csv: &'a str,
    pub rules_path: &'a str,
    pub language: &'a str,
    pub data_dir: &'a str,
}

pub struct FaceGenRequest<'a> {
    pub plugin_name: &'a str,
    pub form_keys_json: &'a str,
    pub data_dir: &'a str,
    pub output_dir: &'a str,
}

fn c_strings<const N: usize>(values: [&str; N]) -> Result<[CString; N]> {
    let owned = values
        .iter()
        .map(|value| CString::new(*value))
        .collect::<std::result::Result<Vec<_>, _>>()?;
    Ok(owned.try_into().expect("one CString per value"))
}

/// Every reply is `{"refused":{code,message}}` or `{"reply":..,"changed":bool}`.
impl PluginHandle {
    pub fn add_masters_in_load_order(&mut self, env: &EnvHandle, masters_csv: &str) -> Result<String> {
        let func: AddMastersFn = self.lib.symbol("radicle_plugin_add_masters_in_load_order")?;
        let [csv] = c_strings([masters_csv])?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, env.raw, csv.as_ptr(), bytes, size) })
    }

    pub fn refresh_onam(&mut self) -> Result<String> {
        let func: OnamFn = self.lib.symbol("radicle_plugin_refresh_onam")?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, bytes, size) })
    }

    pub fn renumber_native(&mut self, start_hex: &str, apply: bool) -> Result<String> {
        let func: RenumberFn = self.lib.symbol("radicle_plugin_renumber_native")?;
        let [start] = c_strings([start_hex])?;
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, start.as_ptr(), i32::from(apply), bytes, size)
        })
    }

    pub fn inject_native(&mut self, env: &EnvHandle, master: &str, start_hex: &str, apply: bool) -> Result<String> {
        let func: InjectFn = self.lib.symbol("radicle_plugin_inject_native")?;
        let [master, start] = c_strings([master, start_hex])?;
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, env.raw, master.as_ptr(), start.as_ptr(), i32::from(apply), bytes, size)
        })
    }

    pub fn rebuild_location_refs(&mut self, env: &EnvHandle) -> Result<String> {
        let func: LocationFn = self.lib.symbol("radicle_plugin_rebuild_location_refs")?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, env.raw, bytes, size) })
    }

    pub fn write_seq(&self, env: &EnvHandle, output_dir: &Path) -> Result<String> {
        let func: SeqFn = self.lib.symbol("radicle_plugin_write_seq")?;
        let dir = crate::path_to_cstring(output_dir)?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, env.raw, dir.as_ptr(), bytes, size) })
    }

    /// Returns the folder Radicle wrote; the plugin is not changed.
    pub fn export_text(&self, parent_dir: &Path, schema_labels: bool) -> Result<String> {
        let func: ExportTextFn = self.lib.symbol("radicle_plugin_export_text")?;
        let free: FreeTextFn = self.lib.symbol("radicle_free_text")?;
        let parent = crate::path_to_cstring(parent_dir)?;
        let mut out: *mut c_char = ptr::null_mut();
        let status = unsafe { func(self.raw, parent.as_ptr(), i32::from(schema_labels), &mut out) };
        self.lib.check_status(status)?;
        if out.is_null() {
            return Ok(String::new());
        }
        let written = unsafe { std::ffi::CStr::from_ptr(out) }.to_string_lossy().into_owned();
        unsafe { free(out) };
        Ok(written)
    }
}

impl EnvHandle {
    pub fn export_innr(&self, plugins_csv: &str) -> Result<String> {
        let func: InnrFn = self.lib.symbol("radicle_env_export_innr")?;
        let [csv] = c_strings([plugins_csv])?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, csv.as_ptr(), bytes, size) })
    }

    /// `patch` None is the dry-run preview.
    pub fn item_sorter(&self, request: &SorterRequest, patch: Option<&mut PluginHandle>) -> Result<String> {
        let func: SorterFn = self.lib.symbol("radicle_env_item_sorter")?;
        let owned = c_strings([
            request.patch_name,
            request.style,
            request.plugins_csv,
            request.excluded_csv,
            request.rules_path,
            request.language,
            request.data_dir,
        ])?;
        let raw_request = RawSorter { fields: std::array::from_fn(|i| owned[i].as_ptr()) };
        let target = patch.map_or(ptr::null_mut(), |plugin| plugin.raw);
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, &raw_request, target, bytes, size) })
    }

    pub fn facegen_run(&self, request: &FaceGenRequest, write: bool) -> Result<String> {
        let func: FaceGenFn = self.lib.symbol("radicle_env_facegen_run")?;
        let owned = c_strings([
            request.plugin_name,
            request.form_keys_json,
            request.data_dir,
            request.output_dir,
        ])?;
        let raw_request = RawFaceGen { fields: std::array::from_fn(|i| owned[i].as_ptr()) };
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, &raw_request, i32::from(write), bytes, size)
        })
    }

    pub fn plugin_worklist(
        &self,
        plugin_index: usize,
        kind: &str,
        signature: &str,
        limit: usize,
        offset: usize,
    ) -> Result<String> {
        let func: WorklistFn = self.lib.symbol("radicle_env_plugin_worklist")?;
        let [kind, signature] = c_strings([kind, signature])?;
        let query = RawWorklist { kind: kind.as_ptr(), signature: signature.as_ptr(), limit, offset };
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, plugin_index, &query, bytes, size) })
    }
}

impl RadicleLibrary {
    pub fn import_plugin_text(&self, text_dir: &Path) -> Result<PluginHandle> {
        let func: ImportTextFn = self.symbol("radicle_plugin_import_text")?;
        let dir = crate::path_to_cstring(text_dir)?;
        let mut raw_plugin: Plugin = ptr::null_mut();
        let status = unsafe { func(dir.as_ptr(), &mut raw_plugin) };
        self.check_status(status)?;
        Ok(PluginHandle { lib: self.clone(), raw: raw_plugin })
    }
}
