use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::papyrus_raw as pr;
pub use crate::papyrus_types::*;
use crate::{path_to_cstring, try_load_sym, EnvHandle, RadicleLibrary};

pub(crate) struct PapyrusFns {
    pub env_winner: Option<pr::FnEnvWinner>,
    pub env_winners_of: Option<pr::FnEnvWinnersOf>,
    pub free_record_array: Option<pr::FnFreeRecordArray>,
    pub record_get_info: Option<pr::FnRecordGetInfo>,
    pub env_quest_bulk: Option<pr::FnEnvQuestBulk>,
    pub env_quest_bulk_free: Option<pr::FnEnvQuestBulkFree>,
    pub quest_structure_read_env: Option<pr::FnQuestStructureReadEnv>,
    pub quest_structure_get_view: Option<pr::FnQuestStructureGetView>,
    pub quest_structure_destroy: Option<pr::FnQuestStructureDestroy>,
    pub quest_runtime_properties_env: Option<pr::FnQuestRuntimePropertiesEnv>,
    pub free_quest_properties: Option<pr::FnFreeQuestProperties>,
    pub papyrus_compile_source: Option<pr::FnPapyrusCompileSource>,
    pub papyrus_decompile: Option<pr::FnPapyrusDecompile>,
    pub pex_read_file: Option<pr::FnPexReadFile>,
    pub pex_destroy: Option<pr::FnPexDestroy>,
    pub pex_get_header: Option<pr::FnPexGetHeader>,
    pub pex_object_name: Option<pr::FnPexObjectName>,
    pub pex_object_parent_name: Option<pr::FnPexObjectParentName>,
    pub dialogue_topic_get_info: Option<pr::FnDialogueTopicGetInfo>,
    pub scene_decode: Option<pr::FnSceneDecode>,
    pub scene_free: Option<pr::FnSceneFree>,
}

pub(crate) unsafe fn load_papyrus_fns(library: &Library) -> PapyrusFns {
    PapyrusFns {
        env_winner: try_load_sym(library, "radicle_env_winner"),
        env_winners_of: try_load_sym(library, "radicle_env_winners_of"),
        free_record_array: try_load_sym(library, "radicle_free_record_array"),
        record_get_info: try_load_sym(library, "radicle_record_get_info"),
        env_quest_bulk: try_load_sym(library, "radicle_env_quest_bulk"),
        env_quest_bulk_free: try_load_sym(library, "radicle_env_quest_bulk_free"),
        quest_structure_read_env: try_load_sym(library, "radicle_quest_structure_read_env"),
        quest_structure_get_view: try_load_sym(library, "radicle_quest_structure_get_view"),
        quest_structure_destroy: try_load_sym(library, "radicle_quest_structure_destroy"),
        quest_runtime_properties_env: try_load_sym(library, "radicle_quest_runtime_properties_env"),
        free_quest_properties: try_load_sym(library, "radicle_free_quest_properties"),
        papyrus_compile_source: try_load_sym(library, "radicle_papyrus_compile_source"),
        papyrus_decompile: try_load_sym(library, "radicle_papyrus_decompile"),
        pex_read_file: try_load_sym(library, "radicle_pex_read_file"),
        pex_destroy: try_load_sym(library, "radicle_pex_destroy"),
        pex_get_header: try_load_sym(library, "radicle_pex_get_header"),
        pex_object_name: try_load_sym(library, "radicle_pex_object_name"),
        pex_object_parent_name: try_load_sym(library, "radicle_pex_object_parent_name"),
        dialogue_topic_get_info: try_load_sym(library, "radicle_dialogue_topic_get_info"),
        scene_decode: try_load_sym(library, "radicle_scene_decode"),
        scene_free: try_load_sym(library, "radicle_scene_free"),
    }
}

pub(crate) unsafe fn cstr_lossy(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    CStr::from_ptr(ptr).to_string_lossy().into_owned()
}

