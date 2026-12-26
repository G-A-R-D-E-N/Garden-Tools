use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, PoisonError, RwLock};

use radicle_ffi::hkx::AssetStack;
use radicle_ffi::read::ReadError;
use serde_json::{json, Value};

use crate::audio_target::{pronunciation_dictionary, AudioTarget};
use crate::base64;
use crate::cell_target::geometry::{asset_roots_for_runtime, open_asset_stack};
use crate::folder_files::collect_regular_files;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{display, publish, publish_set, radicle_err};
use crate::vst3_host;

const MAX_SOUND_BYTES: u64 = 64 * 1024 * 1024;
const MAX_PRESET_BYTES: u64 = 64 * 1024;
const MAX_RECORDING_BYTES: usize = 46 * 1024 * 1024;
const SOUND_EXTENSIONS: [&str; 3] = ["wav", "xwm", "fuz"];
const NO_EFFECTS: &str = r#"{"effects":[]}"#;
const LIVE_HISTORY_SECONDS: usize = 3;

fn strip_verbatim(path: PathBuf) -> PathBuf {
    if let Some(text) = path.to_str() {
        if let Some(rest) = text.strip_prefix(r"\\?\UNC\") {
            return PathBuf::from(format!(r"\\{rest}"));
        }
        if let Some(rest) = text.strip_prefix(r"\\?\") {
            return PathBuf::from(rest);
        }
    }
    path
}

fn resolve_path_links(path: &Path) -> PathBuf {
    let mut tail = Vec::new();
    let mut cur = path;
    loop {
        if let Ok(real) = fs::canonicalize(cur) {
            let mut out = strip_verbatim(real);
            for part in tail.into_iter().rev() {
                out.push(part);
            }
            return out;
        }
        match (cur.file_name(), cur.parent()) {
            (Some(name), Some(parent)) if !parent.as_os_str().is_empty() => {
                tail.push(name.to_os_string());
                cur = parent;
            }
            _ => return path.to_path_buf(),
        }
    }
}

#[derive(Default)]
struct LiveCapture {
    pcm: Vec<u8>,
    frames: u64,
    rate: u32,
}

impl LiveCapture {
    fn push(&mut self, block: &[u8], rate: u32, restart: bool) -> u64 {
        if restart || rate != self.rate {
            *self = Self { rate, ..Self::default() };
        }
        self.pcm.extend_from_slice(block);
        self.frames += (block.len() / 2) as u64;
        let excess = self.pcm.len().saturating_sub(rate as usize * LIVE_HISTORY_SECONDS * 2);
        self.pcm.drain(..excess);
        self.frames - (self.pcm.len() / 2) as u64
    }
}

struct Subtitles {
    plugin: String,
    generation: u64,
    env_revision: u64,
    lines: Arc<String>,
}

pub struct VoiceTarget {
    runtime: RadicleRuntime,
    policy: OutputPolicy,
    settings: Arc<RwLock<Settings>>,
    live: Mutex<LiveCapture>,
    subtitles: Mutex<Option<Subtitles>>,
}

fn extension_of(path: &Path) -> String {
    path.extension().map(|e| e.to_string_lossy().to_ascii_lowercase()).unwrap_or_default()
}

fn stem_of(path: &str) -> String {
    Path::new(path)
        .file_stem()
        .map(|s| s.to_string_lossy().into_owned())
        .unwrap_or_else(|| "sound".to_string())
}

fn required<'a>(args: &'a [Value], index: usize, what: &str) -> Result<&'a str, RpcError> {
    match string_arg(args, index).trim() {
        "" => Err(RpcError::new("InvalidArguments", format!("{what} is required"))),
        value => Ok(value),
    }
}

