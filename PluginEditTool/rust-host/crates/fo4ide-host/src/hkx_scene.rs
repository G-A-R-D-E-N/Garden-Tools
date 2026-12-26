use std::fs;
use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use crate::file_guard::read_bounded_file;
use crate::hkx_target::{hkx_fail, limit_arg, HkxTarget, DEFAULT_LIMIT};
use crate::nif_io::{json_arg, radicle_error, radicle_json, refuse_backup_over};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::names_stream;

const RAGDOLL_LISTS: [(&str, &str); 6] = [
    ("shapes", "shape_total"),
    ("bodies", "body_total"),
    ("constraints", "constraint_total"),
    ("bone_bindings", "bone_binding_total"),
    ("capsules", "capsule_total"),
    ("materials", "material_total"),
];

pub(crate) fn source_hash(bytes: &[u8]) -> String {
    let hash = bytes.iter().fold(0xcbf2_9ce4_8422_2325_u64, |hash, byte| {
        (hash ^ u64::from(*byte)).wrapping_mul(0x0000_0100_0000_01b3)
    });
    format!("{hash:016x}")
}

fn cap_lists(reply: &mut Value, limit: usize) {
    for (list, total) in RAGDOLL_LISTS {
        if let Some(items) = reply.get_mut(list).and_then(Value::as_array_mut) {
            let count = items.len();
            items.truncate(limit);
            reply[total] = json!(count);
        }
    }
}

pub(crate) fn same_file(left: &Path, right: &Path) -> bool {
    matches!((fs::canonicalize(left), fs::canonicalize(right)), (Ok(a), Ok(b)) if a == b)
}

fn is_output_name(path: &Path, extension: &str) -> bool {
    path.extension().is_some_and(|e| e.eq_ignore_ascii_case(extension)) && !names_stream(path)
}

fn require_unchanged(path: &Path, bytes: &[u8], kind: &str) -> Result<(), RpcError> {
    if read_bounded_file(path)? == bytes {
        return Ok(());
    }
    Err(RpcError::new(kind, format!("{} changed on disk while it was in use; reload it", path.display())))
}

fn require_digest(expected: &str, digest: &str, path: &Path, kind: &str) -> Result<(), RpcError> {
    if expected.is_empty() || expected.eq_ignore_ascii_case(digest) {
        return Ok(());
    }
    Err(RpcError::new(
        kind,
        format!("Not saved: {} changed on disk after it was loaded; reload it before saving", path.display()),
    ))
}

fn preview_token(clip: &str, skeleton: Option<&str>) -> String {
    match skeleton {
        Some(skeleton) => format!("{clip}:{skeleton}"),
        None => clip.to_string(),
    }
}

fn require_previewed(
    expected: &str,
    clip: &Path,
    digest: &str,
    skeleton: Option<(&Path, &str)>,
) -> Result<(), RpcError> {
    let (clip_expected, skeleton_expected) = expected.split_once(':').unwrap_or((expected, ""));
    require_digest(clip_expected, digest, clip, "HkxChanged")?;
    match skeleton {
        Some((path, digest)) => require_digest(skeleton_expected, digest, path, "HkxChanged"),
        None => Ok(()),
    }
}

fn edit_list(args: &[Value], index: usize) -> Result<Vec<Value>, RpcError> {
    match json_arg(args, index, "edits") {
        Ok(Value::Array(edits)) => Ok(edits),
        _ => Err(RpcError::new("InvalidEdits", "edits must be a JSON array")),
    }
}

impl HkxTarget {
    fn hkx_source(&self, raw: &str) -> Result<(PathBuf, Vec<u8>, String), RpcError> {
        let (path, bytes) = self.guard.read_input(raw)?;
        let digest = self.lib()?.nif_file_sha256(&path).map_err(hkx_fail)?;
        require_unchanged(&path, &bytes, "HkxChanged")?;
        Ok((path, bytes, digest))
    }

