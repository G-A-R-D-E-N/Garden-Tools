use std::sync::Arc;

use radicle_ffi::dialogue::{
    DialogueBranchSpec, DialogueInfoSpec, DialogueResponseSpec, DialogueTopicSpec, DIALOGUE_PATCH_FLAGS,
    DIALOGUE_PATCH_RESET_TIME, DIALOGUE_PATCH_RESPONSES,
};
use radicle_ffi::quest::{QuestAliasInput, QuestText, NAME_ABSENT, NAME_INLINE, NAME_STRING_ID};
use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::{PluginHandle, RadicleLibrary};
use serde_json::{json, Map, Value};


use crate::papyrus_target::quest_structure_json;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::workspace_session::parse_form_key;
use crate::workspace_target::WorkspaceTarget;

pub struct QuestTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) workspace: Arc<WorkspaceTarget>,
}

pub(crate) type Link = Option<(u32, String)>;

pub(crate) fn invalid(msg: impl Into<String>) -> RpcError {
    RpcError::new("InvalidArgument", msg.into())
}

fn num(args: &[Value], index: usize, name: &str) -> Result<i64, RpcError> {
    args.get(index)
        .and_then(Value::as_i64)
        .ok_or_else(|| invalid(format!("Argument {index} ({name}) must be an integer")))
}

pub(crate) fn unum<T: TryFrom<i64>>(args: &[Value], index: usize, name: &str) -> Result<T, RpcError> {
    T::try_from(num(args, index, name)?).map_err(|_| invalid(format!("Argument {index} ({name}) is out of range")))
}

fn opt_num(args: &[Value], index: usize) -> Option<i64> {
    args.get(index).and_then(Value::as_i64)
}

pub(crate) fn opt_unum<T: TryFrom<i64> + Default>(args: &[Value], index: usize, name: &str) -> Result<T, RpcError> {
    opt_num(args, index).map_or(Ok(T::default()), |v| {
        T::try_from(v).map_err(|_| invalid(format!("Argument {index} ({name}) is out of range")))
    })
}

pub(crate) fn spec_num<T: TryFrom<i64>>(spec: &Map<String, Value>, key: &str, default: T) -> Result<T, RpcError> {
    n(spec, key).map_or(Ok(default), |v| {
        T::try_from(v).map_err(|_| invalid(format!("spec.{key} is out of range")))
    })
}

pub(crate) fn spec_unum<T: TryFrom<i64> + Default>(spec: &Map<String, Value>, key: &str) -> Result<T, RpcError> {
    spec_num(spec, key, T::default())
}

pub(crate) fn spec_opt<T: TryFrom<i64>>(spec: &Map<String, Value>, key: &str) -> Result<Option<T>, RpcError> {
    n(spec, key)
        .map(|v| T::try_from(v).map_err(|_| invalid(format!("spec.{key} is out of range"))))
        .transpose()
}

fn row_num<T: TryFrom<i64>>(row: Option<&Map<String, Value>>, key: &str, default: T) -> Result<T, RpcError> {
    match row {
        Some(m) => spec_num(m, key, default),
        None => Ok(default),
    }
}

pub(crate) fn opt_index(args: &[Value], index: usize, name: &str) -> Result<Option<usize>, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(None),
        Some(_) => unum(args, index, name).map(Some),
    }
}

pub(crate) fn text(args: &[Value], index: usize, name: &str) -> Result<String, RpcError> {
    let value = string_arg(args, index).trim();
    if value.is_empty() {
        return Err(invalid(format!("Argument {index} ({name}) is required")));
    }
    Ok(value.to_string())
}

pub(crate) fn spec_arg(args: &[Value], index: usize) -> Result<Map<String, Value>, RpcError> {
    match args.get(index) {
        None | Some(Value::Null) => Ok(Map::new()),
        Some(Value::Object(map)) => Ok(map.clone()),
        Some(Value::String(raw)) if raw.trim().is_empty() => Ok(Map::new()),
        Some(Value::String(raw)) => match serde_json::from_str::<Value>(raw) {
            Ok(Value::Object(map)) => Ok(map),
            _ => Err(invalid(format!("Argument {index} must be a JSON object"))),
        },
        _ => Err(invalid(format!("Argument {index} must be a JSON object"))),
    }
}

