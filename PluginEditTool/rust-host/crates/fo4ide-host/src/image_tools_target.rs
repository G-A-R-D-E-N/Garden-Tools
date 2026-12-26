use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use radicle_ffi::image_tools::ImageOutput;
use radicle_ffi::RadicleLibrary;
use serde_json::{json, Map, Value};

use crate::base64;
use crate::image_tools_sources::{
    archive_sources, folder_sources, image_extension, image_files, list_archive, read_source, Source, Sources,
    MAX_BATCH_FILES,
};
use crate::image_tools_upscale::{run_upscaler, upscaler_program, Upscaler};
use crate::output_policy::OutputPolicy;
use crate::rpc::{RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{display, json_value_arg, publish, publish_set, radicle_err};
use crate::write_guard::normalize_for_comparison;

const MAX_BATCH_SIZES: usize = 8;
const PROCESS_KEYS: [&str; 9] =
    ["max_side", "width", "height", "no_upscale", "filter", "format", "mips", "colours", "like_dxgi"];

fn invalid(message: impl Into<String>) -> RpcError {
    RpcError::new("InvalidArguments", message)
}

fn request_arg(args: &[Value]) -> Result<Map<String, Value>, RpcError> {
    match json_value_arg(args, 0)? {
        Value::Object(map) => Ok(map),
        _ => Err(invalid("A request object is required")),
    }
}

fn text<'a>(request: &'a Map<String, Value>, key: &str) -> &'a str {
    request.get(key).and_then(Value::as_str).unwrap_or("").trim()
}

fn flag(request: &Map<String, Value>, key: &str) -> bool {
    request.get(key).and_then(Value::as_bool).unwrap_or(false)
}

fn required_input(request: &Map<String, Value>) -> Result<PathBuf, RpcError> {
    let input = text(request, "input");
    if input.is_empty() {
        return Err(invalid("An input image path is required"));
    }
    Ok(PathBuf::from(input))
}

fn archive_arg(request: &Map<String, Value>) -> Option<PathBuf> {
    let archive = text(request, "archive");
    (!archive.is_empty()).then(|| PathBuf::from(archive))
}

fn file_key(path: &Path) -> String {
    let resolved = normalize_for_comparison(path).to_string_lossy().into_owned();
    if cfg!(windows) {
        resolved.to_lowercase()
    } else {
        resolved
    }
}

fn same_file(a: &Path, b: &Path) -> bool {
    file_key(a) == file_key(b)
}

fn process_request(request: &Map<String, Value>, container: &str) -> String {
    let mut forwarded: Map<String, Value> = request
        .iter()
        .filter(|(key, value)| PROCESS_KEYS.contains(&key.as_str()) && !value.is_null())
        .map(|(key, value)| (key.clone(), value.clone()))
        .collect();
    forwarded.insert("container".into(), json!(container));
    Value::Object(forwarded).to_string()
}

fn info_object(output: &ImageOutput) -> Result<Map<String, Value>, RpcError> {
    match serde_json::from_str::<Value>(&output.info) {
        Ok(Value::Object(map)) => Ok(map),
        _ => Err(RpcError::new("ImageFailed", "Radicle returned an unreadable image report")),
    }
}

fn batch_sizes(request: &Map<String, Value>) -> Result<Vec<u64>, RpcError> {
    let sizes: Vec<u64> = request
        .get("sizes")
        .and_then(Value::as_array)
        .map(|items| items.iter().filter_map(Value::as_u64).collect())
        .unwrap_or_default();
    if sizes.is_empty() || sizes.len() > MAX_BATCH_SIZES || sizes.iter().any(|&s| s == 0 || s > 16_384) {
        return Err(invalid("sizes must list 1 to 8 values between 1 and 16384"));
    }
    Ok(sizes)
}

fn lowercase_list(request: &Map<String, Value>, key: &str) -> Vec<String> {
    request
        .get(key)
        .and_then(Value::as_array)
        .map(|items| {
            items
                .iter()
                .filter_map(Value::as_str)
                .map(|s| s.trim().to_lowercase())
                .filter(|s| !s.is_empty())
                .collect()
        })
        .unwrap_or_default()
}

fn batch_target(out: &Path, relative: &Path, size: u64, per_size_folders: bool) -> PathBuf {
    if per_size_folders {
        return out.join(size.to_string()).join(relative);
    }
    let stem = relative.file_stem().unwrap_or_default().to_string_lossy();
    let extension = relative.extension().unwrap_or_default().to_string_lossy();
    out.join(relative).with_file_name(format!("{stem}_{size}.{extension}"))
}

