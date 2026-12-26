use std::ffi::CString;
use std::ptr;

use crate::assets_raw::{MaterialFns, RadicleMaterialFile};
pub(crate) use crate::material_raw::MaterialEditFns;
use crate::material_raw::RadicleMaterialColor3;
use crate::{RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MaterialFieldRow {
    pub name: String,
    pub field_type: &'static str,
    pub value: String,
}

pub struct MaterialDocument {
    lib: RadicleLibrary,
    raw: *mut RadicleMaterialFile,
}

impl Drop for MaterialDocument {
    fn drop(&mut self) {
        if self.raw.is_null() {
            return;
        }
        if let Some(fns) = self.lib.assets_fns().material.as_ref() {
            unsafe { (fns.destroy)(self.raw) };
        }
        self.raw = ptr::null_mut();
    }
}

impl MaterialDocument {
    fn fns(&self) -> Result<(&MaterialFns, &MaterialEditFns)> {
        self.lib.material_pair()
    }

    pub fn format(&self) -> Result<&'static str> {
        let (read, _) = self.fns()?;
        let mut out: i32 = 0;
        self.lib
            .check_status(unsafe { (read.format)(self.raw, &mut out) })?;
        Ok(if out == 1 { "BGEM" } else { "BGSM" })
    }

    pub fn version(&self) -> Result<u32> {
        let (read, _) = self.fns()?;
        let mut out: u32 = 0;
        self.lib
            .check_status(unsafe { (read.version)(self.raw, &mut out) })?;
        Ok(out)
    }

    pub fn field_count(&self) -> Result<usize> {
        let (read, _) = self.fns()?;
        let mut out: usize = 0;
        self.lib
            .check_status(unsafe { (read.field_count)(self.raw, &mut out) })?;
        Ok(out)
    }

    pub fn to_json(&self) -> Result<String> {
        let (read, _) = self.fns()?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size: usize = 0;
        self.lib
            .check_status(unsafe { (read.to_json)(self.raw, &mut out, &mut size) })?;
        let bytes = unsafe { self.lib.take_bytes(out, size) };
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    pub fn write_bytes(&self) -> Result<Vec<u8>> {
        let (_, edit) = self.fns()?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size: usize = 0;
        self.lib
            .check_status(unsafe { (edit.write)(self.raw, &mut out, &mut size) })?;
        Ok(unsafe { self.lib.take_bytes(out, size) })
    }

    pub fn apply_field(&mut self, name: &str, value: &str) -> Result<()> {
        let (_, edit) = self.fns()?;
        let c_name = CString::new(name)?;
        let c_value = CString::new(value)?;
        self.lib.check_status(unsafe {
            (edit.apply_field)(self.raw, c_name.as_ptr(), c_value.as_ptr())
        })
    }

    pub fn fields(&self) -> Result<Vec<MaterialFieldRow>> {
        let (_, edit) = self.fns()?;
        let count = self.field_count()?;
        let mut rows = Vec::with_capacity(count);
        for index in 0..count {
            let mut name_ptr: *mut u8 = ptr::null_mut();
            let mut name_size: usize = 0;
            self.lib.check_status(unsafe {
                (edit.field_name)(self.raw, index, &mut name_ptr, &mut name_size)
            })?;
            let name_bytes = unsafe { self.lib.take_bytes(name_ptr, name_size) };
            let name = String::from_utf8_lossy(&name_bytes).into_owned();
            let mut kind: i32 = 0;
            self.lib
                .check_status(unsafe { (edit.field_type)(self.raw, index, &mut kind) })?;
            let c_name = CString::new(name.as_str())?;
            let (field_type, value) = self.field_value(edit, kind, &c_name)?;
            rows.push(MaterialFieldRow {
                name,
                field_type,
                value,
            });
        }
        Ok(rows)
    }

    fn field_value(
        &self,
        edit: &MaterialEditFns,
        kind: i32,
        name: &CString,
    ) -> Result<(&'static str, String)> {
        match kind {
            0 => {
                let mut v: u8 = 0;
                self.lib
                    .check_status(unsafe { (edit.get_bool)(self.raw, name.as_ptr(), &mut v) })?;
                Ok(("bool", (v != 0).to_string()))
            }
            1 => {
                let mut v: u8 = 0;
                self.lib
                    .check_status(unsafe { (edit.get_u8)(self.raw, name.as_ptr(), &mut v) })?;
                Ok(("u8", v.to_string()))
            }
            2 => {
                let mut v: u32 = 0;
                self.lib
                    .check_status(unsafe { (edit.get_u32)(self.raw, name.as_ptr(), &mut v) })?;
                Ok(("u32", v.to_string()))
            }
            3 => {
                let mut v: f32 = 0.0;
                self.lib
                    .check_status(unsafe { (edit.get_f32)(self.raw, name.as_ptr(), &mut v) })?;
                Ok(("f32", v.to_string()))
            }
            4 => {
                let mut v = RadicleMaterialColor3::default();
                self.lib.check_status(unsafe {
                    (edit.get_color3)(self.raw, name.as_ptr(), &mut v)
                })?;
                Ok(("color3", format!("{} {} {}", v.r, v.g, v.b)))
            }
            _ => {
                let mut out: *mut u8 = ptr::null_mut();
                let mut size: usize = 0;
                self.lib.check_status(unsafe {
                    (edit.get_string)(self.raw, name.as_ptr(), &mut out, &mut size)
                })?;
                let bytes = unsafe { self.lib.take_bytes(out, size) };
                Ok(("string", String::from_utf8_lossy(&bytes).into_owned()))
            }
        }
    }
}

impl RadicleLibrary {
    fn material_pair(&self) -> Result<(&MaterialFns, &MaterialEditFns)> {
        let read = self
            .assets_fns()
            .material
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_material_file",
            })?;
        let edit = self
            .inner
            .material_edit
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_material_file_write",
            })?;
        Ok((read, edit))
    }

    pub fn material_read(&self, bytes: &[u8]) -> Result<MaterialDocument> {
        let (read, _) = self.material_pair()?;
        let mut raw: *mut RadicleMaterialFile = ptr::null_mut();
        self.check_status(unsafe { (read.read)(bytes.as_ptr(), bytes.len(), &mut raw) })?;
        Ok(MaterialDocument {
            lib: self.clone(),
            raw,
        })
    }

    pub fn material_from_json(&self, json: &str) -> Result<MaterialDocument> {
        let (_, edit) = self.material_pair()?;
        let mut raw: *mut RadicleMaterialFile = ptr::null_mut();
        self.check_status(unsafe { (edit.from_json)(json.as_ptr(), json.len(), &mut raw) })?;
        Ok(MaterialDocument {
            lib: self.clone(),
            raw,
        })
    }
}