pub(crate) fn s<'a>(spec: &'a Map<String, Value>, key: &str) -> Option<&'a str> {
    spec.get(key).and_then(Value::as_str)
}

fn n(spec: &Map<String, Value>, key: &str) -> Option<i64> {
    spec.get(key).and_then(Value::as_i64)
}

pub(crate) fn link(spec: &Map<String, Value>, key: &str) -> Result<Link, RpcError> {
    match spec.get(key) {
        None | Some(Value::Null) => Ok(None),
        Some(Value::String(raw)) if raw.trim().is_empty() => Ok(None),
        Some(Value::String(raw)) => parse_form_key(raw.trim()).map(Some),
        Some(_) => Err(invalid(format!("spec.{key} must be a form key string"))),
    }
}

pub(crate) fn as_ref(link: &Link) -> Option<FormKeyRef<'_>> {
    link.as_ref().map(|(id, plugin)| FormKeyRef {
        plugin,
        local_id: *id,
    })
}

fn quest_text(spec: &Map<String, Value>) -> QuestText<'_> {
    let id = n(spec, "stringId").and_then(|v| u32::try_from(v).ok());
    // Constraint: a read localized entry carries both a STR# text and its id; only the id can be written back.
    match (s(spec, "text"), id) {
        (_, Some(id)) => QuestText { kind: NAME_STRING_ID, text: None, string_id: id },
        (Some(t), None) => QuestText { kind: NAME_INLINE, text: Some(t), string_id: 0 },
        _ => QuestText { kind: NAME_ABSENT, text: None, string_id: 0 },
    }
}

fn add_log_tokens(structure: &mut Value, tokens: &str) {
    let Ok(tokens) = serde_json::from_str::<Value>(tokens) else { return };
    let Some(stages) = structure.get_mut("stages").and_then(Value::as_array_mut) else { return };
    for (stage, read) in stages.iter_mut().zip(tokens["stages"].as_array().into_iter().flatten()) {
        let Some(logs) = stage.get_mut("logs").and_then(Value::as_array_mut) else { continue };
        for (log, token) in logs.iter_mut().zip(read["logs"].as_array().into_iter().flatten()) {
            log["native"] = token.clone();
        }
    }
}

pub(crate) fn finite_f32(value: f64) -> Option<f32> {
    let narrowed = value as f32;
    narrowed.is_finite().then_some(narrowed)
}

pub(crate) fn failed(err: impl std::fmt::Display) -> String {
    err.to_string()
}

fn key_list(args: &[Value], index: usize) -> Result<Vec<(u32, String)>, RpcError> {
    args.get(index)
        .and_then(Value::as_array)
        .ok_or_else(|| invalid(format!("Argument {index} must be an array of form keys")))?
        .iter()
        .map(|v| parse_form_key(v.as_str().unwrap_or("")))
        .collect()
}

pub(crate) fn refs(keys: &[(u32, String)]) -> Vec<FormKeyRef<'_>> {
    keys.iter().map(|(id, plugin)| FormKeyRef { plugin, local_id: *id }).collect()
}

impl QuestTarget {
    pub fn new(runtime: RadicleRuntime, workspace: Arc<WorkspaceTarget>) -> Self {
        Self { runtime, workspace }
    }

