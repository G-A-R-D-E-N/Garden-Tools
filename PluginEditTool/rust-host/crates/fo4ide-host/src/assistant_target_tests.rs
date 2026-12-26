use std::{
    collections::HashMap,
    io::{Read, Write},
    net::TcpListener,
    path::PathBuf,
    process::Command,
    sync::Mutex,
    time::{Duration, Instant},
};

use super::*;
use crate::assistant_transport::CliOutput;

type Sent = Arc<Mutex<Vec<(String, String, Vec<(&'static str, String)>)>>>;
type Ran = Arc<Mutex<Vec<Run>>>;

struct Run {
    args: Vec<String>,
    env: HashMap<String, String>,
    directory: PathBuf,
    directory_was_empty: bool,
    input: String,
}

fn record(command: &Command, input: &str) -> Run {
    let text = |value: &std::ffi::OsStr| value.to_string_lossy().into_owned();
    let directory = command.get_current_dir().expect("a working folder").to_path_buf();
    Run {
        args: command.get_args().map(text).collect(),
        env: command
            .get_envs()
            .filter_map(|(name, value)| Some((text(name), text(value?))))
            .collect(),
        directory_was_empty: std::fs::read_dir(&directory).is_ok_and(|mut entries| entries.next().is_none()),
        directory,
        input: input.to_string(),
    }
}

fn output(code: i32, stdout: &str, stderr: &str) -> CliOutput {
    CliOutput { timed_out: false, code, stdout: stdout.to_string(), stderr: stderr.to_string() }
}

fn settings(provider: &str) -> Settings {
    Settings {
        ai_provider: provider.to_string(),
        anthropic_api_key: "sk-ant-secret".to_string(),
        gemini_api_key: "gem-secret".to_string(),
        ollama_model: "llama3".to_string(),
        ..Settings::default()
    }
}

fn target(settings: Settings, status: u16, body: &'static str) -> (AssistantTarget, Sent, Ran) {
    target_with_cli(settings, status, body, "1.19.6\n", output(0, body, ""))
}

fn target_with_cli(
    settings: Settings,
    status: u16,
    body: &'static str,
    version: &'static str,
    reply: CliOutput,
) -> (AssistantTarget, Sent, Ran) {
    let sent = Sent::default();
    let ran = Ran::default();
    let posts = sent.clone();
    let runs = ran.clone();
    let target = AssistantTarget::with_transport(
        Arc::new(RwLock::new(settings)),
        Arc::new(move |plan: &Plan| {
            posts.lock().unwrap().push((plan.url.clone(), plan.body.clone(), plan.headers.clone()));
            Ok((status, body.to_string()))
        }),
        Arc::new(move |command: &mut Command, input: &str| {
            let run = record(command, input);
            let reply = if run.args == ["--version"] {
                output(0, version, "")
            } else {
                output(reply.code, &reply.stdout, &reply.stderr)
            };
            runs.lock().unwrap().push(run);
            Ok(reply)
        }),
    );
    (target, sent, ran)
}

fn call(target: &AssistantTarget, method: &str, args: &[Value]) -> Value {
    let reply = target.invoke(method, args).expect("assistant reply");
    serde_json::from_str(reply.as_str().expect("JSON text")).expect("JSON object")
}

fn ask(target: &AssistantTarget, request: Value) -> Value {
    call(target, "Ask", &[Value::String(request.to_string())])
}

#[test]
fn anthropic_request_keeps_the_key_in_its_header() {
    let body = r#"{"content":[{"type":"text","text":" Hi "},{"type":"thinking","text":"no"}]}"#;
    let (target, sent, _) = target(settings(""), 200, body);
    let reply = ask(&target, json!({ "question": "What is an ESL?", "context": "Armor 0001" }));
    assert_eq!(reply["answer"], "Hi");
    assert_eq!(reply["model"], "claude-sonnet-5-5");
    let sent = sent.lock().unwrap();
    let (url, request, headers) = &sent[0];
    assert_eq!(url, "https://api.anthropic.com/v1/messages");
    assert!(headers.contains(&("x-api-key", "sk-ant-secret".to_string())));
    assert!(!request.contains("secret"));
    assert!(request.contains("record open in FO4IDE: Armor 0001"));
}

#[test]
fn gemini_and_ollama_keys_stay_out_of_url_and_body() {
    for provider in ["gemini", "ollama"] {
        let (target, sent, _) = target(settings(provider), 200, "{}");
        let reply = ask(&target, json!({ "question": "q" }));
        assert_eq!(reply["error"], format!("{provider} returned an empty answer."));
        let sent = sent.lock().unwrap();
        assert!(!sent[0].0.contains("secret"));
        assert!(!sent[0].1.contains("secret"));
        assert!(!sent[0].1.contains("record open"));
    }
}

#[test]
fn provider_errors_are_redacted() {
    let body = r#"{"error":{"message":"bad key sk-ant-secret"}}"#;
    let (target, _, _) = target(settings("anthropic"), 401, body);
    let reply = ask(&target, json!({ "question": "q" }));
    assert_eq!(reply["error"], "anthropic returned HTTP 401: bad key ***");
}

#[test]
fn unconfigured_providers_hint_without_any_request() {
    for provider in ["claudecode", "other", ""] {
        let (target, sent, ran) = target(
            Settings { ai_provider: provider.to_string(), ..Settings::default() },
            200,
            "x",
        );
        assert_eq!(call(&target, "GetStatus", &[])["configured"], false);
        assert_eq!(ask(&target, json!({ "question": "q" }))["configured"], false);
        assert!(sent.lock().unwrap().is_empty());
        assert!(ran.lock().unwrap().is_empty());
    }
}

#[test]
fn invalid_requests_and_model_ids_are_refused() {
    let (target, _, _) = target(settings("anthropic"), 200, "{}");
    for argument in [json!("[]"), json!("nonsense"), json!({ "question": "  " })] {
        let error = target.invoke("Ask", &[argument]).unwrap_err();
        assert_eq!(error.kind, "InvalidArgument");
    }
    for model in ["-x", "a b", "a;b"] {
        let mut bad = settings("opencode");
        bad.open_code_model = model.to_string();
        assert!(prompt::plan(&bad, &Question::default()).is_err(), "{model}");
    }
    let mut bad = settings("gemini");
    bad.gemini_model = "../models/x".to_string();
    assert!(prompt::plan(&bad, &Question::default()).is_err());
}

#[test]
fn long_input_is_cut_on_character_boundaries() {
    let question = Question {
        question: "\u{e9}".repeat(3000),
        context: String::new(),
        passages: vec![("t".to_string(), "z".repeat(3000)); 8],
    };
    let message = prompt::user_message(&question);
    assert_eq!(message.matches("### t").count(), 6);
    assert_eq!(message.matches('z').count(), 6 * 2500);
    assert_eq!(message.matches('\u{e9}').count(), 2000);
}

fn open_code_settings() -> Settings {
    let mut chosen = settings("opencode");
    chosen.open_code_path = "tools/opencode.exe".to_string();
    chosen
}

#[test]
fn open_code_runs_with_the_model_and_the_prompt_on_stdin() {
    let mut chosen = open_code_settings();
    chosen.open_code_model = "anthropic/claude".to_string();
    let (target, sent, ran) = target(chosen, 200, " done ");
    assert_eq!(ask(&target, json!({ "question": "q" }))["answer"], "done");
    assert!(sent.lock().unwrap().is_empty());
    let ran = ran.lock().unwrap();
    assert_eq!(ran[1].args, ["run", "--pure", "--agent", "fo4ide-assistant", "--model", "anthropic/claude"]);
    assert!(ran[1].input.ends_with("Question: q"));
}

#[test]
fn open_code_runs_with_every_tool_denied_in_an_empty_folder() {
    let (target, _, ran) = target(open_code_settings(), 200, "done");
    ask(&target, json!({ "question": "q" }));
    let ran = ran.lock().unwrap();
    assert_eq!(ran.len(), 2);
    for run in ran.iter() {
        let config: Value = serde_json::from_str(&run.env["OPENCODE_CONFIG_CONTENT"]).unwrap();
        assert_eq!(config["permission"], json!({ "*": "deny" }));
        assert_eq!(config["agent"]["fo4ide-assistant"]["permission"], json!({ "*": "deny" }));
        assert_eq!(run.env["OPENCODE_PERMISSION"], r#"{"*":"deny"}"#);
        assert_eq!(run.env["OPENCODE_DISABLE_PROJECT_CONFIG"], "1");
        assert!(run.directory_was_empty);
        assert!(!run.directory.exists());
    }
}

#[test]
fn open_code_versions_that_cannot_deny_tools_get_no_prompt() {
    for version in ["2.0.0", "1.18.9", "0.19.0", "", "unknown"] {
        let (target, _, ran) = target_with_cli(open_code_settings(), 200, "", version, output(0, "done", ""));
        let reply = ask(&target, json!({ "question": "q" }));
        assert!(reply["error"].as_str().unwrap().starts_with("Nothing was sent to OpenCode"), "{version}");
        let ran = ran.lock().unwrap();
        assert_eq!(ran.len(), 1, "{version}");
        assert!(ran[0].input.is_empty(), "{version}");
    }
}

#[test]
fn open_code_errors_are_masked_and_capped() {
    let stderr: &'static str = "bad key sk-ant-api03-abcdefghijklmnopqrstuvwxyz.";
    let (masked, _, _) = target_with_cli(open_code_settings(), 200, "", "1.19.6", output(1, "", stderr));
    assert_eq!(ask(&masked, json!({ "question": "q" }))["error"], "bad key ***.");
    let long = output(1, &"no ".repeat(1000), "");
    let (capped, _, _) = target_with_cli(open_code_settings(), 200, "", "1.19.6", long);
    assert_eq!(ask(&capped, json!({ "question": "q" }))["error"].as_str().unwrap().len(), 600);
}

const CHILD_MODE: &str = "FO4IDE_TEST_CHILD";

#[test]
fn cli_child_helper() {
    match std::env::var(CHILD_MODE).as_deref() {
        Ok("sleep") => std::thread::sleep(Duration::from_secs(30)),
        Ok("flood") => {
            let _ = std::io::stdout().write_all(&vec![b'x'; 2 * transport::MAX_CAPTURED_BYTES]);
        }
        Ok("echo") => {
            let _ = std::io::copy(&mut std::io::stdin(), &mut std::io::stdout());
        }
        _ => {}
    }
}

fn run_child(mode: &str, input: &str, timeout: Duration) -> CliOutput {
    let (_, module) = module_path!().split_once("::").unwrap();
    let mut command = Command::new(std::env::current_exe().unwrap());
    command
        .args(["--exact", &format!("{module}::cli_child_helper"), "--nocapture"])
        .env(CHILD_MODE, mode);
    transport::run_cli(&mut command, input, timeout).unwrap()
}

#[test]
fn cli_timeout_kills_the_child() {
    let started = Instant::now();
    assert!(run_child("sleep", "", Duration::from_millis(500)).timed_out);
    assert!(started.elapsed() < Duration::from_secs(20));
}

#[test]
fn cli_output_is_capped() {
    let output = run_child("flood", "", Duration::from_secs(60));
    assert!(!output.timed_out);
    assert_eq!(output.code, 0);
    assert_eq!(output.stdout.len(), transport::MAX_CAPTURED_BYTES);
}

#[test]
fn cli_input_reaches_the_child_on_stdin() {
    let input = "prompt line\n".repeat(10_000);
    assert!(run_child("echo", &input, Duration::from_secs(60)).stdout.contains(&input));
}

#[test]
fn batch_shims_resolve_to_the_exe_or_are_refused() {
    let directory = tempfile::tempdir().unwrap();
    let shim = directory.path().join("opencode.cmd");
    assert_eq!(transport::without_shim(shim.clone()), None);
    let bin = directory.path().join("node_modules").join("opencode-ai").join("bin");
    std::fs::create_dir_all(&bin).unwrap();
    std::fs::write(bin.join("opencode.exe"), b"").unwrap();
    assert_eq!(transport::without_shim(shim), Some(bin.join("opencode.exe")));
    assert_eq!(transport::without_shim(PathBuf::from("x.BAT. ")), None);
}

#[test]
fn http_post_does_not_follow_redirects() {
    let listener = TcpListener::bind("127.0.0.1:0").unwrap();
    let port = listener.local_addr().unwrap().port();
    let server = std::thread::spawn(move || {
        let (mut stream, _) = listener.accept().unwrap();
        let mut request = [0u8; 4096];
        let _ = stream.read(&mut request).unwrap();
        stream
            .write_all(b"HTTP/1.1 307 Temporary Redirect\r\nLocation: http://127.0.0.1:1/\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
            .unwrap();
        stream
    });
    let mut local = settings("ollama");
    local.ollama_url = format!("http://127.0.0.1:{port}");
    let plan = prompt::plan(&local, &Question::default()).ok().unwrap();
    assert_eq!(transport::http_post(&plan).unwrap().0, 307);
    drop(server.join().unwrap());
}
