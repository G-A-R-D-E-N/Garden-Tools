use std::ffi::{c_char, CString};
use std::ptr;

use libloading::Library;

use crate::error::{RadicleError, Result};
use crate::papyrus_analysis_raw as ar;
use crate::{try_load_sym, RadicleLibrary};

pub(crate) struct PapyrusAnalysisFns {
    analyze: Option<ar::FnPapyrusAnalyze>,
    symbol_at: Option<ar::FnPapyrusAtOffset>,
    completion: Option<ar::FnPapyrusAtOffset>,
    signature_help: Option<ar::FnPapyrusAtOffset>,
    check_text: Option<ar::FnPapyrusAtOffset>,
    references: Option<ar::FnPapyrusAtOffset>,
    rename: Option<ar::FnPapyrusRename>,
    check: Option<ar::FnPapyrusCheck>,
    workspace_symbols: Option<ar::FnPapyrusWorkspaceSymbols>,
    compile_path: Option<ar::FnPapyrusCompilePath>,
    source_summary: Option<ar::FnPapyrusSourceSummary>,
}

impl PapyrusAnalysisFns {
    pub(crate) fn load(library: &Library) -> Self {
        unsafe {
            Self {
                analyze: try_load_sym(library, "radicle_papyrus_analyze_json"),
                symbol_at: try_load_sym(library, "radicle_papyrus_symbol_at_json"),
                completion: try_load_sym(library, "radicle_papyrus_completion_json"),
                signature_help: try_load_sym(library, "radicle_papyrus_signature_help_json"),
                check_text: try_load_sym(library, "radicle_papyrus_check_text_json"),
                references: try_load_sym(library, "radicle_papyrus_references_json"),
                rename: try_load_sym(library, "radicle_papyrus_rename_json"),
                check: try_load_sym(library, "radicle_papyrus_check"),
                workspace_symbols: try_load_sym(library, "radicle_papyrus_workspace_symbols_json"),
                compile_path: try_load_sym(library, "radicle_papyrus_compile_path"),
                source_summary: try_load_sym(library, "radicle_papyrus_source_summary"),
            }
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum PapyrusOffsetQuery {
    SymbolAt,
    Completion,
    SignatureHelp,
    References,
    CheckText,
}

impl PapyrusOffsetQuery {
    fn symbol(self) -> &'static str {
        match self {
            Self::SymbolAt => "radicle_papyrus_symbol_at_json",
            Self::Completion => "radicle_papyrus_completion_json",
            Self::SignatureHelp => "radicle_papyrus_signature_help_json",
            Self::References => "radicle_papyrus_references_json",
            Self::CheckText => "radicle_papyrus_check_text_json",
        }
    }
}

#[derive(Debug, Clone, Copy, Default)]
pub struct PapyrusImports<'a> {
    pub imports: Option<&'a str>,
    pub base_imports: &'a [String],
}

#[derive(Debug, Clone, Copy, Default)]
pub struct PapyrusCompileOptions<'a> {
    pub output_path: Option<&'a str>,
    pub release: bool,
    pub no_debug_info: bool,
    pub flag_file: Option<&'a str>,
}

struct ImportArgs {
    imports: Option<CString>,
    _base_owned: Vec<CString>,
    base_ptrs: Vec<*const c_char>,
}