unsafe fn bytes_lossy(ptr: *const u8, size: usize) -> String {
    if ptr.is_null() || size == 0 {
        return String::new();
    }
    String::from_utf8_lossy(std::slice::from_raw_parts(ptr, size)).into_owned()
}

unsafe fn form_key_owned(key: pr::RadicleFormKey) -> FormKeyOwned {
    FormKeyOwned {
        plugin: cstr_lossy(key.plugin),
        local_id: key.local_id,
    }
}

pub(crate) unsafe fn quest_text_fields(text: pr::RadicleQuestText) -> (String, Option<u32>) {
    match text.kind {
        1 => (bytes_lossy(text.bytes, text.size), None),
        2 => (format!("STR#{:08X}", text.string_id), Some(text.string_id)),
        3 => ("[malformed]".to_string(), None),
        0 => (String::new(), None),
        _ => ("[unknown]".to_string(), None),
    }
}

fn alias_kind_label(kind: i32) -> &'static str {
    match kind {
        0 => "Reference",
        1 => "Location",
        2 => "Collection",
        _ => "Unknown",
    }
}

fn fill_type_label(fill: i32) -> &'static str {
    match fill {
        0 => "None",
        1 => "SpecificReference",
        2 => "UniqueActor",
        3 => "LocationAliasReference",
        4 => "ExternalAliasReference",
        5 => "CreateReference",
        6 => "MatchingNearAlias",
        7 => "MatchingReferenceEvent",
        8 => "MatchingClosest",
        9 => "SpecificLocation",
        10 => "ReferenceAliasLocation",
        11 => "ExternalAliasLocation",
        12 => "MatchingLocationEvent",
        _ => "Unknown",
    }
}

fn property_owner_label(owner: i32) -> &'static str {
    match owner {
        0 => "Script",
        1 => "Fragment",
        2 => "AliasScript",
        _ => "Unknown",
    }
}

unsafe fn format_property_value(prop: &pr::RadicleQuestProperty) -> String {
    if prop.has_object != 0 {
        let alias_suffix = if prop.has_property_alias != 0 {
            format!(" (alias {})", prop.property_alias)
        } else {
            String::new()
        };
        return format!("0x{:08X}{alias_suffix}", prop.object_form_id);
    }
    if !prop.text.is_null() {
        let slice = std::slice::from_raw_parts(prop.text as *const u8, prop.text_size);
        return format!("\"{}\"", String::from_utf8_lossy(slice));
    }
    if prop.has_integer != 0 {
        return prop.integer.to_string();
    }
    if prop.has_real != 0 {
        return format!("{}", prop.real);
    }
    if prop.has_boolean != 0 {
        return if prop.boolean != 0 { "true" } else { "false" }.to_string();
    }
    if prop.has_structs != 0 {
        return format!("[{} struct(s)]", prop.struct_count);
    }
    if prop.has_elements != 0 {
        return format!("[{} element(s)]", prop.element_value_count);
    }
    if prop.has_element_count != 0 {
        return format!("[{} item(s)]", prop.element_count);
    }
    "None".to_string()
}

unsafe fn slice_or_empty<'a, T>(ptr: *const T, count: usize) -> &'a [T] {
    if ptr.is_null() || count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(ptr, count)
    }
}

