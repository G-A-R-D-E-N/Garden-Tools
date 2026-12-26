use std::{
    io::{Read, Write},
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::{mpsc, Arc, Mutex},
    time::{Duration, Instant},
};

use crate::assistant_prompt::Plan;

const MAX_REPLY_BYTES: usize = 4 * 1024 * 1024;
pub(crate) const MAX_CAPTURED_BYTES: usize = 1024 * 1024;
const PIPE_GRACE: Duration = Duration::from_secs(3);

pub(crate) struct CliOutput {
    pub timed_out: bool,
    pub code: i32,
    pub stdout: String,
    pub stderr: String,
}

pub(crate) fn http_post(plan: &Plan) -> Result<(u16, String), String> {
    let url = reqwest::Url::parse(&plan.url)
        .map_err(|_| "The assistant provider URL is not valid.".to_string())?;
    let host = url.host_str().unwrap_or("the provider").to_string();
    let failed = format!("Could not reach {host}");
    std::thread::scope(|scope| {
        scope
            .spawn(|| {
                let runtime = tokio::runtime::Builder::new_current_thread()
                    .enable_all()
                    .build()
                    .map_err(|_| failed.clone())?;
                runtime.block_on(send(url, &host, plan))
            })
            .join()
            .unwrap_or_else(|_| Err(failed.clone()))
    })
}

// Invariant: reqwest errors carry the URL, so only the host name is ever reported.
async fn send(url: reqwest::Url, host: &str, plan: &Plan) -> Result<(u16, String), String> {
    let failed = |_: reqwest::Error| format!("Could not reach {host}");
    let mut builder = reqwest::Client::builder()
        .user_agent("FO4IDE-Assistant/1.0")
        .redirect(reqwest::redirect::Policy::none())
        .connect_timeout(Duration::from_secs(15))
        .timeout(Duration::from_secs(165));
    if matches!(host, "localhost" | "127.0.0.1" | "[::1]") {
        builder = builder.no_proxy();
    }
    let client = builder.build().map_err(failed)?;
    let mut request = client.post(url).body(plan.body.clone());
    for (name, value) in &plan.headers {
        request = request.header(*name, value);
    }
    let mut response = request.send().await.map_err(failed)?;
    let status = response.status().as_u16();
    let mut body = Vec::new();
    while let Some(chunk) = response.chunk().await.map_err(failed)? {
        if body.len() + chunk.len() > MAX_REPLY_BYTES {
            return Err("The provider reply was too large.".to_string());
        }
        body.extend_from_slice(&chunk);
    }
    Ok((status, String::from_utf8_lossy(&body).into_owned()))
}

// Invariant: relative PATH entries are skipped and the result is absolute, because the child runs in another folder.
pub(crate) fn resolve_command(command: &str) -> Option<PathBuf> {
    let path = PathBuf::from(command);
    if path.parent().is_some_and(|parent| !parent.as_os_str().is_empty()) {
        return std::path::absolute(path).ok();
    }
    let names: Vec<String> = if !cfg!(windows) || path.extension().is_some() {
        vec![command.to_string()]
    } else {
        std::env::var("PATHEXT")
            .unwrap_or_else(|_| ".COM;.EXE;.BAT;.CMD".to_string())
            .split(';')
            .map(str::trim)
            .filter(|extension| !extension.is_empty())
            .map(|extension| format!("{command}{extension}"))
            .collect()
    };
    let search = std::env::var_os("PATH").unwrap_or_default();
    let found: Vec<PathBuf> = std::env::split_paths(&search)
        .filter(|directory| directory.is_absolute())
        .flat_map(|directory| names.iter().map(move |name| directory.join(name)))
        .filter(|candidate| candidate.is_file())
        .collect();
    found.iter().find(|path| without_shim((*path).clone()).is_some()).or(found.first()).cloned()
}

