use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

use radicle_ffi::nif::NifDoc;
use radicle_ffi::RadicleError;
use serde_json::{json, Value};

use super::state::NifTarget;
use crate::file_guard::read_bounded_file;
use crate::nif_io::{block_arg, json_arg, radicle_error, refuse_backup_over, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};

struct SaveRequest<'a> {
    input: &'a str,
    output: &'a str,
    expected_source: &'a str,
    overwrite: bool,
}

pub(super) fn arg(args: &[Value], index: usize) -> Value {
    args.get(index).cloned().unwrap_or(Value::Null)
}

pub(super) fn exists_as_text(result: Result<Value, RpcError>) -> Result<Value, RpcError> {
    match result {
        Err(err) if err.kind == "OutputExists" => Ok(Value::String(format!("EXISTS: {}", err.message))),
        other => other,
    }
}

pub(crate) fn refuse_inputs(out: &Path, inputs: &[&Path]) -> Result<(), RpcError> {
    let target = fs::canonicalize(out).ok();
    for input in inputs {
        if out == *input || (target.is_some() && fs::canonicalize(input).ok() == target) {
            return Err(RpcError::new(
                "OutputIsInput",
                format!("Refusing to write over the input file {}; nothing was written", input.display()),
            ));
        }
    }
    refuse_backup_over(out, inputs)
}

pub(super) fn parse_report(text: &str) -> Result<Value, RpcError> {
    serde_json::from_str(text)
        .map_err(|e| RpcError::new("NifReportInvalid", format!("Radicle returned an unreadable report: {e}")))
}

// Constraint: the frontend matches `RESULT: <action> OK`, so a saved file with failed checks must not read OK.
pub(super) fn saved_reply(action: &str, out: &Path, verify: &str, failed: usize) -> Value {
    let status = if failed == 0 { "OK" } else { "PUBLISHED WITH FAILED CHECKS" };
    Value::String(format!(
        "RESULT: {action} {status} (in-process)\nSaved: {}\n{verify}",
        out.display()
    ))
}

pub(super) fn require_extension(path: &str, extension: &str) -> Result<(), RpcError> {
    if Path::new(path).extension().is_some_and(|e| e.eq_ignore_ascii_case(extension)) {
        return Ok(());
    }
    Err(RpcError::new("InvalidArgument", format!("{path} must end in .{extension}")))
}

fn refuse_failures(report: &Value) -> Result<(), RpcError> {
    let failures: Vec<&str> = report
        .get("failures")
        .and_then(Value::as_array)
        .ok_or_else(|| RpcError::new("NifVerifyFailed", "Not written: radicle.dll returned no verification result"))?
        .iter()
        .filter_map(Value::as_str)
        .collect();
    if failures.is_empty() {
        return Ok(());
    }
    Err(RpcError::new(
        "NifVerifyFailed",
        format!("Not written: the NIF would fail verification: {}", failures.join("; ")),
    ))
}

impl NifTarget {
    pub(crate) fn optional_input(&self, args: &[Value], index: usize) -> Result<Option<PathBuf>, RpcError> {
        match string_arg(args, index).trim() {
            "" => Ok(None),
            raw => self.guard.validate_read_file(raw).map(Some),
        }
    }

    // Constraint: an empty output means the source itself, which prepare_output allows only with overwrite.
    pub(crate) fn open_edit(&self, input: &str, output: &str, overwrite: bool) -> Result<(PathBuf, NifDoc), RpcError> {
        let target = if output.trim().is_empty() { input } else { output };
        self.open_for_write(input, target, overwrite)
    }

    /// "" when this radicle.dll cannot hash files, so the next save skips the changed-on-disk check.
    pub(crate) fn source_hash(&self, path: &Path) -> String {
        require_radicle(&self.runtime)
            .ok()
            .and_then(|lib| lib.nif_file_sha256(path).ok())
            .unwrap_or_default()
    }

