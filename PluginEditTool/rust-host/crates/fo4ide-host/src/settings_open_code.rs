use std::fmt;
use std::fs;
use std::io::ErrorKind;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::sync::Mutex;
use std::time::Duration;

use serde::de::{Deserialize, Deserializer, MapAccess, Visitor};
use serde::ser::{Serialize, Serializer};
use serde_json::{json, value::RawValue, Value};

use super::{resolve_absolute_path, write_private_atomic};
use crate::assistant_open_code::{error_text, program};
use crate::assistant_transport::{run_cli, CliOutput};
use crate::write_guard::is_path_inside_directory;

const AUTH_TIMEOUT: Duration = Duration::from_secs(15);
const MODELS_TIMEOUT: Duration = Duration::from_secs(30);
const MCP_TIMEOUT_MS: u64 = 360_000;

static CONFIG_LOCK: Mutex<()> = Mutex::new(());

fn run_open_code(configured: &str, args: &[&str], timeout: Duration) -> Result<CliOutput, String> {
    let program = program(configured)?;
    let scratch = tempfile::tempdir().map_err(|error| format!("Could not create a folder for OpenCode: {error}"))?;
    let mut command = Command::new(program);
    command
        .args(args)
        .current_dir(scratch.path())
        .env("OPENCODE_DISABLE_PROJECT_CONFIG", "1");
    let output = run_cli(&mut command, "", timeout).map_err(|error| format!("OpenCode CLI not found: {error}"))?;
    if output.timed_out {
        return Err(format!(
            "opencode {} timed out after {}s.",
            args.join(" "),
            timeout.as_secs()
        ));
    }
    Ok(output)
}

fn strip_ansi(text: &str) -> String {
    let mut plain = String::with_capacity(text.len());
    let mut chars = text.chars();
    while let Some(c) = chars.next() {
        if c != '\x1b' {
            plain.push(c);
        } else if chars.next() == Some('[') {
            let _ = chars.by_ref().find(|c| ('@'..='~').contains(c));
        }
    }
    plain
}

fn auth_reply(run: Result<CliOutput, String>) -> Value {
    let output = match run {
        Ok(output) => output,
        Err(summary) => return json!({ "ok": false, "loggedIn": false, "summary": summary }),
    };
    let count = strip_ansi(&format!("{}\n{}", output.stdout, output.stderr))
        .lines()
        .filter(|line| line.trim_start().starts_with(['●', '•']))
        .count();
    let logged_in = output.code == 0 && count > 0;
    let summary = match (logged_in, count) {
        (false, _) => "Not signed in to OpenCode".to_string(),
        (true, 1) => "Signed in (1 credential)".to_string(),
        (true, count) => format!("Signed in ({count} credentials)"),
    };
    json!({ "ok": output.code == 0, "loggedIn": logged_in, "summary": summary })
}

fn parse_model_list(output: &str) -> Vec<String> {
    let mut models: Vec<String> = Vec::new();
    for line in strip_ansi(output).lines().map(str::trim) {
        let is_model = line
            .split_once('/')
            .is_some_and(|(provider, model)| !provider.is_empty() && !model.is_empty())
            && !line.contains(char::is_whitespace);
        if is_model && !models.iter().any(|known| known == line) {
            models.push(line.to_string());
        }
    }
    models
}

fn models_reply(run: Result<CliOutput, String>) -> Value {
    let error = match run {
        Ok(output) if output.code == 0 => {
            return json!({ "ok": true, "models": parse_model_list(&output.stdout), "error": "" })
        }
        Ok(output) => format!("opencode models failed: {}", error_text(&strip_ansi(&output.stderr))),
        Err(error) => error,
    };
    json!({ "ok": false, "models": [], "error": error })
}

pub(super) fn auth_status(configured: &str) -> Value {
    auth_reply(run_open_code(configured, &["auth", "list"], AUTH_TIMEOUT))
}

pub(super) fn list_models(configured: &str) -> Value {
    models_reply(run_open_code(configured, &["models"], MODELS_TIMEOUT))
}

