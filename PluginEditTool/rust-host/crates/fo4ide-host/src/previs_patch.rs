use std::path::{Path, PathBuf};

use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use super::PrevisTarget;
use crate::cell_edit_target::patch_file_name;
use crate::cell_session::form_key_value;
use crate::cell_target::CellTarget;
use crate::output_policy::OutputPolicy;
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::workspace_session::normalize_session_key;

type CellEdit = fn(&mut PluginHandle, &EnvHandle, &FormKeyData, &str) -> Result<String, RadicleError>;

/// id, title, detail, status
const WORKFLOW: [(&str, &str, &str, &str); 11] = [
    ("scan", "Scan", "Find broken or stale cells in the saved load order.", "done"),
    ("pick", "Pick cells", "Choose rows from broken/outdated tables.", "done"),
    ("disable", "Disable stale previs", "Clear PCMB/VISI/XCRI on superseded exterior cells (native backend).", "done"),
    ("plan", "Plan precombine", "Native PrecombinePlan for interior and exterior STAT groups (minInstances default 2).", "done"),
    (
        "bake",
        "Bake _OC.NIF",
        "Bake Shared extra from plan placements (resize compact/table 1-combined blocks when slot counts differ); the mesh drawn is still the template's, since Shared geometry lives in the CSG.",
        "partial",
    ),
    (
        "generate",
        "Generate previs",
        "GenerateCellPrevis: plan by material, write the patch's own <plugin> - Geometry.csg (the _OC template may be omitted: the cell's own comes from Data), bake one _OC per planned model that addresses it, write <cell8>_Physics.NIF, pair XCRI, stamp PCMB/VISI, CELL override, then merge the patch's <plugin>.cdx row copied from the first loaded index that has it, the winning plugin's first (save to persist). Writes the cell's own Vis\\<patch>\\<cell8>.uvd tome from that geometry, patches it into <Data>\\Vis\\<patch>\\<cell8>.uvd under the existing name's casing, after the native validator accepts it, and a failed run puts every written file back; copy_vanilla_tome=true opts into copying a shipped cluster tome instead and reports a warning.",
        "partial",
    ),
    (
        "containers-owned",
        "Geometry and tome",
        "Emits the combined geometry stream <plugin> - Geometry.csg beside the patch and the per-cell <cell8>_Physics.NIF. and the cell's own cluster tome at Vis\\<patch>\\<cell8>.uvd built from that geometry.",
        "manual",
    ),
    ("verify", "Verify scan", "Re-scan after saving patch plugin and assets on disk.", "done"),
    ("stamp", "Stamp patch CELL", "PCMB, VISI, XCRI (+ RVIS on exteriors).", "done"),
    ("containers", "CDX / CSG / UVD", "WritePrevisContainer / write_previs_container round-trip rewrite (native writers).", "done"),
    ("save", "Save + archive", "save_plugin then pack Main/Vis BA2.", "done"),
];

const IMPACT_NOTES: [&str; 2] = [
    "loses: an existing previs rule already flags the cell with this plugin's edits included.",
    "may: not proven; unsaved edits carry no date stamp, so the stamp rules cannot see them. Cluster neighbours share one tome with the edited cell; the engine effect is UNVERIFIED.",
];

const CLEANUP_NOTES: [&str; 4] = [
    "Duplicates share base, cell, position (whole units) and rotation (0.01 rad); only the plugin's own references are listed, and a reference with a script, enable parent, link or EditorID is kept.",
    "Identical overrides match their previous version byte for byte.",
    "Deleted references are counted only; this tool does not undelete them.",
    "Nothing is written to disk: apply stages one cell edit, and save_plugin backs the old file up before it overwrites it.",
];

fn trimmed(args: &[Value], index: usize) -> &str {
    string_arg(args, index).trim()
}

fn present(args: &[Value], index: usize) -> Option<&Value> {
    args.get(index).filter(|value| !value.is_null())
}

fn flag(args: &[Value], index: usize, default: bool) -> bool {
    args.get(index).and_then(Value::as_bool).unwrap_or(default)
}

fn text(path: &Path) -> String {
    path.to_string_lossy().into_owned()
}