// Invariant: the returned path is relative and cannot leave the folder it is joined to.
fn voice_relative(virtual_path: &str) -> Result<PathBuf, RpcError> {
    let normalized = virtual_path.trim().replace('\\', "/");
    let parts: Vec<&str> = normalized.split('/').collect();
    let safe = |part: &&str| {
        !part.is_empty() && !matches!(*part, "." | "..") && !part.contains([':', '\0'])
    };
    if parts.len() < 5
        || !parts[0].eq_ignore_ascii_case("sound")
        || !parts[1].eq_ignore_ascii_case("voice")
        || !parts.iter().all(safe)
    {
        return Err(RpcError::new("InvalidArguments", format!("{virtual_path} is not a voice file path")));
    }
    Ok(parts.iter().collect())
}

fn rpm_label(params_json: &str) -> String {
    let rpm = serde_json::from_str::<Value>(params_json)
        .ok()
        .and_then(|params| params["rpm"].as_f64())
        .unwrap_or(600.0);
    format!("{rpm}").replace('.', "_")
}

impl VoiceTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        let policy = OutputPolicy::new(runtime.clone(), settings.clone());
        Self { policy, settings, runtime, live: Mutex::default(), subtitles: Mutex::default() }
    }

    fn output_file(&self, raw: &str, extension: &str, overwrite: bool) -> Result<PathBuf, RpcError> {
        let output = self.policy.resolve_output_file(raw)?;
        if extension_of(&output) != extension {
            return Err(RpcError::new("InvalidArguments", format!("The output must be a .{extension} file")));
        }
        self.policy.check_write_guard(&output, false)?;
        if output.exists() && !overwrite {
            return Err(RpcError::new("OutputExists", format!("{} already exists", output.display())));
        }
        Ok(output)
    }

    fn publish_named(&self, out_dir: &str, files: &[(String, Vec<u8>)], overwrite: bool) -> Result<Value, RpcError> {
        let dir = self.policy.resolve_output_dir(out_dir.trim())?;
        let mut outputs = Vec::new();
        for (name, bytes) in files {
            let path = self.output_file(&display(&dir.join(name)), "wav", overwrite)?;
            outputs.push((path, bytes));
        }
        publish_set(&outputs, overwrite, "OutputExists")?;
        let written: Vec<Value> =
            outputs.iter().map(|(path, bytes)| json!({"path": display(path), "bytes": bytes.len()})).collect();
        Ok(json!({"ok": true, "files": written}))
    }

    fn effect_catalog(&self) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let catalog = lib.audio_effect_catalog().map_err(|e| radicle_err("EffectsUnavailable", e))?;
        serde_json::from_str(&catalog).map_err(|e| RpcError::new("EffectsUnavailable", e.to_string()))
    }

    fn list_audio_files(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = PathBuf::from(required(args, 0, "A folder")?);
        let mut paths = Vec::new();
        let truncated = collect_regular_files(&folder, &mut paths)?;
        paths.sort();
        let files: Vec<Value> = paths
            .iter()
            .filter(|path| SOUND_EXTENSIONS.contains(&extension_of(path).as_str()))
            .filter_map(|path| {
                let relative = path.strip_prefix(&folder).ok()?;
                let canonical = resolve_path_links(path);
                Some(json!({
                    "path": display(path),
                    "relative": display(relative).replace('\\', "/"),
                    "canonicalPath": display(&canonical),
                }))
            })
            .collect();
        let out_dir = string_arg(args, 1).trim();
        let resolved_out = (!out_dir.is_empty()).then(|| display(&resolve_path_links(Path::new(out_dir))));
        Ok(json!({"files": files, "truncated": truncated, "resolvedOutDir": resolved_out}))
    }

    fn preview(&self, bytes: &[u8]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let pcm = lib.audio_decode_pcm(bytes).map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        let wav = lib
            .audio_pcm_to_wav(&pcm.pcm, pcm.sample_rate, pcm.channels, pcm.bits_per_sample)
            .map_err(|e| radicle_err("AudioDecodeFailed", e))?;
        Ok(json!({
            "dataUrl": AudioTarget::wav_data_url(&wav)?,
            "seconds": pcm.duration_seconds(),
            "sampleRate": pcm.sample_rate,
            "channels": pcm.channels,
        }))
    }

    fn apply_effects(&self, sound: &[u8], chain: &str) -> Result<Vec<u8>, RpcError> {
        let lib = self.policy.require_radicle()?;
        lib.audio_apply_effects(sound, chain).map_err(|e| radicle_err("EffectsFailed", e))
    }

    fn apply_chain(&self, sound: &[u8], chain: &str) -> Result<Vec<u8>, RpcError> {
        let plan = vst3_host::plan_chain(chain, &vst3_host::standard_folders())?;
        let mut wav = self.apply_effects(sound, &plan.head)?;
        for (step, tail) in &plan.hosted {
            let lib = self.policy.require_radicle()?;
            let audio = lib.audio_decode_pcm(&wav).map_err(|e| radicle_err("AudioDecodeFailed", e))?;
            let processed = vst3_host::process(step, &audio.pcm, audio.sample_rate, audio.channels)?;
            wav = lib
                .audio_pcm_to_wav(&processed, audio.sample_rate, audio.channels, 16)
                .map_err(|e| radicle_err("EffectsFailed", e))?;
            if let Some(tail) = tail {
                wav = self.apply_effects(&wav, tail)?;
            }
        }
        Ok(wav)
    }

    fn process_sound(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "A sound file")?;
        let chain = required(args, 1, "An effect chain")?;
        self.policy.require_radicle()?;
        let bytes = AudioTarget::read_input(source, MAX_SOUND_BYTES)?;
        self.preview(&self.apply_chain(&bytes, chain)?)
    }

    fn process_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "A sound file")?;
        let chain = required(args, 1, "An effect chain")?;
        let output_raw = required(args, 2, "An output path")?;
        let overwrite = bool_arg(args, 3);
        let output = self.output_file(output_raw, "wav", overwrite)?;
        AudioTarget::refuse_source_as_output(Path::new(source), &output)?;
        let lib = self.policy.require_radicle()?;
        let bytes = AudioTarget::read_input(source, MAX_SOUND_BYTES)?;
        let mut outputs = vec![(output.clone(), self.apply_chain(&bytes, chain)?)];
        if extension_of(Path::new(source)) == "fuz" {
            let parts = lib.audio_unpack_fuz(&bytes).map_err(|e| radicle_err("FuzUnpackFailed", e))?;
            if !parts.lip.is_empty() {
                let has_speed = serde_json::from_str::<Value>(chain)
                    .ok()
                    .and_then(|v| v.get("effects").and_then(Value::as_array).cloned())
                    .is_some_and(|steps| {
                        steps.iter().any(|s| {
                            s.get("type").and_then(Value::as_str) == Some("speed")
                                && s.get("enabled").and_then(Value::as_bool) != Some(false)
                        })
                    });
                if has_speed {
                    return Err(RpcError::new(
                        "LipTimingMismatch",
                        "Remove the speed step before processing a FUZ file that has LIP data",
                    ));
                }
                let lip = self.output_file(&display(&output.with_extension("lip")), "lip", overwrite)?;
                outputs.push((lip, parts.lip));
            }
        }
        publish_set(&outputs, overwrite, "OutputExists")?;
        Ok(json!({
            "ok": true,
            "outputPath": display(&output),
            "bytes": outputs[0].1.len(),
            "lipPath": outputs.get(1).map(|(path, _)| display(path)),
        }))
    }

    fn check_chain(&self, chain: &str) -> Result<(), RpcError> {
        let lib = self.policy.require_radicle()?;
        let silence = lib.audio_pcm_to_wav(&[0, 0], 44_100, 1, 16).map_err(|e| radicle_err("InvalidEffectChain", e))?;
        let plan = vst3_host::plan_chain(chain, &vst3_host::standard_folders())?;
        for part in std::iter::once(&plan.head).chain(plan.hosted.iter().filter_map(|(_, tail)| tail.as_ref())) {
            lib.audio_apply_effects(&silence, part).map_err(|e| radicle_err("InvalidEffectChain", e))?;
        }
        Ok(())
    }

    fn save_preset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = required(args, 0, "A preset path")?;
        let chain = required(args, 1, "An effect chain")?;
        let overwrite = bool_arg(args, 2);
        let output = self.output_file(path, "json", overwrite)?;
        self.check_chain(chain)?;
        if chain.len() as u64 > MAX_PRESET_BYTES {
            return Err(RpcError::new("InvalidEffectChain", "The preset is larger than 64 KiB"));
        }
        publish(&output, chain.as_bytes(), overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output)}))
    }

    fn load_preset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = required(args, 0, "A preset path")?;
        let bytes = AudioTarget::read_input(path, MAX_PRESET_BYTES)?;
        let text = String::from_utf8(bytes).map_err(|e| RpcError::new("InvalidEffectChain", e.to_string()))?;
        self.check_chain(&text)?;
        serde_json::from_str(&text).map_err(|e| RpcError::new("InvalidEffectChain", e.to_string()))
    }

    fn save_recording(&self, args: &[Value]) -> Result<Value, RpcError> {
        let pcm = base64::decode(string_arg(args, 0)).map_err(|e| RpcError::new("InvalidBase64", e))?;
        let rate = args.get(1).and_then(Value::as_u64).filter(|r| (8_000..=192_000).contains(r));
        let channels = args.get(2).and_then(Value::as_u64).filter(|c| (1..=2).contains(c));
        let (Some(rate), Some(channels)) = (rate, channels) else {
            return Err(RpcError::new("InvalidArguments", "A sample rate and 1 or 2 channels are required"));
        };
        let frame = channels as usize * 2;
        if pcm.is_empty() || pcm.len() % frame != 0 || pcm.len() > MAX_RECORDING_BYTES {
            return Err(RpcError::new("InvalidArguments", "The recording is empty, cut short or too long"));
        }
        let overwrite = bool_arg(args, 4);
        let output = self.output_file(required(args, 3, "An output path")?, "wav", overwrite)?;
        let wav = self
            .policy
            .require_radicle()?
            .audio_pcm_to_wav(&pcm, rate as u32, channels as u16, 16)
            .map_err(|e| radicle_err("RecordingFailed", e))?;
        publish(&output, &wav, overwrite, "OutputExists")?;
        Ok(json!({
            "ok": true,
            "outputPath": display(&output),
            "bytes": wav.len(),
            "seconds": (pcm.len() / frame) as f64 / rate as f64,
        }))
    }

    fn monitor_block(&self, args: &[Value]) -> Result<Value, RpcError> {
        let pcm = base64::decode(string_arg(args, 0)).map_err(|e| RpcError::new("InvalidBase64", e))?;
        let rate = args.get(1).and_then(Value::as_u64).filter(|r| (8_000..=192_000).contains(r));
        let Some(rate) = rate.map(|r| r as u32) else {
            return Err(RpcError::new("InvalidArguments", "A sample rate is required"));
        };
        if pcm.is_empty() || pcm.len() % 2 != 0 || pcm.len() > rate as usize * 2 {
            return Err(RpcError::new("InvalidArguments", "A live block is at most one second of 16-bit samples"));
        }
        let chain = vst3_host::without_plugins(required(args, 2, "An effect chain")?);
        let lib = self.policy.require_radicle()?;
        let mut live = self.live.lock().unwrap_or_else(PoisonError::into_inner);
        let first = live.push(&pcm, rate, bool_arg(args, 3));
        let block = lib
            .audio_monitor_effects(&live.pcm, rate, first, (pcm.len() / 2) as u32, &chain)
            .map_err(|e| radicle_err("EffectsFailed", e))?;
        Ok(json!({ "pcmBase64": base64::encode(&block) }))
    }

    fn gesture_lip(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "A WAV file")?;
        let text = required(args, 1, "The dialogue text")?;
        let overwrite = bool_arg(args, 4);
        let output = self.output_file(required(args, 2, "An output path")?, "lip", overwrite)?;
        AudioTarget::refuse_source_as_output(Path::new(source), &output)?;
        let lib = self.policy.require_radicle()?;
        let wav = AudioTarget::read_input(source, MAX_SOUND_BYTES)?;
        let dictionary = pronunciation_dictionary(&self.settings)?;
        let generated = lib
            .audio_generate_gesture_lip(&*self.assets()?, &wav, text, &dictionary, bool_arg(args, 3))
            .map_err(|e| radicle_err("LipFailed", e))?;
        publish(&output, &generated.lip, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "frameCount": generated.frame_count}))
    }

    fn gun_fire(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "A shot sound")?;
        let params = required(args, 1, "Parameters")?;
        let out_dir = string_arg(args, 2);
        let lib = self.policy.require_radicle()?;
        let bytes = AudioTarget::read_input(source, MAX_SOUND_BYTES)?;
        let sounds =
            lib.audio_generate_gun_fire(&bytes, params).map_err(|e| radicle_err("GunFireFailed", e))?;
        let base = format!("{}_{}rpm", stem_of(source), rpm_label(params));
        let files = [(format!("{base}_loop.wav"), sounds.fire_loop), (format!("{base}_tail.wav"), sounds.tail)];
        self.publish_named(out_dir, &files, bool_arg(args, 3))
    }

    fn laser(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "A source sound")?;
        let params = required(args, 1, "Parameters")?;
        let out_dir = string_arg(args, 2);
        let lib = self.policy.require_radicle()?;
        let bytes = AudioTarget::read_input(source, MAX_SOUND_BYTES)?;
        let sounds = lib.audio_generate_laser(&bytes, params).map_err(|e| radicle_err("LaserFailed", e))?;
        let base = format!("{}_beam", stem_of(source));
        let files = [
            (format!("{base}_start.wav"), sounds.start),
            (format!("{base}_loop.wav"), sounds.beam_loop),
            (format!("{base}_end.wav"), sounds.end),
        ];
        self.publish_named(out_dir, &files, bool_arg(args, 3))
    }

    fn assets(&self) -> Result<Arc<AssetStack>, RpcError> {
        let lib = self.policy.require_radicle()?;
        let mut roots = asset_roots_for_runtime(&self.runtime);
        if let Some(data) = self.policy.active_game_data_dir() {
            if !roots.contains(&data) {
                roots.push(data);
            }
        }
        open_asset_stack(lib, &roots)
    }

    fn subtitles(&self, plugin: &str) -> Result<(Option<Arc<String>>, &'static str), RpcError> {
        if plugin.is_empty() {
            return Ok((None, "selectPlugin"));
        }
        let state = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = state.env.as_ref() else {
            return Ok((None, "noEnvironment"));
        };
        let mut cache = self.subtitles.lock().unwrap_or_else(PoisonError::into_inner);
        if let Some(found) = cache
            .as_ref()
            .filter(|c| c.plugin == plugin && c.generation == state.generation && c.env_revision == state.env_revision)
        {
            return Ok((Some(found.lines.clone()), "loaded"));
        }
        match env.voice_line_texts(plugin) {
            Ok(lines) => {
                let lines = Arc::new(lines);
                let plugin = plugin.to_string();
                *cache = Some(Subtitles {
                    plugin,
                    generation: state.generation,
                    env_revision: state.env_revision,
                    lines: lines.clone(),
                });
                Ok((Some(lines), "loaded"))
            }
            Err(ReadError::PluginNotLoaded(_)) => Ok((None, "notLoaded")),
            Err(e) => Err(RpcError::new("VoiceTextFailed", e.to_string())),
        }
    }

    fn list_voice_files(&self, args: &[Value]) -> Result<Value, RpcError> {
        let query = args.first().filter(|q| q.is_object()).map(Value::to_string).unwrap_or_else(|| "{}".into());
        let lib = self.policy.require_radicle()?;
        let plugin = args.first().and_then(|q| q["plugin"].as_str()).unwrap_or_default();
        let (lines, source) = self.subtitles(plugin)?;
        let listing = lib
            .audio_list_voice_files(&*self.assets()?, &query, lines.as_deref().map(String::as_str))
            .map_err(|e| radicle_err("VoiceListFailed", e))?;
        let mut listing: Value =
            serde_json::from_str(&listing).map_err(|e| RpcError::new("VoiceListFailed", e.to_string()))?;
        listing["subtitles"] = source.into();
        Ok(listing)
    }

    fn read_voice_asset(&self, virtual_path: &str) -> Result<Vec<u8>, RpcError> {
        let found = self.assets()?.read(virtual_path).map_err(|e| radicle_err("VoiceReadFailed", e))?;
        let (bytes, _) = found
            .ok_or_else(|| RpcError::new("VoiceReadFailed", format!("{virtual_path} is not in the loaded game data")))?;
        Ok(bytes)
    }

    fn preview_voice_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = required(args, 0, "A voice file")?;
        voice_relative(path)?;
        self.preview(&self.read_voice_asset(path)?)
    }

    fn extract_voice_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = required(args, 0, "A voice file")?;
        let relative = voice_relative(path)?;
        let as_wav = string_arg(args, 2) == "wav";
        let overwrite = bool_arg(args, 3);
        let dir = self.policy.resolve_output_dir(string_arg(args, 1).trim())?;
        let target = dir.join(&relative);
        let target = if as_wav { target.with_extension("wav") } else { target };
        let extension = extension_of(&target);
        let target = self.output_file(&display(&target), &extension, overwrite)?;
        let bytes = self.read_voice_asset(path)?;
        let mut outputs = Vec::new();
        if as_wav {
            let lib = self.policy.require_radicle()?;
            let wav =
                lib.audio_apply_effects(&bytes, NO_EFFECTS).map_err(|e| radicle_err("AudioDecodeFailed", e))?;
            outputs.push((target.clone(), wav));
            if extension_of(&relative) == "fuz" {
                let parts = lib.audio_unpack_fuz(&bytes).map_err(|e| radicle_err("FuzUnpackFailed", e))?;
                if !parts.lip.is_empty() {
                    let lip = self.output_file(&display(&target.with_extension("lip")), "lip", overwrite)?;
                    outputs.push((lip, parts.lip));
                }
            }
        } else {
            outputs.push((target.clone(), bytes));
        }
        publish_set(&outputs, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&target)}))
    }
}

