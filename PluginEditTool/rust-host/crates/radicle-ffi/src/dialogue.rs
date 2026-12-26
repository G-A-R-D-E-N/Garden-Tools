use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{c_ptr, key_of, key_string, opt_c, opt_key_of, write_call, KeyBuf};
use crate::PluginHandle;

#[repr(C)]
struct RawBranchSpec {
    editor_id: *const c_char,
    category: u32,
    flags: u32,
}

#[repr(C)]
struct RawTopicSpec {
    editor_id: *const c_char,
    name: *const c_char,
    priority: f32,
    has_branch: i32,
    branch: RadicleFormKey,
    has_keyword: i32,
    keyword: RadicleFormKey,
    topic_flags: u8,
    category: u8,
    subtype: u16,
    subtype_name: *const c_char,
}

#[repr(C)]
struct RawResponseSpec {
    text: *const c_char,
    script_notes: *const c_char,
    has_emotion: i32,
    emotion: RadicleFormKey,
    has_sound: i32,
    sound: RadicleFormKey,
    number: u8,
    interrupt_percent: u16,
    camera_target_alias: i32,
    camera_location_alias: i32,
}

#[repr(C)]
struct RawInfoSpec {
    flags: u16,
    reset_time_encoded: u16,
    responses: *const RawResponseSpec,
    response_count: usize,
    conditions: *const u8,
    condition_count: usize,
}

#[repr(C)]
struct RawInfoPatch {
    has_flags: i32,
    flags: u16,
    has_reset_time: i32,
    reset_time_encoded: u16,
    has_responses: i32,
    responses: *const RawResponseSpec,
    response_count: usize,
    has_conditions: i32,
    conditions: *const u8,
    condition_count: usize,
    has_stage_on_begin: i32,
    stage_on_begin: u16,
    has_stage_on_end: i32,
    stage_on_end: u16,
}

#[derive(Debug, Clone, Copy, Default)]
pub struct DialogueBranchSpec<'a> {
    pub editor_id: &'a str,
    pub category: u32,
    pub flags: u32,
}

#[derive(Debug, Clone, Copy, Default)]
pub struct DialogueTopicSpec<'a> {
    pub editor_id: &'a str,
    pub name: &'a str,
    pub priority: f32,
    pub branch: Option<FormKeyRef<'a>>,
    pub keyword: Option<FormKeyRef<'a>>,
    pub topic_flags: u8,
    pub category: u8,
    pub subtype: u16,
    pub subtype_name: Option<&'a str>,
}

#[derive(Debug, Clone, Copy, Default)]
pub struct DialogueResponseSpec<'a> {
    pub text: &'a str,
    pub script_notes: Option<&'a str>,
    pub emotion: Option<FormKeyRef<'a>>,
    pub sound: Option<FormKeyRef<'a>>,
    pub number: u8,
    pub interrupt_percent: u16,
    pub camera_target_alias: i32,
    pub camera_location_alias: i32,
}

pub const DIALOGUE_PATCH_FLAGS: u32 = 1;
pub const DIALOGUE_PATCH_RESET_TIME: u32 = 2;
pub const DIALOGUE_PATCH_RESPONSES: u32 = 4;

#[derive(Debug, Clone, Default)]
pub struct DialogueInfoSpec<'a> {
    pub flags: u16,
    pub reset_time_encoded: u16,
    pub responses: Vec<DialogueResponseSpec<'a>>,
}

struct InfoSpecBuf {
    _strings: Vec<Option<CString>>,
    _keys: Vec<Option<KeyBuf>>,
    responses: Vec<RawResponseSpec>,
    flags: u16,
    reset: u16,
}

impl InfoSpecBuf {
    fn new(spec: &DialogueInfoSpec<'_>) -> Result<Self> {
        let mut strings = Vec::new();
        let mut keys = Vec::new();
        let mut responses = Vec::with_capacity(spec.responses.len());
        for r in &spec.responses {
            let text = Some(CString::new(r.text)?);
            let notes = opt_c(r.script_notes)?;
            let (emotion_buf, emotion) = opt_key_of(r.emotion)?;
            let (sound_buf, sound) = opt_key_of(r.sound)?;
            responses.push(RawResponseSpec {
                text: c_ptr(&text),
                script_notes: c_ptr(&notes),
                has_emotion: i32::from(r.emotion.is_some()),
                emotion,
                has_sound: i32::from(r.sound.is_some()),
                sound,
                number: r.number,
                interrupt_percent: r.interrupt_percent,
                camera_target_alias: r.camera_target_alias,
                camera_location_alias: r.camera_location_alias,
            });
            strings.push(text);
            strings.push(notes);
            keys.push(emotion_buf);
            keys.push(sound_buf);
        }
        Ok(Self {
            _strings: strings,
            _keys: keys,
            responses,
            flags: spec.flags,
            reset: spec.reset_time_encoded,
        })
    }

