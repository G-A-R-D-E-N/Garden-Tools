use std::ptr;

pub(crate) use crate::nif_uv_raw::NifUvFns;
use crate::error::{RadicleError, Result};
use crate::ffi_util::{invalid, take_vec};
use crate::RadicleLibrary;

#[derive(Debug, Clone, Copy, Default)]
pub struct UvMesh<'a> {
    pub vertex_count: usize,
    pub uvs: &'a [f32],
    pub positions: &'a [f32],
    pub tris: &'a [u32],
    pub ids: &'a [u32],
    pub selection: &'a [u32],
    pub hidden: &'a [u32],
}

impl UvMesh<'_> {
    fn need_uvs(&self) -> Result<()> {
        if self.uvs.len() != self.vertex_count * 2 {
            return Err(invalid(format!(
                "uvs holds {} floats, expected {} for {} vertices",
                self.uvs.len(),
                self.vertex_count * 2,
                self.vertex_count
            )));
        }
        Ok(())
    }

    fn need_positions(&self) -> Result<()> {
        if self.positions.len() != self.vertex_count * 3 {
            return Err(invalid(format!(
                "positions holds {} floats, expected {} for {} vertices",
                self.positions.len(),
                self.vertex_count * 3,
                self.vertex_count
            )));
        }
        Ok(())
    }

    fn need_tris(&self) -> Result<()> {
        if self.tris.len() % 3 != 0 {
            return Err(invalid("tris must hold whole triangles of 3 vertex indices"));
        }
        Ok(())
    }

    fn need_ids(&self) -> Result<()> {
        if self.ids.len() != self.vertex_count {
            return Err(invalid(format!(
                "ids holds {} entries, expected {}",
                self.ids.len(),
                self.vertex_count
            )));
        }
        Ok(())
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct UvPackResult {
    pub fits: bool,
    pub uvs: Vec<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct UvProjectResult {
    pub fits: bool,
    pub projected: u32,
    pub skipped: u32,
    pub uvs: Vec<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct UvUnwrapResult {
    pub unwrapped: u32,
    pub skipped: u32,
    pub uvs: Vec<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct UvSplitPlan {
    pub sources: Vec<u32>,
    pub tris: Vec<u32>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct UvTransformParams {
    pub translate: [f64; 2],
    pub scale: [f64; 2],
    pub rotation_radians: f64,
    pub pivot: [f64; 2],
}

impl RadicleLibrary {
    fn uv_fns(&self) -> Result<&NifUvFns> {
        self.inner.nif_uv.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_mesh_uv",
        })
    }

    pub fn supports_nif_uv(&self) -> bool {
        self.inner.nif_uv.is_some()
    }

    pub fn uv_islands(&self, vertex_count: usize, tris: &[u32]) -> Result<Vec<u32>> {
        let f = self.uv_fns()?;
        UvMesh {
            vertex_count,
            tris,
            ..UvMesh::default()
        }
        .need_tris()?;
        self.out_vec(f.free_refs, |p, n| unsafe {
            (f.islands)(vertex_count, tris.as_ptr(), tris.len(), p, n)
        })
    }

    pub fn uv_resolve_pivot(&self, m: &UvMesh<'_>, mode: u32) -> Result<[f32; 2]> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        let (mut u, mut v) = (0.0f32, 0.0f32);
        self.check_status(unsafe {
            (f.resolve_pivot)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                mode,
                &mut u,
                &mut v,
            )
        })?;
        Ok([u, v])
    }

    pub fn uv_transform(&self, m: &UvMesh<'_>, p: &UvTransformParams) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.transform)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                p.translate[0],
                p.translate[1],
                p.scale[0],
                p.scale[1],
                p.rotation_radians,
                p.pivot[0],
                p.pivot[1],
                out,
                n,
            )
        })
    }

    pub fn uv_pack(&self, m: &UvMesh<'_>, margin: f64) -> Result<UvPackResult> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_ids()?;
        let mut fits = 0u8;
        let uvs = self.out_vec(f.free_floats, |out, n| unsafe {
            (f.pack)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.ids.as_ptr(),
                m.selection.as_ptr(),
                m.selection.len(),
                margin,
                out,
                n,
                &mut fits,
            )
        })?;
        Ok(UvPackResult { fits: fits != 0, uvs })
    }

    pub fn uv_average_scale(&self, m: &UvMesh<'_>) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_positions()?;
        m.need_tris()?;
        m.need_ids()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.average_scale)(
                m.uvs.as_ptr(),
                m.positions.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                m.ids.as_ptr(),
                m.selection.as_ptr(),
                m.selection.len(),
                out,
                n,
            )
        })
    }

    pub fn uv_tri_stretch(&self, m: &UvMesh<'_>) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_positions()?;
        m.need_tris()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.tri_stretch)(
                m.uvs.as_ptr(),
                m.positions.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                out,
                n,
            )
        })
    }

    pub fn uv_smart_project(&self, m: &UvMesh<'_>, margin: f64) -> Result<UvProjectResult> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_positions()?;
        m.need_tris()?;
        m.need_ids()?;
        let (mut projected, mut skipped, mut fits) = (0u32, 0u32, 0u8);
        let uvs = self.out_vec(f.free_floats, |out, n| unsafe {
            (f.smart_project)(
                m.uvs.as_ptr(),
                m.positions.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                m.ids.as_ptr(),
                m.selection.as_ptr(),
                m.selection.len(),
                margin,
                out,
                n,
                &mut projected,
                &mut skipped,
                &mut fits,
            )
        })?;
        Ok(UvProjectResult {
            fits: fits != 0,
            projected,
            skipped,
            uvs,
        })
    }

    pub fn uv_lscm_unwrap(
        &self,
        m: &UvMesh<'_>,
        pin_vertices: &[u32],
        pin_uvs: &[f32],
    ) -> Result<UvUnwrapResult> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_positions()?;
        m.need_tris()?;
        m.need_ids()?;
        if pin_uvs.len() != pin_vertices.len() * 2 {
            return Err(invalid("pin_uvs needs 2 floats per pinned vertex"));
        }
        let (mut unwrapped, mut skipped) = (0u32, 0u32);
        let uvs = self.out_vec(f.free_floats, |out, n| unsafe {
            (f.lscm_unwrap)(
                m.uvs.as_ptr(),
                m.positions.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                m.ids.as_ptr(),
                m.selection.as_ptr(),
                m.selection.len(),
                pin_vertices.as_ptr(),
                pin_uvs.as_ptr(),
                pin_vertices.len(),
                out,
                n,
                &mut unwrapped,
                &mut skipped,
            )
        })?;
        Ok(UvUnwrapResult {
            unwrapped,
            skipped,
            uvs,
        })
    }

    pub fn uv_relax(&self, m: &UvMesh<'_>, iterations: f64) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_tris()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.relax)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                m.selection.as_ptr(),
                m.selection.len(),
                iterations,
                out,
                n,
            )
        })
    }

    pub fn uv_stitch(&self, m: &UvMesh<'_>, eps: f64) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_positions()?;
        m.need_ids()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.stitch)(
                m.uvs.as_ptr(),
                m.positions.as_ptr(),
                m.vertex_count,
                m.ids.as_ptr(),
                m.selection.as_ptr(),
                m.selection.len(),
                eps,
                out,
                n,
            )
        })
    }

    pub fn uv_overlapping_faces(&self, m: &UvMesh<'_>) -> Result<Vec<u32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        m.need_tris()?;
        self.out_vec(f.free_refs, |out, n| unsafe {
            (f.overlapping_faces)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.tris.as_ptr(),
                m.tris.len(),
                m.hidden.as_ptr(),
                m.hidden.len(),
                out,
                n,
            )
        })
    }

    pub fn uv_seams_in_selection(&self, m: &UvMesh<'_>) -> Result<Vec<u32>> {
        let f = self.uv_fns()?;
        m.need_tris()?;
        let mut seams: *mut u32 = ptr::null_mut();
        let mut pairs = 0usize;
        let status = unsafe {
            (f.seams_in_selection)(
                m.tris.as_ptr(),
                m.tris.len(),
                m.selection.as_ptr(),
                m.selection.len(),
                m.hidden.as_ptr(),
                m.hidden.len(),
                &mut seams,
                &mut pairs,
            )
        };
        if let Err(err) = self.check_status(status) {
            if !seams.is_null() {
                unsafe { (f.free_refs)(seams) };
            }
            return Err(err);
        }
        Ok(unsafe { take_vec(seams, pairs * 2, f.free_refs) })
    }

    pub fn uv_split_plan(
        &self,
        vertex_count: usize,
        tris: &[u32],
        seam_edges: &[u32],
    ) -> Result<UvSplitPlan> {
        let f = self.uv_fns()?;
        UvMesh {
            vertex_count,
            tris,
            ..UvMesh::default()
        }
        .need_tris()?;
        if seam_edges.len() % 2 != 0 {
            return Err(invalid("seams must be vertex pairs"));
        }
        let (mut sources, mut out_tris): (*mut u32, *mut u32) = (ptr::null_mut(), ptr::null_mut());
        let (mut source_count, mut tri_count) = (0usize, 0usize);
        let status = unsafe {
            (f.split_plan)(
                vertex_count,
                tris.as_ptr(),
                tris.len(),
                seam_edges.as_ptr(),
                seam_edges.len() / 2,
                &mut sources,
                &mut source_count,
                &mut out_tris,
                &mut tri_count,
            )
        };
        if let Err(err) = self.check_status(status) {
            unsafe {
                for p in [sources, out_tris] {
                    if !p.is_null() {
                        (f.free_refs)(p);
                    }
                }
            }
            return Err(err);
        }
        Ok(UvSplitPlan {
            sources: unsafe { take_vec(sources, source_count, f.free_refs) },
            tris: unsafe { take_vec(out_tris, tri_count, f.free_refs) },
        })
    }

    pub fn uv_merge_at_centre(&self, m: &UvMesh<'_>) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.merge_at_centre)(m.uvs.as_ptr(), m.vertex_count, m.selection.as_ptr(), m.selection.len(), out, n)
        })
    }

    pub fn uv_merge_by_distance(&self, m: &UvMesh<'_>, distance: f64) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.merge_by_distance)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                distance,
                out,
                n,
            )
        })
    }

    pub fn uv_align(&self, m: &UvMesh<'_>, axis: u32, to: u32) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.align)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                axis,
                to,
                out,
                n,
            )
        })
    }

    pub fn uv_snap_grid(&self, m: &UvMesh<'_>, step: f64) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.snap_grid)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                step,
                out,
                n,
            )
        })
    }

    pub fn uv_snap_pixels(&self, m: &UvMesh<'_>, width: f64, height: f64, centre: bool) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.snap_pixels)(
                m.uvs.as_ptr(),
                m.vertex_count,
                m.selection.as_ptr(),
                m.selection.len(),
                width,
                height,
                u8::from(centre),
                out,
                n,
            )
        })
    }

    pub fn uv_clamp_tile(&self, m: &UvMesh<'_>) -> Result<Vec<f32>> {
        let f = self.uv_fns()?;
        m.need_uvs()?;
        self.out_vec(f.free_floats, |out, n| unsafe {
            (f.clamp_tile)(m.uvs.as_ptr(), m.vertex_count, m.selection.as_ptr(), m.selection.len(), out, n)
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mesh_arrays_that_disagree_with_the_vertex_count_are_refused() {
        let mesh = UvMesh {
            vertex_count: 3,
            uvs: &[0.0; 6],
            positions: &[0.0; 9],
            tris: &[0, 1, 2],
            ids: &[0; 3],
            selection: &[],
            hidden: &[],
        };
        assert!(mesh.need_uvs().and(mesh.need_positions()).and(mesh.need_tris()).and(mesh.need_ids()).is_ok());
        let short = UvMesh { vertex_count: 4, tris: &[0, 1], ..mesh };
        assert!(short.need_uvs().is_err());
        assert!(short.need_positions().is_err());
        assert!(short.need_tris().is_err());
        assert!(short.need_ids().is_err());
    }
}
