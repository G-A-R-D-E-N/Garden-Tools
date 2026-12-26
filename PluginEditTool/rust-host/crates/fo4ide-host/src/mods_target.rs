use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Child, Command};
use std::sync::{Arc, Mutex, RwLock};
use std::time::{Duration, SystemTime};

use serde_json::{json, Value};

use crate::output_policy::OutputPolicy;
use crate::plugin_save_guard::{refuse_official_plugin, refuse_running_game_write};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::tool_util::{int_arg, is_plain_file_name, radicle_err, string_list_arg};
use crate::{seven_zip, update_zip};
use crate::write_guard::is_path_writable_under;

struct CkRun {
    child: Child,
    job: String,
    started: SystemTime,
    outputs: Vec<PathBuf>,
    warnings: Vec<String>,
}

struct FomodSession {
    instance: PathBuf,
    folder: PathBuf,
    _unpacked: Option<tempfile::TempDir>,
}

pub struct ModsTarget {
    fomod: Mutex<Option<FomodSession>>,
    policy: OutputPolicy,
    changes: Mutex<()>,
    ck: Mutex<Option<CkRun>>,
}

impl ModsTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            policy: OutputPolicy::new(runtime, settings),
            changes: Mutex::new(()),
            ck: Mutex::new(None),
            fomod: Mutex::new(None),
        }
    }

    fn run(&self, op: &str, request: Value) -> Result<Value, RpcError> {
        let text = self
            .policy
            .require_radicle()?
            .mods_run(op, &request.to_string())
            .map_err(|e| radicle_err("ModsFailed", e))?;
        serde_json::from_str(&text).map_err(|e| RpcError::new("ModsFailed", format!("Radicle returned invalid JSON: {e}")))
    }

    fn setting(&self, pick: impl Fn(&Settings) -> &String) -> String {
        let cfg = self.policy.settings.read().expect("settings lock poisoned");
        pick(&cfg).trim().to_string()
    }

    /// The instance folder must sit in a configured root or in the configured mod manager instance.
    fn instance_dir(&self, args: &[Value]) -> Result<PathBuf, RpcError> {
        let dir = required(args, 0, "instanceDir")?;
        let mut roots = self.policy.allowed_roots();
        let configured = self.setting(|s| &s.mo2_instance_path);
        if !configured.is_empty() {
            roots.push(PathBuf::from(configured));
        }
        let dir = PathBuf::from(dir);
        if roots.iter().any(|root| is_path_writable_under(&dir, root)) {
            return Ok(dir);
        }
        Err(RpcError::new(
            "OutputDirNotAllowed",
            "Set Output folder or MO2 instance in Settings to a folder that holds this instance",
        ))
    }

    fn state(&self, dir: &Path, profile: &str) -> Result<Value, RpcError> {
        self.run("read_instance", json!({ "instanceDir": path_text(dir), "profile": profile }))
    }

    /// Refuses a game folder outside the configured roots, and any change while the game is running.
    fn guard_game(&self, dir: &Path) -> Result<(), RpcError> {
        let data = PathBuf::from(text_field(&self.state(dir, "")?, "dataDir"));
        self.policy.ensure_inside_roots(&data)?;
        refuse_running_game_write(&data.join("fo4ide-deploy"), std::slice::from_ref(&data), false).map(|_| ())
    }

    fn instance_op(&self, op: &str, args: &[Value], fields: &[(&str, Value)]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let mut request = json!({ "instanceDir": path_text(&dir) });
        for (key, value) in fields {
            request[*key] = value.clone();
        }
        let _changes = self.changes.lock().expect("mods lock poisoned");
        self.run(op, request)
    }

    fn create_instance(&self, args: &[Value]) -> Result<Value, RpcError> {
        let game = string_arg(args, 1).trim();
        let game = if game.is_empty() { self.setting(|s| &s.fallout4_path) } else { game.to_string() };
        if game.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Give the game folder or set it in Settings"));
        }
        self.instance_op("create_instance", args, &[("gamePath", json!(game))])
    }

    fn install(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let source = PathBuf::from(required(args, 1, "source")?);
        let name = required(args, 2, "name")?;
        let _changes = self.changes.lock().expect("mods lock poisoned");

        let (folder, unpacked) = source_folder(&source, &dir)?;
        let result = self.run(
            "install",
            json!({
                "instanceDir": path_text(&dir),
                "source": path_text(&folder),
                "name": name,
                "subfolder": string_arg(args, 3),
                "replace": bool_arg(args, 4),
                "ignoreFomod": bool_arg(args, 5),
            }),
        );
        drop(unpacked);
        result
    }

    fn fomod_open(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let source = PathBuf::from(required(args, 2, "source")?);
        let mut session = self.fomod.lock().expect("fomod lock poisoned");
        *session = None;
        let (folder, unpacked) = source_folder(&source, &dir)?;
        let plan = self.run(
            "fomod_plan",
            json!({ "instanceDir": path_text(&dir), "profile": string_arg(args, 1), "source": path_text(&folder) }),
        )?;
        *session = Some(FomodSession { instance: dir, folder, _unpacked: unpacked });
        Ok(plan)
    }

    fn fomod_plan(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let session = self.fomod.lock().expect("fomod lock poisoned");
        let open = fomod_session(&session, &dir)?;
        self.run(
            "fomod_plan",
            json!({
                "instanceDir": path_text(&dir),
                "profile": string_arg(args, 1),
                "source": path_text(&open.folder),
                "choices": args.get(2).cloned().unwrap_or_else(|| json!([])),
            }),
        )
    }

    fn fomod_install(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let name = required(args, 2, "name")?;
        let _changes = self.changes.lock().expect("mods lock poisoned");
        let mut session = self.fomod.lock().expect("fomod lock poisoned");
        let open = fomod_session(&session, &dir)?;
        let installed = self.run(
            "fomod_install",
            json!({
                "instanceDir": path_text(&dir),
                "profile": string_arg(args, 1),
                "source": path_text(&open.folder),
                "name": name,
                "replace": bool_arg(args, 3),
                "choices": args.get(4).cloned().unwrap_or_else(|| json!([])),
            }),
        )?;
        *session = None;
        Ok(installed)
    }

    fn deploy(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let _changes = self.changes.lock().expect("mods lock poisoned");
        self.guard_game(&dir)?;
        self.run(
            "deploy",
            json!({ "instanceDir": path_text(&dir), "profile": string_arg(args, 1), "copyOnly": bool_arg(args, 2) }),
        )
    }

    fn undeploy(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let _changes = self.changes.lock().expect("mods lock poisoned");
        self.guard_game(&dir)?;
        self.run("undeploy", json!({ "instanceDir": path_text(&dir) }))
    }

    fn launch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let data = {
            let _changes = self.changes.lock().expect("mods lock poisoned");
            PathBuf::from(text_field(&self.state(&dir, "")?, "dataDir"))
        };
        self.policy.ensure_inside_roots(&data)?;
        let plan = self.run("launch_plan", json!({ "instanceDir": path_text(&dir) }))?;
        Command::new(text_field(&plan, "executable"))
            .current_dir(text_field(&plan, "workingDir"))
            .spawn()
            .map_err(|e| RpcError::new("LaunchFailed", e.to_string()))?;
        Ok(plan)
    }

    /// Starts the game inside a usvfs mapping; the game folder is not written.
    fn launch_vfs(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let _changes = self.changes.lock().expect("mods lock poisoned");
        self.guard_game(&dir)?;
        self.run(
            "vfs_launch",
            json!({
                "instanceDir": path_text(&dir),
                "profile": string_arg(args, 1),
                "usvfsDir": path_text(&usvfs_dir()?),
            }),
        )
    }

    fn mod_root(&self, dir: &Path, name: &str) -> Result<PathBuf, RpcError> {
        if !is_plain_file_name(name) {
            return Err(RpcError::new("InvalidArguments", "mod must be an installed mod name"));
        }
        Ok(PathBuf::from(text_field(&self.state(dir, "")?, "modsDir")).join(name))
    }

    fn scan_mass_pack(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let mods_dir = {
            let _changes = self.changes.lock().expect("mods lock poisoned");
            text_field(&self.state(&dir, "")?, "modsDir")
        };
        self.run("scan_mass_pack", json!({ "modsDir": mods_dir }))
    }

    /// Moves packed loose files into the instance's loose-backup folder; nothing is deleted.
    fn set_aside(&self, args: &[Value]) -> Result<Value, RpcError> {
        let dir = self.instance_dir(args)?;
        let name = required(args, 1, "mod")?;
        let files = string_list_arg(args, 2, "files")?;
        let _changes = self.changes.lock().expect("mods lock poisoned");
        if !self.state(&dir, "")?["deployedProfile"].is_null() {
            return Err(RpcError::new("ModsDeployed", "Undeploy before moving installed mod files"));
        }
        let root = self.mod_root(&dir, &name)?;
        self.run(
            "set_aside",
            json!({
                "modRoot": path_text(&root),
                "files": files,
                "destination": path_text(&dir.join("loose-backup").join(&name)),
            }),
        )
    }

    fn write_archlist(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = required(args, 0, "sourceDir")?;
        let output = self.policy.resolve_output_file(string_arg(args, 1))?;
        self.run("write_archlist", json!({ "sourceDir": source, "output": path_text(&output) }))
    }

    fn ck_start(&self, args: &[Value]) -> Result<Value, RpcError> {
        let job = required(args, 0, "job")?;
        let plugin = required(args, 1, "plugin")?;
        let output_dir = string_arg(args, 2).trim();
        if !output_dir.is_empty() {
            self.policy.ensure_inside_roots(Path::new(output_dir))?;
        }
        let game = self.setting(|s| &s.fallout4_path);
        if game.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Set the game folder in Settings first"));
        }
        let mut current = self.ck.lock().expect("ck lock poisoned");
        if let Some(run) = current.as_mut() {
            if matches!(run.child.try_wait(), Ok(None)) {
                return Err(RpcError::new("CkBusy", "A Creation Kit job is already running"));
            }
        }
        let data = Path::new(&game).join("Data");
        refuse_running_game_write(&data.join(&plugin), std::slice::from_ref(&data), false)?;
        let (plan, backup) = {
            let _changes = self.changes.lock().expect("mods lock poisoned");
            let plan = self.run(
                "ck_plan",
                json!({ "gamePath": game, "job": job, "plugin": plugin, "outputDir": output_dir }),
            )?;
            let backup = self.run(
                "ck_backup",
                json!({ "gamePath": game, "job": job, "plugin": plugin, "outputDir": output_dir }),
            )?;
            (plan, backup)
        };
        let mut warnings = strings(&plan["warnings"]);
        warnings.push(format!(
            "{} files the job may change were copied to {}",
            backup["files"].as_u64().unwrap_or_default(),
            text_field(&backup, "folder")
        ));
        let started = SystemTime::now();
        let child = Command::new(text_field(&plan, "executable"))
            .args(strings(&plan["args"]))
            .current_dir(text_field(&plan, "workingDir"))
            .spawn()
            .map_err(|e| RpcError::new("LaunchFailed", e.to_string()))?;
        *current = Some(CkRun {
            child,
            job,
            started,
            outputs: strings(&plan["expectedOutputs"]).into_iter().map(PathBuf::from).collect(),
            warnings: warnings.clone(),
        });
        Ok(json!({ "running": true, "warnings": warnings }))
    }

    fn ck_restore(&self) -> Result<Value, RpcError> {
        let game = self.setting(|s| &s.fallout4_path);
        if game.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Set the game folder in Settings first"));
        }
        let mut current = self.ck.lock().expect("ck lock poisoned");
        if let Some(run) = current.as_mut() {
            if matches!(run.child.try_wait(), Ok(None)) {
                return Err(RpcError::new("CkBusy", "A Creation Kit job is still running"));
            }
        }
        let data = Path::new(&game).join("Data");
        let lib = self.policy.require_radicle()?;
        if let Ok(entries) = fs::read_dir(Path::new(&game).join("fo4ide-ck-backups")) {
            let mut best: Option<(i64, String, PathBuf)> = None;
            for entry in entries.flatten() {
                let path = entry.path();
                if !path.is_dir() || !path.join("backup.json").is_file() {
                    continue;
                }
                let name = entry.file_name().to_string_lossy().into_owned();
                let mut stamp: i64 = 0;
                for ch in name.bytes() {
                    if !ch.is_ascii_digit() || stamp > 100_000_000_000_000_000 {
                        break;
                    }
                    stamp = stamp * 10 + i64::from(ch - b'0');
                }
                let take = match &best {
                    None => true,
                    Some((best_stamp, best_name, _)) => {
                        stamp > *best_stamp || (stamp == *best_stamp && name > *best_name)
                    }
                };
                if take {
                    best = Some((stamp, name, path));
                }
            }
            if let Some((_, _, folder)) = best {
                if let Ok(text) = fs::read_to_string(folder.join("backup.json")) {
                    let record: Value = serde_json::from_str(&text)
                        .map_err(|e| RpcError::new("CkRestoreFailed", e.to_string()))?;
                    if let Some(plugin) = record.get("plugin").and_then(Value::as_str).filter(|s| !s.is_empty()) {
                        refuse_official_plugin(lib, plugin, "OfficialPluginReadOnly")?;
                    }
                    if let Some(files) = record.get("files").and_then(Value::as_array) {
                        for file in files {
                            if file.get("root").and_then(Value::as_str) != Some("data") {
                                continue;
                            }
                            let Some(rel) = file.get("path").and_then(Value::as_str) else {
                                continue;
                            };
                            let lower = rel.to_ascii_lowercase();
                            if lower.ends_with(".esm") || lower.ends_with(".esp") || lower.ends_with(".esl") {
                                let name = Path::new(rel).file_name().and_then(|n| n.to_str()).unwrap_or(rel);
                                refuse_official_plugin(lib, name, "OfficialPluginReadOnly")?;
                            }
                        }
                    }
                }
            }
        }
        refuse_running_game_write(&data.join("Fallout4.esm"), std::slice::from_ref(&data), false)?;
        self.run("ck_restore", json!({ "gamePath": game }))
    }

    fn ck_merge(&self, args: &[Value]) -> Result<Value, RpcError> {
        let kind = required(args, 0, "kind")?;
        let plugin = required(args, 1, "plugin")?;
        let game = self.setting(|s| &s.fallout4_path);
        if game.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Set the game folder in Settings first"));
        }
        if !is_plain_file_name(&plugin) {
            return Err(RpcError::new("InvalidArguments", "name a plugin file without a path"));
        }
        let mut current = self.ck.lock().expect("ck lock poisoned");
        if let Some(run) = current.as_mut() {
            if matches!(run.child.try_wait(), Ok(None)) {
                return Err(RpcError::new("CkBusy", "A Creation Kit job is still running"));
            }
        }
        let data = Path::new(&game).join("Data");
        let lib = self.policy.require_radicle()?;
        refuse_official_plugin(lib, &plugin, "OfficialPluginReadOnly")?;
        refuse_running_game_write(&data.join(&plugin), std::slice::from_ref(&data), false)?;
        self.run("ck_merge", json!({ "gamePath": game, "kind": kind, "plugin": plugin }))
    }

    fn ck_status(&self) -> Result<Value, RpcError> {
        let mut current = self.ck.lock().expect("ck lock poisoned");
        let Some(run) = current.as_mut() else {
            return Ok(json!({ "job": null, "running": false }));
        };
        let exit = run.child.try_wait().map_err(|e| RpcError::new("CkStatusFailed", e.to_string()))?;
        let outputs: Vec<Value> = run
            .outputs
            .iter()
            .map(|path| json!({ "path": path_text(path), "written": written_since(path, run.started) }))
            .collect();
        Ok(json!({
            "job": run.job,
            "running": exit.is_none(),
            "exitCode": exit.and_then(|status| status.code()),
            "outputs": outputs,
            "warnings": run.warnings,
        }))
    }

    fn ck_cancel(&self) -> Result<Value, RpcError> {
        if let Some(run) = self.ck.lock().expect("ck lock poisoned").as_mut() {
            if matches!(run.child.try_wait(), Ok(None)) {
                run.child.kill().map_err(|e| RpcError::new("CkCancelFailed", e.to_string()))?;
                let _ = run.child.wait();
            }
        }
        self.ck_status()
    }
}

