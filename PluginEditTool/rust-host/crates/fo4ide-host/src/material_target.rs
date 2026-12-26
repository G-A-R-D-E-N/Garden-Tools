use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::material::MaterialDocument;
use radicle_ffi::RadicleLibrary;
use serde_json::{json, Value};

use crate::dialogs::{browse_file, browse_folder, browse_save, no_dialogs, FileDialogs};
use crate::folder_files;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{display, json_value_arg, not_yet_migrated, publish, radicle_err};

mod upgrade;

const MAX_MATERIAL_BYTES: u64 = 16 * 1024 * 1024;
const MAX_STAGED_BYTES: usize = 16 * 1024 * 1024;
const MAX_FOLDER_FILES: usize = 50_000;

fn parse_convert_direction(raw: &str) -> Result<bool, RpcError> {
    match raw.trim().to_ascii_lowercase().as_str() {
        "" | "tojson" | "to-json" | "bgsm2json" | "to_json" => Ok(true),
        "fromjson" | "from-json" | "json2bgsm" | "from_json" => Ok(false),
        other => Err(RpcError::new(
            "InvalidArguments",
            format!("Unsupported conversion direction: {other}"),
        )),
    }
}

fn convert_output_path(path: &Path, to_json: bool) -> Option<PathBuf> {
    let file_name = path.file_name()?.to_string_lossy().into_owned();
    let lower = file_name.to_ascii_lowercase();
    if to_json {
        if !(lower.ends_with(".bgsm") || lower.ends_with(".bgem")) {
            return None;
        }
        return Some(PathBuf::from(format!("{}.json", path.to_string_lossy())));
    }
    if !(lower.ends_with(".bgsm.json") || lower.ends_with(".bgem.json")) {
        return None;
    }
    Some(path.with_file_name(&file_name[..file_name.len() - 5]))
}

fn validate_material_extension(doc: &MaterialDocument, output: &Path) -> Result<(), RpcError> {
    let wanted = match doc.format().map_err(|e| radicle_err("MaterialParseFailed", e))? {
        "BGEM" => "bgem",
        _ => "bgsm",
    };
    let actual = output
        .extension()
        .and_then(|e| e.to_str())
        .unwrap_or("")
        .to_ascii_lowercase();
    if actual != wanted {
        return Err(RpcError::new(
            "MaterialOutputExtension",
            format!(
                "This JSON describes a .{wanted} material; name the output with a .{wanted} extension: {}",
                output.display()
            ),
        ));
    }
    Ok(())
}

#[derive(Default)]
struct ConvertStats {
    files: usize,
    converted: usize,
    skipped: usize,
    errors: Vec<Value>,
}

// Constraint: links are not followed; one can leave the chosen folder or loop back into it.
fn scan_folder(dir: &Path, queue: &mut Vec<PathBuf>) -> Result<Vec<PathBuf>, RpcError> {
    let entries = fs::read_dir(dir).map_err(|e| {
        RpcError::new(
            "MaterialFolderUnreadable",
            format!("{}: {e}", display(dir)),
        )
    })?;
    let mut files = Vec::new();
    for entry in entries.flatten() {
        let Ok(kind) = entry.file_type() else {
            continue;
        };
        if kind.is_dir() {
            queue.push(entry.path());
        } else if kind.is_file() {
            files.push(entry.path());
        }
    }
    Ok(files)
}

struct ConvertCtx<'a> {
    lib: &'a RadicleLibrary,
    to_json: bool,
    dry_run: bool,
    overwrite: bool,
    stats: &'a mut ConvertStats,
}

pub struct MaterialTarget {
    policy: OutputPolicy,
    dialogs: Arc<dyn FileDialogs>,
}

