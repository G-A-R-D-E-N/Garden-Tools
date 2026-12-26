use std::ptr;

use serde_json::{json, Map, Value};

use crate::papyrus_raw::{FnDialogueTopicGetInfo, RadicleDialogueTopicInfo, RadicleRecord, RadicleRecordInfo};
use crate::read::{
    conditions_json, cstr, cstr_json, fragment_rows, fragment_state_name, identity, items, key_json, put_key, put_text,
    signature_of, Held, ReadResult,
};
use crate::read_raw as rr;
use crate::EnvHandle;

const LINK_SLOTS: [&str; 21] = [
    "topic",
    "playSound",
    "dialogueSubtype",
    "animArchType",
    "audioOutputOverride",
    "playerPositiveResponse",
    "playerNegativeResponse",
    "playerNeutralResponse",
    "playerQuestionResponse",
    "playerPositiveDialogueSubtype",
    "playerNegativeDialogueSubtype",
    "playerNeutralDialogueSubtype",
    "playerQuestionDialogueSubtype",
    "npcPositiveResponse",
    "npcNegativeResponse",
    "npcNeutralResponse",
    "npcQuestionResponse",
    "npcPositiveDialogueSubtype",
    "npcNegativeDialogueSubtype",
    "npcNeutralDialogueSubtype",
    "npcQuestionDialogueSubtype",
];

// header: begin/end stage are raw u16 with 0xFFFF meaning unset
const STAGE_UNSET: u16 = 0xFFFF;

pub fn link_slot_name(slot: i32) -> Option<&'static str> {
    usize::try_from(slot).ok().and_then(|i| LINK_SLOTS.get(i)).copied()
}

fn put_opt(out: &mut Map<String, Value>, name: &str, present: i32, value: Value) {
    if present != 0 {
        out.insert(name.to_string(), value);
    }
}

fn binding(script: *const std::ffi::c_char, function: *const std::ffi::c_char) -> Value {
    json!({ "script": unsafe { cstr(script) }, "function": unsafe { cstr(function) } })
}

fn start_entries_json(entries: &[rr::StartEntry], info: Option<rr::FnFunctionInfo>) -> Value {
    Value::Array(
        entries
            .iter()
            .map(|e| {
                let mut row = Map::new();
                put_key(&mut row, "scene", e.scene);
                row.insert("phaseIndex".into(), json!(e.phase_index));
                put_opt(&mut row, "phaseName", e.has_phase_name, unsafe { cstr_json(e.phase_name) });
                row.insert("conditions".into(), conditions_json(e.conditions, e.condition_count, info));
                Value::Object(row)
            })
            .collect(),
    )
}

fn put_seconds(payload: &mut Map<String, Value>, target: &rr::ActionTarget, kind: u16, field: rr::FnActionSecondsField) {
    for (want_max, fallback, present, value) in [
        (1, "maxSeconds", target.has_max_seconds, target.max_seconds),
        (0, "minSeconds", target.has_min_seconds, target.min_seconds),
    ] {
        let name = unsafe { field(kind, want_max) };
        let name = if name.is_null() { fallback.to_string() } else { unsafe { cstr(name) } };
        put_opt(payload, &name, present, json!(value));
    }
}

fn payload_json(
    target: &rr::ActionTarget,
    info: Option<rr::FnFunctionInfo>,
    kind: u16,
    seconds: rr::FnActionSecondsField,
) -> Value {
    let mut payload = Map::new();
    for link in unsafe { items(target.links, target.link_count) } {
        if let Some(name) = link_slot_name(link.slot) {
            put_key(&mut payload, name, link.key);
        }
    }
    put_opt(&mut payload, "cameraFovOnPlayerCamera", target.has_camera, json!(target.camera_fov));
    put_opt(&mut payload, "cameraRateOfChange", target.has_camera, json!(target.camera_rate));
    put_seconds(&mut payload, target, kind, seconds);
    put_opt(&mut payload, "emotionType", target.has_emotion_type, json!(target.emotion_type));
    put_opt(&mut payload, "emotionValue", target.has_emotion_value, json!(target.emotion_value));
    put_opt(&mut payload, "questStage", target.has_quest_stage, json!(target.quest_stage));
    put_opt(&mut payload, "dialogueTargetActor", target.has_dialogue_target_actor, json!(target.dialogue_target_actor));
    let headtracking = unsafe { items(target.head_tracking, target.head_tracking_count) };
    if !headtracking.is_empty() {
        payload.insert("headTracking".into(), json!(headtracking));
    }
    let packages: Vec<Value> = unsafe { items(target.packages, target.package_count) }
        .iter()
        .map(|&k| unsafe { key_json(k) })
        .collect();
    if !packages.is_empty() {
        payload.insert("packages".into(), Value::Array(packages));
    }
    let entries = unsafe { items(target.start_entries, target.start_entry_count) };
    if !entries.is_empty() {
        payload.insert("startScenes".into(), start_entries_json(entries, info));
    }
    if target.end_scene_greeting != 0 {
        payload.insert("endSceneGreeting".into(), Value::Bool(true));
    }
    if target.malformed != 0 {
        payload.insert("malformed".into(), Value::Bool(true));
    }
    Value::Object(payload)
}