    pub(crate) fn lib(&self) -> Result<&RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new("RadicleUnavailable", "radicle.dll is not loaded; pass --radicle-dll or set RADICLE_DLL_PATH")
        })
    }

    pub(crate) fn with_key<F>(&self, args: &[Value], kind: &str, op: F) -> Result<Value, RpcError>
    where
        F: FnOnce(&mut PluginHandle, FormKeyRef<'_>) -> Result<Value, String>,
    {
        let plugin = text(args, 0, "plugin")?;
        let (local_id, owner) = parse_form_key(&text(args, 1, "formKey")?)?;
        let lib = self.lib()?;
        let (result, mut status) = self
            .workspace
            .edit_open_plugin(lib, &plugin, kind, |p| op(p, FormKeyRef { plugin: &owner, local_id }))?;
        if let Some(obj) = status.as_object_mut() {
            obj.insert("ok".to_string(), Value::Bool(true));
            if let Value::Object(extra) = result {
                obj.extend(extra);
            }
        }
        Ok(status)
    }

    pub(crate) fn unit<E: std::fmt::Display, F>(&self, args: &[Value], kind: &str, op: F) -> Result<Value, RpcError>
    where
        F: FnOnce(&mut PluginHandle, FormKeyRef<'_>) -> Result<(), E>,
    {
        self.with_key(args, kind, |p, k| op(p, k).map(|()| json!({})).map_err(failed))
    }

    fn quest_alias(&self, args: &[Value], replace: bool) -> Result<Value, RpcError> {
        let spec = spec_arg(args, 2)?;
        let (target, secondary) = (link(&spec, "target")?, link(&spec, "secondaryTarget")?);
        let entries = match spec.get("collectionEntries") {
            None | Some(Value::Null) => Vec::new(),
            Some(Value::Array(rows)) => rows
                .iter()
                .map(|r| {
                    let obj = r
                        .as_object()
                        .ok_or_else(|| invalid("spec.collectionEntries entries must be objects"))?;
                    let id = obj
                        .get("id")
                        .and_then(Value::as_u64)
                        .and_then(|v| u32::try_from(v).ok())
                        .ok_or_else(|| invalid("spec.collectionEntries[].id must be a 32-bit unsigned integer"))?;
                    let max = match obj.get("maxInitialFillCount") {
                        None | Some(Value::Null) => None,
                        Some(v) => Some(
                            v.as_u64()
                                .and_then(|n| u8::try_from(n).ok())
                                .ok_or_else(|| invalid("spec.collectionEntries[].maxInitialFillCount must be a byte"))?,
                        ),
                    };
                    Ok((id, max))
                })
                .collect::<Result<Vec<_>, RpcError>>()?,
            Some(_) => return Err(invalid("spec.collectionEntries must be an array")),
        };
        let input = QuestAliasInput {
            kind: spec_unum(&spec, "kind")?,
            id: n(&spec, "id").and_then(|v| u32::try_from(v).ok()).ok_or_else(|| invalid("spec.id is required"))?,
            name: s(&spec, "name").unwrap_or(""),
            flags: spec_unum(&spec, "flags")?,
            force_into_alias: spec_opt(&spec, "forceIntoAlias")?,
            closest_to_alias: spec_opt(&spec, "closestToAlias")?,
            fill_type: spec_unum(&spec, "fillType")?,
            target: as_ref(&target),
            secondary_target: as_ref(&secondary),
            fill_alias: spec_opt(&spec, "fillAlias")?,
            create_mode: spec_unum(&spec, "createMode")?,
            level: spec_unum(&spec, "level")?,
            near_type: spec_unum(&spec, "nearType")?,
            event: spec_unum(&spec, "event")?,
            event_data: spec_unum(&spec, "eventData")?,
            collection_entries: entries,
        };
        self.unit(args, "QuestAliasFailed", |p, k| {
            if replace {
                p.replace_quest_alias(k, &input)
            } else {
                p.add_quest_alias(k, &input)
            }
        })
    }

    pub(crate) fn created(
        &self,
        args: &[Value],
        kind: &str,
        make: impl FnOnce(&mut PluginHandle, FormKeyRef<'_>) -> radicle_ffi::Result<String>,
    ) -> Result<Value, RpcError> {
        self.with_key(args, kind, |p, k| make(p, k).map(|key| json!({ "formKey": key })).map_err(failed))
    }

    fn info_links(spec: &Map<String, Value>) -> Result<Vec<(Link, Link)>, RpcError> {
        spec.get("responses")
            .and_then(Value::as_array)
            .map_or(&[][..], Vec::as_slice)
            .iter()
            .map(|row| {
                let m = row
                    .as_object()
                    .ok_or_else(|| invalid("spec.responses entries must be objects"))?;
                Ok((link(m, "emotion")?, link(m, "sound")?))
            })
            .collect()
    }

    fn patch_mask(spec: &Map<String, Value>) -> Result<u32, RpcError> {
        let members: [(&str, u32, fn(&Value) -> bool); 3] = [
            ("flags", DIALOGUE_PATCH_FLAGS, Value::is_i64),
            ("resetTimeEncoded", DIALOGUE_PATCH_RESET_TIME, Value::is_i64),
            ("responses", DIALOGUE_PATCH_RESPONSES, Value::is_array),
        ];
        let mut present = 0;
        for (key, bit, fits) in members {
            match spec.get(key) {
                None | Some(Value::Null) => {}
                Some(value) if fits(value) => present |= bit,
                Some(_) => return Err(invalid(format!("spec.{key} has the wrong type"))),
            }
        }
        Ok(present)
    }

    fn info_spec<'a>(spec: &'a Map<String, Value>, links: &'a [(Link, Link)]) -> Result<DialogueInfoSpec<'a>, RpcError> {
        let rows = spec.get("responses").and_then(Value::as_array).map_or(&[][..], Vec::as_slice);
        let responses = rows
            .iter()
            .zip(links)
            .map(|(row, (emotion, sound))| {
                let r = row
                    .as_object()
                    .ok_or_else(|| invalid("spec.responses entries must be objects"))?;
                let text = match r.get("text") {
                    None | Some(Value::Null) => "",
                    Some(Value::String(v)) => v.as_str(),
                    Some(_) => return Err(invalid("spec.responses[].text must be a string")),
                };
                let script_notes = match r.get("scriptNotes") {
                    None | Some(Value::Null) => None,
                    Some(Value::String(v)) => Some(v.as_str()),
                    Some(_) => return Err(invalid("spec.responses[].scriptNotes must be a string")),
                };
                Ok(DialogueResponseSpec {
                    text,
                    script_notes,
                    emotion: as_ref(emotion),
                    sound: as_ref(sound),
                    number: row_num(Some(r), "number", 1u8)?,
                    interrupt_percent: row_num(Some(r), "interruptPercent", 0u16)?,
                    camera_target_alias: row_num(Some(r), "cameraTargetAlias", -1i32)?,
                    camera_location_alias: row_num(Some(r), "cameraLocationAlias", -1i32)?,
                })
            })
            .collect::<Result<Vec<_>, RpcError>>()?;
        Ok(DialogueInfoSpec {
            flags: spec_unum(spec, "flags")?,
            reset_time_encoded: spec_unum(spec, "resetTimeEncoded")?,
            responses,
        })
    }

    fn structure(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = text(args, 0, "plugin")?;
        let (local_id, owner) = parse_form_key(&text(args, 1, "formKey")?)?;
        let form_key = format!("{local_id:06X}:{owner}");
        let key = FormKeyRef { plugin: &owner, local_id };
        match self.workspace.read_open_plugin(&plugin, |p| {
            let info = p.quest_structure(&form_key).map_err(failed)?;
            Ok((info, p.quest_log_tokens(key).ok()))
        }) {
            Ok((info, tokens)) => {
                let mut value = quest_structure_json(&info);
                if let Some(tokens) = tokens {
                    add_log_tokens(&mut value, &tokens);
                }
                Ok(self.with_names(value, &form_key))
            }
            Err(err) if err.kind == "PluginNotOpen" => {
                let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
                let Some(env) = guard.env.as_ref() else {
                    return Err(err);
                };
                let info = env
                    .quest_structure(&form_key)
                    .map_err(|e| RpcError::new("QuestStructureFailed", e.to_string()))?;
                drop(guard);
                let mut value = self.with_names(quest_structure_json(&info), &form_key);
                if let Some(obj) = value.as_object_mut() {
                    obj.insert("readOnly".to_string(), Value::Bool(true));
                }
                Ok(value)
            }
            Err(err) => Err(err),
        }
    }

    fn slice(&self, args: &[Value], field: &str) -> Result<Value, RpcError> {
        Ok(self.structure(args)?.get(field).cloned().unwrap_or(Value::Null))
    }

    fn stage_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "AddQuestStage" => {
                let (i, fl): (u16, u8) = (unum(args, 2, "index")?, opt_unum(args, 3, "flags")?);
                self.unit(args, "QuestStageFailed", |p, k| p.add_quest_stage(k, i, fl))
            }
            "SetQuestStageFlags" => {
                let (i, fl): (u16, u8) = (unum(args, 2, "index")?, unum(args, 3, "flags")?);
                self.unit(args, "QuestStageFailed", |p, k| p.set_quest_stage_flags(k, i, fl))
            }
            "RemoveQuestStage" => {
                let i: u16 = unum(args, 2, "index")?;
                self.unit(args, "QuestStageFailed", |p, k| p.remove_quest_stage(k, i))
            }
            "ReorderQuestStage" => {
                let (i, to): (u16, usize) = (unum(args, 2, "index")?, unum(args, 3, "to")?);
                self.unit(args, "QuestStageFailed", |p, k| p.reorder_quest_stage(k, i, to))
            }
            _ => self.log_entry_edit(method == "SetQuestLogEntry", args),
        }
    }

    fn log_entry_edit(&self, set: bool, args: &[Value]) -> Result<Value, RpcError> {
        let stage: u16 = unum(args, 2, "stage")?;
        let log: usize = if set { unum(args, 3, "logIndex")? } else { 0 };
        let spec = spec_arg(args, if set { 4 } else { 3 })?;
        let flags: u8 = spec_unum(&spec, "flags")?;
        self.unit(args, "QuestLogFailed", |p, k| {
            if set {
                p.set_quest_log_entry(k, stage, log, flags, quest_text(&spec), s(&spec, "note"))
            } else {
                p.add_quest_log_entry(k, stage, flags, quest_text(&spec), s(&spec, "note"))
            }
        })
    }

    fn objective_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "AddQuestObjective" | "SetQuestObjective" => {
                let i: u16 = unum(args, 2, "index")?;
                let spec = spec_arg(args, 3)?;
                let flags: u32 = spec_unum(&spec, "flags")?;
                let add = method == "AddQuestObjective";
                self.unit(args, "QuestObjectiveFailed", |p, k| {
                    if add {
                        p.add_quest_objective(k, i, flags, quest_text(&spec))
                    } else {
                        p.set_quest_objective(k, i, flags, quest_text(&spec))
                    }
                })
            }
            "RemoveQuestObjective" => {
                let i: u16 = unum(args, 2, "index")?;
                self.unit(args, "QuestObjectiveFailed", |p, k| p.remove_quest_objective(k, i))
            }
            "ReorderQuestObjective" => {
                let (i, to): (u16, usize) = (unum(args, 2, "index")?, unum(args, 3, "to")?);
                self.unit(args, "QuestObjectiveFailed", |p, k| p.reorder_quest_objective(k, i, to))
            }
            "RemoveQuestObjectiveTarget" => {
                let (obj, t): (u16, usize) = (unum(args, 2, "objectiveIndex")?, unum(args, 3, "targetIndex")?);
                self.unit(args, "QuestTargetFailed", |p, k| p.remove_quest_objective_target(k, obj, t))
            }
            _ => self.objective_target_edit(method == "SetQuestObjectiveTarget", args),
        }
    }

    fn objective_target_edit(&self, set: bool, args: &[Value]) -> Result<Value, RpcError> {
        let obj: u16 = unum(args, 2, "objectiveIndex")?;
        let target: usize = if set { unum(args, 3, "targetIndex")? } else { 0 };
        let spec = spec_arg(args, if set { 4 } else { 3 })?;
        let kw = link(&spec, "keyword")?;
        let alias: i32 = spec_num(&spec, "alias", -1)?;
        let flags: u32 = spec_unum(&spec, "flags")?;
        self.unit(args, "QuestTargetFailed", |p, k| {
            if set {
                p.set_quest_objective_target(k, obj, target, alias, flags, as_ref(&kw))
            } else {
                p.add_quest_objective_target(k, obj, alias, flags, as_ref(&kw))
            }
        })
    }

    fn alias_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "AddQuestAlias" => self.quest_alias(args, false),
            "ReplaceQuestAlias" => self.quest_alias(args, true),
            "RemoveQuestAlias" => {
                let id: u32 = unum(args, 2, "aliasId")?;
                self.unit(args, "QuestAliasFailed", |p, k| p.remove_quest_alias(k, id))
            }
            "ReorderQuestAlias" => {
                let (id, to): (u32, usize) = (unum(args, 2, "aliasId")?, unum(args, 3, "to")?);
                self.unit(args, "QuestAliasFailed", |p, k| p.reorder_quest_alias(k, id, to))
            }
            _ => {
                let id: u32 = unum(args, 2, "aliasId")?;
                let keys = key_list(args, 3)?;
                self.unit(args, "QuestAliasFailed", |p, k| p.set_quest_alias_packages(k, id, &refs(&keys)))
            }
        }
    }

    fn read_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetQuestStages" => self.slice(args, "stages"),
            "GetQuestObjectives" => self.slice(args, "objectives"),
            "GetQuestAliases" => self.slice(args, "aliases"),
            "GetScripts" | "GetQuestScripts" => self.scripts(args),
            _ => self.structure(args),
        }
    }

    fn package_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        if method == "AddPackageProcedure" {
            let (parent, name): (usize, _) = (unum(args, 2, "parentIndex")?, text(args, 3, "procedure")?);
            return self.with_key(args, "PackageProcedureFailed", |p, k| {
                p.add_package_procedure(k, parent, &name).map(|i| json!({ "nodeIndex": i })).map_err(failed)
            });
        }
        let node: usize = unum(args, 2, "nodeIndex")?;
        self.unit(args, "PackageProcedureFailed", |p, k| p.remove_package_procedure(k, node))
    }

    fn create_branch(&self, args: &[Value]) -> Result<Value, RpcError> {
        let spec = spec_arg(args, 2)?;
        let (category, flags): (u32, u32) = (spec_unum(&spec, "category")?, spec_unum(&spec, "flags")?);
        self.created(args, "CreateDialogueBranchFailed", |p, k| {
            p.create_dialogue_branch(k, DialogueBranchSpec { editor_id: s(&spec, "editorId").unwrap_or(""), category, flags })
        })
    }

    fn create_topic(&self, args: &[Value]) -> Result<Value, RpcError> {
        let spec = spec_arg(args, 2)?;
        let (branch, keyword) = (link(&spec, "branch")?, link(&spec, "keyword")?);
        let (topic_flags, category, subtype): (u8, u8, u16) =
            (spec_unum(&spec, "topicFlags")?, spec_unum(&spec, "category")?, spec_unum(&spec, "subtype")?);
        let priority = finite_f32(spec.get("priority").and_then(Value::as_f64).unwrap_or(50.0))
            .ok_or_else(|| invalid("spec.priority is out of range"))?;
        self.created(args, "CreateDialogueTopicFailed", |p, k| {
            p.create_dialogue_topic(
                k,
                DialogueTopicSpec {
                    editor_id: s(&spec, "editorId").unwrap_or(""),
                    name: s(&spec, "name").unwrap_or(""),
                    priority,
                    branch: as_ref(&branch),
                    keyword: as_ref(&keyword),
                    topic_flags,
                    category,
                    subtype,
                    subtype_name: s(&spec, "subtypeName"),
                },
            )
        })
    }

    fn dialogue_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "CreateDialogueBranch" => self.create_branch(args),
            "CreateDialogueTopic" => self.create_topic(args),
            "SetDialogueBranchStart" => {
                let (tid, towner) = parse_form_key(&text(args, 2, "topicFormKey")?)?;
                self.unit(args, "SetDialogueBranchStartFailed", |p, k| {
                    p.set_dialogue_branch_start(k, FormKeyRef { plugin: &towner, local_id: tid })
                })
            }
            "CreateInfo" | "SetInfo" => {
                let spec = spec_arg(args, 2)?;
                let create = method == "CreateInfo";
                let present = if create { 0 } else { Self::patch_mask(&spec)? };
                let links = Self::info_links(&spec)?;
                let info = Self::info_spec(&spec, &links)?;
                self.with_key(args, "DialogueInfoFailed", |p, k| {
                    if create {
                        p.create_dialogue_info(k, &info).map(|key| json!({ "formKey": key })).map_err(failed)
                    } else {
                        p.patch_dialogue_info(k, &info, present).map(|()| json!({})).map_err(failed)
                    }
                })
            }
            _ => self.unit(args, "DialogueInfoFailed", |p, k| p.remove_dialogue_info(k)),
        }
    }

}

