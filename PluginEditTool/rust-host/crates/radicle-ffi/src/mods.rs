use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::RadicleLibrary;

type RunFn = unsafe extern "C" fn(*const c_char, *const c_char, *mut *mut u8, *mut usize) -> i32;

impl RadicleLibrary {
    /// One mod manager, archive list or Creation Kit planning operation, JSON in and JSON out.
    pub fn mods_run(&self, op: &str, request_json: &str) -> Result<String> {
        let func: RunFn = self.symbol("radicle_mods_run_json")?;
        let op = CString::new(op)?;
        let request = CString::new(request_json)?;
        self.out_string(|bytes, size| unsafe { func(op.as_ptr(), request.as_ptr(), bytes, size) })
    }
}
