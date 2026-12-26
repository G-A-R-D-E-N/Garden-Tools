use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

use serde_json::{json, Value};

use super::state::NifTarget;
use super::studio::{exists_as_text, refuse_inputs, require_extension};
use crate::nif_io::{json_arg, radicle_error, radicle_json, require_radicle};
use crate::rpc::{bool_arg, string_arg, RpcError};

struct Staging(PathBuf);

impl Drop for Staging {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

struct TargetLocks(Vec<PathBuf>);

impl Drop for TargetLocks {
    fn drop(&mut self) {
        for path in &self.0 {
            let _ = fs::remove_file(path);
        }
    }
}

fn lock_key(path: &Path) -> String {
    let resolved = fs::canonicalize(path).unwrap_or_else(|_| {
        path.parent()
            .and_then(|p| fs::canonicalize(p).ok())
            .map(|p| p.join(path.file_name().unwrap_or_default()))
            .unwrap_or_else(|| path.to_path_buf())
    });
    let text = path_text(&resolved);
    if cfg!(windows) {
        text.to_ascii_lowercase()
    } else {
        text
    }
}

fn path_text(path: &Path) -> String {
    path.to_string_lossy().into_owned()
}

fn bad_argument(message: impl Into<String>) -> RpcError {
    RpcError::new("InvalidArgument", message)
}

fn mounts_path(catalog: &Path) -> PathBuf {
    let folder = catalog.parent().unwrap_or_else(|| Path::new(""));
    folder.join("Mods").join(catalog.file_stem().unwrap_or_default()).join("Mounts.json")
}

fn vehicle_field<'a>(project: &'a Value, key: &str) -> &'a str {
    project["vehicle"][key].as_str().unwrap_or_default().trim()
}

// Constraint: the ID names the files written under the output folder, so it must not carry a path.
fn vehicle_id(project: &Value) -> Result<&str, RpcError> {
    let id = vehicle_field(project, "id");
    if id.is_empty() || !id.chars().all(|c| c.is_ascii_alphanumeric() || c == '_') {
        return Err(bad_argument("The vehicle ID takes letters, digits and _ only"));
    }
    Ok(id)
}

// Constraint: a file name only, so the plugin cannot be written outside the output folder.
fn plugin_name(project: &Value) -> Result<&str, RpcError> {
    let name = vehicle_field(project, "plugin");
    let bare = !name.contains(['/', '\\', ':', '|']) && Path::new(name).file_stem().is_some();
    let kind = Path::new(name)
        .extension()
        .is_some_and(|e| e.eq_ignore_ascii_case("esp") || e.eq_ignore_ascii_case("esl"));
    if !bare || !kind {
        return Err(bad_argument("The plugin must be a file name ending in .esp or .esl"));
    }
    Ok(name)
}

fn warnings_of(report: &Value) -> Vec<Value> {
    report["warnings"].as_array().cloned().unwrap_or_default()
}

fn after(written: &[PathBuf], err: RpcError) -> RpcError {
    if written.is_empty() {
        return err;
    }
    let list: Vec<String> = written.iter().map(|p| path_text(p)).collect();
    RpcError::new(err.kind, format!("{}\nAlready written: {}", err.message, list.join(", ")))
}

impl NifTarget {
    fn vehicle_query(
        &self,
        args: &[Value],
        kind: &str,
        call: impl FnOnce(&radicle_ffi::nif::NifDoc, &str) -> radicle_ffi::error::Result<String>,
    ) -> Result<Value, RpcError> {
        let request = json_arg(args, 1, "request")?.to_string();
        let (_, _, doc) = self.open(string_arg(args, 0))?;
        call(&doc, &request).map(Value::String).map_err(|e| radicle_error(kind, e))
    }

    fn vehicle_find(&self, args: &[Value]) -> Result<Value, RpcError> {
        let nif = self.guard.validate_read_file(string_arg(args, 0))?;
        let request = json!({ "nif_path": path_text(&nif) }).to_string();
        require_radicle(&self.runtime)?
            .vehicle_open(&request)
            .map(Value::String)
            .map_err(|e| radicle_error("VehicleOpenFailed", e))
    }