const READ_METHODS: &[&str] = &["GetQuestStructure", "GetQuestStages", "GetQuestObjectives", "GetQuestAliases", "GetScripts", "GetQuestScripts"];
const SCRIPT_METHODS: &[&str] =
    &["AddVmad", "AddScript", "RemoveScript", "AddScriptProperty", "RemoveScriptProperty", "SetScriptValue"];
const FRAGMENT_METHODS: &[&str] = &[
    "SetInfoFragment", "AddInfoFragment", "RemoveInfoFragment", "RemoveVmadFragment", "BootstrapVmadFragment",
    "SetScenePhaseFragment", "AddScenePhaseFragment", "RemoveScenePhaseFragment", "SetQuestVmadFragment",
    "AddQuestVmadFragment", "RemoveQuestFragment",
];
const STAGE_METHODS: &[&str] =
    &["AddQuestStage", "SetQuestStageFlags", "RemoveQuestStage", "ReorderQuestStage", "AddQuestLogEntry", "SetQuestLogEntry"];
const OBJECTIVE_METHODS: &[&str] = &[
    "AddQuestObjective", "SetQuestObjective", "RemoveQuestObjective", "ReorderQuestObjective", "AddQuestObjectiveTarget",
    "SetQuestObjectiveTarget", "RemoveQuestObjectiveTarget",
];
const ALIAS_METHODS: &[&str] =
    &["AddQuestAlias", "ReplaceQuestAlias", "RemoveQuestAlias", "ReorderQuestAlias", "SetQuestAliasPackages"];