    pub(crate) fn require_unchanged(&self, path: &Path, expected: &str) -> Result<(), RpcError> {
        if expected.is_empty() {
            return Ok(());
        }
        let actual = require_radicle(&self.runtime)?
            .nif_file_sha256(path)
            .map_err(|e| radicle_error("NifReadFailed", e))?;
        if actual.eq_ignore_ascii_case(expected) {
            return Ok(());
        }
        Err(RpcError::new(
            "SourceChanged",
            format!(
                "Not saved: {} changed on disk after it was loaded; reload it before saving",
                path.display()
            ),
        ))
    }

    /// Writes a NIF only when it adds no verification failure to the file it was made from.
    pub(crate) fn write_nif(&self, out: &Path, bytes: &[u8], baseline: Option<&Path>, overwrite: bool) -> Result<(), RpcError> {
        let request = json!({
            "op": "new_failures",
            "folder": out.parent().map(|p| p.to_string_lossy()),
            "baseline": baseline.map(|p| p.to_string_lossy()),
        })
        .to_string();
        let (_, report) = require_radicle(&self.runtime)?
            .nif_open(bytes)
            .and_then(|doc| doc.block_op(&request))
            .map_err(|e| radicle_error("NifVerifyFailed", e))?;
        refuse_failures(&parse_report(&report)?)?;
        self.guard.write_output(out, bytes, overwrite)
    }

    pub(super) fn write_and_verify(
        &self,
        out: &Path,
        bytes: &[u8],
        baseline: Option<&Path>,
        overwrite: bool,
    ) -> Result<(String, usize), RpcError> {
        self.write_nif(out, bytes, baseline, overwrite)?;
        // Constraint: the file is already saved, so a verify error must not read as a failed write.
        Ok(require_radicle(&self.runtime)?
            .nif_verify_file_text(out)
            .unwrap_or_else(|e| (format!("verify unavailable: {e}"), 0)))
    }

    fn save_in_process(
        &self,
        label: &str,
        request: SaveRequest<'_>,
        edit: impl FnOnce(&NifDoc) -> Result<Vec<u8>, RadicleError>,
    ) -> Result<Value, RpcError> {
        let (out, doc) = self.open_edit(request.input, request.output, request.overwrite)?;
        let bytes = edit(&doc).map_err(|e| radicle_error("NifEditFailed", e))?;
        let source = Path::new(request.input.trim());
        self.require_unchanged(source, request.expected_source)?;
        self.write_nif(&out, &bytes, Some(source), request.overwrite)?;
        Ok(Value::String(format!("{label} OK (in-process)\nSaved: {}", out.display())))
    }

    fn fix_nif(&self, args: &[Value]) -> Result<Value, RpcError> {
        let overwrite = bool_arg(args, 3);
        let (out, doc) = self.open_edit(string_arg(args, 0), string_arg(args, 1), overwrite)?;
        let bytes = doc
            .fix(string_arg(args, 2))
            .map_err(|e| radicle_error("NifFixFailed", e))?;
        let source = Path::new(string_arg(args, 0).trim());
        let (verify, failed) = self.write_and_verify(&out, &bytes, Some(source), overwrite)?;
        Ok(saved_reply("fix", &out, &verify, failed))
    }

    fn vertex_color_set(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = json!({
            "block": block_arg(args, 1, "block index")?,
            "kind": arg(args, 2),
            "channel": arg(args, 3),
            "axis": arg(args, 4),
            "value": arg(args, 5),
            "color": arg(args, 6),
            "end_color": arg(args, 7),
            "vertices": arg(args, 8),
        })
        .to_string();
        let save = SaveRequest {
            input: string_arg(args, 0),
            output: string_arg(args, 9),
            expected_source: string_arg(args, 10),
            overwrite: bool_arg(args, 11),
        };
        self.save_in_process("vertex color", save, |doc| doc.vertex_color(&request))
    }

