//! Editor condition rows, quest script sources and quest checks over the Radicle C ABI.

use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::key_of;
use crate::{raw, EnvHandle, PluginHandle, RadicleLibrary};

type FnConditionsJson = unsafe extern "C" fn(
    *mut raw::RadiclePlugin,
    RadicleFormKey,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnSetConditionsJson = unsafe extern "C" fn(
    *mut raw::RadiclePlugin,
    RadicleFormKey,
    *const c_char,
    *const c_char,
    *mut i32,
) -> i32;
type FnConditionEditorJson = unsafe extern "C" fn(*mut *mut u8, *mut usize) -> i32;
type FnQuestScriptSourceJson = unsafe extern "C" fn(
    *const c_char,
    *const *const c_char,
    usize,
    *const c_char,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnEnvCheckQuest = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *const c_char,
    RadicleFormKey,
    usize,
    *mut *mut u8,
    *mut usize,
) -> i32;

impl PluginHandle {
    pub fn conditions_json(&mut self, record: FormKeyRef<'_>, scope: &str) -> Result<String> {
        let read: FnConditionsJson = self.lib.symbol("radicle_plugin_conditions_json")?;
        let key = key_of(record)?;
        let scope = CString::new(scope)?;
        self.lib.out_string(|bytes, size| unsafe { read(self.raw, key.key, scope.as_ptr(), bytes, size) })
    }

    /// Returns the `radicle_condition_write_status` of a call that did not fail.
    pub fn set_conditions_json(&mut self, record: FormKeyRef<'_>, scope: &str, rows: &str) -> Result<i32> {
        let write: FnSetConditionsJson = self.lib.symbol("radicle_plugin_set_conditions_json")?;
        let key = key_of(record)?;
        let scope = CString::new(scope)?;
        let rows = CString::new(rows)?;
        let mut outcome = 0i32;
        let status = unsafe { write(self.raw, key.key, scope.as_ptr(), rows.as_ptr(), &mut outcome) };
        self.lib.check_status(status)?;
        Ok(outcome)
    }
}

impl RadicleLibrary {
    pub fn condition_editor_json(&self) -> Result<String> {
        let read: FnConditionEditorJson = self.symbol("radicle_condition_editor_json")?;
        self.out_string(|bytes, size| unsafe { read(bytes, size) })
    }

    pub fn quest_script_source_json(
        &self,
        data_dir: &str,
        plugins: &[&str],
        script: &str,
        imports_dir: &str,
    ) -> Result<String> {
        let read: FnQuestScriptSourceJson = self.symbol("radicle_quest_script_source_json")?;
        let data_dir = CString::new(data_dir)?;
        let script = CString::new(script)?;
        let imports_dir = CString::new(imports_dir)?;
        let names = plugins.iter().map(|name| CString::new(*name)).collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<*const c_char> = names.iter().map(|name| name.as_ptr()).collect();
        self.out_string(|bytes, size| unsafe {
            read(data_dir.as_ptr(), pointers.as_ptr(), pointers.len(), script.as_ptr(), imports_dir.as_ptr(), bytes, size)
        })
    }
}

impl EnvHandle {
    pub fn check_quest_json(&self, plugin: &str, quest: FormKeyRef<'_>, limit: usize) -> Result<String> {
        let check: FnEnvCheckQuest = self.lib.symbol("radicle_env_check_quest")?;
        let plugin = CString::new(plugin)?;
        let key = key_of(quest)?;
        self.lib.out_string(|bytes, size| unsafe { check(self.raw, plugin.as_ptr(), key.key, limit, bytes, size) })
    }
}
