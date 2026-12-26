use std::ffi::CString;
use std::ptr;

pub(crate) use crate::audio_raw::AudioToolFns;
use crate::{RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DecodedPcm {
    pub pcm: Vec<u8>,
    pub sample_rate: u32,
    pub channels: u16,
    pub bits_per_sample: u16,
    pub container: &'static str,
    pub bad_packets: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FuzParts {
    pub lip: Vec<u8>,
    pub xwm: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct GeneratedLip {
    pub lip: Vec<u8>,
    pub frame_count: u32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct LipFrames {
    pub frame_count: u32,
    pub preroll_frames: i32,
    pub phoneme_count: u32,
    pub modifier_count: u32,
    pub weights: Vec<f32>,
}

impl DecodedPcm {
    pub fn duration_seconds(&self) -> f64 {
        let frame_bytes = u64::from(self.channels) * u64::from(self.bits_per_sample / 8);
        if frame_bytes == 0 || self.sample_rate == 0 {
            return 0.0;
        }
        self.pcm.len() as f64 / (frame_bytes * u64::from(self.sample_rate)) as f64
    }
}

impl RadicleLibrary {
    fn audio_tool_fns(&self) -> Result<&AudioToolFns> {
        self.inner
            .audio_tools
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_sound",
            })
    }

    pub fn audio_decode_pcm(&self, bytes: &[u8]) -> Result<DecodedPcm> {
        let fns = self
            .assets_fns()
            .audio
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_sound",
            })?;
        let mut pcm: *mut u8 = ptr::null_mut();
        let mut pcm_size: usize = 0;
        let mut sample_rate: u32 = 0;
        let mut channels: u16 = 0;
        let mut bits: u16 = 0;
        let mut container: i32 = 0;
        let mut bad_packets: usize = 0;
        let status = unsafe {
            (fns.decode_sound)(
                bytes.as_ptr(),
                bytes.len(),
                &mut pcm,
                &mut pcm_size,
                &mut sample_rate,
                &mut channels,
                &mut bits,
                &mut container,
                &mut bad_packets,
            )
        };
        self.check_status(status)?;
        Ok(DecodedPcm {
            pcm: unsafe { self.take_bytes(pcm, pcm_size) },
            sample_rate,
            channels,
            bits_per_sample: bits,
            container: match container {
                0 => "wav",
                1 => "xwma",
                2 => "fuz",
                _ => "unknown",
            },
            bad_packets,
        })
    }

    /// A PCM WAV file holding `pcm`; 8 or 16 bit samples only.
    pub fn audio_pcm_to_wav(
        &self,
        pcm: &[u8],
        sample_rate: u32,
        channels: u16,
        bits_per_sample: u16,
    ) -> Result<Vec<u8>> {
        let func = self.audio_tool_fns()?.pcm_to_wav.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_audio_pcm_to_wav",
        })?;
        let mut wav: *mut u8 = ptr::null_mut();
        let mut size: usize = 0;
        let status = unsafe {
            func(
                pcm.as_ptr(),
                pcm.len(),
                sample_rate,
                channels,
                bits_per_sample,
                &mut wav,
                &mut size,
            )
        };
        self.check_status(status)?;
        Ok(unsafe { self.take_bytes(wav, size) })
    }

    pub fn audio_is_pcm_wav(&self, bytes: &[u8]) -> Result<bool> {
        let func = self.audio_tool_fns()?.is_pcm_wav.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_audio_is_pcm_wav",
        })?;
        let mut is_pcm = 0;
        let status = unsafe { func(bytes.as_ptr(), bytes.len(), &mut is_pcm) };
        self.check_status(status)?;
        Ok(is_pcm != 0)
    }

    pub fn audio_decode_xwma(&self, bytes: &[u8]) -> Result<DecodedPcm> {
        let fns = self.audio_tool_fns()?;
        let mut pcm: *mut u8 = ptr::null_mut();
        let mut pcm_size: usize = 0;
        let mut sample_rate: u32 = 0;
        let mut channels: u16 = 0;
        let mut bad_packets: usize = 0;
        let status = unsafe {
            (fns.decode_xwma)(
                bytes.as_ptr(),
                bytes.len(),
                &mut pcm,
                &mut pcm_size,
                &mut sample_rate,
                &mut channels,
                &mut bad_packets,
            )
        };
        self.check_status(status)?;
        Ok(DecodedPcm {
            pcm: unsafe { self.take_bytes(pcm, pcm_size) },
            sample_rate,
            channels,
            bits_per_sample: 16,
            container: "xwma",
            bad_packets,
        })
    }

    pub fn audio_pack_fuz(&self, lip: &[u8], xwm: &[u8]) -> Result<Vec<u8>> {
        let fns = self.audio_tool_fns()?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        let status = unsafe {
            (fns.pack_fuz)(
                lip.as_ptr(),
                lip.len(),
                xwm.as_ptr(),
                xwm.len(),
                &mut out,
                &mut out_size,
            )
        };
        self.check_status(status)?;
        Ok(unsafe { self.take_bytes(out, out_size) })
    }

    pub fn audio_unpack_fuz(&self, fuz: &[u8]) -> Result<FuzParts> {
        let fns = self.audio_tool_fns()?;
        let mut lip: *mut u8 = ptr::null_mut();
        let mut lip_size: usize = 0;
        let mut xwm: *mut u8 = ptr::null_mut();
        let mut xwm_size: usize = 0;
        let status = unsafe {
            (fns.unpack_fuz)(
                fuz.as_ptr(),
                fuz.len(),
                &mut lip,
                &mut lip_size,
                &mut xwm,
                &mut xwm_size,
            )
        };
        self.check_status(status)?;
        Ok(FuzParts {
            lip: unsafe { self.take_bytes(lip, lip_size) },
            xwm: unsafe { self.take_bytes(xwm, xwm_size) },
        })
    }

    pub fn audio_generate_lip(&self, wav: &[u8], text: &str) -> Result<GeneratedLip> {
        let fns = self.audio_tool_fns()?;
        let c_text = CString::new(text)?;
        let mut lip: *mut u8 = ptr::null_mut();
        let mut lip_size: usize = 0;
        let mut frame_count: u32 = 0;
        let status = unsafe {
            (fns.generate_lip)(
                wav.as_ptr(),
                wav.len(),
                c_text.as_ptr(),
                &mut lip,
                &mut lip_size,
                &mut frame_count,
            )
        };
        self.check_status(status)?;
        Ok(GeneratedLip {
            lip: unsafe { self.take_bytes(lip, lip_size) },
            frame_count,
        })
    }

    pub fn audio_decode_lip(&self, bytes: &[u8]) -> Result<LipFrames> {
        let fns = self.audio_tool_fns()?;
        let (decode, free) = match (fns.decode_lip, fns.free_floats) {
            (Some(a), Some(b)) => (a, b),
            _ => {
                return Err(RadicleError::UnsupportedCapability {
                    capability: "radicle_audio_decode_lip",
                })
            }
        };
        let mut frame_count: u32 = 0;
        let mut preroll: i32 = 0;
        let mut phonemes: u32 = 0;
        let mut modifiers: u32 = 0;
        let mut weights: *mut f32 = ptr::null_mut();
        let mut weight_count: usize = 0;
        let status = unsafe {
            decode(
                bytes.as_ptr(),
                bytes.len(),
                &mut frame_count,
                &mut preroll,
                &mut phonemes,
                &mut modifiers,
                &mut weights,
                &mut weight_count,
            )
        };
        self.check_status(status)?;
        let values = if weights.is_null() {
            Vec::new()
        } else {
            let copy = unsafe { std::slice::from_raw_parts(weights, weight_count) }.to_vec();
            unsafe { free(weights) };
            copy
        };
        Ok(LipFrames {
            frame_count,
            preroll_frames: preroll,
            phoneme_count: phonemes,
            modifier_count: modifiers,
            weights: values,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pcm_to_wav_writes_a_riff_header_matching_the_samples() {
        let Ok(dll_path) = std::env::var("RADICLE_DLL_PATH") else { return };
        let lib = RadicleLibrary::load(dll_path).expect("RADICLE_DLL_PATH must load");
        let wav = lib.audio_pcm_to_wav(&[1, 2, 3, 4], 22050, 1, 16).unwrap();
        assert_eq!(&wav[0..4], b"RIFF");
        assert_eq!(u32::from_le_bytes(wav[4..8].try_into().unwrap()), 40);
        assert_eq!(&wav[8..16], b"WAVEfmt ");
        assert_eq!(u32::from_le_bytes(wav[24..28].try_into().unwrap()), 22050);
        assert_eq!(u32::from_le_bytes(wav[28..32].try_into().unwrap()), 44100);
        assert_eq!(&wav[36..40], b"data");
        assert_eq!(u32::from_le_bytes(wav[40..44].try_into().unwrap()), 4);
        assert_eq!(&wav[44..], &[1, 2, 3, 4]);
    }

    #[test]
    fn duration_uses_channels_bits_and_rate() {
        let decoded = DecodedPcm {
            pcm: vec![0; 88200],
            sample_rate: 22050,
            channels: 2,
            bits_per_sample: 16,
            container: "wav",
            bad_packets: 0,
        };
        assert!((decoded.duration_seconds() - 1.0).abs() < 1e-9);
        let empty = DecodedPcm {
            sample_rate: 0,
            ..decoded
        };
        assert_eq!(empty.duration_seconds(), 0.0);
    }
}
