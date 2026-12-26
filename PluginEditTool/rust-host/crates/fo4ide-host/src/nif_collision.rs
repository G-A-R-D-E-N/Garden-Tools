use radicle_ffi::nif::{NifCollisionPlain, NifDoc, NifTransform};
use serde_json::{json, Value};

use crate::nif_io::{json_text, radicle_error, radicle_json, require_radicle};
use crate::nif_target::state::{transform_json, NifTarget};
use crate::rpc::{string_arg, RpcError};

impl NifTarget {
    pub(crate) fn collision_names(&self) -> Result<Value, RpcError> {
        let lib = require_radicle(&self.runtime)?;
        let guard = self.runtime.env_state.read().expect("env_state lock poisoned");
        let Some(env) = guard.env.as_ref() else {
            return Ok(json!({ "layers": [], "materials": [] }));
        };
        let table = lib
            .collision_name_table(env)
            .map_err(|e| radicle_error("CollisionNamesFailed", e))?;
        let rows = |items: &[(u32, String)]| -> Vec<Value> {
            items.iter().map(|(index, name)| json!({ "index": index, "name": name })).collect()
        };
        Ok(json!({ "layers": rows(&table.layers), "materials": rows(&table.materials) }))
    }

    pub(crate) fn collision_layers(&self) -> Result<Value, RpcError> {
        Ok(self.collision_names()?["layers"].clone())
    }

    pub(crate) fn collision_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(path, _, doc)| {
            let mut report = radicle_json(doc.collision_report_json(), "NifCollisionFailed")?;
            let names = self.collision_names()?;
            name_layers(&mut report, &names["layers"]);
            report["source"] = json!(self.source_hash(&path));
            Ok(report)
        }))
    }

    pub(crate) fn collision_geo(&self, args: &[Value]) -> Result<Value, RpcError> {
        let opened = self.open(string_arg(args, 0));
        json_text(opened.and_then(|(_, _, doc)| {
            let plain = doc.collision_plain().map_err(|e| radicle_error("NifCollisionFailed", e))?;
            Ok(plain_json(&plain, &doc))
        }))
    }
}

fn name_layers(report: &mut Value, layers: &Value) {
    let systems = report["systems"].as_array_mut().into_iter().flatten();
    for body in systems.filter_map(|s| s["bodies"].as_array_mut()).flatten() {
        let name = layers
            .as_array()
            .and_then(|rows| rows.iter().find(|row| row["index"] == body["layer"]))
            .map_or_else(|| json!(""), |row| row["name"].clone());
        body["layerName"] = name;
    }
}

pub(crate) fn plain_json(plain: &NifCollisionPlain, doc: &NifDoc) -> Value {
    let bodies: Vec<Value> = plain
        .bodies
        .iter()
        .map(|b| {
            json!({
                "collisionIndex": b.collision_index,
                "body": b.body,
                "layer": b.layer,
                "dynamic": b.dynamic != 0,
                "triggerType": b.trigger_type,
                "mass": (b.has_mass != 0).then_some(b.mass),
                "centerOfMass": (b.has_center_of_mass != 0).then_some(b.center_of_mass),
                "origin": b.origin,
                "basis": b.basis,
                "firstShape": b.first_shape,
                "shapeCount": b.shape_count,
                "skippedShapes": b.skipped_shapes,
            })
        })
        .collect();
    let owners: Vec<Value> = plain
        .owners
        .iter()
        .map(|o| {
            let t: &NifTransform = &o.transform;
            let node = usize::try_from(o.target_node).ok().and_then(|i| doc.node_name(i).ok());
            json!({ "ownerBlock": o.owner_block, "targetNode": o.target_node, "node": node.unwrap_or_default(), "transform": transform_json(t) })
        })
        .collect();
    let shapes: Vec<Value> = plain
        .shapes
        .iter()
        .map(|s| {
            json!({
                "collisionIndex": s.shape.collision_index,
                "body": s.shape.body,
                "kind": s.shape.kind,
                "material": s.shape.material,
                "origin": s.shape.origin,
                "basis": s.shape.basis,
                "halfExtents": s.shape.half_extents,
                "radius": s.shape.radius,
                "pointA": s.shape.point_a,
                "pointB": s.shape.point_b,
                "margin": s.shape.margin,
                "pointCount": s.shape.point_count,
                "triangleCount": s.shape.triangle_count,
                "points": s.points,
                "indices": s.indices,
                "triangleMaterials": s.triangle_materials,
            })
        })
        .collect();
    json!({
        "bodies": bodies,
        "owners": owners,
        "shapes": shapes,
        "skippedShapes": plain.skipped_shapes,
        "undecodableSystems": plain.undecodable_systems,
    })
}
