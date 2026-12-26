use std::ffi::{c_char, CStr};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::{RadicleLibrary, RadicleStatus};

const MAX_ITEMS: usize = 100_000;

pub(crate) unsafe fn take_vec<T: Copy>(
    ptr: *mut T,
    count: usize,
    free: unsafe extern "C" fn(*mut T),
) -> Vec<T> {
    if ptr.is_null() {
        return Vec::new();
    }
    let out = if count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(ptr, count).to_vec()
    };
    free(ptr);
    out
}

pub(crate) fn invalid(detail: impl Into<String>) -> RadicleError {
    RadicleError::Api {
        status: RadicleStatus::InvalidArgument,
        detail: detail.into(),
    }
}

pub(crate) fn within_item_limit(count: usize) -> Result<usize> {
    if count > MAX_ITEMS {
        return Err(invalid(format!("native item count {count} exceeds the {MAX_ITEMS} item limit")));
    }
    Ok(count)
}

pub(crate) fn not_found_as_default<T: Default>(result: Result<T>) -> Result<T> {
    match result {
        Err(RadicleError::Api {
            status: RadicleStatus::NotFound,
            ..
        }) => Ok(T::default()),
        other => other,
    }
}

pub(crate) unsafe fn text(ptr: *const c_char) -> String {
    if ptr.is_null() {
        String::new()
    } else {
        CStr::from_ptr(ptr).to_string_lossy().into_owned()
    }
}

impl RadicleLibrary {
    pub(crate) fn out_bytes(&self, call: impl FnOnce(*mut *mut u8, *mut usize) -> i32) -> Result<Vec<u8>> {
        let mut bytes: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = call(&mut bytes, &mut size);
        if let Err(err) = self.check_status(status) {
            unsafe { self.free_bytes_raw(bytes) };
            return Err(err);
        }
        Ok(unsafe { self.take_bytes(bytes, size) })
    }

    pub(crate) fn out_string(&self, call: impl FnOnce(*mut *mut u8, *mut usize) -> i32) -> Result<String> {
        self.out_bytes(call)
            .map(|b| String::from_utf8_lossy(&b).into_owned())
    }

    pub(crate) fn out_vec<T: Copy>(
        &self,
        free: unsafe extern "C" fn(*mut T),
        call: impl FnOnce(*mut *mut T, *mut usize) -> i32,
    ) -> Result<Vec<T>> {
        let mut values: *mut T = ptr::null_mut();
        let mut count = 0usize;
        let status = call(&mut values, &mut count);
        match self.check_status(status) {
            Ok(()) => Ok(unsafe { take_vec(values, count, free) }),
            Err(err) => {
                if !values.is_null() {
                    unsafe { free(values) };
                }
                Err(err)
            }
        }
    }
}