// Invariant: cmd.exe acts on `%` and `"` even inside quotes, so a path holding one is refused.
#[cfg(any(windows, test))]
fn login_command_line(program: &str) -> Result<String, String> {
    if program.contains(['"', '%']) {
        return Err("Refused: the OpenCode path cannot contain \" or %.".to_string());
    }
    Ok(format!(r#"/d /c start "" "{program}" auth login"#))
}

#[cfg(windows)]
fn open_login_terminal(configured: &str) -> Result<(), String> {
    use std::os::windows::process::CommandExt;
    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    let program = program(configured)?;
    if !program.is_file() {
        return Err("OpenCode was not found. Install it or set OpenCodePath in Settings.".to_string());
    }
    let status = Command::new("cmd.exe")
        .raw_arg(login_command_line(&program.to_string_lossy())?)
        .env("OPENCODE_DISABLE_PROJECT_CONFIG", "1")
        .creation_flags(CREATE_NO_WINDOW)
        .status()
        .map_err(|error| format!("Could not open the OpenCode login terminal: {error}"))?;
    if !status.success() {
        return Err("Could not open the OpenCode login terminal.".to_string());
    }
    Ok(())
}

#[cfg(not(windows))]
fn open_login_terminal(configured: &str) -> Result<(), String> {
    let path = match configured.trim() {
        "" => "opencode",
        path => path,
    };
    Err(format!(
        "Run '{}' auth login in your terminal to sign in, then click Refresh.",
        path.replace('\'', r"'\''")
    ))
}

pub(super) fn login(configured: &str) -> Value {
    match open_login_terminal(configured) {
        Ok(()) => json!({
            "ok": true,
            "message": "Opened OpenCode login terminal. Complete sign-in there, then click Refresh."
        }),
        Err(message) => json!({ "ok": false, "message": message }),
    }
}

pub fn default_opencode_config_path(fallback_dir: &Path) -> PathBuf {
    let var = |key: &str| {
        std::env::var_os(key)
            .filter(|value| !value.is_empty())
            .map(PathBuf::from)
    };
    var("OPENCODE_CONFIG_DIR")
        .or_else(|| var("XDG_CONFIG_HOME").map(|dir| dir.join("opencode")))
        .or_else(|| {
            var("HOME")
                .or_else(|| var("USERPROFILE"))
                .map(|home| home.join(".config").join("opencode"))
        })
        .unwrap_or_else(|| fallback_dir.to_path_buf())
        .join("opencode.json")
}

// Invariant: OpenCode permission rules are order sensitive, so user values are kept verbatim and in order.
#[derive(Default)]
struct Ordered(Vec<(String, Box<RawValue>)>);

impl Ordered {
    fn get(&self, key: &str) -> Option<&RawValue> {
        self.0
            .iter()
            .rev()
            .find(|(name, _)| name == key)
            .map(|(_, value)| &**value)
    }

    fn set(&mut self, key: &str, value: &impl Serialize) -> serde_json::Result<()> {
        let value = RawValue::from_string(serde_json::to_string_pretty(value)?)?;
        match self.0.iter_mut().rev().find(|(name, _)| name == key) {
            Some(entry) => entry.1 = value,
            None => self.0.push((key.to_string(), value)),
        }
        Ok(())
    }

    fn object(&self, key: &str) -> Option<serde_json::Result<Ordered>> {
        self.get(key).map(|raw| serde_json::from_str(raw.get()))
    }
}

impl<'de> Deserialize<'de> for Ordered {
    fn deserialize<D: Deserializer<'de>>(deserializer: D) -> Result<Self, D::Error> {
        struct Entries;
        impl<'de> Visitor<'de> for Entries {
            type Value = Ordered;

            fn expecting(&self, formatter: &mut fmt::Formatter) -> fmt::Result {
                formatter.write_str("a JSON object")
            }

            fn visit_map<A: MapAccess<'de>>(self, mut map: A) -> Result<Ordered, A::Error> {
                let mut entries = Vec::new();
                while let Some(entry) = map.next_entry()? {
                    entries.push(entry);
                }
                Ok(Ordered(entries))
            }
        }
        deserializer.deserialize_map(Entries)
    }
}

impl Serialize for Ordered {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        serializer.collect_map(self.0.iter().map(|(key, value)| (key, value)))
    }
}

fn validate_opencode_target(target_path: &Path, game_data_dir: Option<&Path>) -> Result<(), String> {
    let is_opencode_json = target_path
        .file_name()
        .and_then(|n| n.to_str())
        .is_some_and(|name| name.eq_ignore_ascii_case("opencode.json"));
    if !is_opencode_json {
        return Err(format!(
            "Refusing to write OpenCode MCP config: path must name an opencode.json file ({})",
            target_path.display()
        ));
    }
    if let Some(data_dir) = game_data_dir {
        if is_path_inside_directory(target_path, data_dir) {
            return Err(format!(
                "Refusing to write opencode.json inside the Fallout 4 Data directory ({})",
                target_path.display()
            ));
        }
    }
    if target_path.with_extension("jsonc").exists() {
        return Err(format!(
            "Found opencode.jsonc beside {}, which takes precedence. Use Copy OpenCode config to merge it by hand.",
            target_path.display()
        ));
    }
    Ok(())
}

