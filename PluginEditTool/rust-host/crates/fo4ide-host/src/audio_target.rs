use std::borrow::Cow;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::base64;
use crate::dialogs::{browse_file, browse_folder, browse_save, no_dialogs, open_in_shell, FileDialogs};
use crate::folder_files;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{display, publish, publish_set, radicle_err};

const MAX_SOURCE_BYTES: u64 = 8 * 1024 * 1024;
const MAX_WAV_BYTES: usize = 12 * 1024 * 1024;
const MAX_STAGED_BYTES: usize = 64 * 1024 * 1024;
const MAX_TOOL_INPUT_BYTES: u64 = 256 * 1024 * 1024;
const MAX_DICTIONARY_BYTES: u64 = 32 * 1024 * 1024;
const BUNDLED_DICTIONARY: &[u8] = include_bytes!("../assets/cmudict/cmudict.dict");
const DECODE_EXTENSIONS: [&str; 7] = ["", "wav", "mp3", "flac", "ogg", "m4a", "wma"];
const XWMA_HINT: &str = "Configure xwmaEncodePath in Settings to convert audio to XWM (ffmpeg cannot write xWMA)";

pub(crate) fn pronunciation_dictionary(settings: &RwLock<Settings>) -> Result<Cow<'static, [u8]>, RpcError> {
    let path = settings.read().expect("settings lock poisoned").pronunciation_dictionary_path.trim().to_string();
    if path.is_empty() {
        return Ok(Cow::Borrowed(BUNDLED_DICTIONARY));
    }
    AudioTarget::read_input(&path, MAX_DICTIONARY_BYTES).map(Cow::Owned)
}

pub struct AudioTarget {
    policy: OutputPolicy,
    settings: Arc<RwLock<Settings>>,
    dialogs: Arc<dyn FileDialogs>,
}