    fn existing_text(&self, path: &Path) -> Result<String, RpcError> {
        if !path.exists() {
            return Ok(String::new());
        }
        let (_, bytes) = self.guard.read_input(&path_text(path))?;
        String::from_utf8(bytes)
            .map_err(|_| RpcError::new("VehicleFileInvalid", format!("{} is not UTF-8 text", path.display())))
    }

    fn vehicle_open(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (catalog, _) = self.guard.read_input(string_arg(args, 0))?;
        require_extension(&path_text(&catalog), "json")?;
        let request = json!({
            "catalog": self.existing_text(&catalog)?,
            "key": string_arg(args, 1),
            "mounts": self.existing_text(&mounts_path(&catalog))?,
        })
        .to_string();
        let mut reply = radicle_json(require_radicle(&self.runtime)?.vehicle_open(&request), "VehicleOpenFailed")?;
        reply["project"]["vehicle"]["catalog_path"] = json!(path_text(&catalog));
        Ok(Value::String(reply.to_string()))
    }

    /// The catalog and mount texts for `project` merged into the files already at `catalog`.
    fn vehicle_files(&self, project: &Value, catalog: &Path) -> Result<Value, RpcError> {
        let request = json!({
            "project": project,
            "catalog": self.existing_text(catalog)?,
            "mounts": self.existing_text(&mounts_path(catalog))?,
        })
        .to_string();
        radicle_json(require_radicle(&self.runtime)?.vehicle_save(&request), "VehicleSaveFailed")
    }

    fn lock_targets(&self, targets: &[PathBuf]) -> Result<TargetLocks, RpcError> {
        let scratch = self.guard.mesh_scratch_dir()?;
        fs::create_dir_all(&scratch)
            .map_err(|e| RpcError::new("WriteFailed", format!("Could not create {}: {e}", scratch.display())))?;
        let mut keys: Vec<(String, &PathBuf)> = targets.iter().map(|p| (lock_key(p), p)).collect();
        keys.sort_by(|a, b| a.0.cmp(&b.0));
        keys.dedup_by(|a, b| a.0 == b.0);
        let mut held = TargetLocks(Vec::new());
        for (key, target) in keys {
            let digest = crate::update_install::sha256_hex(key.as_bytes());
            let lock_path = scratch.join(format!("garden-vehicle-lock-{digest}.lock"));
            match fs::OpenOptions::new().write(true).create_new(true).open(&lock_path) {
                Ok(_) => held.0.push(lock_path),
                Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {
                    return Err(RpcError::new(
                        "Conflict",
                        format!("Another vehicle export is currently updating {}", target.display()),
                    ));
                }
                Err(e) => {
                    return Err(RpcError::new(
                        "WriteFailed",
                        format!("Could not lock {}: {e}", target.display()),
                    ));
                }
            }
        }
        Ok(held)
    }

    fn vehicle_save_entry(&self, args: &[Value]) -> Result<Value, RpcError> {
        let project = json_arg(args, 0, "project")?;
        let raw = vehicle_field(&project, "catalog_path");
        require_extension(raw, "json")?;
        let catalog = self.guard.prepare_output(raw, None, true)?;
        let _locks = self.lock_targets(&[catalog.clone(), mounts_path(&catalog)])?;
        let files = self.vehicle_files(&project, &catalog)?;
        let mut outputs = vec![(catalog.clone(), files["catalog"].as_str().unwrap_or_default())];
        if let Some(text) = files["mounts"].as_str() {
            outputs.push((self.guard.prepare_output(&path_text(&mounts_path(&catalog)), None, true)?, text));
        }
        let mut written = Vec::new();
        for (path, text) in outputs {
            self.guard.write_output(&path, text.as_bytes(), true).map_err(|e| after(&written, e))?;
            written.push(path);
        }
        Ok(Value::String(
            json!({ "written": written.iter().map(|p| path_text(p)).collect::<Vec<_>>(), "warnings": warnings_of(&files) })
                .to_string(),
        ))
    }