pub(crate) unsafe fn decode_structure_view(
    form_key: String,
    editor_id: String,
    name: String,
    view: &pr::RadicleQuestStructureView,
) -> QuestStructureInfo {
    let raw_stages = slice_or_empty(view.stages, view.stage_count);
    let raw_logs = slice_or_empty(view.logs, view.log_count);
    let raw_objectives = slice_or_empty(view.objectives, view.objective_count);
    let raw_targets = slice_or_empty(view.targets, view.target_count);
    let raw_aliases = slice_or_empty(view.aliases, view.alias_count);
    let raw_entries = slice_or_empty(view.collection_entries, view.collection_entry_count);

    let stages = raw_stages
        .iter()
        .map(|s| {
            let end = s.first_log.saturating_add(s.log_count).min(raw_logs.len());
            let start = s.first_log.min(end);
            let logs = raw_logs[start..end]
                .iter()
                .map(|l| {
                    let (text, string_id) = quest_text_fields(l.text);
                    QuestLogInfo {
                        flags: l.flags,
                        text,
                        string_id,
                        note: bytes_lossy(l.note, l.note_size),
                    }
                })
                .collect();
            QuestStageInfo {
                index: s.index,
                flags: s.flags,
                is_startup_stage: s.is_startup_stage != 0,
                logs,
            }
        })
        .collect();

    let objectives = raw_objectives
        .iter()
        .map(|o| {
            let end = o.first_target.saturating_add(o.target_count).min(raw_targets.len());
            let start = o.first_target.min(end);
            let targets = raw_targets[start..end]
                .iter()
                .map(|t| QuestTargetInfo {
                    alias: t.alias,
                    flags: t.flags,
                    keyword: form_key_owned(t.keyword).format_key(),
                })
                .collect();
            let (text, string_id) = quest_text_fields(o.text);
            QuestObjectiveInfo {
                index: o.index,
                flags: o.flags,
                text,
                string_id,
                targets,
            }
        })
        .collect();

    let aliases = raw_aliases
        .iter()
        .map(|a| QuestAliasInfo {
            id: a.id,
            kind: alias_kind_label(a.kind),
            name: bytes_lossy(a.name, a.name_size),
            flags: if a.has_flags != 0 { Some(a.flags) } else { None },
            fill_type: fill_type_label(a.fill_type),
            fill_supported: a.fill_supported != 0,
            target: form_key_owned(a.target).format_key(),
            secondary_target: form_key_owned(a.secondary_target).format_key(),
            display_name: form_key_owned(a.display_name).format_key(),
            package_count: a.package_count,
            link_count: a.link_count,
            force_into_alias: (a.has_force_into_alias != 0).then_some(a.force_into_alias),
            max_initial_fill_count: raw_entries
                .get(a.first_collection_entry)
                .filter(|e| a.collection_entry_count != 0 && e.has_max_initial_fill_count != 0)
                .map(|e| e.max_initial_fill_count),
        })
        .collect();

    QuestStructureInfo {
        form_key,
        editor_id,
        name,
        source_plugin: cstr_lossy(view.source_plugin),
        stages_supported: view.stages_supported != 0,
        objectives_supported: view.objectives_supported != 0,
        aliases_supported: view.aliases_supported != 0,
        stages,
        objectives,
        aliases,
        condition_count: view.condition_count,
        unsupported_count: view.unsupported_count,
    }
}

struct PexGuard<'a> {
    raw: *mut pr::RadiclePex,
    destroy: pr::FnPexDestroy,
    _marker: std::marker::PhantomData<&'a ()>,
}

impl Drop for PexGuard<'_> {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
            self.raw = ptr::null_mut();
        }
    }
}

impl RadicleLibrary {
    unsafe fn take_owned_bytes(&self, ptr: *mut u8, size: usize) -> Vec<u8> {
        if ptr.is_null() || size == 0 {
            if !ptr.is_null() {
                (self.inner.core.free_bytes)(ptr);
            }
            return Vec::new();
        }
        let bytes = std::slice::from_raw_parts(ptr, size).to_vec();
        (self.inner.core.free_bytes)(ptr);
        bytes
    }

    fn read_pex_string(
        &self,
        func: pr::FnPexObjectName,
        pex: *const pr::RadiclePex,
        idx: usize,
    ) -> String {
        let mut ptr_out: *mut u8 = ptr::null_mut();
        let mut len_out: usize = 0;
        let status = unsafe { func(pex, idx, &mut ptr_out, &mut len_out) };
        let bytes = unsafe { self.take_owned_bytes(ptr_out, len_out) };
        if status == 0 {
            String::from_utf8_lossy(&bytes).into_owned()
        } else {
            String::new()
        }
    }

