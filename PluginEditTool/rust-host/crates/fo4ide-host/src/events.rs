
use serde_json::{json, Value};
use tokio::sync::broadcast;

#[derive(Debug, Clone)]
pub struct HostEvent {
    pub event_type: String,
    pub payload: Value,
}

impl HostEvent {
    pub fn new(event_type: impl Into<String>, payload: Value) -> Self {
        Self {
            event_type: event_type.into(),
            payload,
        }
    }

    pub fn to_json(&self) -> Value {
        let mut value = match &self.payload {
            Value::Object(_) => self.payload.clone(),
            other => json!({ "Value": other }),
        };
        if let Some(map) = value.as_object_mut() {
            if !map.contains_key("Type") {
                map.insert("Type".to_string(), Value::String(self.event_type.clone()));
            }
        }
        value
    }
}

#[derive(Clone)]
pub struct EventBus {
    sender: broadcast::Sender<HostEvent>,
}

impl Default for EventBus {
    fn default() -> Self {
        Self::new(256)
    }
}

impl EventBus {
    pub fn new(capacity: usize) -> Self {
        let (sender, _) = broadcast::channel(capacity);
        Self { sender }
    }

    pub fn publish(&self, event: HostEvent) {
        let _ = self.sender.send(event);
    }

    pub fn subscribe(&self) -> broadcast::Receiver<HostEvent> {
        self.sender.subscribe()
    }

    pub fn publish_mcp_mutation(&self, target: &str, method: &str, args: &[Value]) {
        let writes = match target {
            "previs" => matches!(method, "Generate" | "PatchStamp" | "PatchDisable" | "PatchSave" | "CellCleanup"),
            _ => is_plugin_mutation_target(target) && is_plugin_mutating_method(method),
        };
        if !writes || is_dry_run(method, args) {
            return;
        }
        let mut payload = json!({
            "Type": "PluginChanged",
            "Target": target,
            "Method": method,
        });
        if let Some(plugin_idx) = plugin_arg_index(method) {
            if let Some(Value::String(plugin)) = args.get(plugin_idx) {
                if let Some(map) = payload.as_object_mut() {
                    map.insert("Plugin".to_string(), Value::String(plugin.clone()));
                }
            }
        }
        self.publish(HostEvent::new("PluginChanged", payload));
    }
}

pub fn is_plugin_mutation_target(target: &str) -> bool {
    matches!(
        target,
        "backend" | "masters" | "cell" | "strings" | "assets" | "layout" | "records" | "plugin" | "workspace"
    )
}

pub fn is_plugin_mutating_method(method: &str) -> bool {
    const PREFIXES: &[&str] = &[
        "Set", "Create", "Delete", "Add", "Remove", "Edit", "Update", "Save", "Merge", "Clean",
        "Copy", "Revert", "Rename", "Import", "Apply", "Place", "Move", "Duplicate", "Paste",
        "Undo", "Redo", "Stamp", "Disable", "Flag", "Localize", "Delocalize", "Resolve",
        "Renumber", "Inject", "Generate", "Finalize", "Sink", "Drop", "Discard", "Close", "Compact", "Sort",
        "Reorder", "Insert", "Deep",
    ];
    method != "GenerateLip" && PREFIXES.iter().any(|prefix| method.starts_with(prefix))
        || matches!(
            method,
            "BuildSorterPatch"
                | "MarkModified"
                | "FindNavmeshCover"
                | "RebuildLocationRefs"
                | "ChangeReferencingRecords"
                | "BatchChangeReferencingRecords"
        )
}

fn is_dry_run(method: &str, args: &[Value]) -> bool {
    let flag = |index: usize| args.get(index).and_then(Value::as_bool);
    match method {
        "ImportSettlementBlueprint" => flag(3) != Some(false),
        "DeepCopyAsOverride" | "ChangeReferencingRecords" => flag(3) != Some(true),
        "MergeInnr" | "ImportInnr" | "BatchChangeReferencingRecords" => flag(2) != Some(true),
        "PatchDisable" => flag(3) == Some(false),
        "Generate" => flag(5) == Some(false),
        "PatchStamp" => flag(6) == Some(false),
        "CellCleanup" => flag(2) != Some(true),
        _ => false,
    }
}

