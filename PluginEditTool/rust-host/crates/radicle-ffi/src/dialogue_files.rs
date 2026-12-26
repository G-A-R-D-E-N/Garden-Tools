use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::hkx::AssetStack;
use crate::hkx_raw::RadicleAssetStack;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::read::{ReadError, ReadResult};
use crate::read_raw::FnFindPlugin;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{c_ptr, key_of, opt_c};
use crate::{EnvHandle, PluginHandle, RadicleStatus};

type FnExportDialogue = unsafe extern "C" fn(
    *const RadicleEnv,
    usize,
    *const RadicleFormKey,
    *const RadicleAssetStack,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnImportDialogue =
    unsafe extern "C" fn(*mut RadiclePlugin, *const c_char, i32, *mut *mut u8, *mut usize) -> i32;
type FnInfoVoicePaths = unsafe extern "C" fn(
    *const RadiclePlugin,
    RadicleFormKey,
    *const c_char,
    *const c_char,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;

type FnVoiceLineTexts = unsafe extern "C" fn(*const RadicleEnv, usize, *mut *mut u8, *mut usize) -> i32;

impl EnvHandle {
    pub fn voice_line_texts(&self, plugin: &str) -> ReadResult<String> {
        let find: FnFindPlugin = self.lib.symbol("radicle_env_find_plugin")?;
        let texts: FnVoiceLineTexts = self.lib.symbol("radicle_env_voice_line_texts")?;
        let name = CString::new(plugin)?;
        let mut index = 0usize;
        let status = unsafe { find(self.raw, name.as_ptr(), &mut index) };
        if status == RadicleStatus::NotFound as i32 {
            return Err(ReadError::PluginNotLoaded(plugin.to_string()));
        }
        self.lib.check_status(status)?;
        Ok(self.lib.out_string(|bytes, size| unsafe { texts(self.raw, index, bytes, size) })?)
    }

    /// `{"plugin","text","rows","missingVoice","lines"}`; `quest` is `None` for the whole plugin.
    pub fn export_dialogue(
        &self,
        plugin: &str,
        quest: Option<FormKeyRef<'_>>,
        assets: &AssetStack,
    ) -> ReadResult<String> {
        let find: FnFindPlugin = self.lib.symbol("radicle_env_find_plugin")?;
        let export: FnExportDialogue = self.lib.symbol("radicle_env_export_dialogue")?;
        let name = CString::new(plugin)?;
        let mut index = 0usize;
        let status = unsafe { find(self.raw, name.as_ptr(), &mut index) };
        if status == RadicleStatus::NotFound as i32 {
            return Err(ReadError::PluginNotLoaded(plugin.to_string()));
        }
        self.lib.check_status(status)?;
        let quest = quest.map(key_of).transpose()?;
        let quest_ptr = quest.as_ref().map_or(std::ptr::null(), |buf| &buf.key as *const _);
        Ok(self.lib.out_string(|bytes, size| unsafe {
            export(self.raw, index, quest_ptr, assets.as_ptr(), std::ptr::null(), bytes, size)
        })?)
    }
}

impl PluginHandle {
    /// With `apply` false the plugin is not changed and the report only previews.
    pub fn import_dialogue(&mut self, text: &str, apply: bool) -> Result<String> {
        let import: FnImportDialogue = self.lib.symbol("radicle_plugin_import_dialogue")?;
        let text = CString::new(text)?;
        self.lib
            .out_string(|bytes, size| unsafe { import(self.raw, text.as_ptr(), i32::from(apply), bytes, size) })
    }

    pub fn info_voice_paths(
        &self,
        info: FormKeyRef<'_>,
        voice_type: &str,
        language: Option<&str>,
        extension: Option<&str>,
    ) -> Result<String> {
        let paths: FnInfoVoicePaths = self.lib.symbol("radicle_plugin_info_voice_paths")?;
        let key = key_of(info)?;
        let voice_type = CString::new(voice_type)?;
        let (language, extension) = (opt_c(language)?, opt_c(extension)?);
        self.lib.out_string(|bytes, size| unsafe {
            paths(self.raw, key.key, voice_type.as_ptr(), c_ptr(&language), c_ptr(&extension), bytes, size)
        })
    }
}
