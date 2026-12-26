use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::localization::{LocalizationTables, StringSource};
use crate::localization_raw::RadicleLocalizationTables;
use crate::raw::RadiclePlugin;
use crate::read::cstr;
use crate::{PluginHandle, RadicleLibrary};

#[repr(C)]
pub struct RadicleTranslationDictionary {
    _private: [u8; 0],
}

type Tables = RadicleLocalizationTables;
type Plugins = *const *const RadiclePlugin;
type FnSet = unsafe extern "C" fn(*mut Tables, i32, u32, *const c_char, *const c_char) -> i32;
type FnAdd = unsafe extern "C" fn(
    *mut Tables,
    i32,
    *const c_char,
    *const c_char,
    Plugins,
    usize,
    *const *const Tables,
    usize,
    *mut u32,
) -> i32;
type FnRemove = unsafe extern "C" fn(*mut Tables, i32, u32, Plugins, usize) -> i32;
type FnImport =
    unsafe extern "C" fn(*mut Tables, i32, *const c_char, *const c_char, i32, Plugins, usize, *mut usize) -> i32;
type FnApply = unsafe extern "C" fn(
    *mut RadiclePlugin,
    *const c_char,
    *const Tables,
    *mut Tables,
    *const c_char,
    i32,
    i32,
    *mut *mut c_char,
) -> i32;
type FnReserve = unsafe extern "C" fn(*mut Tables, *const *const Tables, usize) -> i32;
type FnDictionaryCreate = unsafe extern "C" fn(*mut *mut RadicleTranslationDictionary) -> i32;
type FnDictionaryDestroy = unsafe extern "C" fn(*mut RadicleTranslationDictionary);
type FnDictionaryAdd = unsafe extern "C" fn(
    *mut RadicleTranslationDictionary,
    *const RadiclePlugin,
    *const RadiclePlugin,
    usize,
    usize,
    *mut *mut c_char,
) -> i32;
type FnScan =
    unsafe extern "C" fn(*const *const c_char, usize, *const c_char, usize, u32, *mut *mut c_char) -> i32;
type FnTextFree = unsafe extern "C" fn(*mut c_char);

fn handles(plugins: &[&PluginHandle]) -> Vec<*const RadiclePlugin> {
    plugins.iter().map(|p| p.raw.cast_const()).collect()
}

impl LocalizationTables {
    pub fn set_string(&mut self, source: StringSource, id: u32, language: &str, text: &str) -> Result<()> {
        let set: FnSet = self.lib.symbol("radicle_localization_tables_set_string")?;
        let language = CString::new(language)?;
        let text = CString::new(text)?;
        self.lib
            .check_status(unsafe { set(self.raw, source as i32, id, language.as_ptr(), text.as_ptr()) })
    }

    /// Adds text under an ID above every ID in these tables, `others` and the plugins' localized fields.
    pub fn add_string(
        &mut self,
        source: StringSource,
        language: &str,
        text: &str,
        plugins: &[&PluginHandle],
        others: &[&LocalizationTables],
    ) -> Result<u32> {
        let add: FnAdd = self.lib.symbol("radicle_localization_tables_add_string")?;
        let language = CString::new(language)?;
        let text = CString::new(text)?;
        let plugins = handles(plugins);
        let others: Vec<*const Tables> = others.iter().map(|t| t.raw.cast_const()).collect();
        let mut id = 0_u32;
        self.lib.check_status(unsafe {
            add(
                self.raw,
                source as i32,
                language.as_ptr(),
                text.as_ptr(),
                plugins.as_ptr(),
                plugins.len(),
                others.as_ptr(),
                others.len(),
                &mut id,
            )
        })?;
        Ok(id)
    }

    /// Later record writes into these tables take IDs above every ID in `others`.
    pub fn reserve_ids(&mut self, others: &[&LocalizationTables]) -> Result<()> {
        let reserve: FnReserve = self.lib.symbol("radicle_localization_tables_reserve_ids")?;
        let others: Vec<*const Tables> = others.iter().map(|t| t.raw.cast_const()).collect();
        self.lib.check_status(unsafe { reserve(self.raw, others.as_ptr(), others.len()) })
    }

    pub fn remove_string(&mut self, source: StringSource, id: u32, plugins: &[&PluginHandle]) -> Result<()> {
        let remove: FnRemove = self.lib.symbol("radicle_localization_tables_remove_string")?;
        let plugins = handles(plugins);
        self.lib
            .check_status(unsafe { remove(self.raw, source as i32, id, plugins.as_ptr(), plugins.len()) })
    }

