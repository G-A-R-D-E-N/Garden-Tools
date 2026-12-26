use std::ffi::{c_char, CStr, CString};
use std::ptr;

use libloading::Library;

use crate::cells_raw::{
    FnCellGetFormKeys, FnCellGetInfo, FnEnvCellNavmeshes, FnEnvFindCellAtGrid, FnEnvWinner,
    FnEnvWinnersOf, FnExteriorCellLayoutFor, FnFreeFormKeys, FnFreeRecordArray, FnNaviDecode,
    FnNaviFree, FnNavmeshDecode, FnNavmeshFree, FnRecordGetInfo, RadicleCellInfo,
    RadicleExteriorCellLayout, RadicleFormKey, RadicleNavi, RadicleNavmesh, RadicleRecord,
    RadicleRecordInfo,
};
use crate::error::{RadicleError, Result};
use crate::{try_load_sym, EnvHandle, RadicleLibrary};

pub(crate) struct CellFns {
    env_winners_of: FnEnvWinnersOf,
    env_winner: FnEnvWinner,
    free_record_array: FnFreeRecordArray,
    record_get_info: FnRecordGetInfo,
    pub(crate) cell_get_info: FnCellGetInfo,
    cell_get_regions: FnCellGetFormKeys,
    cell_get_previs_references: FnCellGetFormKeys,
    free_form_keys: FnFreeFormKeys,
    pub(crate) env_find_cell_at_grid: Option<FnEnvFindCellAtGrid>,
    exterior_cell_layout_for: FnExteriorCellLayoutFor,
    navmesh_decode: FnNavmeshDecode,
    navmesh_free: FnNavmeshFree,
    navi_decode: FnNaviDecode,
    navi_free: FnNaviFree,
    env_cell_navmeshes: Option<FnEnvCellNavmeshes>,
}

