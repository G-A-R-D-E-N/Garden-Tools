use std::ffi::{c_char, CStr, CString};

use libloading::Library;

use crate::cell_edit::{unsupported, KeyArena};
use crate::cell_ops::returned_key;
use crate::cell_tools::{raw_heightmap, raw_workshop, CleanupOptions, HeightmapOptions, WorkshopSetup};
use crate::cell_tools_raw::{RadicleCleanupOptions, RadicleHeightmapOptions, RadicleWorkshopSetup};
use crate::cells::FormKeyData;
use crate::cells_raw::RadicleFormKey;
use crate::error::Result;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::{try_load_sym, EnvHandle, PluginHandle};

/// A `Some(None)` link clears the field.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct BatchAction {
    pub replace_base: Option<FormKeyData>,
    pub enable_parent: Option<Option<(FormKeyData, u8)>>,
    pub layer: Option<Option<FormKeyData>>,
    pub persistent: Option<bool>,
}

#[repr(C)]
struct RadicleBatchAction {
    has_replace_base: i32,
    replace_base: RadicleFormKey,
    has_enable_parent: i32,
    enable_parent: RadicleFormKey,
    enable_parent_flags: u8,
    has_layer: i32,
    layer: RadicleFormKey,
    has_persistent: i32,
    persistent: i32,
}

type Env = *const RadicleEnv;
type Patch = *mut RadiclePlugin;
type FnApplyBatch = unsafe extern "C" fn(
    Patch,
    Env,
    *const RadicleFormKey,
    usize,
    *const RadicleBatchAction,
    *mut usize,
    *mut *mut *mut c_char,
    *mut usize,
) -> i32;

type FnApplyCleanup =
    unsafe extern "C" fn(Patch, Env, RadicleFormKey, *const RadicleCleanupOptions, *mut usize) -> i32;

type FnRequestJson = unsafe extern "C" fn(Patch, Env, *const c_char, *mut *mut c_char) -> i32;

type FnAssignMultibound = unsafe extern "C" fn(
    Patch,
    Env,
    i32,
    RadicleFormKey,
    *const RadicleFormKey,
    usize,
    *mut usize,
    *mut *mut c_char,
) -> i32;

type FnApplyWorkshop =
    unsafe extern "C" fn(Patch, Env, *const RadicleWorkshopSetup, *mut *mut c_char) -> i32;

type FnImportHeightmap = unsafe extern "C" fn(
    Patch,
    Env,
    RadicleFormKey,
    *const c_char,
    *const RadicleHeightmapOptions,
    i32,
    *mut *mut c_char,
) -> i32;

type FnSetRegion =
    unsafe extern "C" fn(Patch, Env, RadicleFormKey, *const c_char, *mut i32, *mut *const c_char) -> i32;

type FnCreateRegion =
    unsafe extern "C" fn(Patch, Env, RadicleFormKey, *const c_char, *mut RadicleFormKey) -> i32;

pub(crate) struct CellWriteFns {
    apply_workshop_setup: Option<FnApplyWorkshop>,
    create_collection: Option<FnRequestJson>,
    assign_multibound: Option<FnAssignMultibound>,
    create_authored_reference: Option<FnRequestJson>,
    apply_placed_batch: Option<FnApplyBatch>,
    apply_cell_cleanup: Option<FnApplyCleanup>,
    set_region: Option<FnSetRegion>,
    create_region: Option<FnCreateRegion>,
    import_heightmap: Option<FnImportHeightmap>,
}

impl CellWriteFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                apply_workshop_setup: try_load_sym(library, "radicle_plugin_apply_workshop_setup"),
                create_collection: try_load_sym(library, "radicle_plugin_create_collection"),
                assign_multibound: try_load_sym(library, "radicle_plugin_assign_multibound"),
                create_authored_reference: try_load_sym(library, "radicle_plugin_create_authored_reference"),
                apply_placed_batch: try_load_sym(library, "radicle_plugin_apply_placed_batch"),
                apply_cell_cleanup: try_load_sym(library, "radicle_plugin_apply_cell_cleanup"),
                set_region: try_load_sym(library, "radicle_plugin_set_region"),
                create_region: try_load_sym(library, "radicle_plugin_create_region"),
                import_heightmap: try_load_sym(library, "radicle_plugin_import_world_heightmap"),
            }
        }
    }
}

impl PluginHandle {
    pub fn apply_workshop_setup_json(&mut self, env: &EnvHandle, setup: &WorkshopSetup) -> Result<String> {
        let func = self.lib.inner.cell_writes.apply_workshop_setup;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_apply_workshop_setup"))?;
        let mut arena = KeyArena::default();
        let setup = raw_workshop(&mut arena, setup)?;
        let (raw, env) = (self.raw, env.raw);
        self.lib.owned_text(|out| unsafe { func(raw, env, &setup, out) })
    }

    /// Returns the changed count and a JSON array of skip reasons; `None` clears the link.
    pub fn assign_multibound(
        &mut self,
        env: &EnvHandle,
        multibound: Option<&FormKeyData>,
        references: &[FormKeyData],
    ) -> Result<(usize, String)> {
        let func = self.lib.inner.cell_writes.assign_multibound;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_assign_multibound"))?;
        let mut arena = KeyArena::default();
        let link = arena.link(multibound)?;
        let keys = references.iter().map(|k| arena.key(k)).collect::<Result<Vec<_>>>()?;
        let (raw, env) = (self.raw, env.raw);
        let has_link = i32::from(multibound.is_some());
        let mut changed = 0usize;
        let skipped = self.lib.owned_text(|out| unsafe {
            func(raw, env, has_link, link, keys.as_ptr(), keys.len(), &mut changed, out)
        })?;
        Ok((changed, skipped))
    }

