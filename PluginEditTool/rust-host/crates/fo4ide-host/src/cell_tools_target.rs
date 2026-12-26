use radicle_ffi::cell_tools::WorkshopSetup;
use radicle_ffi::cells::FormKeyData;
use radicle_ffi::{EnvHandle, RadicleError, RadicleStatus};
use serde_json::{json, Map, Value};

use crate::cell_edit_args::object_arg;
use crate::cell_read_target::{id_arg, int_arg, key_arg, navmesh_paging, page_json, read_error, NavPaging};
use crate::cell_session::{form_key_text, rpc_error, session_key};
use crate::cell_target::CellTarget;
use crate::cell_tools_args::{batch_selection, cleanup_request, key_value, optional_key_value, size_triple};
use crate::rpc::RpcError;

const BATCH_PREVIEW_SAMPLE: usize = 50;

fn parse_json(text: &str, kind: &str) -> Result<Value, RpcError> {
    serde_json::from_str(text).map_err(|e| RpcError::new(kind, e.to_string()))
}

fn audit_json(mut report: Value, scope: &str, target: String, paging: &NavPaging) -> Value {
    let findings = report["findings"].as_array().cloned().unwrap_or_default();
    let count = |kind: &str| findings.iter().filter(|f| f["kind"] == kind).count();
    let total = findings.len();
    let items: Vec<Value> = findings.iter().skip(paging.offset).take(paging.limit).cloned().collect();
    let truncated = paging.offset.saturating_add(items.len()) < total;
    let mut out = page_json(items, total, paging.offset);
    for name in ["navmeshes", "triangles", "skippedTriangles", "components", "outerEdges", "unreadable"] {
        out[name] = report[name].take();
    }
    out["scope"] = json!(scope);
    out["target"] = json!(target);
    out["brokenLinks"] = json!(count("brokenLink"));
    out["openBorderEdges"] = json!(count("openBorderEdge"));
    out["islands"] = json!(count("island"));
    out["truncated"] = json!(truncated);
    out
}

fn text_or_empty(value: &Value) -> Value {
    json!(value.as_str().unwrap_or_default())
}