const PACKAGE_METHODS: &[&str] = &["AddPackageProcedure", "RemovePackageProcedure"];
const DIALOGUE_METHODS: &[&str] =
    &["CreateDialogueBranch", "CreateDialogueTopic", "SetDialogueBranchStart", "CreateInfo", "SetInfo", "RemoveInfo"];
const SCENE_METHODS: &[&str] = &[
    "CreateScene", "SetScene", "AddScenePhase", "SetScenePhase", "RemoveScenePhase", "AddSceneActor", "SetSceneActor",
    "RemoveSceneActor", "AddSceneAction", "SetSceneAction", "RemoveSceneAction", "MoveScenePhase", "MoveSceneAction",
];
const LIST_METHODS: &[&str] = &["SetQuestStages", "SetQuestObjectives", "SetQuestAliases"];
const CONDITION_METHODS: &[&str] = &[
    "GetConditionsAt",
    "SetConditionsAt",
    "GetConditionFunctions",
    "GetConditionRunOnTypes",
    "GetConditionFunctionParams",
    "CheckQuest",
    "GetQuestScript",
];

type Handler = fn(&QuestTarget, &str, &[Value]) -> Result<Value, RpcError>;

const HANDLERS: &[(&[&str], Handler)] = &[
    (READ_METHODS, QuestTarget::read_edit),
    (SCRIPT_METHODS, QuestTarget::script_edit),
    (FRAGMENT_METHODS, QuestTarget::fragment_edit),
    (STAGE_METHODS, QuestTarget::stage_edit),
    (OBJECTIVE_METHODS, QuestTarget::objective_edit),
    (ALIAS_METHODS, QuestTarget::alias_edit),
    (PACKAGE_METHODS, QuestTarget::package_edit),
    (DIALOGUE_METHODS, QuestTarget::dialogue_edit),
    (SCENE_METHODS, QuestTarget::scene_edit),
    (LIST_METHODS, QuestTarget::list_write),
    (CONDITION_METHODS, QuestTarget::condition_call),
];

