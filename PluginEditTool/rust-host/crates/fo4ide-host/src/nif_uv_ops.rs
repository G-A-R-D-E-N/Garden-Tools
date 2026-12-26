use std::path::Path;

use radicle_ffi::nif_uv::{UvMesh, UvTransformParams};
use radicle_ffi::RadicleError;
use serde_json::{json, Value};

use crate::nif_io::{block_arg, finite_f64, json_arg, json_text, radicle_error, require_radicle};
use crate::nif_target::NifTarget;
use crate::rpc::{bool_arg, string_arg, RpcError};

fn refuse(message: impl Into<String>) -> RpcError {
    RpcError::new("UvOpFailed", message)
}

fn floats(body: &Value, key: &str) -> Result<Vec<f32>, RpcError> {
    match body.get(key) {
        None | Some(Value::Null) => Ok(Vec::new()),
        Some(Value::Array(items)) => items
            .iter()
            .map(|item| {
                item.as_f64()
                    .map(|n| n as f32)
                    .filter(|n| n.is_finite())
                    .ok_or_else(|| refuse(format!("{key} must hold only finite numbers")))
            })
            .collect(),
        Some(_) => Err(refuse(format!("{key} must be an array of numbers"))),
    }
}

fn whole(item: &Value, key: &str) -> Result<u32, RpcError> {
    item.as_u64()
        .and_then(|n| u32::try_from(n).ok())
        .ok_or_else(|| refuse(format!("{key} must hold only whole numbers from 0 to {}", u32::MAX)))
}

fn indices(body: &Value, key: &str) -> Result<Vec<u32>, RpcError> {
    match body.get(key) {
        None | Some(Value::Null) => Ok(Vec::new()),
        Some(Value::Array(items)) => items.iter().map(|i| whole(i, key)).collect(),
        Some(_) => Err(refuse(format!("{key} must be an array of whole numbers"))),
    }
}

fn number(body: &Value, key: &str) -> Result<f64, RpcError> {
    body.get(key)
        .and_then(Value::as_f64)
        .filter(|n| n.is_finite())
        .ok_or_else(|| refuse(format!("{key} is required and must be a finite number")))
}

fn finite_array(values: &[f32]) -> Result<Value, RpcError> {
    if values.iter().any(|v| !v.is_finite()) {
        return Err(refuse("result not finite"));
    }
    Ok(json!(values))
}

struct UvInput {
    uvs: Vec<f32>,
    positions: Vec<f32>,
    tris: Vec<u32>,
    selection: Vec<u32>,
    hidden: Vec<u32>,
    ids: Vec<u32>,
}

impl UvInput {
    fn mesh(&self) -> UvMesh<'_> {
        UvMesh {
            vertex_count: self.uvs.len() / 2,
            uvs: &self.uvs,
            positions: &self.positions,
            tris: &self.tris,
            ids: &self.ids,
            selection: &self.selection,
            hidden: &self.hidden,
        }
    }
}

fn read_input(body: &Value, lib: &radicle_ffi::RadicleLibrary, positions: bool, ids: bool) -> Result<UvInput, RpcError> {
    let uvs = floats(body, "uvs")?;
    if uvs.len() % 2 != 0 {
        return Err(refuse("uvs must hold 2 floats per vertex"));
    }
    let count = uvs.len() / 2;
    let positions = if positions { floats(body, "positions")? } else { Vec::new() };
    if !positions.is_empty() && positions.len() != 3 * count {
        return Err(refuse("positions must hold 3 floats per UV vertex"));
    }
    let tris = indices(body, "tris")?;
    let ids = if ids {
        lib.uv_islands(count, &tris).map_err(|e| radicle_error("UvOpFailed", e))?
    } else {
        Vec::new()
    };
    Ok(UvInput {
        uvs,
        positions,
        tris,
        selection: indices(body, "selection")?,
        hidden: indices(body, "hidden")?,
        ids,
    })
}

fn uv_fail(err: RadicleError) -> RpcError {
    radicle_error("UvOpFailed", err)
}

fn uvs_reply(uvs: Vec<f32>) -> Result<Value, RpcError> {
    Ok(json!({ "uvs": finite_array(&uvs)? }))
}

/// Upper bound on a topology request's vertex count (well above any real NIF shape), so a hostile
/// `vertex_count` cannot make Radicle allocate per-vertex tables for billions of vertices.
const MAX_TOPOLOGY_VERTICES: usize = 1 << 22;