impl CellTarget {
    pub(crate) fn invoke_tools(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetReferenceRelations" => self.reference_relations(args),
            "CheckNavmesh" => self.check_navmesh(args),
            "GetNavmeshAudit" => self.navmesh_audit(args),
            "PlanCellCleanup" => self.plan_cell_cleanup(args),
            "GetWorldRegions" => self.world_regions(args),
            "FindPlacedBatchTargets" => self.find_batch_targets(args),
            "PlanCollection" => self.plan_collection(args),
            "ValidateWorkshopSetup" => self.validate_workshop(args),
            _ => self.invoke_world_tools(method, args),
        }
    }

    fn reference_relations(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = key_arg(args, 0, "ReferenceFormKeyMissing", "Reference FormKey")?;
        self.with_state(|env, _| {
            let text = env.reference_relations_json(&key).map_err(|err| match err {
                RadicleError::Api { status: RadicleStatus::InvalidArgument, .. } => {
                    rpc_error("PlacedReferenceUnsupported", &err)
                }
                other => read_error("ReferenceReadFailed", "PlacedReferenceNotFound", other),
            })?;
            parse_json(&text, "ReferenceReadFailed")
        })
    }

    fn check_navmesh(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = key_arg(args, 0, "NavmeshArgumentsMissing", "Navmesh FormKey")?;
        self.with_state(|env, _| {
            let text = env
                .check_navmesh_json(&key)
                .map_err(|e| read_error("NavmeshReadFailed", "NavmeshNotFound", e))?;
            parse_json(&text, "NavmeshReadFailed")
        })
    }

    fn navmesh_audit(&self, args: &[Value]) -> Result<Value, RpcError> {
        let id = id_arg(args, 0, "NavmeshArgumentsMissing", "Worldspace or cell")?;
        let paging = navmesh_paging(int_arg(args, 1)?, int_arg(args, 2)?)?;
        self.with_state(|env, _| {
            let failed = |e: RadicleError| rpc_error("NavmeshReadFailed", &e);
            let (scope, key): (&str, FormKeyData) =
                if let Some(world) = env.resolve_worldspace_id(&id).map_err(failed)? {
                    ("worldspace", world)
                } else if let Some(cell) = env.resolve_cell_id(&id).map_err(failed)? {
                    ("cell", cell)
                } else {
                    return Ok(json!({ "error": format!("Worldspace or cell not found: {id}") }));
                };
            let text = env.audit_navmeshes_json(&key, scope == "worldspace").map_err(failed)?;
            let report = parse_json(&text, "NavmeshReadFailed")?;
            Ok(audit_json(report, scope, form_key_text(&key), &paging))
        })
    }

    fn plan_cell_cleanup(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (cell_id, patch, options) = cleanup_request(args)?;
        {
            let sessions = self.sessions.lock().expect("workspace sessions lock poisoned");
            session_key(&sessions, &patch)
                .map_err(|e| RpcError::new("TargetPluginNotLoaded", e.message))?;
        }
        self.with_state(|env, _| {
            let cell = Self::cell_from_id(env, &cell_id)?;
            let text = env
                .plan_cell_cleanup_json(&cell, &options)
                .map_err(|e| read_error("CellCleanupFailed", "CellNotFound", e))?;
            let mut plan = parse_json(&text, "CellCleanupFailed")?;
            plan["plugin"] = json!(patch);
            Ok(plan)
        })
    }

    fn world_regions(&self, args: &[Value]) -> Result<Value, RpcError> {
        let world = key_arg(args, 0, "WorldMissing", "Worldspace FormKey")?;
        self.with_state(|env, _| {
            let text = env
                .world_regions_json(&world)
                .map_err(|e| rpc_error("RegionReadFailed", &e))?;
            parse_json(&text, "RegionReadFailed")
        })
    }

    fn find_batch_targets(&self, args: &[Value]) -> Result<Value, RpcError> {
        let selection = batch_selection(&object_arg(args, 0, "request")?)?;
        self.with_state(|env, _| {
            let targets = env
                .collect_batch_targets(&selection)
                .map_err(|e| rpc_error("BatchPreviewFailed", &e))?;
            let matched = targets.references.len();
            let limit = env.batch_target_limit().map_err(|e| rpc_error("BatchPreviewFailed", &e))?;
            let sample: Vec<String> =
                targets.references.iter().take(BATCH_PREVIEW_SAMPLE).map(form_key_text).collect();
            Ok(json!({
                "matched": matched,
                "cells": targets.cells,
                "limit": limit,
                "overLimit": matched > limit,
                "sample": sample,
            }))
        })
    }

    fn plan_collection(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = Value::Object(object_arg(args, 0, "request")?).to_string();
        self.with_state(|env, _| {
            let text = env
                .plan_collection_json(&request)
                .map_err(|e| rpc_error("CollectionPlanFailed", &e))?;
            parse_json(&text, "CollectionPlanFailed")
        })
    }

    fn validate_workshop(&self, args: &[Value]) -> Result<Value, RpcError> {
        let request = object_arg(args, 0, "request")?;
        self.with_state(|env, _| {
            let (setup, context) = workshop_request(env, &request)?;
            let text = env
                .validate_workshop_setup_json(&setup)
                .map_err(|e| rpc_error(WORKSHOP_FAILED, &e))?;
            Ok(workshop_report(parse_json(&text, WORKSHOP_FAILED)?, &context))
        })
    }
}

const WORKSHOP_FAILED: &str = "WorkshopValidateFailed";

pub(crate) fn workshop_report(mut report: Value, context: &Value) -> Value {
    json!({
        "issues": report["issues"].take(),
        "linkedPrimitive": text_or_empty(&report["linkedPrimitive"]),
        "location": text_or_empty(&report["location"]),
        "keywords": context["keywords"].clone(),
    })
}

/// The setup Radicle validates or applies, and the workshop context it came from.
pub(crate) fn workshop_request(
    env: &EnvHandle,
    request: &Map<String, Value>,
) -> Result<(WorkshopSetup, Value), RpcError> {
    const CODE: &str = "AuthoringArgumentsInvalid";
    let workbench = key_value(request.get("workbench"), CODE, "workbench")?;
    let primitive = optional_key_value(request.get("primitive"), CODE, "primitive")?;
    let location = optional_key_value(request.get("location"), CODE, "location")?;
    let base = optional_key_value(request.get("primitiveBase"), CODE, "primitiveBase")?;
    let primitive_size = size_triple(request.get("size"));
    let context = env.workshop_context_json(location.as_ref()).map_err(|err| match err {
        RadicleError::Api { status: RadicleStatus::InvalidArgument, .. } => {
            rpc_error("WorkshopLocationInvalid", &err)
        }
        other => read_error(WORKSHOP_FAILED, "WorkshopKeywordMissing", other),
    })?;
    let context = parse_json(&context, WORKSHOP_FAILED)?;
    let default_base = optional_key_value(context.get("primitiveBase"), WORKSHOP_FAILED, "primitiveBase")?;
    let keyword = key_value(context.get("primitiveKeyword"), WORKSHOP_FAILED, "primitiveKeyword")?;
    let setup = WorkshopSetup {
        workbench,
        primitive_keyword: keyword,
        primitive,
        location,
        primitive_base: base.or(default_base),
        primitive_size,
    };
    Ok((setup, context))
}

#[cfg(test)]
#[path = "cell_tools_target_tests.rs"]
mod tests;
