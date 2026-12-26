use std::io::{self, BufRead, Write};
use std::path::{Path, PathBuf};

use radicle_ffi::RadicleLibrary;
use serde_json::value::RawValue;
use serde_json::{json, Value};

use crate::runtime::RadicleRuntime;
use crate::settings::SettingsStore;

const MAX_MESSAGE_BYTES: usize = 64 * 1024 * 1024;

fn invalid(message: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, message.to_string())
}

fn read_message(input: &mut impl BufRead) -> io::Result<Option<Vec<u8>>> {
    let mut length = None;
    loop {
        let mut line = String::new();
        if input.read_line(&mut line)? == 0 {
            return Ok(None);
        }
        let line = line.trim_end_matches(['\r', '\n']);
        if line.is_empty() {
            break;
        }
        if let Some((name, value)) = line.split_once(':') {
            if name.eq_ignore_ascii_case("Content-Length") {
                length = value.trim().parse::<usize>().ok();
            }
        }
    }
    let length = length.ok_or_else(|| invalid("a message has no Content-Length header"))?;
    if length > MAX_MESSAGE_BYTES {
        return Err(invalid("a message is larger than the server accepts"));
    }
    let mut body = vec![0u8; length];
    input.read_exact(&mut body)?;
    Ok(Some(body))
}

fn write_messages(output: &mut impl Write, messages_json: &str) -> io::Result<()> {
    let messages: Vec<Box<RawValue>> = serde_json::from_str(messages_json)?;
    for message in messages {
        let text = message.get();
        write!(output, "Content-Length: {}\r\n\r\n{text}", text.len())?;
    }
    output.flush()
}

/// The command an external editor must spawn to reach this server.
pub(crate) fn client_command(host_exe: &Path, config_dir: &Path) -> Value {
    let abs_config = if config_dir.is_absolute() {
        config_dir.to_path_buf()
    } else {
        std::env::current_dir()
            .map(|cwd| cwd.join(config_dir))
            .unwrap_or_else(|_| config_dir.to_path_buf())
    };
    json!({
        "command": host_exe.to_string_lossy(),
        "args": ["--papyrus-lsp", "--config-dir", abs_config.to_string_lossy()],
    })
}

/// Serves the Language Server Protocol until `exit` or end of input and returns the process exit code.
pub fn run(
    config_dir: &Path,
    radicle_dll: Option<&Path>,
    host_exe: &Path,
    imports: &[PathBuf],
    input: &mut impl BufRead,
    output: &mut impl Write,
) -> Result<i32, String> {
    let runtime = RadicleRuntime::from_discovery(radicle_dll, host_exe.parent());
    let library: RadicleLibrary = runtime.library.ok_or_else(|| {
        runtime
            .load_error
            .unwrap_or_else(|| "radicle.dll was not found; pass --radicle-dll".to_string())
    })?;
    let store = SettingsStore::new(config_dir.join("settings.json"));
    let (settings, _) = crate::load_settings_or_defaults(&store);
    let base_imports: Vec<String> = settings
        .papyrus_base_imports
        .split(';')
        .map(str::trim)
        .filter(|root| !root.is_empty())
        .map(ToString::to_string)
        .collect();
    let joined = imports
        .iter()
        .map(|root| root.to_string_lossy().into_owned())
        .collect::<Vec<_>>()
        .join(";");

    let mut server = library
        .papyrus_language_server((!joined.is_empty()).then_some(joined.as_str()), &base_imports)
        .map_err(|e| e.to_string())?;
    while let Some(message) = read_message(input).map_err(|e| e.to_string())? {
        let replies = server.handle(&message).map_err(|e| e.to_string())?;
        write_messages(output, &replies.messages_json).map_err(|e| e.to_string())?;
        if let Some(code) = replies.exit_code {
            return Ok(code);
        }
    }
    Ok(1)
}

#[cfg(test)]
mod tests {
    use super::{client_command, read_message, write_messages};
    use std::path::Path;

    #[test]
    fn the_editor_command_starts_the_server_on_the_same_settings() {
        let command = client_command(Path::new("host.exe"), Path::new("cfg"));
        let expected_cfg = std::env::current_dir().unwrap().join("cfg");
        assert_eq!(command["command"], "host.exe");
        assert_eq!(
            command["args"],
            serde_json::json!(["--papyrus-lsp", "--config-dir", expected_cfg.to_string_lossy()])
        );
    }

    #[test]
    fn framed_messages_are_read_back_one_at_a_time() {
        let mut input: &[u8] =
            b"Content-Type: x\r\ncontent-length: 2\r\n\r\n{}Content-Length: 4\r\n\r\nnull";
        assert_eq!(read_message(&mut input).unwrap().unwrap(), b"{}");
        assert_eq!(read_message(&mut input).unwrap().unwrap(), b"null");
        assert!(read_message(&mut input).unwrap().is_none());
    }

    #[test]
    fn a_header_block_without_a_length_is_refused() {
        let mut input: &[u8] = b"Content-Type: x\r\n\r\n{}";
        assert!(read_message(&mut input).is_err());
    }

    #[test]
    fn replies_are_framed_by_byte_length() {
        let mut out = Vec::new();
        write_messages(&mut out, "[{\"a\":\"\u{e9}\"},{}]").unwrap();
        assert_eq!(
            String::from_utf8(out).unwrap(),
            "Content-Length: 10\r\n\r\n{\"a\":\"\u{e9}\"}Content-Length: 2\r\n\r\n{}"
        );
    }
}