    pub fn import_strings(
        &mut self,
        source: StringSource,
        language: &str,
        json: &str,
        replace: bool,
        plugins: &[&PluginHandle],
    ) -> Result<usize> {
        let import: FnImport = self.lib.symbol("radicle_localization_tables_import")?;
        let language = CString::new(language)?;
        let json = CString::new(json)?;
        let plugins = handles(plugins);
        let mut rows = 0_usize;
        self.lib.check_status(unsafe {
            import(
                self.raw,
                source as i32,
                language.as_ptr(),
                json.as_ptr(),
                i32::from(replace),
                plugins.as_ptr(),
                plugins.len(),
                &mut rows,
            )
        })?;
        Ok(rows)
    }
}

fn take_json(lib: &RadicleLibrary, status: i32, json: *mut c_char) -> Result<String> {
    let free: FnTextFree = lib.symbol("radicle_free_text")?;
    lib.check_status(status)?;
    let out = unsafe { cstr(json) };
    unsafe { free(json) };
    Ok(out)
}

impl PluginHandle {
    /// Applies translation rows of a localized plugin into `target` without changing the plugin.
    pub fn translation_apply_tables(
        &self,
        rows: &str,
        source: &LocalizationTables,
        target: &mut LocalizationTables,
        target_language: &str,
        fill_untranslated: bool,
        dry_run: bool,
    ) -> Result<String> {
        let tables = (source.raw.cast_const(), target.raw);
        apply_translation(&self.lib, self.raw, rows, tables, target_language, fill_untranslated, dry_run)
    }

    /// Applies translation rows to the text stored inside a plugin that is not localized.
    pub fn translation_apply_inline(&mut self, rows: &str, language: &str, dry_run: bool) -> Result<String> {
        let tables = (ptr::null(), ptr::null_mut());
        apply_translation(&self.lib, self.raw, rows, tables, language, false, dry_run)
    }
}

fn apply_translation(
    lib: &RadicleLibrary,
    plugin: *mut RadiclePlugin,
    rows: &str,
    (source, target): (*const Tables, *mut Tables),
    target_language: &str,
    fill_untranslated: bool,
    dry_run: bool,
) -> Result<String> {
    let apply: FnApply = lib.symbol("radicle_plugin_translation_apply")?;
    let rows = CString::new(rows)?;
    let language = CString::new(target_language)?;
    let mut json: *mut c_char = ptr::null_mut();
    let status = unsafe {
        apply(
            plugin,
            rows.as_ptr(),
            source,
            target,
            language.as_ptr(),
            i32::from(fill_untranslated),
            i32::from(dry_run),
            &mut json,
        )
    };
    take_json(lib, status, json)
}

pub struct TranslationDictionary {
    lib: RadicleLibrary,
    pub(crate) raw: *mut RadicleTranslationDictionary,
}

unsafe impl Send for TranslationDictionary {}

impl TranslationDictionary {
    pub fn create(lib: &RadicleLibrary) -> Result<Self> {
        let create: FnDictionaryCreate = lib.symbol("radicle_translation_dictionary_create")?;
        let mut raw = ptr::null_mut();
        lib.check_status(unsafe { create(&mut raw) })?;
        Ok(Self { lib: lib.clone(), raw })
    }

    /// Both plugins need their string tables loaded when localized.
    pub fn add(&mut self, source: &PluginHandle, target: &PluginHandle, offset: usize, limit: usize) -> Result<String> {
        let add: FnDictionaryAdd = self.lib.symbol("radicle_translation_dictionary_add")?;
        let mut json: *mut c_char = ptr::null_mut();
        let status = unsafe { add(self.raw, source.raw, target.raw, offset, limit, &mut json) };
        take_json(&self.lib, status, json)
    }
}

impl Drop for TranslationDictionary {
    fn drop(&mut self) {
        if let Ok(destroy) = self.lib.symbol::<FnDictionaryDestroy>("radicle_translation_dictionary_destroy") {
            unsafe { destroy(self.raw) };
        }
    }
}

impl RadicleLibrary {
    pub fn scan_textures_json(
        &self,
        roots: &[String],
        plugin_path: &str,
        limit: usize,
        large_dimension: u32,
    ) -> Result<String> {
        let scan: FnScan = self.symbol("radicle_scan_textures_json")?;
        let roots = roots.iter().map(|r| CString::new(r.as_str())).collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<*const c_char> = roots.iter().map(|r| r.as_ptr()).collect();
        let plugin_path = CString::new(plugin_path)?;
        let mut json: *mut c_char = ptr::null_mut();
        let status = unsafe {
            scan(pointers.as_ptr(), pointers.len(), plugin_path.as_ptr(), limit, large_dimension, &mut json)
        };
        take_json(self, status, json)
    }
}
