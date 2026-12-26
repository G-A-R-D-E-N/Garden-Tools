use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;
use std::sync::{Arc, Mutex, RwLock};

use radicle_ffi::papyrus::{
    PexSummary, QuestDialogueSummary, QuestPropertyInfo, QuestStructureInfo, QuestSummary,
};
use radicle_ffi::papyrus_analysis::PapyrusOffsetQuery;
use serde_json::{json, Value};

use crate::dialogs::{dialog_result, no_dialogs, non_empty, FileDialogs};
use crate::rpc::{bool_arg, string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::write_guard::is_path_inside_directory;

pub struct PapyrusTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) settings: Arc<RwLock<Settings>>,
    pub(crate) dialogs: Arc<dyn FileDialogs>,
    pub(crate) cancel_find: AtomicBool,
    pub(crate) active_search_id: Mutex<u64>,
}

impl PapyrusTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime,
            settings,
            dialogs: no_dialogs(),
            cancel_find: AtomicBool::new(false),
            active_search_id: Mutex::new(0),
        }
    }

    pub fn with_dialogs(mut self, dialogs: Arc<dyn FileDialogs>) -> Self {
        self.dialogs = dialogs;
        self
    }

    pub(crate) fn require_library(&self) -> Result<&radicle_ffi::RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH",
            )
        })
    }

    fn list_quests(&self, filter: &str) -> Result<Value, RpcError> {
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before listing quests",
            ));
        };
        let quests = env
            .list_quests()
            .map_err(|e| RpcError::new("QuestListFailed", e.to_string()))?;
        let needle = filter.trim().to_ascii_lowercase();
        let rows: Vec<Value> = quests
            .iter()
            .filter(|q| matches_quest_filter(q, &needle))
            .map(quest_summary_json)
            .collect();
        Ok(Value::Array(rows))
    }

    fn get_quest_structure(&self, form_key: &str) -> Result<Value, RpcError> {
        if form_key.trim().is_empty() {
            return Err(RpcError::new("InvalidArgument", "Quest formKey is required"));
        }
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before inspecting a quest",
            ));
        };
        let structure = env
            .quest_structure(form_key)
            .map_err(|e| RpcError::new("QuestStructureFailed", e.to_string()))?;
        Ok(quest_structure_json(&structure))
    }

    fn get_quest_properties(&self, form_key: &str) -> Result<Value, RpcError> {
        if form_key.trim().is_empty() {
            return Err(RpcError::new("InvalidArgument", "Quest formKey is required"));
        }
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before inspecting quest properties",
            ));
        };
        let props = env
            .quest_properties(form_key)
            .map_err(|e| RpcError::new("QuestPropertiesFailed", e.to_string()))?;
        Ok(Value::Array(props.iter().map(quest_property_json).collect()))
    }

    fn get_quest_dialogue_summary(&self, form_key: &str) -> Result<Value, RpcError> {
        if form_key.trim().is_empty() {
            return Err(RpcError::new("InvalidArgument", "Quest formKey is required"));
        }
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before inspecting quest dialogue",
            ));
        };
        let summary = env
            .quest_dialogue_summary(form_key)
            .map_err(|e| RpcError::new("QuestDialogueFailed", e.to_string()))?;
        Ok(quest_dialogue_json(&summary))
    }

    fn compile_papyrus_source(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = string_arg(args, 0);
        if source.trim().is_empty() {
            return Err(RpcError::new(
                "InvalidArgument",
                "Papyrus source text is required",
            ));
        }
        let raw_name = string_arg(args, 1);
        let file_name = if raw_name.trim().is_empty() {
            "Scratch.psc"
        } else {
            raw_name.trim()
        };
        let imports = match self.checked_imports(string_arg(args, 2))? {
            Some(explicit) => explicit,
            None => self.settings.read().expect("settings lock poisoned").papyrus_base_imports.clone(),
        };
        let release = bool_arg(args, 3);
        let no_debug_info = bool_arg(args, 4);

        let lib = self.require_library()?;
        let imports_opt = if imports.trim().is_empty() {
            None
        } else {
            Some(imports.as_str())
        };
        let res = lib
            .compile_papyrus_source(source, file_name, imports_opt, release, no_debug_info)
            .map_err(|e| RpcError::new("PapyrusCompileFailed", e.to_string()))?;
        Ok(json!({
            "succeeded": res.succeeded,
            "diagnostics": res.diagnostics,
            "pex": res.pex.as_ref().map(pex_summary_json),
            "assembly": res.assembly,
        }))
    }

    pub(crate) fn allowed_pex_roots(&self) -> Vec<PathBuf> {
        let mut roots = Vec::new();
        {
            let env = self.runtime.env_state.read().expect("env_state lock poisoned");
            for raw in [&env.data_folder, &env.instance_path] {
                if !raw.trim().is_empty() {
                    roots.push(PathBuf::from(raw.trim()));
                }
            }
        }
        {
            let cfg = self.settings.read().expect("settings lock poisoned");
            for raw in [
                &cfg.data_folder,
                &cfg.fallout4_path,
                &cfg.mo2_instance_path,
                &cfg.output_folder,
                &cfg.new_plugin_folder,
            ] {
                if !raw.trim().is_empty() {
                    roots.push(PathBuf::from(raw.trim()));
                }
            }
            for import_dir in cfg.papyrus_base_imports.split(';') {
                if !import_dir.trim().is_empty() {
                    roots.push(PathBuf::from(import_dir.trim()));
                }
            }
        }
        roots
    }

    fn validate_pex_read_path(&self, target: &Path) -> Result<(), RpcError> {
        let roots = self.allowed_pex_roots();
        if roots.is_empty() {
            return Err(RpcError::new(
                "PathNotAllowed",
                "No modding, Data, or MO2 root is configured; configure Data Folder, MO2 Instance, or Output Folder before decompiling PEX files",
            ));
        }
        if roots.iter().any(|root| is_path_inside_directory(target, root)) {
            return Ok(());
        }
        Err(RpcError::new(
            "PathNotAllowed",
            format!(
                "Refusing to read PEX outside configured workspace/modding roots: {}",
                target.display()
            ),
        ))
    }

    pub(crate) fn decompile_pex_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path_str = string_arg(args, 0).trim();
        if path_str.is_empty() {
            return Err(RpcError::new("InvalidArgument", "PEX file path is required"));
        }
        let target_path = Path::new(path_str);
        self.validate_pex_read_path(target_path)?;
        let assembly = bool_arg(args, 1);
        let lib = self.require_library()?;
        let res = lib
            .decompile_pex_file(target_path, assembly)
            .map_err(|e| RpcError::new("PexDecompileFailed", e.to_string()))?;
        Ok(json!({
            "path": res.path,
            "assemblyMode": res.assembly_mode,
            "pex": pex_summary_json(&res.pex),
            "output": res.output,
        }))
    }
}

