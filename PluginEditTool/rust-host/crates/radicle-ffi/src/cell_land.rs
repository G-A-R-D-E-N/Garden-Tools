use std::ptr;

use crate::cell_edit::{unsupported, KeyArena, UNSET};
use crate::cell_edit_raw::RadiclePatchLand;
use crate::cell_read::{heights_data, paint_data, LandHeightsData, LandPaintData};
use crate::cell_read_raw::{RadicleLandPaint, RadicleLandPaintLayer};
use crate::cells::{form_key_from_raw, FormKeyData};
use crate::cells_raw::RadicleFormKey;
use crate::error::Result;
use crate::{EnvHandle, PluginHandle, RadicleStatus};

/// `None` leaves that part of the LAND unchanged; an empty layer list removes every texture layer.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct LandPaintInput {
    pub colors: Option<Vec<u8>>,
    pub layers: Option<Vec<LandPaintLayerInput>>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct LandPaintLayerInput {
    pub base: bool,
    pub quadrant: u8,
    pub layer: u16,
    pub texture: Option<FormKeyData>,
    pub alpha: Vec<f32>,
}

fn land_code(status: i32) -> Option<&'static str> {
    Some(match status {
        1 => "CellNotFound",
        2 => "CellDeleted",
        3 => "CellLandNotACell",
        4 => "CellLandMissing",
        5 => "CellLandMalformed",
        6 => "CellLandInvalid",
        7 => "CellLandTextureInvalid",
        8 => "CellLandTextureLimit",
        _ => return None,
    })
}

fn raw_layer(arena: &mut KeyArena, layer: &LandPaintLayerInput) -> Result<RadicleLandPaintLayer> {
    let texture = match &layer.texture {
        Some(key) => arena.key(key)?,
        None => RadicleFormKey::default(),
    };
    Ok(RadicleLandPaintLayer {
        is_base: i32::from(layer.base),
        texture,
        quadrant: layer.quadrant,
        layer: layer.layer,
        alpha: if layer.alpha.is_empty() { ptr::null() } else { layer.alpha.as_ptr() },
        alpha_count: layer.alpha.len(),
    })
}

impl PluginHandle {
    /// The CELL's LAND as this plugin holds it, or `None` when it does not override the LAND.
    pub fn cell_land(&self, env: &EnvHandle, cell: &FormKeyData) -> Result<Option<(LandHeightsData, LandPaintData)>> {
        let fns = &self.lib.inner.cell_edit;
        let read = fns.cell_land.ok_or_else(|| unsupported("radicle_plugin_cell_land"))?;
        let free = fns.free_patch_land.ok_or_else(|| unsupported("radicle_patch_land_free"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let mut raw: *mut RadiclePatchLand = ptr::null_mut();
        let status = unsafe { read(self.raw, env.raw, cell_key, &mut raw) };
        if status == RadicleStatus::NotFound as i32 {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Ok(None);
        }
        let view = unsafe { &*raw };
        let result = unsafe { form_key_from_raw(view.land) }.map(|land| {
            let heights = heights_data(land.clone(), &view.heights);
            let mut paint = paint_data(land, &view.paint);
            env.read_blend(&view.blend, &mut paint).map(|()| (heights, paint))
        });
        unsafe { free(raw) };
        result.transpose()
    }

    /// Copies the CELL and LAND into the patch; neighbour LANDs sharing a changed edge are updated too.
    pub fn set_cell_land_heights(&mut self, env: &EnvHandle, cell: &FormKeyData, heights: &[f32]) -> Result<()> {
        let f = self
            .lib
            .inner
            .cell_edit
            .set_cell_land_heights
            .ok_or_else(|| unsupported("radicle_plugin_set_cell_land_heights"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let mut out_status = UNSET;
        let status = unsafe { f(self.raw, env.raw, cell_key, heights.as_ptr(), heights.len(), &mut out_status) };
        self.lib.finish_edit(status, out_status, land_code)?;
        Ok(())
    }

    pub fn set_cell_land_paint(&mut self, env: &EnvHandle, cell: &FormKeyData, paint: &LandPaintInput) -> Result<()> {
        let f = self
            .lib
            .inner
            .cell_edit
            .set_cell_land_paint
            .ok_or_else(|| unsupported("radicle_plugin_set_cell_land_paint"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let layers = match &paint.layers {
            Some(list) => Some(list.iter().map(|layer| raw_layer(&mut arena, layer)).collect::<Result<Vec<_>>>()?),
            None => None,
        };
        let raw = RadicleLandPaint {
            has_flags: 0,
            flags: 0,
            colors: paint.colors.as_ref().map_or(ptr::null(), |colors| colors.as_ptr()),
            color_count: paint.colors.as_ref().map_or(0, Vec::len),
            layers: layers.as_ref().map_or(ptr::null(), |list| list.as_ptr()),
            layer_count: layers.as_ref().map_or(0, Vec::len),
            internal: ptr::null_mut(),
        };
        let mut out_status = UNSET;
        let status = unsafe { f(self.raw, env.raw, cell_key, &raw, &mut out_status) };
        self.lib.finish_edit(status, out_status, land_code)?;
        Ok(())
    }
}
