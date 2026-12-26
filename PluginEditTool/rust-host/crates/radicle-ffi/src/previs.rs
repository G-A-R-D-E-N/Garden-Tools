use std::ffi::{c_char, CStr, CString};
use std::ptr;

use crate::cell_edit::KeyArena;
use crate::cells::FormKeyData;
use crate::cells_raw::RadicleFormKey;
use crate::error::{RadicleError, Result};
use crate::previs_raw::{
    PrevisFns, PrevisPatchFns, RadiclePrevisCell, RadiclePrevisReport, RadiclePrevisSummary,
};
use crate::{EnvHandle, PluginHandle, RadicleLibrary};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PsgCompression {
    pub csg: Vec<u8>,
    pub rows: usize,
    pub chunks: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct CdxBuild {
    /// The whole .cdx to publish; empty when no cell got a row.
    pub cdx: Vec<u8>,
    pub report: String,
}

impl RadicleLibrary {
    pub fn previs_compress_psg(&self, psg: &[u8]) -> Result<PsgCompression> {
        let call = self
            .inner
            .previs
            .and_then(|fns| fns.compress_psg)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_previs_compress_psg",
            })?;
        let (mut rows, mut chunks) = (0usize, 0usize);
        let csg = self.out_bytes(|out, size| unsafe {
            call(psg.as_ptr(), psg.len(), out, size, &mut rows, &mut chunks)
        })?;
        Ok(PsgCompression { csg, rows, chunks })
    }
}

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct PrevisSummary {
    pub cells: usize,
    pub broken: usize,
    pub outdated: usize,
    pub skipped: usize,
    pub cdx_files: usize,
    pub cdx_rows: usize,
    pub csg_files: usize,
    pub csg_rows: usize,
    pub csg_chunks: usize,
    pub tome_files: usize,
    pub oc_nif_files: usize,
    pub problems: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PrevisIssue {
    pub code: String,
    pub detail: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PrevisCell {
    pub cell: String,
    pub plugin_index: usize,
    pub broken: bool,
    pub outdated: bool,
    pub skip_unsupported: bool,
    pub issues: Vec<PrevisIssue>,
    pub outdated_issues: Vec<PrevisIssue>,
    pub skips: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PrevisScan {
    pub summary: PrevisSummary,
    pub cells: Vec<PrevisCell>,
    pub problems: Vec<String>,
}

struct ReportGuard {
    raw: *mut RadiclePrevisReport,
    fns: PrevisFns,
}

impl Drop for ReportGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.fns.destroy)(self.raw) };
        }
    }
}

fn borrowed(text: *const c_char) -> String {
    if text.is_null() {
        String::new()
    } else {
        unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned()
    }
}

impl EnvHandle {
    pub fn previs_scan(&self, data_dir: &str) -> Result<PrevisScan> {
        let fns = self.previs_fns()?;
        let c_dir = CString::new(data_dir)?;
        let mut raw: *mut RadiclePrevisReport = ptr::null_mut();
        let status = unsafe { (fns.scan)(self.raw, c_dir.as_ptr(), &mut raw) };
        self.previs_read(fns, status, raw)
    }