    pub(crate) fn hkx_output(&self, raw: &str, input: &Path, overwrite: bool) -> Result<PathBuf, RpcError> {
        if !is_output_name(Path::new(raw.trim()), "hkx") {
            return Err(RpcError::new("InvalidPath", "HKX output is saved to a .hkx file"));
        }
        self.guard.prepare_output(raw, Some(input), overwrite)
    }

    pub(crate) fn read_scene(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        radicle_json(self.lib()?.hkx_scene(&bytes), "HkxRead")
    }

    pub(crate) fn read_ragdoll(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let mut reply = radicle_json(self.lib()?.hkx_ragdoll(&bytes), "HkxRead")?;
        cap_lists(&mut reply, limit_arg(args, 1, DEFAULT_LIMIT));
        Ok(reply)
    }

    pub(crate) fn preview_ragdoll(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let options = match args.get(1) {
            None | Some(Value::Null) => String::new(),
            Some(_) => json_arg(args, 1, "options")?.to_string(),
        };
        let mut reply = radicle_json(self.lib()?.hkx_ragdoll_preview(&bytes, &options), "PreviewRefused")?;
        reply["saved"] = json!(false);
        Ok(reply)
    }

    pub(crate) fn save_ragdoll(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes, digest) = self.hkx_source(string_arg(args, 0))?;
        let out = string_arg(args, 1).trim();
        if same_file(&path, Path::new(out)) {
            return Err(RpcError::new(
                "RagdollRefused",
                "Refused: out_path is the source file; choose a Save As path so the source is not overwritten",
            ));
        }
        require_digest(string_arg(args, 4), &digest, &path, "SourceChanged")?;
        let overwrite = bool_arg(args, 3);
        let target = self.hkx_output(out, &path, overwrite)?;
        let edits = json_arg(args, 2, "edits")?.to_string();
        let edited = self.lib()?.hkx_ragdoll_edit(&bytes, &edits).map_err(|e| radicle_error("RagdollRefused", e))?;
        self.guard.write_output(&target, &edited, overwrite)?;
        let sha256 = self.lib()?.nif_file_sha256(&target).map_err(hkx_fail)?;
        Ok(json!({
            "saved": true,
            "path": target.to_string_lossy(),
            "bytes": edited.len(),
            "sha256": sha256,
            "source_sha256": digest,
        }))
    }

    pub(crate) fn skeleton_edit(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let kind = string_arg(args, 1);
        if !["rename", "reparent", "remove"].contains(&kind) {
            return Err(RpcError::new("InvalidKind", "kind must be rename, reparent or remove"));
        }
        let bone = args
            .get(2)
            .and_then(Value::as_u64)
            .ok_or_else(|| RpcError::new("InvalidBone", "bone must be zero or more"))?;
        let parent = args.get(4).and_then(Value::as_i64).unwrap_or(-1);
        let edit = json!([{ "kind": kind, "bone": bone, "name": string_arg(args, 3), "parent": parent }]);
        let reply = radicle_json(self.lib()?.hkx_skeleton_preview(&bytes, &edit.to_string()), "Refused")?;
        if reply["changed"] != true {
            return Err(RpcError::new("Refused", "the edit changes nothing"));
        }
        Ok(reply)
    }

    pub(crate) fn skeleton_preview(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let edits = Value::Array(edit_list(args, 1)?).to_string();
        let mut reply = radicle_json(self.lib()?.hkx_skeleton_preview(&bytes, &edits), "Refused")?;
        reply["source_hash"] = json!(source_hash(&bytes));
        Ok(reply)
    }

    pub(crate) fn skeleton_save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (source, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let edits = edit_list(args, 1)?;
        if edits.is_empty() {
            return Err(RpcError::new("NothingToSave", "There are no edits to save"));
        }
        let hash = source_hash(&bytes);
        let expected = string_arg(args, 3);
        if !expected.is_empty() && expected != hash {
            return Err(RpcError::new(
                "SourceChanged",
                "The skeleton file changed on disk since it was opened; reopen it before saving",
            ));
        }
        let out = string_arg(args, 2).trim();
        let out = if out.is_empty() { string_arg(args, 0) } else { out };
        let in_place = same_file(&source, Path::new(out));
        if !in_place && Path::new(out).exists() {
            return Err(RpcError::new(
                "DestinationExists",
                format!("A different file already exists at {out}; choose a new file name"),
            ));
        }
        let written = self
            .lib()?
            .hkx_skeleton_edit(&bytes, &Value::Array(edits).to_string())
            .map_err(|e| radicle_error("Refused", e))?;
        if written.is_empty() {
            return Ok(json!({ "saved": false, "changed": false, "path": out, "source_hash": hash }));
        }
        let target = self.hkx_output(out, &source, in_place)?;
        if in_place {
            require_unchanged(&source, &bytes, "SourceChanged")?;
        }
        self.guard.write_output(&target, &written, in_place)?;
        require_unchanged(&target, &written, "VerifyFailed")?;
        let mut reply = radicle_json(self.lib()?.hkx_skeleton_document(&written), "VerifyFailed")?;
        reply["saved"] = json!(true);
        reply["changed"] = json!(true);
        reply["path"] = json!(target.to_string_lossy());
        reply["source_hash"] = json!(source_hash(&written));
        Ok(reply)
    }

    pub(crate) fn clip_edit(&self, args: &[Value]) -> Result<Value, RpcError> {
        let skeleton = args.get(9).and_then(Value::as_str).map(str::trim).filter(|s| !s.is_empty());
        if let Some(skeleton) = skeleton {
            let rig = self.guard.validate_read_file(skeleton)?;
            if same_file(&rig, Path::new(string_arg(args, 2).trim())) {
                return Err(RpcError::new(
                    "HkxClipEdit",
                    "Refused: the output path is the mirror skeleton; choose another path so the rig is not overwritten",
                ));
            }
            refuse_backup_over(Path::new(string_arg(args, 2).trim()), &[&rig])?;
        }
        let (path, bytes, digest) = self.hkx_source(string_arg(args, 0))?;
        let rig = skeleton.map(|skeleton| self.hkx_source(skeleton)).transpose()?;
        let rig_digest = rig.as_ref().map(|(path, _, digest)| (path.as_path(), digest.as_str()));
        require_previewed(string_arg(args, 3), &path, &digest, rig_digest)?;
        let mut request = json!({ "ops": json_arg(args, 1, "ops")? });
        if let Some(spline) = args.get(5).and_then(Value::as_bool) {
            request["spline"] = json!(spline);
        }
        for (index, key) in [(6, "max_position_error"), (7, "max_rotation_error"), (8, "max_scale_error")] {
            if let Some(limit) = args.get(index).filter(|v| v.is_number()) {
                request[key] = limit.clone();
            }
        }
        let edited = match &rig {
            Some((_, rig, _)) => self.lib()?.hkx_clip_edit_rigged(&bytes, rig, &request.to_string()),
            None => self.lib()?.hkx_clip_edit(&bytes, &request.to_string()),
        };
        let (edited, report) = edited.map_err(|e| radicle_error("HkxClipEdit", e))?;
        let mut reply = radicle_json(Ok(report), "HkxClipEdit")?;
        let out = string_arg(args, 2).trim();
        reply["source"] = json!(preview_token(&digest, rig_digest.map(|(_, digest)| digest)));
        reply["saved"] = json!(false);
        reply["out"] = json!(out);
        if !out.is_empty() {
            let overwrite = bool_arg(args, 4);
            let target = self.hkx_output(out, &path, overwrite)?;
            if same_file(&path, &target) {
                require_unchanged(&path, &bytes, "HkxChanged")?;
            }
            if let Some((rig_path, rig_bytes, _)) = &rig {
                require_unchanged(rig_path, rig_bytes, "HkxChanged")?;
            }
            let existed = target.exists();
            self.guard.write_output(&target, &edited, overwrite)?;
            reply["saved"] = json!(true);
            if existed {
                reply["backup"] = json!(format!("{}.bak1", target.display()));
            }
        }
        Ok(reply)
    }

    pub(crate) fn convert_asset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (path, bytes, digest) = self.hkx_source(string_arg(args, 0))?;
        let pointer_size = match args.get(5) {
            None | Some(Value::Null) => Some(0),
            Some(width) => width.as_u64().filter(|w| matches!(w, 0 | 4 | 8)),
        }
        .ok_or_else(|| RpcError::new("InvalidPointerSize", "pointer_size must be 4 or 8"))?;
        let layout = match args.get(6) {
            None | Some(Value::Null) => None,
            Some(value) => match value.as_str() {
                Some("") => None,
                Some(known @ ("pc" | "ps4")) => Some(known),
                _ => return Err(RpcError::new("InvalidLayout", "layout must be pc or ps4")),
            },
        };
        require_digest(string_arg(args, 3), &digest, &path, "HkxChanged")?;
        let options = json!({ "target_version": string_arg(args, 1), "pointer_size": pointer_size, "layout": layout });
        let (converted, report) = self
            .lib()?
            .hkx_convert(&bytes, &options.to_string())
            .map_err(|e| radicle_error("HkxConvert", e))?;
        let mut reply = radicle_json(Ok(report), "HkxConvert")?;
        let out = string_arg(args, 2).trim();
        reply["source"] = json!(digest);
        reply["saved"] = json!(false);
        reply["out"] = json!(out);
        if !out.is_empty() {
            if reply["ok"] != true {
                let field = |key: &str| reply[key].as_str().unwrap_or("").to_string();
                return Err(RpcError::new(
                    "HkxConvertRefused",
                    format!("Not saved: {}: {}", field("status"), field("reason")),
                ));
            }
            if same_file(&path, Path::new(out)) {
                return Err(RpcError::new("HkxConvertInPlace", "Refused: the output path is the source file"));
            }
            let overwrite = bool_arg(args, 4);
            let target = self.hkx_output(out, &path, overwrite)?;
            self.guard.write_output(&target, &converted, overwrite)?;
            reply["saved"] = json!(true);
        }
        Ok(reply)
    }

    pub(crate) fn export_gltf_animation(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (clip_path, clip) = self.guard.read_input(string_arg(args, 0))?;
        let (skeleton_path, skeleton) = self.guard.read_input(string_arg(args, 1))?;
        let out = string_arg(args, 2).trim();
        if !is_output_name(Path::new(out), "glb") {
            return Err(RpcError::new("InvalidPath", "glTF output is saved to a .glb file"));
        }
        if [&clip_path, &skeleton_path].iter().any(|input| same_file(input, Path::new(out))) {
            return Err(RpcError::new(
                "HkxGltfRefused",
                "Refused: the output path is an input file; choose a new path so it is not overwritten",
            ));
        }
        refuse_backup_over(Path::new(out), &[&skeleton_path])?;
        let overwrite = bool_arg(args, 4);
        let target = self.guard.prepare_output(out, Some(&clip_path), overwrite)?;
        let options = json!({ "name": string_arg(args, 3) });
        let (written, report) = self
            .lib()?
            .hkx_gltf_export(&clip, &skeleton, &options.to_string())
            .map_err(|e| radicle_error("HkxGltfExport", e))?;
        let report = radicle_json(Ok(report), "HkxGltfExport")?;
        if report["ok"] != true {
            return Err(RpcError::new(
                "HkxGltfExport",
                report["message"].as_str().unwrap_or("Nothing was written."),
            ));
        }
        let existed = target.exists();
        self.guard.write_output(&target, &written, overwrite)?;
        Ok(json!({
            "saved": true,
            "output": target.to_string_lossy(),
            "overwrote": existed,
            "bytes": written.len(),
            "report": report["report"],
        }))
    }

    pub(crate) fn save_gltf_animation(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (template_path, template) = self.guard.read_input(string_arg(args, 0))?;
        let (skeleton_path, skeleton) = self.guard.read_input(string_arg(args, 1))?;
        let gltf = self.guard.validate_read_file(string_arg(args, 2))?;
        let out = string_arg(args, 3).trim();
        if [&template_path, &skeleton_path, &gltf].iter().any(|input| same_file(input, Path::new(out))) {
            return Err(RpcError::new(
                "HkxGltfRefused",
                "Refused: the output path is an input file; choose a new path so the template is never overwritten",
            ));
        }
        refuse_backup_over(Path::new(out), &[&skeleton_path, &gltf])?;
        let overwrite = bool_arg(args, 8);
        let target = self.hkx_output(out, &template_path, overwrite)?;
        let options = json!({
            "animation": string_arg(args, 4),
            "skin": string_arg(args, 5),
            "replace_annotations": bool_arg(args, 6),
            "replace_motion": bool_arg(args, 7),
            "add_tracks": bool_arg(args, 9),
        });
        let (written, report) = self
            .lib()?
            .hkx_gltf_save(&template, &skeleton, &gltf, &options.to_string())
            .map_err(|e| radicle_error("HkxGltfSave", e))?;
        let report = radicle_json(Ok(report), "HkxGltfSave")?;
        if report["ok"] != true {
            return Err(RpcError::new(
                report["error"].as_str().unwrap_or("HkxGltfSave"),
                report["message"].as_str().unwrap_or("Nothing was written."),
            ));
        }
        let existed = target.exists();
        self.guard.write_output(&target, &written, overwrite)?;
        Ok(json!({
            "saved": true,
            "output": target.to_string_lossy(),
            "overwrote": existed,
            "bytes": written.len(),
            "report": report["report"],
        }))
    }
}