// Invariant: a .cmd/.bat shim would pass the prompt through cmd.exe, so one is never returned.
pub(crate) fn without_shim(resolved: PathBuf) -> Option<PathBuf> {
    let name = resolved.to_string_lossy().trim_end_matches(['.', ' ']).to_ascii_lowercase();
    if !name.ends_with(".cmd") && !name.ends_with(".bat") {
        return Some(resolved);
    }
    let modules = resolved.parent()?.join("node_modules");
    let windows_bin = Path::new("opencode-windows-x64").join("bin").join("opencode.exe");
    [
        modules.join("opencode-ai").join("bin").join("opencode.exe"),
        modules.join("opencode-ai").join("node_modules").join(&windows_bin),
        modules.join(&windows_bin),
    ]
    .into_iter()
    .find(|candidate| candidate.is_file())
}

fn capture(pipe: Option<impl Read + Send + 'static>, done: mpsc::Sender<()>) -> Arc<Mutex<Vec<u8>>> {
    let buffer = Arc::new(Mutex::new(Vec::new()));
    let sink = buffer.clone();
    std::thread::spawn(move || {
        let mut chunk = [0u8; 8192];
        if let Some(mut pipe) = pipe {
            while let Ok(read @ 1..) = pipe.read(&mut chunk) {
                let mut sink = sink.lock().expect("assistant capture lock poisoned");
                let room = MAX_CAPTURED_BYTES.saturating_sub(sink.len());
                sink.extend_from_slice(&chunk[..read.min(room)]);
            }
        }
        let _ = done.send(());
    });
    buffer
}

fn text_of(buffer: &Mutex<Vec<u8>>) -> String {
    String::from_utf8_lossy(&buffer.lock().expect("assistant capture lock poisoned")).into_owned()
}

fn hide_window(_command: &mut Command) {
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        _command.creation_flags(CREATE_NO_WINDOW);
    }
}

// Invariant: taskkill walks the tree from the child, so it runs before the child is killed and reaped.
fn kill_tree(child: &mut Child) {
    #[cfg(windows)]
    {
        let mut taskkill = Command::new("taskkill");
        taskkill
            .args(["/T", "/F", "/PID", &child.id().to_string()])
            .stdout(Stdio::null())
            .stderr(Stdio::null());
        hide_window(&mut taskkill);
        let _ = taskkill.status();
    }
    let _ = child.kill();
    let _ = child.wait();
}

pub(crate) fn run_cli(command: &mut Command, input: &str, timeout: Duration) -> Result<CliOutput, String> {
    command.stdin(Stdio::piped()).stdout(Stdio::piped()).stderr(Stdio::piped());
    hide_window(command);
    let mut child = command.spawn().map_err(|error| error.to_string())?;
    if let Some(mut stdin) = child.stdin.take() {
        let input = input.to_owned();
        // Invariant: written off-thread, so a child that never reads cannot outlast the timeout.
        std::thread::spawn(move || stdin.write_all(input.as_bytes()));
    }
    let (done, finished) = mpsc::channel();
    let stdout = capture(child.stdout.take(), done.clone());
    let stderr = capture(child.stderr.take(), done);
    let deadline = Instant::now() + timeout;
    let status = loop {
        match child.try_wait() {
            Ok(Some(status)) => break Some(status),
            Ok(None) if Instant::now() < deadline => std::thread::sleep(Duration::from_millis(25)),
            other => {
                kill_tree(&mut child);
                other.map_err(|error| error.to_string())?;
                break None;
            }
        }
    };
    // Invariant: a grandchild can keep the pipes open, so waiting for them is bounded.
    let grace = Instant::now() + PIPE_GRACE;
    for _ in 0..2 {
        if finished.recv_timeout(grace.saturating_duration_since(Instant::now())).is_err() {
            break;
        }
    }
    Ok(CliOutput {
        timed_out: status.is_none(),
        code: status.and_then(|status| status.code()).unwrap_or(-1),
        stdout: text_of(&stdout),
        stderr: text_of(&stderr),
    })
}
