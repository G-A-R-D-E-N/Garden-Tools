use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use crate::folder_files::collect_regular_files;
use crate::hkx_scene::same_file;
use crate::hkx_target::HkxTarget;
use crate::nif_io::{json_arg, radicle_error, radicle_json};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::write_guard::is_path_inside_directory;

struct Rigs {
    paths: Vec<PathBuf>,
    source: Vec<u8>,
    target: Vec<u8>,
    source_pose: Vec<u8>,
    target_pose: Vec<u8>,
    options: Value,
}

fn refused(message: impl Into<String>) -> RpcError {
    RpcError::new("HkxRetargetRefused", message)
}

fn not_saved(report: &Value) -> RpcError {
    let field = |key: &str| report[key].as_str().unwrap_or("").to_string();
    refused(format!("Not saved: {}: {}", field("status"), field("message")))
}

fn list_arg(args: &[Value], index: usize, label: &str) -> Result<Value, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(json!([])),
        Some(_) => json_arg(args, index, label),
    }
}

impl HkxTarget {
    fn retarget_rigs(&self, args: &[Value]) -> Result<Rigs, RpcError> {
        let (source_path, source) = self.guard.read_input(string_arg(args, 1))?;
        let (target_path, target) = self.guard.read_input(string_arg(args, 2))?;
        let mut paths = vec![source_path, target_path];
        let (source_pose, target_pose) = (string_arg(args, 9).trim(), string_arg(args, 10).trim());
        if source_pose.is_empty() != target_pose.is_empty() {
            return Err(refused("A calibration pose is needed for both skeletons or for neither"));
        }
        let mut pose = |raw: &str| -> Result<Vec<u8>, RpcError> {
            if raw.is_empty() {
                return Ok(Vec::new());
            }
            let (path, bytes) = self.guard.read_input(raw)?;
            paths.push(path);
            Ok(bytes)
        };
        let (source_pose, target_pose) = (pose(source_pose)?, pose(target_pose)?);
        let options = json!({
            "bone_map": list_arg(args, 4, "bone_map")?,
            "match_names": args.get(5).and_then(Value::as_bool).unwrap_or(true),
            "feet": list_arg(args, 7, "feet")?,
            "grips": list_arg(args, 8, "grips")?,
        });
        Ok(Rigs { paths, source, target, source_pose, target_pose, options })
    }

    fn retarget_bytes(&self, rigs: &Rigs, clip: &[u8], preview: bool) -> Result<(Vec<u8>, Value), RpcError> {
        let mut options = rigs.options.clone();
        options["preview"] = json!(preview);
        let (written, report) = self
            .lib()?
            .hkx_retarget(clip, &rigs.source, &rigs.target, &rigs.source_pose, &rigs.target_pose, &options.to_string())
            .map_err(|e| radicle_error("HkxRetarget", e))?;
        Ok((written, radicle_json(Ok(report), "HkxRetarget")?))
    }

    pub(crate) fn retarget_clip(&self, args: &[Value]) -> Result<Value, RpcError> {
        let clip_path = string_arg(args, 0).trim();
        let out = string_arg(args, 3).trim();
        let preview = out.is_empty();
        let clip = if preview && clip_path.is_empty() { None } else { Some(self.guard.read_input(clip_path)?) };
        let rigs = self.retarget_rigs(args)?;
        let overwrite = bool_arg(args, 6);
        let output = match &clip {
            Some((clip_path, _)) if !preview => {
                let mut inputs = std::iter::once(clip_path).chain(&rigs.paths);
                if inputs.any(|input| same_file(input, Path::new(out))) {
                    return Err(refused("Refused: the output path is an input file; choose a new path"));
                }
                Some(self.hkx_output(out, clip_path, overwrite)?)
            }
            _ => None,
        };
        let clip_bytes = clip.as_ref().map_or(&[][..], |(_, bytes)| bytes.as_slice());
        let (written, mut reply) = self.retarget_bytes(&rigs, clip_bytes, preview)?;
        reply["saved"] = json!(false);
        reply["out"] = json!(out);
        if let Some(path) = output {
            if reply["ok"] != true {
                return Err(not_saved(&reply));
            }
            self.guard.write_output(&path, &written, overwrite)?;
            reply["saved"] = json!(true);
        }
        Ok(reply)
    }

    pub(crate) fn retarget_batch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = self.guard.validate_read_path(string_arg(args, 0))?;
        if !folder.is_dir() {
            return Err(RpcError::new("FolderMissing", format!("Folder not found: {}", folder.display())));
        }
        let out = string_arg(args, 3).trim();
        if out.is_empty() {
            return Err(RpcError::new("OutputRequired", "An output folder is required"));
        }
        let out = PathBuf::from(out);
        if is_path_inside_directory(&out, &folder) {
            return Err(refused("Refused: the output folder is inside the input folder"));
        }
        let rigs = self.retarget_rigs(args)?;
        let (_, check) = self.retarget_bytes(&rigs, &[], true)?;
        if check["ok"] != true {
            return Err(not_saved(&check));
        }
        let mut clips = Vec::new();
        if collect_regular_files(&folder, &mut clips)? {
            return Err(refused("The input folder holds too many files; choose a smaller folder"));
        }
        clips.retain(|path| path.extension().is_some_and(|e| e.eq_ignore_ascii_case("hkx")));
        clips.sort();
        if clips.is_empty() {
            return Err(refused("The input folder holds no .hkx files"));
        }
        let overwrite = bool_arg(args, 6);
        let (mut saved, mut failed) = (Vec::new(), Vec::new());
        for path in &clips {
            let Ok(relative) = path.strip_prefix(&folder) else {
                continue;
            };
            let name = relative.to_string_lossy().replace('\\', "/");
            match self.retarget_into(&rigs, &folder, path, &out.join(relative), overwrite) {
                Ok(report) => saved.push(json!({
                    "clip": name,
                    "limbs_skipped": report["limbs_skipped"],
                    "unreached": report["unreached"],
                })),
                Err(e) if e.kind == "OutputDirNotAllowed" => return Err(e),
                Err(e) => failed.push(json!({ "clip": name, "reason": e.message })),
            }
        }
        Ok(json!({
            "total": clips.len(),
            "saved": saved.len(),
            "saved_clips": saved,
            "failed": failed,
            "out": out.to_string_lossy(),
        }))
    }

    fn retarget_into(
        &self,
        rigs: &Rigs,
        folder: &Path,
        clip: &Path,
        out: &Path,
        overwrite: bool,
    ) -> Result<Value, RpcError> {
        if is_path_inside_directory(out, folder) || rigs.paths.iter().any(|input| same_file(input, out)) {
            return Err(refused("Refused: the output path is an input file"));
        }
        let (clip, bytes) = self.guard.read_input(&clip.to_string_lossy())?;
        let output = self.hkx_output(&out.to_string_lossy(), &clip, overwrite)?;
        let (written, report) = self.retarget_bytes(rigs, &bytes, false)?;
        if report["ok"] != true {
            return Err(not_saved(&report));
        }
        self.guard.write_output(&output, &written, overwrite)?;
        Ok(report)
    }
}