impl RpcTarget for QuestTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match HANDLERS.iter().find(|(names, _)| names.contains(&method)) {
            Some((_, handler)) => handler(self, method, args),
            None => self
                .env_read(method, args)
                .unwrap_or_else(|| Err(RpcError::unknown_method("quest", method))),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::settings::Settings;
    use std::sync::RwLock;

    fn target() -> QuestTarget {
        let runtime = RadicleRuntime::without_library();
        let workspace = Arc::new(WorkspaceTarget::new(runtime.clone(), Arc::new(RwLock::new(Settings::default()))));
        QuestTarget::new(runtime, workspace)
    }

    #[test]
    fn arguments_are_validated_before_radicle_is_needed() {
        let t = target();
        let kind = |m: &str, a: &[Value]| t.invoke(m, a).unwrap_err().kind;
        assert_eq!(kind("AddQuestStage", &[]), "InvalidArgument");
        assert_eq!(kind("AddQuestStage", &[json!("Mod.esp"), json!("bad"), json!(10)]), "InvalidFormKey");
        assert_eq!(kind("AddQuestStage", &[json!("Mod.esp"), json!("000800:Mod.esp")]), "InvalidArgument");
        assert_eq!(kind("SetScriptValue", &[json!("Mod.esp"), json!("000800:Mod.esp"), json!(0), json!(0), json!([1])]), "InvalidArgument");
        assert_eq!(kind("AddQuestAlias", &[json!("Mod.esp"), json!("000800:Mod.esp"), json!({})]), "InvalidArgument");
        assert_eq!(kind("NotAMethod", &[]), "UnknownMethod");
        assert_eq!(kind("MoveScenePhase", &[json!("Mod.esp"), json!("000800:Mod.esp"), json!(0)]), "InvalidArgument");
        assert_eq!(kind("MoveSceneAction", &[json!("Mod.esp"), json!("000800:Mod.esp"), json!(0)]), "InvalidArgument");
        let base = [json!("Mod.esp"), json!("000800:Mod.esp"), json!(10)];
        let with_flags = |flags: i64| [base[0].clone(), base[1].clone(), base[2].clone(), json!(flags)];
        assert_eq!(kind("AddQuestStage", &with_flags(256)), "InvalidArgument");
        assert_eq!(kind("AddQuestStage", &with_flags(-1)), "InvalidArgument");
        assert_eq!(kind("AddQuestStage", &with_flags(255)), "RadicleUnavailable");
        assert_eq!(kind("AddQuestLogEntry", &[base[0].clone(), base[1].clone(), json!(10), json!({ "flags": 300 })]), "InvalidArgument");
    }

