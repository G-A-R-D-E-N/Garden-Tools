mod com;
mod plugin;
mod worker;

use std::collections::BTreeMap;
use std::fs;
use std::path::{Component, Path, PathBuf};
use std::time::Duration;

use serde_json::{json, Value};

pub use worker::run_worker_if_requested;
use worker::{run_job, Job, INPUT_FILE, OUTPUT_FILE};

use crate::rpc::RpcError;

const STEP_TYPE: &str = "vst3";
const EXTENSION: &str = "vst3";
const NO_EFFECTS: &str = r#"{"effects":[]}"#;
const MAX_STEPS: usize = 32;
const MAX_SCAN_DEPTH: usize = 6;
const MAX_PLUGINS: usize = 2000;
const DESCRIBE_TIMEOUT: Duration = Duration::from_secs(60);
const PROCESS_TIMEOUT_SECONDS: u64 = 120;

#[derive(Debug, Clone, PartialEq)]
pub(crate) struct PluginStep {
    pub bundle: PathBuf,
    pub class_id: String,
    pub values: Vec<(u32, f64)>,
}

// Invariant: `head` runs first, then each plugin followed by the built-in effects that come after it.
#[derive(Debug, PartialEq)]
pub(crate) struct ChainPlan {
    pub head: String,
    pub hosted: Vec<(PluginStep, Option<String>)>,
}

pub(crate) fn standard_folders() -> Vec<PathBuf> {
    let from_env = |name: &str| std::env::var_os(name).map(PathBuf::from).filter(|p| p.is_absolute());
    if cfg!(windows) {
        [
            from_env("CommonProgramFiles").map(|p| p.join("VST3")),
            from_env("LOCALAPPDATA").map(|p| p.join("Programs").join("Common").join("VST3")),
        ]
        .into_iter()
        .flatten()
        .collect()
    } else {
        from_env("HOME")
            .map(|p| p.join(".vst3"))
            .into_iter()
            .chain([PathBuf::from("/usr/lib/vst3"), PathBuf::from("/usr/local/lib/vst3")])
            .collect()
    }
}

fn is_plugin(path: &Path) -> bool {
    path.extension().is_some_and(|e| e.to_string_lossy().eq_ignore_ascii_case(EXTENSION))
}

fn starts_within(path: &Path, folder: &Path) -> bool {
    let mut parts = path.components();
    folder.components().all(|expected| {
        parts.next().is_some_and(|part| {
            if cfg!(windows) {
                part.as_os_str().to_string_lossy().to_lowercase()
                    == expected.as_os_str().to_string_lossy().to_lowercase()
            } else {
                part == expected
            }
        })
    }) && parts.next().is_some()
}

// Constraint: only plugins inside a standard VST3 folder may be loaded, so a shared preset cannot name any DLL.
pub(crate) fn check_plugin_path(raw: &str, folders: &[PathBuf]) -> Result<PathBuf, RpcError> {
    let path = PathBuf::from(raw.trim());
    let plain = path.is_absolute() && !path.components().any(|c| matches!(c, Component::ParentDir));
    if plain && is_plugin(&path) && folders.iter().any(|folder| starts_within(&path, folder)) {
        return Ok(path);
    }
    Err(RpcError::new(
        "Vst3PathRefused",
        format!("{raw} is not a .vst3 plugin inside a standard VST3 folder"),
    ))
}

fn module_binary(bundle: &Path) -> Result<PathBuf, RpcError> {
    if bundle.is_file() {
        return Ok(bundle.to_path_buf());
    }
    let arch = std::env::consts::ARCH;
    let (folder, extension) = if cfg!(windows) {
        (if arch == "aarch64" { "arm64-win".to_string() } else { format!("{arch}-win") }, EXTENSION)
    } else {
        (format!("{arch}-linux"), "so")
    };
    let mut name = bundle.file_stem().unwrap_or_default().to_os_string();
    name.push(".");
    name.push(extension);
    let binary = bundle.join("Contents").join(folder).join(name);
    if binary.is_file() {
        Ok(binary)
    } else {
        Err(RpcError::new(
            "Vst3NotFound",
            format!("{} has no build for this computer", bundle.display()),
        ))
    }
}

fn scan(folder: &Path, depth: usize, found: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(folder) else {
        return;
    };
    for entry in entries.flatten() {
        if found.len() >= MAX_PLUGINS {
            return;
        }
        let path = entry.path();
        if is_plugin(&path) {
            found.push(path);
        } else if depth < MAX_SCAN_DEPTH && path.is_dir() {
            scan(&path, depth + 1, found);
        }
    }
}

