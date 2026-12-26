use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::base64;
use crate::file_guard::{opened_path, FileGuard};
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{extension_lower, json_value_arg, not_yet_migrated, radicle_err};
use crate::write_guard::is_path_inside_directory;

const MAX_IMAGE_BYTES: u64 = 8 * 1024 * 1024;

pub struct FomodTarget {
    policy: OutputPolicy,
    guard: FileGuard,
}

fn image_mime(ext: &str) -> Option<&'static str> {
    match ext {
        "png" => Some("image/png"),
        "jpg" | "jpeg" => Some("image/jpeg"),
        "gif" => Some("image/gif"),
        "bmp" => Some("image/bmp"),
        "webp" => Some("image/webp"),
        _ => None,
    }
}

impl FomodTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            guard: FileGuard::new(runtime.clone(), settings.clone()),
            policy: OutputPolicy::new(runtime, settings),
        }
    }

    fn folder(args: &[Value]) -> Result<PathBuf, RpcError> {
        let raw = string_arg(args, 0).trim();
        if raw.is_empty() {
            return Err(RpcError::new("InvalidArguments", "modFolder is required"));
        }
        Ok(PathBuf::from(raw))
    }

    fn parse(text: String) -> Result<Value, RpcError> {
        serde_json::from_str(&text)
            .map_err(|e| RpcError::new("FomodResponseInvalid", format!("Radicle returned invalid JSON: {e}")))
    }

    // Constraint: the MCP layer confines no paths, so a call it marks is checked here.
    fn confine(&self, folder: &Path) -> Result<(), RpcError> {
        for path in std::iter::once(folder.to_path_buf()).chain(installer_paths(folder)) {
            self.guard.validate_read_path(&path.to_string_lossy())?;
        }
        Ok(())
    }

    fn read(&self, args: &[Value]) -> Result<Value, RpcError> {
        if bool_arg(args, 1) {
            self.confine(&Self::folder(args)?)?;
        }
        let lib = self.policy.require_radicle()?;
        let text = lib
            .fomod_read_folder_json(&Self::folder(args)?)
            .map_err(|e| radicle_err("FomodReadFailed", e))?;
        Self::parse(text)
    }

    fn validate(&self, args: &[Value]) -> Result<Value, RpcError> {
        if bool_arg(args, 2) {
            self.confine(&Self::folder(args)?)?;
        }
        let lib = self.policy.require_radicle()?;
        let folder = Self::folder(args)?;
        let document = match json_value_arg(args, 1)? {
            Value::Null => None,
            other => Some(other.to_string()),
        };
        let text = lib
            .fomod_validate_json(&folder, document.as_deref())
            .map_err(|e| radicle_err("FomodValidateFailed", e))?;
        Self::parse(text)
    }

    fn write(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = Self::folder(args)?;
        let document = json_value_arg(args, 1)?;
        if !document.is_object() {
            return Err(RpcError::new("InvalidArguments", "document must be a JSON object"));
        }
        let dry_run = args.get(2).and_then(Value::as_bool).unwrap_or(true);
        if !dry_run {
            for path in std::iter::once(folder.clone()).chain(installer_paths(&folder)) {
                self.policy.ensure_inside_roots(&path)?;
                self.policy.check_write_guard(&path, false)?;
            }
        }
        let text = self
            .policy
            .require_radicle()?
            .fomod_write_folder_json(&folder, &document.to_string(), dry_run)
            .map_err(|e| radicle_err("FomodWriteFailed", e))?;
        Self::parse(text)
    }

    fn list_directory(&self, args: &[Value]) -> Result<Value, RpcError> {
        let lib = self.policy.require_radicle()?;
        let text = lib
            .fomod_list_directory_json(&Self::folder(args)?, string_arg(args, 1).trim())
            .map_err(|e| radicle_err("FomodListFailed", e))?;
        Self::parse(text)
    }

    fn read_image(&self, args: &[Value]) -> Result<Value, RpcError> {
        let folder = Self::folder(args)?;
        let relative = string_arg(args, 1).trim().replace('\\', "/");
        if relative.is_empty() {
            return Err(RpcError::new("InvalidArguments", "image path is required"));
        }
        let mime = image_mime(&extension_lower(&relative))
            .ok_or_else(|| RpcError::new("UnsupportedImage", "Only png, jpg, gif, bmp and webp images can be shown"))?;
        let path = folder.join(&relative);
        if relative.split('/').any(|p| p == "..") || !is_path_inside_directory(&path, &folder) {
            return Err(RpcError::new("PathTraversalBlocked", "Image path escapes the mod folder"));
        }
        read_capped(&path, &folder).map(|bytes| {
            json!({"mime": mime, "dataUri": format!("data:{mime};base64,{}", base64::encode(&bytes))})
        })
    }
}

