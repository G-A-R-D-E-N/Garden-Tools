use std::ffi::{c_char, CString};

use crate::error::Result;
use crate::workspace::FormKeyRef;
use crate::workspace_raw::RadicleFormKey;
use crate::write_support::{key_of, write_call};
use crate::PluginHandle;

impl PluginHandle {
    pub fn add_package_procedure(&mut self, key: FormKeyRef<'_>, parent_index: usize, procedure: &str) -> Result<usize> {
        let (k, p) = (key_of(key)?, CString::new(procedure)?);
        let mut out = 0usize;
        write_call!(self, "radicle_package_procedure_add", (RadicleFormKey, usize, *const c_char, *mut usize), k.key, parent_index, p.as_ptr(), &mut out)?;
        Ok(out)
    }

    pub fn remove_package_procedure(&mut self, key: FormKeyRef<'_>, node_index: usize) -> Result<()> {
        let k = key_of(key)?;
        write_call!(self, "radicle_package_procedure_remove", (RadicleFormKey, usize), k.key, node_index)
    }
}