fn texts(paths: &[PathBuf]) -> Vec<String> {
    paths.iter().map(|path| text(path)).collect()
}

fn previs_error(fallback: &str, err: &RadicleError) -> RpcError {
    if let RadicleError::Api { detail, .. } = err {
        if let Some((code, message)) = detail.split_once(": ") {
            if code.starts_with(|c: char| c.is_ascii_uppercase()) && code.chars().all(|c| c.is_ascii_alphanumeric()) {
                return RpcError::new(code, message);
            }
        }
    }
    RpcError::new(fallback, err.to_string())
}

fn parse_reply(reply: Result<String, RadicleError>, fallback: &str) -> Result<Value, RpcError> {
    let reply = reply.map_err(|e| previs_error(fallback, &e))?;
    serde_json::from_str(&reply).map_err(|e| RpcError::new("PrevisReplyInvalid", e.to_string()))
}

fn message_reply(mut reply: Value) -> Value {
    match reply.get_mut("message") {
        Some(message) => message.take(),
        None => reply,
    }
}

// `complete` also goes false on a partial result whose files are already written.
fn generate_wrote(reply: &Value) -> bool {
    reply["ok"] == true
}

fn stamp_value(value: Option<&Value>) -> Option<u16> {
    match value? {
        Value::String(raw) => {
            let raw = raw.trim();
            match raw.strip_prefix("0x").or_else(|| raw.strip_prefix("0X")) {
                Some(hex) => u16::from_str_radix(hex, 16).ok(),
                None => raw.parse().ok(),
            }
        }
        number => number.as_u64().and_then(|n| u16::try_from(n).ok()),
    }
}