    fn inspect_pex_handle(&self, pex: *const pr::RadiclePex) -> Result<PexSummary> {
        let p = &self.inner.papyrus;
        let get_header = p.pex_get_header.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_pex_get_header",
        })?;
        let mut header = pr::RadiclePexHeader::default();
        let status = unsafe { get_header(pex, &mut header) };
        self.check_status(status)?;

        let mut objects = Vec::with_capacity(header.object_count);
        if let (Some(obj_name), Some(parent_name)) = (p.pex_object_name, p.pex_object_parent_name) {
            for idx in 0..header.object_count {
                objects.push(PexObjectSummary {
                    name: self.read_pex_string(obj_name, pex, idx),
                    parent_name: self.read_pex_string(parent_name, pex, idx),
                });
            }
        }

        Ok(PexSummary {
            major_version: header.major_version,
            minor_version: header.minor_version,
            game_id: header.game_id,
            compilation_time: header.compilation_time,
            string_count: header.string_count,
            object_count: header.object_count,
            objects,
        })
    }

    pub fn compile_papyrus_source(
        &self,
        source: &str,
        file_name: &str,
        imports: Option<&str>,
        release: bool,
        no_debug_info: bool,
    ) -> Result<PapyrusCompileResult> {
        let p = &self.inner.papyrus;
        let compile_fn = p.papyrus_compile_source.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_papyrus_compile_source",
        })?;
        let destroy_fn = p.pex_destroy.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_pex_destroy",
        })?;
        let c_name = CString::new(file_name)?;
        let c_imports = imports
            .filter(|s| !s.trim().is_empty())
            .map(CString::new)
            .transpose()?;
        let options = pr::RadiclePapyrusCompileOptions {
            release: i32::from(release),
            no_debug_info: i32::from(no_debug_info),
            imports: c_imports.as_ref().map_or(ptr::null(), |s| s.as_ptr()),
        };

        let mut raw_pex: *mut pr::RadiclePex = ptr::null_mut();
        let mut diag_ptr: *mut *mut c_char = ptr::null_mut();
        let mut diag_count: usize = 0;
        let status = unsafe {
            compile_fn(
                source.as_ptr(),
                source.len(),
                c_name.as_ptr(),
                options,
                &mut raw_pex,
                &mut diag_ptr,
                &mut diag_count,
            )
        };
        let _pex_guard = PexGuard {
            raw: raw_pex,
            destroy: destroy_fn,
            _marker: std::marker::PhantomData,
        };
        let diagnostics = unsafe { self.take_string_array(diag_ptr, diag_count) };
        self.check_status(status)?;

        if raw_pex.is_null() {
            return Ok(PapyrusCompileResult {
                succeeded: false,
                diagnostics,
                pex: None,
                assembly: None,
            });
        }

        let pex_summary = self.inspect_pex_handle(raw_pex).ok();
        let assembly = p.papyrus_decompile.and_then(|decompile_fn| {
            let mut out_text: *mut u8 = ptr::null_mut();
            let mut out_size: usize = 0;
            let st = unsafe { decompile_fn(raw_pex, 1, &mut out_text, &mut out_size) };
            let bytes = unsafe { self.take_owned_bytes(out_text, out_size) };
            if st == 0 {
                Some(String::from_utf8_lossy(&bytes).into_owned())
            } else {
                None
            }
        });

        Ok(PapyrusCompileResult {
            succeeded: true,
            diagnostics,
            pex: pex_summary,
            assembly,
        })
    }

    pub fn decompile_pex_file(&self, path: &Path, assembly: bool) -> Result<PexDecompileResult> {
        let p = &self.inner.papyrus;
        let read_fn = p.pex_read_file.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_pex_read_file",
        })?;
        let decompile_fn = p.papyrus_decompile.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_papyrus_decompile",
        })?;
        let destroy_fn = p.pex_destroy.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_pex_destroy",
        })?;

        let c_path = path_to_cstring(path)?;
        let mut raw_pex: *mut pr::RadiclePex = ptr::null_mut();
        let status = unsafe { read_fn(c_path.as_ptr(), &mut raw_pex) };
        self.check_status(status)?;
        let _pex_guard = PexGuard {
            raw: raw_pex,
            destroy: destroy_fn,
            _marker: std::marker::PhantomData,
        };

        let pex_summary = self.inspect_pex_handle(raw_pex)?;
        let mut out_text: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        let dec_status = unsafe {
            decompile_fn(raw_pex, i32::from(assembly), &mut out_text, &mut out_size)
        };
        let bytes = unsafe { self.take_owned_bytes(out_text, out_size) };
        self.check_status(dec_status)?;

        Ok(PexDecompileResult {
            path: path.display().to_string(),
            assembly_mode: assembly,
            pex: pex_summary,
            output: String::from_utf8_lossy(&bytes).into_owned(),
        })
    }
}

