use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::raw::RadiclePlugin;
use crate::read::cstr;
use crate::string_edit::{RadicleTranslationDictionary, TranslationDictionary};
use crate::PluginHandle;

type FnPage = unsafe extern "C" fn(
    *const RadiclePlugin,
    *const RadiclePlugin,
    *const c_char,
    *const c_char,
    *const c_char,
    *const c_char,
    usize,
    usize,
    *const c_char,
    *const RadicleTranslationDictionary,
    *mut *mut c_char,
) -> i32;
type FnTextFree = unsafe extern "C" fn(*mut c_char);

#[derive(Debug, Clone, Default)]
pub struct TranslationQuery {
    pub source_language: String,
    pub target_language: String,
    pub filter: String,
    pub state: String,
    pub offset: usize,
    pub limit: usize,
    pub format: String,
}

impl PluginHandle {
    /// One page of translatable text as JSON; a localized plugin needs its string tables loaded first.
    pub fn translation_page(
        &self,
        target: Option<&PluginHandle>,
        query: &TranslationQuery,
        dictionary: Option<&TranslationDictionary>,
    ) -> Result<String> {
        let page: FnPage = self.lib.symbol("radicle_plugin_translation_page_suggested")?;
        let free: FnTextFree = self.lib.symbol("radicle_free_text")?;
        let source_language = CString::new(query.source_language.as_str())?;
        let target_language = CString::new(query.target_language.as_str())?;
        let filter = CString::new(query.filter.as_str())?;
        let state = CString::new(query.state.as_str())?;
        let format = CString::new(query.format.as_str())?;
        let mut json: *mut c_char = ptr::null_mut();
        let status = unsafe {
            page(
                self.raw,
                target.map_or(ptr::null(), |t| t.raw.cast_const()),
                source_language.as_ptr(),
                target_language.as_ptr(),
                filter.as_ptr(),
                state.as_ptr(),
                query.offset,
                query.limit,
                format.as_ptr(),
                dictionary.map_or(ptr::null(), |d| d.raw.cast_const()),
                &mut json,
            )
        };
        self.lib.check_status(status)?;
        let out = unsafe { cstr(json) };
        unsafe { free(json) };
        Ok(out)
    }
}
