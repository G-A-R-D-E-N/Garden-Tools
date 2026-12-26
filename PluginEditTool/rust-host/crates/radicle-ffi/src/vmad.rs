use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::raw::RadiclePlugin;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{key_of, text_of, write_call};
use crate::{PluginHandle, RadicleLibrary};

#[derive(Debug, Clone, PartialEq)]
pub struct VmadProperty {
    pub name: String,
    pub property_type: u8,
    pub flags: u8,
    pub value_kind: &'static str,
    pub object_form_id: u32,
    pub alias: i16,
    pub text: Option<String>,
    pub integer: i32,
    pub real: f32,
    pub boolean: bool,
    pub declared_element_count: u32,
    pub element_total: usize,
}

#[derive(Debug, Clone, PartialEq)]
pub struct VmadScript {
    pub name: String,
    pub flags: u8,
    pub trailing_bytes: usize,
    pub unsupported: bool,
    pub properties: Vec<VmadProperty>,
}

#[repr(C)]
struct RawVmadScript {
    name: *const c_char,
    flags: u8,
    property_count: usize,
    trailing_bytes: usize,
    unsupported: i32,
}

#[repr(C)]
struct RawVmadProperty {
    name: *const c_char,
    property_type: u8,
    flags: u8,
    value_kind: i32,
    object_form_id: u32,
    alias: i16,
    text: *const c_char,
    integer: i32,
    real: f32,
    boolean: i32,
    declared_element_count: u32,
    element_kind: i32,
    element_total: usize,
}

fn value_kind_name(kind: i32) -> &'static str {
    match kind {
        1 => "object",
        2 => "alias",
        3 => "text",
        4 => "int",
        5 => "real",
        6 => "bool",
        7 => "structMember",
        _ => "none",
    }
}

struct VmadHandle<'a> {
    lib: &'a RadicleLibrary,
    raw: *mut u8,
}

impl Drop for VmadHandle<'_> {
    fn drop(&mut self) {
        if let Ok(f) = self
            .lib
            .symbol::<unsafe extern "C" fn(*mut u8)>("radicle_vmad_scripts_destroy")
        {
            unsafe { f(self.raw) };
        }
    }
}

impl PluginHandle {
    pub fn set_vmad_object(
        &mut self,
        key: FormKeyRef<'_>,
        script: usize,
        property: usize,
        element: usize,
        target: FormKeyRef<'_>,
        alias: i16,
    ) -> Result<()> {
        let (k, t) = (key_of(key)?, key_of(target)?);
        write_call!(self, "radicle_plugin_set_vmad_object", (RadicleFormKey, usize, usize, usize, RadicleFormKey, i16), k.key, script, property, element, t.key, alias)
    }

    pub fn set_vmad_string(&mut self, key: FormKeyRef<'_>, script: usize, property: usize, element: usize, value: &str) -> Result<()> {
        let (k, v) = (key_of(key)?, CString::new(value)?);
        write_call!(self, "radicle_plugin_set_vmad_string", (RadicleFormKey, usize, usize, usize, *const c_char), k.key, script, property, element, v.as_ptr())
    }

    pub fn set_vmad_int(&mut self, key: FormKeyRef<'_>, script: usize, property: usize, element: usize, value: i32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_set_vmad_int", (RadicleFormKey, usize, usize, usize, i32), k.key, script, property, element, value)
    }

    pub fn set_vmad_float(&mut self, key: FormKeyRef<'_>, script: usize, property: usize, element: usize, value: f32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_set_vmad_float", (RadicleFormKey, usize, usize, usize, f32), k.key, script, property, element, value)
    }

    pub fn set_vmad_bool(&mut self, key: FormKeyRef<'_>, script: usize, property: usize, element: usize, value: bool) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_set_vmad_bool", (RadicleFormKey, usize, usize, usize, i32), k.key, script, property, element, i32::from(value))
    }

    pub fn add_vmad(&mut self, key: FormKeyRef<'_>) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_add_vmad", (RadicleFormKey), k.key)
    }