impl EnvHandle {
    fn lookup_record_meta(&self, key: pr::RadicleFormKey) -> (String, String) {
        let p = &self.lib.inner.papyrus;
        let (Some(winner_fn), Some(info_fn)) = (p.env_winner, p.record_get_info) else {
            return (String::new(), String::new());
        };
        let mut record: *const pr::RadicleRecord = ptr::null();
        if unsafe { winner_fn(self.raw, key, &mut record) } != 0 || record.is_null() {
            return (String::new(), String::new());
        }
        let mut info = pr::RadicleRecordInfo::default();
        if unsafe { info_fn(self.raw, record, &mut info) } != 0 {
            return (String::new(), String::new());
        }
        let edid = unsafe { cstr_lossy(info.editor_id) };
        let name = if info.name_kind == pr::RadicleNameKind::Inline as i32 {
            unsafe { cstr_lossy(info.name_text) }
        } else {
            String::new()
        };
        (edid, name)
    }

    pub fn list_quests(&self) -> Result<Vec<QuestSummary>> {
        let p = &self.lib.inner.papyrus;
        let bulk_fn = p.env_quest_bulk.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_env_quest_bulk",
        })?;
        let free_fn = p.env_quest_bulk_free.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_env_quest_bulk_free",
        })?;
        let view_fn = p.quest_structure_get_view.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_quest_structure_get_view",
        })?;

        let mut rows_ptr: *mut pr::RadicleQuestBulkRow = ptr::null_mut();
        let mut row_count: usize = 0;
        let status = unsafe { bulk_fn(self.raw, &mut rows_ptr, &mut row_count) };
        self.lib.check_status(status)?;

        let mut out = Vec::with_capacity(row_count);
        if !rows_ptr.is_null() && row_count > 0 {
            let rows = unsafe { std::slice::from_raw_parts(rows_ptr, row_count) };
            for row in rows {
                let key = unsafe { form_key_owned(row.key) };
                let (editor_id, name) = self.lookup_record_meta(row.key);
                let mut view = pr::RadicleQuestStructureView::default();
                let has_view = !row.structure.is_null()
                    && unsafe { view_fn(row.structure, &mut view) } == 0;
                out.push(QuestSummary {
                    form_key: key.format_key(),
                    plugin: key.plugin,
                    local_id: key.local_id,
                    editor_id,
                    name,
                    source_plugin: if has_view {
                        unsafe { cstr_lossy(view.source_plugin) }
                    } else {
                        String::new()
                    },
                    start_game_enabled: row.start_game_enabled != 0,
                    stage_count: if has_view { view.stage_count } else { 0 },
                    objective_count: if has_view { view.objective_count } else { 0 },
                    alias_count: if has_view { view.alias_count } else { 0 },
                });
            }
        }
        if !rows_ptr.is_null() {
            unsafe { free_fn(rows_ptr, row_count) };
        }
        Ok(out)
    }

    pub fn quest_structure(&self, form_key_str: &str) -> Result<QuestStructureInfo> {
        let p = &self.lib.inner.papyrus;
        let read_fn = p.quest_structure_read_env.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_quest_structure_read_env",
        })?;
        let view_fn = p.quest_structure_get_view.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_quest_structure_get_view",
        })?;
        let destroy_fn = p.quest_structure_destroy.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_quest_structure_destroy",
        })?;

        let (local_id, plugin) = parse_form_key_str(form_key_str)?;
        let c_plugin = CString::new(plugin.as_str())?;
        let key = pr::RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut structure: *mut pr::RadicleQuestStructure = ptr::null_mut();
        let status = unsafe { read_fn(self.raw, key, &mut structure) };
        self.lib.check_status(status)?;

        let mut view = pr::RadicleQuestStructureView::default();
        let view_status = unsafe { view_fn(structure, &mut view) };
        if view_status != 0 {
            unsafe { destroy_fn(structure) };
            self.lib.check_status(view_status)?;
        }

        let (editor_id, name) = self.lookup_record_meta(key);
        let decoded = unsafe {
            decode_structure_view(format!("{local_id:06X}:{plugin}"), editor_id, name, &view)
        };
        unsafe { destroy_fn(structure) };
        Ok(decoded)
    }

    pub fn quest_properties(&self, form_key_str: &str) -> Result<Vec<QuestPropertyInfo>> {
        let p = &self.lib.inner.papyrus;
        let props_fn = p
            .quest_runtime_properties_env
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_quest_runtime_properties_env",
            })?;
        let free_fn = p
            .free_quest_properties
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_free_quest_properties",
            })?;

        let (local_id, plugin) = parse_form_key_str(form_key_str)?;
        let c_plugin = CString::new(plugin.as_str())?;
        let key = pr::RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut props_ptr: *mut pr::RadicleQuestProperty = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { props_fn(self.raw, key, &mut props_ptr, &mut count) };
        self.lib.check_status(status)?;

        let mut out = Vec::with_capacity(count);
        if !props_ptr.is_null() && count > 0 {
            let slice = unsafe { std::slice::from_raw_parts(props_ptr, count) };
            for prop in slice {
                out.push(QuestPropertyInfo {
                    owner: property_owner_label(prop.owner),
                    alias: prop.alias,
                    script: unsafe { cstr_lossy(prop.script) },
                    name: unsafe { cstr_lossy(prop.name) },
                    property_type: prop.r#type,
                    flags: prop.flags,
                    value_summary: unsafe { format_property_value(prop) },
                    element_count: if prop.has_element_count != 0 {
                        Some(prop.element_count)
                    } else {
                        None
                    },
                    struct_count: if prop.has_structs != 0 {
                        prop.struct_count
                    } else {
                        0
                    },
                });
            }
        }
        if !props_ptr.is_null() {
            unsafe { free_fn(props_ptr, count) };
        }
        Ok(out)
    }

    fn collect_quest_topics(
        &self,
        target_id: u32,
        target_plugin: &str,
    ) -> Result<Vec<DialogueTopicSummary>> {
        let p = &self.lib.inner.papyrus;
        let winners_fn = p.env_winners_of.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_env_winners_of",
        })?;
        let free_rec_fn = p.free_record_array.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_free_record_array",
        })?;
        let info_fn = p.record_get_info.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_record_get_info",
        })?;
        let topic_fn = p
            .dialogue_topic_get_info
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_dialogue_topic_get_info",
            })?;

        let sig = CString::new("DIAL")?;
        let mut ptr_arr: *mut *const pr::RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { winners_fn(self.raw, sig.as_ptr(), &mut ptr_arr, &mut count) };
        if status != 0 {
            if !ptr_arr.is_null() {
                unsafe { free_rec_fn(ptr_arr) };
            }
            self.lib.check_status(status)?;
        }
        let mut topics = Vec::new();
        if !ptr_arr.is_null() {
            let records = unsafe { std::slice::from_raw_parts(ptr_arr, count) };
            for &rec in records {
                let mut tinfo = pr::RadicleDialogueTopicInfo::default();
                if unsafe { topic_fn(self.raw, rec, &mut tinfo) } != 0 {
                    continue;
                }
                let qk = unsafe { form_key_owned(tinfo.quest) };
                if qk.local_id != target_id || !qk.plugin.eq_ignore_ascii_case(target_plugin) {
                    continue;
                }
                let mut rinfo = pr::RadicleRecordInfo::default();
                let _ = unsafe { info_fn(self.raw, rec, &mut rinfo) };
                let owner = unsafe { cstr_lossy(rinfo.owner_plugin) };
                let subtype_name = if tinfo.has_subtype_name != 0 {
                    String::from_utf8_lossy(&tinfo.subtype_name)
                        .trim_end_matches('\0')
                        .to_string()
                } else {
                    String::new()
                };
                topics.push(DialogueTopicSummary {
                    form_key: format!("{:06X}:{owner}", rinfo.local_id),
                    editor_id: unsafe { cstr_lossy(rinfo.editor_id) },
                    category: tinfo.category,
                    subtype: tinfo.subtype,
                    subtype_name,
                    info_count: if tinfo.has_info_count != 0 { tinfo.info_count } else { 0 },
                    branch: unsafe { form_key_owned(tinfo.branch) }.format_key(),
                });
            }
            unsafe { free_rec_fn(ptr_arr) };
        }
        Ok(topics)
    }

    fn collect_quest_scenes(
        &self,
        target_id: u32,
        target_plugin: &str,
    ) -> Result<Vec<SceneSummary>> {
        let p = &self.lib.inner.papyrus;
        let winners_fn = p.env_winners_of.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_env_winners_of",
        })?;
        let free_rec_fn = p.free_record_array.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_free_record_array",
        })?;
        let info_fn = p.record_get_info.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_record_get_info",
        })?;
        let scene_fn = p.scene_decode.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_scene_decode",
        })?;
        let scene_free_fn = p.scene_free.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_scene_free",
        })?;

        let sig = CString::new("SCEN")?;
        let mut ptr_arr: *mut *const pr::RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { winners_fn(self.raw, sig.as_ptr(), &mut ptr_arr, &mut count) };
        if status != 0 {
            if !ptr_arr.is_null() {
                unsafe { free_rec_fn(ptr_arr) };
            }
            self.lib.check_status(status)?;
        }
        let mut scenes = Vec::new();
        if !ptr_arr.is_null() {
            let records = unsafe { std::slice::from_raw_parts(ptr_arr, count) };
            for &rec in records {
                let mut s_ptr: *const pr::RadicleSceneInfo = ptr::null();
                if unsafe { scene_fn(self.raw, rec, &mut s_ptr) } != 0 || s_ptr.is_null() {
                    continue;
                }
                let s_ref = unsafe { &*s_ptr };
                let pq = unsafe { form_key_owned(s_ref.parent_quest) };
                if pq.local_id == target_id && pq.plugin.eq_ignore_ascii_case(target_plugin) {
                    let mut rinfo = pr::RadicleRecordInfo::default();
                    let _ = unsafe { info_fn(self.raw, rec, &mut rinfo) };
                    let owner = unsafe { cstr_lossy(rinfo.owner_plugin) };
                    scenes.push(SceneSummary {
                        form_key: format!("{:06X}:{owner}", rinfo.local_id),
                        editor_id: unsafe { cstr_lossy(rinfo.editor_id) },
                        flags: if s_ref.has_flags != 0 { Some(s_ref.flags) } else { None },
                        phase_count: s_ref.phase_count,
                        actor_count: s_ref.actor_count,
                        action_count: s_ref.action_count,
                    });
                }
                unsafe { scene_free_fn(s_ptr) };
            }
            unsafe { free_rec_fn(ptr_arr) };
        }
        Ok(scenes)
    }

    pub fn quest_dialogue_summary(&self, form_key_str: &str) -> Result<QuestDialogueSummary> {
        let (target_id, target_plugin) = parse_form_key_str(form_key_str)?;
        let quest_key = format!("{target_id:06X}:{target_plugin}");
        let topics = self.collect_quest_topics(target_id, &target_plugin)?;
        let scenes = self.collect_quest_scenes(target_id, &target_plugin)?;
        Ok(QuestDialogueSummary {
            quest_key,
            topics,
            scenes,
        })
    }
}
