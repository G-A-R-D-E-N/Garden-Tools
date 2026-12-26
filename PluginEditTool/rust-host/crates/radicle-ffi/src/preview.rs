use std::ffi::{c_char, CStr, CString};
use std::ptr;

pub(crate) use crate::preview_raw::PreviewFns;
use crate::preview_raw::{
    FnCellViewFree, FnNifDestroy, FnNifMeshFree, RadicleCellReference, RadicleCellView,
    RadicleMesh, RadicleMeshOptions, RadicleMeshPart,
};
use crate::assets_raw::RadicleNif;
use crate::cells_raw::RadicleFormKey;
use crate::error::{RadicleError, Result};
use crate::{EnvHandle, RadicleLibrary, RadicleStatus};

pub const MAX_DDS_PREVIEW_PIXELS: u64 = 4096 * 4096;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DdsPreviewPng {
    pub width: u32,
    pub height: u32,
    pub mip_count: u32,
    pub dxgi_format: u32,
    pub format_name: String,
    pub is_bc5: bool,
    pub payload_size: u64,
    pub png_bytes: Vec<u8>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifPreviewShape {
    pub name: String,
    pub vertex_offset: usize,
    pub vertex_count: usize,
    pub triangle_offset: usize,
    pub triangle_count: usize,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NifPreviewMesh {
    pub shapes: Vec<NifPreviewShape>,
    pub vertices: Vec<[f32; 3]>,
    pub normals: Vec<[f32; 3]>,
    pub triangles: Vec<[u32; 3]>,
    pub bounds_min: [f32; 3],
    pub bounds_max: [f32; 3],
    pub vertex_count: usize,
    pub triangle_count: usize,
    pub truncated: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CellPlacedReferenceData {
    pub plugin: String,
    pub local_id: u32,
    pub record_type: String,
    pub editor_id: Option<String>,
    pub base_plugin: Option<String>,
    pub base_local_id: Option<u32>,
    pub base_editor_id: Option<String>,
    pub base_signature: Option<String>,
    pub model_path: Option<String>,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub scale: f32,
    pub persistent: bool,
    pub initially_disabled: bool,
}

struct NifHandleGuard {
    raw: *mut RadicleNif,
    destroy: FnNifDestroy,
}

impl Drop for NifHandleGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

struct MeshHandleGuard {
    raw: *mut RadicleMesh,
    free: FnNifMeshFree,
}

impl Drop for MeshHandleGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.free)(self.raw) };
        }
    }
}

struct CellViewGuard {
    raw: *mut RadicleCellView,
    free: FnCellViewFree,
}

impl Drop for CellViewGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.free)(self.raw) };
        }
    }
}

const DXGI_FORMATS: &[(u32, &str)] = &[
    (28, "R8G8B8A8_UNORM"),
    (29, "R8G8B8A8_UNORM_SRGB"),
    (61, "R8_UNORM"),
    (71, "BC1_UNORM"),
    (72, "BC1_UNORM_SRGB"),
    (74, "BC2_UNORM"),
    (75, "BC2_UNORM_SRGB"),
    (77, "BC3_UNORM"),
    (78, "BC3_UNORM_SRGB"),
    (80, "BC4_UNORM"),
    (81, "BC4_SNORM"),
    (83, "BC5_UNORM"),
    (84, "BC5_SNORM"),
    (87, "B8G8R8A8_UNORM"),
    (95, "BC6H_UF16"),
    (96, "BC6H_SF16"),
    (98, "BC7_UNORM"),
    (99, "BC7_UNORM_SRGB"),
];

pub fn dxgi_format_name(format: u32) -> String {
    DXGI_FORMATS
        .iter()
        .find(|(id, _)| *id == format)
        .map(|(_, name)| (*name).to_string())
        .unwrap_or_else(|| format!("DXGI_{format}"))
}

unsafe fn optional_cstr(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    let text = CStr::from_ptr(ptr).to_string_lossy().into_owned();
    if text.is_empty() {
        None
    } else {
        Some(text)
    }
}

