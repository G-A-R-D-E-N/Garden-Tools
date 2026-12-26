use std::ffi::CString;

use super::NifDoc;
use crate::error::{RadicleError, Result};
use crate::nif_raw::NifClothFns;
use crate::RadicleLibrary;

impl RadicleLibrary {
    fn nif_cloth(&self) -> Result<&NifClothFns> {
        self.nif_api()?.cloth.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_cloth_authoring",
        })
    }
}

impl NifDoc {
    pub fn cloth_count(&self) -> Result<usize> {
        let cloth = self.lib.nif_cloth()?;
        let mut count = 0usize;
        self.st(unsafe { (cloth.block_count)(self.raw, &mut count) })?;
        Ok(count)
    }

    pub fn cloth_describe(&self, index: usize, ops_json: &str) -> Result<String> {
        let cloth = self.lib.nif_cloth()?;
        let ops = CString::new(ops_json)?;
        self.lib.out_string(|b, n| unsafe { (cloth.describe)(self.raw, index, ops.as_ptr(), b, n) })
    }

    pub fn cloth_edit(&self, index: usize, ops_json: &str) -> Result<Vec<u8>> {
        let cloth = self.lib.nif_cloth()?;
        let ops = CString::new(ops_json)?;
        self.lib.out_bytes(|b, n| unsafe { (cloth.edit)(self.raw, index, ops.as_ptr(), b, n) })
    }

    pub fn cloth_attach(&self, donor: &NifDoc) -> Result<Vec<u8>> {
        let cloth = self.lib.nif_cloth()?;
        self.lib.out_bytes(|b, n| unsafe { (cloth.attach)(self.raw, donor.raw, b, n) })
    }

    pub fn cloth_generate(&self, donor: &NifDoc, mesh: &NifDoc, options_json: &str) -> Result<Vec<u8>> {
        let cloth = self.lib.nif_cloth()?;
        let options = CString::new(options_json)?;
        self.lib
            .out_bytes(|b, n| unsafe { (cloth.generate)(self.raw, donor.raw, mesh.raw, options.as_ptr(), b, n) })
    }

    pub fn cloth_simulate(&self, index: usize, ops_json: &str, options_json: &str) -> Result<String> {
        let cloth = self.lib.nif_cloth()?;
        let ops = CString::new(ops_json)?;
        let options = CString::new(options_json)?;
        self.lib.out_string(|b, n| unsafe { (cloth.simulate)(self.raw, index, ops.as_ptr(), options.as_ptr(), b, n) })
    }
}
