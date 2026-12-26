use std::ffi::c_char;

pub type FnPapyrusAnalyze = unsafe extern "C" fn(
    text: *const u8,
    size: usize,
    file_path: *const c_char,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusAtOffset = unsafe extern "C" fn(
    text: *const u8,
    size: usize,
    file_path: *const c_char,
    offset_or_revision: i32,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusRename = unsafe extern "C" fn(
    text: *const u8,
    size: usize,
    file_path: *const c_char,
    offset: i32,
    new_name: *const c_char,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusCheck = unsafe extern "C" fn(
    source: *const c_char,
    semantic: i32,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusWorkspaceSymbols = unsafe extern "C" fn(
    query: *const c_char,
    limit: i32,
    imports: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusCompilePath = unsafe extern "C" fn(
    source: *const c_char,
    output_path: *const c_char,
    imports: *const c_char,
    release: i32,
    no_debug_info: i32,
    flag_file: *const c_char,
    base_imports: *const *const c_char,
    base_count: usize,
    out_text: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub type FnPapyrusSourceSummary = unsafe extern "C" fn(
    source: *const u8,
    size: usize,
    out_rows: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;