fn c_sig_to_string(sig: &[c_char; 5]) -> Option<String> {
    let bytes: Vec<u8> = sig
        .iter()
        .take_while(|&&b| b != 0)
        .map(|&b| b as u8)
        .collect();
    if bytes.is_empty() {
        None
    } else {
        Some(String::from_utf8_lossy(&bytes).into_owned())
    }
}

fn sanitize_vec3(v: [f32; 3]) -> [f32; 3] {
    [
        if v[0].is_finite() { v[0] } else { 0.0 },
        if v[1].is_finite() { v[1] } else { 0.0 },
        if v[2].is_finite() { v[2] } else { 0.0 },
    ]
}

fn expand_bounds(min: &mut [f32; 3], max: &mut [f32; 3], p: [f32; 3]) {
    for i in 0..3 {
        if p[i] < min[i] {
            min[i] = p[i];
        }
        if p[i] > max[i] {
            max[i] = p[i];
        }
    }
}

struct MeshAccumulator {
    max_vertices: usize,
    max_triangles: usize,
    shapes: Vec<NifPreviewShape>,
    vertices: Vec<[f32; 3]>,
    normals: Vec<[f32; 3]>,
    triangles: Vec<[u32; 3]>,
    bounds_min: [f32; 3],
    bounds_max: [f32; 3],
    has_bounds: bool,
    truncated: bool,
}

impl MeshAccumulator {
    fn new(max_vertices: usize, max_triangles: usize) -> Self {
        Self {
            max_vertices: max_vertices.max(3),
            max_triangles: max_triangles.max(1),
            shapes: Vec::new(),
            vertices: Vec::new(),
            normals: Vec::new(),
            triangles: Vec::new(),
            bounds_min: [f32::INFINITY; 3],
            bounds_max: [f32::NEG_INFINITY; 3],
            has_bounds: false,
            truncated: false,
        }
    }

    unsafe fn push_part(&mut self, part: &RadicleMeshPart, index: usize) {
        if part.positions.is_null() || part.vertex_count == 0 {
            return;
        }
        let remaining_verts = self.max_vertices.saturating_sub(self.vertices.len());
        if remaining_verts == 0 {
            self.truncated = true;
            return;
        }

        let copy_verts = part.vertex_count.min(remaining_verts);
        if copy_verts < part.vertex_count {
            self.truncated = true;
        }
        let vertex_offset = self.vertices.len();
        let pos_slice = std::slice::from_raw_parts(part.positions, copy_verts * 3);
        let norm_slice = if !part.normals.is_null() {
            Some(std::slice::from_raw_parts(part.normals, copy_verts * 3))
        } else {
            None
        };

        for v in 0..copy_verts {
            let p = sanitize_vec3([pos_slice[v * 3], pos_slice[v * 3 + 1], pos_slice[v * 3 + 2]]);
            expand_bounds(&mut self.bounds_min, &mut self.bounds_max, p);
            self.has_bounds = true;
            self.vertices.push(p);
            if let Some(ns) = norm_slice {
                self.normals.push(sanitize_vec3([ns[v * 3], ns[v * 3 + 1], ns[v * 3 + 2]]));
            } else {
                self.normals.push([0.0, 1.0, 0.0]);
            }
        }

        let triangle_offset = self.triangles.len();
        if !part.indices.is_null() && part.index_count >= 3 {
            self.push_part_triangles(part, copy_verts, vertex_offset);
        }

        let name = optional_cstr(part.name).unwrap_or_else(|| format!("Shape {index}"));
        self.shapes.push(NifPreviewShape {
            name,
            vertex_offset,
            vertex_count: copy_verts,
            triangle_offset,
            triangle_count: self.triangles.len() - triangle_offset,
        });
    }

