use std::ffi::{c_char, CStr, CString};
use std::ptr;

use crate::cell_edit_raw::{
    RadicleCellEdit, RadicleCellMoveResult, RadicleDuplicateOptions, RadicleExteriorCellCreation,
    RadicleLinkedReferenceEdit, RadiclePlacedEdit, RadiclePlacedEditResult,
};
use crate::cells::{form_key_from_raw, FormKeyData};
use crate::cells_raw::{RadicleByteColor, RadicleFormKey};
use crate::error::{RadicleError, Result};
use crate::raw::RadicleStatus;
use crate::{EnvHandle, PluginHandle, RadicleLibrary};

pub(crate) const UNSET: i32 = -1;
// Constraint: matches k_exterior_cell_default_flags in Radicle forms/cell.hpp.
const EXTERIOR_CELL_FLAGS: u16 = 0x0002;

type CodeTable = fn(i32) -> Option<&'static str>;

fn placed_edit_code(status: i32) -> Option<&'static str> {
    Some(match status {
        1 => "PlacedReferenceNotFound",
        2 => "PlacedReferenceDeleted",
        3 => "PlacedReferenceTargetCellMissing",
        4 => "PlacedReferenceFieldAbsent",
        _ => return None,
    })
}

fn duplicate_code(status: i32) -> Option<&'static str> {
    Some(match status {
        1 => "PlacedReferenceNotFound",
        2 => "PlacedReferenceDeleted",
        3 => "PlacedReferenceParentCellMissing",
        4 => "PlacedReferenceUnsupported",
        _ => return None,
    })
}

fn delete_code(status: i32) -> Option<&'static str> {
    Some(match status {
        2 => "PlacedReferenceReferenced",
        3 => "PlacedReferenceNotFound",
        4 => "PlacedReferenceDeleted",
        _ => return None,
    })
}

fn persistence_code(status: i32) -> Option<&'static str> {
    Some(match status {
        2 => "PlacedReferenceNotFound",
        3 => "PlacedReferenceDeleted",
        4 => "PlacedReferenceUnsupported",
        5 => "PlacedReferenceTargetCellMissing",
        _ => return None,
    })
}

fn cell_edit_code(status: i32) -> Option<&'static str> {
    Some(match status {
        1 => "CellNotFound",
        2 => "CellDeleted",
        3 => "CellNotACell",
        4 => "CellTargetMissing",
        5 => "CellTargetTypeNotAllowed",
        6 => "CellTargetNotMaster",
        7 => "CellInteriorFlagLocked",
        8 => "CellPropertyInvalid",
        9 => "CellMalformed",
        _ => return None,
    })
}

fn relocate_code(status: i32) -> Option<&'static str> {
    Some(match status {
        2 => "CellNotFound",
        3 => "CellDeleted",
        4 => "CellRelocateNotACell",
        5 => "CellRelocateNotExterior",
        6 => "CellRelocatePersistentCell",
        7 => "CellRelocateInvalidCoordinate",
        8 => "CellRelocateDestinationOccupied",
        9 => "CellRelocateMalformed",
        _ => return None,
    })
}

