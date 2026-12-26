use std::ffi::{CStr, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::plugin_edit_raw::*;
use crate::workspace_raw::RadicleFormKey;
use crate::{try_load_sym, EnvHandle, PluginHandle, RadicleLibrary};

macro_rules! edit_fns {
    ($($field:ident : $ty:ty = $symbol:literal),* $(,)?) => {
        pub(crate) struct PluginEditFns {
            $(pub(crate) $field: Option<$ty>,)*
        }

        impl PluginEditFns {
            pub(crate) fn load(library: &Library) -> Self {
                unsafe { Self { $($field: try_load_sym(library, $symbol),)* } }
            }
        }
    };
}

edit_fns! {
    create_record: FnCreateRecord = "radicle_plugin_create_record",
    delete_local_record: FnDeleteLocalRecord = "radicle_plugin_delete_local_record",
    renumber_record: FnRenumberRecord = "radicle_plugin_renumber_record",
    renumber_form_id: FnRenumberFormId = "radicle_plugin_renumber_form_id",
    set_record_string: FnSetRecordText = "radicle_plugin_set_record_string",
    set_record_editor_id: FnSetRecordEditorId = "radicle_plugin_set_record_editor_id",
    set_record_formlink: FnSetRecordFormLink = "radicle_plugin_set_record_formlink",
    set_record_flags: FnSetRecordFlags = "radicle_plugin_set_record_flags",
    set_record_flag: FnSetRecordFlag = "radicle_plugin_set_record_flag",
    get_record_flag: FnGetRecordFlag = "radicle_plugin_get_record_flag",
    env_get_record_flag: FnEnvGetRecordFlag = "radicle_record_get_flag",
    formlink_list_size: FnListSize = "radicle_plugin_formlink_list_size",
    formlink_list_insert: FnListInsert = "radicle_plugin_formlink_list_insert",
    formlink_list_remove: FnListRemove = "radicle_plugin_formlink_list_remove",
    list_size: FnListSize = "radicle_plugin_list_size",
    list_insert: FnListInsert = "radicle_plugin_list_insert",
    list_remove: FnListRemove = "radicle_plugin_list_remove",
    strings_load_assets: FnStringsLoadAssets = "radicle_plugin_strings_load_with_assets",
    copy_record_override: FnCopyRecord = "radicle_plugin_copy_record_override",
    copy_record_deep: FnCopyRecord = "radicle_plugin_copy_record_deep",
    deep_copy_links: FnDeepCopyLinks = "radicle_plugin_deep_copy_links",
    copy_record_as_new: FnCopyRecordAsNew = "radicle_plugin_copy_record_as_new",
    add_subrecord: FnSubrecordAdd = "radicle_plugin_add_subrecord",
    remove_subrecord: FnSubrecordRemove = "radicle_plugin_remove_subrecord",
    is_official_plugin_name: FnPolicyName = "radicle_policy_is_official_plugin_name",
    set_furniture_markers: FnSetFurnitureMarkers = "radicle_plugin_set_furniture_markers",
}

fn need<T: Copy>(func: Option<T>, capability: &'static str) -> Result<T> {
    func.ok_or(RadicleError::UnsupportedCapability { capability })
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct FurnitureMarker {
    pub enabled: bool,
    /// x, y, z offset and z rotation.
    pub offsets_rotation: [f32; 4],
    pub entry_types: u8,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FormKeyOwned {
    pub plugin: String,
    pub local_id: u32,
}

fn key_of(plugin: &CString, local_id: u32) -> RadicleFormKey {
    RadicleFormKey {
        plugin: plugin.as_ptr(),
        local_id,
    }
}

unsafe fn owned_key(key: &RadicleFormKey) -> FormKeyOwned {
    let plugin = if key.plugin.is_null() {
        String::new()
    } else {
        CStr::from_ptr(key.plugin).to_string_lossy().into_owned()
    };
    FormKeyOwned {
        plugin,
        local_id: key.local_id,
    }
}

fn null_key() -> RadicleFormKey {
    RadicleFormKey {
        plugin: ptr::null(),
        local_id: 0,
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum DeleteStatus {
    Deleted,
    RecordMissing,
    NotLocal,
    Referenced,
    Unknown(i32),
}

impl DeleteStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Deleted,
            1 => Self::RecordMissing,
            2 => Self::NotLocal,
            3 => Self::Referenced,
            other => Self::Unknown(other),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CopyStatus {
    Inserted,
    Replaced,
    AlreadyExists,
    Unknown(i32),
}

impl CopyStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Inserted,
            1 => Self::Replaced,
            2 => Self::AlreadyExists,
            other => Self::Unknown(other),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum FlagsStatus {
    Changed,
    Unchanged,
    RecordMissing,
    HeaderRecord,
    DeletedBit,
    TargetCellMissing,
    Unknown(i32),
}

impl FlagsStatus {
    pub fn from_raw(code: i32) -> Self {
        match code {
            0 => Self::Changed,
            1 => Self::Unchanged,
            2 => Self::RecordMissing,
            3 => Self::HeaderRecord,
            4 => Self::DeletedBit,
            5 => Self::TargetCellMissing,
            other => Self::Unknown(other),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ListKind {
    FormLink,
    Typed,
}

#[derive(Debug, Clone, Copy)]
pub struct CopyAsNewNames<'a> {
    pub editor_id: &'a str,
    pub remove_prefix: &'a str,
    pub remove_suffix: &'a str,
    pub prefix: &'a str,
    pub suffix: &'a str,
}

impl RadicleLibrary {
    pub fn is_official_plugin_name(&self, name: &str) -> Result<bool> {
        let func = need(
            self.inner.plugin_edit.is_official_plugin_name,
            "radicle_policy_is_official_plugin_name",
        )?;
        let c_name = CString::new(name)?;
        Ok(unsafe { func(c_name.as_ptr()) } != 0)
    }
}

impl EnvHandle {
    pub fn winner_record_flag(&self, plugin: &str, local_id: u32, path: &str) -> Result<bool> {
        let func = need(
            self.lib.inner.plugin_edit.env_get_record_flag,
            "radicle_record_get_flag",
        )?;
        let record = self.winner_record(plugin, local_id)?;
        let c_path = CString::new(path)?;
        let mut value: i32 = 0;
        let status = unsafe { func(self.raw, record, c_path.as_ptr(), &mut value) };
        self.lib.check_status(status)?;
        Ok(value != 0)
    }
}

impl PluginHandle {
    fn edit(&self) -> &PluginEditFns {
        &self.lib.inner.plugin_edit
    }

    pub fn create_record(&mut self, signature: &str, editor_id: &str) -> Result<FormKeyOwned> {
        let func = need(self.edit().create_record, "radicle_plugin_create_record")?;
        let c_sig = CString::new(signature)?;
        let c_editor = CString::new(editor_id)?;
        let mut out = null_key();
        let status = unsafe { func(self.raw, c_sig.as_ptr(), c_editor.as_ptr(), &mut out) };
        self.lib.check_status(status)?;
        Ok(unsafe { owned_key(&out) })
    }

    pub fn delete_local_record(&mut self, plugin: &str, local_id: u32) -> Result<DeleteStatus> {
        let func = need(self.edit().delete_local_record, "radicle_plugin_delete_local_record")?;
        let c_plugin = CString::new(plugin)?;
        let mut raw_status: i32 = 0;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), &mut raw_status) };
        self.lib.check_status(status)?;
        Ok(DeleteStatus::from_raw(raw_status))
    }

    pub fn renumber_record(&mut self, plugin: &str, local_id: u32, new_local_id: u32) -> Result<()> {
        let func = need(self.edit().renumber_record, "radicle_plugin_renumber_record")?;
        let c_plugin = CString::new(plugin)?;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), new_local_id) };
        self.lib.check_status(status)
    }

    pub fn renumber_form_id(
        &mut self,
        plugin: &str,
        local_id: u32,
        new_local_id: u32,
        repoint_links: bool,
    ) -> Result<FormKeyOwned> {
        let func = need(self.edit().renumber_form_id, "radicle_plugin_renumber_form_id")?;
        let c_plugin = CString::new(plugin)?;
        let mut out = null_key();
        let status = unsafe {
            func(
                self.raw,
                key_of(&c_plugin, local_id),
                new_local_id,
                i32::from(repoint_links),
                &mut out,
            )
        };
        self.lib.check_status(status)?;
        Ok(unsafe { owned_key(&out) })
    }

    pub fn set_record_string(
        &mut self,
        plugin: &str,
        local_id: u32,
        path: &str,
        index: usize,
        text: &str,
    ) -> Result<()> {
        let func = need(self.edit().set_record_string, "radicle_plugin_set_record_string")?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let c_text = CString::new(text)?;
        let status = unsafe {
            func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), index, c_text.as_ptr())
        };
        self.lib.check_status(status)
    }

    pub fn set_record_editor_id(&mut self, plugin: &str, local_id: u32, editor_id: &str) -> Result<()> {
        let func = need(self.edit().set_record_editor_id, "radicle_plugin_set_record_editor_id")?;
        let c_plugin = CString::new(plugin)?;
        let c_editor_id = CString::new(editor_id)?;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), c_editor_id.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn set_record_formlink(
        &mut self,
        plugin: &str,
        local_id: u32,
        path: &str,
        index: usize,
        target: Option<(&str, u32)>,
    ) -> Result<()> {
        let func = need(self.edit().set_record_formlink, "radicle_plugin_set_record_formlink")?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let c_target = target.map(|(name, _)| CString::new(name)).transpose()?;
        let raw_target = c_target
            .as_ref()
            .zip(target)
            .map(|(name, (_, id))| key_of(name, id));
        let target_ptr = raw_target.as_ref().map_or(ptr::null(), |key| key as *const _);
        let status = unsafe {
            func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), index, target_ptr)
        };
        self.lib.check_status(status)
    }

    pub fn set_record_flags(
        &mut self,
        plugin: &str,
        local_id: u32,
        flags: u32,
    ) -> Result<FlagsStatus> {
        let func = need(self.edit().set_record_flags, "radicle_plugin_set_record_flags")?;
        let c_plugin = CString::new(plugin)?;
        let mut raw_status: i32 = 0;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), flags, &mut raw_status) };
        self.lib.check_status(status)?;
        Ok(FlagsStatus::from_raw(raw_status))
    }

    pub fn set_record_flag(
        &mut self,
        plugin: &str,
        local_id: u32,
        path: &str,
        value: bool,
    ) -> Result<bool> {
        let func = need(self.edit().set_record_flag, "radicle_plugin_set_record_flag")?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let mut changed: i32 = 0;
        let status = unsafe {
            func(
                self.raw,
                key_of(&c_plugin, local_id),
                c_path.as_ptr(),
                i32::from(value),
                &mut changed,
            )
        };
        self.lib.check_status(status)?;
        Ok(changed != 0)
    }

    pub fn get_record_flag(&self, plugin: &str, local_id: u32, path: &str) -> Result<bool> {
        let func = need(self.edit().get_record_flag, "radicle_plugin_get_record_flag")?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let mut value: i32 = 0;
        let status = unsafe {
            func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), &mut value)
        };
        self.lib.check_status(status)?;
        Ok(value != 0)
    }

    pub fn list_size(
        &self,
        kind: ListKind,
        plugin: &str,
        local_id: u32,
        path: &str,
    ) -> Result<usize> {
        let (func, name) = match kind {
            ListKind::FormLink => (self.edit().formlink_list_size, "radicle_plugin_formlink_list_size"),
            ListKind::Typed => (self.edit().list_size, "radicle_plugin_list_size"),
        };
        let func = need(func, name)?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let mut size: usize = 0;
        let status =
            unsafe { func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), &mut size) };
        self.lib.check_status(status)?;
        Ok(size)
    }

    pub fn list_insert(
        &mut self,
        kind: ListKind,
        plugin: &str,
        local_id: u32,
        path: &str,
        at: usize,
        target: (&str, u32),
    ) -> Result<()> {
        let (func, name) = match kind {
            ListKind::FormLink => (self.edit().formlink_list_insert, "radicle_plugin_formlink_list_insert"),
            ListKind::Typed => (self.edit().list_insert, "radicle_plugin_list_insert"),
        };
        let func = need(func, name)?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let c_target = CString::new(target.0)?;
        let raw_target = key_of(&c_target, target.1);
        let status = unsafe {
            func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), at, &raw_target)
        };
        self.lib.check_status(status)
    }

    pub fn list_remove(
        &mut self,
        kind: ListKind,
        plugin: &str,
        local_id: u32,
        path: &str,
        at: usize,
    ) -> Result<()> {
        let (func, name) = match kind {
            ListKind::FormLink => (self.edit().formlink_list_remove, "radicle_plugin_formlink_list_remove"),
            ListKind::Typed => (self.edit().list_remove, "radicle_plugin_list_remove"),
        };
        let func = need(func, name)?;
        let c_plugin = CString::new(plugin)?;
        let c_path = CString::new(path)?;
        let status =
            unsafe { func(self.raw, key_of(&c_plugin, local_id), c_path.as_ptr(), at) };
        self.lib.check_status(status)
    }

    /// Replaces every marker and clears every marker keyword.
    pub fn set_furniture_markers(&mut self, plugin: &str, local_id: u32, markers: &[FurnitureMarker]) -> Result<()> {
        let func = need(self.edit().set_furniture_markers, "radicle_plugin_set_furniture_markers")?;
        let c_plugin = CString::new(plugin)?;
        let values: Vec<f32> = markers.iter().flat_map(|m| m.offsets_rotation).collect();
        let enabled: Vec<u8> = markers.iter().map(|m| u8::from(m.enabled)).collect();
        let entry_types: Vec<u8> = markers.iter().map(|m| m.entry_types).collect();
        let status = unsafe {
            func(
                self.raw,
                key_of(&c_plugin, local_id),
                values.as_ptr(),
                enabled.as_ptr(),
                entry_types.as_ptr(),
                markers.len(),
            )
        };
        self.lib.check_status(status)
    }

    pub fn load_strings(&mut self, strings_dir: &std::path::Path, language: &str, assets: &crate::hkx::AssetStack) -> Result<()> {
        let func = need(self.edit().strings_load_assets, "radicle_plugin_strings_load_with_assets")?;
        let c_dir = crate::path_to_cstring(strings_dir)?;
        let c_language = CString::new(language)?;
        let status = unsafe { func(self.raw, c_dir.as_ptr(), c_language.as_ptr(), assets.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn copy_record(
        &mut self,
        source: &PluginHandle,
        deep: bool,
        plugin: &str,
        local_id: u32,
        overwrite: bool,
    ) -> Result<CopyStatus> {
        let (func, name) = if deep {
            (self.edit().copy_record_deep, "radicle_plugin_copy_record_deep")
        } else {
            (self.edit().copy_record_override, "radicle_plugin_copy_record_override")
        };
        let func = need(func, name)?;
        let c_plugin = CString::new(plugin)?;
        let mut raw_status: i32 = 0;
        let status = unsafe {
            func(
                self.raw,
                source.raw,
                key_of(&c_plugin, local_id),
                i32::from(overwrite),
                &mut raw_status,
            )
        };
        self.lib.check_status(status)?;
        Ok(CopyStatus::from_raw(raw_status))
    }

    pub fn deep_copy_links(&self, plugin: &str, local_id: u32) -> Result<Vec<String>> {
        let func = need(self.edit().deep_copy_links, "radicle_plugin_deep_copy_links")?;
        let c_plugin = CString::new(plugin)?;
        let mut ptr_keys = ptr::null_mut();
        let mut count = 0;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), &mut ptr_keys, &mut count) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_string_array(ptr_keys, count) })
    }

    pub fn copy_record_as_new(
        &mut self,
        source: &PluginHandle,
        plugin: &str,
        local_id: u32,
        names: CopyAsNewNames<'_>,
    ) -> Result<FormKeyOwned> {
        let func = need(self.edit().copy_record_as_new, "radicle_plugin_copy_record_as_new")?;
        let c_plugin = CString::new(plugin)?;
        let c_editor = CString::new(names.editor_id)?;
        let c_remove_prefix = CString::new(names.remove_prefix)?;
        let c_remove_suffix = CString::new(names.remove_suffix)?;
        let c_prefix = CString::new(names.prefix)?;
        let c_suffix = CString::new(names.suffix)?;
        let mut out = null_key();
        let status = unsafe {
            func(
                self.raw,
                source.raw,
                key_of(&c_plugin, local_id),
                c_editor.as_ptr(),
                c_remove_prefix.as_ptr(),
                c_remove_suffix.as_ptr(),
                c_prefix.as_ptr(),
                c_suffix.as_ptr(),
                &mut out,
            )
        };
        self.lib.check_status(status)?;
        Ok(unsafe { owned_key(&out) })
    }

    pub fn add_subrecord(&mut self, plugin: &str, local_id: u32, signature: &str) -> Result<()> {
        let func = need(self.edit().add_subrecord, "radicle_plugin_add_subrecord")?;
        let c_plugin = CString::new(plugin)?;
        let c_sig = CString::new(signature)?;
        let status = unsafe { func(self.raw, key_of(&c_plugin, local_id), c_sig.as_ptr()) };
        self.lib.check_status(status)
    }

    pub fn remove_subrecord(
        &mut self,
        plugin: &str,
        local_id: u32,
        signature: &str,
        occurrence: usize,
    ) -> Result<()> {
        let func = need(self.edit().remove_subrecord, "radicle_plugin_remove_subrecord")?;
        let c_plugin = CString::new(plugin)?;
        let c_sig = CString::new(signature)?;
        let status = unsafe {
            func(self.raw, key_of(&c_plugin, local_id), c_sig.as_ptr(), occurrence)
        };
        self.lib.check_status(status)
    }
}
