use std::ffi::c_char;

use crate::raw::RadicleEnv;

#[repr(C)]
pub struct RadicleRecord {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleQuestStructure {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadiclePex {
    _private: [u8; 0],
}

pub use crate::cells_raw::RadicleFormKey;

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleNameKind {
    Absent = 0,
    Inline = 1,
    StringId = 2,
    Malformed = 3,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleRecordInfo {
    pub owner_plugin: *const c_char,
    pub local_id: u32,
    pub signature: [c_char; 5],
    pub plugin_index: usize,
    pub record_flags: u32,
    pub deleted: i32,
    pub editor_id: *const c_char,
    pub name_kind: i32,
    pub name_text: *const c_char,
    pub name_string_id: u32,
    pub model_path: *const c_char,
    pub has_bounds: i32,
    pub bounds_min: [i16; 3],
    pub bounds_max: [i16; 3],
}

impl Default for RadicleRecordInfo {
    fn default() -> Self {
        Self {
            owner_plugin: std::ptr::null(),
            local_id: 0,
            signature: [0; 5],
            plugin_index: 0,
            record_flags: 0,
            deleted: 0,
            editor_id: std::ptr::null(),
            name_kind: 0,
            name_text: std::ptr::null(),
            name_string_id: 0,
            model_path: std::ptr::null(),
            has_bounds: 0,
            bounds_min: [0; 3],
            bounds_max: [0; 3],
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleScriptElement {
    pub object: RadicleFormKey,
    pub alias: i16,
    pub text: *const c_char,
    pub integer: i32,
    pub real: f32,
    pub boolean: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleScriptStructMember {
    pub name: *const c_char,
    pub r#type: u8,
    pub flags: u8,
    pub value: RadicleScriptElement,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleScriptStruct {
    pub members: *const RadicleScriptStructMember,
    pub member_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleQuestPropertyOwner {
    Script = 0,
    Fragment = 1,
    AliasScript = 2,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestProperty {
    pub owner: i32,
    pub alias: i32,
    pub script: *const c_char,
    pub name: *const c_char,
    pub r#type: u8,
    pub flags: u8,
    pub has_integer: u8,
    pub integer: i32,
    pub has_real: u8,
    pub real: f32,
    pub has_boolean: u8,
    pub boolean: u8,
    pub text: *const c_char,
    pub text_size: usize,
    pub has_object: u8,
    pub object_form_id: u32,
    pub has_property_alias: u8,
    pub property_alias: i16,
    pub has_element_count: u8,
    pub element_count: u32,
    pub has_elements: u8,
    pub elements: *const RadicleScriptElement,
    pub element_value_count: usize,
    pub has_structs: u8,
    pub structs: *const RadicleScriptStruct,
    pub struct_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleQuestScope {
    Dialogue = 0,
    StoryManager = 1,
    LogEntry = 2,
    ObjectiveTarget = 3,
    Alias = 4,
    Stages = 5,
    Objectives = 6,
    Aliases = 7,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleQuestAliasKind {
    Reference = 0,
    Location = 1,
    Collection = 2,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleQuestFillType {
    None = 0,
    SpecificReference = 1,
    UniqueActor = 2,
    LocationAliasReference = 3,
    ExternalAliasReference = 4,
    CreateReference = 5,
    MatchingNearAlias = 6,
    MatchingReferenceEvent = 7,
    MatchingClosest = 8,
    SpecificLocation = 9,
    ReferenceAliasLocation = 10,
    ExternalAliasLocation = 11,
    MatchingLocationEvent = 12,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestText {
    pub kind: i32,
    pub string_id: u32,
    pub bytes: *const u8,
    pub size: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestStage {
    pub index: u16,
    pub flags: u8,
    pub opaque_byte: u8,
    pub is_startup_stage: u8,
    pub first_log: usize,
    pub log_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestLog {
    pub flags: u8,
    pub text: RadicleQuestText,
    pub note: *const u8,
    pub note_size: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestObjective {
    pub index: u16,
    pub flags: u32,
    pub text: RadicleQuestText,
    pub first_target: usize,
    pub target_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestTarget {
    pub alias: i32,
    pub flags: u32,
    pub keyword: RadicleFormKey,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestAlias {
    pub kind: i32,
    pub id: u32,
    pub name: *const u8,
    pub name_size: usize,
    pub has_flags: u8,
    pub flags: u32,
    pub has_force_into_alias: u8,
    pub force_into_alias: i32,
    pub has_closest_to_alias: u8,
    pub closest_to_alias: i32,
    pub fill_supported: u8,
    pub fill_type: i32,
    pub target: RadicleFormKey,
    pub secondary_target: RadicleFormKey,
    pub has_fill_alias: u8,
    pub fill_alias: i32,
    pub create_mode: u16,
    pub has_level: u8,
    pub level: u32,
    pub near_type: u32,
    pub event: u32,
    pub event_data: u32,
    pub first_collection_entry: usize,
    pub collection_entry_count: usize,
    pub first_package: usize,
    pub package_count: usize,
    pub display_name: RadicleFormKey,
    pub first_link: usize,
    pub link_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestCollectionEntry {
    pub id: u32,
    pub has_max_initial_fill_count: u8,
    pub max_initial_fill_count: u8,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestCondition {
    pub flags_byte: u8,
    pub comparison_raw: u32,
    pub function: u16,
    pub unknown2: u16,
    pub param1: i32,
    pub param2: i32,
    pub run_on: u32,
    pub reference: u32,
    pub unknown3: i32,
    pub parameter1_string: *const u8,
    pub parameter1_size: usize,
    pub parameter2_string: *const u8,
    pub parameter2_size: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestConditionList {
    pub scope: i32,
    pub primary: usize,
    pub secondary: usize,
    pub supported: u8,
    pub first_condition: usize,
    pub condition_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestUnsupported {
    pub scope: i32,
    pub primary: usize,
    pub secondary: usize,
    pub member: usize,
    pub signature: [c_char; 5],
    pub reason: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum RadicleQuestAliasLinkKind {
    Keyword = 0,
    Item = 1,
    Spell = 2,
    Faction = 3,
    LinkedAlias = 4,
    SpectatorOverride = 5,
    ObserveDeadBodyOverride = 6,
    GuardWarnOverride = 7,
    CombatOverride = 8,
    ForcedVoice = 9,
    DeathItem = 10,
    VoiceTypes = 11,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestAliasLink {
    pub kind: i32,
    pub form: RadicleFormKey,
    pub value: i32,
    pub has_extra: u8,
    pub owner: RadicleFormKey,
    pub global: RadicleFormKey,
    pub has_required_rank: u8,
    pub required_rank: i32,
    pub item_condition: f32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestStructureView {
    pub source_plugin: *const c_char,
    pub stages_supported: u8,
    pub objectives_supported: u8,
    pub aliases_supported: u8,
    pub stages: *const RadicleQuestStage,
    pub stage_count: usize,
    pub logs: *const RadicleQuestLog,
    pub log_count: usize,
    pub objectives: *const RadicleQuestObjective,
    pub objective_count: usize,
    pub targets: *const RadicleQuestTarget,
    pub target_count: usize,
    pub aliases: *const RadicleQuestAlias,
    pub alias_count: usize,
    pub collection_entries: *const RadicleQuestCollectionEntry,
    pub collection_entry_count: usize,
    pub condition_lists: *const RadicleQuestConditionList,
    pub condition_list_count: usize,
    pub conditions: *const RadicleQuestCondition,
    pub condition_count: usize,
    pub unsupported: *const RadicleQuestUnsupported,
    pub unsupported_count: usize,
    pub packages: *const RadicleFormKey,
    pub package_count: usize,
    pub alias_links: *const RadicleQuestAliasLink,
    pub alias_link_count: usize,
}

impl Default for RadicleQuestStructureView {
    fn default() -> Self {
        Self {
            source_plugin: std::ptr::null(),
            stages_supported: 0,
            objectives_supported: 0,
            aliases_supported: 0,
            stages: std::ptr::null(),
            stage_count: 0,
            logs: std::ptr::null(),
            log_count: 0,
            objectives: std::ptr::null(),
            objective_count: 0,
            targets: std::ptr::null(),
            target_count: 0,
            aliases: std::ptr::null(),
            alias_count: 0,
            collection_entries: std::ptr::null(),
            collection_entry_count: 0,
            condition_lists: std::ptr::null(),
            condition_list_count: 0,
            conditions: std::ptr::null(),
            condition_count: 0,
            unsupported: std::ptr::null(),
            unsupported_count: 0,
            packages: std::ptr::null(),
            package_count: 0,
            alias_links: std::ptr::null(),
            alias_link_count: 0,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleQuestBulkRow {
    pub key: RadicleFormKey,
    pub start_game_enabled: i32,
    pub structure: *mut RadicleQuestStructure,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadiclePapyrusCompileOptions {
    pub release: i32,
    pub no_debug_info: i32,
    pub imports: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadiclePexHeader {
    pub major_version: u8,
    pub minor_version: u8,
    pub game_id: u16,
    pub compilation_time: i64,
    pub string_count: usize,
    pub object_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleDialogueTopicInfo {
    pub has_data: i32,
    pub flags: u8,
    pub category: u8,
    pub subtype: u16,
    pub has_priority: i32,
    pub priority: f32,
    pub has_info_count: i32,
    pub info_count: u32,
    pub has_subtype_name: i32,
    pub subtype_name: [u8; 4],
    pub branch: RadicleFormKey,
    pub quest: RadicleFormKey,
    pub keyword: RadicleFormKey,
}

impl Default for RadicleDialogueTopicInfo {
    fn default() -> Self {
        Self {
            has_data: 0,
            flags: 0,
            category: 0,
            subtype: 0,
            has_priority: 0,
            priority: 0.0,
            has_info_count: 0,
            info_count: 0,
            has_subtype_name: 0,
            subtype_name: [0; 4],
            branch: RadicleFormKey::default(),
            quest: RadicleFormKey::default(),
            keyword: RadicleFormKey::default(),
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSceneInfo {
    pub has_flags: i32,
    pub flags: u32,
    pub parent_quest: RadicleFormKey,
    pub phases: *const std::ffi::c_void,
    pub phase_count: usize,
    pub actors: *const std::ffi::c_void,
    pub actor_count: usize,
    pub actions: *const std::ffi::c_void,
    pub action_count: usize,
    pub conditions: *const std::ffi::c_void,
    pub condition_count: usize,
    pub template_scene: RadicleFormKey,
    pub has_last_action_index: i32,
    pub last_action_index: u32,
    pub has_fov_override: i32,
    pub fov_override: f32,
    pub internal: *mut std::ffi::c_void,
}

pub type FnEnvWinner = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_record: *mut *const RadicleRecord,
) -> i32;
pub type FnEnvWinnersOf = unsafe extern "C" fn(
    env: *const RadicleEnv,
    signature: *const c_char,
    out_records: *mut *mut *const RadicleRecord,
    out_count: *mut usize,
) -> i32;
pub type FnFreeRecordArray = unsafe extern "C" fn(records: *mut *const RadicleRecord);
pub type FnRecordGetInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleRecordInfo,
) -> i32;

pub type FnEnvQuestBulk = unsafe extern "C" fn(
    env: *const RadicleEnv,
    out_rows: *mut *mut RadicleQuestBulkRow,
    out_count: *mut usize,
) -> i32;
pub type FnEnvQuestBulkFree =
    unsafe extern "C" fn(rows: *mut RadicleQuestBulkRow, count: usize);
pub type FnQuestStructureReadEnv = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_structure: *mut *mut RadicleQuestStructure,
) -> i32;
pub type FnQuestStructureGetView = unsafe extern "C" fn(
    structure: *const RadicleQuestStructure,
    out_view: *mut RadicleQuestStructureView,
) -> i32;
pub type FnQuestStructureDestroy = unsafe extern "C" fn(structure: *mut RadicleQuestStructure);
pub type FnQuestRuntimePropertiesEnv = unsafe extern "C" fn(
    env: *const RadicleEnv,
    key: RadicleFormKey,
    out_properties: *mut *mut RadicleQuestProperty,
    out_count: *mut usize,
) -> i32;
pub type FnFreeQuestProperties =
    unsafe extern "C" fn(properties: *mut RadicleQuestProperty, count: usize);

pub type FnPapyrusCompileSource = unsafe extern "C" fn(
    source: *const u8,
    size: usize,
    file_name: *const c_char,
    options: RadiclePapyrusCompileOptions,
    out_pex: *mut *mut RadiclePex,
    diag_rows: *mut *mut *mut c_char,
    diag_count: *mut usize,
) -> i32;
pub type FnPapyrusDecompile = unsafe extern "C" fn(
    pex: *const RadiclePex,
    assembly: i32,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPexReadFile =
    unsafe extern "C" fn(path: *const c_char, out_pex: *mut *mut RadiclePex) -> i32;
pub type FnPexParse = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_pex: *mut *mut RadiclePex,
) -> i32;
pub type FnPexDestroy = unsafe extern "C" fn(pex: *mut RadiclePex);
pub type FnPexGetHeader = unsafe extern "C" fn(
    pex: *const RadiclePex,
    out_header: *mut RadiclePexHeader,
) -> i32;
pub type FnPexObjectName = unsafe extern "C" fn(
    pex: *const RadiclePex,
    index: usize,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub type FnPexObjectParentName = unsafe extern "C" fn(
    pex: *const RadiclePex,
    index: usize,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnDialogueTopicGetInfo = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_info: *mut RadicleDialogueTopicInfo,
) -> i32;
pub type FnSceneDecode = unsafe extern "C" fn(
    env: *const RadicleEnv,
    record: *const RadicleRecord,
    out_scene: *mut *const RadicleSceneInfo,
) -> i32;
pub type FnSceneFree = unsafe extern "C" fn(scene: *const RadicleSceneInfo);
