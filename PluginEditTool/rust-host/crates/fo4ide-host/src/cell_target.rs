use radicle_ffi::cells::{
    CellInfoData, ExteriorCellLayoutData, FormKeyData, NavmeshData, RecordSummary,
};
use radicle_ffi::EnvHandle;
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

mod base_objects;
pub(crate) mod geometry;

use crate::cell_session::ShownLands;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_session::SessionStore;

const DEFAULT_CELL_LIMIT: usize = 2000;
const MAX_PREVIEW_TRIANGLES: usize = 4000;

pub struct CellTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) sessions: Arc<SessionStore>,
    pub(crate) shown_land: ShownLands,
    pub(crate) geo_progress: Arc<geometry::CellGeoProgress>,
    pub(crate) navmesh_view: crate::cell_navmesh_view::NavmeshView,
    pub(crate) settings: Arc<RwLock<Settings>>,
}

impl CellTarget {
    pub fn new(runtime: RadicleRuntime) -> Self {
        Self::with_sessions(runtime, Arc::new(SessionStore::default()))
    }

    pub(crate) fn with_sessions(runtime: RadicleRuntime, sessions: Arc<SessionStore>) -> Self {
        Self {
            runtime,
            sessions,
            shown_land: ShownLands::default(),
            geo_progress: Arc::new(geometry::CellGeoProgress::default()),
            navmesh_view: Default::default(),
            settings: Default::default(),
        }
    }

    pub(crate) fn with_settings(mut self, settings: Arc<RwLock<Settings>>) -> Self {
        self.settings = settings;
        self
    }

