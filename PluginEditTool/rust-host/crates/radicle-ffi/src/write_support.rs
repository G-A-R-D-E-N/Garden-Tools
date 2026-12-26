use std::ffi::{c_char, CStr, CString};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::RadicleLibrary;

impl RadicleLibrary {
    pub(crate) fn symbol<T: Copy>(&self, name: &'static str) -> Result<T> {
        unsafe { crate::load_sym::<T>(&self.inner._library, name) }
            .map_err(|_| RadicleError::UnsupportedCapability { capability: name })
    }
}

pub(crate) struct KeyBuf {
    _owner: CString,
    pub(crate) key: RadicleFormKey,
}

pub(crate) fn key_of(key: FormKeyRef<'_>) -> Result<KeyBuf> {
    let owner = CString::new(key.plugin)?;
    let raw = RadicleFormKey {
        plugin: owner.as_ptr(),
        local_id: key.local_id,
    };
    Ok(KeyBuf { _owner: owner, key: raw })
}

pub(crate) fn opt_key_of(key: Option<FormKeyRef<'_>>) -> Result<(Option<KeyBuf>, RadicleFormKey)> {
    match key {
        Some(k) => {
            let buf = key_of(k)?;
            let raw = buf.key;
            Ok((Some(buf), raw))
        }
        None => Ok((None, RadicleFormKey::default())),
    }
}

pub(crate) fn opt_c(value: Option<&str>) -> Result<Option<CString>> {
    value.map(CString::new).transpose().map_err(RadicleError::from)
}

pub(crate) fn c_ptr(value: &Option<CString>) -> *const c_char {
    value.as_ref().map_or(ptr::null(), |c| c.as_ptr())
}

pub(crate) unsafe fn text_of(ptr: *const c_char) -> Option<String> {
    (!ptr.is_null()).then(|| CStr::from_ptr(ptr).to_string_lossy().into_owned())
}

pub(crate) unsafe fn key_string(raw: RadicleFormKey) -> Result<String> {
    if raw.plugin.is_null() {
        return Err(RadicleError::UnsupportedCapability {
            capability: "created record key",
        });
    }
    Ok(format!(
        "{:06X}:{}",
        raw.local_id,
        CStr::from_ptr(raw.plugin).to_string_lossy()
    ))
}

macro_rules! write_call {
    ($self:expr, $sym:literal, ($($t:ty),*), $($a:expr),*) => {{
        let f: unsafe extern "C" fn(*mut $crate::raw::RadiclePlugin $(, $t)*) -> i32 = $self.lib.symbol($sym)?;
        let status = unsafe { f($self.raw $(, $a)*) };
        $self.lib.check_status(status)
    }};
}

pub(crate) use write_call;

pub(crate) fn key_list(keys: &[FormKeyRef<'_>]) -> Result<(Vec<KeyBuf>, Vec<RadicleFormKey>)> {
    let bufs = keys.iter().map(|k| key_of(*k)).collect::<Result<Vec<_>>>()?;
    let raws = bufs.iter().map(|b| b.key).collect();
    Ok((bufs, raws))
}

pub(crate) fn list_ptr(raws: &[RadicleFormKey]) -> *const RadicleFormKey {
    if raws.is_empty() {
        ptr::null()
    } else {
        raws.as_ptr()
    }
}