    fn staging_dir(&self) -> Result<Staging, RpcError> {
        static SERIAL: AtomicU64 = AtomicU64::new(0);
        let nanos = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or_default();
        let serial = SERIAL.fetch_add(1, Ordering::Relaxed);
        let dir = self
            .guard
            .mesh_scratch_dir()?
            .join(format!("garden-vehicle-{nanos}-{}-{serial}", std::process::id()));
        self.guard.check_write_guard(&dir, false)?;
        fs::create_dir_all(&dir)
            .map_err(|e| RpcError::new("WriteFailed", format!("Could not create {}: {e}", dir.display())))?;
        Ok(Staging(dir))
    }

    /// Writes the furniture record into a staged copy of `target` and returns its bytes and object id.
    fn vehicle_plugin(
        &self,
        project: &Value,
        model: &[u8],
        target: &Path,
        chairs: &Path,
        chair: &str,
    ) -> Result<(Vec<u8>, Value), RpcError> {
        let lib = require_radicle(&self.runtime)?;
        let staging = self.staging_dir()?;
        let staged_nif = staging.0.join("vehicle.nif");
        let staged_plugin = staging.0.join(target.file_name().unwrap_or_default());
        let io_err = |e: std::io::Error| RpcError::new("WriteFailed", format!("Could not stage the plugin: {e}"));
        fs::write(&staged_nif, model).map_err(io_err)?;
        if target.exists() {
            fs::copy(target, &staged_plugin).map_err(io_err)?;
        }
        let request = json!({
            "project": project,
            "nif": path_text(&staged_nif),
            "chairs": path_text(chairs),
            "chair": chair,
            "plugin": path_text(&staged_plugin),
        })
        .to_string();
        let reply = radicle_json(lib.vehicle_plugin(&request), "VehiclePluginFailed")?;
        let bytes = fs::read(&staged_plugin).map_err(io_err)?;
        Ok((bytes, reply["form_id"].clone()))
    }