impl RpcTarget for VoiceTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "EffectCatalog" => self.effect_catalog(),
            "ListAudioFiles" => self.list_audio_files(args),
            "ProcessSound" => self.process_sound(args),
            "MonitorBlock" => self.monitor_block(args),
            "ProcessFile" => self.process_file(args),
            "SavePreset" => self.save_preset(args),
            "LoadPreset" => self.load_preset(args),
            "SaveRecording" => self.save_recording(args),
            "GestureLip" => self.gesture_lip(args),
            "GunFire" => self.gun_fire(args),
            "Laser" => self.laser(args),
            "ListVoiceFiles" => self.list_voice_files(args),
            "PreviewVoiceFile" => self.preview_voice_file(args),
            "ExtractVoiceFile" => self.extract_voice_file(args),
            "Vst3Scan" => Ok(vst3_host::list_plugins(&vst3_host::standard_folders())),
            "Vst3Describe" => vst3_host::describe(required(args, 0, "A plugin")?, string_arg(args, 1)),
            _ => Err(RpcError::unknown_method("voice", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target_in(dir: &Path) -> VoiceTarget {
        let settings = Settings { output_folder: dir.to_string_lossy().into_owned(), ..Settings::default() };
        VoiceTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)))
    }

    fn loaded_target_in(dir: &Path) -> Option<VoiceTarget> {
        let dll = PathBuf::from(std::env::var_os("RADICLE_DLL_PATH")?);
        let settings = Settings { output_folder: dir.to_string_lossy().into_owned(), ..Settings::default() };
        Some(VoiceTarget::new(RadicleRuntime::from_discovery(Some(&dll), None), Arc::new(RwLock::new(settings))))
    }

    #[test]
    fn live_history_is_capped_and_keeps_the_capture_position_across_blocks() {
        let mut live = LiveCapture::default();
        let block = vec![0u8; 8_000];
        for n in 0..10u64 {
            let first = live.push(&block, 8_000, false);
            assert_eq!(first, (n * 4_000 + 4_000).saturating_sub(24_000));
        }
        assert_eq!(live.pcm.len(), 48_000);
        assert_eq!(live.push(&block, 8_000, true), 0);
        assert_eq!(live.pcm.len(), 8_000);
    }

    #[test]
    fn a_recording_is_saved_as_a_wav_and_never_replaces_one_unasked() {
        let dir = tempfile::tempdir().unwrap();
        let out = dir.path().join("take.wav");
        let Some(target) = loaded_target_in(dir.path()) else { return };
        let args = |pcm: &[u8], overwrite: bool| {
            [json!(base64::encode(pcm)), json!(48_000), json!(1), json!(out.to_string_lossy()), json!(overwrite)]
        };
        target.invoke("SaveRecording", &args(&[1, 0, 2, 0], false)).unwrap();
        let wav = fs::read(&out).unwrap();
        assert_eq!(&wav[..4], b"RIFF");
        assert_eq!(&wav[44..], &[1, 0, 2, 0]);
        let again = target.invoke("SaveRecording", &args(&[3, 0], false)).unwrap_err();
        assert_eq!(again.kind, "OutputExists");
        let cut = target.invoke("SaveRecording", &args(&[3], true)).unwrap_err();
        assert_eq!(cut.kind, "InvalidArguments");
        assert_eq!(fs::read(&out).unwrap(), wav);
    }

    #[test]
    fn processing_only_writes_wav_files_that_are_not_the_source() {
        let dir = tempfile::tempdir().unwrap();
        let source = dir.path().join("line.wav");
        fs::write(&source, b"RIFF").unwrap();
        let target = target_in(dir.path());
        let run = |output: &Path| {
            let args = [json!(source.to_string_lossy()), json!(NO_EFFECTS), json!(output.to_string_lossy()), json!(true)];
            target.invoke("ProcessFile", &args).unwrap_err().kind
        };
        assert_eq!(run(&dir.path().join("line.fuz")), "InvalidArguments");
        assert_eq!(run(&source), "InvalidArguments");
        assert_eq!(run(&dir.path().join("out.wav")), "RadicleUnavailable");
        assert_eq!(fs::read(&source).unwrap(), b"RIFF");
    }

    #[test]
    fn voice_paths_cannot_leave_the_output_folder() {
        for path in [
            "Sound/Voice/a.esp/../../../x.fuz",
            "Sound/Voice/a.esp/C:/x.fuz",
            "Textures/Voice/a.esp/v/x.fuz",
            "Sound/Voice/x.fuz",
        ] {
            assert!(voice_relative(path).is_err(), "{path}");
        }
        let kept = voice_relative(r"Sound\Voice\a.esp\MaleBoston\0012ABCD_1.fuz").unwrap();
        assert_eq!(kept, ["Sound", "Voice", "a.esp", "MaleBoston", "0012ABCD_1.fuz"].iter().collect::<PathBuf>());
    }

    #[test]
    fn bulk_listing_takes_sound_files_from_subfolders_only() {
        let dir = tempfile::tempdir().unwrap();
        fs::create_dir(dir.path().join("sub")).unwrap();
        for name in ["a.WAV", "sub/b.fuz", "sub/c.xwm", "sub/d.lip", "e.txt"] {
            fs::write(dir.path().join(name), b"x").unwrap();
        }
        let listed = target_in(dir.path())
            .invoke("ListAudioFiles", &[json!(dir.path().to_string_lossy())])
            .unwrap();
        let names: Vec<&str> =
            listed["files"].as_array().unwrap().iter().filter_map(|f| f["relative"].as_str()).collect();
        assert_eq!(names, ["a.WAV", "sub/b.fuz", "sub/c.xwm"]);
    }
}
