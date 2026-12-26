use std::sync::{Arc, RwLock};

use radicle_ffi::cells::NavmeshData;
use radicle_ffi::preview::{CellPlacedReferenceData, DdsPreviewPng, NifPreviewMesh};
use radicle_ffi::{EnvHandle, RadicleLibrary};
use serde_json::{json, Value};

use crate::file_guard::{read_bounded_file, FileGuard, MAX_READ_BYTES};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

const MAX_NIF_PREVIEW_VERTICES: usize = 16_000;
const MAX_NIF_PREVIEW_TRIANGLES: usize = 12_000;
const MAX_CELL_VIEWPORT_REFS: usize = 2_000;
const MAX_CELL_NAVMESH_TRIANGLES: usize = 12_000;

pub struct PreviewTarget {
    runtime: RadicleRuntime,
    guard: FileGuard,
}

impl PreviewTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        let guard = FileGuard::new(runtime.clone(), settings);
        Self { runtime, guard }
    }

    fn require_radicle(&self) -> Result<&RadicleLibrary, RpcError> {
        self.runtime.library.as_ref().ok_or_else(|| {
            RpcError::new(
                "RadicleUnavailable",
                "radicle.dll is not loaded; preview decoding requires Radicle C ABI",
            )
        })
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
                "Load a Fallout 4 Data folder or MO2 profile before loading cell viewport data",
            ));
        };
        f(env)
    }

    fn read_preview_bytes(&self, path: &str, archive_path: &str) -> Result<Vec<u8>, RpcError> {
        let trimmed_path = path.trim();
        let trimmed_archive = archive_path.trim();
        if trimmed_path.is_empty() {
            return Err(RpcError::new("InvalidArguments", "Asset path is required"));
        }
        if !trimmed_archive.is_empty() {
            let archive = self.guard.validate_read_path(trimmed_archive)?;
            let lib = self.require_radicle()?;
            let bytes = lib
                .ba2_extract_bytes_bounded(&archive, trimmed_path, MAX_READ_BYTES)
                .map_err(|e| {
                    let msg = e.to_string();
                    if msg.contains("exceeds maximum size") {
                        RpcError::new("FileTooLarge", msg)
                    } else {
                        RpcError::new("Ba2PreviewReadFailed", msg)
                    }
                })?;
            return Ok(bytes);
        }

        let loose = self.guard.validate_read_path(trimmed_path)?;
        read_bounded_file(&loose)
    }

    fn get_dds_preview(&self, args: &[Value], include_png_data: bool) -> Result<Value, RpcError> {
        let path = string_arg(args, 0);
        let archive_path = string_arg(args, 1);
        let bytes = self.read_preview_bytes(path, archive_path)?;
        let lib = self.require_radicle()?;
        let decoded = lib
            .decode_dds_to_png(&bytes)
            .map_err(|e| RpcError::new("DdsPreviewFailed", e.to_string()))?;
        Ok(dds_preview_json(&decoded, include_png_data))
    }

    fn get_nif_preview_mesh(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = string_arg(args, 0);
        let archive_path = string_arg(args, 1);
        let bytes = self.read_preview_bytes(path, archive_path)?;
        let lib = self.require_radicle()?;
        let mesh = lib
            .extract_nif_preview_mesh(&bytes, MAX_NIF_PREVIEW_VERTICES, MAX_NIF_PREVIEW_TRIANGLES)
            .map_err(|e| RpcError::new("NifPreviewFailed", e.to_string()))?;
        Ok(nif_preview_json(&mesh))
    }

    fn get_cell_viewport_data(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args, 0, 1)?;
        self.with_env(|env| {
            let (refs, total_refs, refs_available, refs_warning) =
                match env.cell_placed_references(plugin, local_id, MAX_CELL_VIEWPORT_REFS) {
                    Ok((items, total)) => (items, total, true, None),
                    Err(err) => (Vec::new(), 0, false, Some(err.to_string())),
                };
            let (cell_navs, navmesh_available, navmesh_warning) =
                match env.cell_navmeshes(plugin, local_id) {
                    Ok(navs) => (navs, true, None),
                    Err(err) => (Vec::new(), false, Some(err.to_string())),
                };
            Ok(build_cell_viewport_json(
                CellViewportPayload {
                    plugin,
                    local_id,
                    refs: &refs,
                    total_refs,
                    refs_available,
                    refs_warning: refs_warning.as_deref(),
                    cell_navs: &cell_navs,
                    navmesh_available,
                    navmesh_warning: navmesh_warning.as_deref(),
                },
            ))
        })
    }
}

impl RpcTarget for PreviewTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetDdsPreviewPng" => self.get_dds_preview(args, true),
            "GetDdsPreviewInfo" => self.get_dds_preview(args, false),
            "GetNifPreviewMesh" => self.get_nif_preview_mesh(args),
            "GetCellViewportData" => self.get_cell_viewport_data(args),
            _ => Err(RpcError::new(
                "MethodNotFound",
                format!("Unknown preview method: {method}"),
            )),
        }
    }
}

