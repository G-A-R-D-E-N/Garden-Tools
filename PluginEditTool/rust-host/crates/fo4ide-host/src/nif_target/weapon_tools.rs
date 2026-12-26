use std::collections::{BTreeSet, HashSet};
use std::path::{Path, PathBuf};

use radicle_ffi::weapon::WeaponFiles;
use serde_json::{json, Map, Value};

use super::state::NifTarget;
use super::studio::{refuse_inputs, require_extension, saved_reply};
use crate::nif_io::{json_arg, json_text, radicle_error, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};

struct Inputs {
    paths: Vec<PathBuf>,
    weapon: Vec<u8>,
    attachment: Vec<u8>,
    skeleton: Vec<u8>,
    clip: Vec<u8>,
    body: Vec<u8>,
    base_clip: Vec<u8>,
}

impl Inputs {
    fn files(&self) -> WeaponFiles<'_> {
        WeaponFiles {
            weapon: &self.weapon,
            attachment: &self.attachment,
            skeleton: &self.skeleton,
            clip: &self.clip,
            body: &self.body,
            base_clip: &self.base_clip,
        }
    }
}

fn request_arg(args: &[Value], index: usize) -> Result<String, RpcError> {
    let request = json_arg(args, index, "request")?;
    if !request.is_object() {
        return Err(RpcError::new("InvalidArgument", "request must be a JSON object"));
    }
    Ok(request.to_string())
}

// Invariant: sets arrive most preferred first, so the first listing of a clip carries its base.
fn listed_clips(search: &Value, filter: &str) -> Vec<(String, String)> {
    let needle = filter.trim().to_lowercase();
    let mut seen = HashSet::new();
    search["sets"]
        .as_array()
        .into_iter()
        .flatten()
        .flat_map(|set| set["clips"].as_array().into_iter().flatten())
        .filter_map(|clip| {
            let path = clip["path"].as_str()?;
            if !path.to_lowercase().contains(&needle) || !seen.insert(path.to_string()) {
                return None;
            }
            Some((path.to_string(), clip["base"].as_str().unwrap_or_default().to_string()))
        })
        .collect()
}

fn overlapping(frames: &[Value], overlaps: impl Fn(&Value) -> bool, depth: &str) -> (usize, Value) {
    let hits: Vec<&Value> = frames.iter().filter(|frame| overlaps(frame)).collect();
    let deep = |frame: &Value| frame[depth].as_f64().unwrap_or(0.0);
    let worst = hits.iter().copied().max_by(|a, b| deep(a).total_cmp(&deep(b)));
    (hits.len(), worst.cloned().unwrap_or(Value::Null))
}

fn clip_row(path: &str, report: &Value) -> (Value, bool, bool) {
    let frames = report["frames"].as_array().map(Vec::as_slice).unwrap_or_default();
    let count = |frame: &Value, key: &str| frame[key].as_u64().unwrap_or(0);
    let (body_frames, worst_body) = overlapping(
        frames,
        |frame| count(frame, "body_vertices") > count(frame, "base_body_vertices"),
        "body_depth",
    );
    let (part_frames, worst_part) = overlapping(frames, |frame| count(frame, "part_vertices") > 0, "part_depth");
    let row = json!({
        "path": path,
        "frames": frames.len(),
        "body_frames": body_frames,
        "worst_body": worst_body,
        "part_frames": part_frames,
        "worst_part": worst_part,
    });
    (row, body_frames > 0, part_frames > 0)
}

impl NifTarget {
    fn weapon_sources(&self, args: &[Value], index: usize) -> Result<Map<String, Value>, RpcError> {
        let sources = match args.get(index) {
            None | Some(Value::Null) => return Ok(Map::new()),
            Some(Value::String(text)) if text.trim().is_empty() => return Ok(Map::new()),
            _ => json_arg(args, index, "sources")?,
        };
        let Value::Object(sources) = sources else {
            return Err(RpcError::new("InvalidArgument", "sources must be a JSON object"));
        };
        for key in ["data_dir", "mo2_instance"] {
            let folder = sources.get(key).and_then(Value::as_str).unwrap_or_default().trim();
            if !folder.is_empty() {
                self.guard.validate_read_path(folder)?;
            }
        }
        Ok(sources)
    }

    // Constraint: args are [sources, plugin, weapon editor ID].
    pub(super) fn weapon_clips(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text(self.clip_search(args, 0, string_arg(args, 1), string_arg(args, 2)))
    }

