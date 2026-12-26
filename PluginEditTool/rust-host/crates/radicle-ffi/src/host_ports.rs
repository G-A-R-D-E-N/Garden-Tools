use std::ffi::{c_char, CString};
use std::sync::atomic::AtomicU64;

use crate::error::Result;
use crate::hkx::AssetStack;
use crate::hkx_raw::RadicleAssetStack;
use crate::raw::RadicleEnv;
use crate::{EnvHandle, RadicleLibrary};

type FnFindText = unsafe extern "C" fn(
    *const RadicleEnv,
    *const c_char,
    usize,
    *const RadicleAssetStack,
    *const c_char,
    *const u64,
    u64,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnDialogueLip = unsafe extern "C" fn(
    *const c_char,
    f64,
    *const u8,
    usize,
    *mut *mut u8,
    *mut usize,
    *mut u32,
    *mut f64,
    *mut i32,
) -> i32;
type FnInspectBehavior = unsafe extern "C" fn(*const u8, usize, usize, *mut *mut u8, *mut usize) -> i32;

#[derive(Debug, Clone, PartialEq)]
pub struct DialogueLip {
    pub lip: Vec<u8>,
    pub frame_count: u32,
    pub seconds: f64,
    pub source: &'static str,
}

impl EnvHandle {
    /// The search stops once `cancelled_through` reaches a nonzero `search_id`.
    pub fn find_text(
        &self,
        text: &str,
        limit: usize,
        assets: &AssetStack,
        language: &str,
        cancelled_through: &AtomicU64,
        search_id: u64,
    ) -> Result<String> {
        let find: FnFindText = self.lib.symbol("radicle_env_find_text")?;
        let (text, language) = (CString::new(text)?, CString::new(language)?);
        self.lib.out_string(|bytes, size| unsafe {
            find(
                self.raw,
                text.as_ptr(),
                limit,
                assets.as_ptr(),
                language.as_ptr(),
                cancelled_through.as_ptr(),
                search_id,
                bytes,
                size,
            )
        })
    }
}

impl RadicleLibrary {
    /// The length is `seconds` when above 0, else the WAV's, else estimated from the text.
    pub fn audio_generate_dialogue_lip(&self, text: &str, seconds: f64, wav: &[u8]) -> Result<DialogueLip> {
        let generate: FnDialogueLip = self.symbol("radicle_audio_generate_dialogue_lip")?;
        let text = CString::new(text)?;
        let (mut frame_count, mut length, mut source) = (0u32, 0f64, 0i32);
        let lip = self.out_bytes(|bytes, size| unsafe {
            generate(
                text.as_ptr(),
                seconds,
                wav.as_ptr(),
                wav.len(),
                bytes,
                size,
                &mut frame_count,
                &mut length,
                &mut source,
            )
        })?;
        let source = match source {
            0 => "requested",
            1 => "wav",
            _ => "estimated",
        };
        Ok(DialogueLip { lip, frame_count, seconds: length, source })
    }

    pub fn hkx_inspect_behavior(&self, bytes: &[u8], limit: usize) -> Result<String> {
        let inspect: FnInspectBehavior = self.symbol("radicle_hkx_inspect_behavior")?;
        self.out_string(|out, size| unsafe { inspect(bytes.as_ptr(), bytes.len(), limit, out, size) })
    }
}