#[cfg(test)]
mod tests {
    use std::sync::{Arc, RwLock};

    use tempfile::tempdir;

    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;

    fn target(data: &Path) -> HkxTarget {
        let folder = data.to_string_lossy().into_owned();
        let settings = Settings { data_folder: folder.clone(), output_folder: folder, ..Settings::default() };
        HkxTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
    }

    fn text(path: &Path) -> Value {
        json!(path.to_string_lossy())
    }

    #[test]
    fn source_hash_is_fnv1a_64_in_hex() {
        assert_eq!(source_hash(b""), "cbf29ce484222325");
        assert_eq!(source_hash(b"a"), "af63dc4c8601ec8c");
    }

    #[test]
    fn ragdoll_lists_are_capped_and_keep_their_totals() {
        let mut reply = json!({ "bodies": [1, 2, 3], "loaded": true });
        cap_lists(&mut reply, 2);
        assert_eq!(reply, json!({ "bodies": [1, 2], "body_total": 3, "loaded": true }));
    }

    #[test]
    fn every_route_refuses_a_source_outside_the_roots() {
        let (allowed, outside) = (tempdir().unwrap(), tempdir().unwrap());
        let stray = outside.path().join("stray.hkx");
        fs::write(&stray, b"x").unwrap();
        let target = target(allowed.path());
        for method in [
            "ReadScene",
            "ConvertAsset",
            "SaveGltfAnimation",
            "ExportGltfAnimation",
            "ReadRagdoll",
            "PreviewRagdoll",
            "SaveRagdoll",
            "SkeletonEdit",
            "SkeletonPreview",
            "SkeletonSave",
            "ClipEdit",
            "RetargetClip",
            "RetargetBatch",
        ] {
            let err = target.invoke(method, &[text(&stray)]).unwrap_err();
            assert_eq!(err.kind, "PathOutsideAllowedRoots", "{method}");
        }
    }

