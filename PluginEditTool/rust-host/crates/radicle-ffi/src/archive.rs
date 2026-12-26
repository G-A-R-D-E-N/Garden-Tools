use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

pub(crate) use crate::archive_raw::ArchiveFns;
use crate::archive_raw::{
    FnBa2PackDestroy, RadicleBa2Edit, RadicleBa2Identical, RadicleBa2IdenticalGroup,
    RadicleBa2Pack, RadicleBa2PackFile, RadicleBa2PackOptions, RadicleBa2PackPart,
    RadicleBa2Summary,
};
use crate::assets_raw::{
    FnBa2Close, FnBa2Extract, FnBa2Find, FnBa2GetEntry, FnBa2GetInfo, RadicleBa2, RadicleBa2EntryInfo,
    RadicleBa2Info,
};
use crate::{path_to_cstring, PluginHandle, RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Ba2Compression {
    Auto = 0,
    Stored = 1,
    Deflate = 2,
}

#[derive(Debug, Clone)]
pub struct Ba2PackInput {
    pub path: String,
    pub data: Vec<u8>,
    pub compression: Ba2Compression,
}

#[derive(Debug, Clone)]
pub struct Ba2EditInput {
    pub path: String,
    pub data: Vec<u8>,
    pub remove: bool,
    pub compression: Ba2Compression,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Ba2PackOptions {
    pub textures: bool,
    pub version: u32,
    pub compress: bool,
    pub share_data: bool,
    pub split_bytes: u64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2PackedPart {
    pub bytes: Vec<u8>,
    pub file_count: usize,
    pub shared_chunks: usize,
    pub shared_bytes: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Ba2RewriteOutcome {
    pub from_version: u32,
    pub entry_count: usize,
    pub bytes_written: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2Entry {
    pub path: String,
    pub unpacked_size: u64,
    pub chunk_count: usize,
    pub width: u16,
    pub height: u16,
    pub mip_count: u8,
    pub dxgi_format: u8,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Ba2Summary {
    pub textures: bool,
    pub version: u32,
    pub has_name_table: bool,
    pub file_size: u64,
    pub entry_count: usize,
    pub chunk_count: usize,
    pub compressed_chunks: usize,
    pub stored_chunks: usize,
    pub shared_chunks: usize,
    pub shared_bytes: u64,
    pub packed_bytes: u64,
    pub unpacked_bytes: u64,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2IdenticalGroup {
    pub size: u64,
    pub entries: Vec<usize>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2IntegrityFinding {
    pub code: String,
    pub severity: String,
    pub path: String,
    pub message: String,
    pub raw_row: String,
}

/// Parse one TSV row from `radicle_archive_check_integrity` (same 8-column layout as
/// `radicle_env_check_errors`: code, severity, plugin/path, record, subrecord, offset, target, message).
pub fn parse_ba2_integrity_row(row: &str) -> Ba2IntegrityFinding {
    let cols: Vec<&str> = row.splitn(8, '\t').collect();
    if cols.len() < 8 {
        return Ba2IntegrityFinding {
            code: "ba2_integrity".to_string(),
            severity: "error".to_string(),
            path: String::new(),
            message: row.trim().to_string(),
            raw_row: row.to_string(),
        };
    }
    let col = |i: usize| cols[i].trim().to_string();
    let code = {
        let c = col(0);
        if c.is_empty() {
            "ba2_integrity".to_string()
        } else {
            c
        }
    };
    let severity = {
        let s = col(1);
        if s.is_empty() {
            "error".to_string()
        } else {
            s
        }
    };
    Ba2IntegrityFinding {
        code,
        severity,
        path: col(2),
        message: col(7),
        raw_row: row.to_string(),
    }
}

struct PackGuard {
    raw: *mut RadicleBa2Pack,
    destroy: FnBa2PackDestroy,
}

impl Drop for PackGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

pub struct Ba2Reader {
    lib: RadicleLibrary,
    raw: *mut RadicleBa2,
    close: FnBa2Close,
    get_info: FnBa2GetInfo,
    get_entry: FnBa2GetEntry,
    extract: FnBa2Extract,
    find: Option<FnBa2Find>,
    entry_count: usize,
}

impl Drop for Ba2Reader {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.close)(self.raw) };
            self.raw = ptr::null_mut();
        }
    }
}

impl Ba2Reader {
    pub fn entry_count(&self) -> usize {
        self.entry_count
    }

    pub fn entry(&self, index: usize) -> Result<Ba2Entry> {
        let mut info = RadicleBa2EntryInfo::default();
        self.lib
            .check_status(unsafe { (self.get_entry)(self.raw, index, &mut info) })?;
        let path = if info.path.is_null() {
            String::new()
        } else {
            unsafe { CStr::from_ptr(info.path) }
                .to_string_lossy()
                .into_owned()
        };
        Ok(Ba2Entry {
            path,
            unpacked_size: info.unpacked_size,
            chunk_count: info.chunk_count,
            width: info.width,
            height: info.height,
            mip_count: info.mip_count,
            dxgi_format: info.dxgi_format,
        })
    }

    pub fn find(&self, path: &str) -> Result<Option<usize>> {
        let find = self.find.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_ba2_find",
        })?;
        let c_path = CString::new(path)?;
        let mut index: usize = 0;
        let status = unsafe { find(self.raw, c_path.as_ptr(), &mut index) };
        if crate::RadicleStatus::from_raw(status) == crate::RadicleStatus::NotFound {
            return Ok(None);
        }
        self.lib.check_status(status)?;
        Ok(Some(index))
    }

    pub fn extract(&self, index: usize) -> Result<Vec<u8>> {
        let mut out_ptr: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        let status = unsafe { (self.extract)(self.raw, index, &mut out_ptr, &mut out_size) };
        self.lib.check_status(status)?;
        Ok(unsafe { self.lib.take_bytes(out_ptr, out_size) })
    }

    pub fn summary(&self) -> Result<Ba2Summary> {
        let fns = self.lib.archive_ops()?;
        let mut raw = RadicleBa2Summary::default();
        self.lib
            .check_status(unsafe { (fns.get_summary)(self.raw, &mut raw) })?;
        Ok(Ba2Summary {
            textures: raw.kind == 1,
            version: raw.version,
            has_name_table: raw.has_name_table != 0,
            file_size: raw.file_size,
            entry_count: raw.entry_count,
            chunk_count: raw.chunk_count,
            compressed_chunks: raw.compressed_chunks,
            stored_chunks: raw.stored_chunks,
            shared_chunks: raw.shared_chunks,
            shared_bytes: raw.shared_bytes,
            packed_bytes: raw.packed_bytes,
            unpacked_bytes: raw.unpacked_bytes,
        })
    }

    pub fn find_identical(&self) -> Result<Vec<Ba2IdenticalGroup>> {
        let fns = self.lib.archive_ops()?;
        let mut raw: *mut RadicleBa2Identical = ptr::null_mut();
        self.lib
            .check_status(unsafe { (fns.find_identical)(self.raw, &mut raw) })?;
        if raw.is_null() {
            return Ok(Vec::new());
        }
        let count = unsafe { (fns.identical_count)(raw) };
        let mut groups = Vec::with_capacity(count);
        let mut failure = None;
        for index in 0..count {
            let mut group = RadicleBa2IdenticalGroup::default();
            let status = unsafe { (fns.identical_get)(raw, index, &mut group) };
            if let Err(err) = self.lib.check_status(status) {
                failure = Some(err);
                break;
            }
            let entries = if group.entries.is_null() || group.entry_count == 0 {
                Vec::new()
            } else {
                unsafe { std::slice::from_raw_parts(group.entries, group.entry_count) }.to_vec()
            };
            groups.push(Ba2IdenticalGroup {
                size: group.size,
                entries,
            });
        }
        unsafe { (fns.identical_destroy)(raw) };
        match failure {
            Some(err) => Err(err),
            None => Ok(groups),
        }
    }
}

impl RadicleLibrary {
    pub(crate) fn archive_ops(&self) -> Result<&ArchiveFns> {
        self.inner
            .archive_pack
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_ba2_pack_files",
            })
    }

    pub fn ba2_open(&self, archive_path: &Path) -> Result<Ba2Reader> {
        let read = self.assets_fns().archive.as_ref();
        let (open, close, get_info, get_entry, extract) = match read.map(|f| {
            (
                f.ba2_open,
                f.ba2_close,
                f.ba2_get_info,
                f.ba2_get_entry,
                f.ba2_extract,
            )
        }) {
            Some((Some(a), Some(b), Some(c), Some(d), Some(e))) => (a, b, c, d, e),
            _ => {
                return Err(RadicleError::UnsupportedCapability {
                    capability: "radicle_ba2_open",
                })
            }
        };
        let c_path = path_to_cstring(archive_path)?;
        let mut raw: *mut RadicleBa2 = ptr::null_mut();
        self.check_status(unsafe { open(c_path.as_ptr(), &mut raw) })?;
        let mut reader = Ba2Reader {
            lib: self.clone(),
            raw,
            close,
            get_info,
            get_entry,
            extract,
            find: read.and_then(|f| f.ba2_find),
            entry_count: 0,
        };
        let mut info = RadicleBa2Info {
            kind: 0,
            version: 0,
            has_name_table: 0,
            entry_count: 0,
        };
        self.check_status(unsafe { (reader.get_info)(reader.raw, &mut info) })?;
        reader.entry_count = info.entry_count;
        Ok(reader)
    }

    pub fn ba2_path_should_compress(&self, path: &str) -> Result<bool> {
        let fns = self.archive_ops()?;
        let c_path = CString::new(path)?;
        let mut out: i32 = 0;
        self.check_status(unsafe { (fns.path_should_compress)(c_path.as_ptr(), &mut out) })?;
        Ok(out != 0)
    }

    pub fn ba2_rewrite_version(
        &self,
        source: &Path,
        output: &Path,
        version: u32,
        overwrite: bool,
    ) -> Result<Ba2RewriteOutcome> {
        let fns = self.archive_ops()?;
        let c_source = path_to_cstring(source)?;
        let c_output = path_to_cstring(output)?;
        let mut from_version: u32 = 0;
        let mut entry_count: usize = 0;
        let mut bytes_written: usize = 0;
        let status = unsafe {
            (fns.rewrite_version)(
                c_source.as_ptr(),
                c_output.as_ptr(),
                version,
                i32::from(overwrite),
                &mut from_version,
                &mut entry_count,
                &mut bytes_written,
            )
        };
        self.check_status(status)?;
        Ok(Ba2RewriteOutcome {
            from_version,
            entry_count,
            bytes_written,
        })
    }

    pub fn ba2_pack_files(
        &self,
        files: &[Ba2PackInput],
        options: &Ba2PackOptions,
    ) -> Result<Vec<Ba2PackedPart>> {
        let fns = self.archive_ops()?;
        let c_paths: Vec<CString> = files
            .iter()
            .map(|f| CString::new(f.path.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let raw_files: Vec<RadicleBa2PackFile> = files
            .iter()
            .zip(&c_paths)
            .map(|(f, p)| RadicleBa2PackFile {
                path: p.as_ptr(),
                data: f.data.as_ptr(),
                size: f.data.len(),
                compression: f.compression as i32,
            })
            .collect();
        let raw_options = pack_options(options);
        let mut pack: *mut RadicleBa2Pack = ptr::null_mut();
        let status = unsafe {
            (fns.pack_files)(raw_files.as_ptr(), raw_files.len(), &raw_options, &mut pack)
        };
        self.check_status(status)?;
        self.take_pack(fns, pack)
    }

    pub fn ba2_repack(
        &self,
        source: &Path,
        edits: &[Ba2EditInput],
        options: &Ba2PackOptions,
    ) -> Result<Vec<Ba2PackedPart>> {
        let fns = self.archive_ops()?;
        let c_source = path_to_cstring(source)?;
        let c_paths: Vec<CString> = edits
            .iter()
            .map(|e| CString::new(e.path.as_str()))
            .collect::<std::result::Result<_, _>>()?;
        let raw_edits: Vec<RadicleBa2Edit> = edits
            .iter()
            .zip(&c_paths)
            .map(|(e, p)| RadicleBa2Edit {
                path: p.as_ptr(),
                data: e.data.as_ptr(),
                size: e.data.len(),
                remove: i32::from(e.remove),
                compression: e.compression as i32,
            })
            .collect();
        let raw_options = pack_options(options);
        let mut pack: *mut RadicleBa2Pack = ptr::null_mut();
        let status = unsafe {
            (fns.repack)(
                c_source.as_ptr(),
                raw_edits.as_ptr(),
                raw_edits.len(),
                &raw_options,
                &mut pack,
            )
        };
        self.check_status(status)?;
        self.take_pack(fns, pack)
    }

    /// `radicle_asset_optimize_folder`: the request and report shapes are documented in `c_api_archive_ops.h`.
    pub fn asset_optimize_folder(&self, request_json: &str) -> Result<String> {
        let optimize = self
            .archive_ops()?
            .optimize_folder
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_asset_optimize_folder",
            })?;
        let request = CString::new(request_json)?;
        self.out_string(|out, size| unsafe { optimize(request.as_ptr(), out, size) })
    }

    /// `radicle_asset_pbr_upgrade`: the request and report shapes are documented in `c_api_archive_ops.h`.
    pub fn asset_pbr_upgrade(&self, request_json: &str) -> Result<String> {
        let upgrade = self
            .archive_ops()?
            .pbr_upgrade
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_asset_pbr_upgrade",
            })?;
        let request = CString::new(request_json)?;
        self.out_string(|out, size| unsafe { upgrade(request.as_ptr(), out, size) })
    }

    /// `radicle_asset_collect_plugin`: the request and report shapes are documented in `c_api_archive_ops.h`.
    pub fn asset_collect_plugin(&self, plugin: &PluginHandle, request_json: &str) -> Result<String> {
        let collect = self
            .archive_ops()?
            .collect_plugin
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_asset_collect_plugin",
            })?;
        let request = CString::new(request_json)?;
        self.out_string(|out, size| unsafe { collect(plugin.raw, request.as_ptr(), out, size) })
    }

    pub fn archive_check_integrity_raw(&self, archive_paths: &[&Path]) -> Result<Vec<String>> {
        if archive_paths.is_empty() {
            return Ok(Vec::new());
        }
        let fns = self.archive_ops()?;
        let check_fn = fns
            .check_integrity
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_archive_check_integrity",
            })?;
        let c_paths: Vec<CString> = archive_paths
            .iter()
            .map(|p| path_to_cstring(p))
            .collect::<Result<_>>()?;
        let raw_ptrs: Vec<*const c_char> = c_paths.iter().map(|s| s.as_ptr()).collect();
        let mut out_strings: *mut *mut c_char = ptr::null_mut();
        let mut out_count: usize = 0;
        let status = unsafe {
            check_fn(
                raw_ptrs.as_ptr(),
                raw_ptrs.len(),
                &mut out_strings,
                &mut out_count,
            )
        };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(out_strings, out_count) })
    }

    pub fn archive_check_integrity(
        &self,
        archive_paths: &[&Path],
    ) -> Result<Vec<Ba2IntegrityFinding>> {
        let rows = self.archive_check_integrity_raw(archive_paths)?;
        Ok(rows.iter().map(|r| parse_ba2_integrity_row(r)).collect())
    }

    fn take_pack(&self, fns: &ArchiveFns, pack: *mut RadicleBa2Pack) -> Result<Vec<Ba2PackedPart>> {
        let guard = PackGuard {
            raw: pack,
            destroy: fns.pack_destroy,
        };
        if guard.raw.is_null() {
            return Ok(Vec::new());
        }
        let count = unsafe { (fns.pack_part_count)(guard.raw) };
        let mut parts = Vec::with_capacity(count);
        for index in 0..count {
            let mut part = RadicleBa2PackPart::default();
            self.check_status(unsafe { (fns.pack_get_part)(guard.raw, index, &mut part) })?;
            let bytes = if part.bytes.is_null() || part.size == 0 {
                Vec::new()
            } else {
                unsafe { std::slice::from_raw_parts(part.bytes, part.size) }.to_vec()
            };
            parts.push(Ba2PackedPart {
                bytes,
                file_count: part.file_count,
                shared_chunks: part.shared_chunks,
                shared_bytes: part.shared_bytes,
            });
        }
        Ok(parts)
    }
}