    #[test]
    fn spec_numbers_are_range_checked_and_set_info_members_are_typed() {
        let t = target();
        let base = [json!("Mod.esp"), json!("000800:Mod.esp")];
        let with_spec = |m: &str, spec: Value| t.invoke(m, &[base[0].clone(), base[1].clone(), spec]).unwrap_err();
        assert_eq!(with_spec("CreateDialogueTopic", json!({ "category": 300 })).kind, "InvalidArgument");
        assert_eq!(with_spec("CreateDialogueBranch", json!({ "flags": -1 })).kind, "InvalidArgument");
        assert_eq!(with_spec("CreateScene", json!({ "index": 5_000_000_000_i64 })).kind, "InvalidArgument");
        assert_eq!(with_spec("CreateInfo", json!({ "responses": [{ "number": 999 }] })).kind, "InvalidArgument");
        assert_eq!(with_spec("SetInfo", json!({ "responses": 5 })).kind, "InvalidArgument");
        assert_eq!(with_spec("SetInfo", json!({ "flags": "1" })).kind, "InvalidArgument");
        assert_eq!(with_spec("CreateDialogueTopic", json!({ "priority": 1e39 })).kind, "InvalidArgument");
        assert_eq!(with_spec("SetInfo", json!({ "flags": 1 })).kind, "RadicleUnavailable");
    }