    fn with_env<F>(&self, f: F) -> Result<Value, RpcError>
    where
        F: FnOnce(&EnvHandle) -> Result<Value, RpcError>,
    {
        let guard = self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Err(RpcError::new(
                "EnvironmentNotLoaded",
                "Load a Fallout 4 Data folder or MO2 profile before inspecting cells",
            ));
        };
        f(env)
    }

    fn list_cells(&self, args: &[Value]) -> Result<Value, RpcError> {
        let filter = normalize_filter(string_arg(args, 0));
        let query = string_arg(args, 1).trim().to_lowercase();
        let limit = parse_limit(args.get(2));

        self.with_env(|env| {
            let (entries, skipped_count) = env
                .list_cells_with_info()
                .map_err(|e| RpcError::new("CellListFailed", e.to_string()))?;
            let worldspaces = env.winners_of("WRLD").unwrap_or_default();

            let mut interior_count = 0usize;
            let mut exterior_count = 0usize;
            let mut matched_count = 0usize;
            let mut cells = Vec::new();

            for (summary, info) in &entries {
                if info.is_interior {
                    interior_count += 1;
                } else {
                    exterior_count += 1;
                }
                if !cell_matches_filter(info.is_interior, filter) {
                    continue;
                }
                if !cell_matches_query(summary, info, &query) {
                    continue;
                }
                matched_count += 1;
                if cells.len() < limit {
                    cells.push(cell_list_row_json(summary, info));
                }
            }

            let worldspace_rows: Vec<Value> = worldspaces
                .iter()
                .map(worldspace_row_json)
                .collect();

            Ok(json!({
                "filter": filter,
                "totalCount": entries.len(),
                "interiorCount": interior_count,
                "exteriorCount": exterior_count,
                "matchedCount": matched_count,
                "returnedCount": cells.len(),
                "skippedCount": skipped_count,
                "truncated": matched_count > limit,
                "cells": cells,
                "worldspaces": worldspace_rows,
            }))
        })
    }

    fn get_cell_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
        self.with_env(|env| {
            let (summary, info) = env
                .cell_get_info(plugin, local_id)
                .map_err(|e| RpcError::new("CellInfoFailed", e.to_string()))?;
            let layout = if !info.is_interior && info.has_grid {
                self.runtime
                    .library
                    .as_ref()
                    .and_then(|lib| lib.exterior_cell_layout_for(info.grid_x, info.grid_y).ok())
            } else {
                None
            };
            Ok(cell_detail_json(&summary, &info, layout.as_ref()))
        })
    }

    fn get_cell_sky(&self, args: &[Value]) -> Result<Value, RpcError> {
        let key = if args.len() == 1 || args.get(1).is_none_or(Value::is_null) {
            crate::cell_session::form_key_value(string_arg(args, 0).trim())?
        } else {
            let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
            FormKeyData {
                plugin: plugin.to_string(),
                local_id,
            }
        };
        self.with_env(|env| {
            let raw = env
                .cell_sky_json(&key)
                .map_err(|e| RpcError::new("CellSkyFailed", e.to_string()))?;
            serde_json::from_str(&raw)
                .map_err(|e| RpcError::new("CellSkyFailed", format!("Invalid JSON returned by Radicle: {e}")))
        })
    }

    fn get_cell_regions(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
        self.with_env(|env| {
            let regions = env
                .cell_get_regions(plugin, local_id)
                .map_err(|e| RpcError::new("CellRegionsFailed", e.to_string()))?;
            let items: Vec<Value> = regions.iter().map(form_key_json).collect();
            Ok(json!({
                "plugin": plugin,
                "localId": local_id,
                "formId": format_form_id(local_id),
                "count": items.len(),
                "regions": items,
            }))
        })
    }

    fn get_cell_previs(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
        self.with_env(|env| {
            let (_, info) = env
                .cell_get_info(plugin, local_id)
                .map_err(|e| RpcError::new("CellPrevisFailed", e.to_string()))?;
            let refs = env
                .cell_get_previs_references(plugin, local_id)
                .map_err(|e| RpcError::new("CellPrevisFailed", e.to_string()))?;
            let items: Vec<Value> = refs.iter().map(form_key_json).collect();
            Ok(json!({
                "plugin": plugin,
                "localId": local_id,
                "formId": format_form_id(local_id),
                "hasPrevisTimestamp": info.has_previs_timestamp,
                "previsTimestamp": info.previs_timestamp,
                "hasPrecombinedTimestamp": info.has_precombined_timestamp,
                "precombinedTimestamp": info.precombined_timestamp,
                "referenceCount": items.len(),
                "references": items,
            }))
        })
    }

    fn find_exterior_cell(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (world_plugin, world_local_id) = parse_form_key_args(args, 0, 1)?;
        let x = parse_i32_arg(args.get(2), "x")?;
        let y = parse_i32_arg(args.get(3), "y")?;
        self.with_env(|env| {
            let (summary, info, layout) = env
                .find_exterior_cell(world_plugin, world_local_id, x, y)
                .map_err(|e| RpcError::new("ExteriorCellNotFound", e.to_string()))?;
            Ok(cell_detail_json(&summary, &info, Some(&layout)))
        })
    }

    fn inspect_navmesh(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
        let mode = string_arg(args, 2).trim().to_lowercase();
        self.with_env(|env| {
            if mode == "navmesh" {
                let nav = env
                    .decode_navmesh(plugin, local_id)
                    .map_err(|e| RpcError::new("NavmeshDecodeFailed", e.to_string()))?;
                return Ok(json!({
                    "mode": "navmesh",
                    "navmeshCount": 1,
                    "navmeshes": [navmesh_json(plugin, local_id, None, &nav)],
                }));
            }

            let cell_navs = env
                .cell_navmeshes(plugin, local_id)
                .map_err(|e| RpcError::new("CellNavmeshFailed", e.to_string()))?;
            let items: Vec<Value> = cell_navs
                .iter()
                .map(|(summary, nav)| {
                    navmesh_json(
                        &summary.owner_plugin,
                        summary.local_id,
                        summary.editor_id.as_deref(),
                        nav,
                    )
                })
                .collect();
            Ok(json!({
                "mode": "cell",
                "cell": {
                    "plugin": plugin,
                    "localId": local_id,
                    "formId": format_form_id(local_id),
                },
                "navmeshCount": items.len(),
                "navmeshes": items,
            }))
        })
    }
}

impl RpcTarget for CellTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "ListCells" => self.list_cells(args),
            "GetCellInfo" => self.get_cell_info(args),
            "GetCellSky" => self.get_cell_sky(args),
            "GetCellRegions" => self.get_cell_regions(args),
            "GetCellPrevis" => self.get_cell_previs(args),
            "FindExteriorCell" => self.find_exterior_cell(args),
            "InspectNavmesh" => self.inspect_navmesh(args),
            "GetGeometryBatch" => geometry::get_geometry_batch(&self.runtime, &self.geo_progress, args),
            "GetGeometryBatchProgress" => geometry::get_geometry_batch_progress(&self.geo_progress),
            "GetTexture" => geometry::get_cell_texture(&self.runtime, args),
            "GetCollisionGeometry" => geometry::get_cell_collision_geometry(&self.runtime, args),
            "ListBaseObjects" => base_objects::list_base_objects(&self.runtime, args),
            _ => self.invoke_extended(method, args),
        }
    }
}

