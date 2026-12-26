use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{key_list, key_of, key_string, list_ptr, opt_key_of, write_call};
use crate::PluginHandle;

#[repr(C)]
struct RawSceneSpec {
    editor_id: *const c_char,
    flags: u32,
    index: u32,
}

pub const SCENE_PART_PHASE: i32 = 0;
pub const SCENE_PART_ACTOR: i32 = 1;
pub const SCENE_PART_ACTION: i32 = 2;

impl PluginHandle {
    pub fn scene_group_count(&self, key: FormKeyRef<'_>, part: i32) -> Result<usize> {
        let f: unsafe extern "C" fn(*const crate::raw::RadiclePlugin, RadicleFormKey, i32, *mut usize) -> i32 =
            self.lib.symbol("radicle_plugin_scene_group_count")?;
        let k = key_of(key)?;
        let mut count = 0usize;
        let status = unsafe { f(self.raw, k.key, part, &mut count) };
        self.lib.check_status(status)?;
        Ok(count)
    }

    pub fn create_scene(&mut self, quest: FormKeyRef<'_>, editor_id: &str, flags: u32, index: u32) -> Result<String> {
        let (q, id) = (key_of(quest)?, CString::new(editor_id)?);
        let raw = RawSceneSpec {
            editor_id: id.as_ptr(),
            flags,
            index,
        };
        let mut out = RadicleFormKey::default();
        write_call!(self, "radicle_plugin_create_scene", (RadicleFormKey, *const RawSceneSpec, *mut RadicleFormKey), q.key, &raw, &mut out)?;
        unsafe { key_string(out) }
    }

    pub fn put_scene_scalar(&mut self, key: FormKeyRef<'_>, path: &str, group_index: usize, value: &str) -> Result<()> {
        let (k, p, v) = (key_of(key)?, CString::new(path)?, CString::new(value)?);
        write_call!(self, "radicle_plugin_put_scene_scalar", (RadicleFormKey, *const c_char, usize, *const c_char), k.key, p.as_ptr(), group_index, v.as_ptr())
    }

    pub fn put_scene_formlink(&mut self, key: FormKeyRef<'_>, path: &str, group_index: usize, target: Option<FormKeyRef<'_>>) -> Result<()> {
        let (k, p) = (key_of(key)?, CString::new(path)?);
        let (_buf, raw) = opt_key_of(target)?;
        let target_ptr = if target.is_some() { &raw as *const RadicleFormKey } else { ptr::null() };
        write_call!(self, "radicle_plugin_put_scene_formlink", (RadicleFormKey, *const c_char, usize, *const RadicleFormKey), k.key, p.as_ptr(), group_index, target_ptr)
    }

    pub fn insert_scene_phase(&mut self, key: FormKeyRef<'_>, index: usize, name: &str) -> Result<()> {
        let (k, n) = (key_of(key)?, CString::new(name)?);
        write_call!(self, "radicle_plugin_insert_scene_phase", (RadicleFormKey, usize, *const c_char), k.key, index, n.as_ptr())
    }

    pub fn remove_scene_phase(&mut self, key: FormKeyRef<'_>, index: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_scene_phase", (RadicleFormKey, usize), k.key, index)
    }

    pub fn move_scene_phase(&mut self, key: FormKeyRef<'_>, from: usize, to: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_move_scene_phase", (RadicleFormKey, usize, usize), k.key, from, to)
    }

    pub fn move_scene_action(&mut self, key: FormKeyRef<'_>, from: usize, to: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_move_scene_action", (RadicleFormKey, usize, usize), k.key, from, to)
    }

    pub fn set_scene_phase_name(&mut self, key: FormKeyRef<'_>, index: usize, name: &str) -> Result<()> {
        let (k, n) = (key_of(key)?, CString::new(name)?);
        write_call!(self, "radicle_plugin_set_scene_phase_name", (RadicleFormKey, usize, *const c_char), k.key, index, n.as_ptr())
    }

    pub fn insert_scene_actor(&mut self, key: FormKeyRef<'_>, index: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_insert_scene_actor", (RadicleFormKey, usize), k.key, index)
    }

    pub fn remove_scene_actor(&mut self, key: FormKeyRef<'_>, index: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_scene_actor", (RadicleFormKey, usize), k.key, index)
    }

    pub fn insert_scene_action(&mut self, key: FormKeyRef<'_>, index: usize, action_type: u16) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_insert_scene_action", (RadicleFormKey, usize, u16), k.key, index, action_type)
    }

    pub fn remove_scene_action(&mut self, key: FormKeyRef<'_>, index: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_scene_action", (RadicleFormKey, usize), k.key, index)
    }

    pub fn set_scene_action_name(&mut self, key: FormKeyRef<'_>, index: usize, name: &str) -> Result<()> {
        let (k, n) = (key_of(key)?, CString::new(name)?);
        write_call!(self, "radicle_plugin_set_scene_action_name", (RadicleFormKey, usize, *const c_char), k.key, index, n.as_ptr())
    }

    pub fn set_scene_action_packages(&mut self, key: FormKeyRef<'_>, action: usize, packages: &[FormKeyRef<'_>]) -> Result<()> {
        let k = key_of(key)?;
        let (_bufs, raws) = key_list(packages)?;
        write_call!(self, "radicle_plugin_set_scene_action_packages", (RadicleFormKey, usize, *const RadicleFormKey, usize), k.key, action, list_ptr(&raws), raws.len())
    }

    pub fn set_scene_action_camera(&mut self, key: FormKeyRef<'_>, action: usize, fov: f32, rate: f32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_set_scene_action_camera", (RadicleFormKey, usize, u8, f32, f32), k.key, action, 1, fov, rate)
    }

    pub fn set_scene_action_headtracking(&mut self, key: FormKeyRef<'_>, index: usize, aliases: &[i32]) -> Result<()> {
        let k = key_of(key)?;
        let ptr = if aliases.is_empty() { ptr::null() } else { aliases.as_ptr() };
        write_call!(self, "radicle_plugin_set_scene_action_headtracking", (RadicleFormKey, usize, *const i32, usize), k.key, index, ptr, aliases.len())
    }
}