fn phase_json(
    index: usize,
    phase: &rr::Phase,
    frags: &rr::SceneFragments,
    info: Option<rr::FnFunctionInfo>,
    fragment_field: rr::FnPhaseFragmentField,
) -> Value {
    let mut out = Map::new();
    out.insert("index".into(), json!(index));
    if !phase.name.is_null() {
        out.insert("name".into(), unsafe { cstr_json(phase.name) });
    }
    put_opt(&mut out, "editorWidth", phase.has_editor_width, json!(phase.editor_width));
    put_opt(&mut out, "flags", phase.has_flags, json!(phase.flags));
    put_opt(&mut out, "questStageOnStart", phase.has_quest_stages, json!(phase.start_quest_stage));
    put_opt(&mut out, "questStageOnCompletion", phase.has_quest_stages, json!(phase.completion_quest_stage));
    out.insert("startConditions".into(), conditions_json(phase.start_conditions, phase.start_condition_count, info));
    out.insert(
        "completionConditions".into(),
        conditions_json(phase.completion_conditions, phase.completion_condition_count, info),
    );
    for row in unsafe { items(frags.phases, frags.phase_count) }.iter().filter(|row| row.phase_index as usize == index) {
        let name = unsafe { fragment_field(row.phase_flag) };
        if !name.is_null() {
            out.insert(unsafe { cstr(name) }, binding(row.script, row.function));
        }
    }
    Value::Object(out)
}

impl EnvHandle {
    fn condition_info(&self) -> Option<rr::FnFunctionInfo> {
        self.lib.symbol("radicle_condition_function_info").ok()
    }

