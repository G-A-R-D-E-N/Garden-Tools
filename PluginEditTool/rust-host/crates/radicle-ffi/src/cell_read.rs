use std::ffi::{CString, c_char};
use std::ptr;

use crate::cell_read_raw::{
    CellReadFns, RadicleCellSummary, RadicleLandBlend, RadicleLandHeights, RadicleLandPaint,
    RadiclePlacedRef, RadicleWorldspaceInfo, LAND_GRID,
};
use crate::cells::{form_key_from_raw, opt_cstr, FormKeyData, RecordSummary};
use crate::cells_raw::{RadicleCellInfo, RadicleFormKey, RadicleNavmeshTriangle, RadicleRecord};
use crate::error::{RadicleError, Result};
use crate::placed_scripts::{placed_scripts, PlacedScripts};
use crate::preview_raw::{RadicleCellReference, RadicleCellView};
use crate::{EnvHandle, RadicleLibrary, RadicleStatus};

pub const LAND_GRID_SIZE: usize = LAND_GRID;

#[derive(Debug, Clone, PartialEq)]
pub struct CellSummaryData {
    pub key: Option<FormKeyData>,
    pub editor_id: Option<String>,
    pub name_kind: i32,
    pub name_text: Option<String>,
    pub name_string_id: u32,
    pub interior: bool,
    pub grid: Option<(i32, i32)>,
    pub worldspace: Option<FormKeyData>,
    pub localized: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct BaseObjectData {
    pub signature: String,
    pub editor_id: Option<String>,
    pub type_name: Option<String>,
    pub model_path: Option<String>,
    pub editor_marker: bool,
    pub decal_diffuse: Option<String>,
    pub decal_width: Option<f32>,
    pub decal_height: Option<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct PlacedRefRow {
    pub key: Option<FormKeyData>,
    pub record_type: String,
    pub editor_id: Option<String>,
    pub base: Option<FormKeyData>,
    pub base_info: Option<BaseObjectData>,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub scale: f32,
    pub persistent: bool,
    pub initially_disabled: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CellViewData {
    pub summary: CellSummaryData,
    pub total: usize,
    pub references: Vec<PlacedRefRow>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct LandHeightsData {
    pub land: Option<FormKeyData>,
    pub has_heights: bool,
    pub base: f32,
    pub heights: Vec<f32>,
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct LandLayerData {
    pub is_base: bool,
    pub texture: Option<FormKeyData>,
    pub quadrant: u8,
    pub layer: u16,
    pub alpha: Option<Vec<f32>>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct LandBlendLayerData {
    pub texture: Option<FormKeyData>,
    pub weights: Vec<f32>,
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct LandPaintData {
    pub land: Option<FormKeyData>,
    pub flags: Option<u32>,
    pub colors: Vec<u8>,
    pub layers: Vec<LandLayerData>,
    pub base_textures: Vec<Option<FormKeyData>>,
    pub blend: Vec<LandBlendLayerData>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct WorldspaceInfoData {
    pub parent: Option<FormKeyData>,
    pub parent_flags: Option<u16>,
    pub climate: Option<FormKeyData>,
    pub water: Option<FormKeyData>,
    pub lighting_template: Option<FormKeyData>,
    pub land_defaults: Option<(f32, f32)>,
    pub bounds_min: Option<[f32; 2]>,
    pub bounds_max: Option<[f32; 2]>,
    pub flags: Option<u8>,
    pub lod_water: Option<FormKeyData>,
    pub lod_water_height: Option<f32>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CellPropertiesData {
    pub flags: Option<u16>,
    pub grid: Option<(i32, i32)>,
    pub lighting: Option<CellLightingData>,
    pub lighting_template: Option<FormKeyData>,
    pub water_height: Option<f32>,
    pub water: Option<FormKeyData>,
    pub image_space: Option<FormKeyData>,
    pub encounter_zone: Option<FormKeyData>,
    pub location: Option<FormKeyData>,
    pub acoustic_space: Option<FormKeyData>,
    pub music_type: Option<FormKeyData>,
    pub sky_weather_region: Option<FormKeyData>,
    pub god_rays: Option<FormKeyData>,
    pub lock_list: Option<FormKeyData>,
    pub owner: Option<FormKeyData>,
    pub owner_rank: Option<i32>,
    pub exterior_lod: Option<(Option<FormKeyData>, [f32; 3])>,
    pub worldspace: Option<FormKeyData>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CellLightingData {
    pub ambient: [u8; 3],
    pub directional: [u8; 3],
    pub fog_near_color: [u8; 3],
    pub fog_near: f32,
    pub fog_far: f32,
    pub directional_rotation_xy: i32,
    pub directional_rotation_z: i32,
    pub directional_fade: f32,
    pub fog_clip_distance: f32,
    pub fog_power: f32,
    pub fog_far_color: Option<[u8; 3]>,
    pub fog_max: Option<f32>,
    pub light_fade: Option<(f32, f32)>,
    pub inherits: Option<u32>,
}

#[derive(Debug, Clone, Default, PartialEq)]
pub struct PlacedRefData {
    pub signature: String,
    pub base: Option<FormKeyData>,
    pub placement: Option<([f32; 3], [f32; 3])>,
    pub scale: Option<f32>,
    pub layer: Option<FormKeyData>,
    pub encounter_zone: Option<FormKeyData>,
    pub location_reference: Option<FormKeyData>,
    pub attach_ref: Option<FormKeyData>,
    pub enable_parent: Option<FormKeyData>,
    pub enable_parent_flags: Option<u8>,
    pub owner: Option<FormKeyData>,
    pub no_crime: Option<bool>,
    pub faction_rank: Option<i32>,
    pub linked_refs: Vec<(Option<FormKeyData>, Option<FormKeyData>)>,
    pub activate_parents: Vec<(Option<FormKeyData>, f32)>,
    pub activate_parent_flags: Option<u8>,
    pub comments: Option<String>,
    pub teleport: Option<TeleportData>,
    pub map_marker: Option<MapMarkerData>,
    pub primitive: Option<([f32; 3], [f32; 4], u32)>,
    pub count: Option<i32>,
    pub level_modifier: Option<i32>,
    pub emittance: Option<FormKeyData>,
    pub radius: Option<f32>,
    pub script_count: Option<usize>,
    pub scripts: Option<PlacedScripts>,
    pub lock: Option<LockData>,
    pub ignored_by_sandbox: bool,
    pub open_by_default: bool,
}

#[derive(Debug, Clone, PartialEq)]
pub struct LockData {
    pub level: u8,
    pub key: Option<FormKeyData>,
    pub flags: u8,
}

#[derive(Debug, Clone, PartialEq)]
pub struct TeleportData {
    pub door: Option<FormKeyData>,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub flags: u32,
    pub transition_interior: Option<FormKeyData>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct MapMarkerData {
    pub flags: Option<u8>,
    pub marker_type: Option<u8>,
    pub name_text: Option<String>,
    pub name_string_id: u32,
}

struct OwnedKey {
    _plugin: CString,
    raw: RadicleFormKey,
}

fn owned_key(key: &FormKeyData) -> Result<OwnedKey> {
    let plugin = CString::new(key.plugin.as_str())?;
    let raw = RadicleFormKey {
        plugin: plugin.as_ptr(),
        local_id: key.local_id,
    };
    Ok(OwnedKey { _plugin: plugin, raw })
}

fn need<T>(func: Option<T>, capability: &'static str) -> Result<T> {
    func.ok_or(RadicleError::UnsupportedCapability { capability })
}

fn not_found(err: &RadicleError) -> bool {
    matches!(err, RadicleError::Api { status: RadicleStatus::NotFound, .. })
}

fn absent_on_missing<T>(result: Result<T>) -> Result<Option<T>> {
    match result {
        Ok(value) => Ok(Some(value)),
        Err(err) if not_found(&err) => Ok(None),
        Err(err) => Err(err),
    }
}

pub fn is_placed_signature(signature: &str) -> bool {
    matches!(
        signature,
        "REFR" | "ACHR" | "PGRE" | "PMIS" | "PHZD" | "PARW" | "PBAR" | "PBEA" | "PCON" | "PFLA"
    )
}

fn sig_text(sig: &[c_char; 5]) -> String {
    let bytes: Vec<u8> = sig.iter().take_while(|&&b| b != 0).map(|&b| b as u8).collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn rgb(c: crate::cells_raw::RadicleByteColor) -> [u8; 3] {
    [c.red, c.green, c.blue]
}

fn finite(value: f32) -> f32 {
    if value.is_finite() { value } else { 0.0 }
}

fn finite3(value: [f32; 3]) -> [f32; 3] {
    value.map(finite)
}

unsafe fn raw_slice<'a, T>(ptr: *const T, count: usize) -> &'a [T] {
    if ptr.is_null() || count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(ptr, count)
    }
}

pub(crate) fn heights_data(land: FormKeyData, raw: &RadicleLandHeights) -> LandHeightsData {
    LandHeightsData {
        land: Some(land),
        has_heights: raw.has_heights != 0,
        base: finite(raw.base),
        heights: raw.heights.iter().copied().map(finite).collect(),
    }
}

/// The blend fields are left empty; `read_blend` fills them.
pub(crate) fn paint_data(land: FormKeyData, raw: &RadicleLandPaint) -> LandPaintData {
    unsafe {
        LandPaintData {
            land: Some(land),
            flags: (raw.has_flags != 0).then_some(raw.flags),
            colors: raw_slice(raw.colors, raw.color_count).to_vec(),
            layers: raw_slice(raw.layers, raw.layer_count)
                .iter()
                .map(|l| LandLayerData {
                    is_base: l.is_base != 0,
                    texture: form_key_from_raw(l.texture),
                    quadrant: l.quadrant,
                    layer: l.layer,
                    alpha: (!l.alpha.is_null())
                        .then(|| raw_slice(l.alpha, l.alpha_count).iter().copied().map(finite).collect()),
                })
                .collect(),
            base_textures: Vec::new(),
            blend: Vec::new(),
        }
    }
}

struct ViewGuard {
    raw: *mut RadicleCellView,
    free: unsafe extern "C" fn(*mut RadicleCellView),
}

impl Drop for ViewGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.free)(self.raw) };
        }
    }
}

struct PlacedGuard<'a> {
    raw: *mut RadiclePlacedRef,
    fns: &'a CellReadFns,
}

impl Drop for PlacedGuard<'_> {
    fn drop(&mut self) {
        if let (false, Some(free)) = (self.raw.is_null(), self.fns.placed_ref_free) {
            unsafe { free(self.raw) };
        }
    }
}

fn summary_data(raw: &RadicleCellSummary) -> CellSummaryData {
    unsafe {
        CellSummaryData {
            key: form_key_from_raw(raw.key),
            editor_id: opt_cstr(raw.editor_id),
            name_kind: raw.name_kind,
            name_text: opt_cstr(raw.name_text),
            name_string_id: raw.name_string_id,
            interior: raw.interior != 0,
            grid: (raw.has_grid != 0).then_some((raw.grid_x, raw.grid_y)),
            worldspace: if raw.has_worldspace != 0 { form_key_from_raw(raw.worldspace) } else { None },
            localized: raw.localized != 0,
        }
    }
}

unsafe fn reference_row(raw: &RadicleCellReference) -> PlacedRefRow {
    let base_info = if raw.base_info.is_null() {
        None
    } else {
        let info = &*raw.base_info;
        Some(BaseObjectData {
            signature: sig_text(&info.signature),
            editor_id: opt_cstr(info.editor_id),
            type_name: opt_cstr(info.type_name),
            model_path: opt_cstr(info.model_path),
            editor_marker: info.editor_marker != 0,
            decal_diffuse: if info.has_decal != 0 { opt_cstr(info.decal_diffuse) } else { None },
            decal_width: (info.has_decal_width != 0).then_some(finite(info.decal_width)),
            decal_height: (info.has_decal_height != 0).then_some(finite(info.decal_height)),
        })
    };
    PlacedRefRow {
        key: form_key_from_raw(raw.key),
        record_type: opt_cstr(raw.record_type).unwrap_or_else(|| "REFR".to_string()),
        editor_id: opt_cstr(raw.editor_id),
        base: if raw.has_base != 0 { form_key_from_raw(raw.base) } else { None },
        base_info,
        position: finite3(raw.position),
        rotation: finite3(raw.rotation),
        scale: if raw.scale.is_finite() { raw.scale } else { 1.0 },
        persistent: raw.persistent != 0,
        initially_disabled: raw.initially_disabled != 0,
    }
}

unsafe fn placed_data(raw: &RadiclePlacedRef) -> PlacedRefData {
    let fk = |k: RadicleFormKey| form_key_from_raw(k);
    PlacedRefData {
        signature: sig_text(&raw.signature),
        base: fk(raw.base),
        placement: (raw.has_placement != 0).then(|| (finite3(raw.position), finite3(raw.rotation))),
        scale: (raw.has_scale != 0).then_some(finite(raw.scale)),
        layer: fk(raw.layer),
        encounter_zone: fk(raw.encounter_zone),
        location_reference: fk(raw.location_reference),
        attach_ref: fk(raw.attach_ref),
        enable_parent: if raw.has_enable_parent != 0 { fk(raw.enable_parent) } else { None },
        enable_parent_flags: (raw.has_enable_parent_flags != 0).then_some(raw.enable_parent_flags),
        owner: if raw.has_ownership != 0 { fk(raw.owner) } else { None },
        no_crime: (raw.has_no_crime != 0).then_some(raw.no_crime != 0),
        faction_rank: (raw.has_faction_rank != 0).then_some(raw.faction_rank),
        linked_refs: raw_slice(raw.linked_refs, raw.linked_ref_count)
            .iter()
            .map(|l| (fk(l.keyword), fk(l.reference)))
            .collect(),
        activate_parents: raw_slice(raw.activate_parents, raw.activate_parent_count)
            .iter()
            .map(|a| (fk(a.reference), finite(a.delay)))
            .collect(),
        activate_parent_flags: (raw.has_activate_parent_flags != 0)
            .then_some(raw.activate_parent_flags),
        comments: opt_cstr(raw.comments),
        teleport: (raw.has_teleport != 0).then(|| TeleportData {
            door: fk(raw.teleport_door),
            position: finite3(raw.teleport_position),
            rotation: finite3(raw.teleport_rotation),
            flags: raw.teleport_flags,
            transition_interior: fk(raw.teleport_transition_interior),
        }),
        map_marker: (raw.has_map_marker != 0).then(|| MapMarkerData {
            flags: (raw.has_map_marker_flags != 0).then_some(raw.map_marker_flags),
            marker_type: (raw.has_map_marker_type != 0).then_some(raw.map_marker_type),
            name_text: opt_cstr(raw.map_marker_name_text),
            name_string_id: raw.map_marker_name_string_id,
        }),
        primitive: (raw.has_primitive != 0).then(|| {
            (finite3(raw.primitive_bounds), raw.primitive_color.map(finite), raw.primitive_type)
        }),
        count: (raw.has_count != 0).then_some(raw.count),
        level_modifier: (raw.has_level_modifier != 0).then_some(raw.level_modifier),
        emittance: if raw.has_emittance != 0 { fk(raw.emittance) } else { None },
        radius: (raw.has_radius != 0).then_some(finite(raw.radius)),
        script_count: (raw.has_scripts != 0).then_some(raw.script_count),
        scripts: placed_scripts(raw),
        lock: (raw.has_lock != 0).then(|| LockData {
            level: raw.lock_level,
            key: fk(raw.lock_key),
            flags: raw.lock_flags,
        }),
        ignored_by_sandbox: raw.ignored_by_sandbox != 0,
        open_by_default: raw.open_by_default != 0,
    }
}

fn properties_data(info: &RadicleCellInfo) -> CellPropertiesData {
    unsafe {
        let fk = |k: RadicleFormKey| form_key_from_raw(k);
        let l = &info.lighting;
        CellPropertiesData {
            flags: (info.has_flags != 0).then_some(info.flags),
            grid: (info.has_grid != 0).then_some((info.grid_x, info.grid_y)),
            lighting: (info.has_lighting != 0).then(|| CellLightingData {
                ambient: rgb(l.ambient),
                directional: rgb(l.directional),
                fog_near_color: rgb(l.fog_near_color),
                fog_near: finite(l.fog_near),
                fog_far: finite(l.fog_far),
                directional_rotation_xy: l.directional_rotation_xy,
                directional_rotation_z: l.directional_rotation_z,
                directional_fade: finite(l.directional_fade),
                fog_clip_distance: finite(l.fog_clip_distance),
                fog_power: finite(l.fog_power),
                fog_far_color: (l.has_fog_far_color != 0).then(|| rgb(l.fog_far_color)),
                fog_max: (l.has_fog_max != 0).then_some(finite(l.fog_max)),
                light_fade: (l.has_light_fade != 0)
                    .then(|| (finite(l.light_fade_begin), finite(l.light_fade_end))),
                inherits: (l.has_inherits != 0).then_some(l.inherits),
            }),
            lighting_template: fk(info.lighting_template),
            water_height: (info.has_water_height != 0).then_some(finite(info.water_height)),
            water: fk(info.water),
            image_space: fk(info.image_space),
            encounter_zone: fk(info.encounter_zone),
            location: fk(info.location),
            acoustic_space: fk(info.acoustic_space),
            music_type: fk(info.music_type),
            sky_weather_region: fk(info.sky_weather_region),
            god_rays: fk(info.god_rays),
            lock_list: fk(info.lock_list),
            owner: fk(info.owner),
            owner_rank: (info.has_owner_rank != 0).then_some(info.owner_rank),
            exterior_lod: (info.has_exterior_lod != 0)
                .then(|| (fk(info.exterior_lod_worldspace), finite3(info.exterior_lod_offset))),
            worldspace: fk(info.worldspace),
        }
    }
}

impl RadicleLibrary {
    pub fn navmesh_edge_is_extra(&self, flags: u32, edge: usize) -> Result<bool> {
        let func = need(
            self.inner.cell_read.edge_is_extra,
            "radicle_navmesh_triangle_edge_is_extra",
        )?;
        let triangle = RadicleNavmeshTriangle { flags, ..Default::default() };
        let mut out = 0i32;
        let status = unsafe { func(&triangle, edge, &mut out) };
        self.check_status(status)?;
        Ok(out != 0)
    }
}

impl EnvHandle {
    fn read_fns(&self) -> &CellReadFns {
        &self.lib.inner.cell_read
    }

    fn resolve_id(
        &self,
        func: Option<crate::cell_read_raw::FnResolveId>,
        capability: &'static str,
        id: &str,
    ) -> Result<Option<FormKeyData>> {
        let func = need(func, capability)?;
        let c_id = CString::new(id)?;
        let mut key = RadicleFormKey::default();
        let status = unsafe { func(self.raw, c_id.as_ptr(), &mut key) };
        if status == RadicleStatus::NotFound as i32 {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        Ok(unsafe { form_key_from_raw(key) })
    }

    pub fn resolve_cell_id(&self, id: &str) -> Result<Option<FormKeyData>> {
        self.resolve_id(self.read_fns().resolve_cell, "radicle_env_resolve_cell", id)
    }

    pub fn resolve_worldspace_id(&self, id: &str) -> Result<Option<FormKeyData>> {
        self.resolve_id(
            self.read_fns().resolve_worldspace,
            "radicle_env_resolve_worldspace",
            id,
        )
    }

    pub fn find_cell_key_at_grid(
        &self,
        world: &FormKeyData,
        x: i32,
        y: i32,
    ) -> Result<Option<FormKeyData>> {
        let find = need(self.cell_fns()?.env_find_cell_at_grid, "radicle_env_find_cell_at_grid")?;
        let world = owned_key(world)?;
        let mut key = RadicleFormKey::default();
        let status = unsafe { find(self.raw, world.raw, x, y, &mut key) };
        if status == RadicleStatus::NotFound as i32 {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        Ok(unsafe { form_key_from_raw(key) })
    }

    fn winner_of(&self, key: &FormKeyData) -> Result<*const RadicleRecord> {
        self.resolve_winner_ptr(&key.plugin, key.local_id)
    }

    pub fn record_summary_of(&self, key: &FormKeyData) -> Result<RecordSummary> {
        let rec = self.winner_of(key)?;
        self.read_record_summary(rec)
    }

    /// `(bit index, name)` header flags of a placed reference; which table applies depends on the base signature.
    pub fn placed_ref_flag_rows(&self, placed: &str, base: Option<&str>) -> Result<Vec<(u32, String)>> {
        let func = need(self.read_fns().placed_ref_flag_table, "radicle_placed_ref_flag_table")?;
        let placed = CString::new(placed)?;
        let base = base.map(CString::new).transpose()?;
        let base_ptr = base.as_ref().map_or(ptr::null(), |text| text.as_ptr());
        let mut rows = ptr::null();
        let mut count = 0usize;
        let status = unsafe { func(placed.as_ptr(), base_ptr, &mut rows, &mut count) };
        self.lib.check_status(status)?;
        let rows = unsafe { raw_slice(rows, count) };
        Ok(rows.iter().filter_map(|row| unsafe { opt_cstr(row.name) }.map(|name| (row.bit, name))).collect())
    }

    pub fn cell_view(&self, cell: &FormKeyData, limit: usize) -> Result<CellViewData> {
        let fns = self
            .lib
            .inner
            .preview
            .cell_view
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability { capability: "radicle_env_cell_view" })?;
        let summary_fn = need(self.read_fns().cell_view_summary, "radicle_cell_view_summary")?;
        let cell = owned_key(cell)?;
        let mut raw_view: *mut RadicleCellView = ptr::null_mut();
        let status = unsafe { (fns.env_cell_view)(self.raw, cell.raw, &mut raw_view) };
        self.lib.check_status(status)?;
        let guard = ViewGuard { raw: raw_view, free: fns.free };
        let mut raw_summary = RadicleCellSummary::default();
        let status = unsafe { summary_fn(guard.raw, &mut raw_summary) };
        self.lib.check_status(status)?;
        let total = unsafe { (fns.reference_count)(guard.raw) };
        let mut references = Vec::with_capacity(total.min(limit));
        for index in 0..total.min(limit) {
            let mut raw_ref = RadicleCellReference::default();
            let status = unsafe { (fns.reference)(guard.raw, index, &mut raw_ref) };
            self.lib.check_status(status)?;
            references.push(unsafe { reference_row(&raw_ref) });
        }
        Ok(CellViewData { summary: summary_data(&raw_summary), total, references })
    }

    pub fn cell_properties(&self, cell: &FormKeyData) -> Result<CellPropertiesData> {
        let fns = self.cell_fns()?;
        let rec = self.winner_of(cell)?;
        let mut raw: RadicleCellInfo = unsafe { std::mem::zeroed() };
        let status = unsafe { (fns.cell_get_info)(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        Ok(properties_data(&raw))
    }

    fn land_record(&self, cell: &FormKeyData) -> Result<Option<(*const RadicleRecord, FormKeyData)>> {
        let func = need(self.read_fns().cell_landscape, "radicle_env_cell_landscape")?;
        let cell = owned_key(cell)?;
        let mut rec: *const RadicleRecord = ptr::null();
        let status = unsafe { func(self.raw, cell.raw, &mut rec) };
        if status == RadicleStatus::NotFound as i32 || (status == 0 && rec.is_null()) {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        let summary = self.read_record_summary(rec)?;
        let key = FormKeyData { plugin: summary.owner_plugin, local_id: summary.local_id };
        Ok(Some((rec, key)))
    }

    pub fn cell_land_heights(&self, cell: &FormKeyData) -> Result<Option<LandHeightsData>> {
        let func = need(self.read_fns().landscape_heights, "radicle_landscape_heights")?;
        let Some((rec, land)) = self.land_record(cell)? else {
            return Ok(None);
        };
        let mut heights = RadicleLandHeights::default();
        let status = unsafe { func(self.raw, rec, &mut heights) };
        self.lib.check_status(status)?;
        Ok(Some(heights_data(land, &heights)))
    }

    pub fn cell_land_paint(&self, cell: &FormKeyData) -> Result<Option<LandPaintData>> {
        let fns = self.read_fns();
        let decode = need(fns.landscape_paint, "radicle_landscape_paint")?;
        let free = need(fns.landscape_paint_free, "radicle_landscape_paint_free")?;
        let Some((rec, land)) = self.land_record(cell)? else {
            return Ok(None);
        };
        let mut raw: *mut RadicleLandPaint = ptr::null_mut();
        let status = unsafe { decode(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Ok(None);
        }
        let mut paint = paint_data(land, unsafe { &*raw });
        unsafe { free(raw) };
        self.fill_blend(rec, &mut paint)?;
        Ok(Some(paint))
    }

    fn fill_blend(&self, rec: *const RadicleRecord, paint: &mut LandPaintData) -> Result<()> {
        let fns = self.read_fns();
        let blend_fn = need(fns.landscape_blend, "radicle_landscape_blend")?;
        let free = need(fns.landscape_blend_free, "radicle_landscape_blend_free")?;
        let mut raw: *mut RadicleLandBlend = ptr::null_mut();
        let status = unsafe { blend_fn(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Ok(());
        }
        let read = self.read_blend(unsafe { &*raw }, paint);
        unsafe { free(raw) };
        read
    }

    pub(crate) fn read_blend(&self, blend: &RadicleLandBlend, paint: &mut LandPaintData) -> Result<()> {
        let weight_at = need(self.read_fns().blend_weight_at, "radicle_land_blend_weight_at")?;
        paint.base_textures = blend.base.iter().map(|k| unsafe { form_key_from_raw(*k) }).collect();
        for layer in unsafe { raw_slice(blend.layers, blend.layer_count) } {
            let mut weights = Vec::with_capacity(LAND_GRID * LAND_GRID);
            for row in 0..LAND_GRID as i32 {
                for column in 0..LAND_GRID as i32 {
                    let mut weight = 0.0f32;
                    let status = unsafe { weight_at(layer, row, column, &mut weight) };
                    self.lib.check_status(status)?;
                    weights.push(finite(weight));
                }
            }
            paint.blend.push(LandBlendLayerData {
                texture: unsafe { form_key_from_raw(layer.texture) },
                weights,
            });
        }
        Ok(())
    }

    pub fn land_texture_diffuse(&self, texture: &FormKeyData) -> Result<Option<String>> {
        let func = need(self.read_fns().texture_diffuse, "radicle_env_landscape_texture_diffuse")?;
        let texture = owned_key(texture)?;
        let mut path: *const c_char = ptr::null();
        let status = unsafe { func(self.raw, texture.raw, &mut path) };
        if status == RadicleStatus::NotFound as i32 {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        Ok(unsafe { opt_cstr(path) })
    }

    pub fn worldspace_info(&self, world: &FormKeyData) -> Result<WorldspaceInfoData> {
        let func = need(self.read_fns().worldspace_info, "radicle_worldspace_get_info")?;
        let rec = self.winner_of(world)?;
        let mut raw = RadicleWorldspaceInfo::default();
        let status = unsafe { func(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        let fk = |k: RadicleFormKey| unsafe { form_key_from_raw(k) };
        Ok(WorldspaceInfoData {
            parent: fk(raw.parent),
            parent_flags: (raw.has_parent_flags != 0).then_some(raw.parent_flags),
            climate: fk(raw.climate),
            water: fk(raw.water),
            lighting_template: fk(raw.lighting_template),
            land_defaults: (raw.has_land_defaults != 0)
                .then(|| (finite(raw.default_land_height), finite(raw.default_water_height))),
            bounds_min: (raw.has_bounds_min != 0).then(|| raw.bounds_min.map(finite)),
            bounds_max: (raw.has_bounds_max != 0).then(|| raw.bounds_max.map(finite)),
            flags: (raw.has_flags != 0).then_some(raw.flags),
            lod_water: fk(raw.lod_water),
            lod_water_height: (raw.has_lod_water_height != 0).then_some(finite(raw.lod_water_height)),
        })
    }

    pub fn placed_reference(&self, key: &FormKeyData) -> Result<Option<PlacedRefData>> {
        let fns = self.read_fns();
        let decode = need(fns.placed_ref_decode, "radicle_placed_ref_decode")?;
        let rec = match absent_on_missing(self.winner_of(key))? {
            Some(rec) => rec,
            None => return Ok(None),
        };
        let mut raw: *mut RadiclePlacedRef = ptr::null_mut();
        let status = unsafe { decode(self.raw, rec, &mut raw) };
        if status == RadicleStatus::ParseError as i32
            && !is_placed_signature(&self.read_record_summary(rec)?.signature)
        {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        let guard = PlacedGuard { raw, fns };
        if guard.raw.is_null() {
            return Ok(None);
        }
        Ok(Some(unsafe { placed_data(&*guard.raw) }))
    }

    pub fn cell_sky_json(&self, cell: &FormKeyData) -> Result<String> {
        let fns = &self.lib.inner.cell_read;
        let sky_fn = fns.cell_sky_json.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_env_cell_sky_json",
        })?;
        let free_text = fns.free_text.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_free_text",
        })?;
        let c_plugin = CString::new(cell.plugin.as_str())?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id: cell.local_id,
        };
        let mut out_json: *mut c_char = ptr::null_mut();
        self.lib
            .check_status(unsafe { sky_fn(self.raw, key, &mut out_json) })?;
        if out_json.is_null() {
            return Err(RadicleError::Api {
                status: RadicleStatus::InternalError,
                detail: "radicle_env_cell_sky_json returned NULL".to_string(),
            });
        }
        let text = unsafe { std::ffi::CStr::from_ptr(out_json) }
            .to_string_lossy()
            .into_owned();
        unsafe { free_text(out_json) };
        Ok(text)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    #[ignore = "needs RADICLE_DLL_PATH"]
    fn cell_read_exports_resolve_in_the_loaded_dll() {
        let path = std::env::var("RADICLE_DLL_PATH").expect("RADICLE_DLL_PATH is not set");
        let lib = RadicleLibrary::load(path).expect("RADICLE_DLL_PATH must load");
        let fns = &lib.inner.cell_read;
        assert!(fns.resolve_cell.is_some() && fns.resolve_worldspace.is_some());
        assert!(fns.cell_landscape.is_some() && fns.landscape_heights.is_some());
        assert!(fns.landscape_blend.is_some() && fns.landscape_blend_free.is_some());
        assert!(fns.blend_weight_at.is_some() && fns.landscape_paint.is_some());
        assert!(fns.landscape_paint_free.is_some() && fns.texture_diffuse.is_some());
        assert!(fns.worldspace_info.is_some() && fns.cell_view_summary.is_some());
        assert!(fns.placed_ref_decode.is_some() && fns.placed_ref_free.is_some());
        assert!(fns.edge_is_extra.is_some());
        assert!(fns.cell_sky_json.is_some() && fns.free_text.is_some());
        assert!(fns.placed_ref_flag_table.is_some());
    }

    #[test]
    fn rgb_and_finite_helpers_sanitize() {
        assert_eq!(finite(f32::NAN), 0.0);
        assert_eq!(finite3([1.0, f32::INFINITY, 2.0]), [1.0, 0.0, 2.0]);
    }
}
