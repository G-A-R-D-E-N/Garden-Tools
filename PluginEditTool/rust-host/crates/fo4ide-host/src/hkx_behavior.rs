use radicle_ffi::hkx::HkxDoc;
use serde_json::{json, Value};

use crate::hkx_target::{hkx_fail, limit_arg, HkxTarget, DEFAULT_LIMIT};
use crate::rpc::{string_arg, RpcError};

const NODE_KINDS: [&str; 17] = [
    "other", "state_machine", "blender", "clip", "selector", "layer", "pose_matching", "modifier_generator",
    "state_tagging", "cyclic_blend_transition", "offset_animation", "behavior_graph_swap", "bone_switch",
    "behavior_reference", "gamebryo_sequence", "dynamic_animation_tagging", "reference_pose",
];
const EDGE_ROLES: [&str; 7] = ["unknown", "wrapped", "offset_clip", "selected", "layer", "bone_switch_child", "blend_child"];

fn label(names: &[&'static str], value: i32, fallback: &'static str) -> &'static str {
    usize::try_from(value).ok().and_then(|i| names.get(i)).copied().unwrap_or(fallback)
}

fn nodes(doc: &HkxDoc, count: usize) -> Result<Vec<Value>, RpcError> {
    (0..count)
        .map(|i| {
            let info = doc.behavior_node_info(i).map_err(hkx_fail)?;
            Ok(json!({
                "index": i,
                "name": doc.behavior_node_name(i).map_err(hkx_fail)?,
                "class_name": doc.behavior_node_class(i).map_err(hkx_fail)?,
                "object": info.object,
                "kind": label(&NODE_KINDS, info.kind, "other"),
                "kind_index": info.kind_index,
            }))
        })
        .collect()
}

fn edges(doc: &HkxDoc, count: usize) -> Result<Vec<Value>, RpcError> {
    (0..count)
        .map(|i| {
            let info = doc.behavior_edge_info(i).map_err(hkx_fail)?;
            Ok(json!({
                "parent": info.parent,
                "child": info.child,
                "role": label(&EDGE_ROLES, info.role, "unknown"),
                "slot": info.slot,
                "weight": info.weight,
                "has_bone_weights": info.has_bone_weights != 0,
            }))
        })
        .collect()
}

fn variables(doc: &HkxDoc, count: usize) -> Result<Vec<Value>, RpcError> {
    (0..count)
        .map(|i| {
            let info = doc.behavior_variable_info(i).map_err(hkx_fail)?;
            let mut row = json!({
                "index": i,
                "name": doc.behavior_variable_name(i).map_err(hkx_fail)?,
                "type": info.r#type,
                "role": info.role,
                "word": info.word,
                "int_value": info.int_value,
                "real_value": info.real_value,
            });
            if info.has_vector != 0 {
                row["vector"] = json!(info.vector);
            }
            Ok(row)
        })
        .collect()
}

impl HkxTarget {
    pub(crate) fn behavior_model(&self, args: &[Value]) -> Result<Value, RpcError> {
        let limit = limit_arg(args, 1, DEFAULT_LIMIT);
        let doc = self.open(string_arg(args, 0))?;
        let summary = doc.behavior_summary().map_err(hkx_fail)?;
        let diagnostics = (0..summary.diagnostic_count.min(limit))
            .map(|i| doc.behavior_diagnostic(i).map_err(hkx_fail))
            .collect::<Result<Vec<_>, _>>()?;
        let edge_total = doc.behavior_edge_count().map_err(hkx_fail)?;
        let events = (0..summary.event_count.min(limit))
            .map(|i| Ok(json!({ "index": i, "name": doc.behavior_event_name(i).map_err(hkx_fail)?, "flags": doc.behavior_event_info(i).map_err(hkx_fail)?.flags })))
            .collect::<Result<Vec<_>, RpcError>>()?;
        let state_machines = (0..summary.state_machine_count.min(limit))
            .map(|i| {
                let info = doc.behavior_state_machine_info(i).map_err(hkx_fail)?;
                Ok(json!({ "index": i, "node": info.node, "start_state_id": info.start_state_id, "state_count": info.state_count, "wildcard_count": info.wildcard_count }))
            })
            .collect::<Result<Vec<_>, RpcError>>()?;
        let states = (0..summary.state_count.min(limit))
            .map(|i| {
                let info = doc.behavior_state_info(i).map_err(hkx_fail)?;
                Ok(json!({ "index": i, "name": doc.behavior_state_name(i).map_err(hkx_fail)?, "state_machine": info.state_machine, "state_id": info.state_id, "generator_node": info.generator_node, "transition_count": info.transition_count }))
            })
            .collect::<Result<Vec<_>, RpcError>>()?;
        let transitions = (0..summary.transition_count.min(limit))
            .map(|i| {
                let info = doc.behavior_transition_info(i).map_err(hkx_fail)?;
                Ok(json!({ "index": i, "state_machine": info.state_machine, "state": info.state, "event_id": info.event_id, "to_state_id": info.to_state_id, "priority": info.priority, "flags": info.flags }))
            })
            .collect::<Result<Vec<_>, RpcError>>()?;
        let clips = (0..summary.clip_count.min(limit))
            .map(|i| {
                let info = doc.behavior_clip_info(i).map_err(hkx_fail)?;
                Ok(json!({ "index": i, "animation": doc.behavior_clip_animation(i).map_err(hkx_fail)?, "node": info.node, "mode": info.mode, "playback_speed": info.playback_speed, "trigger_count": info.trigger_count }))
            })
            .collect::<Result<Vec<_>, RpcError>>()?;
        Ok(json!({
            "graph_name": doc.behavior_graph_name().map_err(hkx_fail)?,
            "root_node": summary.root_node,
            "events": events,
            "variables": variables(&doc, summary.variable_count.min(limit))?,
            "nodes": nodes(&doc, summary.node_count.min(limit))?,
            "edges": edges(&doc, edge_total.min(limit))?,
            "event_total": summary.event_count,
            "variable_total": summary.variable_count,
            "node_total": summary.node_count,
            "edge_total": edge_total,
            "state_total": summary.state_count,
            "state_machines": state_machines,
            "states": states,
            "transitions": transitions,
            "clips": clips,
            "diagnostics": diagnostics,
        }))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn node_kinds_and_edge_roles_are_named_like_the_ui_reads_them() {
        assert_eq!(label(&NODE_KINDS, 1, "other"), "state_machine");
        assert_eq!(label(&NODE_KINDS, 16, "other"), "reference_pose");
        assert_eq!(label(&NODE_KINDS, 99, "other"), "other");
        assert_eq!(label(&EDGE_ROLES, 6, "unknown"), "blend_child");
        assert_eq!(label(&EDGE_ROLES, -1, "unknown"), "unknown");
    }
}
