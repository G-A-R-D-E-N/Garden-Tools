use serde_json::Value;

use super::SwfError;

pub(super) const MAX_SWF_FILE_BYTES: u64 = 256 * 1024 * 1024;

pub(super) fn expected_arguments(method: &str) -> Option<&'static str> {
    Some(match method {
        "Open" | "OpenArchived" | "OpenAsset" | "SaveTo" => "s",
        "Timeline" | "ReadEditText" | "PlacementMatrix" | "AbcText" | "BitmapPng"
        | "BitmapJpeg" | "Avm1Disassemble" => "i",
        "FrameLabels" | "ShapeSvg" | "PlacementList" => "h",
        "FrameSvg" => "u",
        "Frame" | "Disassemble" => "ii",
        "RenameLabel" => "his",
        "AddLabel" => "ush",
        "RemoveLabel" => "hi",
        "EditEditText" => "isszzzz",
        "SetDepth" => "ih",
        "SetTransform" => "izzzzzz",
        "InsertKeyframe" => "iu",
        "ImportBitmap" => "shh",
        "InsertAbcInstruction" | "ReplaceAbcInstruction" => "iuis",
        "ApplyAbcText" => "is",
        "Decompile" => "issu",
        "CompileAbcAs3" => "ius",
        "EditAbcAs3Class" => "iuus",
        "AbcBlocks" | "ActionTags" | "Characters" | "InspectText" | "Placements" | "Redo"
        | "Save" | "State" | "Undo" | "ArchiveSwfs" => "",
        _ => return None,
    })
}

pub(super) fn integer_arg(value: &Value) -> Option<i64> {
    if let Some(n) = value.as_i64() {
        return Some(n);
    }
    let f = value.as_f64()?;
    (f.fract() == 0.0 && f.abs() < 9.0e15).then_some(f as i64)
}

pub(super) fn argument_refusal(kinds: &str, args: &[Value]) -> Option<String> {
    for (index, kind) in kinds.chars().enumerate() {
        let position = format!("argument {index}");
        let Some(value) = args.get(index) else {
            return Some(format!("{position} is missing"));
        };
        if kind == 's' {
            if !value.is_string() {
                return Some(format!("{position} must be a string"));
            }
            continue;
        }
        let Some(number) = integer_arg(value) else {
            return Some(format!("{position} must be an integer"));
        };
        match kind {
            'h' if !(0..=65_535).contains(&number) => {
                return Some(format!("{position} must be an integer from 0..65535"));
            }
            'u' if !(0..=i64::from(u32::MAX)).contains(&number) => {
                return Some(format!("{position} must be an integer from 0..4294967295"));
            }
            'z' if i32::try_from(number).is_err() => {
                return Some(format!("{position} must fit a 32-bit integer"));
            }
            'i' if number < 0 => return Some(format!("{position} must not be negative")),
            _ => {}
        }
    }
    None
}

fn int(args: &[Value], index: usize) -> i64 {
    args.get(index).and_then(integer_arg).unwrap_or(0)
}

pub(super) fn idx(args: &[Value], index: usize) -> usize {
    int(args, index) as usize
}

pub(super) fn u16_at(args: &[Value], index: usize) -> u16 {
    int(args, index) as u16
}

pub(super) fn u32_at(args: &[Value], index: usize) -> u32 {
    int(args, index) as u32
}

pub(super) fn i32_at(args: &[Value], index: usize) -> i32 {
    int(args, index) as i32
}

pub(super) fn parse_hex_color(raw: &str) -> Result<Option<u32>, SwfError> {
    let mut text = raw.trim();
    while let Some(rest) = text.strip_prefix('#') {
        text = rest;
    }
    if text.len() > 2 && text.get(..2).is_some_and(|p| p.eq_ignore_ascii_case("0x")) {
        text = &text[2..];
    }
    if text.is_empty() {
        return Ok(None);
    }
    if !text.bytes().all(|b| b.is_ascii_hexdigit()) {
        return Err(SwfError::text(format!(
            "the color is not hexadecimal: {raw}"
        )));
    }
    u32::from_str_radix(text, 16)
        .map(Some)
        .map_err(|_| SwfError::text(format!("the color does not fit 32 bits: {raw}")))
}

pub(super) fn parse_label_row(row: &str) -> Option<(i64, u64, &str)> {
    let mut parts = row.splitn(3, '\t');
    let index = parts.next()?.parse().ok()?;
    let frame = parts.next()?.parse().ok()?;
    Some((index, frame, parts.next()?))
}

pub(super) fn normalize_asset_path(name: &str) -> Result<String, SwfError> {
    if name.contains(':') {
        return Err(SwfError::text(
            "asset path must not contain a drive or stream name",
        ));
    }
    let lowered = name.to_ascii_lowercase().replace('\\', "/");
    let mut parts: Vec<&str> = Vec::new();
    for part in lowered.split('/').filter(|p| !p.is_empty()) {
        if part == "." || part == ".." {
            return Err(SwfError::text(
                "asset path must not contain . or .. components",
            ));
        }
        parts.push(part);
    }
    while parts.first() == Some(&"data") {
        parts.remove(0);
    }
    if parts.is_empty() {
        return Err(SwfError::text("asset path is empty"));
    }
    Ok(parts.join("/"))
}
