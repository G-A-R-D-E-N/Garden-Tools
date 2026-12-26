use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::key_of;
use crate::{raw, PluginHandle, RadiclePluginKind};

/// Discriminants are the `op` values of `radicle_plugin_edit_element`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ElementOp {
    Add = 0,
    Remove = 1,
    Move = 2,
    Clear = 3,
    Reset = 4,
    ChangeMember = 5,
    FurnitureMarkers = 6,
}

type Text = *const c_char;
type Out = *mut *mut u8;
type Plugin = *mut raw::RadiclePlugin;
type DescribeFn = unsafe extern "C" fn(Plugin, Text, Text, i32, Out, *mut usize) -> i32;
type EditFn = unsafe extern "C" fn(Plugin, i32, Text, Text, Text, Text, i64, Out, *mut usize) -> i32;
type CopyFn = unsafe extern "C" fn(
    Plugin,
    RadicleFormKey,
    Plugin,
    RadicleFormKey,
    Text,
    usize,
    *const Text,
    *const i32,
    usize,
    Out,
    *mut usize,
) -> i32;

pub struct ElementEdit<'a> {
    pub op: ElementOp,
    pub plugin_name: &'a str,
    pub record: &'a str,
    pub path: &'a str,
    pub template: &'a str,
    pub delta: i64,
}

pub struct RecordCopy<'a> {
    pub key: FormKeyRef<'a>,
    pub source_key: FormKeyRef<'a>,
    pub signature: &'a str,
    pub occurrence: usize,
    /// Every loaded plugin, in load order.
    pub load_order: &'a [(String, RadiclePluginKind)],
}

impl PluginHandle {
    pub fn describe_element(&mut self, record: &str, path: &str, writable: bool) -> Result<String> {
        let f: DescribeFn = self.lib.symbol("radicle_plugin_describe_element")?;
        let (record, path) = (CString::new(record)?, CString::new(path)?);
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            f(self.raw, record.as_ptr(), path.as_ptr(), i32::from(writable), &mut out, &mut size)
        };
        self.lib.check_status(status)?;
        Ok(String::from_utf8_lossy(&unsafe { self.lib.take_bytes(out, size) }).into_owned())
    }

    pub fn edit_element(&mut self, edit: &ElementEdit<'_>) -> Result<String> {
        let f: EditFn = self.lib.symbol("radicle_plugin_edit_element")?;
        let name = CString::new(edit.plugin_name)?;
        let record = CString::new(edit.record)?;
        let path = CString::new(edit.path)?;
        let template = CString::new(edit.template)?;
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            f(
                self.raw,
                edit.op as i32,
                name.as_ptr(),
                record.as_ptr(),
                path.as_ptr(),
                template.as_ptr(),
                edit.delta,
                &mut out,
                &mut size,
            )
        };
        self.lib.check_status(status)?;
        Ok(String::from_utf8_lossy(&unsafe { self.lib.take_bytes(out, size) }).into_owned())
    }

    pub fn copy_record_subrecord(&mut self, source: &mut PluginHandle, copy: &RecordCopy<'_>) -> Result<String> {
        let f: CopyFn = self.lib.symbol("radicle_plugin_copy_record_subrecord")?;
        let key = key_of(copy.key)?;
        let source_key = key_of(copy.source_key)?;
        let signature = CString::new(copy.signature)?;
        let names = copy
            .load_order
            .iter()
            .map(|(name, _)| CString::new(name.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<Text> = names.iter().map(|name| name.as_ptr()).collect();
        let kinds: Vec<i32> = copy.load_order.iter().map(|(_, kind)| *kind as i32).collect();
        let (mut out, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            f(
                self.raw,
                key.key,
                source.raw,
                source_key.key,
                signature.as_ptr(),
                copy.occurrence,
                pointers.as_ptr(),
                kinds.as_ptr(),
                pointers.len(),
                &mut out,
                &mut size,
            )
        };
        self.lib.check_status(status)?;
        Ok(String::from_utf8_lossy(&unsafe { self.lib.take_bytes(out, size) }).into_owned())
    }
}
