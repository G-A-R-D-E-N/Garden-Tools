use radicle_ffi::papyrus::{QuestAliasInfo, QuestLogInfo, QuestStructureInfo, QuestTargetInfo};
use radicle_ffi::quest::{QuestAliasInput, QuestText, NAME_INLINE};
use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::PluginHandle;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};

use crate::quest_target::{as_ref, failed, invalid, text, Link, QuestTarget};
use crate::rpc::RpcError;
use crate::workspace_session::parse_form_key;

const FILL_NONE: i32 = 0;
const FILL_UNIQUE_ACTOR: i32 = 2;
const FILL_CREATE_REFERENCE: i32 = 5;
const FILL_SPECIFIC_LOCATION: i32 = 9;
const KIND_COLLECTION: i32 = 2;
const CREATE_IN: u16 = 0x8000;
// Constraint: ALCL levels are 0..4 = Easy, Medium, Hard, VeryHard, None.
const LEVEL_NONE: u32 = 4;

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct StageRow {
    index: u16,
    flags: u8,
    log_entries: Option<Vec<LogRow>>,
}

#[derive(Deserialize, Serialize)]
#[serde(rename_all = "camelCase")]
struct LogRow {
    flags: u8,
    #[serde(default)]
    log_text: String,
    #[serde(default)]
    note: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    log_text_id: Option<u32>,
    #[serde(skip_serializing_if = "Option::is_none")]
    conditions: Option<Vec<Value>>,
    #[serde(skip_serializing_if = "Option::is_none")]
    native: Option<String>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ObjectiveRow {
    index: u16,
    flags: u32,
    #[serde(default)]
    display_text: String,
    #[serde(default)]
    targets: Vec<TargetRow>,
}

#[derive(Deserialize)]
struct TargetRow {
    alias: i32,
    flags: u32,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct AliasRow {
    kind: String,
    id: Option<u32>,
    name: Option<String>,
    flags: Option<u32>,
    conditions: Option<Vec<Value>>,
    #[serde(default)]
    entries: Vec<EntryRow>,
    unique_actor: Option<String>,
    specific_location: Option<String>,
    create_reference: Option<CreateRow>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct EntryRow {
    id: u32,
    max_initial_fill_count: Option<u8>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct CreateRow {
    object: String,
    alias: i32,
    create: String,
    level: Option<Value>,
}

#[derive(Debug, PartialEq)]
struct AliasWrite {
    kind: i32,
    id: u32,
    name: String,
    flags: u32,
    force_into_alias: Option<i32>,
    fill_type: i32,
    target: Link,
    fill_alias: Option<i32>,
    create_mode: u16,
    level: u32,
    max_initial_fill_count: Option<u8>,
}

#[derive(Debug, PartialEq)]
enum Op {
    AddStage(u16, u8),
    SetStageFlags(u16, u8),
    RemoveStage(u16),
    MoveStage(u16, usize),
    SetLogs(u16, String),
    AddObjective(u16, u32, Option<String>),
    SetObjective(u16, u32, Option<String>),
    RemoveObjective(u16),
    MoveObjective(u16, usize),
    AddTarget(u16, i32, u32),
    SetTarget { objective: u16, at: usize, alias: i32, flags: u32, keyword: Link },
    RemoveTarget(u16, usize),
    AddAlias(AliasWrite),
    ReplaceAlias(AliasWrite),
    RemoveAlias(u32),
}

fn inline(value: &Option<String>) -> QuestText<'_> {
    match value {
        Some(t) => QuestText { kind: NAME_INLINE, text: Some(t), string_id: 0 },
        None => QuestText::default(),
    }
}

impl AliasWrite {
    fn input(&self) -> QuestAliasInput<'_> {
        QuestAliasInput {
            kind: self.kind,
            id: self.id,
            name: &self.name,
            flags: self.flags,
            force_into_alias: self.force_into_alias,
            closest_to_alias: None,
            fill_type: self.fill_type,
            target: as_ref(&self.target),
            secondary_target: None,
            fill_alias: self.fill_alias,
            create_mode: self.create_mode,
            level: self.level,
            near_type: 0,
            event: 0,
            event_data: 0,
            collection_entries: match self.kind {
                KIND_COLLECTION => vec![(self.id, self.max_initial_fill_count)],
                _ => Vec::new(),
            },
        }
    }
}

impl Op {
    fn apply(&self, p: &mut PluginHandle, k: FormKeyRef<'_>) -> radicle_ffi::Result<()> {
        match self {
            Op::AddStage(index, flags) => p.add_quest_stage(k, *index, *flags),
            Op::SetStageFlags(index, flags) => p.set_quest_stage_flags(k, *index, *flags),
            Op::RemoveStage(index) => p.remove_quest_stage(k, *index),
            Op::MoveStage(index, to) => p.reorder_quest_stage(k, *index, *to),
            Op::SetLogs(stage, entries) => p.set_quest_stage_log(k, *stage, entries),
            Op::AddObjective(index, flags, text) => p.add_quest_objective(k, *index, *flags, inline(text)),
            Op::SetObjective(index, flags, text) => p.set_quest_objective(k, *index, *flags, inline(text)),
            Op::RemoveObjective(index) => p.remove_quest_objective(k, *index),
            Op::MoveObjective(index, to) => p.reorder_quest_objective(k, *index, *to),
            Op::AddTarget(objective, alias, flags) => p.add_quest_objective_target(k, *objective, *alias, *flags, None),
            Op::SetTarget { objective, at, alias, flags, keyword } => {
                p.set_quest_objective_target(k, *objective, *at, *alias, *flags, as_ref(keyword))
            }
            Op::RemoveTarget(objective, at) => p.remove_quest_objective_target(k, *objective, *at),
            Op::AddAlias(alias) => p.add_quest_alias(k, &alias.input()),
            Op::ReplaceAlias(alias) => p.replace_quest_alias(k, &alias.input()),
            Op::RemoveAlias(id) => p.remove_quest_alias(k, *id),
        }
    }
}

fn unique<T: PartialEq + Copy + std::fmt::Display>(ids: impl Iterator<Item = T>, what: &str) -> Result<Vec<T>, String> {
    let mut seen = Vec::new();
    for id in ids {
        if seen.contains(&id) {
            return Err(format!("Two {what} use the number {id}."));
        }
        seen.push(id);
    }
    Ok(seen)
}

fn reorder<T: PartialEq + Copy>(order: &mut Vec<T>, wanted: &[T], ops: &mut Vec<Op>, step: fn(T, usize) -> Op) {
    for (to, id) in wanted.iter().enumerate() {
        if order.get(to) == Some(id) {
            continue;
        }
        if let Some(from) = order.iter().position(|have| have == id) {
            let moved = order.remove(from);
            order.insert(to, moved);
            ops.push(step(moved, to));
        }
    }
}

fn changed(old: &str, new: &str) -> Option<String> {
    (old != new).then(|| new.to_string())
}

fn no_conditions(rows: &Option<Vec<Value>>) -> Result<(), String> {
    match rows {
        Some(rows) if !rows.is_empty() => Err("These conditions cannot be saved on the Rust host yet.".into()),
        _ => Ok(()),
    }
}

fn require(supported: bool, what: &str) -> Result<(), String> {
    if supported {
        Ok(())
    } else {
        Err(format!("Radicle cannot read the {what} of this quest, so they cannot be saved."))
    }
}

fn plan_logs(row: &StageRow, old: &[QuestLogInfo], ops: &mut Vec<Op>) -> Result<(), String> {
    let stage = row.index;
    let Some(entries) = &row.log_entries else {
        return match old.is_empty() {
            true => Ok(()),
            false => Err(format!("The log entries of stage {stage} are missing.")),
        };
    };
    let same = entries.len() == old.len()
        && entries.iter().zip(old).all(|(new, was)| {
            new.conditions.is_none() && new.flags == was.flags && new.log_text == was.text && new.note == was.note
        });
    if !same {
        ops.push(Op::SetLogs(stage, serde_json::to_string(entries).map_err(|e| e.to_string())?));
    }
    Ok(())
}

fn plan_stages(now: &QuestStructureInfo, rows: &[StageRow]) -> Result<Vec<Op>, String> {
    require(now.stages_supported, "stages")?;
    let wanted = unique(rows.iter().map(|r| r.index), "stages")?;
    let mut order = unique(now.stages.iter().map(|s| s.index), "stages")?;
    let mut ops: Vec<Op> = order.iter().filter(|i| !wanted.contains(i)).map(|i| Op::RemoveStage(*i)).collect();
    order.retain(|i| wanted.contains(i));
    for row in rows {
        match now.stages.iter().find(|s| s.index == row.index) {
            Some(old) => {
                if old.flags != row.flags {
                    ops.push(Op::SetStageFlags(row.index, row.flags));
                }
                plan_logs(row, &old.logs, &mut ops)?;
            }
            None => {
                ops.push(Op::AddStage(row.index, row.flags));
                order.push(row.index);
                plan_logs(row, &[], &mut ops)?;
            }
        }
    }
    reorder(&mut order, &wanted, &mut ops, Op::MoveStage);
    Ok(ops)
}

fn same_target(have: &QuestTargetInfo, want: &TargetRow) -> bool {
    have.alias == want.alias && have.flags == want.flags
}

fn plan_targets(row: &ObjectiveRow, old: &[QuestTargetInfo], plain: bool, ops: &mut Vec<Op>) -> Result<(), String> {
    let (objective, new) = (row.index, &row.targets);
    let kept = old.iter().zip(new).all(|(have, want)| same_target(have, want));
    if new.len() == old.len() {
        for (at, (have, want)) in old.iter().zip(new).enumerate().filter(|(_, (h, w))| !same_target(h, w)) {
            let keyword = Some(have.keyword.as_str())
                .filter(|k| !k.is_empty())
                .map(parse_form_key)
                .transpose()
                .map_err(|e| e.message)?;
            ops.push(Op::SetTarget { objective, at, alias: want.alias, flags: want.flags, keyword });
        }
        return Ok(());
    }
    if new.len() == old.len() + 1 && kept {
        ops.extend(new.last().map(|want| Op::AddTarget(objective, want.alias, want.flags)));
        return Ok(());
    }
    if new.len() + 1 == old.len() {
        let mut fits = (0..old.len()).filter(|&at| {
            let rest = old.iter().enumerate().filter(|(i, _)| *i != at).map(|(_, have)| have);
            rest.zip(new).all(|(have, want)| same_target(have, want))
        });
        let first = fits.next();
        // Conditions are not read per target, so twins are only interchangeable when the quest has none unread.
        if let Some(at) = first.filter(|&at| fits.all(|other| plain && old[other] == old[at])) {
            ops.push(Op::RemoveTarget(objective, at));
            return Ok(());
        }
        return Err(format!(
            "Objective {objective} has targets that look the same, so the one to remove is unclear. Change one first."
        ));
    }
    Err(format!("The targets of objective {objective} changed in a way the Rust host cannot save."))
}

fn plan_objectives(now: &QuestStructureInfo, rows: &[ObjectiveRow]) -> Result<Vec<Op>, String> {
    require(now.objectives_supported, "objectives")?;
    let wanted = unique(rows.iter().map(|r| r.index), "objectives")?;
    let mut order = unique(now.objectives.iter().map(|o| o.index), "objectives")?;
    let removed: Vec<_> = now.objectives.iter().filter(|o| !wanted.contains(&o.index)).collect();
    if removed.iter().any(|o| !o.targets.is_empty()) && rows.iter().any(|r| !order.contains(&r.index)) {
        return Err("Renumbering an objective with targets would drop their keywords and conditions.".into());
    }
    let mut ops: Vec<Op> = removed.iter().map(|o| Op::RemoveObjective(o.index)).collect();
    let plain = now.condition_count == 0 && now.unsupported_count == 0;
    order.retain(|i| wanted.contains(i));
    for row in rows {
        match now.objectives.iter().find(|o| o.index == row.index) {
            Some(old) => {
                let text = changed(&old.text, &row.display_text);
                if text.is_some() || old.flags != row.flags {
                    ops.push(Op::SetObjective(row.index, row.flags, text));
                }
                plan_targets(row, &old.targets, plain, &mut ops)?;
            }
            None => {
                ops.push(Op::AddObjective(row.index, row.flags, changed("", &row.display_text)));
                order.push(row.index);
                ops.extend(row.targets.iter().map(|t| Op::AddTarget(row.index, t.alias, t.flags)));
            }
        }
    }
    reorder(&mut order, &wanted, &mut ops, Op::MoveObjective);
    Ok(ops)
}

fn is_collection(kind: &str) -> bool {
    kind.eq_ignore_ascii_case("collection")
}

fn kind_code(kind: &str) -> Result<i32, String> {
    match kind.to_ascii_lowercase().as_str() {
        "reference" => Ok(0),
        "location" => Ok(1),
        "collection" => Ok(KIND_COLLECTION),
        _ => Err(format!("An alias of kind {kind} cannot be saved.")),
    }
}

fn level_of(level: &Option<Value>) -> Result<u32, String> {
    const NAMES: [&str; 5] = ["Easy", "Medium", "Hard", "VeryHard", "None"];
    let Some(level) = level else { return Ok(LEVEL_NONE) };
    let named = level.as_str().and_then(|text| NAMES.iter().position(|name| *name == text));
    named
        .map(|at| at as u64)
        .or_else(|| level.as_u64())
        .filter(|&at| at < NAMES.len() as u64)
        .map(|at| at as u32)
        .ok_or_else(|| "createReference.level must be Easy, Medium, Hard, VeryHard or None.".into())
}

struct Fill {
    fill_type: i32,
    target: Link,
    fill_alias: Option<i32>,
    create_mode: u16,
    level: u32,
}

impl Fill {
    fn new(fill_type: i32, target: Link) -> Self {
        Fill { fill_type, target, fill_alias: None, create_mode: 0, level: LEVEL_NONE }
    }
}

fn fill_of(row: &AliasRow) -> Result<Fill, String> {
    let link = |raw: &str| parse_form_key(raw).map(Some).map_err(|e| e.message);
    match (&row.unique_actor, &row.specific_location, &row.create_reference) {
        (None, None, None) => Ok(Fill::new(FILL_NONE, None)),
        (Some(actor), None, None) => Ok(Fill::new(FILL_UNIQUE_ACTOR, link(actor)?)),
        (None, Some(place), None) => Ok(Fill::new(FILL_SPECIFIC_LOCATION, link(place)?)),
        (None, None, Some(c)) => {
            let create_mode = match c.create.as_str() {
                "At" => 0,
                "In" => CREATE_IN,
                _ => return Err("createReference.create must be At or In.".into()),
            };
            let (fill_alias, level) = (Some(c.alias), level_of(&c.level)?);
            Ok(Fill { fill_alias, create_mode, level, ..Fill::new(FILL_CREATE_REFERENCE, link(&c.object)?) })
        }
        _ => Err("An alias can have only one fill rule.".into()),
    }
}

struct Unit<'a> {
    id: u32,
    max_initial_fill_count: Option<u8>,
    row: &'a AliasRow,
}

fn units(rows: &[AliasRow]) -> Result<Vec<Unit<'_>>, String> {
    let mut units = Vec::new();
    for row in rows {
        if !is_collection(&row.kind) {
            let id = row.id.ok_or("Every alias needs an id.")?;
            units.push(Unit { id, max_initial_fill_count: None, row });
            continue;
        }
        if row.entries.is_empty() {
            return Err("Every collection alias needs an entry.".into());
        }
        units.extend(row.entries.iter().map(|e| Unit { id: e.id, max_initial_fill_count: e.max_initial_fill_count, row }));
    }
    Ok(units)
}

