use std::ffi::{c_char, c_void};

use libloading::Library;

use crate::cells_raw::RadicleFormKey;
use crate::raw::{RadicleEnv, RadiclePlugin};
use crate::try_load_sym;

#[repr(C)]
pub(crate) struct RadiclePrevisReport {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct RadiclePrevisSummary {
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
    pub problem_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub(crate) struct RadiclePrevisCell {
    pub cell: RadicleFormKey,
    pub plugin_index: usize,
    pub broken: i32,
    pub outdated: i32,
    pub skip_unsupported: i32,
    pub issue_count: usize,
    pub outdated_issue_count: usize,
    pub skip_count: usize,
}

pub(crate) type FnPrevisScan = unsafe extern "C" fn(
    env: *const RadicleEnv,
    data_dir: *const c_char,
    out_report: *mut *mut RadiclePrevisReport,
) -> i32;
pub(crate) type FnPrevisScanRoots = unsafe extern "C" fn(
    env: *const RadicleEnv,
    roots: *const *const c_char,
    root_count: usize,
    out_report: *mut *mut RadiclePrevisReport,
) -> i32;
pub(crate) type FnPrevisBuildCdx = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin_name: *const c_char,
    cells: *const RadicleFormKey,
    cell_count: usize,
    options_json: *const c_char,
    out_cdx: *mut *mut u8,
    out_cdx_size: *mut usize,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnPrevisCompressPsg = unsafe extern "C" fn(
    data: *const u8,
    size: usize,
    out_csg: *mut *mut u8,
    out_size: *mut usize,
    out_rows: *mut usize,
    out_chunks: *mut usize,
) -> i32;
pub(crate) type FnPrevisReportDestroy = unsafe extern "C" fn(report: *mut RadiclePrevisReport);
pub(crate) type FnPrevisReportSummary =
    unsafe extern "C" fn(report: *const RadiclePrevisReport, out: *mut RadiclePrevisSummary) -> i32;
pub(crate) type FnPrevisReportCell = unsafe extern "C" fn(
    report: *const RadiclePrevisReport,
    index: usize,
    out: *mut RadiclePrevisCell,
) -> i32;
pub(crate) type FnPrevisReportIssue = unsafe extern "C" fn(
    report: *const RadiclePrevisReport,
    cell_index: usize,
    issue_index: usize,
    out_code: *mut i32,
    out_detail: *mut *const c_char,
) -> i32;
pub(crate) type FnPrevisReportSkip = unsafe extern "C" fn(
    report: *const RadiclePrevisReport,
    cell_index: usize,
    skip_index: usize,
    out_detail: *mut *const c_char,
) -> i32;
pub(crate) type FnPrevisReportProblem = unsafe extern "C" fn(
    report: *const RadiclePrevisReport,
    index: usize,
    out_detail: *mut *const c_char,
) -> i32;
pub(crate) type FnPrevisIssueName = unsafe extern "C" fn(code: i32) -> *const c_char;

pub(crate) type FnPrevisGenerate = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    options_json: *const c_char,
    progress: *const c_void,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnPrevisPatch = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    options_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnPrevisPlan = unsafe extern "C" fn(
    env: *const RadicleEnv,
    cell: RadicleFormKey,
    options_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnPrevisOptions =
    unsafe extern "C" fn(options_json: *const c_char, out_json: *mut *mut u8, out_size: *mut usize) -> i32;
pub(crate) type FnPrevisResolve = unsafe extern "C" fn(
    cell: RadicleFormKey,
    options_json: *const c_char,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnPrevisImpact = unsafe extern "C" fn(
    env: *const RadicleEnv,
    plugin_name: *const c_char,
    has_cell: i32,
    cell: RadicleFormKey,
    row_limit: usize,
    out_json: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnAuditCells = unsafe extern "C" fn(
    plugin: *const RadiclePlugin,
    env: *const RadicleEnv,
    has_cell: i32,
    cell: RadicleFormKey,
    by_model: i32,
    row_limit: usize,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnApplyCellAudit = unsafe extern "C" fn(
    patch: *mut RadiclePlugin,
    env: *const RadicleEnv,
    has_cell: i32,
    cell: RadicleFormKey,
    by_model: i32,
    out_duplicates: *mut usize,
    out_identical: *mut usize,
) -> i32;

#[derive(Clone, Copy)]
pub(crate) struct PrevisPatchFns {
    pub generate: FnPrevisGenerate,
    pub stamp: FnPrevisPatch,
    pub disable: FnPrevisPatch,
    pub plan: FnPrevisPlan,
    pub bake_oc: FnPrevisOptions,
    pub write_container: FnPrevisOptions,
    pub resolve_oc_template: FnPrevisResolve,
    pub impact: FnPrevisImpact,
    pub audit_cells: FnAuditCells,
    pub apply_cell_audit: FnApplyCellAudit,
    pub free_text: unsafe extern "C" fn(text: *mut c_char),
}

impl PrevisPatchFns {
    fn load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                generate: try_load_sym(library, "radicle_previs_generate")?,
                stamp: try_load_sym(library, "radicle_previs_stamp")?,
                disable: try_load_sym(library, "radicle_previs_disable")?,
                plan: try_load_sym(library, "radicle_previs_plan_json")?,
                bake_oc: try_load_sym(library, "radicle_previs_bake_oc")?,
                write_container: try_load_sym(library, "radicle_previs_write_container")?,
                resolve_oc_template: try_load_sym(library, "radicle_previs_resolve_oc_template")?,
                impact: try_load_sym(library, "radicle_previs_impact_json")?,
                audit_cells: try_load_sym(library, "radicle_plugin_audit_cells")?,
                apply_cell_audit: try_load_sym(library, "radicle_plugin_apply_cell_audit")?,
                free_text: try_load_sym(library, "radicle_free_text")?,
            })
        }
    }
}

#[derive(Clone, Copy)]
pub(crate) struct PrevisFns {
    pub patch: Option<PrevisPatchFns>,
    pub scan: FnPrevisScan,
    pub scan_roots: Option<FnPrevisScanRoots>,
    pub compress_psg: Option<FnPrevisCompressPsg>,
    pub build_cdx: Option<FnPrevisBuildCdx>,
    pub destroy: FnPrevisReportDestroy,
    pub summary: FnPrevisReportSummary,
    pub cell: FnPrevisReportCell,
    pub issue: FnPrevisReportIssue,
    pub outdated_issue: FnPrevisReportIssue,
    pub skip: FnPrevisReportSkip,
    pub problem: FnPrevisReportProblem,
    pub issue_name: FnPrevisIssueName,
}

impl PrevisFns {
    pub(crate) fn load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                patch: PrevisPatchFns::load(library),
                scan: try_load_sym(library, "radicle_previs_scan")?,
                scan_roots: try_load_sym(library, "radicle_previs_scan_roots"),
                compress_psg: try_load_sym(library, "radicle_previs_compress_psg"),
                build_cdx: try_load_sym(library, "radicle_previs_build_cdx"),
                destroy: try_load_sym(library, "radicle_previs_report_destroy")?,
                summary: try_load_sym(library, "radicle_previs_report_summary")?,
                cell: try_load_sym(library, "radicle_previs_report_cell")?,
                issue: try_load_sym(library, "radicle_previs_report_issue")?,
                outdated_issue: try_load_sym(library, "radicle_previs_report_outdated_issue")?,
                skip: try_load_sym(library, "radicle_previs_report_skip")?,
                problem: try_load_sym(library, "radicle_previs_report_problem")?,
                issue_name: try_load_sym(library, "radicle_previs_issue_name")?,
            })
        }
    }
}
