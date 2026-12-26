use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::papyrus;
use crate::papyrus_raw as pr;
use crate::papyrus_types::QuestStructureInfo;
use crate::raw::RadiclePlugin;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{c_ptr, key_list, key_of, list_ptr, opt_c, opt_key_of, write_call, KeyBuf};
use crate::{PluginHandle, RadicleLibrary};

pub const NAME_ABSENT: i32 = 0;
pub const NAME_INLINE: i32 = 1;
pub const NAME_STRING_ID: i32 = 2;

impl RadicleLibrary {
    pub fn supports_quest_authoring(&self) -> bool {
        self.symbol::<unsafe extern "C" fn()>("radicle_plugin_add_quest_stage").is_ok()
    }
}

#[repr(C)]
struct RawAliasInput {
    kind: i32,
    id: u32,
    name: *const c_char,
    flags: u32,
    has_force_into_alias: u8,
    force_into_alias: i32,
    has_closest_to_alias: u8,
    closest_to_alias: i32,
    fill_type: i32,
    target: RadicleFormKey,
    secondary_target: RadicleFormKey,
    has_fill_alias: u8,
    fill_alias: i32,
    create_mode: u16,
    level: u32,
    near_type: u32,
    event: u32,
    event_data: u32,
    collection_entries: *const RawCollectionEntry,
    collection_entry_count: usize,
}

#[repr(C)]
struct RawCollectionEntry {
    id: u32,
    has_max_initial_fill_count: u8,
    max_initial_fill_count: u8,
}


#[derive(Debug, Clone, Copy, Default)]
pub struct QuestText<'a> {
    pub kind: i32,
    pub text: Option<&'a str>,
    pub string_id: u32,
}

#[derive(Debug, Clone, Default)]
pub struct QuestAliasInput<'a> {
    pub kind: i32,
    pub id: u32,
    pub name: &'a str,
    pub flags: u32,
    pub force_into_alias: Option<i32>,
    pub closest_to_alias: Option<i32>,
    pub fill_type: i32,
    pub target: Option<FormKeyRef<'a>>,
    pub secondary_target: Option<FormKeyRef<'a>>,
    pub fill_alias: Option<i32>,
    pub create_mode: u16,
    pub level: u32,
    pub near_type: u32,
    pub event: u32,
    pub event_data: u32,
    pub collection_entries: Vec<(u32, Option<u8>)>,
}

impl PluginHandle {
    pub fn add_quest_stage(&mut self, key: FormKeyRef<'_>, index: u16, flags: u8) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_add_quest_stage", (RadicleFormKey, u16, u8), k.key, index, flags)
    }

    pub fn set_quest_stage_flags(&mut self, key: FormKeyRef<'_>, index: u16, flags: u8) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_set_quest_stage_flags", (RadicleFormKey, u16, u8), k.key, index, flags)
    }

    pub fn remove_quest_stage(&mut self, key: FormKeyRef<'_>, index: u16) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_quest_stage", (RadicleFormKey, u16), k.key, index)
    }

    pub fn reorder_quest_stage(&mut self, key: FormKeyRef<'_>, index: u16, to: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_reorder_quest_stage", (RadicleFormKey, u16, usize), k.key, index, to)
    }

    pub fn set_quest_log_entry(&mut self, key: FormKeyRef<'_>, stage: u16, log_index: usize, flags: u8, text: QuestText<'_>, note: Option<&str>) -> Result<()> {
        let (k, t, n) = (key_of(key)?, opt_c(text.text)?, opt_c(note)?);
        write_call!(self, "radicle_plugin_set_quest_log_entry", (RadicleFormKey, u16, usize, u8, i32, *const c_char, u32, *const c_char), k.key, stage, log_index, flags, text.kind, c_ptr(&t), text.string_id, c_ptr(&n))
    }

    pub fn add_quest_log_entry(&mut self, key: FormKeyRef<'_>, stage: u16, flags: u8, text: QuestText<'_>, note: Option<&str>) -> Result<()> {
        let (k, t, n) = (key_of(key)?, opt_c(text.text)?, opt_c(note)?);
        write_call!(self, "radicle_plugin_add_quest_log_entry", (RadicleFormKey, u16, u8, i32, *const c_char, u32, *const c_char), k.key, stage, flags, text.kind, c_ptr(&t), text.string_id, c_ptr(&n))
    }

    pub fn quest_log_tokens(&self, key: FormKeyRef<'_>) -> Result<String> {
        let read: unsafe extern "C" fn(*mut RadiclePlugin, RadicleFormKey, *mut *mut u8, *mut usize) -> i32 =
            self.lib.symbol("radicle_plugin_quest_log_tokens")?;
        let k = key_of(key)?;
        self.lib.out_string(|bytes, size| unsafe { read(self.raw, k.key, bytes, size) })
    }