impl PapyrusTarget {
    fn invoke_quests(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "ListQuests" => self.list_quests(string_arg(args, 0)),
            "GetQuestStructure" => self.get_quest_structure(string_arg(args, 0)),
            "GetQuestProperties" => self.get_quest_properties(string_arg(args, 0)),
            "GetQuestDialogueSummary" => self.get_quest_dialogue_summary(string_arg(args, 0)),
            "CompilePapyrusSource" => self.compile_papyrus_source(args),
            "DecompilePexFile" => self.decompile_pex_file(args),
            _ => return None,
        })
    }

    fn invoke_analysis(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        if let Some(query) = offset_query(method) {
            return Some(self.query_at(query, args));
        }
        Some(match method {
            "Check" => self.check_script(args),
            "Analyze" => self.analyze_script(args),
            "Rename" => self.rename_symbol(args),
            "WorkspaceSymbols" => self.workspace_symbols(args),
            "LookupFunction" => self.lookup_function(args),
            "LookupScriptInfo" => self.lookup_script_info(args),
            "FindText" => self.find_text(args),
            "CancelFindText" => self.cancel_find_text(args),
            _ => return None,
        })
    }

    fn invoke_files(&self, method: &str, args: &[Value]) -> Option<Result<Value, RpcError>> {
        Some(match method {
            "Compile" => self.compile_script(args),
            "Decompile" => self.decompile_script(args),
            "ReadScript" => self.read_script(args),
            "WriteScript" => self.write_script(args),
            "OpenFolder" => self.open_folder(args),
            "StageDroppedFile" => self.stage_dropped_file(args),
            "BrowseForFile" => dialog_result(self.dialogs.pick_file(
                non_empty(string_arg(args, 0)).or(Some("Open file")),
                non_empty(string_arg(args, 1)),
                None,
            )),
            "BrowseForFolder" => dialog_result(self.dialogs.pick_folder(
                non_empty(string_arg(args, 0)).or(Some("Select folder")),
                None,
            )),
            _ => return None,
        })
    }
}

fn offset_query(method: &str) -> Option<PapyrusOffsetQuery> {
    Some(match method {
        "SymbolAt" => PapyrusOffsetQuery::SymbolAt,
        "Complete" => PapyrusOffsetQuery::Completion,
        "SignatureHelp" => PapyrusOffsetQuery::SignatureHelp,
        "CheckText" => PapyrusOffsetQuery::CheckText,
        "References" => PapyrusOffsetQuery::References,
        _ => return None,
    })
}