impl ImportArgs {
    fn new(ctx: PapyrusImports<'_>) -> Result<Self> {
        let imports = opt_cstring(ctx.imports)?;
        let base_owned = ctx
            .base_imports
            .iter()
            .filter(|s| !s.trim().is_empty())
            .map(|s| CString::new(s.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let base_ptrs = base_owned.iter().map(|c| c.as_ptr()).collect();
        Ok(Self {
            imports,
            _base_owned: base_owned,
            base_ptrs,
        })
    }

    fn imports_ptr(&self) -> *const c_char {
        cstr_ptr(&self.imports)
    }

    fn base_ptr(&self) -> *const *const c_char {
        if self.base_ptrs.is_empty() {
            ptr::null()
        } else {
            self.base_ptrs.as_ptr()
        }
    }

    fn base_count(&self) -> usize {
        self.base_ptrs.len()
    }
}

fn opt_cstring(value: Option<&str>) -> Result<Option<CString>> {
    value
        .filter(|s| !s.trim().is_empty())
        .map(CString::new)
        .transpose()
        .map_err(RadicleError::from)
}

fn cstr_ptr(value: &Option<CString>) -> *const c_char {
    value.as_ref().map_or(ptr::null(), |c| c.as_ptr())
}

fn need<T: Copy>(func: Option<T>, capability: &'static str) -> Result<T> {
    func.ok_or(RadicleError::UnsupportedCapability { capability })
}

fn text_ptr(text: &str) -> *const u8 {
    text.as_ptr()
}

impl RadicleLibrary {
    unsafe fn finish_text(&self, status: i32, out: *mut u8, size: usize) -> Result<String> {
        let bytes = self.take_bytes(out, size);
        self.check_status(status)?;
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    pub fn papyrus_analyze_json(&self, text: &str, file_path: Option<&str>) -> Result<String> {
        let f = need(self.inner.papyrus_analysis.analyze, "radicle_papyrus_analyze_json")?;
        let path = opt_cstring(file_path)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe { f(text_ptr(text), text.len(), cstr_ptr(&path), &mut out, &mut size) };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_query_at(
        &self,
        query: PapyrusOffsetQuery,
        text: &str,
        file_path: Option<&str>,
        offset_or_revision: i32,
        ctx: PapyrusImports<'_>,
    ) -> Result<String> {
        let fns = &self.inner.papyrus_analysis;
        let slot = match query {
            PapyrusOffsetQuery::SymbolAt => fns.symbol_at,
            PapyrusOffsetQuery::Completion => fns.completion,
            PapyrusOffsetQuery::SignatureHelp => fns.signature_help,
            PapyrusOffsetQuery::References => fns.references,
            PapyrusOffsetQuery::CheckText => fns.check_text,
        };
        let f = need(slot, query.symbol())?;
        let path = opt_cstring(file_path)?;
        let args = ImportArgs::new(ctx)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe {
            f(
                text_ptr(text),
                text.len(),
                cstr_ptr(&path),
                offset_or_revision,
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut out,
                &mut size,
            )
        };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_rename_json(
        &self,
        text: &str,
        file_path: Option<&str>,
        offset: i32,
        new_name: &str,
        ctx: PapyrusImports<'_>,
    ) -> Result<String> {
        let f = need(self.inner.papyrus_analysis.rename, "radicle_papyrus_rename_json")?;
        let path = opt_cstring(file_path)?;
        let name = CString::new(new_name)?;
        let args = ImportArgs::new(ctx)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe {
            f(
                text_ptr(text),
                text.len(),
                cstr_ptr(&path),
                offset,
                name.as_ptr(),
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut out,
                &mut size,
            )
        };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_check(&self, source: &str, semantic: bool, ctx: PapyrusImports<'_>) -> Result<String> {
        let f = need(self.inner.papyrus_analysis.check, "radicle_papyrus_check")?;
        let src = CString::new(source)?;
        let args = ImportArgs::new(ctx)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe {
            f(
                src.as_ptr(),
                i32::from(semantic),
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut out,
                &mut size,
            )
        };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_workspace_symbols(
        &self,
        query: &str,
        limit: i32,
        ctx: PapyrusImports<'_>,
    ) -> Result<String> {
        let f = need(
            self.inner.papyrus_analysis.workspace_symbols,
            "radicle_papyrus_workspace_symbols_json",
        )?;
        let q = CString::new(query)?;
        let args = ImportArgs::new(ctx)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe {
            f(
                q.as_ptr(),
                limit,
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut out,
                &mut size,
            )
        };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_compile_path(
        &self,
        source: &str,
        options: PapyrusCompileOptions<'_>,
        ctx: PapyrusImports<'_>,
    ) -> Result<String> {
        let f = need(self.inner.papyrus_analysis.compile_path, "radicle_papyrus_compile_path")?;
        let src = CString::new(source)?;
        let output = opt_cstring(options.output_path)?;
        let flags = opt_cstring(options.flag_file)?;
        let args = ImportArgs::new(ctx)?;
        let mut out: *mut u8 = ptr::null_mut();
        let mut size = 0usize;
        let status = unsafe {
            f(
                src.as_ptr(),
                cstr_ptr(&output),
                args.imports_ptr(),
                i32::from(options.release),
                i32::from(options.no_debug_info),
                cstr_ptr(&flags),
                args.base_ptr(),
                args.base_count(),
                &mut out,
                &mut size,
            )
        };
        unsafe { self.finish_text(status, out, size) }
    }

    pub fn papyrus_source_summary(&self, source: &str) -> Result<Vec<String>> {
        let f = need(self.inner.papyrus_analysis.source_summary, "radicle_papyrus_source_summary")?;
        let mut rows: *mut *mut c_char = ptr::null_mut();
        let mut count = 0usize;
        let status = unsafe { f(text_ptr(source), source.len(), &mut rows, &mut count) };
        let out = unsafe { self.take_string_array(rows, count) };
        self.check_status(status)?;
        Ok(out)
    }

    pub fn supports_papyrus_analysis(&self) -> bool {
        let a = &self.inner.papyrus_analysis;
        a.analyze.is_some() && a.symbol_at.is_some() && a.check_text.is_some() && a.check.is_some()
    }
}