fn parse_form_key_args<'a>(
    args: &'a [Value],
    plugin_idx: usize,
    id_idx: usize,
) -> Result<(&'a str, u32), RpcError> {
    let plugin = string_arg(args, plugin_idx).trim();
    if plugin.is_empty() {
        return Err(RpcError::new("InvalidArguments", "plugin is required"));
    }
    let local_id = parse_u32_arg(args.get(id_idx), "localId")?;
    Ok((plugin, local_id))
}

fn parse_u32_arg(value: Option<&Value>, label: &str) -> Result<u32, RpcError> {
    let Some(val) = value else {
        return Err(RpcError::new("InvalidArguments", format!("{label} is required")));
    };
    if let Some(num) = val.as_u64() {
        return u32::try_from(num)
            .map_err(|_| RpcError::new("InvalidArguments", format!("{label} out of u32 range")));
    }
    if let Some(raw) = val.as_str() {
        let trimmed = raw.trim();
        let parsed = if let Some(hex) = trimmed
            .strip_prefix("0x")
            .or_else(|| trimmed.strip_prefix("0X"))
        {
            u32::from_str_radix(hex, 16)
        } else {
            trimmed.parse::<u32>()
        };
        return parsed.map_err(|_| {
            RpcError::new("InvalidArguments", format!("{label} must be integer or hex"))
        });
    }
    Err(RpcError::new(
        "InvalidArguments",
        format!("{label} must be integer or hex"),
    ))
}

fn dds_preview_json(decoded: &DdsPreviewPng, include_png_data: bool) -> Value {
    if !include_png_data {
        return json!({
            "width": decoded.width,
            "height": decoded.height,
            "mipCount": decoded.mip_count,
            "dxgiFormat": decoded.dxgi_format,
            "format": decoded.format_name,
            "isBc5": decoded.is_bc5,
            "payloadSize": decoded.payload_size,
            "pngByteLength": decoded.png_bytes.len(),
        });
    }
    let b64 = encode_base64(&decoded.png_bytes);
    let data_url = format!("data:image/png;base64,{b64}");
    json!({
        "width": decoded.width,
        "height": decoded.height,
        "mipCount": decoded.mip_count,
        "dxgiFormat": decoded.dxgi_format,
        "format": decoded.format_name,
        "isBc5": decoded.is_bc5,
        "payloadSize": decoded.payload_size,
        "pngBase64": b64,
        "dataUrl": data_url,
    })
}

fn nif_preview_json(mesh: &NifPreviewMesh) -> Value {
    let shapes: Vec<Value> = mesh
        .shapes
        .iter()
        .map(|s| {
            json!({
                "name": s.name,
                "vertexOffset": s.vertex_offset,
                "vertexCount": s.vertex_count,
                "triangleOffset": s.triangle_offset,
                "triangleCount": s.triangle_count,
            })
        })
        .collect();
    json!({
        "shapes": shapes,
        "vertices": mesh.vertices,
        "normals": mesh.normals,
        "triangles": mesh.triangles,
        "boundsMin": mesh.bounds_min,
        "boundsMax": mesh.bounds_max,
        "vertexCount": mesh.vertex_count,
        "triangleCount": mesh.triangle_count,
        "truncated": mesh.truncated,
    })
}

fn expand_bounds(min: &mut [f32; 3], max: &mut [f32; 3], has_bounds: &mut bool, p: [f32; 3]) {
    if !p[0].is_finite() || !p[1].is_finite() || !p[2].is_finite() {
        return;
    }
    for i in 0..3 {
        if p[i] < min[i] {
            min[i] = p[i];
        }
        if p[i] > max[i] {
            max[i] = p[i];
        }
    }
    *has_bounds = true;
}

struct CellViewportPayload<'a> {
    plugin: &'a str,
    local_id: u32,
    refs: &'a [CellPlacedReferenceData],
    total_refs: usize,
    refs_available: bool,
    refs_warning: Option<&'a str>,
    cell_navs: &'a [(radicle_ffi::cells::RecordSummary, NavmeshData)],
    navmesh_available: bool,
    navmesh_warning: Option<&'a str>,
}