    #[test]
    fn a_batch_retarget_never_writes_into_its_input_folder() {
        // Detects a batch that replaces the clips it is reading, or runs with half a calibration pair.
        let root = tempdir().unwrap();
        let clips = root.path().join("clips");
        fs::create_dir(&clips).unwrap();
        fs::write(root.path().join("skeleton.hkx"), b"x").unwrap();
        let target = target(root.path());
        let skeleton = text(&root.path().join("skeleton.hkx"));
        let batch = |out: Value, pose: Value| {
            let args = [
                text(&clips), skeleton.clone(), skeleton.clone(), out, Value::Null, json!(true), json!(true),
                Value::Null, Value::Null, pose, json!(""),
            ];
            target.invoke("RetargetBatch", &args).unwrap_err()
        };
        assert_eq!(batch(text(&clips.join("out")), json!("")).kind, "HkxRetargetRefused");
        assert_eq!(batch(json!(""), json!("")).kind, "OutputRequired");
        let half = batch(text(&root.path().join("out")), skeleton.clone());
        assert!(half.message.contains("both skeletons"), "{}", half.message);
        assert!(!clips.join("out").exists());
    }

    #[test]
    fn clip_edit_reads_the_mirror_skeleton_inside_the_roots_only() {
        let root = tempdir().unwrap();
        let outside = tempdir().unwrap();
        let target = target(root.path());
        let clip = root.path().join("clip.hkx");
        let stray = outside.path().join("rig.hkx");
        fs::write(&clip, b"x").unwrap();
        fs::write(&stray, b"x").unwrap();
        let mut args = vec![text(&clip), json!("[]"), json!(""), json!(""), json!(false)];
        args.extend([Value::Null, Value::Null, Value::Null, Value::Null, text(&stray)]);
        let err = target.invoke("ClipEdit", &args).unwrap_err();
        assert_eq!(err.kind, "PathOutsideAllowedRoots");
    }

