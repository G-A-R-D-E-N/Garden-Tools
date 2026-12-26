use std::ffi::{c_char, CString};
use std::ptr;

use crate::error::{RadicleError, Result};
use crate::graph_raw::GraphFns;
use crate::RadicleLibrary;

struct ImportArgs {
    imports: Option<CString>,
    _base: Vec<CString>,
    base_ptrs: Vec<*const c_char>,
}

impl ImportArgs {
    fn new(imports: Option<&str>, base_imports: &[String]) -> Result<Self> {
        let imports = imports
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(CString::new)
            .transpose()?;
        let base = base_imports
            .iter()
            .map(|s| CString::new(s.as_str()))
            .collect::<std::result::Result<Vec<_>, _>>()?;
        let base_ptrs = base.iter().map(|s| s.as_ptr()).collect();
        Ok(Self {
            imports,
            _base: base,
            base_ptrs,
        })
    }

    fn imports_ptr(&self) -> *const c_char {
        self.imports.as_ref().map_or(ptr::null(), |s| s.as_ptr())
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

impl RadicleLibrary {
    fn graph_fns(&self) -> Result<&GraphFns> {
        self.inner
            .graph
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_graph",
            })
    }

    fn take_graph_text(&self, status: i32, text: *mut u8, size: usize) -> Result<String> {
        let checked = self.check_status(status);
        let bytes = unsafe { self.take_bytes(text, size) };
        checked?;
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    pub fn supports_graph(&self) -> bool {
        self.inner.graph.is_some()
    }

    pub fn graph_core_palette(&self, imports: Option<&str>, base_imports: &[String]) -> Result<String> {
        let fns = self.graph_fns()?;
        let args = ImportArgs::new(imports, base_imports)?;
        let (mut text, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            (fns.core_palette_json)(
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut text,
                &mut size,
            )
        };
        self.take_graph_text(status, text, size)
    }

    pub fn graph_palette_search(
        &self,
        kind: &str,
        query: &str,
        script_filter: &str,
        limit: i32,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<String> {
        let fns = self.graph_fns()?;
        let args = ImportArgs::new(imports, base_imports)?;
        let (kind, query, filter) = (
            CString::new(kind)?,
            CString::new(query)?,
            CString::new(script_filter)?,
        );
        let (mut text, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            (fns.palette_search_json)(
                kind.as_ptr(),
                query.as_ptr(),
                filter.as_ptr(),
                limit,
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut text,
                &mut size,
            )
        };
        self.take_graph_text(status, text, size)
    }

    fn graph_text_call(
        &self,
        pick: impl FnOnce(&GraphFns) -> crate::graph_raw::FnGraphText,
        input: &str,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<String> {
        let fns = self.graph_fns()?;
        let call = pick(fns);
        let args = ImportArgs::new(imports, base_imports)?;
        let input = CString::new(input)?;
        let (mut text, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            call(
                input.as_ptr(),
                args.imports_ptr(),
                args.base_ptr(),
                args.base_count(),
                &mut text,
                &mut size,
            )
        };
        self.take_graph_text(status, text, size)
    }

    pub fn graph_describe_node(
        &self,
        node_type: &str,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<String> {
        self.graph_text_call(|f| f.describe_node_json, node_type, imports, base_imports)
    }

    pub fn graph_validate(
        &self,
        document_json: &str,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<String> {
        self.graph_text_call(|f| f.validate_json, document_json, imports, base_imports)
    }

    pub fn graph_load_script(
        &self,
        script_path: &str,
        imports: Option<&str>,
        base_imports: &[String],
    ) -> Result<String> {
        self.graph_text_call(|f| f.load_script_json, script_path, imports, base_imports)
    }

    pub fn graph_compile(
        &self,
        document_json: &str,
        output_folder: Option<&str>,
        imports: Option<&str>,
        source_only: bool,
        base_imports: &[String],
    ) -> Result<String> {
        let fns = self.graph_fns()?;
        let args = ImportArgs::new(imports, base_imports)?;
        let document = CString::new(document_json)?;
        let output = output_folder
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(CString::new)
            .transpose()?;
        let (mut text, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe {
            (fns.compile_json)(
                document.as_ptr(),
                output.as_ref().map_or(ptr::null(), |s| s.as_ptr()),
                args.imports_ptr(),
                i32::from(source_only),
                args.base_ptr(),
                args.base_count(),
                &mut text,
                &mut size,
            )
        };
        self.take_graph_text(status, text, size)
    }

    pub fn graph_document_load(&self, path: &str) -> Result<String> {
        let fns = self.graph_fns()?;
        let path = CString::new(path)?;
        let (mut text, mut size) = (ptr::null_mut(), 0usize);
        let status = unsafe { (fns.document_load)(path.as_ptr(), &mut text, &mut size) };
        self.take_graph_text(status, text, size)
    }

    pub fn graph_document_save(&self, document_json: &str, path: &str) -> Result<()> {
        let fns = self.graph_fns()?;
        let (document, path) = (CString::new(document_json)?, CString::new(path)?);
        let status = unsafe { (fns.document_save)(document.as_ptr(), path.as_ptr()) };
        self.check_status(status)
    }
}
