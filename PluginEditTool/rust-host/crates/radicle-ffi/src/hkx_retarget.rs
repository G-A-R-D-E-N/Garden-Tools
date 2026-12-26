use std::ffi::{c_char, CString};

use crate::{RadicleLibrary, Result};

type FnRetarget = unsafe extern "C" fn(
    *const u8,
    usize,
    *const u8,
    usize,
    *const u8,
    usize,
    *const u8,
    usize,
    *const u8,
    usize,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl RadicleLibrary {
    pub fn hkx_retarget(
        &self,
        clip: &[u8],
        source_skeleton: &[u8],
        target_skeleton: &[u8],
        source_pose: &[u8],
        target_pose: &[u8],
        options: &str,
    ) -> Result<(Vec<u8>, String)> {
        let retarget: FnRetarget = self.symbol("radicle_hkx_retarget")?;
        let options = CString::new(options)?;
        self.out_pair(|out, size, report, report_size| unsafe {
            retarget(
                clip.as_ptr(),
                clip.len(),
                source_skeleton.as_ptr(),
                source_skeleton.len(),
                target_skeleton.as_ptr(),
                target_skeleton.len(),
                source_pose.as_ptr(),
                source_pose.len(),
                target_pose.as_ptr(),
                target_pose.len(),
                options.as_ptr(),
                out,
                size,
                report,
                report_size,
            )
        })
    }
}