impl RpcTarget for ModsTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let text = |index: usize| json!(string_arg(args, index));
        match method {
            "CreateInstance" => self.create_instance(args),
            "ReadInstance" => {
                let dir = self.instance_dir(args)?;
                let _changes = self.changes.lock().expect("mods lock poisoned");
                self.state(&dir, string_arg(args, 1))
            }
            "SelectProfile" => self.instance_op("select_profile", args, &[("profile", text(1))]),
            "CreateProfile" => {
                self.instance_op("create_profile", args, &[("profile", text(1)), ("copyFrom", text(2))])
            }
            "DeleteProfile" => self.instance_op("delete_profile", args, &[("profile", text(1))]),
            "InstallMod" => self.install(args),
            "FomodOpen" => self.fomod_open(args),
            "FomodPlan" => self.fomod_plan(args),
            "FomodInstall" => self.fomod_install(args),
            "FomodClose" => {
                *self.fomod.lock().expect("fomod lock poisoned") = None;
                Ok(json!({}))
            }
            "RemoveMod" => {
                let dir = self.instance_dir(args)?;
                let _changes = self.changes.lock().expect("mods lock poisoned");
                let mods_dir = PathBuf::from(text_field(&self.state(&dir, "")?, "modsDir"));
                self.policy.ensure_inside_roots(&mods_dir)?;
                self.run("remove_mod", json!({ "instanceDir": path_text(&dir), "name": text(1) }))
            }
            "SetModEnabled" => self.instance_op(
                "set_mod_enabled",
                args,
                &[("profile", text(1)), ("name", text(2)), ("enabled", json!(bool_arg(args, 3)))],
            ),
            "MoveMod" => self.instance_op(
                "move_mod",
                args,
                &[("profile", text(1)), ("name", text(2)), ("offset", json!(int_arg(args, 3, 0)))],
            ),
            "SetPluginEnabled" => self.instance_op(
                "set_plugin_enabled",
                args,
                &[("profile", text(1)), ("name", text(2)), ("enabled", json!(bool_arg(args, 3)))],
            ),
            "MovePlugin" => self.instance_op(
                "move_plugin",
                args,
                &[("profile", text(1)), ("name", text(2)), ("offset", json!(int_arg(args, 3, 0)))],
            ),
            "Deploy" => self.deploy(args),
            "Undeploy" => self.undeploy(args),
            "Launch" => self.launch(args),
            "LaunchVfs" => self.launch_vfs(args),
            "VfsStatus" => self.run("vfs_status", json!({})),
            "ScanMassPack" => self.scan_mass_pack(args),
            "SetAside" => self.set_aside(args),
            "WriteArchlist" => self.write_archlist(args),
            "CkStart" => self.ck_start(args),
            "CkStatus" => self.ck_status(),
            "CkCancel" => self.ck_cancel(),
            "CkRestore" => self.ck_restore(),
            "CkMerge" => self.ck_merge(args),
            _ => Err(RpcError::unknown_method("mods", method)),
        }
    }
}