impl CellFns {
    pub(crate) fn try_load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                env_winners_of: try_load_sym(library, "radicle_env_winners_of")?,
                env_winner: try_load_sym(library, "radicle_env_winner")?,
                free_record_array: try_load_sym(library, "radicle_free_record_array")?,
                record_get_info: try_load_sym(library, "radicle_record_get_info")?,
                cell_get_info: try_load_sym(library, "radicle_cell_get_info")?,
                cell_get_regions: try_load_sym(library, "radicle_cell_get_regions")?,
                cell_get_previs_references: try_load_sym(
                    library,
                    "radicle_cell_get_previs_references",
                )?,
                free_form_keys: try_load_sym(library, "radicle_free_form_keys")?,
                env_find_cell_at_grid: try_load_sym(library, "radicle_env_find_cell_at_grid"),
                exterior_cell_layout_for: try_load_sym(library, "radicle_exterior_cell_layout_for")?,
                navmesh_decode: try_load_sym(library, "radicle_navmesh_decode")?,
                navmesh_free: try_load_sym(library, "radicle_navmesh_free")?,
                navi_decode: try_load_sym(library, "radicle_navi_decode")?,
                navi_free: try_load_sym(library, "radicle_navi_free")?,
                env_cell_navmeshes: try_load_sym(library, "radicle_env_cell_navmeshes"),
            })
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FormKeyData {
    pub plugin: String,
    pub local_id: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RecordSummary {
    pub owner_plugin: String,
    pub local_id: u32,
    pub signature: String,
    pub plugin_index: usize,
    pub record_flags: u32,
    pub deleted: bool,
    pub editor_id: Option<String>,
    pub name_text: Option<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct CellInfoData {
    pub has_flags: bool,
    pub flags: u16,
    pub is_interior: bool,
    pub has_grid: bool,
    pub grid_x: i32,
    pub grid_y: i32,
    pub has_land_flags: bool,
    pub land_flags: u8,
    pub has_lighting: bool,
    pub ambient_rgb: [u8; 3],
    pub directional_rgb: [u8; 3],
    pub fog_near: f32,
    pub fog_far: f32,
    pub has_water_height: bool,
    pub water_height: f32,
    pub worldspace: Option<FormKeyData>,
    pub location: Option<FormKeyData>,
    pub encounter_zone: Option<FormKeyData>,
    pub lighting_template: Option<FormKeyData>,
    pub image_space: Option<FormKeyData>,
    pub water: Option<FormKeyData>,
    pub acoustic_space: Option<FormKeyData>,
    pub music_type: Option<FormKeyData>,
    pub has_previs_timestamp: bool,
    pub previs_timestamp: u16,
    pub has_precombined_timestamp: bool,
    pub precombined_timestamp: u16,
    pub water_current_count: Option<u32>,
    pub water_environment_map: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ExteriorCellLayoutData {
    pub cell_x: i32,
    pub cell_y: i32,
    pub block_x: i32,
    pub block_y: i32,
    pub subblock_x: i32,
    pub subblock_y: i32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NavmeshVertexData {
    pub x: f32,
    pub y: f32,
    pub z: f32,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NavmeshTriangleData {
    pub vertices: [u16; 3],
    pub edges: [i16; 3],
    pub clearance: f32,
    pub traversal: u8,
    pub flags: u32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NavmeshEdgeLinkData {
    pub link_type: u32,
    pub navmesh: Option<FormKeyData>,
    pub triangle: i16,
    pub edge: u8,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NavmeshDoorLinkData {
    pub triangle: i16,
    pub crc: u32,
    pub door: Option<FormKeyData>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NavmeshData {
    pub has_geometry: bool,
    pub version: u32,
    pub parent_crc: u32,
    pub parent_world: Option<FormKeyData>,
    pub parent_cell: Option<FormKeyData>,
    pub grid_x: i16,
    pub grid_y: i16,
    pub vertices: Vec<NavmeshVertexData>,
    pub triangles: Vec<NavmeshTriangleData>,
    pub edges: Vec<NavmeshEdgeLinkData>,
    pub doors: Vec<NavmeshDoorLinkData>,
    pub precut_count: usize,
}

#[derive(Debug, Clone, PartialEq)]
pub struct NavmeshInfoEntry {
    pub navmesh: Option<FormKeyData>,
    pub flags: u32,
    pub location: NavmeshVertexData,
    pub preferred: f32,
    pub edge_count: usize,
    pub preferred_edge_count: usize,
    pub door_count: usize,
    pub has_island: bool,
    pub parent_world: Option<FormKeyData>,
    pub parent_cell: Option<FormKeyData>,
}

pub(crate) unsafe fn opt_cstr(ptr: *const c_char) -> Option<String> {
    if ptr.is_null() {
        return None;
    }
    Some(CStr::from_ptr(ptr).to_string_lossy().into_owned())
}

pub(crate) unsafe fn form_key_from_raw(raw: RadicleFormKey) -> Option<FormKeyData> {
    if raw.plugin.is_null() {
        return None;
    }
    Some(FormKeyData {
        plugin: CStr::from_ptr(raw.plugin).to_string_lossy().into_owned(),
        local_id: raw.local_id,
    })
}

fn c_sig_to_string(sig: &[c_char; 5]) -> String {
    let bytes: Vec<u8> = sig
        .iter()
        .take_while(|&&b| b != 0)
        .map(|&b| b as u8)
        .collect();
    String::from_utf8_lossy(&bytes).into_owned()
}

fn record_info_to_summary(info: &RadicleRecordInfo) -> RecordSummary {
    unsafe {
        RecordSummary {
            owner_plugin: opt_cstr(info.owner_plugin).unwrap_or_default(),
            local_id: info.local_id,
            signature: c_sig_to_string(&info.signature),
            plugin_index: info.plugin_index,
            record_flags: info.record_flags,
            deleted: info.deleted != 0,
            editor_id: opt_cstr(info.editor_id),
            name_text: opt_cstr(info.name_text),
        }
    }
}

fn cell_info_to_data(info: &RadicleCellInfo) -> CellInfoData {
    unsafe {
        let worldspace = form_key_from_raw(info.worldspace);
        let is_interior =
            info.has_flags != 0 && (info.flags & 0x0001) != 0 && worldspace.is_none();
        CellInfoData {
            has_flags: info.has_flags != 0,
            flags: info.flags,
            is_interior,
            has_grid: info.has_grid != 0,
            grid_x: info.grid_x,
            grid_y: info.grid_y,
            has_land_flags: info.has_land_flags != 0,
            land_flags: info.land_flags,
            has_lighting: info.has_lighting != 0,
            ambient_rgb: [
                info.lighting.ambient.red,
                info.lighting.ambient.green,
                info.lighting.ambient.blue,
            ],
            directional_rgb: [
                info.lighting.directional.red,
                info.lighting.directional.green,
                info.lighting.directional.blue,
            ],
            fog_near: info.lighting.fog_near,
            fog_far: info.lighting.fog_far,
            has_water_height: info.has_water_height != 0,
            water_height: info.water_height,
            worldspace,
            location: form_key_from_raw(info.location),
            encounter_zone: form_key_from_raw(info.encounter_zone),
            lighting_template: form_key_from_raw(info.lighting_template),
            image_space: form_key_from_raw(info.image_space),
            water: form_key_from_raw(info.water),
            acoustic_space: form_key_from_raw(info.acoustic_space),
            music_type: form_key_from_raw(info.music_type),
            has_previs_timestamp: info.has_previs_timestamp != 0,
            previs_timestamp: info.previs_timestamp,
            has_precombined_timestamp: info.has_precombined_timestamp != 0,
            precombined_timestamp: info.precombined_timestamp,
            water_current_count: (info.has_water_current_count != 0)
                .then_some(info.water_current_count),
            water_environment_map: opt_cstr(info.water_environment_map),
        }
    }
}

unsafe fn navmesh_to_data(raw: &RadicleNavmesh) -> NavmeshData {
    let vertices = if raw.vertices.is_null() || raw.vertex_count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(raw.vertices, raw.vertex_count)
            .iter()
            .map(|v| NavmeshVertexData {
                x: v.x,
                y: v.y,
                z: v.z,
            })
            .collect()
    };
    let triangles = if raw.triangles.is_null() || raw.triangle_count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(raw.triangles, raw.triangle_count)
            .iter()
            .map(|t| NavmeshTriangleData {
                vertices: t.vertices,
                edges: t.edges,
                clearance: t.clearance,
                traversal: t.traversal,
                flags: t.flags,
            })
            .collect()
    };
    let edges = if raw.edges.is_null() || raw.edge_count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(raw.edges, raw.edge_count)
            .iter()
            .map(|e| NavmeshEdgeLinkData {
                link_type: e.link_type,
                navmesh: form_key_from_raw(e.navmesh),
                triangle: e.triangle,
                edge: e.edge,
            })
            .collect()
    };
    let doors = if raw.doors.is_null() || raw.door_count == 0 {
        Vec::new()
    } else {
        std::slice::from_raw_parts(raw.doors, raw.door_count)
            .iter()
            .map(|d| NavmeshDoorLinkData {
                triangle: d.triangle,
                crc: d.crc,
                door: form_key_from_raw(d.door),
            })
            .collect()
    };
    NavmeshData {
        has_geometry: raw.has_geometry != 0,
        version: raw.version,
        parent_crc: raw.parent.crc,
        parent_world: form_key_from_raw(raw.parent.world),
        parent_cell: form_key_from_raw(raw.parent.cell),
        grid_x: raw.parent.grid_x,
        grid_y: raw.parent.grid_y,
        vertices,
        triangles,
        edges,
        doors,
        precut_count: raw.precut_count,
    }
}

impl RadicleLibrary {
    pub fn supports_cells(&self) -> bool {
        self.inner.cells.is_some()
    }

    pub fn exterior_cell_layout_for(&self, x: i32, y: i32) -> Result<ExteriorCellLayoutData> {
        let fns = self
            .inner
            .cells
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_cell",
            })?;
        let mut raw = RadicleExteriorCellLayout::default();
        let status = unsafe { (fns.exterior_cell_layout_for)(x, y, &mut raw) };
        self.check_status(status)?;
        Ok(ExteriorCellLayoutData {
            cell_x: raw.cell_x,
            cell_y: raw.cell_y,
            block_x: raw.block_x,
            block_y: raw.block_y,
            subblock_x: raw.subblock_x,
            subblock_y: raw.subblock_y,
        })
    }
}

impl EnvHandle {
    pub(crate) fn cell_fns(&self) -> Result<&CellFns> {
        self.lib
            .inner
            .cells
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_cell",
            })
    }

    pub(crate) fn resolve_winner_ptr(&self, plugin: &str, local_id: u32) -> Result<*const RadicleRecord> {
        let fns = self.cell_fns()?;
        let c_plugin = CString::new(plugin)?;
        let key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut rec: *const RadicleRecord = ptr::null();
        let status = unsafe { (fns.env_winner)(self.raw, key, &mut rec) };
        self.lib.check_status(status)?;
        Ok(rec)
    }

    pub(crate) fn read_record_summary(&self, rec: *const RadicleRecord) -> Result<RecordSummary> {
        let fns = self.cell_fns()?;
        let mut info: RadicleRecordInfo = unsafe { std::mem::zeroed() };
        let status = unsafe { (fns.record_get_info)(self.raw, rec, &mut info) };
        self.lib.check_status(status)?;
        Ok(record_info_to_summary(&info))
    }

    pub(crate) unsafe fn take_form_keys(
        &self,
        fns: &CellFns,
        ptr: *mut RadicleFormKey,
        count: usize,
    ) -> Vec<FormKeyData> {
        if ptr.is_null() || count == 0 {
            if !ptr.is_null() {
                (fns.free_form_keys)(ptr);
            }
            return Vec::new();
        }
        let slice = std::slice::from_raw_parts(ptr, count);
        let out = slice
            .iter()
            .filter_map(|&k| form_key_from_raw(k))
            .collect();
        (fns.free_form_keys)(ptr);
        out
    }

    pub fn winners_of(&self, signature: &str) -> Result<Vec<RecordSummary>> {
        let fns = self.cell_fns()?;
        let c_sig = CString::new(signature)?;
        let mut arr: *mut *const RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { (fns.env_winners_of)(self.raw, c_sig.as_ptr(), &mut arr, &mut count) };
        self.lib.check_status(status)?;
        let result = self.summarize_record_array(fns, arr, count);
        if !arr.is_null() {
            unsafe { (fns.free_record_array)(arr) };
        }
        result
    }

    fn summarize_record_array(
        &self,
        fns: &CellFns,
        arr: *mut *const RadicleRecord,
        count: usize,
    ) -> Result<Vec<RecordSummary>> {
        if arr.is_null() || count == 0 {
            return Ok(Vec::new());
        }
        let records = unsafe { std::slice::from_raw_parts(arr, count) };
        let mut out = Vec::with_capacity(count);
        for &rec in records {
            if rec.is_null() {
                continue;
            }
            let mut info: RadicleRecordInfo = unsafe { std::mem::zeroed() };
            let status = unsafe { (fns.record_get_info)(self.raw, rec, &mut info) };
            self.lib.check_status(status)?;
            out.push(record_info_to_summary(&info));
        }
        Ok(out)
    }

    pub fn list_cells_with_info(&self) -> Result<(Vec<(RecordSummary, CellInfoData)>, usize)> {
        let fns = self.cell_fns()?;
        let c_sig = CString::new("CELL")?;
        let mut arr: *mut *const RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { (fns.env_winners_of)(self.raw, c_sig.as_ptr(), &mut arr, &mut count) };
        self.lib.check_status(status)?;
        let result = self.collect_cell_entries(fns, arr, count);
        if !arr.is_null() {
            unsafe { (fns.free_record_array)(arr) };
        }
        Ok(result)
    }

    fn collect_cell_entries(
        &self,
        fns: &CellFns,
        arr: *mut *const RadicleRecord,
        count: usize,
    ) -> (Vec<(RecordSummary, CellInfoData)>, usize) {
        if arr.is_null() || count == 0 {
            return (Vec::new(), 0);
        }
        let records = unsafe { std::slice::from_raw_parts(arr, count) };
        let mut out = Vec::with_capacity(count);
        let mut skipped = 0usize;
        for &rec in records {
            if rec.is_null() {
                skipped += 1;
                continue;
            }
            let Ok(summary) = self.read_record_summary(rec) else {
                skipped += 1;
                continue;
            };
            let mut raw_cell: RadicleCellInfo = unsafe { std::mem::zeroed() };
            let cell_status = unsafe { (fns.cell_get_info)(self.raw, rec, &mut raw_cell) };
            if self.lib.check_status(cell_status).is_err() {
                skipped += 1;
                continue;
            }
            out.push((summary, cell_info_to_data(&raw_cell)));
        }
        (out, skipped)
    }

    pub fn cell_get_info(&self, plugin: &str, local_id: u32) -> Result<(RecordSummary, CellInfoData)> {
        let fns = self.cell_fns()?;
        let rec = self.resolve_winner_ptr(plugin, local_id)?;
        let summary = self.read_record_summary(rec)?;
        let mut raw_cell: RadicleCellInfo = unsafe { std::mem::zeroed() };
        let status = unsafe { (fns.cell_get_info)(self.raw, rec, &mut raw_cell) };
        self.lib.check_status(status)?;
        Ok((summary, cell_info_to_data(&raw_cell)))
    }

    pub fn cell_get_regions(&self, plugin: &str, local_id: u32) -> Result<Vec<FormKeyData>> {
        let fns = self.cell_fns()?;
        let rec = self.resolve_winner_ptr(plugin, local_id)?;
        let mut keys: *mut RadicleFormKey = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { (fns.cell_get_regions)(self.raw, rec, &mut keys, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.take_form_keys(fns, keys, count) })
    }

    pub fn cell_get_previs_references(
        &self,
        plugin: &str,
        local_id: u32,
    ) -> Result<Vec<FormKeyData>> {
        let fns = self.cell_fns()?;
        let rec = self.resolve_winner_ptr(plugin, local_id)?;
        let mut keys: *mut RadicleFormKey = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { (fns.cell_get_previs_references)(self.raw, rec, &mut keys, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.take_form_keys(fns, keys, count) })
    }

    pub fn find_exterior_cell(
        &self,
        world_plugin: &str,
        world_local_id: u32,
        x: i32,
        y: i32,
    ) -> Result<(RecordSummary, CellInfoData, ExteriorCellLayoutData)> {
        let fns = self.cell_fns()?;
        let find_at_grid =
            fns.env_find_cell_at_grid
                .ok_or(RadicleError::UnsupportedCapability {
                    capability: "radicle_env_find_cell_at_grid",
                })?;
        let c_plugin = CString::new(world_plugin)?;
        let world_key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id: world_local_id,
        };
        let mut cell_key = RadicleFormKey::default();
        let status = unsafe { find_at_grid(self.raw, world_key, x, y, &mut cell_key) };
        self.lib.check_status(status)?;
        let mut rec: *const RadicleRecord = ptr::null();
        let win_status = unsafe { (fns.env_winner)(self.raw, cell_key, &mut rec) };
        self.lib.check_status(win_status)?;
        let summary = self.read_record_summary(rec)?;
        let mut raw_cell: RadicleCellInfo = unsafe { std::mem::zeroed() };
        let cell_status = unsafe { (fns.cell_get_info)(self.raw, rec, &mut raw_cell) };
        self.lib.check_status(cell_status)?;
        let layout = self.lib.exterior_cell_layout_for(x, y)?;
        Ok((summary, cell_info_to_data(&raw_cell), layout))
    }

    pub fn decode_navmesh(&self, plugin: &str, local_id: u32) -> Result<NavmeshData> {
        let fns = self.cell_fns()?;
        let rec = self.resolve_winner_ptr(plugin, local_id)?;
        let mut raw: *const RadicleNavmesh = ptr::null();
        let status = unsafe { (fns.navmesh_decode)(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Err(RadicleError::Api {
                status: crate::RadicleStatus::NotFound,
                detail: "Navmesh decode returned null".to_string(),
            });
        }
        let data = unsafe { navmesh_to_data(&*raw) };
        unsafe { (fns.navmesh_free)(raw) };
        Ok(data)
    }

    pub fn cell_navmeshes(&self, plugin: &str, local_id: u32) -> Result<Vec<(RecordSummary, NavmeshData)>> {
        let fns = self.cell_fns()?;
        let cell_nav_fn =
            fns.env_cell_navmeshes
                .ok_or(RadicleError::UnsupportedCapability {
                    capability: "radicle_env_cell_navmeshes",
                })?;
        let c_plugin = CString::new(plugin)?;
        let cell_key = RadicleFormKey {
            plugin: c_plugin.as_ptr(),
            local_id,
        };
        let mut arr: *mut *const RadicleRecord = ptr::null_mut();
        let mut count: usize = 0;
        let status = unsafe { cell_nav_fn(self.raw, cell_key, &mut arr, &mut count) };
        self.lib.check_status(status)?;
        let res = self.decode_navmesh_array(fns, arr, count);
        if !arr.is_null() {
            unsafe { (fns.free_record_array)(arr) };
        }
        res
    }

    /// Whether the navmesh sits in the cell's persistent child group.
    pub fn navmesh_persistent(&self, cell: (&str, u32), navmesh: (&str, u32)) -> Result<bool> {
        type Func = unsafe extern "C" fn(*const crate::raw::RadicleEnv, RadicleFormKey, RadicleFormKey, *mut i32) -> i32;
        let func: Func = self.lib.symbol("radicle_env_navmesh_persistent")?;
        let (cell_plugin, navmesh_plugin) = (CString::new(cell.0)?, CString::new(navmesh.0)?);
        let cell_key = RadicleFormKey { plugin: cell_plugin.as_ptr(), local_id: cell.1 };
        let navmesh_key = RadicleFormKey { plugin: navmesh_plugin.as_ptr(), local_id: navmesh.1 };
        let mut persistent = 0;
        let status = unsafe { func(self.raw, cell_key, navmesh_key, &mut persistent) };
        self.lib.check_status(status)?;
        Ok(persistent != 0)
    }

    fn decode_navmesh_array(
        &self,
        fns: &CellFns,
        arr: *mut *const RadicleRecord,
        count: usize,
    ) -> Result<Vec<(RecordSummary, NavmeshData)>> {
        if arr.is_null() || count == 0 {
            return Ok(Vec::new());
        }
        let records = unsafe { std::slice::from_raw_parts(arr, count) };
        let mut out = Vec::with_capacity(count);
        for &rec in records {
            if rec.is_null() {
                continue;
            }
            let summary = self.read_record_summary(rec)?;
            let mut raw: *const RadicleNavmesh = ptr::null();
            let status = unsafe { (fns.navmesh_decode)(self.raw, rec, &mut raw) };
            self.lib.check_status(status)?;
            if !raw.is_null() {
                let data = unsafe { navmesh_to_data(&*raw) };
                unsafe { (fns.navmesh_free)(raw) };
                out.push((summary, data));
            }
        }
        Ok(out)
    }

    pub fn decode_navi(&self, plugin: &str, local_id: u32) -> Result<Vec<NavmeshInfoEntry>> {
        let fns = self.cell_fns()?;
        let rec = self.resolve_winner_ptr(plugin, local_id)?;
        let mut raw: *const RadicleNavi = ptr::null();
        let status = unsafe { (fns.navi_decode)(self.raw, rec, &mut raw) };
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Ok(Vec::new());
        }
        let entries = unsafe {
            let navi = &*raw;
            if navi.infos.is_null() || navi.info_count == 0 {
                Vec::new()
            } else {
                std::slice::from_raw_parts(navi.infos, navi.info_count)
                    .iter()
                    .map(|info| NavmeshInfoEntry {
                        navmesh: form_key_from_raw(info.navmesh),
                        flags: info.flags,
                        location: NavmeshVertexData {
                            x: info.location.x,
                            y: info.location.y,
                            z: info.location.z,
                        },
                        preferred: info.preferred,
                        edge_count: info.edge_count,
                        preferred_edge_count: info.preferred_edge_count,
                        door_count: info.door_count,
                        has_island: info.has_island != 0,
                        parent_world: form_key_from_raw(info.parent.world),
                        parent_cell: form_key_from_raw(info.parent.cell),
                    })
                    .collect()
            }
        };
        unsafe { (fns.navi_free)(raw) };
        Ok(entries)
    }
}
