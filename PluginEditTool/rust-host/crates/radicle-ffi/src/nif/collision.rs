use std::ffi::c_char;
use std::ptr;

use super::{NifDoc, NifTransform};
use crate::error::{RadicleError, Result};
use crate::ffi_util::{not_found_as_default, text, within_item_limit};
use crate::nif_raw::*;
use crate::{EnvHandle, RadicleLibrary};

#[derive(Debug, Clone)]
pub struct NifCollisionInfo {
    pub index: usize,
    pub block: u32,
    pub kind: String,
    pub owner_block: i32,
    pub flags: u16,
    pub system_ref: i32,
    pub body_id: u32,
    pub target_block: i32,
    pub target_node: i32,
    pub owners: Vec<RadicleNifCollisionOwner>,
}

#[derive(Debug, Clone)]
pub struct NifPlainShape {
    pub shape: RadicleCollisionPlainShape,
    pub points: Vec<f32>,
    pub indices: Vec<u32>,
    pub triangle_materials: Vec<u32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NifPlainOwner {
    pub owner_block: i32,
    pub target_node: i32,
    pub transform: NifTransform,
}

#[derive(Debug, Clone)]
pub struct NifCollisionPlain {
    pub bodies: Vec<RadicleCollisionPlainBody>,
    pub owners: Vec<NifPlainOwner>,
    pub shapes: Vec<NifPlainShape>,
    pub skipped_shapes: u32,
    pub undecodable_systems: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct CollisionNameTable {
    pub layers: Vec<(u32, String)>,
    pub materials: Vec<(u32, String)>,
}

struct NamesGuard {
    raw: *mut RadicleCollisionNames,
    destroy: unsafe extern "C" fn(*mut RadicleCollisionNames),
}

impl Drop for NamesGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

struct PlainGuard {
    raw: *mut RadicleCollisionPlain,
    destroy: unsafe extern "C" fn(*mut RadicleCollisionPlain),
}

impl Drop for PlainGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

impl RadicleLibrary {
    fn nif_names(&self) -> Result<&CollisionNamesFns> {
        self.nif_api()?
            .collision_names
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_collision_names",
            })
    }

    pub fn collision_name_table(&self, env: &EnvHandle) -> Result<CollisionNameTable> {
        let fns = self.nif_names()?;
        self.ensure_same_library(&env.lib)?;
        let mut raw = ptr::null_mut();
        self.check_status(unsafe { (fns.build)(env.raw, &mut raw) })?;
        let guard = NamesGuard {
            raw,
            destroy: fns.destroy,
        };
        let (mut layers, mut materials) = (0usize, 0usize);
        self.check_status(unsafe { (fns.counts)(guard.raw, &mut layers, &mut materials) })?;
        let mut table = CollisionNameTable::default();
        for id in 0..within_item_limit(layers)? as u32 {
            let mut name: *const c_char = ptr::null();
            self.check_status(unsafe { (fns.layer)(guard.raw, id, &mut name) })?;
            let name = unsafe { text(name) };
            if !name.is_empty() {
                table.layers.push((id, name));
            }
        }
        for index in 0..within_item_limit(materials)? {
            let mut id = 0u32;
            let mut name: *const c_char = ptr::null();
            self.check_status(unsafe { (fns.material_at)(guard.raw, index, &mut id, &mut name) })?;
            let name = unsafe { text(name) };
            if !name.is_empty() {
                table.materials.push((id, name));
            }
        }
        Ok(table)
    }
}