fn blob_part<'a>(blob: &'a [u8], parts: &[Value], name: &str) -> Result<&'a [u8], RpcError> {
    parts
        .iter()
        .find(|part| part["name"] == name)
        .and_then(|part| {
            let start = usize::try_from(part["offset"].as_u64()?).ok()?;
            let size = usize::try_from(part["size"].as_u64()?).ok()?;
            blob.get(start..start.checked_add(size)?)
        })
        .ok_or_else(|| RpcError::new("ImageFailed", format!("Radicle returned no {name} image")))
}

fn png_url(blob: &[u8], parts: &[Value], name: &str) -> Result<Value, RpcError> {
    Ok(json!(format!("data:image/png;base64,{}", base64::encode(blob_part(blob, parts, name)?))))
}

pub struct ImageToolsTarget {
    policy: OutputPolicy,
}

impl ImageToolsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self { policy: OutputPolicy::new(runtime, settings) }
    }

    fn output_file(&self, raw: &str) -> Result<PathBuf, RpcError> {
        let output = self.policy.resolve_output_file(raw)?;
        self.policy.check_write_guard(&output, false)?;
        Ok(output)
    }

    fn convert_one(
        &self,
        lib: &RadicleLibrary,
        source: &[u8],
        output: &Path,
        request: &Map<String, Value>,
        overwrite: bool,
    ) -> Result<Map<String, Value>, RpcError> {
        let container =
            image_extension(output).ok_or_else(|| invalid("The output must be a .dds or .png file"))?;
        let result = lib
            .image_process(source, &process_request(request, container))
            .map_err(|e| radicle_err("ImageFailed", e))?;
        let mut info = info_object(&result)?;
        if info.get("skipped").and_then(Value::as_bool) != Some(true) {
            if let Some(parent) = output.parent() {
                fs::create_dir_all(parent)
                    .map_err(|e| RpcError::new("WriteFailed", format!("{}: {e}", display(parent))))?;
            }
            publish(output, &result.bytes, overwrite, "OutputExists")?;
            info.insert("outputPath".into(), json!(display(output)));
            info.insert("bytes".into(), json!(result.bytes.len()));
        }
        Ok(info)
    }

    fn process(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args)?;
        let input = required_input(&request)?;
        let output = self.output_file(text(&request, "output"))?;
        let overwrite = flag(&request, "overwrite");
        if !overwrite && output.exists() {
            return Err(RpcError::new("OutputExists", format!("{} already exists", display(&output))));
        }
        let lib = self.policy.require_radicle()?;
        let source = read_source(lib, archive_arg(&request).as_deref(), &input)?;
        Ok(Value::Object(self.convert_one(lib, &source, &output, &request, overwrite)?))
    }

    fn batch_resize(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args)?;
        let folder = PathBuf::from(text(&request, "folder"));
        let archive = archive_arg(&request);
        let recurse = flag(&request, "recurse");
        let out = self.policy.resolve_output_dir(text(&request, "output_folder"))?;
        let sizes = batch_sizes(&request)?;
        let ignore = lowercase_list(&request, "ignore");
        let overwrite = flag(&request, "overwrite");
        let per_size_folders = flag(&request, "per_size_folders");
        let lib = self.policy.require_radicle()?;
        let (mut written, mut skipped) = (0usize, 0usize);
        let sources = match &archive {
            Some(archive) => archive_sources(lib, archive, text(&request, "folder"), recurse)?,
            None => folder_sources(&folder, recurse)?,
        };
        let mut failed = sources.failed;
        let files = sources.files;
        let selected: Vec<_> = files
            .iter()
            .filter(|file| archive.is_some() || !file.input.starts_with(&out) || folder.starts_with(&out))
            .collect();
        // Invariant: no batch destination may replace a file the batch still has to read.
        let inputs: HashSet<String> =
            if archive.is_some() { HashSet::new() } else { selected.iter().map(|file| file_key(&file.input)).collect() };
        for source_file in selected {
            let (input, relative) = (&source_file.input, &source_file.relative);
            let name = input.file_name().unwrap_or_default().to_string_lossy().to_lowercase();
            if ignore.iter().any(|term| name.contains(term)) {
                skipped += 1;
                continue;
            }
            let source = match read_source(lib, archive.as_deref(), input) {
                Ok(bytes) => bytes,
                Err(error) => {
                    failed.push(json!({"input": display(input), "error": error.message}));
                    continue;
                }
            };
            for &size in &sizes {
                let target = batch_target(&out, relative, size, per_size_folders);
                let mut sized = request.clone();
                sized.insert("max_side".into(), json!(size));
                let result = self.output_file(&display(&target)).and_then(|target| {
                    if inputs.contains(&file_key(&target)) || (!overwrite && target.exists()) {
                        return Ok(None);
                    }
                    self.convert_one(lib, &source, &target, &sized, overwrite).map(Some)
                });
                match result {
                    Ok(Some(info)) if info.get("outputPath").is_some() => written += 1,
                    Ok(_) => skipped += 1,
                    Err(error) => failed.push(json!({"input": display(input), "error": error.message})),
                }
            }
        }
        Ok(json!({"files": files.len(), "written": written, "skipped": skipped, "failed": failed}))
    }

    fn colour_report(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args)?;
        let archive = archive_arg(&request);
        let lib = self.policy.require_radicle()?;
        let recurse = flag(&request, "recurse");
        let path = PathBuf::from(text(&request, "path"));
        let paths = if let Some(archive) = &archive {
            archive_sources(lib, archive, text(&request, "path"), recurse)?
                .files
                .into_iter()
                .map(|file| file.input)
                .collect()
        } else if path.is_dir() {
            image_files(&path, recurse)?
        } else if path.is_file() {
            vec![path.clone()]
        } else {
            return Err(RpcError::new("SourceReadFailed", format!("Not found: {}", display(&path))));
        };
        if paths.is_empty() || paths.len() > MAX_BATCH_FILES {
            return Err(invalid("No .dds or .png files to count, or too many"));
        }
        let top = request.get("top").and_then(Value::as_u64).unwrap_or(32).min(1024) as u32;
        let paths: Vec<String> = paths.iter().map(|p| p.to_string_lossy().into_owned()).collect();
        let archive = archive.map(|a| a.to_string_lossy().into_owned());
        let report = lib
            .image_colour_report_json(archive.as_deref(), &paths, top)
            .map_err(|e| radicle_err("ImageFailed", e))?;
        serde_json::from_str(&report).map_err(|e| RpcError::new("ImageFailed", e.to_string()))
    }

    fn list_archive_images(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args)?;
        let Some(archive) = archive_arg(&request) else {
            return Err(invalid("An archive path is required"));
        };
        let query = text(&request, "query");
        list_archive(self.policy.require_radicle()?, &archive, (!query.is_empty()).then_some(query))
    }

    fn upscale_one(
        &self,
        lib: &RadicleLibrary,
        upscaler: &Upscaler<'_>,
        source: &[u8],
        target: &Path,
        overwrite: bool,
    ) -> Result<(), RpcError> {
        let png = lib
            .image_process(source, &json!({"container": "png"}).to_string())
            .map_err(|e| radicle_err("ImageFailed", e))?;
        let info = info_object(&png)?;
        let upscaled = run_upscaler(upscaler, &png.bytes)?;
        let mut request = Map::new();
        if let Some(format) = info.get("source_dxgi") {
            request.insert("like_dxgi".into(), format.clone());
        }
        let mips = info.get("source_mips").and_then(Value::as_u64).map_or(true, |count| count > 1);
        request.insert("mips".into(), json!(mips));
        self.convert_one(lib, &upscaled, target, &request, overwrite).map(|_| ())
    }

    fn upscale(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = request_arg(args)?;
        let configured = self.policy.settings.read().expect("settings lock poisoned").image_upscaler_path.clone();
        let program = upscaler_program(&configured)?;
        let archive = archive_arg(&request);
        let input = text(&request, "input");
        let root = PathBuf::from(input);
        let recurse = flag(&request, "recurse");
        let overwrite = flag(&request, "overwrite");
        let model = text(&request, "model");
        let scale = request.get("scale").and_then(Value::as_u64).unwrap_or(2);
        if !(1..=8).contains(&scale) {
            return Err(invalid("scale must be between 1 and 8"));
        }
        let upscaler = Upscaler { program: &program, model, scale };
        let out = self.policy.resolve_output_dir(text(&request, "output_folder"))?;
        let lib = self.policy.require_radicle()?;
        let sources = match &archive {
            Some(archive) => archive_sources(lib, archive, input, recurse)?,
            None if root.is_file() && image_extension(&root).is_some() => Sources {
                files: vec![Source {
                    relative: root.file_name().map(PathBuf::from).unwrap_or_default(),
                    input: root.clone(),
                }],
                failed: Vec::new(),
            },
            None => folder_sources(&root, recurse)?,
        };
        let (mut written, mut skipped) = (0usize, 0usize);
        let mut failed = sources.failed;
        for source_file in sources
            .files
            .iter()
            .filter(|file| archive.is_some() || !file.input.starts_with(&out) || root.starts_with(&out))
        {
            let target = out.join(&source_file.relative);
            if (archive.is_none() && same_file(&source_file.input, &target)) || (!overwrite && target.exists()) {
                skipped += 1;
                continue;
            }
            let result = self.output_file(&display(&target)).and_then(|target| {
                let source = read_source(lib, archive.as_deref(), &source_file.input)?;
                self.upscale_one(lib, &upscaler, &source, &target, overwrite)
            });
            match result {
                Ok(()) => written += 1,
                Err(error) if error.kind == "UpscalerStartFailed" => return Err(error),
                Err(error) => failed.push(json!({"input": display(&source_file.input), "error": error.message})),
            }
        }
        Ok(json!({"files": sources.files.len(), "written": written, "skipped": skipped, "failed": failed}))
    }

    fn palette(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = request_arg(args)?;
        let input = required_input(&request)?;
        let write = flag(&request, "write");
        let overwrite = flag(&request, "overwrite");
        let outputs = if write {
            let remap = self.output_file(text(&request, "output_remap"))?;
            let gradient = self.output_file(text(&request, "output_gradient"))?;
            for output in [&remap, &gradient] {
                if image_extension(output) != Some("dds") {
                    return Err(invalid("Palette outputs must be .dds files"));
                }
                if same_file(&input, output) {
                    return Err(RpcError::new("OutputExists", "A palette output must not replace the source"));
                }
                if !overwrite && output.exists() {
                    return Err(RpcError::new("OutputExists", format!("{} already exists", display(output))));
                }
            }
            if same_file(&remap, &gradient) {
                return Err(invalid("The remap and gradient outputs must differ"));
            }
            Some((remap, gradient))
        } else {
            None
        };
        let archive = archive_arg(&request);
        for key in ["input", "archive", "write", "overwrite", "output_remap", "output_gradient"] {
            request.remove(key);
        }
        let lib = self.policy.require_radicle()?;
        let result = lib
            .image_palette(&read_source(lib, archive.as_deref(), &input)?, &Value::Object(request).to_string())
            .map_err(|e| radicle_err("PaletteFailed", e))?;
        let mut info = info_object(&result)?;
        let parts = match info.remove("parts") {
            Some(Value::Array(parts)) => parts,
            _ => return Err(RpcError::new("ImageFailed", "Radicle returned no palette files")),
        };
        if parts.iter().any(|part| part["name"] == "preview_source") {
            let variants = info.get("variants").and_then(Value::as_array).map_or(0, Vec::len);
            let previews = (0..variants)
                .map(|i| png_url(&result.bytes, &parts, &format!("preview_variant_{i}")))
                .collect::<Result<Vec<_>, _>>()?;
            info.insert(
                "previews".into(),
                json!({
                    "source": png_url(&result.bytes, &parts, "preview_source")?,
                    "zones": png_url(&result.bytes, &parts, "preview_zones")?,
                    "variants": previews,
                }),
            );
        }
        if let Some((remap, gradient)) = outputs {
            publish_set(
                &[
                    (&remap, blob_part(&result.bytes, &parts, "remap")?),
                    (&gradient, blob_part(&result.bytes, &parts, "gradient")?),
                ],
                overwrite,
                "OutputExists",
            )?;
            info.insert("remapPath".into(), json!(display(&remap)));
            info.insert("gradientPath".into(), json!(display(&gradient)));
        }
        Ok(Value::Object(info))
    }
}