// Constraint: covers what Radicle reads and `write_fomod_folder` touches; it matches names without case and follows links.
fn installer_paths(mod_folder: &Path) -> Vec<PathBuf> {
    const FILES: [&str; 4] = ["info.xml", "ModuleConfig.xml", "info.xml.bak", "ModuleConfig.xml.bak"];
    let mut paths = Vec::new();
    for folder in entries_named(mod_folder, &["fomod"]) {
        paths.extend(entries_named(&folder, &FILES));
        paths.push(folder);
    }
    paths
}

fn entries_named(dir: &Path, names: &[&str]) -> Vec<PathBuf> {
    let listed = fs::read_dir(dir)
        .into_iter()
        .flatten()
        .flatten()
        .filter(|entry| {
            let name = entry.file_name().to_string_lossy().into_owned();
            names.iter().any(|wanted| name.eq_ignore_ascii_case(wanted))
        })
        .map(|entry| entry.path());
    names.iter().map(|name| dir.join(name)).chain(listed).collect()
}

// Constraint: the containment test runs on the opened file, so a link swapped in after the path test is caught.
fn read_capped(path: &Path, folder: &Path) -> Result<Vec<u8>, RpcError> {
    let failed = |e: std::io::Error| RpcError::new("SourceReadFailed", format!("{}: {e}", path.display()));
    let file = fs::File::open(path).map_err(failed)?;
    if !is_path_inside_directory(&opened_path(&file, path).map_err(failed)?, folder) {
        return Err(RpcError::new("PathTraversalBlocked", "Image path escapes the mod folder"));
    }
    let mut bytes = Vec::new();
    file.take(MAX_IMAGE_BYTES + 1).read_to_end(&mut bytes).map_err(failed)?;
    if bytes.len() as u64 > MAX_IMAGE_BYTES {
        return Err(RpcError::new("SourceTooLarge", "Image is larger than 8 MiB"));
    }
    Ok(bytes)
}

