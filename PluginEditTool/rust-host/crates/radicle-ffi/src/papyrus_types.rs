use crate::error::{RadicleError, Result};
use crate::RadicleStatus;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FormKeyOwned {
    pub plugin: String,
    pub local_id: u32,
}

impl FormKeyOwned {
    pub fn format_key(&self) -> String {
        if self.plugin.is_empty() {
            String::new()
        } else {
            format!("{:06X}:{}", self.local_id, self.plugin)
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestSummary {
    pub form_key: String,
    pub plugin: String,
    pub local_id: u32,
    pub editor_id: String,
    pub name: String,
    pub source_plugin: String,
    pub start_game_enabled: bool,
    pub stage_count: usize,
    pub objective_count: usize,
    pub alias_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestLogInfo {
    pub flags: u8,
    pub text: String,
    pub string_id: Option<u32>,
    pub note: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestStageInfo {
    pub index: u16,
    pub flags: u8,
    pub is_startup_stage: bool,
    pub logs: Vec<QuestLogInfo>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestTargetInfo {
    pub alias: i32,
    pub flags: u32,
    pub keyword: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestObjectiveInfo {
    pub index: u16,
    pub flags: u32,
    pub text: String,
    pub string_id: Option<u32>,
    pub targets: Vec<QuestTargetInfo>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestAliasInfo {
    pub id: u32,
    pub kind: &'static str,
    pub name: String,
    pub flags: Option<u32>,
    pub fill_type: &'static str,
    pub fill_supported: bool,
    pub target: String,
    pub secondary_target: String,
    pub display_name: String,
    pub package_count: usize,
    pub link_count: usize,
    pub force_into_alias: Option<i32>,
    pub max_initial_fill_count: Option<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestStructureInfo {
    pub form_key: String,
    pub editor_id: String,
    pub name: String,
    pub source_plugin: String,
    pub stages_supported: bool,
    pub objectives_supported: bool,
    pub aliases_supported: bool,
    pub stages: Vec<QuestStageInfo>,
    pub objectives: Vec<QuestObjectiveInfo>,
    pub aliases: Vec<QuestAliasInfo>,
    pub condition_count: usize,
    pub unsupported_count: usize,
}

#[derive(Debug, Clone, PartialEq)]
pub struct QuestPropertyInfo {
    pub owner: &'static str,
    pub alias: i32,
    pub script: String,
    pub name: String,
    pub property_type: u8,
    pub flags: u8,
    pub value_summary: String,
    pub element_count: Option<u32>,
    pub struct_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DialogueTopicSummary {
    pub form_key: String,
    pub editor_id: String,
    pub category: u8,
    pub subtype: u16,
    pub subtype_name: String,
    pub info_count: u32,
    pub branch: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SceneSummary {
    pub form_key: String,
    pub editor_id: String,
    pub flags: Option<u32>,
    pub phase_count: usize,
    pub actor_count: usize,
    pub action_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestDialogueSummary {
    pub quest_key: String,
    pub topics: Vec<DialogueTopicSummary>,
    pub scenes: Vec<SceneSummary>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PexObjectSummary {
    pub name: String,
    pub parent_name: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PexSummary {
    pub major_version: u8,
    pub minor_version: u8,
    pub game_id: u16,
    pub compilation_time: i64,
    pub string_count: usize,
    pub object_count: usize,
    pub objects: Vec<PexObjectSummary>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PapyrusCompileResult {
    pub succeeded: bool,
    pub diagnostics: Vec<String>,
    pub pex: Option<PexSummary>,
    pub assembly: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PexDecompileResult {
    pub path: String,
    pub assembly_mode: bool,
    pub pex: PexSummary,
    pub output: String,
}

pub fn parse_form_key_str(input: &str) -> Result<(u32, String)> {
    let trimmed = input.trim();
    let (id_part, plugin_part) = trimmed.split_once(':').ok_or_else(|| RadicleError::Api {
        status: RadicleStatus::InvalidArgument,
        detail: format!("Invalid form key '{trimmed}'; expected '<HEX_ID>:<Plugin.esp>'"),
    })?;
    let hex = id_part.trim().trim_start_matches("0x").trim_start_matches("0X");
    let local_id = u32::from_str_radix(hex, 16).map_err(|_| RadicleError::Api {
        status: RadicleStatus::InvalidArgument,
        detail: format!("Invalid hex FormID in form key '{trimmed}'"),
    })?;
    let plugin = plugin_part.trim();
    if plugin.is_empty() {
        return Err(RadicleError::Api {
            status: RadicleStatus::InvalidArgument,
            detail: format!("Missing plugin filename in form key '{trimmed}'"),
        });
    }
    Ok((local_id, plugin.to_string()))
}