    fn vehicle_export(&self, args: &[Value]) -> Result<Value, RpcError> {
        let project = json_arg(args, 1, "project")?;
        let id = vehicle_id(&project)?.to_string();
        let plugin = plugin_name(&project)?.to_string();
        let folder = string_arg(args, 2).trim();
        let chairs_raw = string_arg(args, 3).trim();
        let chair = string_arg(args, 4).trim();
        let overwrite = bool_arg(args, 5);
        let opened = project["vehicle"]["opened"].as_bool().unwrap_or(false)
            && !vehicle_field(&project, "catalog_path").is_empty();
        if chairs_raw.is_empty() != chair.is_empty() {
            return Err(bad_argument("Give both the chair plugin and the chair's EditorID, or neither"));
        }
        if !opened && chair.is_empty() {
            return Err(bad_argument("A new vehicle needs a single-seat chair to copy"));
        }
        if !opened && folder.is_empty() {
            return Err(bad_argument("Choose the output folder"));
        }

        let (source, _, doc) = self.open(string_arg(args, 0))?;
        let base = Path::new(folder);
        let catalog = if opened {
            PathBuf::from(vehicle_field(&project, "catalog_path"))
        } else {
            base.join("F4SE").join("Plugins").join("B21_Vehicles").join(format!("{id}.json"))
        };
        require_extension(&path_text(&catalog), "json")?;
        let nif_out = if opened {
            source.clone()
        } else {
            base.join("Meshes").join("VehicleMaker").join(format!("{id}.nif"))
        };
        let chairs = match chair {
            "" => None,
            _ => Some(self.guard.validate_read_path(chairs_raw)?),
        };
        let plugin_out = match &chairs {
            None => None,
            Some(_) if folder.is_empty() => return Err(bad_argument("Choose the output folder for the plugin")),
            Some(chairs) => {
                let out = base.join(&plugin);
                refuse_inputs(&out, &[chairs.as_path()])?;
                Some(out)
            }
        };
        if !opened {
            refuse_inputs(&nif_out, &[source.as_path()])?;
        }

        let mut targets = vec![nif_out.clone(), catalog.clone(), mounts_path(&catalog)];
        targets.extend(plugin_out.clone());
        let existing: Vec<String> = targets.iter().filter(|p| p.exists()).map(|p| path_text(p)).collect();
        if !overwrite && !existing.is_empty() {
            return Err(RpcError::new("OutputExists", existing.join("\n")));
        }
        for target in &targets {
            self.guard.prepare_output(&path_text(target), None, overwrite)?;
        }
        let _locks = self.lock_targets(&targets)?;

        let request = json!({ "project": project }).to_string();
        let (model, report) = doc.vehicle_export(&request).map_err(|e| radicle_error("VehicleExportFailed", e))?;
        let report = radicle_json(Ok(report), "VehicleExportFailed")?;
        let mut fitted = report["project"].clone();

        let staged_plugin = match (&plugin_out, &chairs) {
            (Some(out), Some(chairs)) => {
                self.guard.refuse_read_only_plugin(require_radicle(&self.runtime)?, out)?;
                let (bytes, form_id) = self.vehicle_plugin(&fitted, &model, out, chairs, chair)?;
                fitted["vehicle"]["form_id"] = form_id;
                Some((out.clone(), bytes))
            }
            _ => None,
        };
        let files = self.vehicle_files(&fitted, &catalog)?;

        let mut written = Vec::new();
        self.write_nif(&nif_out, &model, Some(&source), overwrite)?;
        written.push(nif_out.clone());
        if let Some((out, bytes)) = staged_plugin {
            self.guard.write_output(&out, &bytes, overwrite).map_err(|e| after(&written, e))?;
            written.push(out);
        }
        self.guard
            .write_output(&catalog, files["catalog"].as_str().unwrap_or_default().as_bytes(), overwrite)
            .map_err(|e| after(&written, e))?;
        written.push(catalog.clone());
        if let Some(text) = files["mounts"].as_str() {
            let mounts = mounts_path(&catalog);
            self.guard.write_output(&mounts, text.as_bytes(), overwrite).map_err(|e| after(&written, e))?;
            written.push(mounts);
        }

        let mut warnings = warnings_of(&report);
        warnings.extend(warnings_of(&files));
        Ok(Value::String(
            json!({
                "written": written.iter().map(|p| path_text(p)).collect::<Vec<_>>(),
                "warnings": warnings,
                "form_id": fitted["vehicle"]["form_id"],
                "catalog_path": path_text(&catalog),
                "nif": path_text(&nif_out),
                "project": fitted,
            })
            .to_string(),
        ))
    }

    fn vehicle_export_fbx(&self, args: &[Value]) -> Result<Value, RpcError> {
        let project = json_arg(args, 1, "project")?;
        let output = string_arg(args, 2).trim();
        require_extension(output, "fbx")?;
        let overwrite = bool_arg(args, 3);
        let (source, _, doc) = self.open(string_arg(args, 0))?;
        let out = self.guard.prepare_output(output, Some(&source), overwrite)?;
        refuse_inputs(&out, &[source.as_path()])?;
        let request = json!({ "project": project, "fbx": true }).to_string();
        let (fbx, report) = doc.vehicle_export(&request).map_err(|e| radicle_error("VehicleExportFailed", e))?;
        let report = radicle_json(Ok(report), "VehicleExportFailed")?;
        self.guard.write_output(&out, &fbx, overwrite)?;
        Ok(Value::String(
            json!({ "written": [path_text(&out)], "warnings": warnings_of(&report) }).to_string(),
        ))
    }