    unsafe fn push_part_triangles(
        &mut self,
        part: &RadicleMeshPart,
        copy_verts: usize,
        vertex_offset: usize,
    ) {
        let total_tris = part.index_count / 3;
        let remaining_tris = self.max_triangles.saturating_sub(self.triangles.len());
        if remaining_tris == 0 {
            self.truncated = true;
            return;
        }
        let idx_slice = std::slice::from_raw_parts(part.indices, total_tris * 3);
        let stride = if total_tris > remaining_tris {
            self.truncated = true;
            (total_tris + remaining_tris - 1) / remaining_tris
        } else {
            1
        };
        let mut t = 0usize;
        while t < total_tris && self.triangles.len() < self.max_triangles {
            let a = idx_slice[t * 3] as usize;
            let b = idx_slice[t * 3 + 1] as usize;
            let c = idx_slice[t * 3 + 2] as usize;
            if a < copy_verts && b < copy_verts && c < copy_verts {
                self.triangles.push([
                    (vertex_offset + a) as u32,
                    (vertex_offset + b) as u32,
                    (vertex_offset + c) as u32,
                ]);
            }
            t += stride;
        }
    }

    fn finish(self) -> NifPreviewMesh {
        let (bounds_min, bounds_max) = if self.has_bounds {
            (self.bounds_min, self.bounds_max)
        } else {
            ([0.0; 3], [0.0; 3])
        };
        let vertex_count = self.vertices.len();
        let triangle_count = self.triangles.len();
        NifPreviewMesh {
            shapes: self.shapes,
            vertices: self.vertices,
            normals: self.normals,
            triangles: self.triangles,
            bounds_min,
            bounds_max,
            vertex_count,
            triangle_count,
            truncated: self.truncated,
        }
    }
}

pub fn select_dds_preview_mip(
    width: u32,
    height: u32,
    mip_count: u32,
    max_pixels: u64,
) -> Result<u32> {
    select_dds_mip_for_budget(width, height, mip_count, max_pixels, max_pixels)
}

/// Picks the largest mip level within `target_max_pixels`, falling back to the smallest
/// mip within `hard_max_pixels` when a texture has no mipmap chain.
pub fn select_dds_mip_for_budget(
    width: u32,
    height: u32,
    mip_count: u32,
    target_max_pixels: u64,
    hard_max_pixels: u64,
) -> Result<u32> {
    if width == 0 || height == 0 {
        return Err(RadicleError::Api {
            status: RadicleStatus::InvalidArgument,
            detail: "DDS texture has zero dimensions".to_string(),
        });
    }
    let available_mips = mip_count.max(1);
    let mut fallback: Option<u32> = None;
    for mip in 0..available_mips {
        let shift = mip.min(31);
        let mip_w = (width >> shift).max(1) as u64;
        let mip_h = (height >> shift).max(1) as u64;
        let pixels = mip_w.saturating_mul(mip_h);
        if pixels <= target_max_pixels {
            return Ok(mip);
        }
        if pixels <= hard_max_pixels {
            fallback = Some(mip);
        }
    }
    if let Some(mip) = fallback {
        return Ok(mip);
    }
    Err(RadicleError::Api {
        status: RadicleStatus::InvalidArgument,
        detail: format!(
            "DDS texture {width}x{height} ({available_mips} mip(s)) exceeds maximum preview pixel limit of {hard_max_pixels}"
        ),
    })
}

impl RadicleLibrary {
    pub fn supports_dds_preview(&self) -> bool {
        self.inner.preview.dds.is_some()
    }

    pub fn supports_nif_mesh_preview(&self) -> bool {
        self.inner.preview.nif_mesh.is_some()
    }

    pub fn decode_dds_to_png(&self, dds_bytes: &[u8]) -> Result<DdsPreviewPng> {
        self.decode_dds_to_png_capped(dds_bytes, MAX_DDS_PREVIEW_PIXELS)
    }