impl RpcTarget for PapyrusTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        self.invoke_quests(method, args)
            .or_else(|| self.invoke_analysis(method, args))
            .or_else(|| self.invoke_files(method, args))
            .unwrap_or_else(|| Err(RpcError::unknown_method("papyrus", method)))
    }
}

fn matches_quest_filter(quest: &QuestSummary, needle: &str) -> bool {
    if needle.is_empty() {
        return true;
    }
    quest.form_key.to_ascii_lowercase().contains(needle)
        || quest.editor_id.to_ascii_lowercase().contains(needle)
        || quest.name.to_ascii_lowercase().contains(needle)
        || quest.plugin.to_ascii_lowercase().contains(needle)
}

fn quest_summary_json(q: &QuestSummary) -> Value {
    json!({
        "formKey": q.form_key,
        "plugin": q.plugin,
        "localId": q.local_id,
        "editorId": q.editor_id,
        "name": q.name,
        "sourcePlugin": q.source_plugin,
        "startGameEnabled": q.start_game_enabled,
        "stageCount": q.stage_count,
        "objectiveCount": q.objective_count,
        "aliasCount": q.alias_count,
    })
}

pub(crate) fn quest_structure_json(s: &QuestStructureInfo) -> Value {
    let stages: Vec<Value> = s
        .stages
        .iter()
        .map(|st| {
            let logs: Vec<Value> = st
                .logs
                .iter()
                .map(|l| {
                    json!({
                        "flags": l.flags,
                        "text": l.text,
                        "stringId": l.string_id,
                        "note": l.note,
                    })
                })
                .collect();
            json!({
                "index": st.index,
                "flags": st.flags,
                "isStartupStage": st.is_startup_stage,
                "logs": logs,
            })
        })
        .collect();

    let objectives: Vec<Value> = s
        .objectives
        .iter()
        .map(|o| {
            let targets: Vec<Value> = o
                .targets
                .iter()
                .map(|t| {
                    json!({
                        "alias": t.alias,
                        "flags": t.flags,
                        "keyword": t.keyword,
                    })
                })
                .collect();
            json!({
                "index": o.index,
                "flags": o.flags,
                "text": o.text,
                "stringId": o.string_id,
                "targets": targets,
            })
        })
        .collect();

    let aliases: Vec<Value> = s
        .aliases
        .iter()
        .map(|a| {
            let mut row = json!({
                "id": a.id,
                "kind": a.kind,
                "name": a.name,
                "flags": a.flags,
                "fillType": a.fill_type,
                "fillSupported": a.fill_supported,
                "target": a.target,
                "secondaryTarget": a.secondary_target,
                "displayName": a.display_name,
                "packageCount": a.package_count,
                "linkCount": a.link_count,
            });
            if a.kind == "Collection" {
                row["entries"] = json!([{ "id": a.id, "maxInitialFillCount": a.max_initial_fill_count }]);
            }
            row
        })
        .collect();

    json!({
        "formKey": s.form_key,
        "editorId": s.editor_id,
        "name": s.name,
        "sourcePlugin": s.source_plugin,
        "stagesSupported": s.stages_supported,
        "objectivesSupported": s.objectives_supported,
        "aliasesSupported": s.aliases_supported,
        "stages": stages,
        "objectives": objectives,
        "aliases": aliases,
        "conditionCount": s.condition_count,
        "unsupportedCount": s.unsupported_count,
    })
}

fn quest_property_json(p: &QuestPropertyInfo) -> Value {
    json!({
        "owner": p.owner,
        "alias": p.alias,
        "script": p.script,
        "name": p.name,
        "propertyType": p.property_type,
        "flags": p.flags,
        "valueSummary": p.value_summary,
        "elementCount": p.element_count,
        "structCount": p.struct_count,
    })
}

fn quest_dialogue_json(d: &QuestDialogueSummary) -> Value {
    let topics: Vec<Value> = d
        .topics
        .iter()
        .map(|t| {
            json!({
                "formKey": t.form_key,
                "editorId": t.editor_id,
                "category": t.category,
                "subtype": t.subtype,
                "subtypeName": t.subtype_name,
                "infoCount": t.info_count,
                "branch": t.branch,
            })
        })
        .collect();
    let scenes: Vec<Value> = d
        .scenes
        .iter()
        .map(|sc| {
            json!({
                "formKey": sc.form_key,
                "editorId": sc.editor_id,
                "flags": sc.flags,
                "phaseCount": sc.phase_count,
                "actorCount": sc.actor_count,
                "actionCount": sc.action_count,
            })
        })
        .collect();
    json!({
        "questKey": d.quest_key,
        "topics": topics,
        "scenes": scenes,
    })
}

