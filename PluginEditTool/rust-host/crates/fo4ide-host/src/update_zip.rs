//! Zip extraction for update archives; refuses links and names that leave the destination.

use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};

use flate2::read::DeflateDecoder;

const MAX_UNPACKED_BYTES: u64 = 2 * 1024 * 1024 * 1024;

fn field(data: &[u8], at: usize, len: usize) -> Result<&[u8], String> {
    at.checked_add(len)
        .and_then(|end| data.get(at..end))
        .ok_or_else(|| "truncated archive".to_string())
}

fn u16_at(data: &[u8], at: usize) -> Result<usize, String> {
    let b = field(data, at, 2)?;
    Ok(usize::from(u16::from_le_bytes([b[0], b[1]])))
}

fn u32_at(data: &[u8], at: usize) -> Result<u32, String> {
    let b = field(data, at, 4)?;
    Ok(u32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn is_safe_component(part: &str) -> bool {
    let stem = part.split('.').next().unwrap_or_default().trim_end().to_ascii_uppercase();
    let numbered_device = stem
        .strip_prefix("COM")
        .or_else(|| stem.strip_prefix("LPT"))
        .is_some_and(|rest| {
            let mut digits = rest.chars();
            let digit = digits.next().is_some_and(|c| c.is_ascii_digit() || "\u{b9}\u{b2}\u{b3}".contains(c));
            digit && digits.next().is_none()
        });
    let device = numbered_device || matches!(stem.as_str(), "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$");
    // Constraint: a trailing dot also rejects "." and "..".
    !part.is_empty()
        && !part.ends_with(['.', ' '])
        && !part.chars().any(|c| c.is_control() || ":<>\"|?*".contains(c))
        && !device
}

pub(crate) fn safe_relative_path(name: &str) -> Option<PathBuf> {
    let name = name.replace('\\', "/");
    let mut path = PathBuf::new();
    for part in name.strip_suffix('/').unwrap_or(&name).split('/') {
        if !is_safe_component(part) {
            return None;
        }
        path.push(part);
    }
    Some(path)
}

pub(crate) fn extract(zip: &[u8], destination: &Path) -> Result<(), String> {
    let end = zip
        .len()
        .checked_sub(22)
        .and_then(|last| {
            let first = last.saturating_sub(0xFFFF);
            (first..=last).rev().find(|&at| zip[at..].starts_with(b"PK\x05\x06"))
        })
        .ok_or("not a zip archive")?;
    let count = u16_at(zip, end + 10)?;
    let mut at = u32_at(zip, end + 16)? as usize;
    if count == 0xFFFF || at == 0xFFFF_FFFF {
        return Err("zip64 archives are not supported".to_string());
    }
    let mut unpacked = 0u64;
    for _ in 0..count {
        if field(zip, at, 4)? != b"PK\x01\x02" {
            return Err("damaged central directory".to_string());
        }
        let flags = u16_at(zip, at + 8)?;
        let method = u16_at(zip, at + 10)?;
        let crc = u32_at(zip, at + 16)?;
        let packed = u32_at(zip, at + 20)? as usize;
        let size = u32_at(zip, at + 24)? as usize;
        let name_len = u16_at(zip, at + 28)?;
        let skip = u16_at(zip, at + 30)? + u16_at(zip, at + 32)?;
        let attributes = u32_at(zip, at + 38)?;
        let local = u32_at(zip, at + 42)? as usize;
        let name = std::str::from_utf8(field(zip, at + 46, name_len)?).map_err(|_| "entry name is not UTF-8")?;
        at += 46 + name_len + skip;

        let relative = safe_relative_path(name).ok_or_else(|| format!("unsafe entry name: {name}"))?;
        // Constraint: 0o120000 is a Unix symlink, 0x400 a Windows reparse point.
        if (attributes >> 16) & 0o170000 == 0o120000 || attributes & 0x400 != 0 {
            return Err(format!("link entry: {name}"));
        }
        let target = destination.join(relative);
        if name.ends_with(['/', '\\']) {
            fs::create_dir_all(&target).map_err(|e| format!("{name}: {e}"))?;
            continue;
        }
        if flags & 1 != 0 {
            return Err(format!("encrypted entry: {name}"));
        }
        if field(zip, local, 4)? != b"PK\x03\x04" {
            return Err(format!("damaged entry: {name}"));
        }
        let start = local + 30 + u16_at(zip, local + 26)? + u16_at(zip, local + 28)?;
        let data = field(zip, start, packed)?;
        unpacked += size as u64;
        if unpacked > MAX_UNPACKED_BYTES {
            return Err("archive unpacks to more than the size limit".to_string());
        }
        let mut bytes = Vec::new();
        match method {
            0 => bytes.extend_from_slice(data),
            8 => {
                DeflateDecoder::new(data)
                    .take(size as u64 + 1)
                    .read_to_end(&mut bytes)
                    .map_err(|e| format!("{name}: {e}"))?;
            }
            _ => return Err(format!("unsupported compression in {name}")),
        }
        if bytes.len() != size || crc32fast::hash(&bytes) != crc {
            return Err(format!("damaged entry: {name}"));
        }
        if let Some(parent) = target.parent() {
            fs::create_dir_all(parent).map_err(|e| format!("{name}: {e}"))?;
        }
        fs::File::create_new(&target)
            .and_then(|mut file| file.write_all(&bytes))
            .map_err(|e| format!("{name}: {e}"))?;
    }
    Ok(())
}