fn build_cell_viewport_json(payload: CellViewportPayload<'_>) -> Value {
    let mut bounds_min = [f32::INFINITY; 3];
    let mut bounds_max = [f32::NEG_INFINITY; 3];
    let mut has_bounds = false;

    let ref_rows: Vec<Value> = payload
        .refs
        .iter()
        .map(|r| {
            expand_bounds(&mut bounds_min, &mut bounds_max, &mut has_bounds, r.position);
            json!({
                "plugin": r.plugin,
                "localId": r.local_id,
                "formId": format!("0x{:08X}", r.local_id),
                "recordType": r.record_type,
                "editorId": r.editor_id,
                "baseEditorId": r.base_editor_id,
                "baseSignature": r.base_signature,
                "modelPath": r.model_path,
                "position": r.position,
                "rotation": r.rotation,
                "scale": r.scale,
                "persistent": r.persistent,
                "initiallyDisabled": r.initially_disabled,
            })
        })
        .collect();

    let mut vertices: Vec<[f32; 3]> = Vec::new();
    let mut triangles: Vec<[u32; 3]> = Vec::new();
    let mut navmesh_truncated = false;

    for (_, nav) in payload.cell_navs {
        let base_idx = vertices.len();
        for v in &nav.vertices {
            let p = [v.x, v.y, v.z];
            expand_bounds(&mut bounds_min, &mut bounds_max, &mut has_bounds, p);
            vertices.push(p);
        }
        let remaining = MAX_CELL_NAVMESH_TRIANGLES.saturating_sub(triangles.len());
        if nav.triangles.len() > remaining {
            navmesh_truncated = true;
        }
        for tri in nav.triangles.iter().take(remaining) {
            let a = tri.vertices[0] as usize;
            let b = tri.vertices[1] as usize;
            let c = tri.vertices[2] as usize;
            if a < nav.vertices.len() && b < nav.vertices.len() && c < nav.vertices.len() {
                triangles.push([
                    (base_idx + a) as u32,
                    (base_idx + b) as u32,
                    (base_idx + c) as u32,
                ]);
            }
        }
    }

    if !has_bounds {
        bounds_min = [0.0; 3];
        bounds_max = [0.0; 3];
    }

    json!({
        "plugin": payload.plugin,
        "localId": payload.local_id,
        "formId": format!("0x{:08X}", payload.local_id),
        "references": ref_rows,
        "referenceCount": ref_rows.len(),
        "totalReferenceCount": payload.total_refs,
        "referencesTruncated": payload.total_refs > ref_rows.len(),
        "referencesAvailable": payload.refs_available,
        "referencesWarning": payload.refs_warning,
        "navmeshCount": payload.cell_navs.len(),
        "navmeshAvailable": payload.navmesh_available,
        "navmeshWarning": payload.navmesh_warning,
        "vertices": vertices,
        "triangles": triangles,
        "navmeshVertexCount": vertices.len(),
        "navmeshTriangleCount": triangles.len(),
        "navmeshTruncated": navmesh_truncated,
        "boundsMin": bounds_min,
        "boundsMax": bounds_max,
    })
}

pub fn encode_base64(input: &[u8]) -> String {
    const TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(input.len().div_ceil(3) * 4);
    for chunk in input.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = if chunk.len() > 1 { chunk[1] as u32 } else { 0 };
        let b2 = if chunk.len() > 2 { chunk[2] as u32 } else { 0 };
        let triple = (b0 << 16) | (b1 << 8) | b2;
        out.push(TABLE[((triple >> 18) & 0x3F) as usize] as char);
        out.push(TABLE[((triple >> 12) & 0x3F) as usize] as char);
        out.push(if chunk.len() > 1 {
            TABLE[((triple >> 6) & 0x3F) as usize] as char
        } else {
            '='
        });
        out.push(if chunk.len() > 2 {
            TABLE[(triple & 0x3F) as usize] as char
        } else {
            '='
        });
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::Path;
    use tempfile::tempdir;

    fn make_target(data_root: Option<&Path>) -> PreviewTarget {
        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        if let Some(root) = data_root {
            settings.data_folder = root.to_string_lossy().into_owned();
        }
        PreviewTarget::new(runtime, Arc::new(RwLock::new(settings)))
    }

    #[test]
    fn base64_encoder_matches_rfc4648() {
        assert_eq!(encode_base64(b""), "");
        assert_eq!(encode_base64(b"f"), "Zg==");
        assert_eq!(encode_base64(b"fo"), "Zm8=");
        assert_eq!(encode_base64(b"foo"), "Zm9v");
        assert_eq!(encode_base64(b"foobar"), "Zm9vYmFy");
    }

    #[test]
    fn rejects_loose_path_outside_configured_roots() {
        let allowed = tempdir().unwrap();
        let outside = tempdir().unwrap();
        let target = make_target(Some(allowed.path()));
        let outside_path = outside.path().join("sample.txt");

        let err = target
            .invoke(
                "GetDdsPreviewPng",
                &[json!(outside_path.to_string_lossy().into_owned())],
            )
            .unwrap_err();
        assert_eq!(err.kind, "PathOutsideAllowedRoots");
    }

    #[test]
    fn rejects_when_no_allowed_roots_configured() {
        let target = make_target(None);
        let err = target
            .invoke("GetNifPreviewMesh", &[json!("C:/nonexistent/mesh.nif")])
            .unwrap_err();
        assert_eq!(err.kind, "NoAllowedRoots");
    }

    #[test]
    fn cell_viewport_requires_loaded_environment() {
        let target = make_target(None);
        let err = target
            .invoke("GetCellViewportData", &[json!("TestMod.esp"), json!(10)])
            .unwrap_err();
        assert_eq!(err.kind, "EnvironmentNotLoaded");
    }

    #[test]
    fn unknown_method_returns_method_not_found() {
        let target = make_target(None);
        let err = target.invoke("NoSuchMethod", &[]).unwrap_err();
        assert_eq!(err.kind, "MethodNotFound");
    }
}