fn added_alias(unit: &Unit<'_>) -> Result<AliasWrite, String> {
    let (row, id) = (unit.row, unit.id);
    if row.flags.is_some() {
        return Err(format!(
            "Alias {id} cannot be restored: its fill rule and conditions are not known. Add a new alias instead."
        ));
    }
    let Fill { fill_type, target, fill_alias, create_mode, level } = fill_of(row)?;
    let (kind, name) = (kind_code(&row.kind)?, row.name.clone().unwrap_or_default());
    Ok(AliasWrite {
        kind,
        id,
        name,
        flags: 0,
        force_into_alias: None,
        fill_type,
        target,
        fill_alias,
        create_mode,
        level,
        max_initial_fill_count: unit.max_initial_fill_count,
    })
}

fn replaced_alias(old: &QuestAliasInfo, unit: &Unit<'_>) -> Result<Option<AliasWrite>, String> {
    let row = unit.row;
    if fill_of(row)?.fill_type != FILL_NONE {
        return Err("A fill rule can only be set on a new alias.".into());
    }
    let collection = is_collection(&row.kind);
    if is_collection(old.kind) != collection {
        return Err(format!("Alias {} cannot be changed to or from a collection alias.", old.id));
    }
    let name = row.name.clone().unwrap_or_default();
    let flags = row.flags.unwrap_or(0);
    let max = unit.max_initial_fill_count.or(old.max_initial_fill_count);
    if old.kind.eq_ignore_ascii_case(&row.kind)
        && old.name == name
        && old.flags.unwrap_or(0) == flags
        && old.max_initial_fill_count == max
    {
        return Ok(None);
    }
    Ok(Some(AliasWrite {
        kind: kind_code(&row.kind)?,
        id: old.id,
        name,
        flags,
        force_into_alias: old.force_into_alias,
        fill_type: FILL_NONE,
        target: None,
        fill_alias: None,
        create_mode: 0,
        level: LEVEL_NONE,
        max_initial_fill_count: max,
    }))
}

