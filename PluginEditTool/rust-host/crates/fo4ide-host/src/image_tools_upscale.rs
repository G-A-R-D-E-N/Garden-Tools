use std::ffi::OsString;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::time::Duration;

use crate::assistant_transport::run_cli;
use crate::image_tools_sources::MAX_IMAGE_BYTES;
use crate::rpc::RpcError;

const UPSCALE_TIMEOUT: Duration = Duration::from_secs(300);
const ERROR_TAIL_CHARS: usize = 400;
const HINT: &str = "Set an image upscaler program in Settings (imageUpscalerPath); FO4IDE does not ship one";

fn failed(message: impl Into<String>) -> RpcError {
    RpcError::new("UpscaleFailed", message)
}

pub(crate) fn upscaler_program(configured: &str) -> Result<PathBuf, RpcError> {
    let program = PathBuf::from(configured.trim());
    if program.is_file() {
        return Ok(std::path::absolute(&program).unwrap_or(program));
    }
    Err(RpcError::new("UpscalerMissing", HINT))
}

pub(crate) struct Upscaler<'a> {
    pub(crate) program: &'a Path,
    pub(crate) model: &'a str,
    pub(crate) scale: u64,
}

fn upscaler_args(input: &Path, output: &Path, model: &str, scale: u64) -> Vec<OsString> {
    let mut args: Vec<OsString> = vec!["--input".into(), input.into(), "--output".into(), output.into()];
    if !model.is_empty() {
        args.push("--model".into());
        args.push(model.into());
    }
    args.push("--scale".into());
    args.push(scale.to_string().into());
    args
}

pub(crate) fn run_upscaler(upscaler: &Upscaler<'_>, png: &[u8]) -> Result<Vec<u8>, RpcError> {
    let Upscaler { program, model, scale } = *upscaler;
    let io = |e: std::io::Error| failed(e.to_string());
    let work = tempfile::tempdir().map_err(io)?;
    let input = work.path().join("input.png");
    let output = work.path().join("output.png");
    fs::write(&input, png).map_err(io)?;
    let mut command = Command::new(program);
    command.args(upscaler_args(&input, &output, model, scale));
    if let Some(folder) = program.parent().filter(|folder| !folder.as_os_str().is_empty()) {
        command.current_dir(folder);
    }
    let run = run_cli(&mut command, "", UPSCALE_TIMEOUT)
        .map_err(|e| RpcError::new("UpscalerStartFailed", format!("The upscaler did not start: {e}")))?;
    if run.timed_out {
        return Err(failed("The upscaler ran for more than 300 seconds and was stopped"));
    }
    if run.code != 0 {
        let text = if run.stderr.trim().is_empty() { run.stdout.trim() } else { run.stderr.trim() };
        let skip = text.chars().count().saturating_sub(ERROR_TAIL_CHARS);
        let tail: String = text.chars().skip(skip).collect();
        return Err(failed(format!("The upscaler exited with code {}: {tail}", run.code)));
    }
    let written = fs::metadata(&output).map_err(|_| failed("The upscaler wrote no output image"))?;
    if written.len() > MAX_IMAGE_BYTES {
        return Err(failed("The upscaled image is too large"));
    }
    fs::read(&output).map_err(io)
}

#[cfg(test)]
mod tests {
    use super::*;

    // Detects: an empty model name sent as an empty argument, which shifts the scale value for the program.
    #[test]
    fn the_model_flag_is_left_out_when_no_model_is_given() {
        let args = upscaler_args(Path::new("a.png"), Path::new("b.png"), "", 2);
        assert_eq!(args, ["--input", "a.png", "--output", "b.png", "--scale", "2"].map(OsString::from));
        let args = upscaler_args(Path::new("a.png"), Path::new("b.png"), "4x_model", 4);
        assert_eq!(args[4..], ["--model", "4x_model", "--scale", "4"].map(OsString::from));
    }
}