    fn clip_search(&self, args: &[Value], sources_at: usize, plugin: &str, weapon: &str) -> Result<Value, RpcError> {
        let mut request = self.weapon_sources(args, sources_at)?;
        request.insert("plugin".into(), json!(plugin.trim()));
        request.insert("weapon".into(), json!(weapon.trim()));
        let reply = require_radicle(&self.runtime)?
            .weapon_clips(&Value::Object(request).to_string())
            .map_err(|e| radicle_error("WeaponClipsFailed", e))?;
        serde_json::from_str(&reply).map_err(|e| RpcError::new("WeaponClipsFailed", e.to_string()))
    }

    // Constraint: args are [weapon, attachment, skeleton, body, request, sources, plugin, weapon editor ID, path filter, base].
    pub(super) fn weapon_clipping_batch(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text((|| -> Result<Value, RpcError> {
            let mut request = json_arg(args, 4, "request")?;
            let Some(fields) = request.as_object_mut() else {
                return Err(RpcError::new("InvalidArgument", "request must be a JSON object"));
            };
            fields.insert("mode".into(), json!("clipping"));
            let request = request.to_string();
            if string_arg(args, 2).trim().is_empty() {
                return Err(RpcError::new("InvalidArgument", "skeleton is required to pose the clips"));
            }
            let arg = |index: usize| args.get(index).cloned().unwrap_or(Value::Null);
            let inputs_for = |clip: &str, base: &str| {
                let call = [arg(0), arg(1), arg(2), json!(clip), arg(3), Value::Null, json!(base), arg(5)];
                self.weapon_inputs(&call, 6)
            };
            inputs_for("", "")?;
            let search = self.clip_search(args, 5, string_arg(args, 6), string_arg(args, 7))?;
            let clips = listed_clips(&search, string_arg(args, 8));
            let chosen_base = string_arg(args, 9).trim();

            let mut flagged = Vec::new();
            let mut warnings = BTreeSet::new();
            let (mut body_overlap, mut parts_overlap, mut body_unchecked, mut failed) = (0, 0, 0, 0);
            for (path, base) in &clips {
                let base = match (chosen_base.is_empty(), base.is_empty()) {
                    (false, _) => chosen_base.to_string(),
                    (true, false) => format!("asset:{base}"),
                    (true, true) => String::new(),
                };
                let report = inputs_for(&format!("asset:{path}"), &base).and_then(|inputs| {
                    let reply = require_radicle(&self.runtime)?
                        .weapon_report(inputs.files(), &request)
                        .map_err(|e| radicle_error("WeaponReportFailed", e))?;
                    serde_json::from_str::<Value>(&reply)
                        .map_err(|e| RpcError::new("WeaponReportFailed", e.to_string()))
                });
                let report = match report {
                    Ok(report) => report,
                    Err(error) => {
                        failed += 1;
                        flagged.push(json!({ "path": path, "error": error.message }));
                        continue;
                    }
                };
                let notes = report["warnings"].as_array().into_iter().flatten();
                warnings.extend(notes.filter_map(Value::as_str).map(str::to_string));
                body_unchecked += usize::from(report["body_checked"] != true);
                let (row, body, parts) = clip_row(path, &report);
                body_overlap += usize::from(body);
                parts_overlap += usize::from(parts);
                if body || parts {
                    flagged.push(row);
                }
            }
            Ok(json!({
                "keywords": search["keywords"],
                "notes": search["notes"],
                "clips_checked": clips.len(),
                "body_overlap": body_overlap,
                "parts_overlap": parts_overlap,
                "body_not_checked": body_unchecked,
                "failed": failed,
                "warnings": warnings,
                "flagged": flagged,
            }))
        })())
    }

    // Constraint: args 0..5 are weapon, attachment, skeleton, clip and body; the last three may be empty, and clip and base may be "asset:<data path>" read through sources.
    fn weapon_inputs(&self, args: &[Value], base_at: usize) -> Result<Inputs, RpcError> {
        let sources = self.weapon_sources(args, base_at + 1)?;
        let mut paths = Vec::new();
        let mut read = |index: usize, label: &str, required: bool| -> Result<Vec<u8>, RpcError> {
            let raw = string_arg(args, index).trim();
            if raw.is_empty() {
                if required {
                    return Err(RpcError::new("InvalidArgument", format!("{label} is required")));
                }
                return Ok(Vec::new());
            }
            if let Some(asset) = raw.strip_prefix("asset:").filter(|_| index == 3 || index == base_at) {
                let mut request = sources.clone();
                request.insert("path".into(), json!(asset));
                return require_radicle(&self.runtime)?
                    .weapon_clip_read(&Value::Object(request).to_string())
                    .map_err(|e| radicle_error("WeaponClipReadFailed", e));
            }
            let (path, bytes) = self.guard.read_input(raw)?;
            paths.push(path);
            Ok(bytes)
        };
        let weapon = read(0, "weapon NIF", true)?;
        let attachment = read(1, "attachment NIF", true)?;
        let skeleton = read(2, "skeleton", false)?;
        let clip = read(3, "animation", false)?;
        let body = read(4, "body NIF", false)?;
        let base_clip = read(base_at, "base pose animation", false)?;
        Ok(Inputs { paths, weapon, attachment, skeleton, clip, body, base_clip })
    }