    pub fn set_quest_stage_log(&mut self, key: FormKeyRef<'_>, stage: u16, entries_json: &str) -> Result<()> {
        let (k, entries) = (key_of(key)?, CString::new(entries_json)?);
        write_call!(self, "radicle_plugin_set_quest_stage_log", (RadicleFormKey, u16, *const c_char), k.key, stage, entries.as_ptr())
    }

    pub fn add_quest_objective(&mut self, key: FormKeyRef<'_>, index: u16, flags: u32, text: QuestText<'_>) -> Result<()> {
        let (k, t) = (key_of(key)?, opt_c(text.text)?);
        write_call!(self, "radicle_plugin_add_quest_objective", (RadicleFormKey, u16, u32, i32, *const c_char, u32), k.key, index, flags, text.kind, c_ptr(&t), text.string_id)
    }

    pub fn set_quest_objective(&mut self, key: FormKeyRef<'_>, index: u16, flags: u32, text: QuestText<'_>) -> Result<()> {
        let (k, t) = (key_of(key)?, opt_c(text.text)?);
        write_call!(self, "radicle_plugin_set_quest_objective", (RadicleFormKey, u16, u32, i32, *const c_char, u32), k.key, index, flags, text.kind, c_ptr(&t), text.string_id)
    }

    pub fn remove_quest_objective(&mut self, key: FormKeyRef<'_>, index: u16) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_quest_objective", (RadicleFormKey, u16), k.key, index)
    }

    pub fn reorder_quest_objective(&mut self, key: FormKeyRef<'_>, index: u16, to: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_reorder_quest_objective", (RadicleFormKey, u16, usize), k.key, index, to)
    }

    pub fn add_quest_objective_target(&mut self, key: FormKeyRef<'_>, objective: u16, alias: i32, flags: u32, keyword: Option<FormKeyRef<'_>>) -> Result<()> {
        let (k, (_kw_buf, kw)) = (key_of(key)?, opt_key_of(keyword)?);
        write_call!(self, "radicle_plugin_add_quest_objective_target", (RadicleFormKey, u16, i32, u32, RadicleFormKey), k.key, objective, alias, flags, kw)
    }

    pub fn set_quest_objective_target(&mut self, key: FormKeyRef<'_>, objective: u16, target: usize, alias: i32, flags: u32, keyword: Option<FormKeyRef<'_>>) -> Result<()> {
        let (k, (_kw_buf, kw)) = (key_of(key)?, opt_key_of(keyword)?);
        write_call!(self, "radicle_plugin_set_quest_objective_target", (RadicleFormKey, u16, usize, i32, u32, RadicleFormKey), k.key, objective, target, alias, flags, kw)
    }

    pub fn remove_quest_objective_target(&mut self, key: FormKeyRef<'_>, objective: u16, target: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_quest_objective_target", (RadicleFormKey, u16, usize), k.key, objective, target)
    }

    pub fn add_quest_alias(&mut self, key: FormKeyRef<'_>, alias: &QuestAliasInput<'_>) -> Result<()> {
        let k = key_of(key)?;
        let buf = AliasBuf::new(alias)?;
        let raw = buf.raw();
        write_call!(self, "radicle_plugin_add_quest_alias", (RadicleFormKey, *const RawAliasInput), k.key, &raw)
    }

    pub fn replace_quest_alias(&mut self, key: FormKeyRef<'_>, alias: &QuestAliasInput<'_>) -> Result<()> {
        let k = key_of(key)?;
        let buf = AliasBuf::new(alias)?;
        let raw = buf.raw();
        write_call!(self, "radicle_plugin_replace_quest_alias", (RadicleFormKey, u32, *const RawAliasInput), k.key, alias.id, &raw)
    }

    pub fn remove_quest_alias(&mut self, key: FormKeyRef<'_>, alias_id: u32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_quest_alias", (RadicleFormKey, u32), k.key, alias_id)
    }

    pub fn reorder_quest_alias(&mut self, key: FormKeyRef<'_>, alias_id: u32, to: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_reorder_quest_alias", (RadicleFormKey, u32, usize), k.key, alias_id, to)
    }

