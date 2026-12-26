use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

use serde::{Deserialize, Serialize};
use serde_json::{json, Value};

use super::plugin::{self, Loaded};
use crate::rpc::RpcError;

const WORKER_FLAG: &str = "--vst3-worker";

const JOB_FILE: &str = "job.json";
const RESULT_FILE: &str = "result.json";
pub(super) const INPUT_FILE: &str = "input.pcm";
pub(super) const OUTPUT_FILE: &str = "output.pcm";

#[derive(Debug, Serialize, Deserialize)]
#[serde(tag = "action", rename_all = "camelCase")]
pub(super) enum Job {
    Describe {
        binary: PathBuf,
        class_id: String,
    },
    Process {
        binary: PathBuf,
        class_id: String,
        sample_rate: u32,
        channels: u16,
        values: Vec<(u32, f64)>,
    },
}

// Constraint: the plugin's code runs only in this child, so a crash cannot take the editor or its files with it.
pub(super) fn run_job(worker: &Path, job: &Job, dir: &Path, timeout: Duration) -> Result<Value, RpcError> {
    let io = |e: std::io::Error| RpcError::new("Vst3Failed", e.to_string());
    let job_path = dir.join(JOB_FILE);
    let text = serde_json::to_vec(job).map_err(|e| RpcError::new("Vst3Failed", e.to_string()))?;
    fs::write(&job_path, text).map_err(io)?;
    let mut command = Command::new(worker);
    command
        .arg(WORKER_FLAG)
        .arg(&job_path)
        .current_dir(dir)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(CREATE_NO_WINDOW);
    }
    let mut child = command.spawn().map_err(io)?;
    let started = Instant::now();
    let status = loop {
        if let Some(status) = child.try_wait().map_err(io)? {
            break status;
        }
        if started.elapsed() > timeout {
            let _ = child.kill();
            let _ = child.wait();
            return Err(RpcError::new(
                "Vst3Timeout",
                format!("The plugin did not finish within {} s and was stopped", timeout.as_secs()),
            ));
        }
        std::thread::sleep(Duration::from_millis(20));
    };
    let reply = fs::read(dir.join(RESULT_FILE))
        .ok()
        .and_then(|bytes| serde_json::from_slice::<Value>(&bytes).ok())
        .filter(|_| status.success())
        .ok_or_else(|| {
            RpcError::new("Vst3Crashed", format!("The plugin crashed ({status}); no files were written"))
        })?;
    match reply["error"].as_str() {
        Some(message) => Err(RpcError::new("Vst3Failed", message)),
        None => Ok(reply),
    }
}

pub(super) fn decode_pcm16(bytes: &[u8], channels: usize) -> Vec<Vec<f32>> {
    let mut out = vec![Vec::with_capacity(bytes.len() / 2 / channels); channels];
    for frame in bytes.chunks_exact(channels * 2) {
        for (channel, sample) in out.iter_mut().zip(frame.chunks_exact(2)) {
            channel.push(f32::from(i16::from_le_bytes([sample[0], sample[1]])) / 32768.0);
        }
    }
    out
}

// Constraint: trailing silence is trimmed only past `source_frames`, so a clip is never shortened.
pub(super) fn encode_pcm16(audio: &[Vec<f32>], source_frames: usize) -> Vec<u8> {
    let quantize = |x: f32| (x * 32768.0).round().clamp(-32768.0, 32767.0) as i16;
    let mut frames = audio.first().map_or(0, Vec::len);
    while frames > source_frames && audio.iter().all(|c| quantize(c[frames - 1]) == 0) {
        frames -= 1;
    }
    let mut out = Vec::with_capacity(frames * audio.len() * 2);
    for frame in 0..frames {
        for channel in audio {
            out.extend_from_slice(&quantize(channel[frame]).to_le_bytes());
        }
    }
    out
}

fn execute(job: &Job, dir: &Path, loaded: &mut Loaded) -> Result<Value, String> {
    match job {
        // SAFETY: loading third-party code is the worker's purpose; faults end only this process.
        Job::Describe { binary, class_id } => unsafe { plugin::describe(binary, class_id, loaded) },
        Job::Process { binary, class_id, sample_rate, channels, values } => {
            if !(1..=2).contains(channels) {
                return Err("Only mono and stereo clips can go through a plugin".to_string());
            }
            let bytes = fs::read(dir.join(INPUT_FILE)).map_err(|e| e.to_string())?;
            let source = decode_pcm16(&bytes, usize::from(*channels));
            // SAFETY: as above.
            let audio = unsafe { plugin::process(binary, class_id, &source, *sample_rate, values, loaded)? };
            let frames = source.first().map_or(0, Vec::len);
            fs::write(dir.join(OUTPUT_FILE), encode_pcm16(&audio, frames)).map_err(|e| e.to_string())?;
            Ok(json!({}))
        }
    }
}

#[cfg(windows)]
mod system {
    use std::ffi::c_void;

    #[link(name = "kernel32")]
    extern "system" {
        fn SetErrorMode(mode: u32) -> u32;
        fn GetCurrentProcess() -> *mut c_void;
        fn TerminateProcess(process: *mut c_void, code: u32) -> i32;
    }

    #[link(name = "ole32")]
    extern "system" {
        fn OleInitialize(reserved: *mut c_void) -> i32;
    }

    pub fn prepare() {
        const FAIL_WITHOUT_DIALOGS: u32 = 0x0001 | 0x0002 | 0x8000;
        unsafe {
            SetErrorMode(FAIL_WITHOUT_DIALOGS);
            OleInitialize(std::ptr::null_mut());
        }
    }

    pub fn exit_without_unloading(code: u32) -> ! {
        unsafe {
            TerminateProcess(GetCurrentProcess(), code);
        }
        std::process::abort()
    }
}

#[cfg(not(windows))]
mod system {
    extern "C" {
        fn _exit(code: i32) -> !;
    }

    pub fn prepare() {}

    pub fn exit_without_unloading(code: u32) -> ! {
        unsafe { _exit(code as i32) }
    }
}

fn answer(job_path: &Path, loaded: &mut Loaded) -> std::io::Result<()> {
    let dir = job_path.parent().unwrap_or_else(|| Path::new("."));
    let reply = fs::read(job_path)
        .map_err(|e| e.to_string())
        .and_then(|bytes| serde_json::from_slice::<Job>(&bytes).map_err(|e| e.to_string()))
        .and_then(|job| execute(&job, dir, loaded))
        .unwrap_or_else(|error| json!({ "error": error }));
    let staged = dir.join("result.tmp");
    fs::write(&staged, reply.to_string())?;
    fs::rename(staged, dir.join(RESULT_FILE))
}

// Constraint: call first in `main`; in worker mode it never returns and never drops the plugin, whose teardown may fault.
pub fn run_worker_if_requested() {
    let mut args = std::env::args_os().skip(1);
    if args.next().is_some_and(|flag| flag.to_str() == Some(WORKER_FLAG)) {
        if let Some(job) = args.next() {
            run_worker(Path::new(&job));
        }
    }
}

fn run_worker(job_path: &Path) -> ! {
    system::prepare();
    let mut loaded = Loaded::default();
    let code = u32::from(answer(job_path, &mut loaded).is_err());
    system::exit_without_unloading(code)
}
