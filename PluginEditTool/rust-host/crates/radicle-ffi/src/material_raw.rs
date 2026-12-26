use std::ffi::c_char;

use libloading::Library;

use crate::assets_raw::RadicleMaterialFile;
use crate::try_load_sym;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleMaterialColor3 {
    pub r: f32,
    pub g: f32,
    pub b: f32,
}

pub(crate) type FnMaterialWrite = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnMaterialFromJson = unsafe extern "C" fn(
    utf8: *const u8,
    size: usize,
    out_file: *mut *mut RadicleMaterialFile,
) -> i32;
pub(crate) type FnMaterialApplyField = unsafe extern "C" fn(
    file: *mut RadicleMaterialFile,
    name: *const c_char,
    value: *const c_char,
) -> i32;
pub(crate) type FnMaterialFieldName = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    index: usize,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnMaterialFieldType = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    index: usize,
    out_type: *mut i32,
) -> i32;
pub(crate) type FnMaterialGetU8 = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    name: *const c_char,
    out_value: *mut u8,
) -> i32;
pub(crate) type FnMaterialGetU32 = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    name: *const c_char,
    out_value: *mut u32,
) -> i32;
pub(crate) type FnMaterialGetF32 = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    name: *const c_char,
    out_value: *mut f32,
) -> i32;
pub(crate) type FnMaterialGetColor3 = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    name: *const c_char,
    out_value: *mut RadicleMaterialColor3,
) -> i32;
pub(crate) type FnMaterialGetString = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    name: *const c_char,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) struct MaterialEditFns {
    pub(crate) write: FnMaterialWrite,
    pub(crate) from_json: FnMaterialFromJson,
    pub(crate) apply_field: FnMaterialApplyField,
    pub(crate) field_name: FnMaterialFieldName,
    pub(crate) field_type: FnMaterialFieldType,
    pub(crate) get_bool: FnMaterialGetU8,
    pub(crate) get_u8: FnMaterialGetU8,
    pub(crate) get_u32: FnMaterialGetU32,
    pub(crate) get_f32: FnMaterialGetF32,
    pub(crate) get_color3: FnMaterialGetColor3,
    pub(crate) get_string: FnMaterialGetString,
}

impl MaterialEditFns {
    pub(crate) fn load(lib: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                write: try_load_sym(lib, "radicle_material_file_write")?,
                from_json: try_load_sym(lib, "radicle_material_file_from_json")?,
                apply_field: try_load_sym(lib, "radicle_material_file_apply_field")?,
                field_name: try_load_sym(lib, "radicle_material_file_field_name")?,
                field_type: try_load_sym(lib, "radicle_material_file_field_type")?,
                get_bool: try_load_sym(lib, "radicle_material_file_get_bool")?,
                get_u8: try_load_sym(lib, "radicle_material_file_get_u8")?,
                get_u32: try_load_sym(lib, "radicle_material_file_get_u32")?,
                get_f32: try_load_sym(lib, "radicle_material_file_get_f32")?,
                get_color3: try_load_sym(lib, "radicle_material_file_get_color3")?,
                get_string: try_load_sym(lib, "radicle_material_file_get_string")?,
            })
        }
    }
}
