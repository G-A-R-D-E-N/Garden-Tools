use serde_json::{json, Map, Value};

use crate::file_guard::temp_scratch_dir;
use crate::hkx_target::{limit_arg, HkxTarget, DEFAULT_LIMIT};
use crate::nif_io::radicle_json;
use crate::rpc::{bool_arg, string_arg, RpcError};

const PLAN_DOCUMENTS: [(&str, usize); 4] = [("skeleton", 0), ("ragdoll", 2), ("mapper", 4), ("skin", 6)];
const SAVE_DOCUMENTS: [(&str, usize); 4] = [("skeleton", 0), ("ragdoll", 4), ("mapper", 8), ("skin", 13)];
const CHECK_FILES: [&str; 5] = ["skeleton", "ragdoll", "mapper", "body_nif", "skeleton_nif"];

fn raw_arg(args: &[Value], index: usize) -> Value {
    args.get(index).cloned().unwrap_or(Value::Null)
}

impl HkxTarget {
    fn folder_arg<'a>(&self, args: &'a [Value], index: usize) -> Result<&'a str, RpcError> {
        let folder = string_arg(args, index).trim();
        if !folder.is_empty() {
            self.guard.validate_read_path(folder)?;
        }
        Ok(folder)
    }

    fn file_arg<'a>(&self, args: &'a [Value], index: usize) -> Result<&'a str, RpcError> {
        let file = string_arg(args, index).trim();
        if !file.is_empty() {
            self.guard.validate_read_file(file)?;
        }
        Ok(file)
    }

    fn sources_request(&self, args: &[Value], at: usize) -> Result<Map<String, Value>, RpcError> {
        let mut request = Map::new();
        request.insert("data_dir".into(), json!(self.folder_arg(args, at)?));
        request.insert("mo2_instance".into(), json!(self.folder_arg(args, at + 1)?));
        request.insert("profile".into(), json!(string_arg(args, at + 2).trim()));
        Ok(request)
    }

    pub(crate) fn subgraph_manifest(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 3)?;
        request.insert("id".into(), json!(string_arg(args, 0).trim()));
        request.insert("behavior_path".into(), json!(string_arg(args, 1).trim()));
        let prefixes = args.get(2).filter(|p| p.is_array()).cloned().unwrap_or_else(|| json!([]));
        request.insert("path_prefixes".into(), prefixes);
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_subgraph_manifest(&request), "SubgraphFailed")
    }

    pub(crate) fn subgraph_sweep(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = Value::Object(self.sources_request(args, 0)?).to_string();
        radicle_json(self.lib()?.hkx_subgraph_sweep(&request), "SweepFailed")
    }

    pub(crate) fn subgraph_diff(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = Value::Object(self.sources_request(args, 0)?).to_string();
        radicle_json(self.lib()?.hkx_subgraph_diff(&request), "SweepFailed")
    }

    pub(crate) fn crash_subgraph(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 2)?;
        let log = string_arg(args, 0).trim();
        if !log.is_empty() {
            self.guard.validate_read_path(log)?;
        }
        request.insert("log".into(), json!(log));
        request.insert("text".into(), json!(string_arg(args, 1)));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_crash_subgraph(&request), "SweepFailed")
    }

    pub(crate) fn modlist_scan(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 1)?;
        request.insert("mode".into(), json!(string_arg(args, 0).trim()));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_modlist_scan(&request), "SweepFailed")
    }

    pub(crate) fn animation_index(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 0)?;
        for (key, at) in [("kind", 3), ("project", 4), ("race", 5), ("character", 6), ("query", 7), ("resolve_path", 8)] {
            request.insert(key.into(), json!(string_arg(args, at)));
        }
        request.insert("offset".into(), json!(args.get(9).and_then(Value::as_u64).unwrap_or(0)));
        request.insert("limit".into(), json!(limit_arg(args, 10, DEFAULT_LIMIT)));
        request.insert("refresh".into(), json!(bool_arg(args, 11)));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_animation_index(&request), "AnimationIndex")
    }

    pub(crate) fn extract_animation_asset(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 0)?;
        let scratch = temp_scratch_dir()
            .ok_or_else(|| RpcError::new("ExtractFailed", "the temp scratch folder is a link; refusing to use it"))?;
        request.insert("scratch_dir".into(), json!(scratch.to_string_lossy()));
        request.insert("path".into(), json!(string_arg(args, 3).trim()));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_animation_extract(&request), "ExtractFailed")
    }

    pub(crate) fn character_check(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.sources_request(args, 6)?;
        for (at, key) in CHECK_FILES.into_iter().enumerate() {
            request.insert(key.into(), json!(self.file_arg(args, at)?));
        }
        request.insert("project_hkx".into(), json!(string_arg(args, 5).trim()));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_character_check(&request), "HkxRead")
    }

    /// Each document is a source followed by its target. A skeleton with no target is saved over its source.
    fn character_documents(
        &self,
        args: &[Value],
        documents: [(&str, usize); 4],
    ) -> Result<Map<String, Value>, RpcError> {
        let mut request = Map::new();
        for (name, at) in documents {
            let source = self.file_arg(args, at)?;
            let target = string_arg(args, at + 1).trim();
            let written = if target.is_empty() && name == "skeleton" { source } else { target };
            if !written.is_empty() {
                self.guard.prepare_output(written, None, true)?;
            }
            request.insert(name.into(), json!(source));
            request.insert(format!("{name}_out"), json!(target));
        }
        Ok(request)
    }

    pub(crate) fn character_save_plan(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.character_documents(args, PLAN_DOCUMENTS)?;
        request.insert("edits".into(), raw_arg(args, 8));
        request.insert("overwrite".into(), json!(bool_arg(args, 9)));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_character_save_plan(&request), "CharacterPlanFailed")
    }

    pub(crate) fn character_save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mut request = self.character_documents(args, SAVE_DOCUMENTS)?;
        for (name, at) in SAVE_DOCUMENTS {
            request.insert(format!("{name}_edits"), raw_arg(args, at + 2));
            request.insert(format!("{name}_sha"), json!(string_arg(args, at + 3).trim()));
        }
        request.insert("mapper_index".into(), raw_arg(args, 12));
        request.insert("overwrite".into(), json!(bool_arg(args, 17)));
        let request = Value::Object(request).to_string();
        radicle_json(self.lib()?.hkx_character_save(&request), "CharacterSaveFailed")
    }
}