impl AudioTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            policy: OutputPolicy::new(runtime, settings.clone()),
            settings,
            dialogs: no_dialogs(),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub(crate) fn read_input(path: &str, cap: u64) -> Result<Vec<u8>, RpcError> {
        let path = path.trim();
        if path.is_empty() {
            return Err(RpcError::new("InvalidArguments", "A file path is required"));
        }
        let meta = fs::metadata(path)
            .map_err(|e| RpcError::new("SourceReadFailed", format!("{path}: {e}")))?;
        if meta.len() > cap {
            return Err(RpcError::new(
                "SourceTooLarge",
                format!("{path} is larger than {cap} bytes"),
            ));
        }
        fs::read(path).map_err(|e| RpcError::new("SourceReadFailed", format!("{path}: {e}")))
    }

    fn output_file(&self, raw: &str, overwrite: bool) -> Result<PathBuf, RpcError> {
        let output = self.policy.resolve_output_file(raw)?;
        self.policy.check_write_guard(&output, false)?;
        if output.exists() && !overwrite {
            return Err(RpcError::new(
                "OutputExists",
                format!("{} already exists", output.display()),
            ));
        }
        Ok(output)
    }

    pub(crate) fn wav_data_url(wav: &[u8]) -> Result<String, RpcError> {
        if wav.len() > MAX_WAV_BYTES {
            return Err(RpcError::new(
                "AudioTooLarge",
                "Decoded audio is too large to preview",
            ));
        }
        Ok(format!("data:audio/wav;base64,{}", base64::encode(wav)))
    }

    fn preview_sound(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let bytes = Self::read_input(string_arg(args, 0), MAX_SOURCE_BYTES)?;
        let pcm = lib
            .audio_decode_pcm(&bytes)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        let wav = lib
            .audio_pcm_to_wav(&pcm.pcm, pcm.sample_rate, pcm.channels, pcm.bits_per_sample)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        Ok(json!({
            "dataUrl": Self::wav_data_url(&wav)?,
            "seconds": pcm.duration_seconds(),
            "sampleRate": pcm.sample_rate,
            "channels": pcm.channels,
            "bitsPerSample": pcm.bits_per_sample,
            "container": pcm.container,
            "badPackets": pcm.bad_packets,
        }))
    }

    fn decode_chunk(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let bytes = Self::read_input(string_arg(args, 0), MAX_SOURCE_BYTES)?;
        let pcm = lib
            .audio_decode_pcm(&bytes)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        let start = args.get(1).and_then(Value::as_f64).unwrap_or(0.0).max(0.0);
        let length = args.get(2).and_then(Value::as_f64).unwrap_or(10.0).clamp(0.0, 60.0);
        let frame = (usize::from(pcm.channels) * usize::from(pcm.bits_per_sample) / 8).max(1);
        let total_frames = pcm.pcm.len() / frame;
        let first = ((start * f64::from(pcm.sample_rate)) as usize).min(total_frames);
        let count = ((length * f64::from(pcm.sample_rate)) as usize).min(total_frames - first);
        let slice = &pcm.pcm[first * frame..(first + count) * frame];
        let wav = lib
            .audio_pcm_to_wav(slice, pcm.sample_rate, pcm.channels, pcm.bits_per_sample)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        Ok(json!({
            "dataUrl": Self::wav_data_url(&wav)?,
            "startSeconds": first as f64 / f64::from(pcm.sample_rate.max(1)),
            "seconds": count as f64 / f64::from(pcm.sample_rate.max(1)),
            "totalSeconds": pcm.duration_seconds(),
            "endOfStream": first + count >= total_frames,
            "sampleRate": pcm.sample_rate,
            "channels": pcm.channels,
        }))
    }

    fn convert_args(args: &[Value]) -> Result<(String, String, i64, bool), RpcError> {
        let source = string_arg(args, 0).trim();
        let output_raw = string_arg(args, 1).trim();
        if source.is_empty() || output_raw.is_empty() {
            return Err(RpcError::new(
                "InvalidArguments",
                "source and output paths are required",
            ));
        }
        let bitrate = args.get(2).and_then(Value::as_i64).unwrap_or(48_000).clamp(16_000, 192_000);
        let overwrite = bool_arg(args, 3);
        Ok((source.to_string(), output_raw.to_string(), bitrate, overwrite))
    }

    fn tool(&self, pick: fn(&Settings) -> &str, hint: &str) -> Result<PathBuf, RpcError> {
        let cfg = self.settings.read().expect("settings lock poisoned");
        let path = PathBuf::from(pick(&cfg).trim());
        if path.is_file() {
            return Ok(path);
        }
        Err(RpcError::new("AudioToolMissing", hint))
    }

    fn ffmpeg(&self) -> Result<PathBuf, RpcError> {
        self.tool(|s| &s.ffmpeg_path, "Configure ffmpegPath in Settings to convert this audio format")
    }

    fn transcode(ffmpeg: &Path, source: &Path, output: &Path, codec: &[&str]) -> Result<(), RpcError> {
        let mut command = std::process::Command::new(ffmpeg);
        command
            .args(["-hide_banner", "-loglevel", "warning", "-nostdin", "-y", "-i"])
            .arg(source)
            .arg("-vn")
            .args(codec)
            .arg(output);
        Self::run_convert_command(command, "ffmpeg")
    }

    /// xWMAEncode only reads PCM WAV, so any other source goes through ffmpeg first.
    fn encode_xwm(&self, source: &Path, staged: &Path, bitrate: i64) -> Result<(), RpcError> {
        let encoder = self.tool(|s| &s.xwma_encode_path, XWMA_HINT)?;
        let lib = self.policy.require_radicle()?;
        let bytes = Self::read_input(&display(source), MAX_TOOL_INPUT_BYTES)?;
        let is_pcm = lib.audio_is_pcm_wav(&bytes).map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        let wav_stage = staged.with_file_name("input.wav");
        let input = if is_pcm {
            source
        } else {
            Self::transcode(&self.ffmpeg()?, source, &wav_stage, &["-acodec", "pcm_s16le"])?;
            wav_stage.as_path()
        };
        let mut command = std::process::Command::new(&encoder);
        command.arg("-b").arg(bitrate.to_string()).arg(input).arg(staged);
        Self::run_convert_command(command, "xWMAEncode")
    }

    fn run_convert_command(mut command: std::process::Command, tool_name: &str) -> Result<(), RpcError> {
        let out = command
            .output()
            .map_err(|e| RpcError::new("AudioConvertFailed", format!("{tool_name} failed to start: {e}")))?;
        if !out.status.success() {
            let stderr = String::from_utf8_lossy(&out.stderr);
            return Err(RpcError::new(
                "AudioConvertFailed",
                format!("{tool_name} exited with {}: {}", out.status, stderr.trim()),
            ));
        }
        Ok(())
    }

    fn staging_dir() -> Result<tempfile::TempDir, RpcError> {
        tempfile::tempdir().map_err(|e| RpcError::new("AudioConvertFailed", e.to_string()))
    }

    fn read_staged(path: &Path) -> Result<Vec<u8>, RpcError> {
        fs::read(path).map_err(|e| RpcError::new("AudioConvertFailed", format!("No output was produced: {e}")))
    }

    fn convert_to_xwm(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (source, output_raw, bitrate, overwrite) = Self::convert_args(args)?;
        let source_path = PathBuf::from(&source);
        if !source_path.is_file() {
            return Err(RpcError::new(
                "SourceReadFailed",
                format!("Source audio file not found: {source}"),
            ));
        }
        let output = self.output_file(&output_raw, overwrite)?;
        Self::refuse_source_as_output(&source_path, &output)?;
        let extension = output.extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).unwrap_or_default();
        let to_xwm = extension.is_empty() || extension == "xwm";
        let stage = Self::staging_dir()?;
        let staged = stage.path().join(format!("output.{}", if to_xwm { "xwm" } else { &extension }));
        let tool_name = if to_xwm {
            self.encode_xwm(&source_path, &staged, bitrate)?;
            "xWMAEncode"
        } else {
            let ffmpeg = self.ffmpeg()?;
            Self::transcode(&ffmpeg, &source_path, &staged, &["-b:a", &bitrate.to_string()])?;
            "ffmpeg"
        };
        let data = Self::read_staged(&staged)?;
        publish(&output, &data, overwrite, "OutputExists")?;
        let out_dir = output.parent().map(display).unwrap_or_default();
        Ok(Value::String(format!(
            "RESULT: success\nencoded -> {out_dir}\noutput: {}\nbytes: {}\ntool: {tool_name}",
            display(&output),
            data.len()
        )))
    }

    pub(crate) fn refuse_source_as_output(source: &Path, output: &Path) -> Result<(), RpcError> {
        let same = match (fs::canonicalize(source), fs::canonicalize(output)) {
            (Ok(a), Ok(b)) => a == b,
            _ => source == output,
        };
        if same {
            return Err(RpcError::new("InvalidArguments", "Output path must differ from the source audio file"));
        }
        Ok(())
    }

    fn convert_from_xwm(&self, args: &[Value]) -> Result<Value, RpcError> {
        let extension = Path::new(string_arg(args, 1).trim())
            .extension()
            .map(|e| e.to_string_lossy().to_ascii_lowercase())
            .unwrap_or_default();
        if !DECODE_EXTENSIONS.contains(&extension.as_str()) {
            return Err(RpcError::new(
                "InvalidArguments",
                format!("Cannot decode to .{extension}; use wav, mp3, flac, ogg, m4a or wma"),
            ));
        }
        let ffmpeg = match extension.as_str() {
            "" | "wav" => None,
            _ => Some(self.ffmpeg()?),
        };
        let lib = self.policy.require_radicle()?;
        let source = string_arg(args, 0).trim();
        let bytes = Self::read_input(source, MAX_TOOL_INPUT_BYTES)?;
        let overwrite = bool_arg(args, 2);
        let output = self.output_file(string_arg(args, 1), overwrite)?;
        Self::refuse_source_as_output(Path::new(source), &output)?;
        let pcm = lib
            .audio_decode_xwma(&bytes)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        let mut data = lib
            .audio_pcm_to_wav(&pcm.pcm, pcm.sample_rate, pcm.channels, pcm.bits_per_sample)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        if let Some(ffmpeg) = ffmpeg {
            let stage = Self::staging_dir()?;
            let wav = stage.path().join("input.wav");
            fs::write(&wav, &data).map_err(|e| RpcError::new("AudioConvertFailed", e.to_string()))?;
            let staged = stage.path().join(format!("output.{extension}"));
            Self::transcode(&ffmpeg, &wav, &staged, &[])?;
            data = Self::read_staged(&staged)?;
        }
        publish(&output, &data, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "bytes": data.len(), "badPackets": pcm.bad_packets}))
    }

    fn make_fuz(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let lip = Self::read_input(string_arg(args, 0), MAX_TOOL_INPUT_BYTES)?;
        let xwm = Self::read_input(string_arg(args, 1), MAX_TOOL_INPUT_BYTES)?;
        let overwrite = bool_arg(args, 3);
        let output = self.output_file(string_arg(args, 2), overwrite)?;
        let fuz = lib.audio_pack_fuz(&lip, &xwm).map_err(|e| radicle_err("FuzPackFailed", e))?;
        publish(&output, &fuz, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "bytes": fuz.len()}))
    }

    fn extract_fuz(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let source = string_arg(args, 0).trim();
        let bytes = Self::read_input(source, MAX_TOOL_INPUT_BYTES)?;
        let out_dir = self.policy.resolve_output_dir(string_arg(args, 1).trim())?;
        let overwrite = bool_arg(args, 2);
        let stem = Path::new(source)
            .file_stem()
            .map(|s| s.to_string_lossy().into_owned())
            .unwrap_or_else(|| "voice".to_string());
        let lip_path = self.output_file(&display(&out_dir.join(format!("{stem}.lip"))), overwrite)?;
        let xwm_path = self.output_file(&display(&out_dir.join(format!("{stem}.xwm"))), overwrite)?;
        let parts = lib.audio_unpack_fuz(&bytes).map_err(|e| radicle_err("FuzUnpackFailed", e))?;
        publish_set(
            &[(&lip_path, &parts.lip), (&xwm_path, &parts.xwm)],
            overwrite,
            "OutputExists",
        )?;
        Ok(json!({
            "ok": true,
            "lipPath": display(&lip_path),
            "xwmPath": display(&xwm_path),
            "lipBytes": parts.lip.len(),
            "xwmBytes": parts.xwm.len(),
        }))
    }

    fn generate_lip(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = string_arg(args, 0).trim();
        let seconds = args.get(4).and_then(Value::as_f64).unwrap_or(0.0);
        if source.is_empty() && !(seconds > 0.0) {
            return Err(RpcError::new(
                "InvalidArguments",
                "Choose a WAV, or give the line's length in seconds to time the LIP from text",
            ));
        }
        let output_raw = string_arg(args, 2).trim();
        if !output_raw.is_empty() {
            let output = Path::new(output_raw);
            if !output.extension().is_some_and(|e| e.eq_ignore_ascii_case("lip")) {
                return Err(RpcError::new("InvalidArguments", "The output must be a .lip file"));
            }
            if !source.is_empty() {
                Self::refuse_source_as_output(Path::new(source), output)?;
            }
        }
        let lib = self.policy.require_radicle()?;
        let wav = match source {
            "" => Vec::new(),
            path => Self::read_input(path, MAX_TOOL_INPUT_BYTES)?,
        };
        let text = string_arg(args, 1);
        let overwrite = bool_arg(args, 3);
        let output = self.output_file(string_arg(args, 2), overwrite)?;
        let dictionary = pronunciation_dictionary(&self.settings)?;
        let failed = |e| radicle_err("LipGenerateFailed", e);
        let (lip, frame_count) = if source.is_empty() {
            let lip = lib
                .audio_generate_dialogue_lip_with_pronunciations(text, seconds, &[], &dictionary)
                .map_err(failed)?;
            (lip.lip, lip.frame_count)
        } else {
            let lip = lib.audio_generate_lip_with_pronunciations(&wav, text, &dictionary).map_err(failed)?;
            (lip.lip, lip.frame_count)
        };
        publish(&output, &lip, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "frameCount": frame_count, "bytes": lip.len()}))
    }

    fn decode_lip(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let bytes = Self::read_input(string_arg(args, 0), MAX_TOOL_INPUT_BYTES)?;
        let lip = lib.audio_decode_lip(&bytes).map_err(|e| radicle_err("LipDecodeFailed", e))?;
        Ok(json!({
            "frameCount": lip.frame_count,
            "prerollFrames": lip.preroll_frames,
            "phonemeCount": lip.phoneme_count,
            "modifierCount": lip.modifier_count,
            "weights": lip.weights,
        }))
    }
}