impl RpcTarget for FomodTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "BrowseForFolder" => Err(not_yet_migrated("fomod", method)),
            "Read" => self.read(args),
            "Validate" => self.validate(args),
            "Write" => self.write(args),
            "ListDirectory" => self.list_directory(args),
            "ReadImage" => self.read_image(args),
            _ => Err(RpcError::unknown_method("fomod", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::write_guard::link_dir;

    fn target() -> FomodTarget {
        FomodTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())))
    }

    #[test]
    fn unknown_method_and_missing_radicle_are_reported() {
        let t = target();
        assert_eq!(t.invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
        assert_eq!(t.invoke("Read", &[json!("C:/mod")]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("Read", &[json!("")]).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn write_requires_object_document_before_touching_disk() {
        let t = target();
        let err = t.invoke("Write", &[json!("C:/mod"), json!("[]")]).unwrap_err();
        assert!(["RadicleUnavailable", "InvalidArguments"].contains(&err.kind.as_str()));
    }

    fn target_with_data(data: &Path) -> FomodTarget {
        let settings = Settings { data_folder: data.to_string_lossy().into_owned(), ..Settings::default() };
        FomodTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
    }

    fn write_kind(target: &FomodTarget, mod_folder: &Path) -> String {
        let args = [json!(mod_folder), json!({}), json!(false)];
        target.invoke("Write", &args).unwrap_err().kind
    }

    #[test]
    fn write_refuses_a_fomod_folder_linked_outside_the_roots() {
        let (root, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let (data, linked) = (root.path().join("Data"), root.path().join("DataLink"));
        for dir in ["Shared", "Out", "Case", "In", "Plain"] {
            fs::create_dir_all(data.join(dir)).unwrap();
        }
        link_dir(&data, &linked);
        link_dir(outside.path(), &data.join("Out").join("fomod"));
        link_dir(outside.path(), &data.join("Case").join("FoMod"));
        link_dir(&data.join("Shared"), &data.join("In").join("fomod"));
        let t = target_with_data(&linked);

        assert_eq!(write_kind(&t, &data.join("Out")), "OutputDirNotAllowed");
        assert_eq!(write_kind(&t, &linked.join("Case")), "OutputDirNotAllowed");
        assert_eq!(write_kind(&t, &data.join("In")), "RadicleUnavailable");
        assert_eq!(write_kind(&t, &linked.join("Plain")), "RadicleUnavailable");
    }

    #[cfg(unix)]
    #[test]
    fn write_refuses_installer_files_linked_outside_the_roots() {
        let (data, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let secret = outside.path().join("secret");
        fs::write(&secret, b"s").unwrap();
        let t = target_with_data(data.path());
        for name in ["info.xml", "moduleconfig.xml", "Info.xml.bak", "ModuleConfig.xml.bak"] {
            let mod_folder = data.path().join(format!("mod-{name}"));
            fs::create_dir_all(mod_folder.join("fomod")).unwrap();
            std::os::unix::fs::symlink(&secret, mod_folder.join("fomod").join(name)).unwrap();
            assert_eq!(write_kind(&t, &mod_folder), "OutputDirNotAllowed", "{name}");
        }
    }

    // Regression: an MCP client could read or validate a FOMOD outside the configured roots, directly or through a link.
    #[test]
    fn a_confined_read_or_validate_stays_inside_the_roots() {
        let (root, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        let data = root.path().join("Data");
        fs::create_dir_all(data.join("Plain")).unwrap();
        fs::create_dir_all(data.join("Out")).unwrap();
        link_dir(outside.path(), &data.join("Out").join("fomod"));
        let t = target_with_data(&data);
        let kind = |method: &str, args: &[Value]| t.invoke(method, args).unwrap_err().kind;

        for folder in [outside.path().to_path_buf(), data.join("Out")] {
            assert_eq!(kind("Read", &[json!(folder), json!(true)]), "PathOutsideAllowedRoots");
            assert_eq!(kind("Validate", &[json!(folder), Value::Null, json!(true)]), "PathOutsideAllowedRoots");
        }
        assert_eq!(kind("Read", &[json!(data.join("Plain")), json!(true)]), "RadicleUnavailable");
        assert_eq!(kind("Validate", &[json!(data.join("Plain")), Value::Null, json!(true)]), "RadicleUnavailable");
        assert_eq!(kind("Read", &[json!(outside.path())]), "RadicleUnavailable");
    }

    // Regression: an image folder swapped for a link after the path test was read from outside the mod folder.
    #[test]
    fn an_opened_image_outside_the_mod_folder_is_not_returned() {
        let (folder, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
        fs::write(outside.path().join("secret.png"), b"secret").unwrap();
        fs::write(folder.path().join("a.png"), b"png").unwrap();
        link_dir(outside.path(), &folder.path().join("images"));
        let swapped = folder.path().join("images").join("secret.png");
        assert_eq!(read_capped(&swapped, folder.path()).unwrap_err().kind, "PathTraversalBlocked");
        assert_eq!(read_capped(&folder.path().join("a.png"), folder.path()).unwrap(), b"png");
    }

    #[test]
    fn read_image_rejects_traversal_and_non_images() {
        let t = target();
        let dir = tempfile::tempdir().unwrap();
        let folder = json!(dir.path().to_string_lossy());
        assert_eq!(t.invoke("ReadImage", &[folder.clone(), json!("../x.png")]).unwrap_err().kind, "PathTraversalBlocked");
        assert_eq!(t.invoke("ReadImage", &[folder.clone(), json!("a.exe")]).unwrap_err().kind, "UnsupportedImage");
        fs::create_dir_all(dir.path().join("images")).unwrap();
        fs::write(dir.path().join("images/a.PNG"), b"png").unwrap();
        let ok = t.invoke("ReadImage", &[folder, json!("images\\a.PNG")]).unwrap();
        assert_eq!(ok["mime"], "image/png");
        assert_eq!(ok["dataUri"], format!("data:image/png;base64,{}", base64::encode(b"png")));
    }
}
