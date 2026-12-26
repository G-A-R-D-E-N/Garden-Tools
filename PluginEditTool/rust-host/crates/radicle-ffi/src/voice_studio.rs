use std::ffi::{c_char, c_void, CString};

use crate::audio::GeneratedLip;
use crate::hkx::AssetStack;
use crate::host_ports::DialogueLip;
use crate::{RadicleLibrary, Result};

type FnCatalog = unsafe extern "C" fn(*mut *mut u8, *mut usize) -> i32;
type FnApplyEffects = unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnMonitor = unsafe extern "C" fn(
    *const u8,
    usize,
    u32,
    u64,
    u32,
    *const c_char,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnGestureLip = unsafe extern "C" fn(
    *const c_void,
    *const u8,
    usize,
    *const c_char,
    *const u8,
    usize,
    i32,
    *mut *mut u8,
    *mut usize,
    *mut u32,
) -> i32;
type FnGunFire =
    unsafe extern "C" fn(*const u8, usize, *const c_char, *mut *mut u8, *mut usize, *mut *mut u8, *mut usize) -> i32;
type FnLaser = unsafe extern "C" fn(
    *const u8,
    usize,
    *const c_char,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
    *mut *mut u8,
    *mut usize,
) -> i32;
type FnListVoiceFiles =
    unsafe extern "C" fn(*const c_void, *const c_char, *const c_char, *mut *mut u8, *mut usize) -> i32;
type FnLip = unsafe extern "C" fn(
    *const u8,
    usize,
    *const c_char,
    *const u8,
    usize,
    *mut *mut u8,
    *mut usize,
    *mut u32,
) -> i32;
type FnDialogueLip = unsafe extern "C" fn(
    *const c_char,
    f64,
    *const u8,
    usize,
    *const u8,
    usize,
    *mut *mut u8,
    *mut usize,
    *mut u32,
    *mut f64,
    *mut i32,
) -> i32;

struct Output {
    bytes: *mut u8,
    size: usize,
}

impl Output {
    fn empty() -> Self {
        Self { bytes: std::ptr::null_mut(), size: 0 }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct GunFireSounds {
    pub fire_loop: Vec<u8>,
    pub tail: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LaserSounds {
    pub start: Vec<u8>,
    pub beam_loop: Vec<u8>,
    pub end: Vec<u8>,
}

impl RadicleLibrary {
    pub fn audio_effect_catalog(&self) -> Result<String> {
        let catalog: FnCatalog = self.symbol("radicle_audio_effect_catalog")?;
        self.out_string(|bytes, size| unsafe { catalog(bytes, size) })
    }

    pub fn audio_apply_effects(&self, sound: &[u8], chain_json: &str) -> Result<Vec<u8>> {
        let apply: FnApplyEffects = self.symbol("radicle_audio_apply_effects")?;
        let chain = CString::new(chain_json)?;
        self.out_bytes(|bytes, size| unsafe { apply(sound.as_ptr(), sound.len(), chain.as_ptr(), bytes, size) })
    }

    pub fn audio_monitor_effects(
        &self,
        history: &[u8],
        sample_rate: u32,
        first_frame: u64,
        block_frames: u32,
        chain_json: &str,
    ) -> Result<Vec<u8>> {
        let monitor: FnMonitor = self.symbol("radicle_audio_monitor_effects")?;
        let chain = CString::new(chain_json)?;
        self.out_bytes(|bytes, size| unsafe {
            let (pcm, length) = (history.as_ptr(), history.len());
            monitor(pcm, length, sample_rate, first_frame, block_frames, chain.as_ptr(), bytes, size)
        })
    }

    pub fn audio_generate_gun_fire(&self, shot: &[u8], params_json: &str) -> Result<GunFireSounds> {
        let generate: FnGunFire = self.symbol("radicle_audio_generate_gun_fire")?;
        let params = CString::new(params_json)?;
        let (mut fire_loop, mut tail) = (Output::empty(), Output::empty());
        let status = unsafe {
            generate(
                shot.as_ptr(),
                shot.len(),
                params.as_ptr(),
                &mut fire_loop.bytes,
                &mut fire_loop.size,
                &mut tail.bytes,
                &mut tail.size,
            )
        };
        if let Err(err) = self.check_status(status) {
            unsafe {
                let _ = self.take_bytes(fire_loop.bytes, fire_loop.size);
                let _ = self.take_bytes(tail.bytes, tail.size);
            }
            return Err(err);
        }
        Ok(GunFireSounds {
            fire_loop: unsafe { self.take_bytes(fire_loop.bytes, fire_loop.size) },
            tail: unsafe { self.take_bytes(tail.bytes, tail.size) },
        })
    }

    pub fn audio_generate_laser(&self, source: &[u8], params_json: &str) -> Result<LaserSounds> {
        let generate: FnLaser = self.symbol("radicle_audio_generate_laser")?;
        let params = CString::new(params_json)?;
        let (mut start, mut beam_loop, mut end) = (Output::empty(), Output::empty(), Output::empty());
        let status = unsafe {
            generate(
                source.as_ptr(),
                source.len(),
                params.as_ptr(),
                &mut start.bytes,
                &mut start.size,
                &mut beam_loop.bytes,
                &mut beam_loop.size,
                &mut end.bytes,
                &mut end.size,
            )
        };
        if let Err(err) = self.check_status(status) {
            unsafe {
                let _ = self.take_bytes(start.bytes, start.size);
                let _ = self.take_bytes(beam_loop.bytes, beam_loop.size);
                let _ = self.take_bytes(end.bytes, end.size);
            }
            return Err(err);
        }
        Ok(LaserSounds {
            start: unsafe { self.take_bytes(start.bytes, start.size) },
            beam_loop: unsafe { self.take_bytes(beam_loop.bytes, beam_loop.size) },
            end: unsafe { self.take_bytes(end.bytes, end.size) },
        })
    }

    pub fn audio_list_voice_files(
        &self,
        assets: &AssetStack,
        query_json: &str,
        lines_json: Option<&str>,
    ) -> Result<String> {
        let list: FnListVoiceFiles = self.symbol("radicle_audio_list_voice_files")?;
        let query = CString::new(query_json)?;
        let lines = lines_json.map(CString::new).transpose()?;
        let lines = lines.as_ref().map_or(std::ptr::null(), |text| text.as_ptr());
        self.out_string(|bytes, size| unsafe { list(assets.as_ptr().cast(), query.as_ptr(), lines, bytes, size) })
    }

    pub fn audio_generate_lip_with_pronunciations(
        &self,
        wav: &[u8],
        text: &str,
        dictionary: &[u8],
    ) -> Result<GeneratedLip> {
        let generate: FnLip = self.symbol("radicle_audio_generate_lip_with_pronunciations")?;
        let text = CString::new(text)?;
        let mut frame_count = 0u32;
        let lip = self.out_bytes(|bytes, size| unsafe {
            generate(
                wav.as_ptr(),
                wav.len(),
                text.as_ptr(),
                dictionary.as_ptr(),
                dictionary.len(),
                bytes,
                size,
                &mut frame_count,
            )
        })?;
        Ok(GeneratedLip { lip, frame_count })
    }

    pub fn audio_generate_gesture_lip(
        &self,
        assets: &AssetStack,
        wav: &[u8],
        text: &str,
        dictionary: &[u8],
        female: bool,
    ) -> Result<GeneratedLip> {
        let generate: FnGestureLip = self.symbol("radicle_audio_generate_gesture_lip")?;
        let text = CString::new(text)?;
        let mut frame_count = 0u32;
        let lip = self.out_bytes(|bytes, size| unsafe {
            generate(
                assets.as_ptr().cast(),
                wav.as_ptr(),
                wav.len(),
                text.as_ptr(),
                dictionary.as_ptr(),
                dictionary.len(),
                i32::from(female),
                bytes,
                size,
                &mut frame_count,
            )
        })?;
        Ok(GeneratedLip { lip, frame_count })
    }

    pub fn audio_generate_dialogue_lip_with_pronunciations(
        &self,
        text: &str,
        seconds: f64,
        wav: &[u8],
        dictionary: &[u8],
    ) -> Result<DialogueLip> {
        let generate: FnDialogueLip = self.symbol("radicle_audio_generate_dialogue_lip_with_pronunciations")?;
        let text = CString::new(text)?;
        let (mut frame_count, mut length, mut source) = (0u32, 0f64, 0i32);
        let lip = self.out_bytes(|bytes, size| unsafe {
            generate(
                text.as_ptr(),
                seconds,
                wav.as_ptr(),
                wav.len(),
                dictionary.as_ptr(),
                dictionary.len(),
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
}