impl NifDoc {
    fn collision_fns(&self) -> Result<&NifCollisionFns> {
        self.lib
            .nif_api()?
            .collision
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_nif_collision",
            })
    }

    pub fn collisions(&self) -> Result<Vec<NifCollisionInfo>> {
        let c = self.collision_fns()?;
        let count = within_item_limit(self.count(c.count)?)?;
        let mut out = Vec::with_capacity(count);
        for index in 0..count {
            let mut flags = 0u16;
            self.st(unsafe { (c.flags)(self.raw, index, &mut flags) })?;
            let mut owners = Vec::new();
            for owner in 0..within_item_limit(self.index_count(c.owner_count, index)?)? {
                let mut item = RadicleNifCollisionOwner::default();
                self.st(unsafe { (c.owner_read)(self.raw, index, owner, &mut item) })?;
                owners.push(item);
            }
            out.push(NifCollisionInfo {
                index,
                block: self.index_u32(c.block, index)?,
                kind: self.index_string(c.kind, index)?,
                owner_block: self.index_i32(c.owner_block, index)?,
                flags,
                system_ref: self.index_i32(c.system_ref, index)?,
                body_id: self.index_u32(c.body_id, index)?,
                target_block: self.index_i32(c.target_block, index)?,
                target_node: self.index_i32(c.target_node, index)?,
                owners,
            });
        }
        Ok(out)
    }

    pub fn collision_plain(&self) -> Result<NifCollisionPlain> {
        let fns = self
            .lib
            .nif_api()?
            .collision_plain
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_collision_plain",
            })?;
        let core = self.core();
        let mut raw = ptr::null_mut();
        self.st(unsafe { (fns.build)(self.raw, &mut raw) })?;
        let guard = PlainGuard {
            raw,
            destroy: fns.destroy,
        };
        let (mut body_count, mut shape_count) = (0usize, 0usize);
        self.st(unsafe { (fns.body_count)(guard.raw, &mut body_count) })?;
        self.st(unsafe { (fns.shape_count)(guard.raw, &mut shape_count) })?;
        let mut bodies = Vec::new();
        let mut owners = Vec::new();
        for i in 0..within_item_limit(body_count)? {
            let mut body = RadicleCollisionPlainBody::default();
            self.st(unsafe { (fns.read_body)(guard.raw, i, &mut body) })?;
            bodies.push(body);
            let (mut owner_block, mut target_node) = (0i32, 0i32);
            let mut t = NifTransform::default();
            let mut rotation = [0.0f32; 16];
            self.st(unsafe {
                (fns.body_owner)(
                    guard.raw,
                    i,
                    &mut owner_block,
                    &mut target_node,
                    t.translation.as_mut_ptr(),
                    rotation.as_mut_ptr(),
                    &mut t.scale,
                )
            })?;
            t.rotation.copy_from_slice(&rotation[..9]);
            owners.push(NifPlainOwner {
                owner_block,
                target_node,
                transform: t,
            });
        }
        let mut shapes = Vec::new();
        for i in 0..within_item_limit(shape_count)? {
            let mut shape = RadicleCollisionPlainShape::default();
            self.st(unsafe { (fns.read_shape)(guard.raw, i, &mut shape) })?;
            let points = not_found_as_default(
                self.lib
                    .out_vec(core.free_floats, |p, n| unsafe { (fns.shape_points)(guard.raw, i, p, n) }),
            )?;
            let indices = not_found_as_default(
                self.lib
                    .out_vec(core.free_refs, |p, n| unsafe { (fns.shape_indices)(guard.raw, i, p, n) }),
            )?;
            let triangle_materials = not_found_as_default(self.lib.out_vec(core.free_refs, |p, n| unsafe {
                (fns.shape_triangle_materials)(guard.raw, i, p, n)
            }))?;
            shapes.push(NifPlainShape {
                shape,
                points,
                indices,
                triangle_materials,
            });
        }
        let (mut skipped_shapes, mut undecodable_systems) = (0u32, 0u32);
        self.st(unsafe { (fns.counts)(guard.raw, &mut skipped_shapes, &mut undecodable_systems) })?;
        Ok(NifCollisionPlain {
            bodies,
            owners,
            shapes,
            skipped_shapes,
            undecodable_systems,
        })
    }
}