fn topology_vertex_count(body: &Value) -> Result<usize, RpcError> {
    let count = whole(body.get("vertex_count").unwrap_or(&Value::Null), "vertex_count")? as usize;
    if count > MAX_TOPOLOGY_VERTICES {
        return Err(refuse(&format!("vertex_count {count} exceeds the limit of {MAX_TOPOLOGY_VERTICES}")));
    }
    Ok(count)
}

fn topology_op(lib: &radicle_ffi::RadicleLibrary, op: &str, body: &Value) -> Result<Value, RpcError> {
    if op == "islands" {
        let tris = indices(body, "tris")?;
        let count = topology_vertex_count(body)?;
        return Ok(json!({ "ids": lib.uv_islands(count, &tris).map_err(uv_fail)? }));
    }
    let count = topology_vertex_count(body)?;
    let seams = indices(body, "seams")?;
    if seams.len() % 2 != 0 {
        return Err(refuse("seams must hold 2 vertices per edge"));
    }
    let plan = lib.uv_split_plan(count, &indices(body, "tris")?, &seams).map_err(uv_fail)?;
    Ok(json!({ "sources": plan.sources, "tris": plan.tris }))
}

fn run_op(lib: &radicle_ffi::RadicleLibrary, op: &str, body: &Value) -> Result<Value, RpcError> {
    if !body.is_object() {
        return Err(refuse("the UV operation arguments must be an object"));
    }
    if matches!(op, "islands" | "split_plan") {
        return topology_op(lib, op, body);
    }
    let needs_positions = matches!(op, "smart_project" | "lscm_unwrap" | "tri_stretch" | "average_scale" | "stitch");
    let needs_ids = matches!(op, "pack" | "smart_project" | "lscm_unwrap" | "average_scale" | "stitch");
    let input = read_input(body, lib, needs_positions, needs_ids)?;
    run_mesh_op(lib, op, body, &input.mesh())
}

fn run_mesh_op(lib: &radicle_ffi::RadicleLibrary, op: &str, body: &Value, mesh: &UvMesh<'_>) -> Result<Value, RpcError> {
    match op {
        "pack" => {
            let r = lib.uv_pack(mesh, number(body, "margin")?).map_err(uv_fail)?;
            Ok(json!({ "fits": r.fits, "uvs": finite_array(&r.uvs)? }))
        }
        "smart_project" => {
            let r = lib.uv_smart_project(mesh, number(body, "margin")?).map_err(uv_fail)?;
            Ok(json!({ "fits": r.fits, "projected": r.projected, "skipped": r.skipped, "uvs": finite_array(&r.uvs)? }))
        }
        "lscm_unwrap" => {
            let pins = indices(body, "pin_vertices")?;
            let pin_uvs = floats(body, "pin_uvs")?;
            if pin_uvs.len() != 2 * pins.len() {
                return Err(refuse("pin_uvs must hold 2 floats per pin vertex"));
            }
            let r = lib.uv_lscm_unwrap(mesh, &pins, &pin_uvs).map_err(uv_fail)?;
            Ok(json!({ "unwrapped": r.unwrapped, "skipped": r.skipped, "uvs": finite_array(&r.uvs)? }))
        }
        "tri_stretch" => Ok(json!({ "values": finite_array(&lib.uv_tri_stretch(mesh).map_err(uv_fail)?)? })),
        "average_scale" => uvs_reply(lib.uv_average_scale(mesh).map_err(uv_fail)?),
        "overlapping_faces" => Ok(json!({ "faces": lib.uv_overlapping_faces(mesh).map_err(uv_fail)? })),
        "seams_in_selection" => Ok(json!({ "pairs": lib.uv_seams_in_selection(mesh).map_err(uv_fail)? })),
        _ => run_edit_op(lib, op, body, mesh),
    }
}

fn run_edit_op(lib: &radicle_ffi::RadicleLibrary, op: &str, body: &Value, mesh: &UvMesh<'_>) -> Result<Value, RpcError> {
    match op {
        "relax" => uvs_reply(lib.uv_relax(mesh, number(body, "iterations")?).map_err(uv_fail)?),
        "stitch" => uvs_reply(lib.uv_stitch(mesh, number(body, "eps")?).map_err(uv_fail)?),
        "merge_at_centre" => uvs_reply(lib.uv_merge_at_centre(mesh).map_err(uv_fail)?),
        "merge_by_distance" => uvs_reply(lib.uv_merge_by_distance(mesh, number(body, "distance")?).map_err(uv_fail)?),
        "align" => {
            let axis = whole(body.get("axis").unwrap_or(&Value::Null), "axis")?;
            let to = whole(body.get("to").unwrap_or(&Value::Null), "to")?;
            uvs_reply(lib.uv_align(mesh, axis, to).map_err(uv_fail)?)
        }
        "snap_grid" => uvs_reply(lib.uv_snap_grid(mesh, number(body, "step")?).map_err(uv_fail)?),
        "snap_pixels" => {
            let centre = body.get("centre").and_then(Value::as_bool).unwrap_or(false);
            uvs_reply(lib.uv_snap_pixels(mesh, number(body, "width")?, number(body, "height")?, centre).map_err(uv_fail)?)
        }
        "clamp_tile" => uvs_reply(lib.uv_clamp_tile(mesh).map_err(uv_fail)?),
        other => Err(refuse(format!("unknown UV operation '{other}'"))),
    }
}