fn format_form_id(local_id: u32) -> String {
    format!("{local_id:08X}")
}

fn normalize_filter(raw: &str) -> &'static str {
    match raw.trim().to_ascii_lowercase().as_str() {
        "interior" => "interior",
        "exterior" => "exterior",
        _ => "all",
    }
}

fn cell_matches_filter(is_interior: bool, filter: &str) -> bool {
    match filter {
        "interior" => is_interior,
        "exterior" => !is_interior,
        _ => true,
    }
}

fn cell_matches_query(summary: &RecordSummary, info: &CellInfoData, query: &str) -> bool {
    if query.is_empty() {
        return true;
    }
    let form_hex = format_form_id(summary.local_id).to_lowercase();
    if form_hex.contains(query) || summary.owner_plugin.to_lowercase().contains(query) {
        return true;
    }
    if summary
        .editor_id
        .as_deref()
        .is_some_and(|edid| edid.to_lowercase().contains(query))
    {
        return true;
    }
    if summary
        .name_text
        .as_deref()
        .is_some_and(|name| name.to_lowercase().contains(query))
    {
        return true;
    }
    if info.has_grid {
        let coords = format!("{},{}", info.grid_x, info.grid_y);
        if coords.contains(query) {
            return true;
        }
    }
    false
}

fn parse_limit(val: Option<&Value>) -> usize {
    val.and_then(Value::as_u64)
        .map(|n| (n as usize).clamp(1, 20_000))
        .unwrap_or(DEFAULT_CELL_LIMIT)
}

fn parse_local_id(val: Option<&Value>) -> Result<u32, RpcError> {
    let Some(v) = val else {
        return Err(RpcError::new("InvalidArgument", "localId is required"));
    };
    if let Some(num) = v.as_u64() {
        return u32::try_from(num)
            .map_err(|_| RpcError::new("InvalidArgument", "localId exceeds u32 range"));
    }
    if let Some(text) = v.as_str() {
        let trimmed = text.trim();
        let hex = trimmed
            .strip_prefix("0x")
            .or_else(|| trimmed.strip_prefix("0X"))
            .unwrap_or(trimmed);
        if let Ok(parsed) = u32::from_str_radix(hex, 16) {
            return Ok(parsed);
        }
    }
    Err(RpcError::new(
        "InvalidArgument",
        "localId must be an unsigned integer or hex FormID string",
    ))
}

fn parse_form_key_args<'a>(
    args: &'a [Value],
    plugin_idx: usize,
    id_idx: usize,
) -> Result<(&'a str, u32), RpcError> {
    let plugin = string_arg(args, plugin_idx).trim();
    if plugin.is_empty() {
        return Err(RpcError::new("InvalidArgument", "plugin name is required"));
    }
    let local_id = parse_local_id(args.get(id_idx))?;
    Ok((plugin, local_id))
}

fn parse_i32_arg(val: Option<&Value>, label: &str) -> Result<i32, RpcError> {
    let Some(v) = val else {
        return Err(RpcError::new("InvalidArgument", format!("{label} is required")));
    };
    if let Some(num) = v.as_i64() {
        return i32::try_from(num)
            .map_err(|_| RpcError::new("InvalidArgument", format!("{label} out of i32 range")));
    }
    if let Some(text) = v.as_str() {
        if let Ok(parsed) = text.trim().parse::<i32>() {
            return Ok(parsed);
        }
    }
    Err(RpcError::new(
        "InvalidArgument",
        format!("{label} must be an integer"),
    ))
}

fn form_key_json(key: &FormKeyData) -> Value {
    json!({
        "plugin": key.plugin,
        "localId": key.local_id,
        "formId": format_form_id(key.local_id),
    })
}

fn opt_form_key_json(key: Option<&FormKeyData>) -> Value {
    key.map(form_key_json).unwrap_or(Value::Null)
}