    pub fn add_vmad_script(&mut self, key: FormKeyRef<'_>, index: usize, name: &str, flags: u8) -> Result<usize> {
        let (k, n) = (key_of(key)?, CString::new(name)?);
        let mut out = 0usize;
        write_call!(self, "radicle_plugin_add_vmad_script", (RadicleFormKey, usize, *const c_char, u8, *mut usize), k.key, index, n.as_ptr(), flags, &mut out)?;
        Ok(out)
    }

    pub fn remove_vmad_script(&mut self, key: FormKeyRef<'_>, script: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_vmad_script", (RadicleFormKey, usize), k.key, script)
    }

    pub fn add_vmad_property(&mut self, key: FormKeyRef<'_>, script: usize, index: usize, name: &str, property_type: u8, flags: u8) -> Result<usize> {
        let (k, n) = (key_of(key)?, CString::new(name)?);
        let mut out = 0usize;
        write_call!(self, "radicle_plugin_add_vmad_property", (RadicleFormKey, usize, usize, *const c_char, u8, u8, *mut usize), k.key, script, index, n.as_ptr(), property_type, flags, &mut out)?;
        Ok(out)
    }

    pub fn remove_vmad_property(&mut self, key: FormKeyRef<'_>, script: usize, property: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_vmad_property", (RadicleFormKey, usize, usize), k.key, script, property)
    }

    pub fn add_vmad_fragment(&mut self, key: FormKeyRef<'_>, fragment_key: u32, script: &str, function: &str) -> Result<()> {
        let (k, s, f) = (key_of(key)?, CString::new(script)?, CString::new(function)?);
        write_call!(self, "radicle_plugin_add_vmad_fragment", (RadicleFormKey, u32, *const c_char, *const c_char), k.key, fragment_key, s.as_ptr(), f.as_ptr())
    }

    pub fn set_vmad_fragment(&mut self, key: FormKeyRef<'_>, fragment_key: u32, script: &str, function: &str) -> Result<()> {
        let (k, s, f) = (key_of(key)?, CString::new(script)?, CString::new(function)?);
        write_call!(self, "radicle_plugin_set_vmad_fragment", (RadicleFormKey, u32, *const c_char, *const c_char), k.key, fragment_key, s.as_ptr(), f.as_ptr())
    }

    pub fn remove_vmad_fragment(&mut self, key: FormKeyRef<'_>, fragment_key: u32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_vmad_fragment", (RadicleFormKey, u32), k.key, fragment_key)
    }

    pub fn bootstrap_vmad_fragment(&mut self, key: FormKeyRef<'_>, script: &str) -> Result<()> {
        let (k, s) = (key_of(key)?, CString::new(script)?);
        write_call!(self, "radicle_plugin_bootstrap_vmad_fragment", (RadicleFormKey, *const c_char), k.key, s.as_ptr())
    }

    pub fn set_scene_phase_fragment(&mut self, key: FormKeyRef<'_>, phase_index: u32, phase_flag: u8, script: &str, function: &str) -> Result<()> {
        let (k, s, f) = (key_of(key)?, CString::new(script)?, CString::new(function)?);
        write_call!(self, "radicle_plugin_set_scene_vmad_phase_fragment", (RadicleFormKey, u32, u8, *const c_char, *const c_char), k.key, phase_index, phase_flag, s.as_ptr(), f.as_ptr())
    }

    pub fn add_scene_phase_fragment(&mut self, key: FormKeyRef<'_>, phase_index: u32, phase_flag: u8, script: &str, function: &str) -> Result<()> {
        let (k, s, f) = (key_of(key)?, CString::new(script)?, CString::new(function)?);
        write_call!(self, "radicle_plugin_add_scene_vmad_phase_fragment", (RadicleFormKey, u32, u8, *const c_char, *const c_char), k.key, phase_index, phase_flag, s.as_ptr(), f.as_ptr())
    }

    pub fn remove_scene_phase_fragment(&mut self, key: FormKeyRef<'_>, phase_index: u32, phase_flag: u8) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_scene_vmad_phase_fragment", (RadicleFormKey, u32, u8), k.key, phase_index, phase_flag)
    }

