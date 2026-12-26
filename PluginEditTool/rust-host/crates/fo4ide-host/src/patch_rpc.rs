use std::path::{Path, PathBuf};
use std::sync::Arc;

use radicle_ffi::hkx::AssetStack;
use radicle_ffi::plugin_edit::CopyStatus;
use radicle_ffi::{EnvHandle, PluginHandle, RadicleError, RadicleStatus};
use serde_json::Value;

use crate::assets_index::{resolve_roots, roots_by_priority};
use crate::cell_target::geometry::open_asset_stack;
use crate::patch_plan::{
    full_report, list_report, merge_chain, merged_report, name_list, nothing_merged, Copied, ListSummary,
};
use crate::plugin_tools::{other_loaded, refuse_unsaved_in};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::strings_target::DEFAULT_LANGUAGE;
use crate::workspace_create::is_plugin_file_name;
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

const FAILED: &str = "MergedPatchFailed";
const LIST_SIGNATURES: [&str; 4] = ["LVLI", "LVLN", "LVSP", "FLST"];

fn failed(error: impl std::fmt::Display) -> RpcError {
    RpcError::new(FAILED, error.to_string())
}

fn not_loaded() -> RpcError {
    RpcError::new("EnvironmentNotLoaded", "Load a Fallout 4 Data folder or MO2 profile before building a patch")
}

pub(crate) fn patch_name(raw: &str) -> Result<String, RpcError> {
    let name = raw.trim();
    if name.is_empty() {
        return Err(RpcError::new("PatchPluginMissing", "Choose a patch plugin to write the merged records into."));
    }
    let known = name.rsplit_once('.').is_some_and(|(_, extension)| {
        ["esp", "esm", "esl"].iter().any(|known| extension.eq_ignore_ascii_case(known))
    });
    let name = if known { name.to_string() } else { format!("{name}.esp") };
    // Constraint: the name is joined onto folders, so a path would escape them and overwrite another plugin.
    if !is_plugin_file_name(&name) {
        return Err(RpcError::new("InvalidArgument", "The patch plugin must be a file name, not a path"));
    }
    Ok(name)
}

struct ListBuild {
    signature: &'static str,
    keys: Vec<String>,
    // Field order: the plugin is dropped before the folder that holds its file.
    plugin: PluginHandle,
    _folder: tempfile::TempDir,
}

struct BuiltLists {
    lists: Vec<ListBuild>,
    unchanged: usize,
    skipped: Vec<String>,
    order_text: String,
}

type Records<'a> = (&'a PluginHandle, &'a [String]);

pub(crate) fn fill_copy_strings(env: &EnvHandle, assets: Option<&AssetStack>) -> Result<(), RpcError> {
    assets.map_or(Ok(()), |assets| env.load_copy_strings(DEFAULT_LANGUAGE, assets).map_err(failed))
}

/// The configured asset roots, then the folders of the localized plugins; empty when none is localized.
fn string_roots(configured: Vec<PathBuf>, plugins: &[(String, bool)]) -> Vec<PathBuf> {
    let folders: Vec<&Path> = plugins
        .iter()
        .filter(|(_, localized)| *localized)
        .filter_map(|(path, _)| Path::new(path).parent())
        .collect();
    if folders.is_empty() {
        return Vec::new();
    }
    let mut roots = configured;
    for folder in folders {
        if !roots.iter().any(|root| root == folder) {
            roots.push(folder.to_path_buf());
        }
    }
    roots
}

fn copy_records(target: &mut PluginHandle, records: &[Records], overwrite: bool) -> Result<Copied, String> {
    let before = target.write_bytes().map_err(|e| e.to_string())?;
    let (mut replaced, mut kept) = (0, 0);
    let mut failures = Vec::new();
    for (source, keys) in records {
        for key in keys.iter() {
            let (local_id, owner) = parse_form_key(key).map_err(|e| e.message)?;
            match target.copy_record(source, false, &owner, local_id, overwrite) {
                Ok(CopyStatus::Inserted) => {}
                Ok(CopyStatus::Replaced) => replaced += 1,
                Ok(CopyStatus::AlreadyExists) => kept += 1,
                Ok(status) => failures.push(format!("{key}: {status:?}")),
                Err(err) => failures.push(format!("{key}: {err}")),
            }
        }
    }
    let changed = target.write_bytes().map_err(|e| e.to_string())? != before;
    Ok(Copied { changed, replaced, kept, failures })
}