fn worldspace_row_json(summary: &RecordSummary) -> Value {
    json!({
        "plugin": summary.owner_plugin,
        "localId": summary.local_id,
        "formId": format_form_id(summary.local_id),
        "editorId": summary.editor_id,
        "name": summary.name_text,
    })
}

fn cell_list_row_json(summary: &RecordSummary, info: &CellInfoData) -> Value {
    json!({
        "plugin": summary.owner_plugin,
        "localId": summary.local_id,
        "formId": format_form_id(summary.local_id),
        "editorId": summary.editor_id,
        "name": summary.name_text,
        "isInterior": info.is_interior,
        "flags": info.flags,
        "hasGrid": info.has_grid,
        "gridX": info.grid_x,
        "gridY": info.grid_y,
        "worldspace": opt_form_key_json(info.worldspace.as_ref()),
        "location": opt_form_key_json(info.location.as_ref()),
    })
}

fn cell_detail_json(
    summary: &RecordSummary,
    info: &CellInfoData,
    layout: Option<&ExteriorCellLayoutData>,
) -> Value {
    json!({
        "plugin": summary.owner_plugin,
        "localId": summary.local_id,
        "formId": format_form_id(summary.local_id),
        "editorId": summary.editor_id,
        "name": summary.name_text,
        "recordFlags": summary.record_flags,
        "deleted": summary.deleted,
        "hasFlags": info.has_flags,
        "flags": info.flags,
        "isInterior": info.is_interior,
        "hasGrid": info.has_grid,
        "gridX": info.grid_x,
        "gridY": info.grid_y,
        "hasLandFlags": info.has_land_flags,
        "landFlags": info.land_flags,
        "hasLighting": info.has_lighting,
        "lighting": {
            "ambientRgb": info.ambient_rgb,
            "directionalRgb": info.directional_rgb,
            "fogNear": info.fog_near,
            "fogFar": info.fog_far,
        },
        "hasWaterHeight": info.has_water_height,
        "waterHeight": info.water_height,
        "worldspace": opt_form_key_json(info.worldspace.as_ref()),
        "location": opt_form_key_json(info.location.as_ref()),
        "encounterZone": opt_form_key_json(info.encounter_zone.as_ref()),
        "lightingTemplate": opt_form_key_json(info.lighting_template.as_ref()),
        "imageSpace": opt_form_key_json(info.image_space.as_ref()),
        "water": opt_form_key_json(info.water.as_ref()),
        "acousticSpace": opt_form_key_json(info.acoustic_space.as_ref()),
        "musicType": opt_form_key_json(info.music_type.as_ref()),
        "hasPrevisTimestamp": info.has_previs_timestamp,
        "previsTimestamp": info.previs_timestamp,
        "hasPrecombinedTimestamp": info.has_precombined_timestamp,
        "precombinedTimestamp": info.precombined_timestamp,
        "waterCurrentCount": info.water_current_count,
        "waterEnvironmentMap": info.water_environment_map,
        "exteriorLayout": layout.map(|l| json!({
            "cellX": l.cell_x,
            "cellY": l.cell_y,
            "blockX": l.block_x,
            "blockY": l.block_y,
            "subblockX": l.subblock_x,
            "subblockY": l.subblock_y,
        })),
    })
}

fn compute_navmesh_bounds(nav: &NavmeshData) -> Value {
    let Some(first) = nav.vertices.first() else {
        return Value::Null;
    };
    let (mut min_x, mut max_x) = (first.x, first.x);
    let (mut min_y, mut max_y) = (first.y, first.y);
    let (mut min_z, mut max_z) = (first.z, first.z);
    for v in &nav.vertices[1..] {
        min_x = min_x.min(v.x);
        max_x = max_x.max(v.x);
        min_y = min_y.min(v.y);
        max_y = max_y.max(v.y);
        min_z = min_z.min(v.z);
        max_z = max_z.max(v.z);
    }
    json!({
        "minX": min_x,
        "maxX": max_x,
        "minY": min_y,
        "maxY": max_y,
        "minZ": min_z,
        "maxZ": max_z,
    })
}

