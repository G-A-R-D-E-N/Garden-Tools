use std::ffi::CString;
use std::path::Path;
use std::ptr;

use crate::assets_raw::RadicleNif;
use crate::error::{RadicleError, Result};
use crate::ffi_util::{not_found_as_default, text, within_item_limit};
use crate::hkx::AssetStack;
pub(crate) use crate::nif_raw::NifFns;
use crate::nif_raw::*;
use crate::{path_to_cstring, RadicleLibrary};

mod cloth;
mod collision;
mod segments;
mod skin;

pub use collision::{CollisionNameTable, NifCollisionInfo, NifCollisionPlain, NifPlainOwner, NifPlainShape};
pub use segments::{NifSegmentData, NifSegments, NifUserData};
pub use skin::{NifSkinFinding, NifSkinReport, SkinBrushParams, SkinBrushResult, SkinTransferResult};

#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct NifTransform {
    pub translation: [f32; 3],
    pub rotation: [f32; 9],
    pub scale: f32,
}

#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct NifBoneTransform {
    pub center: [f32; 3],
    pub radius: f32,
    pub transform: NifTransform,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct NifShapeRefs {
    pub skin: i32,
    pub shader: i32,
    pub alpha: i32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NifConnectPoint {
    pub block: u32,
    pub block_name: String,
    pub parent: String,
    pub name: String,
    pub rotation: [f32; 4],
    pub translation: [f32; 3],
    pub scale: f32,
    pub world_position: [f32; 3],
    pub resolution: i32,
    pub is_cpa: bool,
}

#[derive(Debug, Clone, PartialEq, Default)]
pub struct NifConnectPoints {
    pub points: Vec<NifConnectPoint>,
    pub child_targets: Vec<String>,
    pub has_skinned_children: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NifHeader {
    pub file_version: u32,
    pub user_version: u32,
    pub block_count: u32,
    pub readable: bool,
    pub type_names: Vec<String>,
}

impl RadicleLibrary {
    pub(crate) fn nif_api(&self) -> Result<&NifFns> {
        self.inner.nif.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif",
        })
    }

    pub fn supports_nif(&self) -> bool {
        self.inner.nif.is_some()
    }

    fn nif_edit(&self) -> Result<&NifEditFns> {
        self.nif_api()?.edit.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_edit",
        })
    }

    fn nif_report(&self) -> Result<&NifReportFns> {
        self.nif_api()?.report.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_report",
        })
    }

    fn nif_geometry(&self) -> Result<&NifGeometryFns> {
        self.nif_api()?.geometry.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_geometry",
        })
    }

    pub fn nif_open(&self, bytes: &[u8]) -> Result<NifDoc> {
        let fns = self.nif_api()?;
        let mut raw: *mut RadicleNif = ptr::null_mut();
        self.check_status(unsafe { (fns.core.read)(bytes.as_ptr(), bytes.len(), &mut raw) })?;
        Ok(NifDoc {
            lib: self.clone(),
            raw,
        })
    }

    pub fn nif_verify_file_text(&self, path: &Path) -> Result<(String, usize)> {
        let edit = self.nif_edit()?;
        let c_path = path_to_cstring(path)?;
        let mut failed = 0usize;
        let text = self.out_string(|b, n| unsafe {
            (edit.verify_file_text)(c_path.as_ptr(), b, n, &mut failed)
        })?;
        Ok((text, failed))
    }

    pub fn nif_import_obj_file(&self, obj_path: &Path, options_json: &str) -> Result<Vec<u8>> {
        let edit = self.nif_edit()?;
        let c_path = path_to_cstring(obj_path)?;
        let c_options = CString::new(options_json)?;
        self.out_bytes(|b, n| unsafe {
            (edit.import_obj_file)(c_path.as_ptr(), c_options.as_ptr(), b, n)
        })
    }

    pub fn nif_header(&self, bytes: &[u8]) -> Result<NifHeader> {
        let edit = self.nif_edit()?;
        let (mut version, mut user, mut blocks, mut readable) = (0u32, 0u32, 0u32, 0i32);
        let names = self.out_bytes(|b, n| unsafe {
            (edit.header_read)(
                bytes.as_ptr(),
                bytes.len(),
                &mut version,
                &mut user,
                &mut blocks,
                &mut readable,
                b,
                n,
            )
        })?;
        Ok(NifHeader {
            file_version: version,
            user_version: user,
            block_count: blocks,
            readable: readable != 0,
            type_names: names
                .split(|&c| c == 0)
                .filter(|s| !s.is_empty())
                .map(|s| String::from_utf8_lossy(s).into_owned())
                .collect(),
        })
    }

}