// Constraint: the move export presets CELL_MISSING, so only NOT_FOUND means there is no such CELL.
fn move_refusal(status: i32, out_status: i32) -> i32 {
    if out_status == 2 && status != RadicleStatus::NotFound as i32 {
        UNSET
    } else {
        out_status
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct CellMoveOutcome {
    pub relocated: bool,
    pub incoming_teleports_updated: usize,
}

impl RadicleLibrary {
    pub(crate) fn finish_edit(&self, status: i32, out_status: i32, table: CodeTable) -> Result<i32> {
        if status == 0 {
            return Ok(out_status);
        }
        let detail = self.last_error_string();
        match table(out_status) {
            Some(code) if out_status != UNSET => Err(RadicleError::Refused { code, detail }),
            _ => self.check_status(status).map(|()| out_status),
        }
    }
}

pub(crate) fn unsupported(capability: &'static str) -> RadicleError {
    RadicleError::UnsupportedCapability { capability }
}

#[derive(Default)]
pub(crate) struct KeyArena(Vec<CString>);

impl KeyArena {
    pub(crate) fn key(&mut self, key: &FormKeyData) -> Result<RadicleFormKey> {
        let name = CString::new(key.plugin.as_str())?;
        let raw = RadicleFormKey {
            plugin: name.as_ptr(),
            local_id: key.local_id,
        };
        self.0.push(name);
        Ok(raw)
    }

    pub(crate) fn link(&mut self, key: Option<&FormKeyData>) -> Result<RadicleFormKey> {
        match key {
            Some(key) => self.key(key),
            None => Ok(RadicleFormKey::default()),
        }
    }

    fn text(&mut self, text: &str) -> Result<*const c_char> {
        let value = CString::new(text)?;
        let raw = value.as_ptr();
        self.0.push(value);
        Ok(raw)
    }
}

#[derive(Debug, Clone)]
pub struct Placement {
    pub cell: FormKeyData,
    pub base: FormKeyData,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
    pub persistent: bool,
    pub initially_disabled: bool,
    pub scale: Option<f32>,
    pub editor_id: Option<String>,
}

#[derive(Debug, Clone, Default)]
pub struct OwnershipEdit {
    pub owner: Option<FormKeyData>,
    pub no_crime: bool,
    pub faction_rank: Option<i32>,
}

#[derive(Debug, Clone, Default)]
pub struct PlacedEdit {
    pub transform: Option<([f32; 3], [f32; 3])>,
    pub scale: Option<Option<f32>>,
    pub editor_id: Option<String>,
    pub record_flags: Option<u32>,
    pub comments: Option<Option<String>>,
    pub location_reference: Option<Option<FormKeyData>>,
    pub ownership: Option<OwnershipEdit>,
    pub enable_parent: Option<(Option<FormKeyData>, u8)>,
    pub linked_references: Option<Vec<(Option<FormKeyData>, FormKeyData)>>,
    pub teleport: Option<(FormKeyData, [f32; 3], [f32; 3])>,
    /// JSON object of the edits `radicle_placed_edit` has no field for; Radicle validates it.
    pub extras: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PlacedEditOutcome {
    pub copied_from: Option<String>,
    pub relocated: bool,
}

#[derive(Debug, Clone, Default)]
pub struct CellLightingInput {
    pub ambient: Option<[u8; 3]>,
    pub directional: Option<[u8; 3]>,
    pub fog_near_color: Option<[u8; 3]>,
    pub fog_near: Option<f32>,
    pub fog_far: Option<f32>,
    pub directional_rotation_xy: Option<i32>,
    pub directional_rotation_z: Option<i32>,
    pub directional_fade: Option<f32>,
    pub fog_clip_distance: Option<f32>,
    pub fog_power: Option<f32>,
}

impl CellLightingInput {
    fn is_empty(&self) -> bool {
        self.ambient.is_none()
            && self.directional.is_none()
            && self.fog_near_color.is_none()
            && self.fog_near.is_none()
            && self.fog_far.is_none()
            && self.directional_rotation_xy.is_none()
            && self.directional_rotation_z.is_none()
            && self.directional_fade.is_none()
            && self.fog_clip_distance.is_none()
            && self.fog_power.is_none()
    }
}

#[derive(Debug, Clone, Default)]
pub struct CellEditInput {
    pub editor_id: Option<String>,
    pub flags: Option<u16>,
    pub lighting: CellLightingInput,
    pub lighting_template: Option<Option<FormKeyData>>,
    pub water_height: Option<f32>,
    pub water: Option<Option<FormKeyData>>,
    pub image_space: Option<Option<FormKeyData>>,
    pub encounter_zone: Option<Option<FormKeyData>>,
    pub location: Option<Option<FormKeyData>>,
    pub acoustic_space: Option<Option<FormKeyData>>,
    pub music_type: Option<Option<FormKeyData>>,
    pub sky_weather_region: Option<Option<FormKeyData>>,
    pub god_rays: Option<Option<FormKeyData>>,
    pub lock_list: Option<Option<FormKeyData>>,
    pub owner: Option<Option<FormKeyData>>,
    pub owner_rank: Option<i32>,
    pub regions: Option<Vec<FormKeyData>>,
}

fn byte_color(rgb: [u8; 3]) -> RadicleByteColor {
    RadicleByteColor {
        red: rgb[0],
        green: rgb[1],
        blue: rgb[2],
    }
}

fn flag<T>(value: &Option<T>) -> i32 {
    i32::from(value.is_some())
}

fn build_placed_edit(
    edit: &PlacedEdit,
    arena: &mut KeyArena,
    links: &mut Vec<RadicleLinkedReferenceEdit>,
) -> Result<RadiclePlacedEdit> {
    let mut raw = RadiclePlacedEdit::default();
    if let Some((position, rotation)) = edit.transform {
        raw.has_transform = 1;
        raw.position = position;
        raw.rotation = rotation;
    }
    if let Some(scale) = edit.scale {
        raw.has_scale = 1;
        raw.has_scale_value = flag(&scale);
        raw.scale = scale.unwrap_or(1.0);
    }
    if let Some(editor_id) = &edit.editor_id {
        raw.has_editor_id = 1;
        raw.editor_id = arena.text(editor_id)?;
    }
    if let Some(flags) = edit.record_flags {
        raw.has_record_flags = 1;
        raw.record_flags = flags;
    }
    if let Some(comments) = &edit.comments {
        raw.has_comments = 1;
        raw.comments = match comments {
            Some(text) => arena.text(text)?,
            None => ptr::null(),
        };
    }
    if let Some(link) = &edit.location_reference {
        raw.has_location_reference = 1;
        raw.location_reference = arena.link(link.as_ref())?;
    }
    if let Some(ownership) = &edit.ownership {
        raw.has_ownership = 1;
        raw.owner = arena.link(ownership.owner.as_ref())?;
        raw.no_crime = i32::from(ownership.no_crime);
        raw.has_faction_rank = flag(&ownership.faction_rank);
        raw.faction_rank = ownership.faction_rank.unwrap_or(0);
    }
    if let Some((parent, flags)) = &edit.enable_parent {
        raw.has_enable_parent = 1;
        raw.enable_parent = arena.link(parent.as_ref())?;
        raw.enable_parent_flags = *flags;
    }
    if let Some(list) = &edit.linked_references {
        raw.has_linked_references = 1;
        for (keyword, reference) in list {
            links.push(RadicleLinkedReferenceEdit {
                keyword: arena.link(keyword.as_ref())?,
                reference: arena.key(reference)?,
            });
        }
        raw.linked_references = links.as_ptr();
        raw.linked_reference_count = links.len();
    }
    if let Some((door, position, rotation)) = &edit.teleport {
        raw.has_teleport = 1;
        raw.teleport_door = arena.key(door)?;
        raw.teleport_position = *position;
        raw.teleport_rotation = *rotation;
    }
    Ok(raw)
}

fn build_cell_edit(
    edit: &CellEditInput,
    arena: &mut KeyArena,
    regions: &mut Vec<RadicleFormKey>,
) -> Result<RadicleCellEdit> {
    let mut raw = RadicleCellEdit::default();
    if let Some(flags) = edit.flags {
        raw.has_flags = 1;
        raw.flags = flags;
    }
    if !edit.lighting.is_empty() {
        let light = &edit.lighting;
        raw.has_lighting = 1;
        if let Some(rgb) = light.ambient {
            raw.lighting.has_ambient = 1;
            raw.lighting.ambient = byte_color(rgb);
        }
        if let Some(rgb) = light.directional {
            raw.lighting.has_directional = 1;
            raw.lighting.directional = byte_color(rgb);
        }
        if let Some(rgb) = light.fog_near_color {
            raw.lighting.has_fog_near_color = 1;
            raw.lighting.fog_near_color = byte_color(rgb);
        }
        if let Some(value) = light.fog_near {
            raw.lighting.has_fog_near = 1;
            raw.lighting.fog_near = value;
        }
        if let Some(value) = light.fog_far {
            raw.lighting.has_fog_far = 1;
            raw.lighting.fog_far = value;
        }
        if let Some(value) = light.directional_rotation_xy {
            raw.lighting.has_directional_rotation_xy = 1;
            raw.lighting.directional_rotation_xy = value;
        }
        if let Some(value) = light.directional_rotation_z {
            raw.lighting.has_directional_rotation_z = 1;
            raw.lighting.directional_rotation_z = value;
        }
        if let Some(value) = light.directional_fade {
            raw.lighting.has_directional_fade = 1;
            raw.lighting.directional_fade = value;
        }
        if let Some(value) = light.fog_clip_distance {
            raw.lighting.has_fog_clip_distance = 1;
            raw.lighting.fog_clip_distance = value;
        }
        if let Some(value) = light.fog_power {
            raw.lighting.has_fog_power = 1;
            raw.lighting.fog_power = value;
        }
    }
    if let Some(value) = edit.water_height {
        raw.has_water_height = 1;
        raw.water_height = value;
    }
    macro_rules! link {
        ($has:ident, $field:ident) => {
            if let Some(link) = &edit.$field {
                raw.$has = 1;
                raw.$field = arena.link(link.as_ref())?;
            }
        };
    }
    link!(has_lighting_template, lighting_template);
    link!(has_water, water);
    link!(has_image_space, image_space);
    link!(has_encounter_zone, encounter_zone);
    link!(has_location, location);
    link!(has_acoustic_space, acoustic_space);
    link!(has_music_type, music_type);
    link!(has_sky_weather_region, sky_weather_region);
    link!(has_god_rays, god_rays);
    link!(has_lock_list, lock_list);
    link!(has_owner, owner);
    if let Some(rank) = edit.owner_rank {
        raw.has_owner_rank = 1;
        raw.owner_rank = rank;
    }
    if let Some(list) = &edit.regions {
        raw.has_regions = 1;
        for region in list {
            regions.push(arena.key(region)?);
        }
        raw.regions = regions.as_ptr();
        raw.region_count = regions.len();
    }
    Ok(raw)
}

impl PluginHandle {
    pub fn edit_placed_reference(
        &mut self,
        env: &EnvHandle,
        reference: &FormKeyData,
        edit: &PlacedEdit,
    ) -> Result<PlacedEditOutcome> {
        let fns = &self.lib.inner.cell_edit;
        let extras = edit.extras.as_deref().map(CString::new).transpose()?;
        let mut arena = KeyArena::default();
        let mut links = Vec::new();
        let raw_edit = build_placed_edit(edit, &mut arena, &mut links)?;
        let key = arena.key(reference)?;
        let mut result = RadiclePlacedEditResult {
            status: UNSET,
            ..Default::default()
        };
        let status = match &extras {
            Some(json) => {
                let f = fns
                    .edit_placed_reference_json
                    .ok_or_else(|| unsupported("radicle_plugin_edit_placed_reference_json"))?;
                unsafe { f(self.raw, env.raw, key, &raw_edit, json.as_ptr(), &mut result) }
            }
            None => {
                let f = fns
                    .edit_placed_reference
                    .ok_or_else(|| unsupported("radicle_plugin_edit_placed_reference"))?;
                unsafe { f(self.raw, env.raw, key, &raw_edit, &mut result) }
            }
        };
        self.lib
            .finish_edit(status, result.status, placed_edit_code)?;
        let copied_from = (!result.copied_from.is_null()).then(|| {
            unsafe { CStr::from_ptr(result.copied_from) }
                .to_string_lossy()
                .into_owned()
        });
        Ok(PlacedEditOutcome {
            copied_from,
            relocated: result.relocated != 0,
        })
    }

    pub fn duplicate_placed_reference(
        &mut self,
        env: &EnvHandle,
        reference: &FormKeyData,
        offset: Option<([f32; 3], [f32; 3])>,
        keep_editor_id: bool,
    ) -> Result<FormKeyData> {
        let f = self
            .lib
            .inner
            .cell_edit
            .duplicate_placed_reference
            .ok_or_else(|| unsupported("radicle_plugin_duplicate_placed_reference"))?;
        let mut arena = KeyArena::default();
        let key = arena.key(reference)?;
        let (offset_position, offset_rotation) = offset.unwrap_or_default();
        let options = RadicleDuplicateOptions {
            offset_position,
            offset_rotation,
            keep_editor_id: i32::from(keep_editor_id),
        };
        let mut out_status = UNSET;
        let mut out_new = RadicleFormKey::default();
        let status = unsafe { f(self.raw, env.raw, key, &options, &mut out_status, &mut out_new) };
        self.lib.finish_edit(status, out_status, duplicate_code)?;
        unsafe { form_key_from_raw(out_new) }.ok_or_else(|| RadicleError::Api {
            status: crate::RadicleStatus::InternalError,
            detail: "duplicate returned no key".to_string(),
        })
    }

    pub fn delete_placed_reference(
        &mut self,
        env: &EnvHandle,
        reference: &FormKeyData,
    ) -> Result<bool> {
        let f = self
            .lib
            .inner
            .cell_edit
            .delete_placed_reference
            .ok_or_else(|| unsupported("radicle_plugin_delete_placed_reference"))?;
        let mut arena = KeyArena::default();
        let key = arena.key(reference)?;
        let mut out_status = UNSET;
        let status = unsafe { f(self.raw, env.raw, key, &mut out_status) };
        Ok(self.lib.finish_edit(status, out_status, delete_code)? == 1)
    }

    pub fn set_placed_persistent(
        &mut self,
        env: &EnvHandle,
        reference: &FormKeyData,
        persistent: bool,
    ) -> Result<bool> {
        let f = self
            .lib
            .inner
            .cell_edit
            .set_placed_persistent
            .ok_or_else(|| unsupported("radicle_plugin_set_placed_persistent"))?;
        let mut arena = KeyArena::default();
        let key = arena.key(reference)?;
        let mut out_status = UNSET;
        let status = unsafe { f(self.raw, env.raw, key, i32::from(persistent), &mut out_status) };
        Ok(self.lib.finish_edit(status, out_status, persistence_code)? == 0)
    }

    pub fn edit_cell(
        &mut self,
        env: &EnvHandle,
        cell: &FormKeyData,
        edit: &CellEditInput,
    ) -> Result<()> {
        let f = self
            .lib
            .inner
            .cell_edit
            .edit_cell
            .ok_or_else(|| unsupported("radicle_plugin_edit_cell"))?;
        // The editor ID has its own export; resolve it before any write.
        let rename = match edit.editor_id.as_deref() {
            None => None,
            Some(name) => Some((
                self.lib
                    .inner
                    .cell_edit
                    .set_cell_editor_id
                    .ok_or_else(|| unsupported("radicle_plugin_set_cell_editor_id"))?,
                CString::new(name)?,
            )),
        };
        let mut arena = KeyArena::default();
        let mut regions = Vec::new();
        let raw_edit = build_cell_edit(edit, &mut arena, &mut regions)?;
        let key = arena.key(cell)?;
        let mut out_status = UNSET;
        let status = unsafe { f(self.raw, env.raw, key, &raw_edit, &mut out_status) };
        self.lib.finish_edit(status, out_status, cell_edit_code)?;
        if let Some((set_editor_id, name)) = rename {
            let mut out_status = UNSET;
            let status = unsafe { set_editor_id(self.raw, env.raw, key, name.as_ptr(), &mut out_status) };
            self.lib.finish_edit(status, out_status, cell_edit_code)?;
        }
        Ok(())
    }

    /// Moves an exterior CELL with its placed references and navmeshes, and the teleports into it.
    pub fn move_cell_to_grid(&mut self, env: &EnvHandle, cell: &FormKeyData, x: i32, y: i32) -> Result<CellMoveOutcome> {
        let f = self
            .lib
            .inner
            .cell_edit
            .move_cell_to_grid
            .ok_or_else(|| unsupported("radicle_plugin_move_cell_to_grid"))?;
        let mut arena = KeyArena::default();
        let key = arena.key(cell)?;
        let mut out = RadicleCellMoveResult {
            status: UNSET,
            relocated: 0,
            incoming_teleports_updated: 0,
            navmesh_links_updated: 0,
        };
        let status = unsafe { f(self.raw, env.raw, key, x, y, &mut out) };
        self.lib.finish_edit(status, move_refusal(status, out.status), relocate_code)?;
        Ok(CellMoveOutcome {
            relocated: out.relocated != 0,
            incoming_teleports_updated: out.incoming_teleports_updated,
        })
    }

    pub fn create_interior_cell(&mut self, editor_id: &str) -> Result<FormKeyData> {
        let f = self
            .lib
            .inner
            .cell_edit
            .create_interior_cell
            .ok_or_else(|| unsupported("radicle_plugin_create_interior_cell"))?;
        let name = CString::new(editor_id)?;
        let mut out = RadicleFormKey::default();
        let status = unsafe { f(self.raw, name.as_ptr(), &mut out) };
        self.lib.check_status(status)?;
        unsafe { form_key_from_raw(out) }.ok_or_else(|| RadicleError::Api {
            status: crate::RadicleStatus::InternalError,
            detail: "create_interior_cell returned no key".to_string(),
        })
    }

    pub fn create_exterior_cell(
        &mut self,
        worldspace: &FormKeyData,
        x: i32,
        y: i32,
        editor_id: &str,
    ) -> Result<FormKeyData> {
        let f = self
            .lib
            .inner
            .cell_edit
            .create_exterior_cell
            .ok_or_else(|| unsupported("radicle_plugin_create_exterior_cell"))?;
        let mut arena = KeyArena::default();
        let name = CString::new(editor_id)?;
        let creation = RadicleExteriorCellCreation {
            worldspace: arena.key(worldspace)?,
            x,
            y,
            editor_id: if editor_id.is_empty() { ptr::null() } else { name.as_ptr() },
            flags: EXTERIOR_CELL_FLAGS,
        };
        let mut out = RadicleFormKey::default();
        let status = unsafe { f(self.raw, &creation, &mut out) };
        self.lib.check_status(status)?;
        unsafe { form_key_from_raw(out) }.ok_or_else(|| RadicleError::Api {
            status: crate::RadicleStatus::InternalError,
            detail: "create_exterior_cell returned no key".to_string(),
        })
    }

    /// NPC_ bases become ACHR, other base objects REFR; a CELL owned by a master is copied into the patch.
    pub fn place_reference(&mut self, env: &EnvHandle, placement: &Placement) -> Result<FormKeyData> {
        let f = self
            .lib
            .inner
            .cell_edit
            .place_reference
            .ok_or_else(|| unsupported("radicle_plugin_place_reference"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(&placement.cell)?;
        let base_key = arena.key(&placement.base)?;
        let editor_id = match placement.editor_id.as_deref() {
            Some(text) => arena.text(text)?,
            None => ptr::null(),
        };
        let mut out = RadicleFormKey::default();
        let status = unsafe {
            f(
                self.raw,
                env.raw,
                cell_key,
                base_key,
                placement.position.as_ptr(),
                placement.rotation.as_ptr(),
                i32::from(placement.persistent),
                i32::from(placement.initially_disabled),
                i32::from(placement.scale.is_some()),
                placement.scale.unwrap_or(1.0),
                editor_id,
                &mut out,
            )
        };
        self.lib.check_status(status)?;
        unsafe { form_key_from_raw(out) }.ok_or_else(|| RadicleError::Api {
            status: crate::RadicleStatus::InternalError,
            detail: "place_reference returned no key".to_string(),
        })
    }

    pub fn record_scalar_text(&self, key: &FormKeyData, path: &str) -> Result<Option<String>> {
        let f = self
            .lib
            .inner
            .cell_edit
            .record_scalar_text
            .ok_or_else(|| unsupported("radicle_plugin_record_scalar_text"))?;
        let free = self
            .lib
            .inner
            .cell_edit
            .free_text
            .ok_or_else(|| unsupported("radicle_free_text"))?;
        let mut arena = KeyArena::default();
        let raw_key = arena.key(key)?;
        let c_path = CString::new(path)?;
        let mut out: *mut c_char = ptr::null_mut();
        let status = unsafe { f(self.raw, raw_key, c_path.as_ptr(), 0, &mut out) };
        if crate::RadicleStatus::from_raw(status) == crate::RadicleStatus::NotFound {
            if !out.is_null() {
                unsafe { free(out) };
            }
            return Ok(None);
        }
        if status != 0 {
            if !out.is_null() {
                unsafe { free(out) };
            }
            self.lib.check_status(status)?;
        }
        if out.is_null() {
            return Ok(None);
        }
        let text = unsafe { CStr::from_ptr(out) }.to_string_lossy().into_owned();
        unsafe { free(out) };
        Ok(Some(text))
    }

    pub fn cell_grid(&self, cell: &FormKeyData) -> Result<Option<(i32, i32)>> {
        let Some(gx) = self.record_scalar_text(cell, "CELL\\GridX")? else {
            return Ok(None);
        };
        let Some(gy) = self.record_scalar_text(cell, "CELL\\GridY")? else {
            return Ok(None);
        };
        match (gx.trim().parse::<i32>(), gy.trim().parse::<i32>()) {
            (Ok(x), Ok(y)) => Ok(Some((x, y))),
            _ => Ok(None),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn refusal_tables_map_status_codes_to_classic_names() {
        assert_eq!(placed_edit_code(2), Some("PlacedReferenceDeleted"));
        assert_eq!(placed_edit_code(0), None);
        assert_eq!(delete_code(2), Some("PlacedReferenceReferenced"));
        assert_eq!(delete_code(1), None);
        assert_eq!(cell_edit_code(7), Some("CellInteriorFlagLocked"));
        assert_eq!(relocate_code(8), Some("CellRelocateDestinationOccupied"));
        assert_eq!(relocate_code(1), None);
    }

    // Regression: a move that failed for another reason was reported as CellNotFound.
    #[test]
    fn only_a_not_found_move_reports_a_missing_cell() {
        assert_eq!(move_refusal(RadicleStatus::NotFound as i32, 2), 2);
        assert_eq!(move_refusal(RadicleStatus::InvalidArgument as i32, 2), UNSET);
        assert_eq!(move_refusal(RadicleStatus::InvalidArgument as i32, 8), 8);
    }

    #[test]
    fn placed_edit_sets_only_requested_fields() {
        let mut arena = KeyArena::default();
        let mut links = Vec::new();
        let edit = PlacedEdit {
            scale: Some(None),
            editor_id: Some("Tmp".to_string()),
            linked_references: Some(vec![(
                None,
                FormKeyData {
                    plugin: "A.esp".to_string(),
                    local_id: 7,
                },
            )]),
            ..Default::default()
        };
        let raw = build_placed_edit(&edit, &mut arena, &mut links).unwrap();
        assert_eq!(raw.has_transform, 0);
        assert_eq!((raw.has_scale, raw.has_scale_value), (1, 0));
        assert_eq!(raw.has_editor_id, 1);
        assert_eq!(raw.linked_reference_count, 1);
        assert!(links[0].keyword.plugin.is_null());
        assert!(!links[0].reference.plugin.is_null());
    }

    #[test]
    fn cell_edit_sets_lighting_flag_only_when_a_field_is_present() {
        let mut arena = KeyArena::default();
        let mut regions = Vec::new();
        let none = build_cell_edit(&CellEditInput::default(), &mut arena, &mut regions).unwrap();
        assert_eq!(none.has_lighting, 0);
        let edit = CellEditInput {
            lighting: CellLightingInput {
                fog_far: Some(500.0),
                ..Default::default()
            },
            water: Some(None),
            ..Default::default()
        };
        let raw = build_cell_edit(&edit, &mut arena, &mut regions).unwrap();
        assert_eq!((raw.has_lighting, raw.lighting.has_fog_far), (1, 1));
        assert_eq!(raw.has_water, 1);
        assert!(raw.water.plugin.is_null());
    }
}
