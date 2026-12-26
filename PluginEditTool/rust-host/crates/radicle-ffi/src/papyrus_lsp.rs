use std::ffi::{c_char, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::{try_load_sym, RadicleLibrary};

#[repr(C)]
struct RadiclePapyrusLsp {
    _private: [u8; 0],
}

type FnCreate = unsafe extern "C" fn(
    *const c_char,
    *const *const c_char,
    usize,
    *mut *mut RadiclePapyrusLsp,
) -> i32;
type FnDestroy = unsafe extern "C" fn(*mut RadiclePapyrusLsp);
type FnHandle = unsafe extern "C" fn(
    *mut RadiclePapyrusLsp,
    *const u8,
    usize,
    *mut *mut u8,
    *mut usize,
    *mut i32,
) -> i32;

pub(crate) struct PapyrusLspFns {
    create: Option<FnCreate>,
    destroy: Option<FnDestroy>,
    handle: Option<FnHandle>,
}

impl PapyrusLspFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                create: try_load_sym(library, "radicle_papyrus_lsp_create"),
                destroy: try_load_sym(library, "radicle_papyrus_lsp_destroy"),
                handle: try_load_sym(library, "radicle_papyrus_lsp_handle"),
            }
        }
    }
}

pub struct PapyrusLanguageServer {
    lib: RadicleLibrary,
    raw: *mut RadiclePapyrusLsp,
}

unsafe impl Send for PapyrusLanguageServer {}

impl Drop for PapyrusLanguageServer {
    fn drop(&mut self) {
        if let Some(destroy) = self.lib.inner.papyrus_lsp.destroy {
            unsafe { destroy(self.raw) };
        }
    }
}

pub struct PapyrusLspReplies {
    pub messages_json: String,
    pub exit_code: Option<i32>,
}

impl PapyrusLanguageServer {
    pub fn handle(&mut self, message: &[u8]) -> Result<PapyrusLspReplies> {
        let handle = self
            .lib
            .inner
            .papyrus_lsp
            .handle
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_papyrus_lsp_handle",
            })?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let mut exit_code = -1i32;
        let status = unsafe {
            handle(
                self.raw,
                message.as_ptr(),
                message.len(),
                &mut out,
                &mut size,
                &mut exit_code,
            )
        };
        let bytes = unsafe { self.lib.take_bytes(out, size) };
        self.lib.check_status(status)?;
        Ok(PapyrusLspReplies {
            messages_json: String::from_utf8_lossy(&bytes).into_owned(),
            exit_code: (exit_code >= 0).then_some(exit_code),
        })
    }
}

impl RadicleLibrary {
    pub fn papyrus_language_server(
        &self,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<PapyrusLanguageServer> {
        let create = self
            .inner
            .papyrus_lsp
            .create
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_papyrus_lsp_create",
            })?;
        let imports = imports.map(CString::new).transpose()?;
        let base_owned = base_imports
            .iter()
            .filter(|root| !root.trim().is_empty())
            .map(|root| CString::new(root.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let base_ptrs: Vec<*const c_char> = base_owned.iter().map(|root| root.as_ptr()).collect();
        let mut raw = ptr::null_mut();
        let status = unsafe {
            create(
                imports.as_ref().map_or(ptr::null(), |text| text.as_ptr()),
                if base_ptrs.is_empty() {
                    ptr::null()
                } else {
                    base_ptrs.as_ptr()
                },
                base_ptrs.len(),
                &mut raw,
            )
        };
        self.check_status(status)?;
        Ok(PapyrusLanguageServer {
            lib: self.clone(),
            raw,
        })
    }
}