impl PrevisTarget {
    pub(super) fn patch(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "PatchWorkflow" => Ok(WORKFLOW
                .iter()
                .map(|(id, title, detail, status)| json!({ "id": id, "title": title, "detail": detail, "status": status }))
                .collect()),
            "ResolveOcTemplate" => self.resolve_oc_template(args),
            "PatchPlan" => self.plan(args),
            "Impact" => self.impact(args),
            "CellCleanup" => self.cell_cleanup(args),
            "Generate" => self.generate(args),
            "PatchStamp" => self.stamp(args),
            "PatchDisable" => self.disable(args),
            "PatchBake" => self.bake(args),
            "PatchWriteContainer" => self.write_container(args),
            "PatchSave" => self.files.invoke("SavePlugin", &args[..args.len().min(1)]),
            _ => Err(RpcError::unknown_method("previs", method)),
        }
    }

    fn data_dir(&self) -> Result<PathBuf, RpcError> {
        self.files.active_game_data_dir().ok_or_else(|| {
            RpcError::new("PrevisDataDir", "no Data folder is configured; set one in Settings")
        })
    }

    fn previs_output(&self) -> Option<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned");
        let folder = cfg.previs_output_folder.trim();
        (!folder.is_empty()).then(|| PathBuf::from(folder))
    }

    /// Runs `read` on the load order with unsaved edits in place.
    fn with_env<T>(
        &self,
        plugin: &str,
        read: impl FnOnce(&RadicleLibrary, &EnvHandle) -> Result<T, RpcError>,
    ) -> Result<T, RpcError> {
        let lib = self.files.require_library()?;
        // Constraint: env_state is locked before sessions, never after.
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let saved = guard
            .env
            .as_ref()
            .ok_or_else(|| RpcError::new("NoEnvironment", "Load a plugin list first"))?;
        let merged = self.files.session_load_order(lib, &guard, patch_file_name(plugin), false)?;
        read(lib, merged.as_ref().unwrap_or(saved))
    }

    /// `apply` edits the plugin's session with undo; otherwise `edit` runs on a discarded copy.
    fn on_patch(
        &self,
        path: &Path,
        kind: &str,
        apply: bool,
        edit: impl FnOnce(&mut PluginHandle, &EnvHandle) -> Result<(Value, bool), RpcError>,
    ) -> Result<Value, RpcError> {
        // Constraint: the preflight reads env_state, so it runs before `with_env` locks it.
        if apply {
            self.files.preflight_plugin_edit_in(&self.files.game_data_dirs(), path, kind)?;
        }
        self.with_env(&text(path), |lib, env| {
            let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            if apply {
                // ponytail: the sessions lock is held for the whole call; edit a copy and swap if it stalls the UI.
                return self
                    .files
                    .ensure_session_open(&mut sessions, path)?
                    .run_transactional_rpc(lib, |plugin| edit(plugin, env));
            }
            let mut copy = match sessions.get(&normalize_session_key(path)).filter(|s| !s.is_stale()) {
                Some(session) => session.snapshot_plugin(lib)?,
                None => lib
                    .read_plugin(path)
                    .map_err(|e| RpcError::new("OpenPluginFailed", e.to_string()))?,
            };
            drop(sessions);
            edit(&mut copy, env).map(|(reply, _)| reply)
        })
    }

    fn guard_output(&self, raw: &str) -> Result<PathBuf, RpcError> {
        let policy = OutputPolicy::new(self.runtime.clone(), self.settings.clone());
        let path = policy.resolve_output_file(raw)?;
        policy.check_write_guard(&path, false)?;
        Ok(path)
    }

    /// Every place a generate run writes, checked before it starts.
    fn guard_generate(&self, patch: &Path, root: &Path, data: Option<&Path>) -> Result<(), RpcError> {
        let policy = OutputPolicy::new(self.runtime.clone(), self.settings.clone());
        let patch_dir = patch.parent().unwrap_or(patch);
        let name = patch.file_name().unwrap_or_default();
        let stem = patch.file_stem().unwrap_or_default().to_string_lossy();
        let mut targets = vec![
            patch_dir.join(format!("{stem}.cdx")),
            patch_dir.join(format!("{stem} - Generated tomes.json")),
            root.join(format!("{stem} - Geometry.csg")),
            root.join("Meshes").join("PreCombined").join(name),
            root.join("Vis").join(name),
        ];
        targets.extend(data.map(|dir| dir.join("Vis").join(name)));
        for target in &targets {
            policy.ensure_inside_roots(target)?;
            policy.check_write_guard(target, false)?;
        }
        Ok(())
    }

    fn generate(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (patch, cell) = (trimmed(args, 0), trimmed(args, 1));
        if patch.is_empty() || cell.is_empty() {
            return Err(RpcError::new("PrevisGenerateArgs", "generate requires patch_plugin and cell"));
        }
        let path = self.files.resolve_plugin_path(patch)?;
        let apply = flag(args, 5, true);
        let data_dir = self.data_dir()?;
        let output_root = self.previs_output();
        let into_data = flag(args, 8, output_root.is_none());
        if apply {
            let root = output_root.as_deref().unwrap_or(&data_dir);
            self.guard_generate(&path, root, into_data.then_some(data_dir.as_path()))?;
        }
        let asset_roots = self.data_dirs(&[]).unwrap_or_default();
        let mut options = json!({
            "dataDir": text(&data_dir),
            "outputRoot": output_root.as_deref().map(text).unwrap_or_default(),
            "patchDir": path.parent().map(text).unwrap_or_default(),
            "assetRoots": texts(&asset_roots),
            "sourcePlugin": trimmed(args, 2),
            "shell": trimmed(args, 3),
            "apply": apply,
            "copyVanillaTome": bool_arg(args, 6),
            "patchIntoData": into_data,
        });
        if let Some(lod_targets) = present(args, 7) {
            options["lodTargets"] = lod_targets.clone();
        }
        self.on_patch(&path, "PrevisGenerateFailed", apply, |plugin, env| {
            let cell = CellTarget::cell_from_id(env, cell)?;
            let reply = parse_reply(
                plugin.previs_generate(env, &cell, &options.to_string()),
                "PrevisGenerateFailed",
            )?;
            let wrote = generate_wrote(&reply);
            Ok((reply, wrote))
        })
    }

    fn edit_cell(
        &self,
        patch: &str,
        cell: &str,
        apply: bool,
        options: Value,
        fallback: &str,
        call: CellEdit,
    ) -> Result<Value, RpcError> {
        let path = self.files.resolve_plugin_path(patch)?;
        self.on_patch(&path, fallback, apply, |plugin, env| {
            let cell = CellTarget::cell_from_id(env, cell)?;
            let reply = parse_reply(call(plugin, env, &cell, &options.to_string()), fallback)?;
            let reply = message_reply(reply);
            let changed = apply && !reply.as_str().is_some_and(|m| m.starts_with("Nothing to disable"));
            Ok((reply, changed))
        })
    }

    fn stamp(&self, args: &[Value]) -> Result<Value, RpcError> {
        let fail = |message: String| RpcError::new("PrevisStampArgs", message);
        let (patch, cell) = (trimmed(args, 0), trimmed(args, 1));
        if patch.is_empty() || cell.is_empty() {
            return Err(fail("stamp requires patch_plugin and cell".to_owned()));
        }
        let (Some(pcmb), Some(visi)) = (stamp_value(args.get(3)), stamp_value(args.get(4))) else {
            return Err(fail("pcmb and visi must be 0..65535".to_owned()));
        };
        let xcri = match present(args, 5) {
            Some(Value::String(raw)) if raw.trim().is_empty() => None,
            Some(Value::String(raw)) => {
                Some(serde_json::from_str::<Value>(raw).map_err(|e| fail(format!("xcri JSON: {e}")))?)
            }
            other => other.cloned(),
        };
        let apply = flag(args, 6, true);
        let mut options = json!({ "pcmb": pcmb, "visi": visi, "sourcePlugin": trimmed(args, 2), "apply": apply });
        if let Some(xcri) = xcri {
            if !xcri.is_object() {
                return Err(fail("xcri JSON must be an object".to_owned()));
            }
            options["xcri"] = xcri;
        }
        self.edit_cell(patch, cell, apply, options, "PrevisStampFailed", PluginHandle::previs_stamp)
    }

    fn disable(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (cell, patch) = (trimmed(args, 0), trimmed(args, 1));
        if cell.is_empty() || patch.is_empty() {
            return Err(RpcError::new("PrevisDisableArgs", "disable requires cell and patch_plugin"));
        }
        let apply = flag(args, 3, true);
        let options = json!({ "sourcePlugin": trimmed(args, 2), "apply": apply });
        self.edit_cell(patch, cell, apply, options, "PrevisDisableFailed", PluginHandle::previs_disable)
    }

    fn plan(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (cell, plugin) = (trimmed(args, 0), trimmed(args, 1));
        if cell.is_empty() || plugin.is_empty() {
            return Err(RpcError::new("PrecombinePlanArgs", "plan requires cell and plugin"));
        }
        let mut options = json!({ "plugin": patch_file_name(plugin), "minInstances": 2 });
        for (index, key) in [(2, "minInstances"), (3, "lodTargets"), (4, "groupLimit"), (5, "includeInstances")] {
            if let Some(value) = present(args, index) {
                options[key] = value.clone();
            }
        }
        self.with_env(plugin, |_, env| {
            let cell = CellTarget::cell_from_id(env, cell)?;
            parse_reply(env.previs_plan(&cell, &options.to_string()), "PrecombinePlanFailed")
        })
    }

    fn impact(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, cell) = (trimmed(args, 0), trimmed(args, 1));
        if plugin.is_empty() {
            return Err(RpcError::new("PrevisImpactArgs", "previs_impact requires a plugin"));
        }
        let limit = args.get(2).and_then(Value::as_u64).unwrap_or(0) as usize;
        self.with_env(plugin, |_, env| {
            let cell = match cell {
                "" => None,
                id => Some(CellTarget::cell_from_id(env, id)?),
            };
            let mut reply = parse_reply(
                env.previs_impact(patch_file_name(plugin), cell.as_ref(), limit),
                "PrevisImpactFailed",
            )?;
            reply["plugin"] = json!(plugin);
            reply["notes"] = json!(IMPACT_NOTES);
            Ok(reply)
        })
    }

    fn cell_cleanup(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, cell) = (trimmed(args, 0), trimmed(args, 1));
        if plugin.is_empty() {
            return Err(RpcError::new("CellCleanupArgumentsMissing", "cell_cleanup requires a plugin"));
        }
        let (apply, by_model) = (bool_arg(args, 2), bool_arg(args, 3));
        let limit = args.get(4).and_then(Value::as_u64).unwrap_or(0) as usize;
        let path = self.files.resolve_plugin_path(plugin)?;
        self.on_patch(&path, "CellCleanupFailed", apply, |patch, env| {
            let cell = match cell {
                "" => None,
                id => Some(CellTarget::cell_from_id(env, id)?),
            };
            let audit = patch.previs_audit_cells(env, cell.as_ref(), by_model, limit).map_err(|e| {
                let missing = matches!(&e, RadicleError::Api { status: radicle_ffi::RadicleStatus::NotFound, .. });
                RpcError::new(if missing { "PluginNotLoaded" } else { "CellCleanupFailed" }, e.to_string())
            })?;
            let mut reply = parse_reply(Ok(audit), "CellCleanupFailed")?;
            let mut removed = 0;
            if apply {
                let (duplicates, identical) = patch
                    .previs_apply_cell_audit(env, cell.as_ref(), by_model)
                    .map_err(|e| RpcError::new("CellCleanupRefused", e.to_string()))?;
                reply["removed"] = json!({ "duplicates": duplicates, "identicalOverrides": identical });
                removed = duplicates + identical;
            }
            reply["plugin"] = json!(plugin);
            reply["apply"] = json!(apply);
            reply["notes"] = json!(CLEANUP_NOTES);
            Ok((reply, removed != 0))
        })
    }

    fn resolve_oc_template(&self, args: &[Value]) -> Result<Value, RpcError> {
        let fail = |message: String| RpcError::new("ResolveOcTemplateArgs", message);
        let cell = trimmed(args, 0);
        if cell.is_empty() {
            return Err(fail("cell form key is required".to_owned()));
        }
        let cell = form_key_value(cell).map_err(|e| fail(format!("could not parse cell: {}", e.message)))?;
        let lib = self.files.require_library()?;
        let data_dir = self.data_dir()?;
        let mut roots = self.data_dirs(&[]).unwrap_or_default();
        if roots.is_empty() {
            roots.push(data_dir.clone());
        }
        if let Some(output) = self.previs_output() {
            if !roots.contains(&output) {
                roots.push(output);
            }
        }
        let options = json!({
            "dataDir": text(&data_dir),
            "roots": texts(&roots),
            "sourcePlugin": trimmed(args, 1),
            "patchPlugin": trimmed(args, 2),
        });
        parse_reply(
            lib.previs_resolve_oc_template(&cell, &options.to_string()),
            "PrevisResolveFailed",
        )
    }

    fn bake(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (source, output) = (trimmed(args, 0), trimmed(args, 1));
        if source.is_empty() || output.is_empty() {
            return Err(RpcError::new("BakeOcArgs", "bake requires source_nif and output_oc_nif paths"));
        }
        let output = self.guard_output(output)?;
        let lib = self.files.require_library()?;
        let mut options = json!({ "source": source, "output": text(&output), "shell": trimmed(args, 4) });
        for (index, key) in [(2, "placements"), (3, "groupIndex")] {
            if let Some(value) = present(args, index) {
                options[key] = value.clone();
            }
        }
        parse_reply(lib.previs_bake_oc(&options.to_string()), "BakeOcFailed").map(message_reply)
    }

    fn write_container(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (kind, source, output) = (trimmed(args, 0), trimmed(args, 1), trimmed(args, 2));
        if kind.is_empty() || source.is_empty() || output.is_empty() {
            return Err(RpcError::new(
                "PrevisContainerArgs",
                "write requires kind, source_path, output_path",
            ));
        }
        let output = self.guard_output(output)?;
        let lib = self.files.require_library()?;
        let options = json!({ "kind": kind, "source": source, "output": text(&output) });
        parse_reply(lib.previs_write_container(&options.to_string()), "PrevisContainerFailed").map(message_reply)
    }
}

#[cfg(test)]
#[path = "previs_patch_tests.rs"]
mod tests;