    fn vehicle_project_save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let output = string_arg(args, 0).trim();
        require_extension(output, "json")?;
        let project = json_arg(args, 1, "project")?;
        let overwrite = bool_arg(args, 2);
        let out = self.guard.prepare_output(output, None, overwrite)?;
        let text = serde_json::to_string_pretty(&project).map_err(|e| bad_argument(e.to_string()))?;
        self.guard.write_output(&out, text.as_bytes(), overwrite)?;
        Ok(Value::String(path_text(&out)))
    }

    fn vehicle_project_load(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw = string_arg(args, 0).trim();
        require_extension(raw, "json")?;
        let (path, bytes) = self.guard.read_input(raw)?;
        let project: Value = serde_json::from_slice(&bytes)
            .map_err(|e| RpcError::new("VehicleFileInvalid", format!("{} is not a project: {e}", path.display())))?;
        if !project["parts"].is_array() || !project["vehicle"].is_object() {
            return Err(RpcError::new(
                "VehicleFileInvalid",
                format!("{} is not a vehicle project", path.display()),
            ));
        }
        Ok(Value::String(project.to_string()))
    }

    pub(super) fn invoke_vehicle(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "VehicleCut" => self.vehicle_query(args, "VehicleCutFailed", |doc, request| doc.vehicle_cut(request)),
            "VehicleSelect" => {
                self.vehicle_query(args, "VehicleSelectFailed", |doc, request| doc.vehicle_select(request))
            }
            "VehicleFit" => self.vehicle_query(args, "VehicleFitFailed", |doc, request| doc.vehicle_fit(request)),
            "VehicleFind" => self.vehicle_find(args),
            "VehicleOpen" => self.vehicle_open(args),
            "VehicleSaveEntry" => self.vehicle_save_entry(args),
            "VehicleExport" => exists_as_text(self.vehicle_export(args)),
            "VehicleExportFbx" => exists_as_text(self.vehicle_export_fbx(args)),
            "VehicleProjectSave" => exists_as_text(self.vehicle_project_save(args)),
            "VehicleProjectLoad" => self.vehicle_project_load(args),
            _ => return None,
        })
    }
}

#[cfg(test)]
mod tests {
    use std::fs;

    use serde_json::json;

    use super::super::studio::tests::target_in;
    use crate::rpc::RpcTarget;

    // Regression: a vehicle write that takes its file names from the project must not leave the output folder.
    #[test]
    fn vehicle_writes_refuse_paths_in_names_and_existing_files() {
        let root = tempfile::tempdir().unwrap();
        let target = target_in(root.path());
        let nif = root.path().join("a.nif");
        fs::write(&nif, b"nif bytes").unwrap();
        let nif_arg = json!(nif.to_string_lossy());
        let folder = json!(root.path().to_string_lossy());

        for (id, plugin) in [("..\\a", "A.esp"), ("Car", "..\\A.esp"), ("Car", "Fallout4.esm")] {
            let project = json!({ "vehicle": { "id": id, "plugin": plugin }, "parts": [] });
            let args = [nif_arg.clone(), project, folder.clone(), folder.clone(), json!("Chair")];
            let err = target.invoke("VehicleExport", &args).unwrap_err();
            assert_eq!(err.kind, "InvalidArgument", "{id} {plugin}");
        }

        let file = root.path().join("v.json");
        fs::write(&file, b"kept").unwrap();
        let file_arg = json!(file.to_string_lossy());
        let project = json!({ "vehicle": {}, "parts": [] });
        let reply = target.invoke("VehicleProjectSave", &[file_arg.clone(), project.clone()]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("EXISTS: "), "{reply}");
        assert_eq!(fs::read(&file).unwrap(), b"kept");

        target.invoke("VehicleProjectSave", &[file_arg.clone(), project, json!(true)]).unwrap();
        let loaded = target.invoke("VehicleProjectLoad", &[file_arg]).unwrap();
        assert!(loaded.as_str().unwrap().contains("\"parts\":[]"), "{loaded}");
    }
}
