use std::{
    path::{Path, PathBuf},
    process::Command,
    sync::Arc,
    time::Duration,
};

use serde_json::json;

use crate::{
    assistant_prompt::{self as prompt, Question},
    assistant_transport::{self as transport, CliOutput},
};

pub(crate) const TIMEOUT: Duration = Duration::from_secs(90);
const AGENT: &str = "fo4ide-assistant";
const MAX_ERROR_BYTES: usize = 600;
const MIN_SECRET_LENGTH: usize = 24;

pub(crate) type CliRun = Arc<dyn Fn(&mut Command, &str) -> Result<CliOutput, String> + Send + Sync>;

// Invariant: the prompt carries untrusted plugin text, so it is only sent once every tool is known to be denied.
pub(crate) fn ask(run: &CliRun, configured: &str, model: &str, question: &Question) -> Result<String, String> {
    let program = program(configured)?;
    let scratch = tempfile::tempdir().map_err(|error| format!("Could not create a folder for OpenCode: {error}"))?;
    let call = |args: &[&str], input: &str| {
        run(&mut command(&program, scratch.path(), args), input).map_err(|error| format!("OpenCode CLI failed: {error}"))
    };
    let version = call(&["--version"], "")?;
    require_deny_support(&version)?;
    let mut args = vec!["run", "--pure", "--agent", AGENT];
    if !model.is_empty() {
        args.extend(["--model", model]);
    }
    let input = format!("{}\n\n{}", prompt::SYSTEM_PROMPT, prompt::user_message(question));
    answer(&call(&args, &input)?)
}

pub(crate) fn program(configured: &str) -> Result<PathBuf, String> {
    let command = match prompt::trimmed(configured) {
        "" => "opencode",
        command => command,
    };
    let found = transport::resolve_command(command)
        .ok_or("OpenCode was not found. Install it or set OpenCodePath in Settings.")?;
    if !cfg!(windows) {
        return Ok(found);
    }
    transport::without_shim(found).ok_or_else(|| "Point OpenCodePath at opencode.exe instead of a .cmd/.bat shim.".to_string())
}

fn command(program: &Path, directory: &Path, args: &[&str]) -> Command {
    let config = json!({
        "permission": { "*": "deny" },
        "agent": { (AGENT): { "mode": "primary", "permission": { "*": "deny" } } },
    });
    let mut command = Command::new(program);
    command
        .args(args)
        .current_dir(directory)
        .env("OPENCODE_CONFIG_CONTENT", config.to_string())
        .env("OPENCODE_PERMISSION", r#"{"*":"deny"}"#)
        .env("OPENCODE_DISABLE_PROJECT_CONFIG", "1");
    command
}

fn require_deny_support(version: &CliOutput) -> Result<(), String> {
    let text = prompt::trimmed(&version.stdout);
    let mut parts = text.split('.');
    let supported = !version.timed_out
        && version.code == 0
        && parts.next() == Some("1")
        && parts.next().and_then(|minor| minor.parse::<u32>().ok()).is_some_and(|minor| minor >= 19);
    if supported {
        return Ok(());
    }
    Err(format!(
        "Nothing was sent to OpenCode: FO4IDE can only deny its tools on OpenCode 1.19 or a later 1.x, and this one reports \"{}\".",
        error_text(text)
    ))
}

fn answer(output: &CliOutput) -> Result<String, String> {
    if output.timed_out {
        return Err("OpenCode timed out after 90s.".to_string());
    }
    if output.code != 0 {
        let stderr = prompt::trimmed(&output.stderr);
        let text = if stderr.is_empty() { output.stdout.as_str() } else { stderr };
        return Err(match error_text(text).as_str() {
            "" => format!("OpenCode exited with code {}", output.code),
            text => text.to_string(),
        });
    }
    match prompt::trimmed(&output.stdout) {
        "" => Err("OpenCode returned an empty answer.".to_string()),
        answer => Ok(answer.to_string()),
    }
}

pub(crate) fn error_text(text: &str) -> String {
    let in_token = |c: char| c.is_ascii_alphanumeric() || c == '-' || c == '_';
    let masked: String = prompt::trimmed(text)
        .split_inclusive(|c: char| !in_token(c))
        .map(|piece| {
            let word = piece.trim_end_matches(|c: char| !in_token(c));
            if word.len() < MIN_SECRET_LENGTH {
                piece.to_string()
            } else {
                format!("***{}", &piece[word.len()..])
            }
        })
        .collect();
    prompt::truncate(&masked, MAX_ERROR_BYTES).to_string()
}
