use std::ffi::{c_char, CString};
use std::path::PathBuf;
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::ffi_util::{invalid, within_item_limit};
use crate::hkx_raw::*;
use crate::{path_to_cstring, RadicleLibrary, RadicleStatus};

#[derive(Debug, Clone, PartialEq)]
pub struct HkxChainLink {
    pub role: String,
    pub declared: String,
    pub resolved: String,
    pub source: String,
    pub note: String,
    pub exists: bool,
    pub blocked: bool,
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct HkxProjectChain {
    pub root: String,
    pub animation_root: String,
    pub links: Vec<HkxChainLink>,
    pub animations: Vec<HkxChainLink>,
    pub problems: Vec<String>,
    pub warnings: Vec<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct AssetLocation {
    pub archive: bool,
    pub archive_index: usize,
    pub entry_index: usize,
}

impl RadicleLibrary {
    pub fn asset_stack_open(&self, roots: &[PathBuf], archives: &[PathBuf]) -> Result<AssetStack> {
        let stack = self
            .hkx_api()?
            .stack
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_assets_open_roots",
            })?;
        let root_c = roots
            .iter()
            .map(|p| path_to_cstring(p))
            .collect::<Result<Vec<_>>>()?;
        let archive_c = archives
            .iter()
            .map(|p| path_to_cstring(p))
            .collect::<Result<Vec<_>>>()?;
        let root_ptrs: Vec<*const c_char> = root_c.iter().map(|c| c.as_ptr()).collect();
        let archive_ptrs: Vec<*const c_char> = archive_c.iter().map(|c| c.as_ptr()).collect();
        let mut raw: *mut RadicleAssetStack = ptr::null_mut();
        self.check_status(unsafe {
            (stack.open_roots)(
                root_ptrs.as_ptr(),
                root_ptrs.len(),
                archive_ptrs.as_ptr(),
                archive_ptrs.len(),
                &mut raw,
            )
        })?;
        Ok(AssetStack {
            lib: self.clone(),
            raw,
        })
    }
}

pub struct AssetStack {
    lib: RadicleLibrary,
    raw: *mut RadicleAssetStack,
}

// Constraint: the native stack is immutable after open and its const calls are thread-safe.
unsafe impl Send for AssetStack {}
unsafe impl Sync for AssetStack {}

impl AssetStack {
    pub(crate) fn as_ptr(&self) -> *const RadicleAssetStack {
        self.raw
    }
}

impl Drop for AssetStack {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Some(stack) = self.lib.hkx_api().ok().and_then(|f| f.stack.as_ref()) {
                unsafe { (stack.destroy)(self.raw) };
            }
        }
    }
}

#[cfg(unix)]
fn native_path(bytes: Vec<u8>) -> Result<PathBuf> {
    use std::os::unix::ffi::OsStringExt;
    Ok(PathBuf::from(std::ffi::OsString::from_vec(bytes)))
}

#[cfg(not(unix))]
fn native_path(bytes: Vec<u8>) -> Result<PathBuf> {
    String::from_utf8(bytes)
        .map(PathBuf::from)
        .map_err(|_| invalid("native asset path is not valid UTF-8"))
}

fn asset_location(loc: &RadicleAssetLocation) -> AssetLocation {
    AssetLocation {
        archive: loc.origin == 1,
        archive_index: loc.archive_index,
        entry_index: loc.entry_index,
    }
}

impl AssetStack {
    fn stack(&self) -> &AssetStackFns {
        self.lib
            .hkx_api()
            .ok()
            .and_then(|f| f.stack.as_ref())
            .expect("AssetStack exists only with asset symbols")
    }

    pub fn locate(&self, path: &str) -> Result<Option<AssetLocation>> {
        let c_path = CString::new(path)?;
        let mut loc = RadicleAssetLocation::default();
        match self
            .lib
            .check_status(unsafe { (self.stack().locate)(self.raw, c_path.as_ptr(), &mut loc) })
        {
            Ok(()) => Ok(Some(asset_location(&loc))),
            Err(RadicleError::Api {
                status: RadicleStatus::NotFound,
                ..
            }) => Ok(None),
            Err(err) => Err(err),
        }
    }