    pub(super) fn weapon_report(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text((|| -> Result<Value, RpcError> {
            let request = request_arg(args, 5)?;
            let inputs = self.weapon_inputs(args, 6)?;
            let reply = require_radicle(&self.runtime)?
                .weapon_report(inputs.files(), &request)
                .map_err(|e| radicle_error("WeaponReportFailed", e))?;
            let mut value: Value =
                serde_json::from_str(&reply).map_err(|e| RpcError::new("WeaponReportFailed", e.to_string()))?;
            value["source"] = json!(crate::update_install::sha256_hex(&inputs.attachment));
            Ok(value)
        })())
    }

    // Constraint: args are [weapon, attachment, request, output PNG, overwrite]; an empty output only returns the picture.
    pub(super) fn weapon_sheet(&self, args: &[Value]) -> Result<Value, RpcError> {
        json_text((|| -> Result<Value, RpcError> {
            let mut request = match args.get(2) {
                None | Some(Value::Null) => json!({}),
                Some(Value::String(text)) if text.trim().is_empty() => json!({}),
                _ => json_arg(args, 2, "request")?,
            };
            let Some(fields) = request.as_object_mut() else {
                return Err(RpcError::new("InvalidArgument", "request must be a JSON object"));
            };
            let inputs = self.weapon_inputs(&args[..args.len().min(2)], 5)?;
            for (key, path) in ["base_name", "new_name"].into_iter().zip(&inputs.paths) {
                let stem = path.file_stem().unwrap_or_default().to_string_lossy();
                fields.entry(key).or_insert_with(|| json!(stem));
            }
            let output = string_arg(args, 3).trim();
            let overwrite = bool_arg(args, 4);
            let out = if output.is_empty() {
                None
            } else {
                require_extension(output, "png")?;
                let out = self.guard.prepare_output(output, None, overwrite)?;
                let used: Vec<&Path> = inputs.paths.iter().map(PathBuf::as_path).collect();
                refuse_inputs(&out, &used)?;
                Some(out)
            };
            let (png, report) = require_radicle(&self.runtime)?
                .weapon_sheet(inputs.files(), &request.to_string())
                .map_err(|e| radicle_error("WeaponSheetFailed", e))?;
            let mut value: Value =
                serde_json::from_str(&report).map_err(|e| RpcError::new("WeaponSheetFailed", e.to_string()))?;
            if let Some(out) = &out {
                self.guard.write_output(out, &png, overwrite)?;
            }
            value["saved"] = json!(out.map(|out| out.display().to_string()));
            value["png"] = json!(crate::base64::encode(&png));
            Ok(value)
        })())
    }

    // Constraint: after the five input paths come request, output, expected source hash, overwrite, base clip and sources.
    pub(super) fn weapon_save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args, 5)?;
        let overwrite = bool_arg(args, 8);
        let inputs = self.weapon_inputs(args, 9)?;
        let source: &Path = &inputs.paths[1];
        let out = self.guard.prepare_output(string_arg(args, 6), None, overwrite)?;
        // Constraint: every input is refused as the output, so a user's mesh is never replaced by its own export.
        let used: Vec<&Path> = inputs.paths.iter().map(PathBuf::as_path).collect();
        refuse_inputs(&out, &used)?;
        let (bytes, report) = require_radicle(&self.runtime)?
            .weapon_write(inputs.files(), &request)
            .map_err(|e| radicle_error("WeaponWriteFailed", e))?;
        self.require_unchanged(source, string_arg(args, 7))?;
        let replaced = out.exists();
        let (verify, failed) = self.write_and_verify(&out, &bytes, Some(source), overwrite)?;
        let report: Value =
            serde_json::from_str(&report).map_err(|e| RpcError::new("WeaponWriteFailed", e.to_string()))?;
        let warnings: String = report["warnings"]
            .as_array()
            .into_iter()
            .flatten()
            .filter_map(Value::as_str)
            .map(|warning| format!("\nWarning: {warning}"))
            .collect();
        let backup = if replaced { format!("\nBackup of the replaced file: {}.bak1", out.display()) } else { String::new() };
        Ok(saved_reply("weapon", &out, &format!("{verify}{warnings}{backup}"), failed))
    }
}

#[cfg(test)]
#[path = "weapon_tools_tests.rs"]
mod tests;