fn pex_summary_json(pex: &PexSummary) -> Value {
    let objects: Vec<Value> = pex
        .objects
        .iter()
        .map(|o| {
            json!({
                "name": o.name,
                "parentName": o.parent_name,
            })
        })
        .collect();
    json!({
        "majorVersion": pex.major_version,
        "minorVersion": pex.minor_version,
        "gameId": pex.game_id,
        "compilationTime": pex.compilation_time,
        "stringCount": pex.string_count,
        "objectCount": pex.object_count,
        "objects": objects,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn make_target() -> PapyrusTarget {
        let runtime = RadicleRuntime::without_library();
        let settings = Arc::new(RwLock::new(Settings::default()));
        PapyrusTarget::new(runtime, settings)
    }

    #[test]
    fn list_quests_and_structure_require_loaded_environment() {
        let target = make_target();
        let sample_key = format!("{:06X}:SampleMaster.esm", 0x800u32);
        let err = target.invoke("ListQuests", &[]).unwrap_err();
        assert_eq!(err.kind, "EnvironmentNotLoaded");

        let err2 = target
            .invoke("GetQuestStructure", &[json!(sample_key)])
            .unwrap_err();
        assert_eq!(err2.kind, "EnvironmentNotLoaded");

        let err3 = target
            .invoke("GetQuestProperties", &[json!(sample_key)])
            .unwrap_err();
        assert_eq!(err3.kind, "EnvironmentNotLoaded");

        let err4 = target
            .invoke("GetQuestDialogueSummary", &[json!(sample_key)])
            .unwrap_err();
        assert_eq!(err4.kind, "EnvironmentNotLoaded");
    }

    #[test]
    fn compile_and_decompile_validate_args_and_require_radicle() {
        let target = make_target();

        let empty_src = target.invoke("CompilePapyrusSource", &[json!("   ")]).unwrap_err();
        assert_eq!(empty_src.kind, "InvalidArgument");

        let no_lib = target
            .invoke("CompilePapyrusSource", &[json!("Scriptname Foo extends Quest")])
            .unwrap_err();
        assert_eq!(no_lib.kind, "RadicleUnavailable");

        let empty_path = target.invoke("DecompilePexFile", &[json!("")]).unwrap_err();
        assert_eq!(empty_path.kind, "InvalidArgument");

        let unconfigured = target
            .invoke("DecompilePexFile", &[json!("C:/Scripts/Foo.pex"), json!(false)])
            .unwrap_err();
        assert_eq!(unconfigured.kind, "PathNotAllowed");

        let unknown = target.invoke("NotAMethod", &[]).unwrap_err();
        assert_eq!(unknown.kind, "UnknownMethod");
    }

    #[test]
    fn decompile_pex_file_rejects_paths_outside_configured_roots() {
        let temp = tempfile::tempdir().unwrap();
        let allowed_root = temp.path().join("Data");
        let outside_root = temp.path().join("Outside");
        std::fs::create_dir_all(allowed_root.join("Scripts")).unwrap();
        std::fs::create_dir_all(&outside_root).unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut cfg = Settings::default();
        cfg.data_folder = allowed_root.to_string_lossy().into_owned();
        let target = PapyrusTarget::new(runtime, Arc::new(RwLock::new(cfg)));

        let outside_path = outside_root.join("Secret.pex");
        let err_outside = target
            .invoke(
                "DecompilePexFile",
                &[json!(outside_path.to_string_lossy().as_ref()), json!(false)],
            )
            .unwrap_err();
        assert_eq!(err_outside.kind, "PathNotAllowed");

        let traversal = allowed_root.join("Scripts").join("..").join("..").join("Outside").join("Secret.pex");
        let err_traversal = target
            .invoke(
                "DecompilePexFile",
                &[json!(traversal.to_string_lossy().as_ref()), json!(false)],
            )
            .unwrap_err();
        assert_eq!(err_traversal.kind, "PathNotAllowed");

        let allowed_file = allowed_root.join("Scripts").join("Sample.pex");
        let err_allowed = target
            .invoke(
                "DecompilePexFile",
                &[json!(allowed_file.to_string_lossy().as_ref()), json!(false)],
            )
            .unwrap_err();
        assert_eq!(err_allowed.kind, "RadicleUnavailable");
    }

    #[test]
    fn open_folder_reaches_the_previs_output_folder() {
        let temp = tempfile::tempdir().unwrap();
        let mut cfg = Settings::default();
        cfg.previs_output_folder = temp.path().to_string_lossy().into_owned();
        let target = PapyrusTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(cfg)));

        let missing = temp.path().join("missing");
        let reply = target
            .invoke("OpenFolder", &[json!(missing.to_string_lossy().as_ref())])
            .unwrap();
        assert!(reply.as_str().is_some_and(|text| text.starts_with("Folder not found: ")), "{reply}");
        assert!(!target.allowed_pex_roots().contains(&temp.path().to_path_buf()));
    }
}