    pub fn locate_loose(&self, path: &str) -> Result<Option<(PathBuf, u64)>> {
        let c_path = CString::new(path)?;
        let (mut size, mut modified) = (0u64, 0i64);
        let mut host: *mut u8 = ptr::null_mut();
        let mut host_len = 0usize;
        let status = unsafe {
            (self.stack().locate_loose)(
                self.raw,
                c_path.as_ptr(),
                &mut host,
                &mut host_len,
                &mut size,
                &mut modified,
            )
        };
        match self.lib.check_status(status) {
            Ok(()) => {
                let bytes = unsafe { self.lib.take_bytes(host, host_len) };
                Ok(Some((native_path(bytes)?, size)))
            }
            Err(RadicleError::Api {
                status: RadicleStatus::NotFound,
                ..
            }) => Ok(None),
            Err(err) => {
                unsafe { self.lib.free_bytes_raw(host) };
                Err(err)
            }
        }
    }

    pub fn read(&self, path: &str) -> Result<Option<(Vec<u8>, AssetLocation)>> {
        let c_path = CString::new(path)?;
        let mut loc = RadicleAssetLocation::default();
        let read = self.lib.out_bytes(|b, n| unsafe {
            (self.stack().read)(self.raw, c_path.as_ptr(), b, n, &mut loc)
        });
        match read {
            Ok(bytes) => Ok(Some((bytes, asset_location(&loc)))),
            Err(RadicleError::Api {
                status: RadicleStatus::NotFound,
                ..
            }) => Ok(None),
            Err(err) => Err(err),
        }
    }

    pub fn project_chain(&self, project_hkx: &str) -> Result<HkxProjectChain> {
        let chain_fns = self
            .lib
            .hkx_api()?
            .chain
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_hkx_project_chain_resolve",
            })?;
        if project_hkx.trim().is_empty() {
            return Err(invalid("project path is required"));
        }
        let c_path = CString::new(project_hkx)?;
        let mut raw = ptr::null_mut();
        self.lib
            .check_status(unsafe { (chain_fns.resolve)(self.raw, c_path.as_ptr(), &mut raw) })?;
        let guard = ChainGuard {
            raw,
            destroy: chain_fns.destroy,
        };
        let lib = &self.lib;
        let c = guard.raw as *const RadicleHkxProjectChain;
        let link = |count: unsafe extern "C" fn(*const RadicleHkxProjectChain, *mut usize) -> i32,
                    info: unsafe extern "C" fn(*const RadicleHkxProjectChain, usize, *mut RadicleHkxChainLinkInfo) -> i32,
                    text_fn: unsafe extern "C" fn(*const RadicleHkxProjectChain, usize, i32, *mut *mut u8, *mut usize) -> i32|
         -> Result<Vec<HkxChainLink>> {
            let mut n = 0usize;
            lib.check_status(unsafe { count(c, &mut n) })?;
            let mut out = Vec::new();
            for i in 0..within_item_limit(n)? {
                let mut flags = RadicleHkxChainLinkInfo::default();
                lib.check_status(unsafe { info(c, i, &mut flags) })?;
                let field = |which: i32| lib.out_string(|b, len| unsafe { text_fn(c, i, which, b, len) });
                out.push(HkxChainLink {
                    role: field(0)?,
                    declared: field(1)?,
                    resolved: field(2)?,
                    source: field(3)?,
                    note: field(4)?,
                    exists: flags.exists != 0,
                    blocked: flags.blocked != 0,
                });
            }
            Ok(out)
        };
        let strings = |count: unsafe extern "C" fn(*const RadicleHkxProjectChain, *mut usize) -> i32,
                       item: unsafe extern "C" fn(*const RadicleHkxProjectChain, usize, *mut *mut u8, *mut usize) -> i32|
         -> Result<Vec<String>> {
            let mut n = 0usize;
            lib.check_status(unsafe { count(c, &mut n) })?;
            (0..within_item_limit(n)?)
                .map(|i| lib.out_string(|b, len| unsafe { item(c, i, b, len) }))
                .collect()
        };
        Ok(HkxProjectChain {
            root: lib.out_string(|b, n| unsafe { (chain_fns.root)(c, b, n) })?,
            animation_root: lib.out_string(|b, n| unsafe { (chain_fns.animation_root)(c, b, n) })?,
            links: link(chain_fns.link_count, chain_fns.link_info, chain_fns.link_text)?,
            animations: link(chain_fns.animation_count, chain_fns.animation_info, chain_fns.animation_text)?,
            problems: strings(chain_fns.problem_count, chain_fns.problem)?,
            warnings: strings(chain_fns.warning_count, chain_fns.warning)?,
        })
    }
}

struct ChainGuard {
    raw: *mut RadicleHkxProjectChain,
    destroy: unsafe extern "C" fn(*mut RadicleHkxProjectChain),
}

impl Drop for ChainGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}
