use std::ffi::{c_char, CString};
use std::path::Path;
use std::ptr;

use crate::cell_edit::{unsupported, KeyArena};
use crate::cell_tools_raw::*;
use crate::cells::{form_key_from_raw, FormKeyData};
use crate::cells_raw::RadicleFormKey;
use crate::error::{RadicleError, Result};
use crate::ffi_util::text;
use crate::{EnvHandle, RadicleLibrary, RadicleStatus};

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum BatchScope {
    References(Vec<FormKeyData>),
    Cell(FormKeyData),
    Loaded,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BatchSelection {
    pub scope: BatchScope,
    pub match_base: Option<FormKeyData>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct BatchTargets {
    pub references: Vec<FormKeyData>,
    pub cells: usize,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CleanupOptions {
    pub excess: bool,
    pub max_count: Option<usize>,
    pub by_model: bool,
}

/// `format` is 0 for the file extension, 1 for r16 and 2 for png; a zero `raw_width` is unset.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct HeightmapOptions {
    pub min_x: Option<i32>,
    pub min_y: Option<i32>,
    pub max_x: Option<i32>,
    pub max_y: Option<i32>,
    pub offset: Option<f32>,
    pub scale: Option<f32>,
    pub format: i32,
    pub raw_width: u32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct WorkshopSetup {
    pub workbench: FormKeyData,
    pub primitive_keyword: FormKeyData,
    pub primitive: Option<FormKeyData>,
    pub location: Option<FormKeyData>,
    pub primitive_base: Option<FormKeyData>,
    pub primitive_size: Option<[f32; 3]>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct TerrainLayer {
    pub diffuse: String,
    pub weights: Vec<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct TerrainCell {
    pub cell: FormKeyData,
    pub grid_x: i32,
    pub grid_y: i32,
    pub heights: Vec<f32>,
    pub colors: Vec<u8>,
    pub layers: Vec<TerrainLayer>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct WorldTerrain {
    pub cells: Vec<TerrainCell>,
    pub malformed_cells: usize,
}

/// A tile without land has side 0 and no samples.
#[derive(Debug, Clone, PartialEq)]
pub struct DistantLandTile {
    pub side: i32,
    pub heights: Vec<f32>,
    pub colors: Vec<u8>,
    pub land_cells: usize,
    pub malformed_cells: usize,
    pub texture: String,
}

impl From<&CleanupOptions> for RadicleCleanupOptions {
    fn from(options: &CleanupOptions) -> Self {
        Self {
            mode: i32::from(options.excess),
            has_max_count: i32::from(options.max_count.is_some()),
            max_count: options.max_count.unwrap_or(0),
            by_model: i32::from(options.by_model),
        }
    }
}

fn internal(detail: impl Into<String>) -> RadicleError {
    RadicleError::Api {
        status: RadicleStatus::InternalError,
        detail: detail.into(),
    }
}

unsafe fn copied<T: Copy>(ptr: *const T, count: usize) -> Vec<T> {
    if ptr.is_null() || count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(ptr, count).to_vec()
    }
}

fn optional_key(arena: &mut KeyArena, key: Option<&FormKeyData>) -> Result<(i32, RadicleFormKey)> {
    Ok(match key {
        Some(key) => (1, arena.key(key)?),
        None => (0, RadicleFormKey::default()),
    })
}

pub(crate) fn raw_workshop(arena: &mut KeyArena, setup: &WorkshopSetup) -> Result<RadicleWorkshopSetup> {
    let (has_primitive, primitive) = optional_key(arena, setup.primitive.as_ref())?;
    let (has_location, location) = optional_key(arena, setup.location.as_ref())?;
    let (has_primitive_base, primitive_base) = optional_key(arena, setup.primitive_base.as_ref())?;
    Ok(RadicleWorkshopSetup {
        workbench: arena.key(&setup.workbench)?,
        primitive_keyword: arena.key(&setup.primitive_keyword)?,
        has_primitive,
        primitive,
        has_location,
        location,
        has_primitive_base,
        primitive_base,
        has_primitive_size: i32::from(setup.primitive_size.is_some()),
        primitive_size: setup.primitive_size.unwrap_or_default(),
    })
}

pub(crate) fn raw_heightmap(options: &HeightmapOptions) -> RadicleHeightmapOptions {
    let grid = |value: Option<i32>| (i32::from(value.is_some()), value.unwrap_or(0));
    let number = |value: Option<f32>| (i32::from(value.is_some()), value.unwrap_or(0.0));
    let mut raw = RadicleHeightmapOptions {
        format: options.format,
        raw_width: options.raw_width,
        ..Default::default()
    };
    (raw.has_min_x, raw.min_x) = grid(options.min_x);
    (raw.has_min_y, raw.min_y) = grid(options.min_y);
    (raw.has_max_x, raw.max_x) = grid(options.max_x);
    (raw.has_max_y, raw.max_y) = grid(options.max_y);
    (raw.has_offset, raw.offset) = number(options.offset);
    (raw.has_scale, raw.scale) = number(options.scale);
    raw
}

unsafe fn terrain_cell(raw: &RadicleCellTerrain) -> Result<TerrainCell> {
    let layers = if raw.layers.is_null() {
        &[][..]
    } else {
        std::slice::from_raw_parts(raw.layers, raw.layer_count)
    };
    Ok(TerrainCell {
        cell: form_key_from_raw(raw.cell).ok_or_else(|| internal("terrain cell has no key"))?,
        grid_x: raw.grid_x,
        grid_y: raw.grid_y,
        heights: copied(raw.heights, raw.height_count),
        colors: copied(raw.colors, raw.color_count),
        layers: layers
            .iter()
            .map(|layer| TerrainLayer {
                diffuse: text(layer.diffuse),
                weights: copied(layer.weights, layer.weight_count),
            })
            .collect(),
    })
}

impl RadicleLibrary {
    pub(crate) fn owned_text(&self, call: impl FnOnce(*mut *mut c_char) -> i32) -> Result<String> {
        let free = self.inner.cell_tools.free_text.ok_or_else(|| unsupported("radicle_free_text"))?;
        let mut out: *mut c_char = ptr::null_mut();
        self.check_status(call(&mut out))?;
        if out.is_null() {
            return Err(internal("Radicle returned no text"));
        }
        let value = unsafe { text(out) };
        unsafe { free(out) };
        Ok(value)
    }
}

impl EnvHandle {
    fn key_json(&self, func: Option<FnKeyJson>, name: &'static str, key: &FormKeyData) -> Result<String> {
        let func = func.ok_or_else(|| unsupported(name))?;
        let mut arena = KeyArena::default();
        let key = arena.key(key)?;
        self.lib.owned_text(|out| unsafe { func(self.raw, key, out) })
    }

    pub fn reference_relations_json(&self, reference: &FormKeyData) -> Result<String> {
        let func = self.lib.inner.cell_tools.reference_relations;
        self.key_json(func, "radicle_env_reference_relations", reference)
    }

    pub fn check_navmesh_json(&self, navmesh: &FormKeyData) -> Result<String> {
        let func = self.lib.inner.cell_tools.check_navmesh;
        self.key_json(func, "radicle_env_check_navmesh", navmesh)
    }

    pub fn world_regions_json(&self, world: &FormKeyData) -> Result<String> {
        let func = self.lib.inner.cell_tools.world_regions;
        self.key_json(func, "radicle_env_world_regions_json", world)
    }

    pub fn audit_navmeshes_json(&self, scope: &FormKeyData, scope_is_world: bool) -> Result<String> {
        let func = self.lib.inner.cell_tools.audit_navmeshes;
        let func = func.ok_or_else(|| unsupported("radicle_env_audit_navmeshes"))?;
        let mut arena = KeyArena::default();
        let scope = arena.key(scope)?;
        let is_world = i32::from(scope_is_world);
        self.lib.owned_text(|out| unsafe { func(self.raw, scope, is_world, out) })
    }

    pub fn plan_cell_cleanup_json(&self, cell: &FormKeyData, options: &CleanupOptions) -> Result<String> {
        let func = self.lib.inner.cell_tools.plan_cell_cleanup;
        let func = func.ok_or_else(|| unsupported("radicle_env_plan_cell_cleanup"))?;
        let mut arena = KeyArena::default();
        let cell = arena.key(cell)?;
        let raw = RadicleCleanupOptions::from(options);
        self.lib.owned_text(|out| unsafe { func(self.raw, cell, &raw, out) })
    }

    pub fn batch_target_limit(&self) -> Result<usize> {
        let func = self.lib.inner.cell_tools.batch_target_limit;
        let func = func.ok_or_else(|| unsupported("radicle_batch_target_limit"))?;
        Ok(unsafe { func() })
    }

    pub fn collect_batch_targets(&self, selection: &BatchSelection) -> Result<BatchTargets> {
        let fns = &self.lib.inner.cell_tools;
        let collect = fns
            .collect_batch_targets
            .ok_or_else(|| unsupported("radicle_env_collect_batch_targets"))?;
        let free = fns.free_form_keys.ok_or_else(|| unsupported("radicle_free_form_keys"))?;
        let mut arena = KeyArena::default();
        let mut references = Vec::new();
        let mut cell = RadicleFormKey::default();
        let scope = match &selection.scope {
            BatchScope::References(keys) => {
                for key in keys {
                    references.push(arena.key(key)?);
                }
                0
            }
            BatchScope::Cell(key) => {
                cell = arena.key(key)?;
                1
            }
            BatchScope::Loaded => 2,
        };
        let (has_match_base, match_base) = optional_key(&mut arena, selection.match_base.as_ref())?;
        let raw = RadicleBatchSelection {
            scope,
            references: references.as_ptr(),
            reference_count: references.len(),
            cell,
            has_match_base,
            match_base,
        };
        let mut keys: *mut RadicleFormKey = ptr::null_mut();
        let (mut count, mut cells) = (0usize, 0usize);
        let status = unsafe { collect(self.raw, &raw, &mut keys, &mut count, &mut cells) };
        self.lib.check_status(status)?;
        let found = unsafe { copied(keys, count) };
        let references = found
            .into_iter()
            .map(|key| unsafe { form_key_from_raw(key) }.ok_or_else(|| internal("a batch target has no key")))
            .collect::<Result<Vec<_>>>();
        if !keys.is_null() {
            unsafe { free(keys) };
        }
        Ok(BatchTargets { references: references?, cells })
    }

    pub fn plan_collection_json(&self, request_json: &str) -> Result<String> {
        let func = self.lib.inner.cell_tools.plan_collection;
        let func = func.ok_or_else(|| unsupported("radicle_env_plan_collection"))?;
        let request = CString::new(request_json)?;
        self.lib.owned_text(|out| unsafe { func(self.raw, request.as_ptr(), out) })
    }

    pub fn workshop_context_json(&self, location: Option<&FormKeyData>) -> Result<String> {
        let func = self.lib.inner.cell_tools.workshop_context;
        let func = func.ok_or_else(|| unsupported("radicle_env_workshop_context"))?;
        let mut arena = KeyArena::default();
        let (has_location, location) = optional_key(&mut arena, location)?;
        self.lib.owned_text(|out| unsafe { func(self.raw, has_location, location, out) })
    }

    pub fn validate_workshop_setup_json(&self, setup: &WorkshopSetup) -> Result<String> {
        let func = self.lib.inner.cell_tools.validate_workshop;
        let func = func.ok_or_else(|| unsupported("radicle_env_validate_workshop_setup"))?;
        let mut arena = KeyArena::default();
        let raw = raw_workshop(&mut arena, setup)?;
        self.lib.owned_text(|out| unsafe { func(self.raw, &raw, out) })
    }

    pub fn world_terrain(
        &self,
        world: &FormKeyData,
        center: (i32, i32),
        radius: i32,
        max_layers: i32,
    ) -> Result<WorldTerrain> {
        let fns = &self.lib.inner.cell_tools;
        let describe = fns.world_terrain.ok_or_else(|| unsupported("radicle_env_world_terrain"))?;
        let free = fns.world_terrain_free.ok_or_else(|| unsupported("radicle_world_terrain_free"))?;
        let mut arena = KeyArena::default();
        let world = arena.key(world)?;
        let mut out: *mut RadicleWorldTerrain = ptr::null_mut();
        let status = unsafe { describe(self.raw, world, center.0, center.1, radius, max_layers, &mut out) };
        self.lib.check_status(status)?;
        if out.is_null() {
            return Err(internal("radicle_env_world_terrain returned nothing"));
        }
        let result = unsafe {
            let terrain = &*out;
            let cells = if terrain.cells.is_null() {
                &[][..]
            } else {
                std::slice::from_raw_parts(terrain.cells, terrain.cell_count)
            };
            cells
                .iter()
                .map(|cell| terrain_cell(cell))
                .collect::<Result<Vec<_>>>()
                .map(|cells| WorldTerrain { cells, malformed_cells: terrain.malformed_cells })
        };
        unsafe { free(out) };
        result
    }

    pub fn export_world_heightmap_json(
        &self,
        world: &FormKeyData,
        path: &Path,
        options: &HeightmapOptions,
    ) -> Result<String> {
        let func = self.lib.inner.cell_tools.export_heightmap;
        let func = func.ok_or_else(|| unsupported("radicle_env_export_world_heightmap"))?;
        let mut arena = KeyArena::default();
        let world = arena.key(world)?;
        let path = CString::new(path.to_string_lossy().as_ref())?;
        let raw = raw_heightmap(options);
        self.lib.owned_text(|out| unsafe { func(self.raw, world, path.as_ptr(), &raw, out) })
    }

    pub fn distant_land(&self, world: &FormKeyData, level: i32, origin: (i32, i32)) -> Result<DistantLandTile> {
        let fns = &self.lib.inner.cell_tools;
        let describe = fns.distant_land.ok_or_else(|| unsupported("radicle_env_distant_land"))?;
        let free = fns.distant_land_free.ok_or_else(|| unsupported("radicle_distant_land_free"))?;
        let mut arena = KeyArena::default();
        let world = arena.key(world)?;
        let mut out: *mut RadicleDistantLand = ptr::null_mut();
        let status = unsafe { describe(self.raw, world, level, origin.0, origin.1, &mut out) };
        self.lib.check_status(status)?;
        if out.is_null() {
            return Err(internal("radicle_env_distant_land returned nothing"));
        }
        let tile = unsafe {
            let raw = &*out;
            DistantLandTile {
                side: raw.side,
                heights: copied(raw.heights, raw.height_count),
                colors: copied(raw.colors, raw.color_count),
                land_cells: raw.land_cells,
                malformed_cells: raw.malformed_cells,
                texture: text(raw.texture),
            }
        };
        unsafe { free(out) };
        Ok(tile)
    }
}