    pub fn decode_dds_to_png_capped(
        &self,
        dds_bytes: &[u8],
        target_max_pixels: u64,
    ) -> Result<DdsPreviewPng> {
        let fns = self
            .inner
            .preview
            .dds
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_dds",
            })?;

        let mut format = 0u32;
        let mut mip_count = 0u32;
        let mut info_width = 0u32;
        let mut info_height = 0u32;
        let mut payload_size = 0u64;
        let mut is_bc5 = 0i32;

        let info_status = unsafe {
            (fns.info)(
                dds_bytes.as_ptr(),
                dds_bytes.len(),
                &mut format,
                &mut mip_count,
                &mut info_width,
                &mut info_height,
                &mut payload_size,
                &mut is_bc5,
            )
        };
        self.check_status(info_status)?;

        let selected_mip = select_dds_mip_for_budget(
            info_width,
            info_height,
            mip_count,
            target_max_pixels.min(MAX_DDS_PREVIEW_PIXELS),
            MAX_DDS_PREVIEW_PIXELS,
        )?;

        let mut rgba_ptr: *mut u8 = ptr::null_mut();
        let mut dec_width = 0u32;
        let mut dec_height = 0u32;
        let reconstruct_z = u8::from(is_bc5 != 0);
        let decode_status = unsafe {
            (fns.decode_rgba)(
                dds_bytes.as_ptr(),
                dds_bytes.len(),
                selected_mip,
                reconstruct_z,
                &mut rgba_ptr,
                &mut dec_width,
                &mut dec_height,
            )
        };
        self.check_status(decode_status)?;

        if (dec_width as u64).saturating_mul(dec_height as u64) > MAX_DDS_PREVIEW_PIXELS {
            unsafe { self.free_bytes_raw(rgba_ptr) };
            return Err(RadicleError::Api {
                status: RadicleStatus::InvalidArgument,
                detail: format!(
                    "Decoded DDS dimensions {dec_width}x{dec_height} exceed maximum preview pixel limit of {MAX_DDS_PREVIEW_PIXELS}"
                ),
            });
        }

        let rgba_size = (dec_width as usize)
            .checked_mul(dec_height as usize)
            .and_then(|px| px.checked_mul(4))
            .unwrap_or(0);
        let rgba = unsafe { self.take_bytes(rgba_ptr, rgba_size) };

        let mut png_ptr: *mut u8 = ptr::null_mut();
        let mut png_size: usize = 0;
        let encode_status = unsafe {
            (fns.png_encode_rgba)(
                rgba.as_ptr(),
                rgba.len(),
                dec_width,
                dec_height,
                &mut png_ptr,
                &mut png_size,
            )
        };
        self.check_status(encode_status)?;
        let png_bytes = unsafe { self.take_bytes(png_ptr, png_size) };

        Ok(DdsPreviewPng {
            width: dec_width.max(info_width),
            height: dec_height.max(info_height),
            mip_count,
            dxgi_format: format,
            format_name: dxgi_format_name(format),
            is_bc5: is_bc5 != 0,
            payload_size,
            png_bytes,
        })
    }

    pub fn extract_nif_preview_mesh(
        &self,
        nif_bytes: &[u8],
        max_vertices: usize,
        max_triangles: usize,
    ) -> Result<NifPreviewMesh> {
        let fns = self
            .inner
            .preview
            .nif_mesh
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_nif_mesh",
            })?;

        let mut raw_nif: *mut RadicleNif = ptr::null_mut();
        let read_status = unsafe { (fns.nif_read)(nif_bytes.as_ptr(), nif_bytes.len(), &mut raw_nif) };
        self.check_status(read_status)?;
        let _nif_guard = NifHandleGuard {
            raw: raw_nif,
            destroy: fns.nif_destroy,
        };

        let opts = RadicleMeshOptions {
            units_per_metre: 0.0,
            flags: 0,
        };
        let mut raw_mesh: *mut RadicleMesh = ptr::null_mut();
        let mesh_status = unsafe { (fns.mesh_read)(raw_nif, &opts, &mut raw_mesh) };
        self.check_status(mesh_status)?;
        let _mesh_guard = MeshHandleGuard {
            raw: raw_mesh,
            free: fns.mesh_free,
        };

        let mut acc = MeshAccumulator::new(max_vertices, max_triangles);
        if !raw_mesh.is_null() {
            let mesh = unsafe { &*raw_mesh };
            if !mesh.parts.is_null() && mesh.part_count > 0 {
                let parts = unsafe { std::slice::from_raw_parts(mesh.parts, mesh.part_count) };
                for (index, part) in parts.iter().enumerate() {
                    unsafe { acc.push_part(part, index) };
                }
            }
        }
        Ok(acc.finish())
    }
}