    // Constraint: roots must be ordered highest priority first.
    pub fn previs_scan_roots(&self, roots: &[String]) -> Result<PrevisScan> {
        let fns = self.previs_fns()?;
        let scan = fns.scan_roots.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_previs_scan_roots",
        })?;
        let c_roots = roots
            .iter()
            .map(|root| CString::new(root.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let pointers: Vec<*const c_char> = c_roots.iter().map(|root| root.as_ptr()).collect();
        let mut raw: *mut RadiclePrevisReport = ptr::null_mut();
        let status = unsafe { scan(self.raw, pointers.as_ptr(), pointers.len(), &mut raw) };
        self.previs_read(fns, status, raw)
    }

    /// No `cells` means every patch CELL with XCRI. Writes no file.
    pub fn previs_build_cdx(&self, plugin: &str, cells: &[FormKeyData], options: &str) -> Result<CdxBuild> {
        let call = self.previs_fns()?.build_cdx.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_previs_build_cdx",
        })?;
        let mut arena = KeyArena::default();
        let keys = cells.iter().map(|cell| arena.key(cell)).collect::<Result<Vec<_>>>()?;
        let plugin = CString::new(plugin)?;
        let options = CString::new(options)?;
        let (mut json, mut json_size) = (ptr::null_mut(), 0usize);
        let cdx = self.lib.out_bytes(|out, size| unsafe {
            call(
                self.raw,
                plugin.as_ptr(),
                keys.as_ptr(),
                keys.len(),
                options.as_ptr(),
                out,
                size,
                &mut json,
                &mut json_size,
            )
        })?;
        let report = unsafe { self.lib.take_bytes(json, json_size) };
        Ok(CdxBuild {
            cdx,
            report: String::from_utf8_lossy(&report).into_owned(),
        })
    }

    fn previs_fns(&self) -> Result<PrevisFns> {
        self.lib
            .inner
            .previs
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_previs",
            })
    }

    fn previs_read(
        &self,
        fns: PrevisFns,
        status: i32,
        raw: *mut RadiclePrevisReport,
    ) -> Result<PrevisScan> {
        let guard = ReportGuard { raw, fns };
        self.lib.check_status(status)?;
        if raw.is_null() {
            return Err(RadicleError::UnsupportedCapability {
                capability: "radicle_previs_scan returned no report",
            });
        }

        let mut summary = RadiclePrevisSummary::default();
        self.lib
            .check_status(unsafe { (fns.summary)(raw, &mut summary) })?;
        let mut cells = Vec::with_capacity(summary.cells);
        for index in 0..summary.cells {
            cells.push(self.previs_cell(&guard, index)?);
        }
        let mut problems = Vec::with_capacity(summary.problem_count);
        for index in 0..summary.problem_count {
            let mut detail: *const c_char = ptr::null();
            self.lib
                .check_status(unsafe { (fns.problem)(raw, index, &mut detail) })?;
            problems.push(borrowed(detail));
        }
        Ok(PrevisScan {
            summary: PrevisSummary {
                cells: summary.cells,
                broken: summary.broken,
                outdated: summary.outdated,
                skipped: summary.skipped,
                cdx_files: summary.cdx_files,
                cdx_rows: summary.cdx_rows,
                csg_files: summary.csg_files,
                csg_rows: summary.csg_rows,
                csg_chunks: summary.csg_chunks,
                tome_files: summary.tome_files,
                oc_nif_files: summary.oc_nif_files,
                problems: summary.problem_count,
            },
            cells,
            problems,
        })
    }

    fn previs_cell(&self, guard: &ReportGuard, index: usize) -> Result<PrevisCell> {
        let fns = guard.fns;
        let mut cell = RadiclePrevisCell::default();
        self.lib
            .check_status(unsafe { (fns.cell)(guard.raw, index, &mut cell) })?;
        let issues = |getter: crate::previs_raw::FnPrevisReportIssue, count: usize| {
            (0..count)
                .map(|issue| {
                    let (mut code, mut detail) = (0i32, ptr::null());
                    self.lib
                        .check_status(unsafe { getter(guard.raw, index, issue, &mut code, &mut detail) })?;
                    Ok(PrevisIssue {
                        code: borrowed(unsafe { (fns.issue_name)(code) }),
                        detail: borrowed(detail),
                    })
                })
                .collect::<Result<Vec<_>>>()
        };
        let skips = (0..cell.skip_count)
            .map(|skip| {
                let mut detail: *const c_char = ptr::null();
                self.lib
                    .check_status(unsafe { (fns.skip)(guard.raw, index, skip, &mut detail) })?;
                Ok(borrowed(detail))
            })
            .collect::<Result<Vec<_>>>()?;
        Ok(PrevisCell {
            cell: format!("{:06X}:{}", cell.cell.local_id, borrowed(cell.cell.plugin)),
            plugin_index: cell.plugin_index,
            broken: cell.broken != 0,
            outdated: cell.outdated != 0,
            skip_unsupported: cell.skip_unsupported != 0,
            issues: issues(fns.issue, cell.issue_count)?,
            outdated_issues: issues(fns.outdated_issue, cell.outdated_issue_count)?,
            skips,
        })
    }
}

fn optional_cell(arena: &mut KeyArena, cell: Option<&FormKeyData>) -> Result<(i32, RadicleFormKey)> {
    Ok(match cell {
        Some(cell) => (1, arena.key(cell)?),
        None => (0, RadicleFormKey::default()),
    })
}

/// The patch-workflow calls. `options` is the JSON object documented in `c_api_previs.h`; replies are JSON text.
impl RadicleLibrary {
    fn previs_patch_fns(&self) -> Result<PrevisPatchFns> {
        self.inner
            .previs
            .and_then(|fns| fns.patch)
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_previs patch workflow",
            })
    }

    pub fn previs_bake_oc(&self, options: &str) -> Result<String> {
        let call = self.previs_patch_fns()?.bake_oc;
        let options = CString::new(options)?;
        self.out_string(|out, size| unsafe { call(options.as_ptr(), out, size) })
    }

    pub fn previs_write_container(&self, options: &str) -> Result<String> {
        let call = self.previs_patch_fns()?.write_container;
        let options = CString::new(options)?;
        self.out_string(|out, size| unsafe { call(options.as_ptr(), out, size) })
    }

    pub fn previs_resolve_oc_template(&self, cell: &FormKeyData, options: &str) -> Result<String> {
        let call = self.previs_patch_fns()?.resolve_oc_template;
        let mut arena = KeyArena::default();
        let key = arena.key(cell)?;
        let options = CString::new(options)?;
        self.out_string(|out, size| unsafe { call(key, options.as_ptr(), out, size) })
    }
}