pub struct NifDoc {
    pub(crate) lib: RadicleLibrary,
    pub(crate) raw: *mut RadicleNif,
}

impl Drop for NifDoc {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            if let Ok(fns) = self.lib.nif_api() {
                unsafe { (fns.core.destroy)(self.raw) };
            }
        }
    }
}

impl NifDoc {
    fn core(&self) -> &NifCoreFns {
        &self.lib.nif_api().expect("NifDoc exists only with NIF symbols").core
    }

    fn st(&self, status: i32) -> Result<()> {
        self.lib.check_status(status)
    }

    fn count(&self, call: unsafe extern "C" fn(*const RadicleNif, *mut usize) -> i32) -> Result<usize> {
        let mut n = 0usize;
        self.st(unsafe { call(self.raw, &mut n) })?;
        Ok(n)
    }

    fn index_count(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut usize) -> i32,
        i: usize,
    ) -> Result<usize> {
        let mut n = 0usize;
        self.st(unsafe { call(self.raw, i, &mut n) })?;
        Ok(n)
    }

    fn index_u32(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut u32) -> i32,
        i: usize,
    ) -> Result<u32> {
        let mut v = 0u32;
        self.st(unsafe { call(self.raw, i, &mut v) })?;
        Ok(v)
    }

    fn index_i32(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut i32) -> i32,
        i: usize,
    ) -> Result<i32> {
        let mut v = 0i32;
        self.st(unsafe { call(self.raw, i, &mut v) })?;
        Ok(v)
    }

    fn index_string(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut *mut u8, *mut usize) -> i32,
        i: usize,
    ) -> Result<String> {
        self.lib.out_string(|b, n| unsafe { call(self.raw, i, b, n) })
    }

    fn index_floats(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut *mut f32, *mut usize) -> i32,
        i: usize,
    ) -> Result<Vec<f32>> {
        not_found_as_default(
            self.lib
                .out_vec(self.core().free_floats, |p, n| unsafe { call(self.raw, i, p, n) }),
        )
    }

    fn transform_of(
        &self,
        call: unsafe extern "C" fn(*const RadicleNif, usize, *mut f32, *mut f32, *mut f32) -> i32,
        i: usize,
    ) -> Result<NifTransform> {
        let mut t = NifTransform::default();
        let mut rotation = [0.0f32; 16];
        self.st(unsafe { call(self.raw, i, t.translation.as_mut_ptr(), rotation.as_mut_ptr(), &mut t.scale) })?;
        t.rotation.copy_from_slice(&rotation[..9]);
        Ok(t)
    }

    pub fn node_count(&self) -> Result<usize> {
        self.count(self.core().node_count)
    }

    pub fn node_block(&self, i: usize) -> Result<u32> {
        self.index_u32(self.core().node_block, i)
    }

    pub fn node_type(&self, i: usize) -> Result<String> {
        self.index_string(self.core().node_type, i)
    }

    pub fn node_name(&self, i: usize) -> Result<String> {
        self.index_string(self.core().node_name, i)
    }

    pub fn node_parent(&self, i: usize) -> Result<i32> {
        self.index_i32(self.core().node_parent, i)
    }

    pub fn node_children(&self, i: usize) -> Result<Vec<u32>> {
        let core = self.core();
        not_found_as_default(
            self.lib
                .out_vec(core.free_refs, |p, n| unsafe { (core.node_children)(self.raw, i, p, n) }),
        )
    }

    pub fn node_transform(&self, i: usize) -> Result<NifTransform> {
        self.transform_of(self.core().node_transform, i)
    }

    pub fn shape_count(&self) -> Result<usize> {
        self.count(self.core().shape_count)
    }

    pub fn shape_name(&self, i: usize) -> Result<String> {
        self.index_string(self.core().shape_name, i)
    }

    pub fn shape_block(&self, i: usize) -> Result<u32> {
        self.index_u32(self.core().shape_block, i)
    }

    pub fn shape_transform(&self, i: usize) -> Result<NifTransform> {
        self.transform_of(self.core().shape_transform, i)
    }

    pub fn shape_parent_node(&self, i: usize) -> Result<i32> {
        self.index_i32(self.core().shape_parent_node, i)
    }

    pub fn shape_refs(&self, i: usize) -> Result<NifShapeRefs> {
        let (mut skin, mut shader, mut alpha) = (0i32, 0i32, 0i32);
        self.st(unsafe { (self.core().shape_refs)(self.raw, i, &mut skin, &mut shader, &mut alpha) })?;
        Ok(NifShapeRefs { skin, shader, alpha })
    }

    pub fn shape_warning(&self, i: usize) -> Result<String> {
        not_found_as_default(self.index_string(self.core().shape_warning, i))
    }

    pub fn shape_vertex_count(&self, i: usize) -> Result<usize> {
        self.index_count(self.core().shape_vertex_count, i)
    }

    pub fn shape_positions(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_positions, i)
    }

    pub fn shape_normals(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_normals, i)
    }

    pub fn shape_tangents(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_tangents, i)
    }

    pub fn shape_uvs(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_uvs, i)
    }

    pub fn shape_uvs2(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_uvs2, i)
    }

    pub fn shape_colors(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_colors, i)
    }

    pub fn shape_triangles(&self, i: usize) -> Result<Vec<u16>> {
        let core = self.core();
        not_found_as_default(
            self.lib
                .out_vec(core.free_triangles, |p, n| unsafe { (core.shape_triangles)(self.raw, i, p, n) }),
        )
    }

    pub fn shape_material(&self, i: usize) -> Result<String> {
        not_found_as_default(self.index_string(self.core().shape_material, i))
    }

    pub fn shape_textures(&self, i: usize) -> Result<Vec<String>> {
        let core = self.core();
        let count = within_item_limit(self.index_count(core.shape_texture_count, i)?)?;
        (0..count)
            .map(|slot| {
                self.lib
                    .out_string(|b, n| unsafe { (core.shape_texture)(self.raw, i, slot, b, n) })
            })
            .collect()
    }

    pub fn shape_skinned(&self, i: usize) -> Result<bool> {
        Ok(self.index_i32(self.core().shape_skinned, i)? != 0)
    }

    pub fn shape_weights(&self, i: usize) -> Result<Vec<f32>> {
        self.index_floats(self.core().shape_weights, i)
    }

    pub fn shape_bone_indices(&self, i: usize) -> Result<Vec<u8>> {
        not_found_as_default(
            self.lib
                .out_bytes(|b, n| unsafe { (self.core().shape_bone_indices)(self.raw, i, b, n) }),
        )
    }

    pub fn shape_bone_names(&self, i: usize) -> Result<Vec<String>> {
        let core = self.core();
        let count = within_item_limit(self.index_count(core.shape_bone_count, i)?)?;
        (0..count)
            .map(|bone| {
                self.lib
                    .out_string(|b, n| unsafe { (core.shape_bone_name)(self.raw, i, bone, b, n) })
            })
            .collect()
    }

    pub fn shape_bone_transform(&self, i: usize, bone: usize) -> Result<NifBoneTransform> {
        let mut out = NifBoneTransform::default();
        let mut rotation = [0.0f32; 16];
        self.st(unsafe {
            (self.core().shape_bone_transform)(
                self.raw,
                i,
                bone,
                out.center.as_mut_ptr(),
                &mut out.radius,
                rotation.as_mut_ptr(),
                out.transform.translation.as_mut_ptr(),
                &mut out.transform.scale,
            )
        })?;
        out.transform.rotation.copy_from_slice(&rotation[..9]);
        Ok(out)
    }

    pub fn audit_text(&self) -> Result<String> {
        self.lib
            .out_string(|b, n| unsafe { (self.core().audit_text)(self.raw, b, n) })
    }

    pub fn geometry_json(&self, stack: Option<&AssetStack>) -> Result<String> {
        if let Some(s) = stack {
            if let Some(geometry) = self.lib.nif_api()?.geometry_assets.as_ref() {
                let assets = s.as_ptr().cast();
                return self
                    .lib
                    .out_string(|b, n| unsafe { (geometry.geometry_json_with_assets)(self.raw, assets, b, n) });
            }
        }
        let geometry = self.lib.nif_geometry()?;
        self.lib
            .out_string(|b, n| unsafe { (geometry.geometry_json)(self.raw, b, n) })
    }

    pub fn describe_json(&self) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib
            .out_string(|b, n| unsafe { (report.describe_json)(self.raw, b, n) })
    }

    pub fn collision_report_json(&self) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib
            .out_string(|b, n| unsafe { (report.collision_report_json)(self.raw, b, n) })
    }

    pub fn controller_keys_json(&self, block: u32) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib
            .out_string(|b, n| unsafe { (report.controller_keys_json)(self.raw, block, b, n) })
    }

    pub fn skin_influences_json(&self, block: u32, vertex: u32) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib
            .out_string(|b, n| unsafe { (report.skin_influences_json)(self.raw, block, vertex, b, n) })
    }

    pub fn skin_influenced_by_json(&self, block: u32, bone: i32, minimum: f32) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib.out_string(|b, n| unsafe {
            (report.skin_influenced_by_json)(self.raw, block, bone, minimum, b, n)
        })
    }

    pub fn skin_report_json(&self, block: u32) -> Result<String> {
        let report = self.lib.nif_report()?;
        self.lib
            .out_string(|b, n| unsafe { (report.skin_report_json)(self.raw, block, b, n) })
    }

    pub fn skin_binding_json(
        &self,
        block: Option<u32>,
        skeleton_hkx: &std::path::Path,
        skeleton_nif: Option<&std::path::Path>,
    ) -> Result<String> {
        let report = self.lib.nif_report()?;
        let skeleton = crate::path_to_cstring(skeleton_hkx)?;
        let tree = skeleton_nif.map(crate::path_to_cstring).transpose()?;
        let block = block.as_ref().map_or(std::ptr::null(), |b| b as *const u32);
        let tree = tree.as_ref().map_or(std::ptr::null(), |t| t.as_ptr());
        self.lib.out_string(|b, n| unsafe {
            (report.skin_binding_json)(self.raw, block, skeleton.as_ptr(), tree, b, n)
        })
    }

    pub fn apply_edits_json(&self, edits_json: &str) -> Result<Vec<u8>> {
        let edit = self.lib.nif_edit()?;
        let c_json = CString::new(edits_json)?;
        self.lib
            .out_bytes(|b, n| unsafe { (edit.apply_edits_json)(self.raw, c_json.as_ptr(), b, n) })
    }

    pub fn connect_points(&self) -> Result<NifConnectPoints> {
        let edit = self.lib.nif_edit()?;
        let mut list: *const RadicleNifConnectPointList = ptr::null();
        self.st(unsafe { (edit.connect_points_decode)(self.raw, &mut list) })?;
        if list.is_null() {
            return Ok(NifConnectPoints::default());
        }
        let out = unsafe {
            let l = &*list;
            let points = if l.points.is_null() {
                &[][..]
            } else {
                std::slice::from_raw_parts(l.points, l.point_count)
            };
            let targets = if l.child_targets.is_null() {
                &[][..]
            } else {
                std::slice::from_raw_parts(l.child_targets, l.child_target_count)
            };
            NifConnectPoints {
                points: points
                    .iter()
                    .map(|p| NifConnectPoint {
                        block: p.block,
                        block_name: text(p.block_name),
                        parent: text(p.parent),
                        name: text(p.name),
                        rotation: p.rotation,
                        translation: p.translation,
                        scale: p.scale,
                        world_position: p.world_position,
                        resolution: p.resolution,
                        is_cpa: p.is_cpa != 0,
                    })
                    .collect(),
                child_targets: targets.iter().map(|&t| text(t)).collect(),
                has_skinned_children: l.has_skinned_children != 0,
            }
        };
        unsafe { (edit.connect_points_free)(list) };
        Ok(out)
    }
}