fn pack_options(options: &Ba2PackOptions) -> RadicleBa2PackOptions {
    RadicleBa2PackOptions {
        kind: i32::from(options.textures),
        version: options.version,
        compress: i32::from(options.compress),
        share_data: i32::from(options.share_data),
        split_bytes: options.split_bytes,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_radicle_ba2_integrity_tsv_row() {
        let row = "ba2_integrity\terror\tC:\\Data\\Broken - Main.ba2\t\t\t0\t\tentry 3 runs past EOF (offset 4096 + size 2048 > file size 5000)";
        let parsed = parse_ba2_integrity_row(row);
        assert_eq!(parsed.code, "ba2_integrity");
        assert_eq!(parsed.severity, "error");
        assert_eq!(parsed.path, "C:\\Data\\Broken - Main.ba2");
        assert_eq!(
            parsed.message,
            "entry 3 runs past EOF (offset 4096 + size 2048 > file size 5000)"
        );
        assert_eq!(parsed.raw_row, row);
    }

    #[test]
    fn parses_fallback_row_without_tabs() {
        let parsed = parse_ba2_integrity_row("truncated archive header");
        assert_eq!(parsed.code, "ba2_integrity");
        assert_eq!(parsed.severity, "error");
        assert_eq!(parsed.path, "");
        assert_eq!(parsed.message, "truncated archive header");
    }
}