    pub fn set_quest_fragment(&mut self, key: FormKeyRef<'_>, stage: u16, stage_index: i32, script: &str, function: &str, add_only: bool) -> Result<()> {
        let (k, s, f) = (key_of(key)?, CString::new(script)?, CString::new(function)?);
        if add_only {
            write_call!(self, "radicle_plugin_add_quest_vmad_fragment", (RadicleFormKey, u16, i32, *const c_char, *const c_char), k.key, stage, stage_index, s.as_ptr(), f.as_ptr())
        } else {
            write_call!(self, "radicle_plugin_set_quest_vmad_fragment", (RadicleFormKey, u16, i32, *const c_char, *const c_char), k.key, stage, stage_index, s.as_ptr(), f.as_ptr())
        }
    }

    pub fn remove_quest_fragment(&mut self, key: FormKeyRef<'_>, stage: u16, stage_index: i32) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_plugin_remove_quest_vmad_fragment", (RadicleFormKey, u16, i32), k.key, stage, stage_index)
    }

    pub fn vmad_scripts(&mut self, key: FormKeyRef<'_>) -> Result<Vec<VmadScript>> {
        type ScriptFn = unsafe extern "C" fn(*const u8, usize, *mut RawVmadScript) -> i32;
        type PropertyFn = unsafe extern "C" fn(*const u8, usize, usize, *mut RawVmadProperty) -> i32;
        let read: unsafe extern "C" fn(*mut RadiclePlugin, RadicleFormKey, *mut *mut u8) -> i32 =
            self.lib.symbol("radicle_plugin_vmad_scripts")?;
        let count_fn: unsafe extern "C" fn(*const u8) -> usize = self.lib.symbol("radicle_vmad_script_count")?;
        let script_fn: ScriptFn = self.lib.symbol("radicle_vmad_scripts_script")?;
        let property_fn: PropertyFn = self.lib.symbol("radicle_vmad_scripts_property")?;
        let k = key_of(key)?;
        let mut raw: *mut u8 = ptr::null_mut();
        let status = unsafe { read(self.raw, k.key, &mut raw) };
        self.lib.check_status(status)?;
        let handle = VmadHandle { lib: &self.lib, raw };
        let mut scripts = Vec::new();
        for s in 0..unsafe { count_fn(handle.raw) } {
            let mut script = RawVmadScript {
                name: ptr::null(),
                flags: 0,
                property_count: 0,
                trailing_bytes: 0,
                unsupported: 0,
            };
            self.lib.check_status(unsafe { script_fn(handle.raw, s, &mut script) })?;
            let mut properties = Vec::with_capacity(script.property_count);
            for p in 0..script.property_count {
                let mut prop = RawVmadProperty {
                    name: ptr::null(),
                    property_type: 0,
                    flags: 0,
                    value_kind: 0,
                    object_form_id: 0,
                    alias: 0,
                    text: ptr::null(),
                    integer: 0,
                    real: 0.0,
                    boolean: 0,
                    declared_element_count: 0,
                    element_kind: 0,
                    element_total: 0,
                };
                self.lib.check_status(unsafe { property_fn(handle.raw, s, p, &mut prop) })?;
                properties.push(VmadProperty {
                    name: unsafe { text_of(prop.name) }.unwrap_or_default(),
                    property_type: prop.property_type,
                    flags: prop.flags,
                    value_kind: value_kind_name(prop.value_kind),
                    object_form_id: prop.object_form_id,
                    alias: prop.alias,
                    text: unsafe { text_of(prop.text) },
                    integer: prop.integer,
                    real: prop.real,
                    boolean: prop.boolean != 0,
                    declared_element_count: prop.declared_element_count,
                    element_total: prop.element_total,
                });
            }
            scripts.push(VmadScript {
                name: unsafe { text_of(script.name) }.unwrap_or_default(),
                flags: script.flags,
                trailing_bytes: script.trailing_bytes,
                unsupported: script.unsupported != 0,
                properties,
            });
        }
        Ok(scripts)
    }
}
