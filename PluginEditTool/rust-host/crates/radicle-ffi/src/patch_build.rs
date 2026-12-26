use std::ffi::{c_char, CString};
use std::path::Path;

use crate::error::Result;
use crate::hkx::AssetStack;
use crate::hkx_raw::RadicleAssetStack;
use crate::raw;
use crate::{path_to_cstring, EnvHandle, PluginHandle};

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct ListMergeCounts {
    pub merged: usize,
    pub unchanged: usize,
}

type MergedPatchFn = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *mut raw::RadiclePlugin,
    *const *const c_char,
    usize,
    i32,
    *mut *mut u8,
    *mut usize,
) -> i32;

type LoadCopyStringsFn =
    unsafe extern "C" fn(*const raw::RadicleEnv, *const c_char, *const RadicleAssetStack) -> i32;

type ListMergeFn = unsafe extern "C" fn(
    *const raw::RadicleEnv,
    *const c_char,
    *const c_char,
    *const c_char,
    *mut ListMergeCounts,
) -> i32;

impl EnvHandle {
    /// JSON report. `apply` false previews and leaves `patch` untouched; no sources means every plugin but the patch.
    pub fn merged_patch(&self, patch: &mut PluginHandle, sources: &[String], apply: bool) -> Result<String> {
        self.run_merged_patch("radicle_env_merged_patch", patch, sources, apply)
    }

    /// As `merged_patch`, but merges list contents; a list `patch` already holds is rewritten.
    pub fn full_merged_patch(&self, patch: &mut PluginHandle, sources: &[String], apply: bool) -> Result<String> {
        self.run_merged_patch("radicle_env_full_merged_patch", patch, sources, apply)
    }

    /// Keeps the localized plugins' string tables on the environment for the patch builders.
    pub fn load_copy_strings(&self, language: &str, assets: &AssetStack) -> Result<()> {
        let func: LoadCopyStringsFn = self.lib.symbol("radicle_env_load_copy_strings")?;
        let c_language = CString::new(language)?;
        let status = unsafe { func(self.raw, c_language.as_ptr(), assets.as_ptr()) };
        self.lib.check_status(status)
    }

    fn run_merged_patch(
        &self,
        symbol: &'static str,
        patch: &mut PluginHandle,
        sources: &[String],
        apply: bool,
    ) -> Result<String> {
        let func: MergedPatchFn = self.lib.symbol(symbol)?;
        let names = sources
            .iter()
            .map(|name| CString::new(name.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let ptrs: Vec<*const c_char> = names.iter().map(|name| name.as_ptr()).collect();
        self.lib.out_string(|bytes, size| unsafe {
            func(self.raw, patch.raw, ptrs.as_ptr(), ptrs.len(), i32::from(apply), bytes, size)
        })
    }

    /// Writes `output_path` only when `merged` is above zero.
    pub fn build_list_merge_patch(&self, signature: &str, patch_name: &str, output_path: &Path) -> Result<ListMergeCounts> {
        let func: ListMergeFn = self.lib.symbol("radicle_env_build_list_merge_patch")?;
        let c_signature = CString::new(signature)?;
        let c_patch = CString::new(patch_name)?;
        let c_output = path_to_cstring(output_path)?;
        let mut counts = ListMergeCounts::default();
        let status = unsafe {
            func(self.raw, c_signature.as_ptr(), c_patch.as_ptr(), c_output.as_ptr(), &mut counts)
        };
        self.lib.check_status(status)?;
        Ok(counts)
    }
}
