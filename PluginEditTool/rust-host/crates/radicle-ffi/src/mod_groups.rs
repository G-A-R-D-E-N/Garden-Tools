use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::raw;
use crate::{EnvHandle, RadicleLibrary};

pub const MOD_GROUP_CRC_ADD: u32 = 1;
pub const MOD_GROUP_CRC_UPDATE: u32 = 2;

type DescribeFn =
    unsafe extern "C" fn(*const raw::RadicleEnv, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FromRowsFn = unsafe extern "C" fn(*const c_char, *mut *mut u8, *mut usize) -> i32;
type ImportFn = unsafe extern "C" fn(
    *const c_char,
    i32,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut usize,
) -> i32;
type UpdateCrcsFn = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *const c_char,
    *const c_char,
    u32,
    *mut *mut u8,
    *mut usize,
    *mut usize,
) -> i32;

impl EnvHandle {
    pub fn describe_mod_groups(&self, stored_json: &str) -> Result<String> {
        let func: DescribeFn = self.lib.symbol("radicle_env_describe_mod_groups")?;
        let stored = CString::new(stored_json)?;
        self.lib
            .out_string(|bytes, size| unsafe { func(self.raw, stored.as_ptr(), bytes, size) })
    }

    /// Returns the stored array and how many groups changed; an empty name means every stored group.
    pub fn update_mod_group_crcs(&self, stored_json: &str, name: &str, mode: u32) -> Result<(String, usize)> {
        let func: UpdateCrcsFn = self.lib.symbol("radicle_env_update_mod_group_crcs")?;
        let stored = CString::new(stored_json)?;
        let c_name = CString::new(name)?;
        let mut changed = 0usize;
        let json = self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, stored.as_ptr(), c_name.as_ptr(), mode, bytes, size, &mut changed)
        })?;
        Ok((json, changed))
    }
}

impl RadicleLibrary {
    pub fn mod_groups_stored_from_rows(&self, rows_json: &str) -> Result<String> {
        let func: FromRowsFn = self.symbol("radicle_mod_groups_stored_from_rows")?;
        let rows = CString::new(rows_json)?;
        self.out_string(|bytes, size| unsafe { func(rows.as_ptr(), bytes, size) })
    }

    /// Returns the stored array and how many groups the text held.
    pub fn mod_groups_import(&self, text: &str, replace: bool, stored_json: &str) -> Result<(String, usize)> {
        let func: ImportFn = self.symbol("radicle_mod_groups_import")?;
        let c_text = CString::new(text)?;
        let stored = CString::new(stored_json)?;
        let mut imported = 0usize;
        let json = self.out_string(|bytes, size| unsafe {
            func(c_text.as_ptr(), i32::from(replace), stored.as_ptr(), bytes, size, &mut imported)
        })?;
        Ok((json, imported))
    }
}
