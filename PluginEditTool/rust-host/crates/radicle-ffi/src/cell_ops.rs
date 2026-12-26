use std::ffi::CString;
use std::ptr;

use crate::cell_edit::{unsupported, KeyArena};
use crate::cell_edit_raw::{RadicleCellDuplicateResult, RadiclePasteItem};
use crate::cells::{form_key_from_raw, FormKeyData};
use crate::cells_raw::RadicleFormKey;
use crate::error::{RadicleError, Result};
use crate::hkx::AssetStack;
use crate::{EnvHandle, PluginHandle};

#[derive(Debug, Clone)]
pub struct DuplicatedCell {
    pub cell: FormKeyData,
    pub references: usize,
    pub navmeshes_skipped: usize,
}

#[derive(Debug, Clone)]
pub struct PasteItem {
    pub reference: FormKeyData,
    pub position: [f32; 3],
    pub rotation: [f32; 3],
}

pub(crate) fn returned_key(raw: RadicleFormKey, what: &'static str) -> Result<FormKeyData> {
    unsafe { form_key_from_raw(raw) }.ok_or_else(|| RadicleError::Api {
        status: crate::RadicleStatus::InternalError,
        detail: format!("{what} returned no key"),
    })
}

impl PluginHandle {
    /// Pastes every item into the CELL or none; returns one new key per item in item order.
    pub fn paste_placed_references(
        &mut self,
        env: &EnvHandle,
        cell: &FormKeyData,
        items: &[PasteItem],
    ) -> Result<Vec<FormKeyData>> {
        let fns = &self.lib.inner.cell_edit;
        let f = fns
            .paste_placed_references
            .ok_or_else(|| unsupported("radicle_plugin_paste_placed_references"))?;
        let free = fns.free_form_keys.ok_or_else(|| unsupported("radicle_free_form_keys"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let raw = items
            .iter()
            .map(|item| -> Result<RadiclePasteItem> {
                Ok(RadiclePasteItem {
                    reference: arena.key(&item.reference)?,
                    position: item.position,
                    rotation: item.rotation,
                })
            })
            .collect::<Result<Vec<_>>>()?;
        let mut status_code = 0i32;
        let mut failed = 0usize;
        let mut keys: *mut RadicleFormKey = ptr::null_mut();
        let status = unsafe {
            f(self.raw, env.raw, cell_key, raw.as_ptr(), raw.len(), &mut status_code, &mut failed, &mut keys)
        };
        self.lib.check_status(status)?;
        if keys.is_null() {
            return Err(RadicleError::Api {
                status: crate::RadicleStatus::InternalError,
                detail: "paste_placed_references returned no keys".to_string(),
            });
        }
        let pasted = unsafe { std::slice::from_raw_parts(keys, raw.len()) }
            .iter()
            .map(|key| returned_key(*key, "paste_placed_references"))
            .collect();
        unsafe { free(keys) };
        pasted
    }

    /// A copy of this plugin as a one-plugin environment, unsaved edits included.
    pub fn as_env(&self) -> Result<EnvHandle> {
        let f = self
            .lib
            .inner
            .cell_edit
            .env_from_plugin
            .ok_or_else(|| unsupported("radicle_env_from_plugin"))?;
        let mut raw = ptr::null_mut();
        self.lib.check_status(unsafe { f(self.raw, &mut raw) })?;
        Ok(EnvHandle {
            lib: self.lib.clone(),
            raw,
            instance: crate::handles::next_env_instance(),
        })
    }

    /// Runs one navmesh write and returns Radicle's JSON result; a refusal leaves the plugin unchanged.
    pub fn edit_navmesh(
        &mut self,
        env: &EnvHandle,
        assets: Option<&AssetStack>,
        op: &str,
        cell: Option<&FormKeyData>,
        navmesh: Option<&FormKeyData>,
        params_json: &str,
    ) -> Result<String> {
        let f = self
            .lib
            .inner
            .cell_edit
            .edit_navmesh
            .ok_or_else(|| unsupported("radicle_plugin_edit_navmesh"))?;
        let mut arena = KeyArena::default();
        let cell = cell.map(|key| arena.key(key)).transpose()?.unwrap_or_default();
        let navmesh = navmesh.map(|key| arena.key(key)).transpose()?.unwrap_or_default();
        let (op, params) = (CString::new(op)?, CString::new(params_json)?);
        let assets = assets.map_or(ptr::null(), AssetStack::as_ptr);
        let (mut strings, mut count) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            f(self.raw, env.raw, assets, op.as_ptr(), cell, navmesh, params.as_ptr(), &mut strings, &mut count)
        };
        self.lib.check_status(status)?;
        let out = unsafe { self.lib.take_string_array(strings, count) };
        out.into_iter().next().ok_or_else(|| RadicleError::Api {
            status: crate::RadicleStatus::InternalError,
            detail: "edit_navmesh returned no result".to_string(),
        })
    }

    /// Deletes a CELL this plugin created; returns how many references and navmeshes went with it.
    pub fn delete_cell(&mut self, env: &EnvHandle, cell: &FormKeyData) -> Result<(usize, usize)> {
        let f = self
            .lib
            .inner
            .cell_edit
            .delete_cell
            .ok_or_else(|| unsupported("radicle_plugin_delete_cell"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let (mut references, mut navmeshes) = (0usize, 0usize);
        let status = unsafe { f(self.raw, env.raw, cell_key, &mut references, &mut navmeshes) };
        self.lib.check_status(status)?;
        Ok((references, navmeshes))
    }

    /// Copies an interior CELL and its references under new keys; navmeshes are not copied.
    pub fn duplicate_interior_cell(
        &mut self,
        env: &EnvHandle,
        cell: &FormKeyData,
        editor_id: &str,
    ) -> Result<DuplicatedCell> {
        let f = self
            .lib
            .inner
            .cell_edit
            .duplicate_interior_cell
            .ok_or_else(|| unsupported("radicle_plugin_duplicate_interior_cell"))?;
        let mut arena = KeyArena::default();
        let cell_key = arena.key(cell)?;
        let editor_id = CString::new(editor_id)?;
        let mut out = RadicleCellDuplicateResult::default();
        let status = unsafe { f(self.raw, env.raw, cell_key, editor_id.as_ptr(), &mut out) };
        self.lib.check_status(status)?;
        Ok(DuplicatedCell {
            cell: returned_key(out.cell, "duplicate_interior_cell")?,
            references: out.references,
            navmeshes_skipped: out.navmeshes_skipped,
        })
    }

    /// Returns the new WRLD and its persistent CELL.
    pub fn create_worldspace(&mut self, editor_id: &str) -> Result<(FormKeyData, FormKeyData)> {
        let f = self
            .lib
            .inner
            .cell_edit
            .create_worldspace
            .ok_or_else(|| unsupported("radicle_plugin_create_worldspace"))?;
        let editor_id = CString::new(editor_id)?;
        let mut worldspace = RadicleFormKey::default();
        let mut persistent = RadicleFormKey::default();
        let status = unsafe { f(self.raw, editor_id.as_ptr(), &mut worldspace, &mut persistent) };
        self.lib.check_status(status)?;
        Ok((
            returned_key(worldspace, "create_worldspace")?,
            returned_key(persistent, "create_worldspace")?,
        ))
    }
}