impl WorkspaceTarget {
    pub(crate) fn create_merged_patch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let sources = name_list(args.first());
        let patch = patch_name(string_arg(args, 1))?;
        let mut preview = self.probe_merged_patch(&patch, &sources, false)?;
        if preview["contested"] == 0 {
            return Ok(Value::String(merged_report(&preview)));
        }
        self.load_copy_strings()?;
        // Constraint: apply errors must surface on a throwaway copy, before the patch file exists or changes.
        let probe = self.probe_merged_patch(&patch, &sources, true)?;
        if probe["forwarded"] == 0 {
            return Ok(Value::String(nothing_merged(&patch, &probe)));
        }
        if !bool_arg(args, 2) {
            preview["forwarded"] = probe["forwarded"].clone();
            preview["failures"] = probe["failures"].clone();
            return Ok(Value::String(merged_report(&preview)));
        }
        refuse_unsaved_in(self, |state| other_loaded(state, &patch))?;
        self.ensure_patch_plugin(&patch)?;
        // Constraint: adding the patch reloads the environment, which drops the string tables loaded above.
        self.load_copy_strings()?;
        let report = self.stage_patch(&patch, |env, target| {
            let text = env.merged_patch(target, &sources, true).map_err(|e| e.to_string())?;
            let report: Value = serde_json::from_str(&text).map_err(|e| e.to_string())?;
            let changed = report["forwarded"].as_u64().is_some_and(|count| count > 0);
            if changed {
                // Best effort: sorting needs every master of the patch to be loaded.
                let _ = target.sort_masters(env);
            }
            Ok((report, changed))
        })?;
        Ok(Value::String(merged_report(&report)))
    }

    pub(crate) fn create_list_merge_patch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let selected = name_list(args.first());
        let patch = patch_name(string_arg(args, 1))?;
        let built = self.build_lists(&patch, &selected, &name_list(args.get(3)))?;
        let summary = ListSummary {
            patch: &patch,
            unchanged: built.unchanged,
            per_signature: built.lists.iter().map(|list| (list.signature, list.keys.len())).collect(),
            order_text: &built.order_text,
            skipped: &built.skipped,
        };
        let records: Vec<Records> = built.lists.iter().map(|list| (&list.plugin, list.keys.as_slice())).collect();
        let apply = bool_arg(args, 2);
        // Constraint: the copy runs on a private plugin first, so its errors surface before a patch file exists.
        let trial = self.trial_copy(&patch, &records, true)?;
        if !apply || !trial.changed {
            return Ok(Value::String(list_report(&summary, Some(&trial), apply)));
        }
        refuse_unsaved_in(self, |state| other_loaded(state, &patch))?;
        self.ensure_patch_plugin(&patch)?;
        let copied = self.stage_copy(&patch, &records, true)?;
        Ok(Value::String(list_report(&summary, Some(&copied), true)))
    }

    pub(crate) fn create_full_merged_patch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let sources = name_list(args.first());
        let patch = patch_name(string_arg(args, 1))?;
        // Constraint: Radicle rewrites lists its patch already holds, so it builds into an empty plugin.
        let mut built = self.require_library()?.make_empty_plugin(&patch).map_err(failed)?;
        self.load_copy_strings()?;
        let report = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            let env = guard.env.as_ref().ok_or_else(not_loaded)?;
            let text = env.full_merged_patch(&mut built, &sources, true).map_err(failed)?;
            serde_json::from_str::<Value>(&text).map_err(failed)?
        };
        let keys = built.collect_form_keys().map_err(failed)?;
        let records = [(&built, keys.as_slice())];
        let apply = bool_arg(args, 2);
        let trial = self.trial_copy(&patch, &records, false)?;
        if !apply || !trial.changed {
            return Ok(Value::String(full_report(&report, Some(&trial), apply)));
        }
        refuse_unsaved_in(self, |state| other_loaded(state, &patch))?;
        self.ensure_patch_plugin(&patch)?;
        let copied = self.stage_copy(&patch, &records, false)?;
        Ok(Value::String(full_report(&report, Some(&copied), true)))
    }

    // Constraint: call before taking env_state, which resolving the roots reads.
    pub(crate) fn copy_string_assets(&self) -> Result<Option<Arc<AssetStack>>, RpcError> {
        let plugins: Vec<(String, bool)> = {
            let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
            guard.plugins.iter().map(|info| (info.path.clone(), info.localized)).collect()
        };
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        let configured = roots_by_priority(resolve_roots(&self.runtime, &cfg))
            .into_iter()
            .filter(|root| root.exists)
            .map(|root| root.path)
            .collect();
        let roots = string_roots(configured, &plugins);
        if roots.is_empty() {
            return Ok(None);
        }
        open_asset_stack(self.require_library()?, &roots).map(Some)
    }

    fn load_copy_strings(&self) -> Result<(), RpcError> {
        let assets = self.copy_string_assets()?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        guard.env.as_ref().map_or(Ok(()), |env| fill_copy_strings(env, assets.as_deref()))
    }

    fn probe_merged_patch(&self, patch: &str, sources: &[String], apply: bool) -> Result<Value, RpcError> {
        let mut trial = self.trial_plugin(patch)?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(not_loaded)?;
        let text = env.merged_patch(&mut trial, sources, apply).map_err(failed)?;
        serde_json::from_str(&text).map_err(failed)
    }

    // Constraint: same lookup order as create_plugin and stage_patch, so a trial reads the file an apply edits.
    fn existing_patch(&self, patch: &str) -> Result<Option<PathBuf>, RpcError> {
        match self.resolve_plugin_path(patch) {
            Ok(path) => Ok(Some(path)),
            Err(err) if err.kind == "PluginNotLoaded" => {
                let file = self.new_plugin_folder().map(|folder| folder.join(patch));
                Ok(file.filter(|file| file.exists()))
            }
            Err(err) => Err(err),
        }
    }

    pub(crate) fn refuse_localized_patch(&self, path: &Path) -> Result<(), RpcError> {
        // The file's own header is read: an unloaded patch is not in the environment yet.
        let header = self.require_library()?.load_env(&[path]).and_then(|env| env.plugin_info(0)).map_err(failed)?;
        if header.localized {
            return Err(RpcError::new(
                "LocalizedStringsUnsupported",
                format!("{} is localized; records cannot be merged into it yet", Self::plugin_filename(path)),
            ));
        }
        Ok(())
    }

    fn trial_copy(&self, patch: &str, records: &[Records], overwrite: bool) -> Result<Copied, RpcError> {
        let mut trial = self.trial_plugin(patch)?;
        copy_records(&mut trial, records, overwrite).map_err(failed)
    }

    /// A throwaway copy of the patch as it is now, or an empty plugin when there is none.
    pub(crate) fn trial_plugin(&self, patch: &str) -> Result<PluginHandle, RpcError> {
        let lib = self.require_library()?;
        match self.existing_patch(patch)? {
            Some(path) => {
                self.refuse_localized_patch(&path)?;
                self.read_source_plugin(&path.to_string_lossy())
            }
            None => lib.make_empty_plugin(patch).map_err(failed),
        }
    }

    fn stage_copy(&self, patch: &str, records: &[Records], overwrite: bool) -> Result<Copied, RpcError> {
        self.stage_patch(patch, |env, target| {
            let copied = copy_records(target, records, overwrite)?;
            let changed = copied.changed;
            if changed {
                // Best effort: sorting needs every master of the patch to be loaded.
                let _ = target.sort_masters(env);
            }
            Ok((copied, changed))
        })
    }

    // Constraint: the patch is never a source, so the lists are built from an environment without it.
    fn build_lists(&self, patch: &str, selected: &[String], order: &[String]) -> Result<BuiltLists, RpcError> {
        let lib = self.require_library()?;
        let assets = self.copy_string_assets()?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(not_loaded)?;
        let names: Vec<String> = guard.plugins.iter().map(|plugin| plugin.filename.clone()).collect();
        let mut masters = Vec::with_capacity(names.len());
        for (index, plugin) in guard.plugins.iter().enumerate() {
            let own = (0..plugin.master_count)
                .map(|master| env.plugin_master(index, master).map(|m| m.filename))
                .collect::<Result<Vec<_>, _>>()
                .map_err(failed)?;
            masters.push(own);
        }
        let chain = merge_chain(&names, &masters, patch, selected, order)?;
        let subset;
        let env: &EnvHandle = if chain.iter().copied().eq(0..names.len()) {
            env
        } else {
            let paths: Vec<&str> = chain.iter().map(|&index| guard.plugins[index].path.as_str()).collect();
            subset = lib.load_env(&paths).map_err(failed)?;
            &subset
        };
        fill_copy_strings(env, assets.as_deref())?;
        let order_text = if order.is_empty() {
            "load order".to_string()
        } else {
            format!("first loses, last wins: {}", order.join(" "))
        };
        let mut built = BuiltLists { lists: Vec::new(), unchanged: 0, skipped: Vec::new(), order_text };
        for signature in LIST_SIGNATURES {
            let folder = tempfile::tempdir().map_err(failed)?;
            let output = folder.path().join(patch);
            match env.build_list_merge_patch(signature, patch, &output) {
                Ok(counts) => {
                    built.unchanged += counts.unchanged;
                    if counts.merged > 0 {
                        let plugin = lib.read_plugin(&output).map_err(failed)?;
                        let keys = plugin.collect_form_keys().map_err(failed)?;
                        built.lists.push(ListBuild { signature, keys, plugin, _folder: folder });
                    }
                }
                Err(RadicleError::Api { status: RadicleStatus::ParseError, detail }) => {
                    built.skipped.push(format!("{signature}: {detail}"));
                }
                Err(err) => return Err(failed(err)),
            }
        }
        Ok(built)
    }

    pub(crate) fn ensure_patch_plugin(&self, patch: &str) -> Result<(), RpcError> {
        // Checked first, so a refused edit leaves no new file behind.
        // Constraint: a bare name has no folder yet; stage_patch applies the Data rule to the resolved path.
        self.preflight_plugin_change(Path::new(patch), FAILED, true)?;
        match self.create_plugin(&[Value::String(patch.to_string())]) {
            Err(err) if err.kind != "PluginAlreadyLoaded" => Err(err),
            _ => Ok(()),
        }
    }

    /// Stages an undoable edit of the patch; SavePlugin writes it through the write guard.
    pub(crate) fn stage_patch<T>(
        &self,
        patch: &str,
        mutate: impl FnOnce(&EnvHandle, &mut PluginHandle) -> Result<(T, bool), String>,
    ) -> Result<T, RpcError> {
        let path = self.resolve_plugin_path(patch)?;
        let (lib, _) = self.preflight_plugin_edit(&path, FAILED)?;
        self.refuse_localized_patch(&path)?;
        // Constraint: env_state is locked before sessions, matching with_session.
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let env = guard.env.as_ref().ok_or_else(not_loaded)?;
        let mut sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
        let session = self.ensure_session_open(&mut sessions, &path)?;
        session.run_transactional(lib, FAILED, |target| mutate(env, target))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord};
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use serde_json::json;
    use std::sync::{Arc, RwLock};

    #[test]
    fn patch_name_is_required_and_gets_a_plugin_extension() {
        assert_eq!(patch_name("  ").unwrap_err().kind, "PatchPluginMissing");
        assert_eq!(patch_name("MergedPatch").unwrap(), "MergedPatch.esp");
        assert_eq!(patch_name("Lists.ESL").unwrap(), "Lists.ESL");
        assert_eq!(patch_name("v1.2 patch").unwrap(), "v1.2 patch.esp");
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())));
        for bad in ["..\\Other.esp", "../Other", "C:\\Data\\Other.esp", "C:Other.esp", "sub/Patch.esp"] {
            assert_eq!(patch_name(bad).unwrap_err().kind, "InvalidArgument", "{bad}");
            let args = [json!(""), json!(bad), json!(false)];
            assert_eq!(ws.create_list_merge_patch(&args).unwrap_err().kind, "InvalidArgument", "{bad}");
            assert_eq!(ws.create_full_merged_patch(&args).unwrap_err().kind, "InvalidArgument", "{bad}");
        }
    }

    #[test]
    fn an_unloaded_patch_on_disk_is_found_in_the_new_plugin_folder() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("Old.esp"), b"x").unwrap();
        let settings = Settings { new_plugin_folder: dir.path().to_string_lossy().into_owned(), ..Settings::default() };
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
        assert_eq!(ws.existing_patch("Old.esp").unwrap(), Some(dir.path().join("Old.esp")));
        assert_eq!(ws.existing_patch("New.esp").unwrap(), None);
    }

    #[test]
    fn string_roots_add_localized_plugin_folders_after_the_configured_roots() {
        let configured = vec![PathBuf::from("Mods"), PathBuf::from("Data")];
        let plugin = |path: &str, localized| (path.to_string(), localized);
        let plain = [plugin("Data/A.esp", false)];
        assert!(string_roots(configured.clone(), &plain).is_empty());
        let mixed = [plugin("Data/B.esm", true), plugin("Extra/C.esm", true), plugin("Other/D.esp", false)];
        assert_eq!(string_roots(configured, &mixed), ["Mods", "Data", "Extra"].map(PathBuf::from));
    }

    #[test]
    fn a_new_merged_patch_gets_the_text_of_a_localized_winner() {
        let Some(dll) = std::env::var("RADICLE_DLL_PATH").ok() else {
            return;
        };
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        if runtime.library.is_none() {
            return;
        }
        let dir = tempfile::tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(data.join("Strings")).unwrap();
        let paths = ["Base.esm", "Mod.esp"].map(|name| data.join(name));
        std::fs::write(&paths[0], localized_misc(None)).unwrap();
        std::fs::write(&paths[1], localized_misc(Some("Base.esm"))).unwrap();
        for (stem, text) in [("Base", "Label"), ("Mod", "Modded")] {
            // STRINGS layout: entry count, data size, (id, offset) directory, data.
            let directory = [1u32, text.len() as u32 + 1, 0x1234, 0].map(u32::to_le_bytes).concat();
            let table = [directory.as_slice(), text.as_bytes(), b"\0"].concat();
            std::fs::write(data.join(format!("Strings/{stem}_en.STRINGS")), table).unwrap();
        }
        let folder = data.to_string_lossy().into_owned();
        let settings = Settings { output_folder: folder.clone(), new_plugin_folder: folder, ..Settings::default() };
        let ws = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(settings)));
        let env = ws.require_library().unwrap().load_env(&paths).unwrap();
        {
            let mut state = ws.runtime.env_state.write().unwrap();
            state.plugins = (0..env.plugin_count()).map(|index| env.plugin_info(index).unwrap()).collect();
            state.env = Some(env);
        }

        let args = [json!("Base.esm,Mod.esp"), json!("Merged"), json!(true)];
        let report = ws.create_merged_patch(&args).unwrap();
        assert!(report.as_str().unwrap().contains("forwarded 1 of 1"), "{report}");
        let sessions = ws.sessions.lock().unwrap();
        let bytes = sessions.values().next().unwrap().plugin.write_bytes().unwrap();
        assert!(bytes.windows(7).any(|window| window == b"Modded\0"));
    }

    /// A localized plugin whose one MISC record names itself with string 0x1234.
    fn localized_misc(master: Option<&str>) -> Vec<u8> {
        let hedr = [1.0f32.to_le_bytes(), 1u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
        let mut header = fixture_subrecord(b"HEDR", &hedr);
        if let Some(name) = master {
            header.extend(fixture_subrecord(b"MAST", format!("{name}\0").as_bytes()));
            header.extend(fixture_subrecord(b"DATA", &[0; 8]));
        }
        let flags = if master.is_some() { 0x80 } else { 0x81 };
        let full = fixture_subrecord(b"FULL", &0x1234u32.to_le_bytes());
        let body = [fixture_subrecord(b"EDID", b"sItem\0"), full].concat();
        let group = fixture_group(*b"MISC", 0, fixture_record(b"MISC", 0, 0x800, &body));
        [fixture_record(b"TES4", flags, 0, &header), group].concat()
    }

    #[test]
    fn nothing_is_built_or_created_without_radicle() {
        let ws = WorkspaceTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())));
        let args = [json!(""), json!("Patch.esp"), json!(true)];
        assert_eq!(ws.create_merged_patch(&args).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(ws.create_list_merge_patch(&args).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(ws.create_full_merged_patch(&args).unwrap_err().kind, "RadicleUnavailable");
    }
}