    pub fn read_scene(&self, plugin: &str, form_key: &str) -> ReadResult<Value> {
        let decode: rr::FnDecode<rr::Scene> = self.lib.symbol("radicle_scene_decode")?;
        let free: rr::FnFree<rr::Scene> = self.lib.symbol("radicle_scene_free")?;
        let t_decode: rr::FnDecode<rr::SceneTargets> = self.lib.symbol("radicle_scene_targets_decode")?;
        let t_free: rr::FnFree<rr::SceneTargets> = self.lib.symbol("radicle_scene_targets_free")?;
        let f_decode: rr::FnDecode<rr::SceneFragments> = self.lib.symbol("radicle_scene_fragments_decode")?;
        let f_free: rr::FnFree<rr::SceneFragments> = self.lib.symbol("radicle_scene_fragments_free")?;
        let type_name: rr::FnActionTypeName = self.lib.symbol("radicle_scene_action_type_name")?;
        let phase_field: rr::FnPhaseFragmentField = self.lib.symbol("radicle_scene_phase_fragment_field")?;
        let seconds: rr::FnActionSecondsField = self.lib.symbol("radicle_scene_action_seconds_field")?;
        let cond = self.condition_info();
        self.with_version(plugin, form_key, "SCEN", |rec, record| {
            let scene = Held::decode(self, decode, free, rec)?;
            let targets = Held::decode(self, t_decode, t_free, rec)?;
            let frags = Held::decode(self, f_decode, f_free, rec)?;
            let (scene, targets, frags) = (scene.get(), targets.get(), frags.get());

            let mut out = Map::new();
            identity(&mut out, record);
            put_opt(&mut out, "flags", scene.has_flags, json!(scene.flags));
            let phases = unsafe { items(scene.phases, scene.phase_count) };
            out.insert(
                "phases".into(),
                Value::Array(phases.iter().enumerate().map(|(i, p)| phase_json(i, p, frags, cond, phase_field)).collect()),
            );
            out.insert(
                "actors".into(),
                Value::Array(
                    unsafe { items(scene.actors, scene.actor_count) }
                        .iter()
                        .enumerate()
                        .map(|(i, a)| json!({ "index": i, "alias": a.alias, "flags": a.flags, "behaviorFlags": a.behavior_flags }))
                        .collect(),
                ),
            );
            let target_rows = unsafe { items(targets.actions, targets.action_count) };
            let mut actions = Vec::new();
            for (i, action) in unsafe { items(scene.actions, scene.action_count) }.iter().enumerate() {
                let mut row = Map::new();
                row.insert("index".into(), json!(i));
                row.insert("type".into(), json!(action.kind));
                row.insert("typeName".into(), unsafe { cstr_json(type_name(action.kind)) });
                if !action.name.is_null() {
                    row.insert("name".into(), unsafe { cstr_json(action.name) });
                }
                put_opt(&mut row, "actorAlias", action.has_actor_alias, json!(action.actor_alias));
                put_opt(&mut row, "actionIndex", action.has_index, json!(action.index));
                put_opt(&mut row, "flags", action.has_flags, json!(action.flags));
                put_opt(&mut row, "startPhase", action.has_start_phase, json!(action.start_phase));
                put_opt(&mut row, "endPhase", action.has_end_phase, json!(action.end_phase));
                let payload = target_rows.get(i).map_or_else(|| json!({}), |t| payload_json(t, cond, action.kind, seconds));
                row.insert("payload".into(), payload);
                actions.push(Value::Object(row));
            }
            out.insert("actions".into(), Value::Array(actions));
            if frags.state == 3 {
                if !frags.script_name.is_null() {
                    out.insert("fragmentScript".into(), unsafe { cstr_json(frags.script_name) });
                }
                put_opt(&mut out, "beginFragment", frags.has_on_begin, binding(frags.on_begin.script, frags.on_begin.function));
                put_opt(&mut out, "endFragment", frags.has_on_end, binding(frags.on_end.script, frags.on_end.function));
            } else if frags.state == 2 {
                out.insert("fragmentsUnreadable".into(), unsafe { cstr_json(frags.failure) });
            }
            put_key(&mut out, "parentQuest", scene.parent_quest);
            put_key(&mut out, "templateScene", scene.template_scene);
            put_opt(&mut out, "lastActionIndex", scene.has_last_action_index, json!(scene.last_action_index));
            put_opt(&mut out, "fovOverride", scene.has_fov_override, json!(scene.fov_override));
            let mut stages = Map::new();
            put_opt(&mut stages, "begin", targets.has_quest_stages & i32::from(targets.quest_begin_stage != -1), json!(targets.quest_begin_stage));
            put_opt(&mut stages, "end", targets.has_quest_stages & i32::from(targets.quest_end_stage != -1), json!(targets.quest_end_stage));
            if !stages.is_empty() {
                out.insert("questStages".into(), Value::Object(stages));
            }
            out.insert("conditions".into(), conditions_json(scene.conditions, scene.condition_count, cond));
            out.insert(
                "unavailableFields".into(),
                json!(["sceneIndex", "notes", "cameraDistanceOverride", "dialogueDistanceOverride", "npcHeadtracking", "actions[].topics"]),
            );
            Ok(Value::Object(out))
        })
    }

    pub fn read_dialogue(&self, plugin: &str, quest_key: &str) -> ReadResult<Value> {
        let plugin_records: rr::FnPluginRecords = self.lib.symbol("radicle_env_plugin_records")?;
        let free_records: rr::FnFreeRecords = self.lib.symbol("radicle_free_record_array")?;
        let record_info: rr::FnRecordInfo = self.lib.symbol("radicle_record_get_info")?;
        let topic_info: FnDialogueTopicGetInfo = self.lib.symbol("radicle_dialogue_topic_get_info")?;
        let children: rr::FnTopicChildren = self.lib.symbol("radicle_record_topic_children")?;
        self.with_version(plugin, quest_key, "QUST", |_, quest| {
            let (quest_id, quest_plugin) = (quest.local_id, unsafe { cstr(quest.owner_plugin) });
            let mut array: *mut *const RadicleRecord = ptr::null_mut();
            let mut count = 0usize;
            self.lib
                .check_status(unsafe { plugin_records(self.raw, quest.plugin_index, &mut array, &mut count) })?;
            let mut topics = Vec::new();
            let mut branches: Vec<(String, Value)> = Vec::new();
            let mut failure = None;
            for &topic in unsafe { items(array as *const *const RadicleRecord, count) } {
                let mut rinfo = RadicleRecordInfo::default();
                if unsafe { record_info(self.raw, topic, &mut rinfo) } != 0 || signature_of(&rinfo) != "DIAL" {
                    continue;
                }
                let mut tinfo = RadicleDialogueTopicInfo::default();
                if unsafe { topic_info(self.raw, topic, &mut tinfo) } != 0 || tinfo.quest.plugin.is_null() {
                    continue;
                }
                if tinfo.quest.local_id != quest_id || !unsafe { cstr(tinfo.quest.plugin) }.eq_ignore_ascii_case(&quest_plugin) {
                    continue;
                }
                match self.topic_json(topic, &rinfo, &tinfo, record_info, children, free_records) {
                    Ok(row) => topics.push(row),
                    Err(err) => {
                        failure = Some(err);
                        break;
                    }
                }
                if let Some(branch) = unsafe { key_json(tinfo.branch) }.as_str() {
                    if !branches.iter().any(|(k, _)| k == branch) {
                        branches.push((branch.to_string(), self.branch_json(branch)));
                    }
                }
            }
            if !array.is_null() {
                unsafe { free_records(array) };
            }
            if let Some(err) = failure {
                return Err(err);
            }
            Ok(json!({
                "quest": format!("{quest_id:06X}:{quest_plugin}"),
                "branches": branches.into_iter().map(|(_, v)| v).collect::<Vec<_>>(),
                "topics": topics,
                "unavailableFields": ["branches[].category", "branches[].flags", "branches[].topic", "branches without topics"],
            }))
        })
    }

