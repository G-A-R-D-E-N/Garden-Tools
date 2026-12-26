use std::ffi::{c_char, CString};

use crate::error::{RadicleError, Result};
use crate::nif::NifDoc;
use crate::assets_raw::RadicleNif;
use crate::nif_raw::{FnRequestBytes, FnRequestOnly, RadicleNifReportOutput};
use crate::sym_table::sym_table;
use crate::RadicleLibrary;

type Nif = *const RadicleNif;
type Status = i32;

sym_table!(NifVehicleFns {
    export: unsafe extern "C" fn(Nif, *const c_char, *mut RadicleNifReportOutput) -> Status = "radicle_nif_vehicle_export",
    cut: FnRequestBytes = "radicle_nif_vehicle_cut_json",
    select: FnRequestBytes = "radicle_nif_vehicle_select_json",
    fit: FnRequestBytes = "radicle_nif_vehicle_fit_json",
    save: FnRequestOnly = "radicle_vehicle_save_json",
    open: FnRequestOnly = "radicle_vehicle_open_json",
    plugin: FnRequestOnly = "radicle_vehicle_plugin_json",
});

impl RadicleLibrary {
    fn nif_vehicle(&self) -> Result<&NifVehicleFns> {
        self.nif_api()?.vehicle.as_ref().ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_nif_vehicle",
        })
    }

    /// Returns the catalog and mount file texts for a project; writes nothing.
    pub fn vehicle_save(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_vehicle()?.save, request)
    }

    pub fn vehicle_open(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_vehicle()?.open, request)
    }

    /// Writes the furniture plugin named in the request.
    pub fn vehicle_plugin(&self, request: &str) -> Result<String> {
        self.request_report(self.nif_vehicle()?.plugin, request)
    }
}

impl NifDoc {
    /// Returns the vehicle NIF or FBX and the JSON report of the export.
    pub fn vehicle_export(&self, request: &str) -> Result<(Vec<u8>, String)> {
        let call = self.lib.nif_vehicle()?.export;
        let request = CString::new(request)?;
        self.lib.out_report_struct(|out| unsafe { call(self.raw, request.as_ptr(), out) })
    }

    pub fn vehicle_cut(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_vehicle()?.cut, request)
    }

    pub fn vehicle_select(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_vehicle()?.select, request)
    }

    pub fn vehicle_fit(&self, request: &str) -> Result<String> {
        self.request_text(self.lib.nif_vehicle()?.fit, request)
    }
}