    fn apply_connect_points(&self, args: &[Value]) -> Result<Value, RpcError> {
        let edits = json_arg(args, 1, "connect point edits")?.to_string();
        let save = SaveRequest {
            input: string_arg(args, 0),
            output: string_arg(args, 2),
            overwrite: bool_arg(args, 3),
            expected_source: string_arg(args, 4),
        };
        self.save_in_process("connect points", save, |doc| doc.apply_connect_points(&edits))
    }

    fn create_texture_set(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = json!({
            "op": "create_texture_set",
            "block": block_arg(args, 1, "block index")?,
            "textures": json_arg(args, 2, "textures")?,
        })
        .to_string();
        let save = SaveRequest {
            input: string_arg(args, 0),
            output: string_arg(args, 3),
            expected_source: string_arg(args, 4),
            overwrite: bool_arg(args, 5),
        };
        self.save_in_process("texture set", save, |doc| doc.block_op(&request).map(|(bytes, _)| bytes))
    }

    fn create_mesh_scratch(&self) -> Result<Value, RpcError> {
        static SERIAL: AtomicU64 = AtomicU64::new(0);
        let nanos = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or_default();
        let serial = SERIAL.fetch_add(1, Ordering::Relaxed);
        let dir = self
            .guard
            .mesh_scratch_dir()?
            .join(format!("garden-mesh-{nanos}-{}-{serial}", std::process::id()));
        let path = dir.join("scratch.nif");
        self.guard.check_write_guard(&path, false)?;
        fs::create_dir_all(&dir)
            .map_err(|e| RpcError::new("WriteFailed", format!("Could not create {}: {e}", dir.display())))?;
        self.scratch.lock().expect("scratch lock poisoned").push(path.clone());
        Ok(Value::String(path.to_string_lossy().into_owned()))
    }

    fn discard_mesh_scratch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let wanted = string_arg(args, 0);
        let mut tracked = self.scratch.lock().expect("scratch lock poisoned");
        let index = tracked
            .iter()
            .position(|p| p.to_string_lossy() == wanted)
            .ok_or_else(|| RpcError::new("InvalidArgument", "Unknown mesh scratch file"))?;
        // Constraint: a path stays tracked until its folder is gone, so a failed removal can be retried.
        if let Some(dir) = tracked[index].parent() {
            match fs::remove_dir_all(dir) {
                Err(e) if e.kind() != std::io::ErrorKind::NotFound => {
                    return Err(RpcError::new("WriteFailed", format!("Could not remove {}: {e}", dir.display())));
                }
                _ => {}
            }
        }
        tracked.remove(index);
        Ok(Value::String(String::new()))
    }

    fn import_gltf(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output = string_arg(args, 1).trim();
        require_extension(output, "nif")?;
        let (gltf_path, gltf) = self.guard.read_input(string_arg(args, 0))?;
        let skeleton_path = self.optional_input(args, 6)?;
        let skeleton = match &skeleton_path {
            Some(path) => read_bounded_file(path)?,
            None => Vec::new(),
        };
        let overwrite = bool_arg(args, 7);
        let out = self.guard.prepare_output(output, Some(&gltf_path), overwrite)?;
        let inputs: Vec<&Path> = std::iter::once(gltf_path.as_path()).chain(skeleton_path.as_deref()).collect();
        refuse_inputs(&out, &inputs)?;
        let options = json!({
            "material": arg(args, 2),
            "tex_diffuse": arg(args, 3),
            "tex_normal": arg(args, 4),
            "collision": arg(args, 5),
            "base_dir": gltf_path.parent().map(|p| p.to_string_lossy()),
        })
        .to_string();
        let bytes = require_radicle(&self.runtime)?
            .nif_gltf_import(&gltf, &skeleton, &options)
            .map_err(|e| radicle_error("NifImportFailed", e))?;
        let (verify, failed) = self.write_and_verify(&out, &bytes, None, overwrite)?;
        Ok(saved_reply("import glTF", &out, &verify, failed))
    }

    pub(super) fn invoke_studio(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "ImportGltf" => exists_as_text(self.import_gltf(args)),
            "ImportFbx" => exists_as_text(self.import_fbx(args)),
            "ExportFbx" => exists_as_text(self.export_fbx(args)),
            "TurnModel" => exists_as_text(self.turn_model(args)),
            "Fix" => exists_as_text(self.fix_nif(args)),
            "VertexColorSet" => exists_as_text(self.vertex_color_set(args)),
            "ApplyConnectPoints" => exists_as_text(self.apply_connect_points(args)),
            "CreateTextureSet" => exists_as_text(self.create_texture_set(args)),
            "CreateMeshScratch" => self.create_mesh_scratch(),
            "DiscardMeshScratch" => self.discard_mesh_scratch(args),
            _ => return None,
        })
    }
}