    fn branch_json(&self, form_key: &str) -> Value {
        let mut out = Map::new();
        out.insert("formKey".into(), json!(form_key));
        if let Ok(Value::Object(names)) = self.record_names(form_key) {
            if let Some(editor_id) = names.get("editorId") {
                out.insert("editorId".into(), editor_id.clone());
            }
        }
        Value::Object(out)
    }

    fn topic_json(
        &self,
        topic: *const RadicleRecord,
        rinfo: &RadicleRecordInfo,
        tinfo: &RadicleDialogueTopicInfo,
        record_info: rr::FnRecordInfo,
        children: rr::FnTopicChildren,
        free_records: rr::FnFreeRecords,
    ) -> ReadResult<Value> {
        let mut out = Map::new();
        identity(&mut out, rinfo);
        put_opt(&mut out, "priority", tinfo.has_priority, json!(tinfo.priority));
        put_key(&mut out, "branch", tinfo.branch);
        put_key(&mut out, "keyword", tinfo.keyword);
        out.insert("topicFlags".into(), json!(tinfo.flags));
        out.insert("category".into(), json!(tinfo.category));
        out.insert("subtype".into(), json!(tinfo.subtype));
        if tinfo.has_subtype_name != 0 {
            out.insert("subtypeName".into(), json!(String::from_utf8_lossy(&tinfo.subtype_name).trim_end_matches('\0')));
        }
        let mut array: *mut *const RadicleRecord = ptr::null_mut();
        let mut count = 0usize;
        self.lib.check_status(unsafe { children(self.raw, topic, &mut array, &mut count) })?;
        let mut infos = Vec::new();
        let mut failure = None;
        for &info in unsafe { items(array as *const *const RadicleRecord, count) } {
            match self.info_json(info, record_info) {
                Ok(row) => infos.push(row),
                Err(err) => {
                    failure = Some(err);
                    break;
                }
            }
        }
        if !array.is_null() {
            unsafe { free_records(array) };
        }
        if let Some(err) = failure {
            return Err(err);
        }
        out.insert("infos".into(), Value::Array(infos));
        Ok(Value::Object(out))
    }