impl EnvHandle {
    pub fn previs_plan(&self, cell: &FormKeyData, options: &str) -> Result<String> {
        let call = self.lib.previs_patch_fns()?.plan;
        let mut arena = KeyArena::default();
        let key = arena.key(cell)?;
        let options = CString::new(options)?;
        self.lib
            .out_string(|out, size| unsafe { call(self.raw, key, options.as_ptr(), out, size) })
    }

    /// `limit` 0 is Radicle's default row limit.
    pub fn previs_impact(&self, plugin: &str, cell: Option<&FormKeyData>, limit: usize) -> Result<String> {
        let call = self.lib.previs_patch_fns()?.impact;
        let mut arena = KeyArena::default();
        let (has_cell, key) = optional_cell(&mut arena, cell)?;
        let plugin = CString::new(plugin)?;
        self.lib
            .out_string(|out, size| unsafe { call(self.raw, plugin.as_ptr(), has_cell, key, limit, out, size) })
    }
}

impl PluginHandle {
    pub fn previs_generate(&mut self, env: &EnvHandle, cell: &FormKeyData, options: &str) -> Result<String> {
        self.lib.ensure_same_library(&env.lib)?;
        let call = self.lib.previs_patch_fns()?.generate;
        let mut arena = KeyArena::default();
        let key = arena.key(cell)?;
        let options = CString::new(options)?;
        self.lib.out_string(|out, size| unsafe {
            call(self.raw, env.raw, key, options.as_ptr(), ptr::null(), out, size)
        })
    }

    pub fn previs_stamp(&mut self, env: &EnvHandle, cell: &FormKeyData, options: &str) -> Result<String> {
        let call = self.lib.previs_patch_fns()?.stamp;
        self.previs_edit(call, env, cell, options)
    }

    pub fn previs_disable(&mut self, env: &EnvHandle, cell: &FormKeyData, options: &str) -> Result<String> {
        let call = self.lib.previs_patch_fns()?.disable;
        self.previs_edit(call, env, cell, options)
    }

    fn previs_edit(
        &mut self,
        call: crate::previs_raw::FnPrevisPatch,
        env: &EnvHandle,
        cell: &FormKeyData,
        options: &str,
    ) -> Result<String> {
        self.lib.ensure_same_library(&env.lib)?;
        let mut arena = KeyArena::default();
        let key = arena.key(cell)?;
        let options = CString::new(options)?;
        self.lib
            .out_string(|out, size| unsafe { call(self.raw, env.raw, key, options.as_ptr(), out, size) })
    }

    /// Duplicate references and identical overrides of this plugin, as JSON; changes nothing.
    pub fn previs_audit_cells(
        &self,
        env: &EnvHandle,
        cell: Option<&FormKeyData>,
        by_model: bool,
        limit: usize,
    ) -> Result<String> {
        self.lib.ensure_same_library(&env.lib)?;
        let fns = self.lib.previs_patch_fns()?;
        let mut arena = KeyArena::default();
        let (has_cell, key) = optional_cell(&mut arena, cell)?;
        let mut out: *mut c_char = ptr::null_mut();
        let status = unsafe {
            (fns.audit_cells)(self.raw, env.raw, has_cell, key, i32::from(by_model), limit, &mut out)
        };
        let text = borrowed(out);
        if !out.is_null() {
            unsafe { (fns.free_text)(out) };
        }
        self.lib.check_status(status)?;
        Ok(text)
    }

    /// Removes what `previs_audit_cells` lists; returns (duplicates, identical overrides).
    pub fn previs_apply_cell_audit(
        &mut self,
        env: &EnvHandle,
        cell: Option<&FormKeyData>,
        by_model: bool,
    ) -> Result<(usize, usize)> {
        self.lib.ensure_same_library(&env.lib)?;
        let call = self.lib.previs_patch_fns()?.apply_cell_audit;
        let mut arena = KeyArena::default();
        let (has_cell, key) = optional_cell(&mut arena, cell)?;
        let (mut duplicates, mut identical) = (0usize, 0usize);
        let status = unsafe {
            call(self.raw, env.raw, has_cell, key, i32::from(by_model), &mut duplicates, &mut identical)
        };
        self.lib.check_status(status)?;
        Ok((duplicates, identical))
    }
}
