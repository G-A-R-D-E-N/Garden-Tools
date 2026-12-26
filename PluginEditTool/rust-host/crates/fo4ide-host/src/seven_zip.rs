//! Mod archive extraction through a user-installed 7-Zip, for 7z, rar and zip64.

use std::path::{Path, PathBuf};
use std::process::{Command, Output, Stdio};

use crate::update_zip::safe_relative_path;

const MAX_UNPACKED_BYTES: u64 = 32 * 1024 * 1024 * 1024;

/// FO4IDE_7ZIP, then the standard install folders, then PATH.
pub(crate) fn find() -> Option<PathBuf> {
    let env = |name: &str| std::env::var_os(name).filter(|value| !value.is_empty()).map(PathBuf::from);
    let installed = ["ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"]
        .iter()
        .filter_map(|name| env(name))
        .map(|dir| dir.join("7-Zip").join("7z.exe"));
    let names: &[&str] = if cfg!(windows) { &["7z.exe"] } else { &["7z", "7zz"] };
    let on_path = std::env::var_os("PATH")
        .map(|path| std::env::split_paths(&path).flat_map(|dir| names.iter().map(move |name| dir.join(name))).collect::<Vec<_>>())
        .unwrap_or_default();
    env("FO4IDE_7ZIP").into_iter().chain(installed).chain(on_path).find(|candidate| candidate.is_file())
}

fn run(exe: &Path, args: &[&std::ffi::OsStr]) -> Result<Output, String> {
    let mut command = Command::new(exe);
    // Constraint: an empty -p and a closed stdin make a protected archive fail instead of prompting.
    command.args(args).stdin(Stdio::null());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        command.creation_flags(CREATE_NO_WINDOW);
    }
    let output = command.output().map_err(|e| format!("could not run {}: {e}", exe.display()))?;
    if output.status.success() {
        return Ok(output);
    }
    let detail = String::from_utf8_lossy(&output.stderr).trim().to_string();
    Err(format!("7-Zip failed ({}): {detail}", output.status))
}

/// Refuses any `7z l -slt` listing that could write outside the destination.
pub(crate) fn check_listing(listing: &str) -> Result<(), String> {
    let entries = listing.split_once("----------").map(|(_, rest)| rest).ok_or("7-Zip listed no entries")?;
    let mut unpacked = 0u64;
    for line in entries.lines() {
        let Some((key, value)) = line.split_once(" =") else {
            continue;
        };
        let value = value.strip_prefix(' ').unwrap_or(value);
        match key {
            "Path" if safe_relative_path(value).is_none() => return Err(format!("unsafe entry name: {value}")),
            "Symbolic Link" | "Hard Link" | "Copy Link" if !value.is_empty() => {
                return Err("the archive holds a link entry".to_string());
            }
            "Attributes" if value.split_whitespace().any(|part| part.len() == 10 && part.starts_with('l')) => {
                return Err("the archive holds a link entry".to_string());
            }
            "Encrypted" if value == "+" => return Err("the archive is password protected".to_string()),
            "Size" => unpacked = unpacked.saturating_add(value.parse().unwrap_or(0)),
            _ => {}
        }
    }
    if unpacked > MAX_UNPACKED_BYTES {
        return Err("archive unpacks to more than the size limit".to_string());
    }
    Ok(())
}

pub(crate) fn extract(exe: &Path, archive: &Path, destination: &Path) -> Result<(), String> {
    let listed = run(
        exe,
        &["l".as_ref(), "-slt".as_ref(), "-sccUTF-8".as_ref(), "-p".as_ref(), "--".as_ref(), archive.as_os_str()],
    )?;
    let listing = String::from_utf8(listed.stdout).map_err(|_| "7-Zip listing is not UTF-8")?;
    check_listing(&listing)?;
    let mut output = std::ffi::OsString::from("-o");
    output.push(destination);
    run(
        exe,
        &["x".as_ref(), "-y".as_ref(), "-p".as_ref(), &output, "--".as_ref(), archive.as_os_str()],
    )?;
    Ok(())
}

#[cfg(test)]
#[path = "seven_zip_tests.rs"]
mod tests;