impl MaterialTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            policy: OutputPolicy::new(runtime, settings),
            dialogs: no_dialogs(),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    fn read_input(path: &str) -> Result<Vec<u8>, RpcError> {
        let path = path.trim();
        if path.is_empty() {
            return Err(RpcError::new("InvalidArguments", "A material path is required"));
        }
        let len = fs::metadata(path)
            .map_err(|e| RpcError::new("SourceReadFailed", format!("{path}: {e}")))?
            .len();
        if len > MAX_MATERIAL_BYTES {
            return Err(RpcError::new("SourceTooLarge", format!("{path} is too large")));
        }
        fs::read(path).map_err(|e| RpcError::new("SourceReadFailed", format!("{path}: {e}")))
    }

    fn output_file(&self, raw: &str, overwrite: bool) -> Result<PathBuf, RpcError> {
        let output = self.policy.resolve_output_file(raw)?;
        self.policy.check_write_guard(&output, false)?;
        if output.exists() && !overwrite {
            return Err(RpcError::new(
                "OutputExists",
                format!("{} already exists", output.display()),
            ));
        }
        Ok(output)
    }

    fn replace_prompt(&self, source: &str, raw: &str, overwrite: bool) -> Result<Option<Value>, RpcError> {
        if overwrite || raw.trim().is_empty() {
            return Ok(None);
        }
        let output = self.output_file(raw, true)?;
        Self::reject_same_path(source, &output)?;
        Ok(output
            .exists()
            .then(|| Value::String(format!("Error: Output already exists: {}", output.display()))))
    }

    /// Export must never overwrite the source material it was read from.
    fn reject_same_path(input: &str, output: &std::path::Path) -> Result<(), RpcError> {
        let input = input.trim();
        let same = match (fs::canonicalize(input), fs::canonicalize(output)) {
            (Ok(a), Ok(b)) => a == b,
            _ => std::path::Path::new(input) == output,
        };
        if same {
            return Err(RpcError::new(
                "OutputExists",
                "Output path must differ from the source material path",
            ));
        }
        Ok(())
    }

    fn inspect(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let path = string_arg(args, 0).trim();
        let doc = lib
            .material_read(&Self::read_input(path)?)
            .map_err(|e| radicle_err("MaterialReadFailed", e))?;
        let fields = doc.fields().map_err(|e| radicle_err("MaterialReadFailed", e))?;
        Ok(json!({
            "fileName": std::path::Path::new(path).file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default(),
            "format": doc.format().map_err(|e| radicle_err("MaterialReadFailed", e))?,
            "version": doc.version().map_err(|e| radicle_err("MaterialReadFailed", e))?,
            "fields": fields
                .iter()
                .map(|f| json!({"name": f.name, "type": f.field_type, "value": f.value}))
                .collect::<Vec<_>>(),
        }))
    }

    fn set_fields(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = string_arg(args, 0).trim();
        let output_raw = string_arg(args, 2).trim();
        let overwrite = bool_arg(args, 3);
        if output_raw.is_empty() && !overwrite {
            return Err(RpcError::new(
                "OutputExists",
                "Replacing the material in place requires overwrite=true",
            ));
        }
        let lib = self.policy.require_radicle()?;
        let Value::Object(edits) = json_value_arg(args, 1)? else {
            return Err(RpcError::new("InvalidArguments", "fields must be a JSON object of name to value"));
        };
        let output = self.output_file(if output_raw.is_empty() { path } else { output_raw }, overwrite)?;
        let mut doc = lib
            .material_read(&Self::read_input(path)?)
            .map_err(|e| radicle_err("MaterialReadFailed", e))?;
        let mut applied = Vec::new();
        for (name, value) in &edits {
            let text = match value {
                Value::String(s) => s.clone(),
                other => other.to_string(),
            };
            doc.apply_field(name, &text)
                .map_err(|e| RpcError::new("MaterialFieldRejected", format!("{name}: {e}")))?;
            applied.push(name.clone());
        }
        let bytes = doc.write_bytes().map_err(|e| radicle_err("MaterialWriteFailed", e))?;
        publish(&output, &bytes, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "applied": applied, "bytes": bytes.len()}))
    }

    fn to_json(&self, args: &[Value]) -> Result<Value, RpcError> {
        if let Some(reply) = self.replace_prompt(string_arg(args, 0), string_arg(args, 1), bool_arg(args, 2))? {
            return Ok(reply);
        }
        let lib = self.policy.require_radicle()?;
        let overwrite = bool_arg(args, 2);
        let output = self.output_file(string_arg(args, 1), overwrite)?;
        Self::reject_same_path(string_arg(args, 0), &output)?;
        let doc = lib
            .material_read(&Self::read_input(string_arg(args, 0))?)
            .map_err(|e| radicle_err("MaterialReadFailed", e))?;
        let json_text = doc.to_json().map_err(|e| radicle_err("MaterialReadFailed", e))?;
        publish(&output, json_text.as_bytes(), overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "bytes": json_text.len()}))
    }

    fn convert_folder(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = string_arg(args, 0).trim();
        let dry_run = bool_arg(args, 2);
        let overwrite = bool_arg(args, 3);
        if folder.is_empty() {
            return Err(RpcError::new("InvalidArguments", "folder path is required"));
        }
        let root = PathBuf::from(folder);
        if !root.is_dir() {
            return Err(RpcError::new(
                "SourceReadFailed",
                format!("Folder not found: {folder}"),
            ));
        }
        let to_json = parse_convert_direction(string_arg(args, 1))?;
        let lib = self.policy.require_radicle()?;
        let mut stats = ConvertStats::default();
        {
            let mut ctx = ConvertCtx {
                lib,
                to_json,
                dry_run,
                overwrite,
                stats: &mut stats,
            };
            self.convert_tree(&root, &mut ctx)?;
        }
        Ok(Value::String(
            json!({
                "ok": stats.errors.is_empty(),
                "dryRun": dry_run,
                "wouldConvert": if dry_run { stats.converted } else { 0 },
                "converted": if dry_run { 0 } else { stats.converted },
                "skippedExisting": stats.skipped,
                "failed": stats.errors.len(),
                "failures": stats.errors,
            })
            .to_string(),
        ))
    }

    fn convert_tree(&self, root: &Path, ctx: &mut ConvertCtx<'_>) -> Result<(), RpcError> {
        let mut queue = vec![root.to_path_buf()];
        while let Some(dir) = queue.pop() {
            self.convert_dir_entries(&dir, &mut queue, ctx)?;
        }
        Ok(())
    }

    fn convert_dir_entries(
        &self,
        dir: &Path,
        queue: &mut Vec<PathBuf>,
        ctx: &mut ConvertCtx<'_>,
    ) -> Result<(), RpcError> {
        for path in scan_folder(dir, queue)? {
            self.consider_convert_file(&path, ctx)?;
        }
        Ok(())
    }

    fn consider_convert_file(&self, path: &Path, ctx: &mut ConvertCtx<'_>) -> Result<(), RpcError> {
        let Some(out_path) = convert_output_path(path, ctx.to_json) else {
            return Ok(());
        };
        ctx.stats.files += 1;
        if ctx.stats.files > MAX_FOLDER_FILES {
            return Err(RpcError::new(
                "MaterialFolderTooLarge",
                format!("More than {MAX_FOLDER_FILES} materials in the folder; choose a smaller folder"),
            ));
        }
        if out_path.exists() && !ctx.overwrite {
            ctx.stats.skipped += 1;
            return Ok(());
        }
        if ctx.dry_run {
            ctx.stats.converted += 1;
            return Ok(());
        }
        match self.convert_file(path, &out_path, ctx) {
            Ok(()) => ctx.stats.converted += 1,
            Err(err) => ctx.stats.errors.push(json!({
                "input": display(path),
                "error": err.message,
            })),
        }
        Ok(())
    }

    fn convert_file(
        &self,
        input: &Path,
        out_path: &Path,
        ctx: &mut ConvertCtx<'_>,
    ) -> Result<(), RpcError> {
        let overwrite = ctx.overwrite;
        let checked = self.output_file(&display(out_path), overwrite)?;
        if ctx.to_json {
            let doc = ctx
                .lib
                .material_read(&Self::read_input(&display(input))?)
                .map_err(|e| radicle_err("MaterialReadFailed", e))?;
            let text = doc.to_json().map_err(|e| radicle_err("MaterialReadFailed", e))?;
            publish(&checked, text.as_bytes(), overwrite, "OutputExists")
        } else {
            let text = String::from_utf8(Self::read_input(&display(input))?)
                .map_err(|_| RpcError::new("InvalidArguments", "Source JSON is not valid UTF-8"))?;
            let doc = ctx
                .lib
                .material_from_json(&text)
                .map_err(|e| radicle_err("MaterialParseFailed", e))?;
            validate_material_extension(&doc, &checked)?;
            let bytes = doc.write_bytes().map_err(|e| radicle_err("MaterialWriteFailed", e))?;
            publish(&checked, &bytes, overwrite, "OutputExists")
        }
    }

    fn from_json(&self, args: &[Value]) -> Result<Value, RpcError> {
        if let Some(reply) = self.replace_prompt(string_arg(args, 0), string_arg(args, 1), bool_arg(args, 2))? {
            return Ok(reply);
        }
        let lib = self.policy.require_radicle()?;
        let overwrite = bool_arg(args, 2);
        let output = self.output_file(string_arg(args, 1), overwrite)?;
        Self::reject_same_path(string_arg(args, 0), &output)?;
        let text = String::from_utf8(Self::read_input(string_arg(args, 0))?)
            .map_err(|_| RpcError::new("InvalidArguments", "Source JSON is not valid UTF-8"))?;
        let doc = lib.material_from_json(&text).map_err(|e| radicle_err("MaterialParseFailed", e))?;
        validate_material_extension(&doc, &output)?;
        let bytes = doc.write_bytes().map_err(|e| radicle_err("MaterialWriteFailed", e))?;
        publish(&output, &bytes, overwrite, "OutputExists")?;
        Ok(json!({"ok": true, "outputPath": display(&output), "bytes": bytes.len()}))
    }
}