fn required(args: &[Value], index: usize, name: &str) -> Result<String, RpcError> {
    let value = string_arg(args, index).trim();
    if value.is_empty() {
        return Err(RpcError::new("InvalidArguments", format!("{name} is required")));
    }
    Ok(value.to_string())
}

/// Zip uses the built-in reader; 7-Zip takes 7z, rar and any zip the reader refuses, zip64 included.
fn unpack(source: &Path, extension: &str, downloads: &Path) -> Result<tempfile::TempDir, RpcError> {
    let staging = || {
        tempfile::Builder::new()
            .prefix(".extract-")
            .tempdir_in(downloads)
            .map_err(|e| RpcError::new("ModsFailed", format!("cannot create an extraction folder: {e}")))
    };
    let mut refusal = None;
    const MAX_IN_MEMORY_ZIP_BYTES: u64 = 256 * 1024 * 1024;
    if extension == "zip" {
        let size = fs::metadata(source).map(|m| m.len()).unwrap_or(u64::MAX);
        if size <= MAX_IN_MEMORY_ZIP_BYTES {
            let target = staging()?;
            let bytes = fs::read(source)
                .map_err(|e| RpcError::new("SourceReadFailed", format!("{}: {e}", source.display())))?;
            match update_zip::extract(&bytes, target.path()) {
                Ok(()) => return Ok(target),
                Err(error) => refusal = Some(error),
            }
        } else {
            refusal = Some("ZIP archive is larger than 256 MiB".to_string());
        }
    }
    let Some(exe) = seven_zip::find() else {
        let reason = refusal.unwrap_or_else(|| format!("{extension} archives need 7-Zip"));
        return Err(RpcError::new(
            "ArchiveUnreadable",
            format!("{reason}; install 7-Zip or set FO4IDE_7ZIP to 7z.exe"),
        ));
    };
    let target = staging()?;
    seven_zip::extract(&exe, source, target.path()).map_err(|e| RpcError::new("ArchiveUnreadable", e))?;
    Ok(target)
}