    // Regression: an overwriting mirror edit could write the edited clip over the skeleton it was mirrored with.
    #[test]
    fn clip_edit_never_saves_onto_the_mirror_skeleton() {
        let root = tempdir().unwrap();
        let target = target(root.path());
        let (clip, rig) = (root.path().join("clip.hkx"), root.path().join("rig.hkx"));
        fs::write(&clip, b"clip").unwrap();
        fs::write(&rig, b"rig").unwrap();
        let mut args = vec![text(&clip), json!("[]"), text(&rig), json!(""), json!(true)];
        args.extend([Value::Null, Value::Null, Value::Null, Value::Null, text(&rig)]);
        let err = target.invoke("ClipEdit", &args).unwrap_err();
        assert_eq!(err.kind, "HkxClipEdit");
        assert!(err.message.contains("skeleton"), "{}", err.message);
        assert_eq!(fs::read(&rig).unwrap(), b"rig");
    }

    #[test]
    fn a_rigged_preview_token_refuses_a_save_after_either_file_changed() {
        let (clip, rig) = (Path::new("clip.hkx"), Path::new("rig.hkx"));
        let token = preview_token("aa", Some("bb"));
        assert!(require_previewed(&token, clip, "aa", Some((rig, "bb"))).is_ok());
        for (clip_now, rig_now, changed) in [("aa", "cc", "rig.hkx"), ("cc", "bb", "clip.hkx")] {
            let err = require_previewed(&token, clip, clip_now, Some((rig, rig_now))).unwrap_err();
            assert_eq!(err.kind, "HkxChanged");
            assert!(err.message.contains(changed), "{}", err.message);
        }
        assert!(require_previewed("", clip, "aa", Some((rig, "bb"))).is_ok());
        assert_eq!(preview_token("aa", None), "aa");
    }