fn navmesh_json(
    plugin: &str,
    local_id: u32,
    editor_id: Option<&str>,
    nav: &NavmeshData,
) -> Value {
    let preview_triangles: Vec<Value> = nav
        .triangles
        .iter()
        .take(MAX_PREVIEW_TRIANGLES)
        .map(|t| {
            json!({
                "vertices": t.vertices,
                "edges": t.edges,
                "clearance": t.clearance,
                "traversal": t.traversal,
                "flags": t.flags,
            })
        })
        .collect();
    let vertices: Vec<Value> = nav
        .vertices
        .iter()
        .map(|v| json!([v.x, v.y, v.z]))
        .collect();
    let edges: Vec<Value> = nav
        .edges
        .iter()
        .map(|e| {
            json!({
                "linkType": e.link_type,
                "navmesh": opt_form_key_json(e.navmesh.as_ref()),
                "triangle": e.triangle,
                "edge": e.edge,
            })
        })
        .collect();
    let doors: Vec<Value> = nav
        .doors
        .iter()
        .map(|d| {
            json!({
                "triangle": d.triangle,
                "crc": d.crc,
                "door": opt_form_key_json(d.door.as_ref()),
            })
        })
        .collect();

    json!({
        "plugin": plugin,
        "localId": local_id,
        "formId": format_form_id(local_id),
        "editorId": editor_id,
        "hasGeometry": nav.has_geometry,
        "version": nav.version,
        "parentWorld": opt_form_key_json(nav.parent_world.as_ref()),
        "parentCell": opt_form_key_json(nav.parent_cell.as_ref()),
        "gridX": nav.grid_x,
        "gridY": nav.grid_y,
        "vertexCount": nav.vertices.len(),
        "triangleCount": nav.triangles.len(),
        "edgeCount": nav.edges.len(),
        "doorCount": nav.doors.len(),
        "precutCount": nav.precut_count,
        "bounds": compute_navmesh_bounds(nav),
        "vertices": vertices,
        "triangles": preview_triangles,
        "edges": edges,
        "doors": doors,
        "trianglesTruncated": nav.triangles.len() > MAX_PREVIEW_TRIANGLES,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;

    #[test]
    fn parse_local_id_accepts_decimal_and_hex() {
        let sample_a = 4096u32 + 77;
        let sample_b = 8192u32 + 19;
        let hex_prefixed = format!("0x{sample_a:08X}");
        let hex_plain = format!("{sample_b:08X}");
        assert_eq!(parse_local_id(Some(&json!(42))).unwrap(), 42);
        assert_eq!(parse_local_id(Some(&json!(hex_prefixed))).unwrap(), sample_a);
        assert_eq!(parse_local_id(Some(&json!(hex_plain))).unwrap(), sample_b);
        assert!(parse_local_id(Some(&json!("not-hex"))).is_err());
        assert!(parse_local_id(None).is_err());
    }

    #[test]
    fn interior_filter_never_includes_exterior_cells() {
        assert!(cell_matches_filter(true, "interior"));
        assert!(!cell_matches_filter(false, "interior"));
        assert!(cell_matches_filter(false, "exterior"));
        assert!(!cell_matches_filter(true, "exterior"));
        assert!(cell_matches_filter(true, "all"));
        assert!(cell_matches_filter(false, "all"));
    }

    #[test]
    fn cell_target_reports_environment_not_loaded_without_dll() {
        let runtime = RadicleRuntime::without_library();
        let target = CellTarget::new(runtime);
        let err = target.invoke("ListCells", &[]).unwrap_err();
        assert_eq!(err.kind, "EnvironmentNotLoaded");

        let sample_id = format!("{:08X}", 2048u32 + 5);
        let err_info = target
            .invoke("GetCellInfo", &[json!("SampleMaster.esm"), json!(sample_id)])
            .unwrap_err();
        assert_eq!(err_info.kind, "EnvironmentNotLoaded");

        let err_sky = target
            .invoke("GetCellSky", &[json!("SampleMaster.esm"), json!(sample_id)])
            .unwrap_err();
        assert_eq!(err_sky.kind, "EnvironmentNotLoaded");

        let err_sky_key = target
            .invoke("GetCellSky", &[json!(format!("{sample_id}:SampleMaster.esm"))])
            .unwrap_err();
        assert_eq!(err_sky_key.kind, "EnvironmentNotLoaded");

        let err_unknown = target.invoke("DoesNotExist", &[]).unwrap_err();
        assert_eq!(err_unknown.kind, "UnknownMethod");
    }
}
