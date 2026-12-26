use std::ffi::CString;
use std::ptr;
use std::sync::atomic::AtomicI32;

use crate::error::{RadicleError, Result};
use crate::lod_raw::{LodFns, RadicleLod, RadicleLodScope};
use crate::RadicleLibrary;

pub struct LodHandle {
    lib: RadicleLibrary,
    fns: LodFns,
    raw: *mut RadicleLod,
}

unsafe impl Send for LodHandle {}
unsafe impl Sync for LodHandle {}

impl Drop for LodHandle {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.fns.destroy)(self.raw) };
            self.raw = ptr::null_mut();
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LodPlan {
    pub plan: String,
    pub ledger: String,
    pub commit: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LodRun {
    pub report: String,
    pub ledger: String,
}

type Out = (*mut u8, usize);

impl RadicleLibrary {
    fn lod_fns(&self) -> Result<LodFns> {
        self.inner.lod.ok_or(RadicleError::UnsupportedCapability {
            capability: "c_api_lod",
        })
    }

    fn lod_take(&self, status: i32, out: Out) -> Result<String> {
        let checked = self.check_status(status);
        let bytes = unsafe { self.take_bytes(out.0, out.1) };
        checked?;
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    fn lod_take_bytes(&self, status: i32, out: Out) -> Result<Vec<u8>> {
        let checked = self.check_status(status);
        let bytes = unsafe { self.take_bytes(out.0, out.1) };
        checked?;
        Ok(bytes)
    }

    pub fn supports_lod(&self) -> bool {
        self.inner.lod.is_some()
    }

    pub fn lod_open(&self, plugin_paths: &str, data_dir: &str, archive_paths: &str) -> Result<LodHandle> {
        let fns = self.lod_fns()?;
        let (plugins, data, archives) = (
            CString::new(plugin_paths)?,
            CString::new(data_dir)?,
            CString::new(archive_paths)?,
        );
        let mut raw: *mut RadicleLod = ptr::null_mut();
        let status = unsafe { (fns.open)(plugins.as_ptr(), data.as_ptr(), archives.as_ptr(), &mut raw) };
        self.check_status(status)?;
        Ok(LodHandle {
            lib: self.clone(),
            fns,
            raw,
        })
    }

    pub fn lod_commit(&self, ledger: &str, commit: &str) -> Result<String> {
        let fns = self.lod_fns()?;
        let (ledger, commit) = (CString::new(ledger)?, CString::new(commit)?);
        let mut out: Out = (ptr::null_mut(), 0);
        let status = unsafe { (fns.commit)(ledger.as_ptr(), commit.as_ptr(), &mut out.0, &mut out.1) };
        self.lod_take(status, out)
    }
}

impl LodHandle {
    pub fn worlds(&self) -> Result<String> {
        let mut out: Out = (ptr::null_mut(), 0);
        let status = unsafe { (self.fns.worlds)(self.raw, &mut out.0, &mut out.1) };
        self.lib.lod_take(status, out)
    }

    pub fn plan(&self, ledger: &str) -> Result<LodPlan> {
        let ledger = CString::new(ledger)?;
        let (mut plan, mut kept, mut commit): (Out, Out, Out) =
            ((ptr::null_mut(), 0), (ptr::null_mut(), 0), (ptr::null_mut(), 0));
        let status = unsafe {
            (self.fns.plan)(
                self.raw,
                ledger.as_ptr(),
                &mut plan.0,
                &mut plan.1,
                &mut kept.0,
                &mut kept.1,
                &mut commit.0,
                &mut commit.1,
            )
        };
        let checked = self.lib.check_status(status);
        let (plan, kept, commit) = unsafe {
            (
                self.lib.take_bytes(plan.0, plan.1),
                self.lib.take_bytes(kept.0, kept.1),
                self.lib.take_bytes(commit.0, commit.1),
            )
        };
        checked?;
        let text = |b: Vec<u8>| String::from_utf8_lossy(&b).into_owned();
        Ok(LodPlan {
            plan: text(plan),
            ledger: text(kept),
            commit: text(commit),
        })
    }

    pub fn preview(&self, world: &str, level: i32, x: i32, y: i32, object: bool) -> Result<Vec<u8>> {
        let world = CString::new(world)?;
        let call = if object { self.fns.preview_object } else { self.fns.preview };
        let mut out: Out = (ptr::null_mut(), 0);
        let status = unsafe { call(self.raw, world.as_ptr(), level, x, y, &mut out.0, &mut out.1) };
        self.lib.lod_take_bytes(status, out)
    }

    pub fn candidates(&self, world: &str, level: i32) -> Result<String> {
        let world = CString::new(world)?;
        let mut out: Out = (ptr::null_mut(), 0);
        let status =
            unsafe { (self.fns.candidates)(self.raw, world.as_ptr(), level, &mut out.0, &mut out.1) };
        self.lib.lod_take(status, out)
    }

    fn run_pair(
        &self,
        call: impl FnOnce(*mut Out, *mut Out) -> i32,
    ) -> Result<LodRun> {
        let (mut report, mut ledger): (Out, Out) = ((ptr::null_mut(), 0), (ptr::null_mut(), 0));
        let status = call(&mut report, &mut ledger);
        let checked = self.lib.check_status(status);
        let (report, ledger) = unsafe {
            (
                self.lib.take_bytes(report.0, report.1),
                self.lib.take_bytes(ledger.0, ledger.1),
            )
        };
        checked?;
        Ok(LodRun {
            report: String::from_utf8_lossy(&report).into_owned(),
            ledger: String::from_utf8_lossy(&ledger).into_owned(),
        })
    }

    pub fn generate_scoped(
        &self,
        world: Option<&str>,
        ledger: &str,
        apply: bool,
        level_min: i32,
        level_max: i32,
        cancel: &AtomicI32,
    ) -> Result<LodRun> {
        let world = world.map(CString::new).transpose()?;
        let ledger = CString::new(ledger)?;
        let scope = RadicleLodScope {
            level_min,
            level_max,
            progress: None,
            user: ptr::null_mut(),
            cancel: cancel.as_ptr(),
        };
        self.run_pair(|report, kept| unsafe {
            (self.fns.generate_scoped)(
                self.raw,
                ledger.as_ptr(),
                i32::from(apply),
                world.as_ref().map_or(ptr::null(), |w| w.as_ptr()),
                &scope,
                &mut (*report).0,
                &mut (*report).1,
                &mut (*kept).0,
                &mut (*kept).1,
            )
        })
    }

    pub fn verify(&self, ledger: &str) -> Result<String> {
        let ledger = CString::new(ledger)?;
        let mut out: Out = (ptr::null_mut(), 0);
        let status = unsafe { (self.fns.verify)(self.raw, ledger.as_ptr(), &mut out.0, &mut out.1) };
        self.lib.lod_take(status, out)
    }

    pub fn verify_world(&self, world: &str, ledger: &str) -> Result<String> {
        let (world, ledger) = (CString::new(world)?, CString::new(ledger)?);
        let mut out: Out = (ptr::null_mut(), 0);
        let status = unsafe {
            (self.fns.verify_world)(self.raw, world.as_ptr(), ledger.as_ptr(), &mut out.0, &mut out.1)
        };
        self.lib.lod_take(status, out)
    }
}