    #[test]
    fn gltf_export_only_writes_glb_files() {
        let root = tempdir().unwrap();
        let target = target(root.path());
        let input = root.path().join("in.hkx");
        fs::write(&input, b"x").unwrap();
        for name in ["in.hkx", "clip.gltf", "mod.esp:stream.glb", "noextension"] {
            let out = root.path().join(name);
            let err = target.invoke("ExportGltfAnimation", &[text(&input), text(&input), text(&out)]).unwrap_err();
            assert_eq!(err.kind, "InvalidPath", "{name}");
        }
        assert_eq!(fs::read(&input).unwrap(), b"x");
    }

    // Regression: an overwriting glTF export wrote over a clip or skeleton that was misnamed *.glb.
    #[test]
    fn gltf_export_never_writes_onto_an_input() {
        let root = tempdir().unwrap();
        let target = target(root.path());
        let (clip, rig) = (root.path().join("clip.glb"), root.path().join("rig.glb"));
        fs::write(&clip, b"clip").unwrap();
        fs::write(&rig, b"rig").unwrap();
        for out in [&clip, &rig] {
            let args = [text(&clip), text(&rig), text(out), json!(""), json!(true)];
            assert_eq!(target.invoke("ExportGltfAnimation", &args).unwrap_err().kind, "HkxGltfRefused");
        }
        assert_eq!(fs::read(&clip).unwrap(), b"clip");
        assert_eq!(fs::read(&rig).unwrap(), b"rig");
    }

