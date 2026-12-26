use std::path::PathBuf;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};

use radicle_ffi::nif::{NifDoc, NifTransform};
use radicle_ffi::{RadicleError, RadicleLibrary};
use serde_json::{json, Value};

use crate::dialogs::FileDialogs;
use crate::file_guard::FileGuard;
use crate::nif_io::radicle_error;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;

#[derive(Default)]
pub(crate) struct NifReportProgress {
    pub(crate) done: AtomicUsize,
    pub(crate) total: AtomicUsize,
}

impl NifReportProgress {
    pub(crate) fn reset(&self, total: usize) {
        self.done.store(0, Ordering::Release);
        self.total.store(total, Ordering::Release);
    }

    pub(crate) fn finish_one(&self) {
        self.done.fetch_add(1, Ordering::Release);
    }

    pub(crate) fn snapshot_json(&self) -> Value {
        json!({
            "done": self.done.load(Ordering::Acquire),
            "total": self.total.load(Ordering::Acquire),
        })
    }
}

pub struct NifTarget {
    pub(crate) runtime: RadicleRuntime,
    pub(crate) guard: FileGuard,
    pub(crate) report_progress: Arc<NifReportProgress>,
    pub(super) dialogs: Arc<dyn FileDialogs>,
    pub(super) workspace: Option<crate::workspace_target::WorkspaceTarget>,
    pub(super) scratch: Mutex<Vec<PathBuf>>,
}

pub(super) type Radicle<T> = Result<T, RadicleError>;

pub(crate) fn transform_json(t: &NifTransform) -> Value {
    json!({ "translation": t.translation, "rotation": t.rotation, "scale": t.scale })
}

fn texture_refs(textures: &[String]) -> Value {
    Value::Array(
        textures
            .iter()
            .enumerate()
            .filter(|(_, path)| !path.is_empty())
            .map(|(slot, path)| json!({ "slot": slot, "path": path }))
            .collect(),
    )
}

pub(super) fn shape_summary(doc: &NifDoc, i: usize) -> Radicle<Value> {
    let tangents = !doc.shape_tangents(i)?.is_empty();
    Ok(json!({
        "block": doc.shape_block(i)?,
        "name": doc.shape_name(i)?,
        "verts": doc.shape_vertex_count(i)?,
        "tris": doc.shape_triangles(i)?.len() / 3,
        "skinned": doc.shape_skinned(i)?,
        "shader": doc.shape_material(i)?,
        "textures": texture_refs(&doc.shape_textures(i)?),
        "tangents": tangents,
    }))
}

pub(super) fn geometry_value(lib: &RadicleLibrary, bytes: &[u8], doc: &NifDoc, include_skin: bool) -> Radicle<Value> {
    let header = lib.nif_header(bytes)?;
    let mut shapes = Vec::new();
    for i in 0..doc.shape_count()? {
        let skinned = doc.shape_skinned(i)?;
        let mut entry = shape_summary(doc, i)?;
        entry["verts"] = json!(doc.shape_positions(i)?);
        entry["tris"] = json!(doc.shape_triangles(i)?);
        entry["normals"] = json!(doc.shape_normals(i)?);
        entry["uvs"] = json!(doc.shape_uvs(i)?);
        let colors = doc.shape_colors(i)?;
        if !colors.is_empty() {
            entry["vertexColors"] = json!(colors);
        }
        if include_skin && skinned {
            entry["skin"] = skin_json(doc, i)?;
        }
        shapes.push(entry);
    }
    Ok(json!({ "fileVersion": header.file_version, "userVersion": header.user_version, "shapes": shapes }))
}

fn skin_json(doc: &NifDoc, shape: usize) -> Radicle<Value> {
    let names = doc.shape_bone_names(shape)?;
    let mut bones = Vec::new();
    for (index, name) in names.iter().enumerate() {
        let b = doc.shape_bone_transform(shape, index)?;
        bones.push(json!({
            "name": name,
            "center": b.center,
            "radius": b.radius,
            "rotation": b.transform.rotation,
            "translation": b.transform.translation,
            "scale": b.transform.scale,
        }));
    }
    Ok(json!({
        "weights": doc.shape_weights(shape)?,
        "boneIndices": doc.shape_bone_indices(shape)?,
        "bones": bones,
    }))
}

pub(crate) fn shape_index_for_block(doc: &NifDoc, block: u32) -> Result<usize, RpcError> {
    let count = doc.shape_count().map_err(|e| radicle_error("NifParseFailed", e))?;
    for i in 0..count {
        if doc.shape_block(i).map_err(|e| radicle_error("NifParseFailed", e))? == block {
            return Ok(i);
        }
    }
    Err(RpcError::new(
        "BlockNotFound",
        format!("Block {block} is not a shape in this NIF"),
    ))
}