// Constraint: listing reads folder names only and loads no plugin code.
pub(crate) fn list_plugins(folders: &[PathBuf]) -> Value {
    let mut found = Vec::new();
    for folder in folders {
        scan(folder, 0, &mut found);
    }
    let mut plugins: Vec<(String, String)> = found
        .iter()
        .map(|path| {
            let name = path.file_stem().unwrap_or_default().to_string_lossy().into_owned();
            (name, path.to_string_lossy().into_owned())
        })
        .collect();
    plugins.sort_by_key(|(name, path)| (name.to_lowercase(), path.clone()));
    json!({
        "folders": folders.iter().map(|f| f.to_string_lossy()).collect::<Vec<_>>(),
        "plugins": plugins.iter().map(|(name, path)| json!({"name": name, "path": path})).collect::<Vec<_>>(),
    })
}

fn invalid(message: impl Into<String>) -> RpcError {
    RpcError::new("InvalidEffectChain", message)
}

fn is_class_id(id: &str) -> bool {
    id.len() == 32 && id.bytes().all(|b| b.is_ascii_hexdigit() && !b.is_ascii_uppercase())
}

fn plugin_step(entry: &Value, folders: &[PathBuf]) -> Result<PluginStep, RpcError> {
    let bundle = check_plugin_path(entry["plugin"].as_str().unwrap_or_default(), folders)?;
    let class_id = entry["classId"].as_str().filter(|id| is_class_id(id));
    let class_id = class_id.ok_or_else(|| invalid("a vst3 effect has no valid classId"))?.to_string();
    let mut values = BTreeMap::new();
    match &entry["params"] {
        Value::Null => {}
        Value::Object(params) => {
            for (key, value) in params {
                let id: u32 = key.parse().map_err(|_| invalid(format!("vst3: unknown parameter {key}")))?;
                let value = value.as_f64().filter(|v| (0.0..=1.0).contains(v));
                values.insert(id, value.ok_or_else(|| invalid(format!("vst3: {key} is out of range")))?);
            }
        }
        _ => return Err(invalid("vst3: params must be an object")),
    }
    Ok(PluginStep { bundle, class_id, values: values.into_iter().collect() })
}

fn effects_of(chain: &str) -> Option<Vec<Value>> {
    let mut root: Value = serde_json::from_str(chain).ok()?;
    match root.get_mut("effects")?.take() {
        Value::Array(effects) if effects.iter().any(|e| e["type"] == STEP_TYPE) => Some(effects),
        _ => None,
    }
}

fn chain_of(effects: &[Value]) -> String {
    json!({ "effects": effects }).to_string()
}

// Constraint: a chain without plugin steps is passed on untouched, so Radicle reports its errors as before.
pub(crate) fn plan_chain(chain: &str, folders: &[PathBuf]) -> Result<ChainPlan, RpcError> {
    let Some(effects) = effects_of(chain) else {
        return Ok(ChainPlan { head: chain.to_string(), hosted: Vec::new() });
    };
    if effects.len() > MAX_STEPS {
        return Err(invalid("effect chain has more than 32 effects"));
    }
    let mut head = Vec::new();
    let mut hosted: Vec<(PluginStep, Vec<Value>)> = Vec::new();
    for entry in effects {
        if entry["type"] != STEP_TYPE {
            match hosted.last_mut() {
                Some((_, tail)) => tail.push(entry),
                None => head.push(entry),
            }
            continue;
        }
        let enabled = match entry.get("enabled") {
            None => true,
            Some(flag) => flag.as_bool().ok_or_else(|| invalid("enabled must be a boolean"))?,
        };
        let step = plugin_step(&entry, folders)?;
        if enabled {
            hosted.push((step, Vec::new()));
        }
    }
    Ok(ChainPlan {
        head: chain_of(&head),
        hosted: hosted.into_iter().map(|(step, tail)| (step, (!tail.is_empty()).then(|| chain_of(&tail)))).collect(),
    })
}

pub(crate) fn without_plugins(chain: &str) -> String {
    match effects_of(chain) {
        Some(effects) => {
            let kept: Vec<Value> = effects.into_iter().filter(|e| e["type"] != STEP_TYPE).collect();
            if kept.is_empty() {
                NO_EFFECTS.to_string()
            } else {
                chain_of(&kept)
            }
        }
        None => chain.to_string(),
    }
}

fn worker_exe() -> Result<PathBuf, RpcError> {
    std::env::current_exe().map_err(|e| RpcError::new("Vst3Failed", e.to_string()))
}

fn scratch() -> Result<tempfile::TempDir, RpcError> {
    tempfile::tempdir().map_err(|e| RpcError::new("Vst3Failed", e.to_string()))
}

pub(crate) fn describe(path: &str, class_id: &str) -> Result<Value, RpcError> {
    let bundle = check_plugin_path(path, &standard_folders())?;
    if !class_id.is_empty() && !is_class_id(class_id) {
        return Err(invalid("classId is not valid"));
    }
    let job = Job::Describe { binary: module_binary(&bundle)?, class_id: class_id.to_string() };
    let dir = scratch()?;
    let mut reply = run_job(&worker_exe()?, &job, dir.path(), DESCRIBE_TIMEOUT)?;
    reply["plugin"] = bundle.to_string_lossy().into_owned().into();
    Ok(reply)
}