/// The usvfs binaries packaging puts beside the host; FO4IDE_USVFS_DIR overrides it for development.
/// The folder to install from, unpacking an archive into the instance's downloads for as long as the result lives.
fn source_folder(source: &Path, instance: &Path) -> Result<(PathBuf, Option<tempfile::TempDir>), RpcError> {
    let extension = source.extension().and_then(|e| e.to_str()).unwrap_or("").to_ascii_lowercase();
    if source.is_dir() {
        Ok((source.to_path_buf(), None))
    } else if matches!(extension.as_str(), "zip" | "7z" | "rar") {
        let downloads = instance.join("downloads");
        fs::create_dir_all(&downloads)
            .map_err(|e| RpcError::new("ModsFailed", format!("cannot create the downloads folder: {e}")))?;
        let staging = unpack(source, &extension, &downloads)?;
        Ok((staging.path().to_path_buf(), Some(staging)))
    } else {
        Err(RpcError::new("InvalidArguments", "Install from a folder or a .zip, .7z or .rar file"))
    }
}

fn fomod_session<'a>(session: &'a Option<FomodSession>, instance: &Path) -> Result<&'a FomodSession, RpcError> {
    session
        .as_ref()
        .filter(|open| open.instance == instance)
        .ok_or_else(|| RpcError::new("FomodClosed", "Open the FOMOD installer again"))
}