impl RpcTarget for ImageToolsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Process" => self.process(args),
            "BatchResize" => self.batch_resize(args),
            "ColourReport" => self.colour_report(args),
            "Palette" => self.palette(args),
            "ListArchiveImages" => self.list_archive_images(args),
            "Upscale" => self.upscale(args),
            other => Err(RpcError::unknown_method("imageTools", other)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // Detects: batch names that overwrite one another across sizes, or lose the subfolder of a recursed file.
    #[test]
    fn batch_targets_keep_the_relative_folder_and_separate_sizes() {
        let out = Path::new("out");
        let relative = Path::new("armor").join("chest_d.dds");
        assert_eq!(batch_target(out, &relative, 512, false), out.join("armor").join("chest_d_512.dds"));
        assert_eq!(batch_target(out, &relative, 512, true), out.join("512").join("armor").join("chest_d.dds"));
    }

    // Detects: the key filter dropping the source format, so an upscaled BC7 texture is rewritten as BC1.
    #[test]
    fn forwarded_requests_keep_the_source_format_hint() {
        let request = json!({"like_dxgi": 98, "mips": false, "overwrite": true});
        let forwarded: Value = serde_json::from_str(&process_request(request.as_object().unwrap(), "dds")).unwrap();
        assert_eq!(forwarded, json!({"like_dxgi": 98, "mips": false, "container": "dds"}));
    }

    // Detects: a part table that reads past the returned blob being sliced instead of refused.
    #[test]
    fn blob_parts_outside_the_blob_are_refused() {
        let blob = [1u8, 2, 3, 4];
        let parts = [json!({"name": "remap", "offset": 1, "size": 2}), json!({"name": "gradient", "offset": 3, "size": 9})];
        assert_eq!(blob_part(&blob, &parts, "remap").unwrap(), [2, 3]);
        assert!(blob_part(&blob, &parts, "gradient").is_err());
    }
}