#[cfg(test)]
pub(super) mod tests {
    use super::*;
    use crate::rpc::RpcTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    pub(crate) fn target_in(root: &Path) -> NifTarget {
        let mut settings = Settings::default();
        settings.output_folder = root.to_string_lossy().into_owned();
        NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
    }

    #[test]
    fn a_refused_nif_write_leaves_no_file() {
        // Constraint: the fault comparison lives in Radicle, so this runs only with a built library.
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else { return };
        let root = tempfile::tempdir().unwrap();
        let mut settings = Settings::default();
        settings.output_folder = root.path().to_string_lossy().into_owned();
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let target = NifTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let import = |name: &str, faces: &str| {
            let obj = root.path().join(format!("{name}.obj"));
            fs::write(&obj, format!("v 0 0 0\nv 1 0 0\nv 0 1 0\n{faces}")).unwrap();
            let nif = root.path().join(format!("{name}.nif"));
            let (from, to) = (json!(obj.to_string_lossy()), json!(nif.to_string_lossy()));
            let args = [from, to, json!(""), json!(""), json!(""), json!(null), json!(false), json!(0), json!(false)];
            target.invoke("Import", &args).unwrap();
            nif
        };
        let sound = import("sound", "f 1 2 3\n");
        let repeated = import("repeated", "f 1 2 3\nf 1 1 2\n");
        let bytes = fs::read(&repeated).unwrap();
        let out = root.path().join("out.nif");
        let err = target.write_nif(&out, &bytes, Some(&sound), false).unwrap_err();
        assert_eq!(err.kind, "NifVerifyFailed");
        assert!(!out.exists());
        target.write_nif(&out, &bytes, Some(&repeated), false).unwrap();
        assert!(out.exists());
    }