fn usvfs_dir() -> Result<PathBuf, RpcError> {
    if let Some(dir) = std::env::var_os("FO4IDE_USVFS_DIR").filter(|dir| !dir.is_empty()) {
        return Ok(PathBuf::from(dir));
    }
    let host = std::env::current_exe().map_err(|e| RpcError::new("VfsUnavailable", e.to_string()))?;
    Ok(host.parent().map(Path::to_path_buf).unwrap_or_default().join("tools").join("usvfs"))
}

fn path_text(path: &Path) -> String {
    path.to_string_lossy().into_owned()
}

fn text_field(value: &Value, key: &str) -> String {
    value[key].as_str().unwrap_or_default().to_string()
}

fn strings(value: &Value) -> Vec<String> {
    value
        .as_array()
        .map(|items| items.iter().filter_map(Value::as_str).map(str::to_owned).collect())
        .unwrap_or_default()
}

/// A file counts when rewritten after the job began; a folder when any file in it was.
fn written_since(path: &Path, started: SystemTime) -> bool {
    // Constraint: file times are coarser than the system clock on some volumes.
    let floor = started.checked_sub(Duration::from_secs(2)).unwrap_or(started);
    let newer = |p: &Path| fs::metadata(p).and_then(|m| m.modified()).is_ok_and(|time| time >= floor);
    if path.is_dir() {
        fs::read_dir(path).is_ok_and(|entries| {
            entries.flatten().any(|e| match e.file_type() {
                Ok(kind) if kind.is_dir() => written_since(&e.path(), started),
                _ => e.path().is_file() && newer(&e.path()),
            })
        })
    } else {
        path.is_file() && newer(path)
    }
}

#[cfg(test)]
#[path = "mods_target_tests.rs"]
mod tests;