pub(crate) fn process(step: &PluginStep, pcm16: &[u8], sample_rate: u32, channels: u16) -> Result<Vec<u8>, RpcError> {
    let io = |e: std::io::Error| RpcError::new("Vst3Failed", e.to_string());
    let job = Job::Process {
        binary: module_binary(&step.bundle)?,
        class_id: step.class_id.clone(),
        sample_rate,
        channels,
        values: step.values.clone(),
    };
    let dir = scratch()?;
    fs::write(dir.path().join(INPUT_FILE), pcm16).map_err(io)?;
    let bytes_per_second = u64::from(sample_rate.max(1)) * u64::from(channels.max(1)) * 2;
    let timeout = PROCESS_TIMEOUT_SECONDS + pcm16.len() as u64 / bytes_per_second * 5;
    run_job(&worker_exe()?, &job, dir.path(), Duration::from_secs(timeout))?;
    fs::read(dir.path().join(OUTPUT_FILE)).map_err(io)
}

#[cfg(test)]
mod tests {
    use super::worker::{decode_pcm16, encode_pcm16};
    use super::*;

    const ID: &str = "0123456789abcdef0123456789abcdef";

    fn folder() -> PathBuf {
        std::env::temp_dir().join("VST3")
    }

    fn step(name: &str, extra: Value) -> Value {
        let mut step = json!({"type": "vst3", "plugin": folder().join(name), "classId": ID});
        for (key, value) in extra.as_object().unwrap() {
            step[key] = value.clone();
        }
        step
    }

    #[test]
    fn built_in_effects_keep_their_place_around_plugins_and_disabled_plugins_are_not_run() {
        let chain = json!({"effects": [
            {"type": "gain"},
            step("a.vst3", json!({"params": {"7": 0.25}})),
            step("off.vst3", json!({"enabled": false})),
            {"type": "echo"},
            step("b.vst3", json!({})),
        ]})
        .to_string();
        let plan = plan_chain(&chain, &[folder()]).unwrap();
        assert_eq!(plan.head, r#"{"effects":[{"type":"gain"}]}"#);
        assert_eq!(plan.hosted.len(), 2);
        assert_eq!(plan.hosted[0].0.values, [(7, 0.25)]);
        assert_eq!(plan.hosted[0].1.as_deref(), Some(r#"{"effects":[{"type":"echo"}]}"#));
        assert_eq!(plan.hosted[1].0.bundle, folder().join("b.vst3"));
        assert_eq!(plan.hosted[1].1, None);
        assert_eq!(without_plugins(&chain), r#"{"effects":[{"type":"gain"},{"type":"echo"}]}"#);
        let plain = r#"{ "effects": [ {"type": "gain"} ] }"#;
        assert_eq!(plan_chain(plain, &[folder()]).unwrap().head, plain);
        for bad in [json!({"params": {"7": 1.5}}), json!({"params": {"x": 0.5}}), json!({"classId": "12"})] {
            let chain = json!({"effects": [step("a.vst3", bad)]}).to_string();
            assert_eq!(plan_chain(&chain, &[folder()]).unwrap_err().kind, "InvalidEffectChain");
        }
    }

    #[test]
    fn a_chain_cannot_load_a_library_from_outside_the_vst3_folders() {
        let folders = [folder()];
        let inside = folder().join("Vendor").join("Good.vst3");
        assert_eq!(check_plugin_path(&inside.to_string_lossy(), &folders).unwrap(), inside);
        for path in [
            folder().join("..").join("evil.vst3"),
            std::env::temp_dir().join("evil.vst3"),
            folder().join("evil.dll"),
            folder(),
            PathBuf::from("relative/evil.vst3"),
        ] {
            let refused = check_plugin_path(&path.to_string_lossy(), &folders).unwrap_err();
            assert_eq!(refused.kind, "Vst3PathRefused", "{}", path.display());
        }
    }

    #[test]
    fn a_worker_that_dies_without_a_result_is_reported_as_a_crash() {
        let dir = tempfile::tempdir().unwrap();
        let job = Job::Describe { binary: dir.path().join("missing.vst3"), class_id: String::new() };
        let error = run_job(&worker_exe().unwrap(), &job, dir.path(), DESCRIBE_TIMEOUT).unwrap_err();
        assert_eq!(error.kind, "Vst3Crashed");
    }

    #[test]
    fn processed_audio_keeps_its_length_and_drops_only_the_silent_tail() {
        let source = [1, 0, 0, 0, 0, 0];
        let audio = decode_pcm16(&source, 1);
        assert_eq!(encode_pcm16(&audio, 3), source);
        let tailed = vec![vec![0.5, 0.0, 0.0, 0.25, 0.0, 0.0]];
        assert_eq!(encode_pcm16(&tailed, 2).len(), 8);
        assert_eq!(encode_pcm16(&[vec![2.0, -2.0]], 2), [0xff, 0x7f, 0x00, 0x80]);
    }
}