    fn request_json(
        &mut self,
        func: Option<FnRequestJson>,
        symbol: &'static str,
        env: &EnvHandle,
        request: &str,
    ) -> Result<String> {
        let func = func.ok_or_else(|| unsupported(symbol))?;
        let request = CString::new(request)?;
        let (raw, env) = (self.raw, env.raw);
        self.lib.owned_text(|out| unsafe { func(raw, env, request.as_ptr(), out) })
    }

    /// Returns the plugin the region override was copied from, empty when the patch already held it.
    pub fn set_region(&mut self, env: &EnvHandle, region: &FormKeyData, changes: &str) -> Result<String> {
        let func = self.lib.inner.cell_writes.set_region;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_set_region"))?;
        let mut arena = KeyArena::default();
        let region = arena.key(region)?;
        let changes = CString::new(changes)?;
        let mut outcome = 0;
        let mut copied: *const c_char = std::ptr::null();
        self.lib.check_status(unsafe {
            func(self.raw, env.raw, region, changes.as_ptr(), &mut outcome, &mut copied)
        })?;
        if copied.is_null() {
            return Ok(String::new());
        }
        Ok(unsafe { CStr::from_ptr(copied) }.to_string_lossy().into_owned())
    }

    pub fn create_region(&mut self, env: &EnvHandle, worldspace: &FormKeyData, editor_id: &str) -> Result<FormKeyData> {
        let func = self.lib.inner.cell_writes.create_region;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_create_region"))?;
        let mut arena = KeyArena::default();
        let worldspace = arena.key(worldspace)?;
        let editor_id = CString::new(editor_id)?;
        let mut key = RadicleFormKey { plugin: std::ptr::null(), local_id: 0 };
        self.lib.check_status(unsafe { func(self.raw, env.raw, worldspace, editor_id.as_ptr(), &mut key) })?;
        returned_key(key, "create_region")
    }

    /// A dry run (`apply` false) leaves the plugin unchanged.
    pub fn import_world_heightmap_json(
        &mut self,
        env: &EnvHandle,
        world: &FormKeyData,
        path: &str,
        options: &HeightmapOptions,
        apply: bool,
    ) -> Result<String> {
        let func = self.lib.inner.cell_writes.import_heightmap;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_import_world_heightmap"))?;
        let mut arena = KeyArena::default();
        let world = arena.key(world)?;
        let path = CString::new(path)?;
        let options = raw_heightmap(options);
        let (raw, env) = (self.raw, env.raw);
        self.lib.owned_text(|out| unsafe {
            func(raw, env, world, path.as_ptr(), &options, i32::from(apply), out)
        })
    }

    pub fn create_collection_json(&mut self, env: &EnvHandle, request: &str) -> Result<String> {
        let func = self.lib.inner.cell_writes.create_collection;
        self.request_json(func, "radicle_plugin_create_collection", env, request)
    }

    pub fn create_authored_reference_json(&mut self, env: &EnvHandle, request: &str) -> Result<String> {
        let func = self.lib.inner.cell_writes.create_authored_reference;
        self.request_json(func, "radicle_plugin_create_authored_reference", env, request)
    }

    /// Returns the number of references deleted.
    pub fn apply_cell_cleanup(
        &mut self,
        env: &EnvHandle,
        cell: &FormKeyData,
        options: &CleanupOptions,
    ) -> Result<usize> {
        let func = self.lib.inner.cell_writes.apply_cell_cleanup;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_apply_cell_cleanup"))?;
        let mut arena = KeyArena::default();
        let cell = arena.key(cell)?;
        let raw = RadicleCleanupOptions::from(options);
        let mut deleted = 0usize;
        let status = unsafe { func(self.raw, env.raw, cell, &raw, &mut deleted) };
        self.lib.check_status(status)?;
        Ok(deleted)
    }

    /// Returns the changed count and one message per reference left unchanged.
    pub fn apply_placed_batch(
        &mut self,
        env: &EnvHandle,
        references: &[FormKeyData],
        action: &BatchAction,
    ) -> Result<(usize, Vec<String>)> {
        let func = self.lib.inner.cell_writes.apply_placed_batch;
        let func = func.ok_or_else(|| unsupported("radicle_plugin_apply_placed_batch"))?;
        let mut arena = KeyArena::default();
        let keys = references.iter().map(|k| arena.key(k)).collect::<Result<Vec<_>>>()?;
        let parent = action.enable_parent.as_ref().and_then(Option::as_ref);
        let raw = RadicleBatchAction {
            has_replace_base: i32::from(action.replace_base.is_some()),
            replace_base: arena.link(action.replace_base.as_ref())?,
            has_enable_parent: i32::from(action.enable_parent.is_some()),
            enable_parent: arena.link(parent.map(|p| &p.0))?,
            enable_parent_flags: parent.map_or(0, |p| p.1),
            has_layer: i32::from(action.layer.is_some()),
            layer: arena.link(action.layer.as_ref().and_then(Option::as_ref))?,
            has_persistent: i32::from(action.persistent.is_some()),
            persistent: i32::from(action.persistent == Some(true)),
        };
        let (mut changed, mut count) = (0usize, 0usize);
        let mut skipped = std::ptr::null_mut();
        let status = unsafe {
            func(self.raw, env.raw, keys.as_ptr(), keys.len(), &raw, &mut changed, &mut skipped, &mut count)
        };
        self.lib.check_status(status)?;
        Ok((changed, unsafe { self.lib.take_string_array(skipped, count) }))
    }
}