impl RpcTarget for AudioTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForFile" => browse_file(self.dialogs.as_ref(), args),
            "BrowseForFolder" => browse_folder(self.dialogs.as_ref(), args),
            "BrowseForSave" => browse_save(self.dialogs.as_ref(), args),
            "OpenFolder" => open_in_shell(args),
            "StageDroppedFile" => folder_files::stage_dropped_file(args, "audio", "audio.bin", MAX_STAGED_BYTES),
            "PreviewSound" => self.preview_sound(args),
            "DecodeChunk" => self.decode_chunk(args),
            "ConvertToXwm" => self.convert_to_xwm(args),
            "ConvertFromXwm" => self.convert_from_xwm(args),
            "MakeFuz" => self.make_fuz(args),
            "ExtractFuz" => self.extract_fuz(args),
            "GenerateLip" => self.generate_lip(args),
            "DecodeLip" => self.decode_lip(args),
            _ => Err(RpcError::unknown_method("audio", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target() -> AudioTarget {
        AudioTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(Settings::default())))
    }

    #[test]
    fn unknown_method_and_missing_radicle_are_reported() {
        let t = target();
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        for method in ["PreviewSound", "DecodeChunk", "ConvertFromXwm", "MakeFuz", "ExtractFuz", "GenerateLip", "DecodeLip"] {
            assert_eq!(t.invoke(method, &[json!("x")]).unwrap_err().kind, "RadicleUnavailable", "{method}");
        }
    }

    #[test]
    fn browse_methods_return_the_dialog_choice() {
        use crate::dialogs::ScriptedDialogs;

        let scripted = target().with_dialogs(Arc::new(ScriptedDialogs {
            folder: Some("C:/picked".into()),
            file: Some("C:/picked/voice.wav".into()),
        }));
        assert_eq!(scripted.invoke("BrowseForFile", &[]).unwrap(), "C:/picked/voice.wav");
        assert_eq!(scripted.invoke("BrowseForSave", &[]).unwrap(), "C:/picked/voice.wav");
        assert_eq!(scripted.invoke("BrowseForFolder", &[]).unwrap(), "C:/picked");
        assert_eq!(scripted.invoke("OpenFolder", &[json!("")]).unwrap(), "No path.");
        assert_eq!(target().invoke("BrowseForFile", &[]).unwrap_err().kind, "FileDialogUnavailable");
    }

    #[test]
    fn xwm_decode_never_writes_wav_under_another_extension() {
        let decode = |output: &str| target().invoke("ConvertFromXwm", &[json!("a.xwm"), json!(output)]).unwrap_err();
        assert_eq!(decode("a.mp3").kind, "AudioToolMissing");
        assert_eq!(decode("a.exe").kind, "InvalidArguments");
    }

    #[test]
    fn oversize_wav_is_refused() {
        assert!(AudioTarget::wav_data_url(&vec![0u8; MAX_WAV_BYTES + 1]).is_err());
        assert!(AudioTarget::wav_data_url(b"RIFF").unwrap().starts_with("data:audio/wav;base64,"));
    }

    #[test]
    fn read_input_enforces_cap_and_required_path() {
        assert_eq!(AudioTarget::read_input("", 10).unwrap_err().kind, "InvalidArguments");
        assert_eq!(AudioTarget::read_input("Z:/definitely/missing.xwm", 10).unwrap_err().kind, "SourceReadFailed");
    }

    #[test]
    fn convert_to_xwm_validates_paths_and_reports_missing_tool() {
        let dir = tempfile::tempdir().unwrap();
        let wav = dir.path().join("line.wav");
        let xwm = dir.path().join("line.xwm");
        fs::write(&wav, b"RIFF").unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = AudioTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        assert_eq!(
            t.invoke("ConvertToXwm", &[json!(""), json!(xwm.to_string_lossy())])
                .unwrap_err()
                .kind,
            "InvalidArguments"
        );
        assert_eq!(
            t.invoke("ConvertToXwm", &[json!(wav.to_string_lossy()), json!(xwm.to_string_lossy())])
                .unwrap_err()
                .kind,
            "AudioToolMissing"
        );
    }

    #[test]
    fn ffmpeg_alone_never_writes_an_xwm() {
        let dir = tempfile::tempdir().unwrap();
        let wav = dir.path().join("line.wav");
        let tool = dir.path().join("ffmpeg.exe");
        fs::write(&wav, b"RIFF").unwrap();
        fs::write(&tool, b"").unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ffmpeg_path: tool.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = AudioTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        let args = [json!(wav.to_string_lossy()), json!(dir.path().join("line.xwm").to_string_lossy())];
        let err = t.invoke("ConvertToXwm", &args).unwrap_err();
        assert_eq!(err.kind, "AudioToolMissing");
        assert!(err.message.contains("xwmaEncodePath"), "{}", err.message);
    }

    #[test]
    fn convert_never_overwrites_its_own_source() {
        let dir = tempfile::tempdir().unwrap();
        let wav = dir.path().join("line.wav");
        fs::write(&wav, b"RIFF").unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = AudioTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        let path = json!(wav.to_string_lossy());
        let err = t.invoke("ConvertToXwm", &[path.clone(), path, json!(48000), json!(true)]).unwrap_err();
        assert_eq!(err.kind, "InvalidArguments");
        assert_eq!(fs::read(&wav).unwrap(), b"RIFF");
    }

    #[test]
    fn text_only_lip_needs_a_length_rather_than_guessing_one() {
        let without = target().invoke("GenerateLip", &[json!(""), json!("hi"), json!("a.lip")]).unwrap_err();
        assert_eq!(without.kind, "InvalidArguments");
        let timed = [json!(""), json!("hi"), json!("a.lip"), json!(false), json!(1.5)];
        assert_eq!(target().invoke("GenerateLip", &timed).unwrap_err().kind, "RadicleUnavailable");
    }

    // Detects: a LIP written over the WAV it was made from.
    #[test]
    fn lip_generation_never_writes_over_its_source() {
        let dir = tempfile::tempdir().unwrap();
        let wav = dir.path().join("line.wav");
        let renamed = dir.path().join("line.lip");
        fs::write(&wav, b"RIFF").unwrap();
        fs::write(&renamed, b"RIFF").unwrap();
        let generate = |source: &Path, output: &Path| {
            let args = [json!(source.to_string_lossy()), json!("hi"), json!(output.to_string_lossy()), json!(true)];
            target().invoke("GenerateLip", &args).unwrap_err().kind
        };
        assert_eq!(generate(&wav, &wav), "InvalidArguments");
        assert_eq!(generate(&renamed, &renamed), "InvalidArguments");
        assert_eq!(generate(&wav, &dir.path().join("new.LIP")), "RadicleUnavailable");
    }

    #[test]
    fn a_configured_dictionary_that_is_missing_is_reported() {
        let settings = Settings {
            pronunciation_dictionary_path: "Z:/definitely/missing.dict".into(),
            ..Settings::default()
        };
        assert_eq!(pronunciation_dictionary(&RwLock::new(settings)).unwrap_err().kind, "SourceReadFailed");
    }

    #[test]
    fn the_bundled_dictionary_is_the_default_and_a_configured_file_replaces_it() {
        let bundled = pronunciation_dictionary(&RwLock::new(Settings::default())).unwrap();
        assert!(bundled.split(|b| *b == b'\n').any(|line| line.starts_with(b"hello HH ")));
        let dir = tempfile::tempdir().unwrap();
        let own = dir.path().join("own.dict");
        fs::write(&own, b"hello HH AH0 L OW1\n").unwrap();
        let settings = Settings {
            pronunciation_dictionary_path: own.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        assert_eq!(&*pronunciation_dictionary(&RwLock::new(settings)).unwrap(), b"hello HH AH0 L OW1\n");
    }

    #[test]
    fn staged_audio_lands_in_temp_with_plain_name() {
        let t = target();
        let staged = t
            .invoke("StageDroppedFile", &[json!("C:/x/../evil/voice.fuz"), json!(base64::encode(b"abc"))])
            .unwrap();
        let path = PathBuf::from(staged.as_str().unwrap());
        assert_eq!(path.file_name().unwrap(), "voice.fuz");
        assert_eq!(fs::read(&path).unwrap(), b"abc");
        let _ = fs::remove_dir_all(path.parent().unwrap());
    }
}