    #[test]
    fn writes_over_the_source_need_overwrite() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let source = root.path().join("a.nif");
        fs::write(&source, b"original").unwrap();
        let path = json!(source.to_string_lossy());
        for (method, args) in [
            ("Fix", vec![path.clone(), path.clone(), Value::Null, json!(false)]),
            ("ApplyConnectPoints", vec![path.clone(), json!("[]"), path.clone(), json!(false)]),
            ("VertexColorSet", vec![path.clone(), json!(1), json!("enable"), Value::Null]),
            ("CreateTextureSet", vec![path.clone(), json!(1), json!(["a.dds"]), json!("")]),
        ] {
            let reply = target.invoke(method, &args).unwrap();
            assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{method}: {reply}");
        }
        assert_eq!(fs::read(&source).unwrap(), b"original");
    }

    #[test]
    fn gltf_import_refuses_other_extensions_and_existing_files() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let gltf = root.path().join("a.gltf");
        let existing = root.path().join("a.nif");
        fs::write(&gltf, b"{}").unwrap();
        fs::write(&existing, b"original").unwrap();
        let source = json!(gltf.to_string_lossy());
        let err = target.invoke("ImportGltf", &[source.clone(), source.clone()]).unwrap_err();
        assert_eq!(err.kind, "InvalidArgument");
        let reply = target.invoke("ImportGltf", &[source, json!(existing.to_string_lossy())]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
        assert_eq!(fs::read(&existing).unwrap(), b"original");
    }

    #[test]
    fn an_input_is_never_an_output() {
        let root = tempfile::tempdir().unwrap();
        let input = root.path().join("donor.nif");
        fs::write(&input, b"donor").unwrap();
        assert_eq!(refuse_inputs(&input, &[&input]).unwrap_err().kind, "OutputIsInput");
        assert!(refuse_inputs(&root.path().join("new.nif"), &[&input]).is_ok());
        // Regression: a donor or skeleton named `<out>.bak1` was replaced by the backup of the output.
        let (out, donor) = (root.path().join("out.nif"), root.path().join("out.nif.bak1"));
        std::fs::write(&out, b"old").unwrap();
        std::fs::write(&donor, b"donor").unwrap();
        assert_eq!(refuse_inputs(&out, &[&input, &donor]).unwrap_err().kind, "OutputIsInput");
    }

    #[test]
    fn a_saved_file_with_failed_checks_does_not_read_ok() {
        for action in ["import", "import glTF", "fix", "collision set", "shape op simplify"] {
            let reply = |failed| saved_reply(action, Path::new("a.nif"), "RESULT: 2 checks", failed);
            assert_eq!(
                reply(0),
                json!(format!("RESULT: {action} OK (in-process)\nSaved: a.nif\nRESULT: 2 checks"))
            );
            assert_eq!(
                reply(1),
                json!(format!(
                    "RESULT: {action} PUBLISHED WITH FAILED CHECKS (in-process)\nSaved: a.nif\nRESULT: 2 checks"
                ))
            );
        }
    }

    #[test]
    fn new_verification_failures_refuse_the_write() {
        assert!(refuse_failures(&json!({ "failures": [] })).is_ok());
        let err = refuse_failures(&json!({ "failures": ["a: b"] })).unwrap_err();
        assert_eq!(err.kind, "NifVerifyFailed");
        assert!(err.message.ends_with("a: b"));
        assert!(refuse_failures(&json!({})).is_err());
    }

    #[test]
    fn mesh_scratch_is_created_under_a_write_root_and_only_tracked_paths_are_removed() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let scratch = target.invoke("CreateMeshScratch", &[]).unwrap();
        let path = PathBuf::from(scratch.as_str().unwrap());
        assert!(path.starts_with(root.path()) && path.parent().unwrap().is_dir());
        let stranger = json!(root.path().join("a.nif").to_string_lossy());
        assert_eq!(target.invoke("DiscardMeshScratch", &[stranger]).unwrap_err().kind, "InvalidArgument");
        target.invoke("DiscardMeshScratch", std::slice::from_ref(&scratch)).unwrap();
        assert!(!path.parent().unwrap().exists());
        assert!(target.invoke("DiscardMeshScratch", &[scratch]).is_err());
    }

    #[test]
    fn mesh_scratch_without_an_output_folder_stays_in_the_temp_folder() {
        let root = tempfile::tempdir().unwrap();
        let mut settings = Settings::default();
        settings.new_plugin_folder = root.path().to_string_lossy().into_owned();
        let target = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        let scratch = target.invoke("CreateMeshScratch", &[]).unwrap();
        let path = PathBuf::from(scratch.as_str().unwrap());
        assert!(path.starts_with(std::env::temp_dir().join("FO4IDE-Scratch")));
        assert!(target.guard.prepare_output(&path.to_string_lossy(), None, false).is_ok());
        assert!(target.guard.validate_read_path(&path.to_string_lossy()).is_ok());
        target.invoke("DiscardMeshScratch", &[scratch]).unwrap();
    }
}