fn plan_aliases(now: &QuestStructureInfo, rows: &[AliasRow]) -> Result<Vec<Op>, String> {
    require(now.aliases_supported, "aliases")?;
    let units = units(rows)?;
    let wanted = unique(units.iter().map(|u| u.id), "aliases")?;
    let mut ops: Vec<Op> =
        now.aliases.iter().filter(|a| !wanted.contains(&a.id)).map(|a| Op::RemoveAlias(a.id)).collect();
    for unit in &units {
        no_conditions(&unit.row.conditions)?;
        match now.aliases.iter().find(|a| a.id == unit.id) {
            Some(old) => ops.extend(replaced_alias(old, unit)?.map(Op::ReplaceAlias)),
            None => ops.push(Op::AddAlias(added_alias(unit)?)),
        }
    }
    Ok(ops)
}

impl QuestTarget {
    pub(crate) fn list_write(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SetQuestStages" => self.write_rows(args, plan_stages),
            "SetQuestObjectives" => self.write_rows(args, plan_objectives),
            _ => self.write_rows(args, plan_aliases),
        }
    }

    fn write_rows<R: serde::de::DeserializeOwned>(
        &self,
        args: &[Value],
        plan: fn(&QuestStructureInfo, &[R]) -> Result<Vec<Op>, String>,
    ) -> Result<Value, RpcError> {
        let rows: Vec<R> = serde_json::from_str(&text(args, 2, "rows")?)
            .map_err(|e| invalid(format!("Argument 2 (rows) is not a valid list: {e}")))?;
        self.with_key(args, "QuestEditFailed", |p, k| {
            let now = p.quest_structure(&format!("{:06X}:{}", k.local_id, k.plugin)).map_err(failed)?;
            for op in plan(&now, &rows)? {
                op.apply(p, k).map_err(failed)?;
            }
            Ok(json!({}))
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use radicle_ffi::papyrus::{QuestObjectiveInfo, QuestStageInfo};

    fn rows<R: serde::de::DeserializeOwned>(value: Value) -> Vec<R> {
        serde_json::from_value(value).unwrap()
    }

    fn quest() -> QuestStructureInfo {
        QuestStructureInfo {
            form_key: String::new(),
            editor_id: String::new(),
            name: String::new(),
            source_plugin: String::new(),
            stages_supported: true,
            objectives_supported: true,
            aliases_supported: true,
            stages: vec![QuestStageInfo {
                index: 10,
                flags: 0,
                is_startup_stage: false,
                logs: vec![QuestLogInfo { flags: 0, text: "Go".into(), string_id: None, note: String::new() }],
            }],
            objectives: vec![QuestObjectiveInfo {
                index: 10,
                flags: 0,
                text: "Find".into(),
                string_id: None,
                targets: vec![QuestTargetInfo { alias: 0, flags: 0, keyword: "000801:Mod.esp".into() }],
            }],
            aliases: vec![QuestAliasInfo {
                id: 0,
                kind: "Reference",
                name: "Courier".into(),
                flags: Some(2),
                fill_type: "UniqueActor",
                fill_supported: true,
                target: String::new(),
                secondary_target: String::new(),
                display_name: String::new(),
                package_count: 0,
                link_count: 0,
                force_into_alias: Some(3),
                max_initial_fill_count: None,
            }],
            condition_count: 0,
            unsupported_count: 0,
        }
    }

    #[test]
    fn stages_are_reconciled_without_rewriting_what_did_not_change() {
        let entry = json!({ "flags": 1, "logText": "Go", "native": "token" });
        let sent = rows(json!([{ "index": 5, "flags": 2 }, { "index": 10, "flags": 0, "logEntries": [entry] }]));
        let log = r#"[{"flags":1,"logText":"Go","note":"","native":"token"}]"#.to_string();
        assert_eq!(
            plan_stages(&quest(), &sent).unwrap(),
            vec![Op::AddStage(5, 2), Op::SetLogs(10, log), Op::MoveStage(5, 0)]
        );
        let same = rows(json!([{ "index": 10, "flags": 0, "logEntries": [{ "flags": 0, "logText": "Go" }] }]));
        assert_eq!(plan_stages(&quest(), &same).unwrap(), vec![]);
        let dropped = rows(json!([{ "index": 10, "flags": 0, "logEntries": [] }]));
        assert_eq!(plan_stages(&quest(), &dropped).unwrap(), vec![Op::SetLogs(10, "[]".into())]);
        let omitted = rows(json!([{ "index": 10, "flags": 0 }]));
        assert!(plan_stages(&quest(), &omitted).is_err());
    }

    #[test]
    fn collection_units_are_changed_and_removed_by_their_entry_id() {
        let mut now = quest();
        now.aliases[0].kind = "Collection";
        now.aliases[0].max_initial_fill_count = Some(3);
        let same = rows(json!([{ "kind": "collection", "entries": [{ "id": 0 }], "name": "Courier", "flags": 2 }]));
        assert_eq!(plan_aliases(&now, &same).unwrap(), vec![]);
        let renamed = rows(json!([{ "kind": "collection", "entries": [{ "id": 0 }], "name": "Runner", "flags": 2 }]));
        let ops = plan_aliases(&now, &renamed).unwrap();
        assert!(matches!(&ops[..], [Op::ReplaceAlias(a)]
            if a.flags == 2 && a.input().collection_entries == vec![(0, Some(3))]));
        assert_eq!(plan_aliases(&now, &rows(json!([]))).unwrap(), vec![Op::RemoveAlias(0)]);
        let converted = rows(json!([{ "id": 0, "kind": "reference", "name": "Courier", "flags": 2 }]));
        assert!(plan_aliases(&now, &converted).is_err());
    }

    #[test]
    fn undoing_the_first_flags_of_a_collection_alias_clears_them() {
        let mut now = quest();
        now.aliases[0].kind = "Collection";
        now.aliases[0].flags = Some(5);
        let undone = rows(json!([{ "kind": "collection", "entries": [{ "id": 0 }], "name": "Courier" }]));
        let ops = plan_aliases(&now, &undone).unwrap();
        assert!(matches!(&ops[..], [Op::ReplaceAlias(a)] if a.flags == 0));
        now.aliases[0].flags = None;
        assert_eq!(plan_aliases(&now, &undone).unwrap(), vec![]);
    }

    #[test]
    fn a_retargeted_objective_keeps_its_keyword_and_cannot_be_renumbered() {
        let target = json!({ "alias": 1, "flags": 0 });
        let sent = rows(json!([{ "index": 10, "flags": 0, "displayText": "Find", "targets": [target] }]));
        let keyword = Some((0x801, "Mod.esp".to_string()));
        assert_eq!(
            plan_objectives(&quest(), &sent).unwrap(),
            vec![Op::SetTarget { objective: 10, at: 0, alias: 1, flags: 0, keyword }]
        );
        let renumbered = rows(json!([{ "index": 20, "flags": 0, "displayText": "Find" }]));
        assert!(plan_objectives(&quest(), &renumbered).is_err());
    }

    #[test]
    fn a_renamed_alias_keeps_force_into_and_a_restored_one_is_refused() {
        let renamed = rows(json!([{ "id": 0, "kind": "reference", "name": "Runner", "flags": 2 }]));
        let ops = plan_aliases(&quest(), &renamed).unwrap();
        assert!(matches!(&ops[..], [Op::ReplaceAlias(a)] if a.force_into_alias == Some(3) && a.fill_type == 0));
        let same = rows(json!([{ "id": 0, "kind": "reference", "name": "Courier", "flags": 2 }]));
        assert_eq!(plan_aliases(&quest(), &same).unwrap(), vec![]);
        let restored = rows(json!([{ "id": 7, "kind": "reference", "name": "Old", "flags": 2 }]));
        assert!(plan_aliases(&quest(), &restored).is_err());
    }

    #[test]
    fn a_created_reference_alias_has_no_level() {
        let kept = json!({ "id": 0, "kind": "reference", "name": "Courier", "flags": 2 });
        let fill = json!({ "object": "000801:Mod.esp", "alias": 0, "create": "At" });
        let sent = rows(json!([kept, { "id": 1, "kind": "reference", "name": "Item", "createReference": fill }]));
        let ops = plan_aliases(&quest(), &sent).unwrap();
        assert!(matches!(&ops[..], [Op::AddAlias(a)] if a.input().level == 4));
        let fill = json!({ "object": "000801:Mod.esp", "alias": 0, "create": "In", "level": "Hard" });
        let sent = rows(json!([kept, { "id": 1, "kind": "reference", "name": "Item", "createReference": fill }]));
        let ops = plan_aliases(&quest(), &sent).unwrap();
        assert!(matches!(&ops[..], [Op::AddAlias(a)] if a.input().level == 2 && a.input().create_mode == 0x8000));
    }

    #[test]
    fn a_twin_target_is_removed_only_when_nothing_unread_could_differ() {
        let mut now = quest();
        now.objectives[0].targets = vec![now.objectives[0].targets[0].clone(); 2];
        let target = json!({ "alias": 0, "flags": 0 });
        let sent = rows(json!([{ "index": 10, "flags": 0, "displayText": "Find", "targets": [target] }]));
        assert_eq!(plan_objectives(&now, &sent).unwrap(), vec![Op::RemoveTarget(10, 0)]);
        now.condition_count = 1;
        assert!(plan_objectives(&now, &sent).is_err());
        now.condition_count = 0;
        now.objectives[0].targets[1].keyword = "000802:Mod.esp".into();
        assert!(plan_objectives(&now, &sent).is_err());
    }
}
