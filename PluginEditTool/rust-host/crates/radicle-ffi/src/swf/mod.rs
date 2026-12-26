use std::ffi::{c_char, CStr, CString};
use std::path::{Path, PathBuf};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::swf_raw::{RadicleStringList, RadicleSwf, RadicleSwfPlanResult, SwfFns};
use crate::{path_to_cstring, RadicleLibrary};

mod history;
mod movie;
mod types;

pub use history::SwfHistory;
pub use movie::SwfMovie;
pub use types::{
    As3Decompile, As3Issue, As3Language, As3Scope, SwfAbcBlock, SwfAbcMethod, SwfCharacter,
    SwfEditText, SwfInfo, SwfInstance, SwfPlacementMatrix, SwfPlanResult, SwfRect, SwfTimeline,
};

const NO_INDEX: u32 = u32::MAX;

fn cstr(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    unsafe { CStr::from_ptr(ptr) }
        .to_string_lossy()
        .into_owned()
}

fn optional_index(value: u32) -> Option<u32> {
    (value != NO_INDEX).then_some(value)
}

fn plan_result(raw: RadicleSwfPlanResult) -> SwfPlanResult {
    SwfPlanResult {
        changed: raw.changed != 0,
        revision: raw.revision,
    }
}

fn text_ptr(text: &str) -> *const u8 {
    if text.is_empty() {
        ptr::null()
    } else {
        text.as_ptr()
    }
}

impl RadicleLibrary {
    fn swf_fns(&self) -> Result<&SwfFns> {
        self.inner
            .swf
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_swf",
            })
    }

    pub fn supports_swf(&self) -> bool {
        self.inner.swf.is_some()
    }

    fn take_out_bytes(&self, status: i32, ptr: *mut u8, size: usize) -> Result<Vec<u8>> {
        if let Err(err) = self.check_status(status) {
            unsafe { self.free_bytes_raw(ptr) };
            return Err(err);
        }
        Ok(unsafe { self.take_bytes(ptr, size) })
    }

    fn take_out_text(&self, status: i32, ptr: *mut u8, size: usize) -> Result<String> {
        let bytes = self.take_out_bytes(status, ptr, size)?;
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    pub fn swf_open_bytes(&self, bytes: &[u8]) -> Result<SwfMovie> {
        let fns = self.swf_fns()?;
        let mut raw: *mut RadicleSwf = ptr::null_mut();
        let data = if bytes.is_empty() {
            ptr::null()
        } else {
            bytes.as_ptr()
        };
        let status = unsafe { (fns.open_bytes)(data, bytes.len(), &mut raw) };
        self.adopt_movie(status, raw)
    }

    pub fn swf_open_path(&self, path: &Path) -> Result<SwfMovie> {
        let fns = self.swf_fns()?;
        let c_path = path_to_cstring(path)?;
        let mut raw: *mut RadicleSwf = ptr::null_mut();
        let status = unsafe { (fns.open_path)(c_path.as_ptr(), &mut raw) };
        self.adopt_movie(status, raw)
    }

    fn adopt_movie(&self, status: i32, raw: *mut RadicleSwf) -> Result<SwfMovie> {
        if let Err(err) = self.check_status(status) {
            if !raw.is_null() {
                if let Ok(fns) = self.swf_fns() {
                    unsafe { (fns.destroy)(raw) };
                }
            }
            return Err(err);
        }
        Ok(SwfMovie {
            lib: self.clone(),
            raw,
        })
    }

    pub fn ini_archive_list(
        &self,
        mo2_instance_dir: Option<&Path>,
        mo2_profile: Option<&str>,
    ) -> Result<Vec<String>> {
        let Some(list) = self.swf_fns()?.ini_archive_list else {
            return Err(RadicleError::UnsupportedCapability {
                capability: "radicle_ini_archive_list",
            });
        };
        let c_dir = mo2_instance_dir.map(path_to_cstring).transpose()?;
        let c_profile = mo2_profile.map(CString::new).transpose()?;
        let mut names: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe {
            list(
                c_dir.as_ref().map_or(ptr::null(), |dir| dir.as_ptr()),
                c_profile.as_ref().map_or(ptr::null(), |name| name.as_ptr()),
                &mut names,
                &mut count,
            )
        };
        self.take_out_strings(status, names, count)
    }

    pub fn archive_load_order(
        &self,
        data_dir: &Path,
        ini_archives: &[String],
        plugins: &[String],
    ) -> Result<Vec<String>> {
        let fns = self.swf_fns()?;
        let c_dir = path_to_cstring(data_dir)?;
        let c_ini: Vec<CString> = ini_archives
            .iter()
            .map(|a| CString::new(a.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let ini_ptrs: Vec<*const c_char> = c_ini.iter().map(|a| a.as_ptr()).collect();
        let c_plugins: Vec<CString> = plugins
            .iter()
            .map(|p| CString::new(p.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let ptrs: Vec<*const c_char> = c_plugins.iter().map(|p| p.as_ptr()).collect();
        let mut paths: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe {
            (fns.archive_load_order)(
                c_dir.as_ptr(),
                ini_ptrs.as_ptr(),
                ini_ptrs.len(),
                if ptrs.is_empty() {
                    ptr::null()
                } else {
                    ptrs.as_ptr()
                },
                ptrs.len(),
                &mut paths,
                &mut count,
            )
        };
        self.take_out_strings(status, paths, count)
    }

    /// Roots are ordered high to low priority.
    pub fn archive_load_order_roots(
        &self,
        roots: &[PathBuf],
        ini_archives: &[String],
        plugins: &[String],
    ) -> Result<Vec<String>> {
        let Some(order_roots) = self.swf_fns()?.archive_load_order_roots else {
            return match roots {
                [only] => self.archive_load_order(only, ini_archives, plugins),
                _ => Err(RadicleError::UnsupportedCapability {
                    capability: "radicle_archive_load_order_roots",
                }),
            };
        };
        let c_roots = roots
            .iter()
            .map(|root| path_to_cstring(root))
            .collect::<Result<Vec<_>>>()?;
        let c_ini: Vec<CString> = ini_archives
            .iter()
            .map(|a| CString::new(a.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let c_plugins: Vec<CString> = plugins
            .iter()
            .map(|p| CString::new(p.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let ini_ptrs: Vec<*const c_char> = c_ini.iter().map(|a| a.as_ptr()).collect();
        let root_ptrs: Vec<*const c_char> = c_roots.iter().map(|p| p.as_ptr()).collect();
        let plugin_ptrs: Vec<*const c_char> = c_plugins.iter().map(|p| p.as_ptr()).collect();
        let mut paths: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let list = |items: &[*const c_char]| RadicleStringList {
            items: items.as_ptr(),
            count: items.len(),
        };
        let (root_list, ini_list, plugin_list) =
            (list(&root_ptrs), list(&ini_ptrs), list(&plugin_ptrs));
        let status = unsafe {
            order_roots(&root_list, &ini_list, &plugin_list, &mut paths, &mut count)
        };
        self.take_out_strings(status, paths, count)
    }

    fn take_out_strings(
        &self,
        status: i32,
        ptr: *mut *mut c_char,
        count: usize,
    ) -> Result<Vec<String>> {
        if let Err(err) = self.check_status(status) {
            unsafe { self.take_string_array(ptr, count) };
            return Err(err);
        }
        Ok(unsafe { self.take_string_array(ptr, count) })
    }
}