    #[test]
    fn every_listed_method_reaches_its_handler() {
        let t = target();
        let all = [
            READ_METHODS, SCRIPT_METHODS, FRAGMENT_METHODS, STAGE_METHODS, OBJECTIVE_METHODS, ALIAS_METHODS,
            PACKAGE_METHODS, DIALOGUE_METHODS, SCENE_METHODS, LIST_METHODS, CONDITION_METHODS,
        ];
        for method in all.iter().flat_map(|list| list.iter()) {
            assert_ne!(t.invoke(method, &[]).unwrap_err().kind, "UnknownMethod", "{method}");
        }
    }

    #[test]
    fn edits_need_radicle_and_an_open_plugin() {
        let t = target();
        let args = [json!("Mod.esp"), json!("000800:Mod.esp"), json!(10)];
        assert_eq!(t.invoke("AddQuestStage", &args).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(t.invoke("GetScripts", &args[..2]).unwrap_err().kind, "PluginNotOpen");
        assert_eq!(t.invoke("GetQuestStages", &args[..2]).unwrap_err().kind, "PluginNotOpen");
    }

    #[test]
    fn a_read_back_localized_text_is_written_by_id() {
        let spec = json!({ "text": "STR#00000007", "stringId": 7 });
        let written = quest_text(spec.as_object().unwrap());
        assert_eq!((written.kind, written.string_id), (NAME_STRING_ID, 7));
    }
}