impl EnvHandle {
    pub fn cell_placed_references(
        &self,
        plugin: &str,
        local_id: u32,
        limit: usize,
    ) -> Result<(Vec<CellPlacedReferenceData>, usize)> {
        let fns = self
            .lib
            .inner
            .preview
            .cell_view
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_env_cell_view",
            })?;

        let c_plugin = CString::new(plugin)?;
        let cell_key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut raw_view: *mut RadicleCellView = ptr::null_mut();
        let status = unsafe { (fns.env_cell_view)(self.raw, cell_key, &mut raw_view) };
        self.lib.check_status(status)?;
        let _view_guard = CellViewGuard {
            raw: raw_view,
            free: fns.free,
        };

        let total = unsafe { (fns.reference_count)(raw_view) };
        let take = total.min(limit);
        let mut items = Vec::with_capacity(take);
        for index in 0..take {
            let mut raw_ref = RadicleCellReference::default();
            let ref_status = unsafe { (fns.reference)(raw_view, index, &mut raw_ref) };
            if ref_status != 0 {
                continue;
            }
            items.push(unsafe { decode_cell_reference(&raw_ref) });
        }
        Ok((items, total))
    }
}

unsafe fn decode_cell_reference(raw: &RadicleCellReference) -> CellPlacedReferenceData {
    let plugin = optional_cstr(raw.key.plugin).unwrap_or_default();
    let record_type = optional_cstr(raw.record_type).unwrap_or_else(|| "REFR".to_string());
    let editor_id = optional_cstr(raw.editor_id);
    let (base_plugin, base_local_id) = if raw.has_base != 0 {
        (optional_cstr(raw.base.plugin), Some(raw.base.local_id))
    } else {
        (None, None)
    };
    let (base_editor_id, base_signature, model_path) = if !raw.base_info.is_null() {
        let info = &*raw.base_info;
        (
            optional_cstr(info.editor_id),
            c_sig_to_string(&info.signature),
            optional_cstr(info.model_path),
        )
    } else {
        (None, None, None)
    };

    CellPlacedReferenceData {
        plugin,
        local_id: raw.key.local_id,
        record_type,
        editor_id,
        base_plugin,
        base_local_id,
        base_editor_id,
        base_signature,
        model_path,
        position: sanitize_vec3(raw.position),
        rotation: sanitize_vec3(raw.rotation),
        scale: if raw.scale.is_finite() { raw.scale } else { 1.0 },
        persistent: raw.persistent != 0,
        initially_disabled: raw.initially_disabled != 0,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn select_dds_preview_mip_bounds_pixel_count() {
        assert_eq!(
            select_dds_preview_mip(2048, 2048, 12, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            0
        );
        assert_eq!(
            select_dds_preview_mip(4096, 4096, 13, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            0
        );
        assert_eq!(
            select_dds_preview_mip(8192, 8192, 14, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            1
        );
        assert!(select_dds_preview_mip(8192, 8192, 1, MAX_DDS_PREVIEW_PIXELS).is_err());
        assert!(select_dds_preview_mip(0, 512, 1, MAX_DDS_PREVIEW_PIXELS).is_err());
    }

    #[test]
    fn select_dds_mip_for_budget_picks_target_mip_or_falls_back_within_hard_limit() {
        let budget = 1024 * 1024;
        assert_eq!(
            select_dds_mip_for_budget(4096, 4096, 13, budget, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            2
        );
        assert_eq!(
            select_dds_mip_for_budget(2048, 2048, 12, budget, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            1
        );
        assert_eq!(
            select_dds_mip_for_budget(1024, 1024, 11, budget, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            0
        );
        // Single-mip 2K texture without mipmaps falls back to mip 0 rather than failing.
        assert_eq!(
            select_dds_mip_for_budget(2048, 2048, 1, budget, MAX_DDS_PREVIEW_PIXELS).unwrap(),
            0
        );
        // Single-mip 8K texture exceeds hard limit and still errors.
        assert!(select_dds_mip_for_budget(8192, 8192, 1, budget, MAX_DDS_PREVIEW_PIXELS).is_err());
    }
}
