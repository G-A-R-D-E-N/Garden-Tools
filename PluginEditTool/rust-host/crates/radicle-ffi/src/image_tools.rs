use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::read::cstr;
use crate::RadicleLibrary;

type FnImage = unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize, *mut *mut c_char) -> i32;
type FnColourReport =
    unsafe extern "C" fn(*const c_char, *const *const c_char, usize, u32, *mut *mut c_char) -> i32;
type FnTextFree = unsafe extern "C" fn(*mut c_char);

pub struct ImageOutput {
    pub bytes: Vec<u8>,
    pub info: String,
}

impl RadicleLibrary {
    pub fn image_process(&self, source: &[u8], request: &str) -> Result<ImageOutput> {
        self.image_call("radicle_image_process", source, request)
    }

    pub fn image_palette(&self, source: &[u8], request: &str) -> Result<ImageOutput> {
        self.image_call("radicle_image_palette", source, request)
    }

    pub fn image_colour_report_json(&self, archive: Option<&str>, paths: &[String], top: u32) -> Result<String> {
        let report: FnColourReport = self.symbol("radicle_image_colour_report_json")?;
        let free: FnTextFree = self.symbol("radicle_free_text")?;
        let paths = paths.iter().map(|p| CString::new(p.as_str())).collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<*const c_char> = paths.iter().map(|p| p.as_ptr()).collect();
        let archive = archive.map(CString::new).transpose()?;
        let archive_ptr = archive.as_ref().map_or(ptr::null(), |a| a.as_ptr());
        let mut json: *mut c_char = ptr::null_mut();
        let status = unsafe { report(archive_ptr, pointers.as_ptr(), pointers.len(), top, &mut json) };
        self.check_status(status)?;
        let out = unsafe { cstr(json) };
        unsafe { free(json) };
        Ok(out)
    }

    fn image_call(&self, name: &'static str, source: &[u8], request: &str) -> Result<ImageOutput> {
        let call: FnImage = self.symbol(name)?;
        let free: FnTextFree = self.symbol("radicle_free_text")?;
        let request = CString::new(request)?;
        let mut bytes: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let mut info: *mut c_char = ptr::null_mut();
        let status = unsafe {
            call(source.as_ptr(), source.len(), request.as_ptr(), &mut bytes, &mut size, &mut info)
        };
        self.check_status(status)?;
        let info_text = unsafe { cstr(info) };
        unsafe { free(info) };
        Ok(ImageOutput { bytes: unsafe { self.take_bytes(bytes, size) }, info: info_text })
    }
}