impl RpcTarget for MaterialTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForFile" => browse_file(self.dialogs.as_ref(), args),
            "BrowseForFolder" => browse_folder(self.dialogs.as_ref(), args),
            "BrowseForSave" => browse_save(self.dialogs.as_ref(), args),
            "OpenFolder" => Err(not_yet_migrated("material", method)),
            "StageDroppedFile" => folder_files::stage_dropped_file(args, "material", "material.bgsm", MAX_STAGED_BYTES),
            "Inspect" => self.inspect(args),
            "SetFields" => self.set_fields(args),
            "ToJson" => self.to_json(args),
            "FromJson" => self.from_json(args),
            "ConvertFolder" => self.convert_folder(args),
            "UpgradePbr" => self.upgrade_pbr(args),
            _ => Err(RpcError::unknown_method("material", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target() -> MaterialTarget {
        MaterialTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())))
    }

    #[test]
    fn unknown_method_and_missing_radicle_are_reported() {
        let t = target();
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        for method in ["Inspect", "ToJson", "FromJson"] {
            assert_eq!(t.invoke(method, &[json!("a.bgsm")]).unwrap_err().kind, "RadicleUnavailable", "{method}");
        }
        let allowed = [json!("a.bgsm"), json!({}), json!(""), json!(true)];
        assert_eq!(t.invoke("SetFields", &allowed).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn browse_methods_reach_the_dialog_provider() {
        let t = target();
        for method in ["BrowseForFile", "BrowseForFolder", "BrowseForSave"] {
            assert_eq!(t.invoke(method, &[]).unwrap_err().kind, "FileDialogUnavailable", "{method}");
        }
    }

    #[test]
    fn set_fields_in_place_requires_overwrite() {
        let t = target();
        let err = t.invoke("SetFields", &[json!("a.bgsm"), json!({"x": 1}), json!("")]).unwrap_err();
        assert_eq!(err.kind, "OutputExists");
    }

    #[test]
    fn existing_export_output_asks_before_replacing() {
        let dir = tempfile::tempdir().unwrap();
        let out = dir.path().join("a.json");
        fs::write(&out, b"{}").unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = MaterialTarget::new(RadicleRuntime::unavailable(), Arc::new(RwLock::new(settings)));
        for method in ["ToJson", "FromJson"] {
            let reply = t.invoke(method, &[json!("a.bgsm"), json!(out.to_string_lossy()), json!(false)]).unwrap();
            assert!(reply.as_str().unwrap().starts_with("Error: Output already exists"), "{method}");
            // Exporting onto its own source is refused outright, never offered as a replace.
            let same = t.invoke(method, &[json!(out.to_string_lossy()), json!(out.to_string_lossy()), json!(false)]);
            assert!(same.unwrap_err().message.contains("must differ"), "{method}");
        }
    }

    #[test]
    fn read_input_requires_path_and_existing_file() {
        assert_eq!(MaterialTarget::read_input(" ").unwrap_err().kind, "InvalidArguments");
        assert_eq!(MaterialTarget::read_input("Z:/missing.bgsm").unwrap_err().kind, "SourceReadFailed");
    }

    #[test]
    fn convert_folder_plans_converts_skips_and_reports_failures() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        // A version 2 BGSM with every field zero; bytes past the layout are kept as trailing data.
        let mut bgsm = b"BGSM".to_vec();
        bgsm.extend_from_slice(&2u32.to_le_bytes());
        bgsm.extend_from_slice(&[0u8; 512]);
        fs::write(dir.path().join("new.bgsm"), &bgsm).unwrap();
        fs::write(dir.path().join("bad.bgsm"), b"nope").unwrap();
        fs::write(dir.path().join("done.bgsm"), &bgsm).unwrap();
        fs::write(dir.path().join("done.bgsm.json"), b"kept").unwrap();
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = MaterialTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let run = |dry_run: bool| -> Value {
            let args = [json!(dir.path().to_string_lossy()), json!("toJson"), json!(dry_run), json!(false)];
            serde_json::from_str(t.invoke("ConvertFolder", &args).unwrap().as_str().unwrap()).unwrap()
        };

        let plan = run(true);
        assert_eq!((&plan["wouldConvert"], &plan["converted"]), (&json!(2), &json!(0)));
        assert_eq!((&plan["skippedExisting"], &plan["failed"]), (&json!(1), &json!(0)));
        assert!(!dir.path().join("new.bgsm.json").exists());

        let done = run(false);
        assert_eq!((&done["converted"], &done["skippedExisting"]), (&json!(1), &json!(1)));
        assert_eq!((&done["failed"], &done["ok"]), (&json!(1), &json!(false)));
        assert!(dir.path().join("new.bgsm.json").exists());
        assert!(!dir.path().join("bad.bgsm.json").exists());
        assert_eq!(fs::read(dir.path().join("done.bgsm.json")).unwrap(), b"kept");
    }

    #[test]
    fn folder_scan_does_not_follow_linked_folders() {
        let dir = tempfile::tempdir().unwrap();
        let (chosen, outside) = (dir.path().join("chosen"), dir.path().join("outside"));
        fs::create_dir_all(chosen.join("sub")).unwrap();
        fs::create_dir_all(&outside).unwrap();
        fs::write(chosen.join("a.bgsm"), b"a").unwrap();
        fs::write(outside.join("b.bgsm"), b"b").unwrap();
        crate::write_guard::link_dir(&outside, &chosen.join("away"));
        crate::write_guard::link_dir(&chosen, &chosen.join("sub").join("loop"));

        let mut queue = vec![chosen.clone()];
        let mut files = Vec::new();
        while let Some(folder) = queue.pop() {
            files.extend(scan_folder(&folder, &mut queue).unwrap());
            assert!(queue.len() < 8, "the walk followed a link back into the folder");
        }
        assert_eq!(files, [chosen.join("a.bgsm")]);
    }

    #[test]
    fn upgrade_pbr_validates_inputs_before_radicle() {
        let t = target();
        let run = |args: &[Value]| t.invoke("UpgradePbr", args).unwrap_err().kind;
        assert_eq!(run(&[json!("")]), "InvalidArguments");
        assert_eq!(run(&[json!("a.bgsm"), json!(""), json!(""), json!(false)]), "OutputPathRequired");
        assert_eq!(run(&[json!("a.bgsm"), json!(""), json!(""), json!(true)]), "RadicleUnavailable");
    }

    #[test]
    fn upgrade_pbr_plans_then_writes_into_the_output_folder() {
        let Ok(dll) = std::env::var("RADICLE_DLL_PATH") else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        let Some(lib) = runtime.library.clone() else {
            return;
        };
        let dir = tempfile::tempdir().unwrap();
        let materials = dir.path().join("Data").join("materials");
        fs::create_dir_all(&materials).unwrap();
        let source = materials.join("a.bgsm");
        // A zeroed version 2 body; upgrading drops the bytes past the layout.
        let mut bytes = b"BGSM".to_vec();
        bytes.extend_from_slice(&2u32.to_le_bytes());
        bytes.extend_from_slice(&[0u8; 512]);
        fs::write(&source, bytes).unwrap();
        let output = dir.path().join("Out");
        let settings = Settings {
            output_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let t = MaterialTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let run = |dry_run: bool| -> Value {
            let args = [
                json!(source.to_string_lossy()),
                json!(output.to_string_lossy()),
                json!(""),
                json!(dry_run),
                json!(false),
            ];
            serde_json::from_str(t.invoke("UpgradePbr", &args).unwrap().as_str().unwrap()).unwrap()
        };

        assert_eq!(run(true)["ready"], json!(1));
        assert!(!output.exists());

        assert_eq!(run(false)["upgraded"], json!(1));
        let written = output.join("materials").join("a.bgsm");
        let written = lib.material_read(&fs::read(written).unwrap()).unwrap();
        assert_eq!(written.version().unwrap(), 22);
        assert!(output.join("textures/pbrupgrade/dielectric_r.dds").is_file());

        let again = run(false);
        assert_eq!((&again["failed"], &again["ok"]), (&json!(1), &json!(false)));
    }

    #[test]
    fn convert_folder_validates_inputs_before_radicle() {
        let dir = tempfile::tempdir().unwrap();
        let t = target();
        assert_eq!(
            t.invoke("ConvertFolder", &[json!(""), json!("toJson")]).unwrap_err().kind,
            "InvalidArguments"
        );
        assert_eq!(
            t.invoke("ConvertFolder", &[json!(dir.path().to_string_lossy()), json!("bogus")])
                .unwrap_err()
                .kind,
            "InvalidArguments"
        );
        assert_eq!(
            t.invoke("ConvertFolder", &[json!(dir.path().to_string_lossy()), json!("toJson"), json!(true)])
                .unwrap_err()
                .kind,
            "RadicleUnavailable"
        );
    }
}