pub(crate) fn plugin_arg_index(method: &str) -> Option<usize> {
    match method {
        "CopyAsNewRecord"
        | "DeepCopyAsOverride"
        | "ChangeReferencingRecords"
        | "ResolveConflict"
        | "CopyAsOverride"
        | "CopyAsDisabledOverride"
        | "CopyAsWrapper"
        | "CreateDeltaPatch" => Some(2),
        "SetPlacedReferenceTransform"
        | "EditPlacedReference"
        | "DuplicatePlacedReference"
        | "DeletePlacedReference"
        | "SetPlacedReferencesPersistent"
        | "SetCellProperties"
        | "ApplyCellCleanup"
        | "CreateMergedPatch"
        | "CreateFullMergedPatch"
        | "CreateListMergePatch"
        | "CopyAsOverrideMany"
        | "RevertOverrides"
        | "MergePlugins"
        | "ImportSettlementBlueprint"
        | "MoveCellToGrid"
        | "SetCellLand"
        | "SetCellLandPaint"
        | "SetWorldProperties"
        | "DisableCellPrevis"
        | "ImportWorldHeightmap"
        | "MergeInnr"
        | "ImportInnr"
        | "BatchChangeReferencingRecords"
        | "SetRegion"
        | "CreateRegion"
        | "PatchDisable" => Some(1),
        "CopyElementToSelected"
        | "RemoveElementFromSelected"
        | "FlagEslBatch"
        | "CleanPluginsBatch"
        | "SetModGroups"
        | "ImportModGroups"
        | "UpdateModGroupCrcs"
        | "ImportPluginText" => None,
        _ => Some(0),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn publishes(target: &str, method: &str, args: &[Value]) -> bool {
        let bus = EventBus::default();
        let mut events = bus.subscribe();
        bus.publish_mcp_mutation(target, method, args);
        events.try_recv().is_ok()
    }

    #[test]
    fn every_mcp_write_publishes_a_plugin_change() {
        for method in ["GenerateNavmesh", "FinalizeNavmesh", "SinkNavmesh", "DropNavmeshToGround"] {
            assert!(publishes("cell", method, &[]), "{method}");
        }
        for method in ["CompactToEsl", "SortMasters", "Reorder", "InsertFormLinkListElement", "ClosePlugin"] {
            assert!(publishes("plugin", method, &[]), "{method}");
        }
        for method in ["ApplyRecordJson", "Undo", "Redo", "SavePlugin", "DiscardPlugin"] {
            assert!(publishes("workspace", method, &[]), "{method}");
        }
        assert!(publishes("cell", "FindNavmeshCover", &[]));
        assert!(!publishes("workspace", "OpenPlugin", &[]));
        assert!(!publishes("backend", "GenerateLip", &[]));
    }

    #[test]
    fn a_deep_copy_publishes_only_when_applied() {
        let args = |apply: bool| [json!("A.esm"), json!("000800:A.esm"), json!("Patch.esp"), json!(apply)];
        assert!(!publishes("plugin", "DeepCopyAsOverride", &args(false)));
        assert!(publishes("plugin", "DeepCopyAsOverride", &args(true)));
    }

    #[test]
    fn an_innr_write_publishes_only_when_applied() {
        for method in ["MergeInnr", "ImportInnr"] {
            let args = |apply: bool| [json!("A.esp,B.esp"), json!("Patch.esp"), json!(apply)];
            assert!(!publishes("plugin", method, &args(false)), "{method}");
            assert!(publishes("plugin", method, &args(true)), "{method}");
        }
    }

    #[test]
    fn a_reference_remap_publishes_only_when_applied() {
        for (method, at) in [("ChangeReferencingRecords", 3), ("BatchChangeReferencingRecords", 2)] {
            let mut args = vec![json!("Patch.esp"); 4];
            args[at] = json!(false);
            assert!(!publishes("plugin", method, &args), "{method}");
            args[at] = json!(true);
            assert!(publishes("plugin", method, &args), "{method}");
        }
    }

    #[test]
    fn staged_tools_announce_the_plugin_they_change() {
        for method in ["MarkModified", "RebuildLocationRefs", "BuildSorterPatch"] {
            assert!(is_plugin_mutating_method(method), "{method}");
            assert_eq!(plugin_arg_index(method), Some(0), "{method}");
        }
        assert_eq!(plugin_arg_index("ImportPluginText"), None);
    }

    #[test]
    fn previs_writes_publish_only_when_applied() {
        for (method, apply_at) in [("PatchStamp", 6), ("PatchDisable", 3), ("Generate", 5), ("CellCleanup", 2)] {
            let mut args = vec![Value::Null; apply_at];
            args.push(json!(true));
            assert!(publishes("previs", method, &args), "{method}");
            args[apply_at] = json!(false);
            assert!(!publishes("previs", method, &args), "{method}");
        }
        assert!(publishes("previs", "PatchSave", &[json!("Patch.esp")]));
        for method in ["Scan", "PatchPlan", "ResolveOcTemplate", "Impact", "PatchBake"] {
            assert!(!publishes("previs", method, &[]), "{method}");
        }
        assert_eq!(plugin_arg_index("PatchDisable"), Some(1));
    }
}