    pub fn set_quest_alias_packages(&mut self, key: FormKeyRef<'_>, alias_id: u32, packages: &[FormKeyRef<'_>]) -> Result<()> {
        let k = key_of(key)?;
        let (_bufs, raws) = key_list(packages)?;
        write_call!(self, "radicle_plugin_set_quest_alias_packages", (RadicleFormKey, u32, *const RadicleFormKey, usize), k.key, alias_id, list_ptr(&raws), raws.len())
    }

    pub fn quest_structure(&self, form_key: &str) -> Result<QuestStructureInfo> {
        let read: unsafe extern "C" fn(*const RadiclePlugin, *const c_char, *mut *mut pr::RadicleQuestStructure) -> i32 =
            self.lib.symbol("radicle_quest_structure_read")?;
        let view_fn: pr::FnQuestStructureGetView = self.lib.symbol("radicle_quest_structure_get_view")?;
        let destroy: pr::FnQuestStructureDestroy = self.lib.symbol("radicle_quest_structure_destroy")?;
        let identity: unsafe extern "C" fn(*const pr::RadicleQuestStructure, *mut *const c_char, *mut pr::RadicleQuestText) -> i32 =
            self.lib.symbol("radicle_quest_structure_identity")?;
        let c_key = CString::new(form_key)?;
        let mut structure: *mut pr::RadicleQuestStructure = ptr::null_mut();
        let status = unsafe { read(self.raw, c_key.as_ptr(), &mut structure) };
        self.lib.check_status(status)?;
        let mut view = pr::RadicleQuestStructureView::default();
        let view_status = unsafe { view_fn(structure, &mut view) };
        if view_status != 0 {
            unsafe { destroy(structure) };
            self.lib.check_status(view_status)?;
        }
        let mut editor_id: *const c_char = ptr::null();
        let mut name = pr::RadicleQuestText { kind: 0, string_id: 0, bytes: ptr::null(), size: 0 };
        let identity_status = unsafe { identity(structure, &mut editor_id, &mut name) };
        if identity_status != 0 {
            unsafe { destroy(structure) };
            self.lib.check_status(identity_status)?;
        }
        let decoded = unsafe {
            let (name, _) = papyrus::quest_text_fields(name);
            papyrus::decode_structure_view(form_key.to_string(), papyrus::cstr_lossy(editor_id), name, &view)
        };
        unsafe { destroy(structure) };
        Ok(decoded)
    }
}

struct AliasBuf {
    name: CString,
    _keys: Vec<Option<KeyBuf>>,
    target: RadicleFormKey,
    secondary: RadicleFormKey,
    entries: Vec<RawCollectionEntry>,
    input: RawAliasInputFields,
}

struct RawAliasInputFields {
    kind: i32,
    id: u32,
    flags: u32,
    force: Option<i32>,
    closest: Option<i32>,
    fill_type: i32,
    fill_alias: Option<i32>,
    create_mode: u16,
    level: u32,
    near_type: u32,
    event: u32,
    event_data: u32,
}

impl AliasBuf {
    fn new(a: &QuestAliasInput<'_>) -> Result<Self> {
        let (target_buf, target) = opt_key_of(a.target)?;
        let (secondary_buf, secondary) = opt_key_of(a.secondary_target)?;
        Ok(Self {
            name: CString::new(a.name)?,
            _keys: vec![target_buf, secondary_buf],
            target,
            secondary,
            entries: a
                .collection_entries
                .iter()
                .map(|(id, max)| RawCollectionEntry {
                    id: *id,
                    has_max_initial_fill_count: u8::from(max.is_some()),
                    max_initial_fill_count: max.unwrap_or(0),
                })
                .collect(),
            input: RawAliasInputFields {
                kind: a.kind,
                id: a.id,
                flags: a.flags,
                force: a.force_into_alias,
                closest: a.closest_to_alias,
                fill_type: a.fill_type,
                fill_alias: a.fill_alias,
                create_mode: a.create_mode,
                level: a.level,
                near_type: a.near_type,
                event: a.event,
                event_data: a.event_data,
            },
        })
    }

    fn raw(&self) -> RawAliasInput {
        let i = &self.input;
        RawAliasInput {
            kind: i.kind,
            id: i.id,
            name: self.name.as_ptr(),
            flags: i.flags,
            has_force_into_alias: u8::from(i.force.is_some()),
            force_into_alias: i.force.unwrap_or(0),
            has_closest_to_alias: u8::from(i.closest.is_some()),
            closest_to_alias: i.closest.unwrap_or(0),
            fill_type: i.fill_type,
            target: self.target,
            secondary_target: self.secondary,
            has_fill_alias: u8::from(i.fill_alias.is_some()),
            fill_alias: i.fill_alias.unwrap_or(0),
            create_mode: i.create_mode,
            level: i.level,
            near_type: i.near_type,
            event: i.event,
            event_data: i.event_data,
            collection_entries: if self.entries.is_empty() {
                ptr::null()
            } else {
                self.entries.as_ptr()
            },
            collection_entry_count: self.entries.len(),
        }
    }
}