fn edit_config(
    target_path: &Path,
    game_data_dir: Option<&Path>,
    edit: impl FnOnce(&mut Ordered, &mut Ordered) -> serde_json::Result<()>,
) -> Result<String, String> {
    validate_opencode_target(target_path, game_data_dir)?;
    let _guard = CONFIG_LOCK.lock().unwrap_or_else(|poisoned| poisoned.into_inner());
    let path = target_path.display();
    let existing = match fs::read_to_string(target_path) {
        Ok(raw) => Some(raw),
        Err(error) if error.kind() == ErrorKind::NotFound => None,
        Err(error) => return Err(format!("Could not read {path}: {error}")),
    };
    let text = existing.as_deref().unwrap_or("").trim_start_matches('\u{feff}');
    // Invariant: serde messages can quote file content, so only the position is reported.
    let invalid = |error: serde_json::Error| {
        format!(
            "Invalid JSON in {path} (line {}, column {}). It must be an object without comments; use Copy OpenCode config to merge it by hand.",
            error.line(),
            error.column()
        )
    };
    let serialize = |error: serde_json::Error| format!("Could not serialize opencode.json: {error}");
    let mut root: Ordered = if text.trim().is_empty() {
        let mut root = Ordered::default();
        root.set("$schema", &"https://opencode.ai/config.json")
            .map_err(serialize)?;
        root
    } else {
        serde_json::from_str(text).map_err(invalid)?
    };
    let mut mcp = root
        .object("mcp")
        .transpose()
        .map_err(|_| "opencode.json 'mcp' field must be an object".to_string())?
        .unwrap_or_default();
    edit(&mut root, &mut mcp).map_err(serialize)?;
    root.set("mcp", &mcp).map_err(serialize)?;
    let body = serde_json::to_string_pretty(&root).map_err(serialize)?;
    let linked = fs::symlink_metadata(target_path).is_ok_and(|meta| meta.file_type().is_symlink());
    let destination = if linked {
        fs::canonicalize(target_path).map_err(|error| format!("Could not follow the link {path}: {error}"))?
    } else {
        target_path.to_path_buf()
    };
    let backup = target_path.with_extension("json.fo4ide.bak");
    if existing.is_some() && !backup.exists() {
        fs::copy(target_path, backup).map_err(|error| format!("Could not back up {path} before editing: {error}"))?;
    }
    write_private_atomic(&destination, body.as_bytes())?;
    Ok(body)
}

fn server_entry(host_exe: &Path, config_dir: &Path) -> Vec<String> {
    let absolute = |path: &Path| resolve_absolute_path(path).to_string_lossy().into_owned();
    vec![
        absolute(host_exe),
        "--mcp".to_string(),
        "--config-dir".to_string(),
        absolute(config_dir),
    ]
}

fn server_name(mcp: &Ordered) -> &'static str {
    if mcp.get("fo4editor").is_none() && mcp.get("fo4ide").is_some() {
        "fo4ide"
    } else {
        "fo4editor"
    }
}

fn upsert_server(mcp: &mut Ordered, name: &str, command: &[String]) -> serde_json::Result<()> {
    let mut server = mcp.object(name).and_then(Result::ok).unwrap_or_default();
    server.set("type", &"local")?;
    server.set("command", &command)?;
    server.set("enabled", &true)?;
    mcp.set(name, &server)
}

pub fn build_opencode_mcp_config(host_exe: &Path, config_dir: &Path) -> Value {
    json!({
        "$schema": "https://opencode.ai/config.json",
        "mcp": {
            "fo4ide": {
                "type": "local",
                "command": server_entry(host_exe, config_dir),
                "enabled": true
            }
        }
    })
}

pub fn write_opencode_mcp_config(
    target_path: &Path,
    host_exe: &Path,
    config_dir: &Path,
    game_data_dir: Option<&Path>,
) -> Result<Value, String> {
    let command = server_entry(host_exe, config_dir);
    let body = edit_config(target_path, game_data_dir, |_, mcp| {
        let name = server_name(mcp);
        upsert_server(mcp, name, &command)
    })?;
    serde_json::from_str(&body).map_err(|e| format!("Could not serialize opencode.json: {e}"))
}

pub(super) fn install_mcp(
    target_path: &Path,
    host_exe: &Path,
    config_dir: &Path,
    game_data_dir: Option<&Path>,
    model: &str,
) -> Value {
    let command = server_entry(host_exe, config_dir);
    let written = edit_config(target_path, game_data_dir, |root, mcp| {
        let name = server_name(mcp);
        let mut server = mcp.object(name).and_then(Result::ok).unwrap_or_default();
        if server.get("timeout").is_none() {
            server.set("timeout", &MCP_TIMEOUT_MS)?;
            mcp.set(name, &server)?;
        }
        if !model.is_empty() {
            root.set("model", &model)?;
        }
        upsert_server(mcp, name, &command)
    });
    let path = target_path.to_string_lossy();
    match written {
        Ok(_) => json!({
            "ok": true,
            "path": path,
            "command": command,
            "model": model,
            "message": format!("Installed the FO4IDE MCP server in {path}. Restart OpenCode to connect.")
        }),
        Err(message) => json!({ "ok": false, "path": path, "message": message }),
    }
}

#[cfg(test)]
#[path = "settings_open_code_tests.rs"]
mod tests;