#[cfg(test)]
mod tests {
    use std::path::Path;
    use std::sync::{Arc, RwLock};

    use serde_json::{json, Value};
    use tempfile::tempdir;

    use crate::hkx_target::HkxTarget;
    use crate::rpc::RpcTarget;
    use crate::runtime::{LoadedEnvironmentState, RadicleRuntime};
    use crate::settings::Settings;

    fn target_over(data: &Path, mo2: &Path) -> HkxTarget {
        let settings = Settings {
            data_folder: data.to_string_lossy().into_owned(),
            mo2_instance_path: mo2.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let runtime = RadicleRuntime {
            library: None,
            load_error: None,
            env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
        };
        HkxTarget::new(runtime, Arc::new(RwLock::new(settings)))
    }

    #[test]
    fn every_path_is_guarded_before_radicle_is_asked() {
        let allowed = tempdir().unwrap();
        let outside = tempdir().unwrap();
        let text = |path: &Path| json!(path.to_string_lossy());
        let stray = outside.path().join("stray.hkx");
        std::fs::write(&stray, b"x").unwrap();
        let away = text(outside.path());
        let stray = text(&stray);
        let none = json!("");
        let target = target_over(allowed.path(), Path::new(""));
        let refused = |method: &str, args: &[Value]| {
            assert_eq!(target.invoke(method, args).unwrap_err().kind, "PathOutsideAllowedRoots", "{method}");
        };
        refused("SubgraphManifest", &[json!("1"), none.clone(), Value::Null, away.clone()]);
        refused("SubgraphSweep", std::slice::from_ref(&away));
        refused("SubgraphDiff", &[none.clone(), away.clone()]);
        refused("CrashSubgraph", std::slice::from_ref(&stray));
        refused("ModlistScan", &[json!("clips"), away.clone()]);
        refused("AnimationIndex", std::slice::from_ref(&away));
        refused("ExtractAnimationAsset", std::slice::from_ref(&away));
        refused("CharacterCheck", std::slice::from_ref(&stray));
        refused("CharacterSavePlan", &[none.clone(), none.clone(), stray.clone()]);
        refused("CharacterSave", std::slice::from_ref(&stray));
    }

    #[test]
    fn a_character_save_is_refused_outside_the_write_roots() {
        let data = tempdir().unwrap();
        let readable = tempdir().unwrap();
        let text = |path: &Path| json!(path.to_string_lossy());
        let source = readable.path().join("skeleton.hkx");
        std::fs::write(&source, b"x").unwrap();
        let target = target_over(data.path(), readable.path());
        let kind = |args: &[Value]| target.invoke("CharacterSavePlan", args).unwrap_err().kind;
        assert_eq!(kind(&[text(&source)]), "OutputDirNotAllowed");
        assert_eq!(kind(&[text(&source), text(&readable.path().join("out.hkx"))]), "OutputDirNotAllowed");
        assert_eq!(kind(&[text(&source), text(&data.path().join("out.hkx"))]), "RadicleUnavailable");
    }
}