    // Regression: a skeleton or glTF named `<out>.bak1` was destroyed by the backup of the output.
    #[test]
    fn no_save_backs_the_output_up_over_a_second_input() {
        let root = tempdir().unwrap();
        let target = target(root.path());
        let file = |name: &str| {
            let path = root.path().join(name);
            fs::write(&path, name).unwrap();
            path
        };
        let kind = |method: &str, args: &[Value]| target.invoke(method, args).unwrap_err().kind;
        let (clip, template) = (file("clip.hkx"), file("template.hkx"));

        let (out, rig) = (file("out.hkx"), file("out.hkx.bak1"));
        let mut args = vec![text(&clip), json!("[]"), text(&out), json!(""), json!(true)];
        args.extend([Value::Null, Value::Null, Value::Null, Value::Null, text(&rig)]);
        assert_eq!(kind("ClipEdit", &args), "OutputIsInput");

        let (glb, skeleton) = (file("out.glb"), file("out.glb.bak1"));
        let args = [text(&clip), text(&skeleton), text(&glb), json!(""), json!(true)];
        assert_eq!(kind("ExportGltfAnimation", &args), "OutputIsInput");

        let (saved, gltf) = (file("saved.hkx"), file("saved.hkx.bak1"));
        for (skeleton, gltf_input) in [(&gltf, &clip), (&clip, &gltf)] {
            let args = [
                text(&template), text(skeleton), text(gltf_input), text(&saved), json!(""),
                json!(""), json!(false), json!(false), json!(true),
            ];
            assert_eq!(kind("SaveGltfAnimation", &args), "OutputIsInput");
        }
        assert_eq!(fs::read(&rig).unwrap(), b"out.hkx.bak1");
    }

    #[test]
    fn saves_only_go_to_hkx_files_and_never_onto_a_gltf_input() {
        let root = tempdir().unwrap();
        let target = target(root.path());
        let input = root.path().join("in.hkx");
        fs::write(&input, b"x").unwrap();
        for name in ["mod.esp", "mod.esp:stream.hkx", "noextension"] {
            let out = root.path().join(name).to_string_lossy().into_owned();
            assert_eq!(target.hkx_output(&out, &input, true).unwrap_err().kind, "InvalidPath", "{name}");
        }
        let out = root.path().join("new.hkx");
        assert_eq!(target.hkx_output(&out.to_string_lossy(), &input, false).unwrap(), out);
        let args = [text(&input), text(&input), text(&input), text(&input), json!(""), json!(""), json!(false), json!(false), json!(true)];
        assert_eq!(target.invoke("SaveGltfAnimation", &args).unwrap_err().kind, "HkxGltfRefused");
        assert_eq!(fs::read(&input).unwrap(), b"x");
    }
}
