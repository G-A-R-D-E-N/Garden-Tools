use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::raw::RadiclePlugin;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::key_of;
use crate::PluginHandle;

#[derive(Debug, Clone, PartialEq)]
pub struct AuthoredFragment {
    pub source: Vec<u8>,
    pub pex: Vec<u8>,
    pub function: String,
}

type FnAuthorFragment = unsafe extern "C" fn(
    *mut RadiclePlugin,
    RadicleFormKey,
    *const c_char,
    *const u8,
    usize,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl PluginHandle {
    /// Binds a fragment in this plugin and returns its updated source and compiled PEX without writing files.
    pub fn author_fragment(
        &mut self,
        key: FormKeyRef<'_>,
        request_json: &str,
        source: Option<&[u8]>,
    ) -> Result<AuthoredFragment> {
        let author: FnAuthorFragment = self.lib.symbol("radicle_plugin_author_fragment")?;
        let key = key_of(key)?;
        let request = CString::new(request_json)?;
        let (source_ptr, source_size) = source.map_or((ptr::null(), 0), |s| (s.as_ptr(), s.len()));
        let mut out = [ptr::null_mut::<u8>(); 3];
        let mut size = [0usize; 3];
        // SAFETY: every pointer outlives the call, and each out buffer is taken exactly once below.
        let status = unsafe {
            author(
                self.raw,
                key.key,
                request.as_ptr(),
                source_ptr,
                source_size,
                &mut out[0],
                &mut size[0],
                &mut out[1],
                &mut size[1],
                &mut out[2],
                &mut size[2],
            )
        };
        self.lib.check_status(status)?;
        // SAFETY: on success Radicle owns nothing further; take_bytes copies and frees each buffer.
        let [source, pex, function] = std::array::from_fn(|i| unsafe { self.lib.take_bytes(out[i], size[i]) });
        Ok(AuthoredFragment {
            source,
            pex,
            function: String::from_utf8_lossy(&function).into_owned(),
        })
    }
}