    fn raw(&self) -> RawInfoSpec {
        RawInfoSpec {
            flags: self.flags,
            reset_time_encoded: self.reset,
            responses: if self.responses.is_empty() {
                ptr::null()
            } else {
                self.responses.as_ptr()
            },
            response_count: self.responses.len(),
            conditions: ptr::null(),
            condition_count: 0,
        }
    }
}

impl PluginHandle {
    pub fn create_dialogue_branch(&mut self, quest: FormKeyRef<'_>, spec: DialogueBranchSpec<'_>) -> Result<String> {
        let (q, id) = (key_of(quest)?, CString::new(spec.editor_id)?);
        let raw = RawBranchSpec {
            editor_id: id.as_ptr(),
            category: spec.category,
            flags: spec.flags,
        };
        let mut out = RadicleFormKey::default();
        write_call!(self, "radicle_plugin_create_dialogue_branch", (RadicleFormKey, *const RawBranchSpec, *mut RadicleFormKey), q.key, &raw, &mut out)?;
        unsafe { key_string(out) }
    }

    pub fn create_dialogue_topic(&mut self, quest: FormKeyRef<'_>, spec: DialogueTopicSpec<'_>) -> Result<String> {
        let q = key_of(quest)?;
        let (id, name, sub) = (CString::new(spec.editor_id)?, CString::new(spec.name)?, opt_c(spec.subtype_name)?);
        let (_branch_buf, branch) = opt_key_of(spec.branch)?;
        let (_keyword_buf, keyword) = opt_key_of(spec.keyword)?;
        let raw = RawTopicSpec {
            editor_id: id.as_ptr(),
            name: name.as_ptr(),
            priority: spec.priority,
            has_branch: i32::from(spec.branch.is_some()),
            branch,
            has_keyword: i32::from(spec.keyword.is_some()),
            keyword,
            topic_flags: spec.topic_flags,
            category: spec.category,
            subtype: spec.subtype,
            subtype_name: c_ptr(&sub),
        };
        let mut out = RadicleFormKey::default();
        write_call!(self, "radicle_plugin_create_dialogue_topic", (RadicleFormKey, *const RawTopicSpec, *mut RadicleFormKey), q.key, &raw, &mut out)?;
        unsafe { key_string(out) }
    }

    pub fn set_dialogue_branch_start(&mut self, branch: FormKeyRef<'_>, topic: FormKeyRef<'_>) -> Result<()> {
        let (b, t) = (key_of(branch)?, key_of(topic)?);
        write_call!(self, "radicle_plugin_set_dialogue_branch_start", (RadicleFormKey, RadicleFormKey), b.key, t.key)
    }

    pub fn create_dialogue_info(&mut self, topic: FormKeyRef<'_>, spec: &DialogueInfoSpec<'_>) -> Result<String> {
        let t = key_of(topic)?;
        let buf = InfoSpecBuf::new(spec)?;
        let raw = buf.raw();
        let mut out = RadicleFormKey::default();
        write_call!(self, "radicle_plugin_create_dialogue_info", (RadicleFormKey, *const RawInfoSpec, *mut RadicleFormKey), t.key, &raw, &mut out)?;
        unsafe { key_string(out) }
    }

    pub fn patch_dialogue_info(&mut self, info: FormKeyRef<'_>, spec: &DialogueInfoSpec<'_>, present: u32) -> Result<()> {
        let i = key_of(info)?;
        let buf = InfoSpecBuf::new(spec)?;
        let spec = buf.raw();
        let patch = RawInfoPatch {
            has_flags: i32::from(present & DIALOGUE_PATCH_FLAGS != 0),
            flags: spec.flags,
            has_reset_time: i32::from(present & DIALOGUE_PATCH_RESET_TIME != 0),
            reset_time_encoded: spec.reset_time_encoded,
            has_responses: i32::from(present & DIALOGUE_PATCH_RESPONSES != 0),
            responses: spec.responses,
            response_count: spec.response_count,
            has_conditions: 0,
            conditions: ptr::null(),
            condition_count: 0,
            has_stage_on_begin: 0,
            stage_on_begin: 0,
            has_stage_on_end: 0,
            stage_on_end: 0,
        };
        write_call!(self, "radicle_plugin_patch_dialogue_info", (RadicleFormKey, *const RawInfoPatch), i.key, &patch)
    }

    pub fn remove_dialogue_info(&mut self, info: FormKeyRef<'_>) -> Result<()> {
        let i = key_of(info)?;
        write_call!(self, "radicle_plugin_remove_dialogue_info", (RadicleFormKey), i.key)
    }
}
