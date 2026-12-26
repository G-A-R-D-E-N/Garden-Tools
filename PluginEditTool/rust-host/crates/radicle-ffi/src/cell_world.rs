use std::ffi::{c_char, CStr, CString};
use std::ptr;

use crate::cell_edit::{unsupported, KeyArena, UNSET};
use crate::cells::FormKeyData;
use crate::cells_raw::RadicleFormKey;
use crate::error::Result;
use crate::{EnvHandle, PluginHandle, RadicleLibrary};

fn world_code(status: i32) -> Option<&'static str> {
    Some(match status {
        1 => "WorldNotFound",
        2 => "WorldDeleted",
        3 => "WorldNotAWorld",
        4 => "WorldTargetMissing",
        5 => "WorldTargetTypeNotAllowed",
        6 => "WorldTargetNotMaster",
        7 => "WorldPropertyInvalid",
        8 => "WorldMalformed",
        _ => return None,
    })
}

impl RadicleLibrary {
    fn blueprint_report(
        &self,
        path: &str,
        cell: Option<&FormKeyData>,
        call: impl FnOnce(*const c_char, i32, RadicleFormKey, *mut *mut c_char) -> i32,
    ) -> Result<String> {
        let free = self.inner.cell_edit.free_text.ok_or_else(|| unsupported("radicle_free_text"))?;
        let mut arena = KeyArena::default();
        let key = cell.map(|cell| arena.key(cell)).transpose()?.unwrap_or_default();
        let path = CString::new(path)?;
        let mut out: *mut c_char = ptr::null_mut();
        self.check_status(call(path.as_ptr(), i32::from(cell.is_some()), key, &mut out))?;
        let report = unsafe { CStr::from_ptr(out) }.to_string_lossy().into_owned();
        unsafe { free(out) };
        Ok(report)
    }
}

impl EnvHandle {
    /// Without a cell the blueprint's own header cell is used.
    pub fn plan_settlement_blueprint(&self, path: &str, cell: Option<&FormKeyData>) -> Result<String> {
        let f = self
            .lib
            .inner
            .cell_edit
            .plan_settlement_blueprint
            .ok_or_else(|| unsupported("radicle_env_plan_settlement_blueprint"))?;
        self.lib
            .blueprint_report(path, cell, |path, has_cell, key, out| unsafe { f(self.raw, path, has_cell, key, out) })
    }
}

impl PluginHandle {
    /// The owners of the placed bases must already be masters; a refusal leaves this plugin unchanged.
    pub fn apply_settlement_blueprint(
        &mut self,
        env: &EnvHandle,
        path: &str,
        cell: Option<&FormKeyData>,
    ) -> Result<String> {
        let f = self
            .lib
            .inner
            .cell_edit
            .apply_settlement_blueprint
            .ok_or_else(|| unsupported("radicle_plugin_apply_settlement_blueprint"))?;
        let raw = self.raw;
        self.lib.blueprint_report(path, cell, |path, has_cell, key, out| unsafe {
            f(raw, env.raw, path, has_cell, key, out)
        })
    }

    /// Returns the plugin the WRLD was copied from, or `None` when this plugin already held it.
    pub fn set_world_properties(
        &mut self,
        env: &EnvHandle,
        world: &FormKeyData,
        changes_json: &str,
    ) -> Result<Option<String>> {
        let f = self
            .lib
            .inner
            .cell_edit
            .set_world_properties
            .ok_or_else(|| unsupported("radicle_plugin_set_world_properties"))?;
        let mut arena = KeyArena::default();
        let key = arena.key(world)?;
        let changes = CString::new(changes_json)?;
        let mut out_status = UNSET;
        let mut copied: *const c_char = ptr::null();
        let status = unsafe { f(self.raw, env.raw, key, changes.as_ptr(), &mut out_status, &mut copied) };
        self.lib.finish_edit(status, out_status, world_code)?;
        Ok((!copied.is_null()).then(|| unsafe { CStr::from_ptr(copied) }.to_string_lossy().into_owned()))
    }
}
