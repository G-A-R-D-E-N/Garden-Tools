use std::path::{Path, PathBuf};

use radicle_ffi::RadicleError;
use serde_json::{json, Value};

use super::studio::{arg, parse_report, refuse_inputs, require_extension};
use super::state::{geometry_value, NifTarget};
use crate::nif_io::{back_up, block_arg, json_arg, json_text, radicle_error, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::write_guard::is_path_writable_under;

fn slider_error(err: RadicleError) -> RpcError {
    radicle_error("NifSliderFailed", err)
}

// Constraint: an earlier snapshot may be the only copy of a version, so it is never reused.
fn snapshot_preset(path: &Path) -> std::io::Result<PathBuf> {
    let mut source = std::fs::File::open(path)?;
    let mut number = 0u32;
    loop {
        let snapshot = path.with_extension(format!("xml.{number}.fo4ide-tmp"));
        match std::fs::OpenOptions::new().write(true).create_new(true).open(&snapshot) {
            Ok(mut copy) => {
                if let Err(e) = std::io::copy(&mut source, &mut copy) {
                    let _ = std::fs::remove_file(&snapshot);
                    return Err(e);
                }
                return Ok(snapshot);
            }
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => number += 1,
            Err(e) => return Err(e),
        }
    }
}

fn studio_reply(report: &str, out: Option<&Path>) -> Result<Value, RpcError> {
    let mut reply = parse_report(report)?;
    reply["dry_run"] = json!(out.is_none());
    reply["saved"] = json!(out.map(|p| p.to_string_lossy()).unwrap_or_default());
    Ok(reply)
}

impl NifTarget {
    fn slider_files(
        &self,
        request: &mut Value,
        prefix: &str,
        args: &[Value],
        first: usize,
    ) -> Result<Vec<PathBuf>, RpcError> {
        let mut used = Vec::new();
        for (offset, key) in ["osp", "osd", "tri"].into_iter().enumerate() {
            if let Some(path) = self.optional_input(args, first + offset)? {
                request[format!("{prefix}{key}")] = json!(path.to_string_lossy());
                used.push(path);
            }
        }
        request[format!("{prefix}set")] = arg(args, first + 3);
        Ok(used)
    }

    // Constraint: a studio output never replaces one of its own inputs, even with overwrite.
    fn studio_output(
        &self,
        raw: &str,
        inputs: &[PathBuf],
        dry_run: bool,
        overwrite: bool,
    ) -> Result<Option<PathBuf>, RpcError> {
        if dry_run {
            return Ok(None);
        }
        let inputs: Vec<&Path> = inputs.iter().map(PathBuf::as_path).collect();
        refuse_inputs(Path::new(raw.trim()), &inputs)?;
        self.guard.prepare_output(raw, None, overwrite).map(Some)
    }

    fn preview_geometry(&self, bytes: &[u8]) -> Result<Value, RpcError> {
        let lib = require_radicle(&self.runtime)?;
        lib.nif_open(bytes)
            .and_then(|doc| geometry_value(lib, bytes, &doc, false))
            .map_err(slider_error)
    }

    fn slider_list(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = json!({});
        self.slider_files(&mut request, "", args, 1)?;
        let (_, _, doc) = self.open(string_arg(args, 0))?;
        parse_report(&doc.slider_list(&request.to_string()).map_err(slider_error)?)
    }

    fn slider_apply(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = json!({ "sliders": json_arg(args, 6, "sliders")? });
        let mut inputs = self.slider_files(&mut request, "", args, 2)?;
        inputs.push(PathBuf::from(string_arg(args, 0).trim()));
        let overwrite = bool_arg(args, 8);
        let out = self.studio_output(string_arg(args, 1), &inputs, bool_arg(args, 7), overwrite)?;
        let (source, _, doc) = self.open(string_arg(args, 0))?;
        let (bytes, report) = doc.slider_apply(&request.to_string()).map_err(slider_error)?;
        let mut reply = studio_reply(&report, out.as_deref())?;
        if bool_arg(args, 10) {
            reply["geometry"] = self.preview_geometry(&bytes)?;
        }
        if let Some(out) = out {
            self.require_unchanged(&source, string_arg(args, 9))?;
            self.write_nif(&out, &bytes, Some(&source), overwrite)?;
        }
        Ok(reply)
    }

    fn slider_conform(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = json!({
            "body_block": block_arg(args, 3, "body block")?,
            "blocks": arg(args, 4),
            "mode": arg(args, 5),
            "offset": arg(args, 6),
            "max_distance": arg(args, 7),
            "body_sliders": arg(args, 12),
        });
        let mut inputs = self.slider_files(&mut request, "body_", args, 8)?;
        let (outfit_path, outfit) = self.guard.read_input(string_arg(args, 0))?;
        let (body_path, body) = self.guard.read_input(string_arg(args, 2))?;
        inputs.extend([outfit_path.clone(), body_path]);
        let overwrite = bool_arg(args, 14);
        let out = self.studio_output(string_arg(args, 1), &inputs, bool_arg(args, 13), overwrite)?;
        let (bytes, report) = require_radicle(&self.runtime)?
            .nif_slider_conform(&body, &outfit, &request.to_string())
            .map_err(slider_error)?;
        let mut reply = studio_reply(&report, out.as_deref())?;
        if bool_arg(args, 16) {
            reply["geometry"] = self.preview_geometry(&bytes)?;
        }
        if let Some(out) = out {
            self.require_unchanged(&outfit_path, string_arg(args, 15))?;
            self.write_nif(&out, &bytes, Some(&outfit_path), overwrite)?;
        }
        Ok(reply)
    }

    fn slider_presets(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.guard.validate_read_file(string_arg(args, 0))?;
        let request = json!({ "preset_path": path.to_string_lossy() }).to_string();
        let report = require_radicle(&self.runtime)?
            .nif_slider_presets_list(&request)
            .map_err(slider_error)?;
        parse_report(&report)
    }

    fn slider_preset_weights(&self, args: &[Value]) -> Result<Value, RpcError> {
        let preset_path = self.guard.validate_read_file(string_arg(args, 1))?;
        let mut request = json!({
            "preset_path": preset_path.to_string_lossy(),
            "preset": arg(args, 2),
            "size": arg(args, 3),
        });
        self.slider_files(&mut request, "", args, 4)?;
        let (_, _, doc) = self.open(string_arg(args, 0))?;
        parse_report(&doc.slider_preset_weights(&request.to_string()).map_err(slider_error)?)
    }

    fn slider_save_preset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw = string_arg(args, 0).trim();
        require_extension(raw, "xml")?;
        // Constraint: Radicle merges into the existing preset file and writes it itself.
        let path = self.guard.prepare_output(raw, None, true)?;
        let request = json!({
            "preset_path": path.to_string_lossy(),
            "preset": arg(args, 1),
            "size": arg(args, 2),
            "set": arg(args, 3),
            "sliders": json_arg(args, 4, "sliders")?,
            "overwrite": bool_arg(args, 5),
            "other_sliders": arg(args, 6),
            "groups": arg(args, 7),
        })
        .to_string();
        let library = require_radicle(&self.runtime)?;
        let backup_error = |e: std::io::Error| {
            RpcError::new("WriteFailed", format!("Could not back up {}: {e}", path.display()))
        };
        // Constraint: the old file is copied before Radicle rewrites it and kept only if the save succeeds.
        let snapshot = path.exists().then(|| snapshot_preset(&path)).transpose().map_err(backup_error)?;
        let report = library.nif_slider_preset_save(&request);
        if let Some(snapshot) = &snapshot {
            if report.is_ok() {
                back_up(snapshot, &path, snapshot).map_err(|e| {
                    RpcError::new(
                        "WriteFailed",
                        format!("Preset saved, but the previous version was not backed up; it is at {}: {e}", snapshot.display()),
                    )
                })?;
            }
            let _ = std::fs::remove_file(snapshot);
        }
        parse_report(&report.map_err(slider_error)?)
    }

    fn slider_categories(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.guard.validate_read_path(string_arg(args, 0))?;
        let request = json!({ "path": path.to_string_lossy() }).to_string();
        let report = require_radicle(&self.runtime)?
            .nif_slider_categories(&request)
            .map_err(slider_error)?;
        parse_report(&report)
    }

    // Constraint: Radicle contains every output inside data_dir, so only data_dir is guarded here.
    fn check_batch_dir(&self, raw: &str) -> Result<(), RpcError> {
        let dir = Path::new(raw);
        if !self.guard.write_roots().iter().any(|root| is_path_writable_under(dir, root)) {
            return Err(RpcError::new(
                "OutputDirNotAllowed",
                format!("Refusing to write {raw} outside configured workspace/output roots"),
            ));
        }
        self.guard.check_write_guard(dir, false).map(|_| ())
    }

    fn slider_batch_build(&self, args: &[Value]) -> Result<Value, RpcError> {
        let osps = json_arg(args, 0, "ospPaths")?;
        for osp in osps.as_array().into_iter().flatten() {
            self.guard.validate_read_file(osp.as_str().unwrap_or_default())?;
        }
        let shape_data = self.guard.validate_read_path(string_arg(args, 2))?;
        let preset_path = self.optional_input(args, 4)?;
        let data_dir = string_arg(args, 3).trim();
        let dry_run = bool_arg(args, 7);
        if !dry_run {
            self.check_batch_dir(data_dir)?;
        }
        let request = json!({
            "osp_paths": osps,
            "sets": arg(args, 1),
            "shape_data_dir": shape_data.to_string_lossy(),
            "data_dir": data_dir,
            "preset_path": preset_path.as_ref().map(|p| p.to_string_lossy()),
            "preset": arg(args, 5),
            "size": arg(args, 6),
            "dry_run": dry_run,
            "overwrite": bool_arg(args, 8),
        })
        .to_string();
        let report = require_radicle(&self.runtime)?
            .nif_slider_batch_build(&request)
            .map_err(slider_error)?;
        parse_report(&report)
    }

    pub(super) fn invoke_slider(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(json_text(match method {
            "SliderList" => self.slider_list(args),
            "SliderApply" => self.slider_apply(args),
            "SliderConform" => self.slider_conform(args),
            "SliderPresets" => self.slider_presets(args),
            "SliderPresetWeights" => self.slider_preset_weights(args),
            "SliderSavePreset" => self.slider_save_preset(args),
            "SliderCategories" => self.slider_categories(args),
            "SliderBatchBuild" => self.slider_batch_build(args),
            _ => return None,
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::nif_target::studio::tests::target_in;
    use crate::rpc::RpcTarget;

    fn refusal(target: &NifTarget, method: &str, args: &[Value], kind: &str) {
        let reply = target.invoke(method, args).unwrap();
        let text = reply.as_str().unwrap();
        assert!(text.contains(&format!("\"type\":\"{kind}\"")), "{method}: {text}");
    }

    #[test]
    fn studio_reply_says_what_was_saved() {
        let dry = studio_reply(r#"{"moved":2}"#, None).unwrap();
        assert_eq!(dry, json!({ "moved": 2, "dry_run": true, "saved": "" }));
        let saved = studio_reply("{}", Some(Path::new("o.nif"))).unwrap();
        assert_eq!(saved, json!({ "dry_run": false, "saved": "o.nif" }));
    }

    #[test]
    fn a_kept_preset_snapshot_is_never_overwritten() {
        let root = tempfile::tempdir().unwrap();
        let preset = root.path().join("p.xml");
        std::fs::write(&preset, b"first").unwrap();
        let kept = snapshot_preset(&preset).unwrap();
        std::fs::write(&preset, b"second").unwrap();
        let next = snapshot_preset(&preset).unwrap();
        assert_ne!(kept, next);
        assert_eq!(std::fs::read(&kept).unwrap(), b"first");
        assert_eq!(std::fs::read(&next).unwrap(), b"second");
    }

    #[test]
    fn slider_writes_stay_off_inputs_and_inside_write_roots() {
        let root = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let nif = root.path().join("a.nif");
        let osp = root.path().join("a.osp");
        std::fs::write(&nif, b"original").unwrap();
        std::fs::write(&osp, b"<SliderSetInfo/>").unwrap();
        let text = |path: &Path| json!(path.to_string_lossy());

        let mut apply = vec![text(&nif), text(&nif), json!(""), json!(""), json!(""), json!(""), json!([])];
        apply.extend([json!(false), json!(true)]);
        refusal(&target, "SliderApply", &apply, "OutputIsInput");

        let save = [text(&root.path().join("p.txt")), json!("n"), json!("big"), json!("s"), json!([])];
        refusal(&target, "SliderSavePreset", &save, "InvalidArgument");
        let save = [text(&outside.path().join("p.xml")), json!("n"), json!("big"), json!("s"), json!([])];
        refusal(&target, "SliderSavePreset", &save, "OutputDirNotAllowed");

        let mut batch = vec![json!([osp.to_string_lossy()]), json!([]), text(root.path()), text(outside.path())];
        batch.extend([json!(""), json!(""), json!("big"), json!(false), json!(false)]);
        refusal(&target, "SliderBatchBuild", &batch, "OutputDirNotAllowed");
        assert_eq!(std::fs::read(&nif).unwrap(), b"original");
    }
}