// Invariant: 0 is the first UV set and 2 the second.
fn uv_channel(value: Option<&Value>) -> Result<u32, RpcError> {
    match value {
        None | Some(Value::Null) => Ok(0),
        Some(v) => match v.as_u64() {
            Some(0) => Ok(0),
            Some(2) => Ok(2),
            _ => Err(RpcError::new("InvalidChannel", "channel must be 0 or 2")),
        },
    }
}

impl NifTarget {
    pub(crate) fn uv_op(&self, args: &[Value]) -> Result<Value, RpcError> {
        let op = string_arg(args, 0).to_string();
        let outcome = json_arg(args, 1, "the UV arguments")
            .map_err(|e| refuse(format!("the UV arguments are not JSON: {}", e.message)))
            .and_then(|body| run_op(require_radicle(&self.runtime)?, &op, &body));
        json_text(outcome)
    }

    pub(crate) fn uv_get(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            let lib = require_radicle(&self.runtime)?;
            let fail = |e| radicle_error("NifParseFailed", e);
            let mut shapes = Vec::new();
            for i in 0..doc.shape_count().map_err(fail)? {
                let uvs = doc.shape_uvs(i).map_err(fail)?;
                let tris: Vec<u32> = doc.shape_triangles(i).map_err(fail)?.into_iter().map(u32::from).collect();
                let islands = lib.uv_islands(uvs.len() / 2, &tris).map_err(fail)?;
                shapes.push(json!({
                    "block": doc.shape_block(i).map_err(fail)?,
                    "name": doc.shape_name(i).map_err(fail)?,
                    "verts": uvs.len() / 2,
                    "uvs": uvs,
                    "tris": tris,
                    "islands": islands,
                }));
            }
            Ok(json!({ "shapes": shapes }))
        }))
    }

    pub(crate) fn uv_transform(&self, args: &[Value]) -> Result<Value, RpcError> {
        let block = block_arg(args, 1, "block")?;
        let channel = uv_channel(args.get(2))?;
        let input = string_arg(args, 0);
        let overwrite = bool_arg(args, 9);
        let source = Path::new(input.trim());
        let stamp = self.source_hash(source);
        let (out, doc) = self.open_edit(input, string_arg(args, 8), overwrite)?;
        let lib = require_radicle(&self.runtime)?;
        let fail = |e| radicle_error("UvTransformFailed", e);
        let shape = crate::nif_target::shape_index_for_block(&doc, block)?;
        let uvs = if channel == 2 { doc.shape_uvs2(shape) } else { doc.shape_uvs(shape) }.map_err(fail)?;
        if uvs.is_empty() {
            return Err(RpcError::new("UvTransformFailed", "the shape has no UV set on this channel"));
        }
        let count = uvs.len() / 2;
        let selection: Vec<u32> = (0..count as u32).collect();
        let mesh = UvMesh { vertex_count: count, uvs: &uvs, selection: &selection, ..UvMesh::default() };
        let pivot = lib.uv_resolve_pivot(&mesh, 2).map_err(fail)?;
        let params = UvTransformParams {
            translate: [finite_f64(args, 3, 0.0), finite_f64(args, 4, 0.0)],
            scale: [finite_f64(args, 5, 1.0), finite_f64(args, 6, 1.0)],
            rotation_radians: finite_f64(args, 7, 0.0).to_radians(),
            pivot: [f64::from(pivot[0]), f64::from(pivot[1])],
        };
        let moved = lib.uv_transform(&mesh, &params).map_err(fail)?;
        let key = if channel == 2 { "uvs2" } else { "uvs" };
        let edits = json!([{ "id": block, "key": key, "value": finite_array(&moved)? }]);
        let bytes = doc.apply_edits_json(&edits.to_string()).map_err(|e| radicle_error("NifEditFailed", e))?;
        self.require_unchanged(source, &stamp)?;
        self.guard.write_output(&out, &bytes, overwrite)?;
        Ok(Value::String(format!("set OK (in-process)\nSaved: {}", out.display())))
    }
}
