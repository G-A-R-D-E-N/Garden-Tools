use std::ffi::c_char;

use libloading::Library;

use crate::try_load_sym;

pub(crate) type FnGraphText = unsafe extern "C" fn(
    text: *const c_char,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnGraphCorePalette = unsafe extern "C" fn(
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnGraphPaletteSearch = unsafe extern "C" fn(
    kind: *const c_char,
    query: *const c_char,
    script_filter: *const c_char,
    limit: i32,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnGraphCompileJson = unsafe extern "C" fn(
    document_json: *const c_char,
    output_path: *const c_char,
    imports: *const c_char,
    source_only: i32,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnGraphDocumentLoad =
    unsafe extern "C" fn(path: *const c_char, out_text: *mut *mut u8, out_size: *mut usize) -> i32;
pub(crate) type FnGraphDocumentSave =
    unsafe extern "C" fn(document_json: *const c_char, path: *const c_char) -> i32;

#[derive(Clone, Copy)]
pub(crate) struct GraphFns {
    pub core_palette_json: FnGraphCorePalette,
    pub palette_search_json: FnGraphPaletteSearch,
    pub describe_node_json: FnGraphText,
    pub validate_json: FnGraphText,
    pub compile_json: FnGraphCompileJson,
    pub load_script_json: FnGraphText,
    pub document_load: FnGraphDocumentLoad,
    pub document_save: FnGraphDocumentSave,
}

impl GraphFns {
    pub(crate) fn load(library: &Library) -> Option<Self> {
        unsafe {
            Some(Self {
                core_palette_json: try_load_sym(library, "radicle_graph_core_palette_json")?,
                palette_search_json: try_load_sym(library, "radicle_graph_palette_search_json")?,
                describe_node_json: try_load_sym(library, "radicle_graph_describe_node_json")?,
                validate_json: try_load_sym(library, "radicle_graph_validate_json")?,
                compile_json: try_load_sym(library, "radicle_graph_compile_json")?,
                load_script_json: try_load_sym(library, "radicle_graph_load_script_json")?,
                document_load: try_load_sym(library, "radicle_graph_document_load")?,
                document_save: try_load_sym(library, "radicle_graph_document_save")?,
            })
        }
    }
}
