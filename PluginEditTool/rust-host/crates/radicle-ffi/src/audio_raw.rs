use std::ffi::c_char;

use libloading::Library;

use crate::try_load_sym;

pub(crate) type FnAudioDecodeXwma = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_pcm: *mut *mut u8,
    out_pcm_size: *mut usize,
    out_sample_rate: *mut u32,
    out_channels: *mut u16,
    out_bad_packets: *mut usize,
) -> i32;
pub(crate) type FnAudioDecodeLip = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_frame_count: *mut u32,
    out_preroll_frames: *mut i32,
    out_phoneme_count: *mut u32,
    out_modifier_count: *mut u32,
    out_weights: *mut *mut f32,
    out_weight_count: *mut usize,
) -> i32;
pub(crate) type FnAudioPackFuz = unsafe extern "C" fn(
    lip_bytes: *const u8,
    lip_size: usize,
    xwm_bytes: *const u8,
    xwm_size: usize,
    out_fuz: *mut *mut u8,
    out_fuz_size: *mut usize,
) -> i32;
pub(crate) type FnAudioUnpackFuz = unsafe extern "C" fn(
    fuz_bytes: *const u8,
    fuz_size: usize,
    out_lip: *mut *mut u8,
    out_lip_size: *mut usize,
    out_xwm: *mut *mut u8,
    out_xwm_size: *mut usize,
) -> i32;
pub(crate) type FnAudioGenerateLip = unsafe extern "C" fn(
    wav_bytes: *const u8,
    wav_size: usize,
    text_utf8: *const c_char,
    out_lip: *mut *mut u8,
    out_lip_size: *mut usize,
    out_frame_count: *mut u32,
) -> i32;
pub(crate) type FnAudioIsPcmWav =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_is_pcm: *mut i32) -> i32;
pub(crate) type FnAudioPcmToWav = unsafe extern "C" fn(
    pcm: *const u8,
    pcm_size: usize,
    sample_rate: u32,
    channels: u16,
    bits_per_sample: u16,
    out_wav: *mut *mut u8,
    out_wav_size: *mut usize,
) -> i32;
pub(crate) type FnFreeFloats = unsafe extern "C" fn(values: *mut f32);

pub(crate) struct AudioToolFns {
    pub(crate) decode_xwma: FnAudioDecodeXwma,
    pub(crate) pack_fuz: FnAudioPackFuz,
    pub(crate) unpack_fuz: FnAudioUnpackFuz,
    pub(crate) generate_lip: FnAudioGenerateLip,
    pub(crate) decode_lip: Option<FnAudioDecodeLip>,
    pub(crate) is_pcm_wav: Option<FnAudioIsPcmWav>,
    pub(crate) pcm_to_wav: Option<FnAudioPcmToWav>,
    pub(crate) free_floats: Option<FnFreeFloats>,
}

impl AudioToolFns {
    pub(crate) fn load(lib: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                decode_xwma: try_load_sym(lib, "radicle_audio_decode_xwma")?,
                pack_fuz: try_load_sym(lib, "radicle_audio_pack_fuz")?,
                unpack_fuz: try_load_sym(lib, "radicle_audio_unpack_fuz")?,
                generate_lip: try_load_sym(lib, "radicle_audio_generate_lip")?,
                decode_lip: try_load_sym(lib, "radicle_audio_decode_lip"),
                is_pcm_wav: try_load_sym(lib, "radicle_audio_is_pcm_wav"),
                pcm_to_wav: try_load_sym(lib, "radicle_audio_pcm_to_wav"),
                free_floats: try_load_sym(lib, "radicle_free_floats"),
            })
        }
    }
}