    fn info_json(&self, rec: *const RadicleRecord, record_info: rr::FnRecordInfo) -> ReadResult<Value> {
        let decode: rr::FnDecode<rr::Info> = self.lib.symbol("radicle_dialogue_info_decode")?;
        let free: rr::FnFree<rr::Info> = self.lib.symbol("radicle_dialogue_info_free")?;
        let r_decode: rr::FnDecode<rr::InfoResult> = self.lib.symbol("radicle_info_result_decode")?;
        let r_free: rr::FnFree<rr::InfoResult> = self.lib.symbol("radicle_info_result_free")?;
        let p_decode: rr::FnDecode<rr::Presentation> = self.lib.symbol("radicle_dialogue_info_presentation_decode")?;
        let p_free: rr::FnFree<rr::Presentation> = self.lib.symbol("radicle_dialogue_info_presentation_free")?;
        let cond = self.condition_info();

        let mut rinfo = RadicleRecordInfo::default();
        self.lib.check_status(unsafe { record_info(self.raw, rec, &mut rinfo) })?;
        let info = Held::decode(self, decode, free, rec)?;
        let result = Held::decode(self, r_decode, r_free, rec)?;
        let presentation = Held::decode(self, p_decode, p_free, rec).ok();
        let (info, result) = (info.get(), result.get());
        let notes = presentation.as_ref().map(|p| p.get());

        let mut out = Map::new();
        out.insert("formKey".into(), json!(format!("{:06X}:{}", rinfo.local_id, unsafe { cstr(rinfo.owner_plugin) })));
        if presentation.is_none() {
            out.insert("presentationUnavailable".into(), json!(true));
        }
        put_opt(&mut out, "flags", info.has_data, json!(info.flags));
        put_opt(&mut out, "resetTimeEncoded", info.has_data, json!(info.reset_time_encoded));
        put_opt(&mut out, "resetHours", info.has_reset_hours, json!(info.reset_hours));
        put_key(&mut out, "previous", info.previous_info);
        put_key(&mut out, "previousTopic", info.previous_topic);
        put_key(&mut out, "sharedInfo", info.shared_info);
        put_key(&mut out, "infoGroup", info.info_group);
        put_key(&mut out, "speaker", info.speaker);
        put_key(&mut out, "startScene", info.start_scene);
        put_text(&mut out, "prompt", &info.prompt);

        let mut responses = Vec::new();
        for (i, r) in unsafe { items(info.responses, info.response_count) }.iter().enumerate() {
            let mut row = Map::new();
            row.insert("number".into(), json!(r.number));
            put_key(&mut row, "emotion", r.emotion);
            put_key(&mut row, "sound", r.sound);
            row.insert("interruptPercent".into(), json!(r.interrupt_percent));
            row.insert("cameraTargetAlias".into(), json!(r.camera_target_alias));
            row.insert("cameraLocationAlias".into(), json!(r.camera_location_alias));
            put_key(&mut row, "speakerIdle", r.speaker_idle);
            put_key(&mut row, "listenerIdle", r.listener_idle);
            put_text(&mut row, "text", &r.text);
            if let Some(extra) = notes.and_then(|p| unsafe { items(p.responses, p.response_count) }.get(i)) {
                row.insert("scriptNotes".into(), unsafe { cstr_json(extra.script_notes) });
                if !extra.emotion_editor_id.is_null() {
                    row.insert("emotionEditorId".into(), unsafe { cstr_json(extra.emotion_editor_id) });
                }
            }
            responses.push(Value::Object(row));
        }
        out.insert("responses".into(), Value::Array(responses));
        out.insert("conditions".into(), conditions_json(info.conditions, info.condition_count, cond));

        let fragments = match result.fragment_state {
            3 => fragment_rows(result.rows, result.row_count),
            _ => json!([]),
        };
        let fragments: Vec<Value> = fragments
            .as_array()
            .into_iter()
            .flatten()
            .map(|f| {
                let mut row = f.clone();
                row["index"] = row["kind"].clone();
                row
            })
            .collect();
        out.insert("fragments".into(), Value::Array(fragments));
        out.insert("fragmentState".into(), json!(fragment_state_name(result.fragment_state)));
        put_opt(&mut out, "setStageOnBegin", result.has_stages & i32::from(result.begin_stage != STAGE_UNSET), json!(result.begin_stage));
        put_opt(&mut out, "setStageOnEnd", result.has_stages & i32::from(result.end_stage != STAGE_UNSET), json!(result.end_stage));
        put_opt(&mut out, "startScenePhase", result.has_start_scene_phase, unsafe { cstr_json(result.start_scene_phase) });
        Ok(Value::Object(out))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::c_char;

    unsafe extern "C" fn phase_field(_: u8) -> *const c_char {
        c"startFragment".as_ptr()
    }

    unsafe extern "C" fn seconds_field(_: u16, _: i32) -> *const c_char {
        c"timerMax".as_ptr()
    }

    #[test]
    fn phase_fragments_and_action_seconds_use_the_library_field_names() {
        let rows = [rr::PhaseFragment {
            phase_index: 0,
            phase_flag: 1,
            unknown: 0,
            script: c"Script".as_ptr(),
            function: c"Run".as_ptr(),
        }];
        let mut frags: rr::SceneFragments = unsafe { std::mem::zeroed() };
        frags.phases = rows.as_ptr();
        frags.phase_count = 1;
        let phase: rr::Phase = unsafe { std::mem::zeroed() };
        let out = phase_json(0, &phase, &frags, None, phase_field);
        assert_eq!(out["startFragment"], json!({ "script": "Script", "function": "Run" }));

        let mut target: rr::ActionTarget = unsafe { std::mem::zeroed() };
        target.has_max_seconds = 1;
        target.max_seconds = 5.0;
        assert_eq!(payload_json(&target, None, 2, seconds_field)["timerMax"], json!(5.0));
    }
}
