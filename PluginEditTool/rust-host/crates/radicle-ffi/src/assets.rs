use std::ffi::{c_char, CStr, CString};
use std::path::Path;
use std::ptr;

pub(crate) use crate::assets_raw::AssetsFns;
use crate::assets_raw::{
    ArchiveOpsFns, AudioFns, FnBa2Close, FnFomodStringFree, FnHkxBytes, FnHkxCount, FnHkxDestroy,
    FnMaterialDestroy, FnNifDestroy, FnNifIndexedBytes, FomodFns, HkxFns, MaterialFns, NifFns,
    PolicyFns, RadicleBa2, RadicleBa2EntryInfo, RadicleBa2Info, RadicleHkx,
    RadicleHkxAnimationHeader, RadicleHkxMotionHeader, RadicleMaterialFile, RadicleNif,
};
use crate::{path_to_cstring, RadicleError, RadicleLibrary, Result};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2EntrySummary {
    pub path: String,
    pub unpacked_size: u64,
    pub width: u16,
    pub height: u16,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Ba2ArchiveSummary {
    pub kind: &'static str,
    pub version: u32,
    pub entry_count: usize,
    pub total_matched: usize,
    pub truncated: bool,
    pub entries: Vec<Ba2EntrySummary>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MaterialInspection {
    pub format: &'static str,
    pub version: u32,
    pub field_count: usize,
    pub json: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct AudioInspection {
    pub container: &'static str,
    pub sample_rate: u32,
    pub channels: u16,
    pub bits_per_sample: u16,
    pub pcm_bytes: usize,
    pub duration_seconds: f64,
    pub bad_packets: usize,
    pub is_pcm_wav: Option<bool>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifShapeSummary {
    pub name: String,
    pub vertex_count: usize,
    pub material: String,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NifInspection {
    pub file_version: Option<u32>,
    pub user_version: Option<u32>,
    pub block_count: Option<u32>,
    pub has_skin: Option<bool>,
    pub node_count: usize,
    pub shape_count: usize,
    pub collision_count: usize,
    pub light_count: usize,
    pub shapes: Vec<NifShapeSummary>,
    pub audit_lines: Vec<String>,
}

#[derive(Debug, Clone, PartialEq)]
pub struct HkxInspection {
    pub skeleton_name: Option<String>,
    pub bone_count: Option<usize>,
    pub animation_class: Option<String>,
    pub animation_duration: Option<f32>,
    pub animation_frames: Option<usize>,
    pub animation_tracks: Option<usize>,
    pub motion_kind: Option<i32>,
    pub motion_duration: Option<f32>,
    pub project_character_count: Option<usize>,
    pub character_animation_count: Option<usize>,
}

struct MaterialGuard {
    raw: *mut RadicleMaterialFile,
    destroy: FnMaterialDestroy,
}

impl Drop for MaterialGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

struct NifGuard {
    raw: *mut RadicleNif,
    destroy: FnNifDestroy,
}

impl Drop for NifGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

struct HkxGuard {
    raw: *mut RadicleHkx,
    destroy: FnHkxDestroy,
}

impl Drop for HkxGuard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.destroy)(self.raw) };
        }
    }
}

struct Ba2Guard {
    raw: *mut RadicleBa2,
    close: FnBa2Close,
}

impl Drop for Ba2Guard {
    fn drop(&mut self) {
        if !self.raw.is_null() {
            unsafe { (self.close)(self.raw) };
        }
    }
}

impl RadicleLibrary {
    pub fn policy_is_official_plugin(&self, name: &str) -> Result<bool> {
        let fns = self.policy_fns()?;
        let c_name = CString::new(name)?;
        Ok(unsafe { (fns.is_official_plugin)(c_name.as_ptr()) != 0 })
    }

    pub fn policy_is_official_master_plugin(&self, name: &str) -> Result<bool> {
        let fns = self.policy_fns()?;
        let c_name = CString::new(name)?;
        Ok(unsafe { (fns.is_official_master_plugin)(c_name.as_ptr()) != 0 })
    }

    pub fn policy_is_creation_club_plugin(&self, name: &str) -> Result<bool> {
        let fns = self.policy_fns()?;
        let c_name = CString::new(name)?;
        Ok(unsafe { (fns.is_creation_club_plugin)(c_name.as_ptr()) != 0 })
    }

    pub fn policy_is_official_archive(&self, name: &str) -> Result<bool> {
        let fns = self.policy_fns()?;
        let c_name = CString::new(name)?;
        Ok(unsafe { (fns.is_official_archive)(c_name.as_ptr()) != 0 })
    }

    pub fn policy_is_creation_club_archive(&self, name: &str) -> Result<bool> {
        let fns = self.policy_fns()?;
        let c_name = CString::new(name)?;
        Ok(unsafe { (fns.is_creation_club_archive)(c_name.as_ptr()) != 0 })
    }

    pub fn policy_official_master_plugins(&self, include_ae: bool) -> Result<Vec<String>> {
        let fns = self.policy_fns()?;
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { (fns.official_master_plugins)(i32::from(include_ae), &mut ptr, &mut count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(ptr, count) })
    }

    pub fn policy_official_archive_stems(&self, include_ae: bool) -> Result<Vec<String>> {
        let fns = self.policy_fns()?;
        let mut ptr: *mut *mut c_char = ptr::null_mut();
        let mut count: usize = 0;
        let status =
            unsafe { (fns.official_archive_stems)(i32::from(include_ae), &mut ptr, &mut count) };
        self.check_status(status)?;
        Ok(unsafe { self.take_string_array(ptr, count) })
    }

    pub fn ba2_sanitize_relative_path(&self, raw_path: &str) -> Result<String> {
        let fns = self.archive_fns()?;
        let c_raw = CString::new(raw_path)?;
        let mut out_ptr: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        let status =
            unsafe { (fns.sanitize_relative_path)(c_raw.as_ptr(), &mut out_ptr, &mut out_size) };
        self.check_status(status)?;
        let bytes = unsafe { self.take_bytes(out_ptr, out_size) };
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    pub fn ba2_extract_file(
        &self,
        archive_path: &Path,
        inner_path: &str,
        output_path: &Path,
        overwrite: bool,
    ) -> Result<()> {
        let fns = self.archive_fns()?;
        let c_arch = path_to_cstring(archive_path)?;
        let c_inner = CString::new(inner_path)?;
        let c_out = path_to_cstring(output_path)?;
        let status = unsafe {
            (fns.extract_file)(
                c_arch.as_ptr(),
                c_inner.as_ptr(),
                c_out.as_ptr(),
                i32::from(overwrite),
            )
        };
        self.check_status(status)
    }

    pub fn ba2_list_entries(
        &self,
        archive_path: &Path,
        query: Option<&str>,
        max_entries: usize,
    ) -> Result<Ba2ArchiveSummary> {
        let fns = self.archive_fns()?;
        let (open, close, get_info, get_entry) = match (
            fns.ba2_open,
            fns.ba2_close,
            fns.ba2_get_info,
            fns.ba2_get_entry,
        ) {
            (Some(a), Some(b), Some(c), Some(d)) => (a, b, c, d),
            _ => {
                return Err(RadicleError::UnsupportedCapability {
                    capability: "radicle_ba2_open",
                });
            }
        };
        let c_arch = path_to_cstring(archive_path)?;
        let mut raw_ba2: *mut RadicleBa2 = ptr::null_mut();
        self.check_status(unsafe { open(c_arch.as_ptr(), &mut raw_ba2) })?;
        let guard = Ba2Guard {
            raw: raw_ba2,
            close,
        };
        let mut info = RadicleBa2Info {
            kind: 0,
            version: 0,
            has_name_table: 0,
            entry_count: 0,
        };
        self.check_status(unsafe { get_info(guard.raw, &mut info) })?;
        let filter = query.unwrap_or("").trim().to_ascii_lowercase();
        let mut total_matched = 0usize;
        let mut entries = Vec::with_capacity(info.entry_count.min(max_entries));
        for index in 0..info.entry_count {
            let mut entry = RadicleBa2EntryInfo::default();
            if unsafe { get_entry(guard.raw, index, &mut entry) } != 0 {
                continue;
            }
            let path = if entry.path.is_null() {
                String::new()
            } else {
                unsafe { CStr::from_ptr(entry.path) }
                    .to_string_lossy()
                    .into_owned()
            };
            if !filter.is_empty() && !path.to_ascii_lowercase().contains(&filter) {
                continue;
            }
            total_matched += 1;
            if entries.len() < max_entries {
                entries.push(Ba2EntrySummary {
                    path,
                    unpacked_size: entry.unpacked_size,
                    width: entry.width,
                    height: entry.height,
                });
            }
        }
        Ok(Ba2ArchiveSummary {
            kind: match info.kind {
                0 => "general",
                1 => "texture",
                _ => "unknown",
            },
            version: info.version,
            entry_count: info.entry_count,
            total_matched,
            truncated: total_matched > entries.len(),
            entries,
        })
    }

    pub fn ba2_extract_bytes(&self, archive_path: &Path, inner_path: &str) -> Result<Vec<u8>> {
        self.ba2_extract_bytes_inner(archive_path, inner_path, None)
    }

    pub fn ba2_extract_bytes_bounded(
        &self,
        archive_path: &Path,
        inner_path: &str,
        max_bytes: u64,
    ) -> Result<Vec<u8>> {
        self.ba2_extract_bytes_inner(archive_path, inner_path, Some(max_bytes))
    }

    fn ba2_extract_bytes_inner(
        &self,
        archive_path: &Path,
        inner_path: &str,
        max_bytes: Option<u64>,
    ) -> Result<Vec<u8>> {
        let fns = self.archive_fns()?;
        let (open, close, find, extract) = match (
            fns.ba2_open,
            fns.ba2_close,
            fns.ba2_find,
            fns.ba2_extract,
        ) {
            (Some(a), Some(b), Some(c), Some(d)) => (a, b, c, d),
            _ => {
                return Err(RadicleError::UnsupportedCapability {
                    capability: "radicle_ba2_extract",
                });
            }
        };
        let c_arch = path_to_cstring(archive_path)?;
        let c_inner = CString::new(inner_path)?;
        let mut raw_ba2: *mut RadicleBa2 = ptr::null_mut();
        self.check_status(unsafe { open(c_arch.as_ptr(), &mut raw_ba2) })?;
        let guard = Ba2Guard {
            raw: raw_ba2,
            close,
        };
        let mut index: usize = 0;
        self.check_status(unsafe { find(guard.raw, c_inner.as_ptr(), &mut index) })?;
        if let Some(limit) = max_bytes {
            let get_entry = fns.ba2_get_entry.ok_or(RadicleError::UnsupportedCapability {
                capability: "radicle_ba2_get_entry",
            })?;
            let mut entry = RadicleBa2EntryInfo::default();
            self.check_status(unsafe { get_entry(guard.raw, index, &mut entry) })?;
            if entry.unpacked_size > limit {
                return Err(RadicleError::Api {
                    status: crate::RadicleStatus::InvalidArgument,
                    detail: format!(
                        "BA2 entry '{inner_path}' ({} bytes) exceeds maximum size of {limit} bytes",
                        entry.unpacked_size
                    ),
                });
            }
        }
        let mut out_ptr: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        self.check_status(unsafe { extract(guard.raw, index, &mut out_ptr, &mut out_size) })?;
        if let Some(limit) = max_bytes {
            if out_size as u64 > limit {
                unsafe { self.free_bytes_raw(out_ptr) };
                return Err(RadicleError::Api {
                    status: crate::RadicleStatus::InvalidArgument,
                    detail: format!(
                        "Extracted BA2 entry '{inner_path}' ({out_size} bytes) exceeds maximum size of {limit} bytes"
                    ),
                });
            }
        }
        Ok(unsafe { self.take_bytes(out_ptr, out_size) })
    }

    pub fn fomod_read_folder_json(&self, mod_folder: &Path) -> Result<String> {
        let fns = self.fomod_fns()?;
        let c_folder = path_to_cstring(mod_folder)?;
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe { (fns.read_folder_json)(c_folder.as_ptr(), &mut out_json) })?;
        Ok(unsafe { take_fomod_string(fns.string_free, out_json) })
    }

    pub fn fomod_validate_json(
        &self,
        mod_folder: &Path,
        document_json: Option<&str>,
    ) -> Result<String> {
        let fns = self.fomod_fns()?;
        let c_folder = path_to_cstring(mod_folder)?;
        let c_doc = document_json.map(CString::new).transpose()?;
        let doc_ptr = c_doc.as_ref().map_or(ptr::null(), |s| s.as_ptr());
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe {
            (fns.validate_json)(c_folder.as_ptr(), doc_ptr, &mut out_json)
        })?;
        Ok(unsafe { take_fomod_string(fns.string_free, out_json) })
    }

    pub fn fomod_write_folder_json(
        &self,
        mod_folder: &Path,
        document_json: &str,
        dry_run: bool,
    ) -> Result<String> {
        let fns = self.fomod_fns()?;
        let write = fns.write_folder_json.ok_or(RadicleError::UnsupportedCapability {
            capability: "radicle_fomod_write_folder_json",
        })?;
        let c_folder = path_to_cstring(mod_folder)?;
        let c_doc = CString::new(document_json)?;
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe {
            write(c_folder.as_ptr(), c_doc.as_ptr(), i32::from(dry_run), &mut out_json)
        })?;
        Ok(unsafe { take_fomod_string(fns.string_free, out_json) })
    }

    pub fn fomod_list_directory_json(
        &self,
        mod_folder: &Path,
        relative_path: &str,
    ) -> Result<String> {
        let fns = self.fomod_fns()?;
        let c_folder = path_to_cstring(mod_folder)?;
        let c_rel = CString::new(relative_path)?;
        let mut out_json: *mut c_char = ptr::null_mut();
        self.check_status(unsafe {
            (fns.list_directory_json)(c_folder.as_ptr(), c_rel.as_ptr(), &mut out_json)
        })?;
        Ok(unsafe { take_fomod_string(fns.string_free, out_json) })
    }

    pub fn inspect_material_bytes(&self, bytes: &[u8]) -> Result<MaterialInspection> {
        let fns = self.material_fns()?;
        let mut raw_mat: *mut RadicleMaterialFile = ptr::null_mut();
        self.check_status(unsafe { (fns.read)(bytes.as_ptr(), bytes.len(), &mut raw_mat) })?;
        let guard = MaterialGuard {
            raw: raw_mat,
            destroy: fns.destroy,
        };
        let mut fmt: i32 = 0;
        let mut version: u32 = 0;
        let mut field_count: usize = 0;
        self.check_status(unsafe { (fns.format)(guard.raw, &mut fmt) })?;
        self.check_status(unsafe { (fns.version)(guard.raw, &mut version) })?;
        self.check_status(unsafe { (fns.field_count)(guard.raw, &mut field_count) })?;
        let mut json_ptr: *mut u8 = ptr::null_mut();
        let mut json_size: usize = 0;
        self.check_status(unsafe { (fns.to_json)(guard.raw, &mut json_ptr, &mut json_size) })?;
        let json_bytes = unsafe { self.take_bytes(json_ptr, json_size) };
        Ok(MaterialInspection {
            format: match fmt {
                0 => "BGSM",
                1 => "BGEM",
                _ => "Unknown",
            },
            version,
            field_count,
            json: String::from_utf8_lossy(&json_bytes).into_owned(),
        })
    }

    pub fn inspect_audio_bytes(&self, bytes: &[u8]) -> Result<AudioInspection> {
        let fns = self.audio_fns()?;
        let is_pcm_wav = fns.is_pcm_wav.and_then(|check| {
            let mut flag: i32 = 0;
            (unsafe { check(bytes.as_ptr(), bytes.len(), &mut flag) } == 0).then_some(flag != 0)
        });
        let mut pcm_ptr: *mut u8 = ptr::null_mut();
        let mut pcm_size: usize = 0;
        let mut sample_rate: u32 = 0;
        let mut channels: u16 = 0;
        let mut bits_per_sample: u16 = 0;
        let mut container: i32 = -1;
        let mut bad_packets: usize = 0;
        let status = unsafe {
            (fns.decode_sound)(
                bytes.as_ptr(),
                bytes.len(),
                &mut pcm_ptr,
                &mut pcm_size,
                &mut sample_rate,
                &mut channels,
                &mut bits_per_sample,
                &mut container,
                &mut bad_packets,
            )
        };
        if !pcm_ptr.is_null() {
            unsafe { self.free_bytes_raw(pcm_ptr) };
        }
        self.check_status(status)?;
        let bytes_per_sec =
            f64::from(sample_rate) * f64::from(channels) * f64::from(bits_per_sample / 8);
        let duration_seconds = if bytes_per_sec > 0.0 {
            pcm_size as f64 / bytes_per_sec
        } else {
            0.0
        };
        Ok(AudioInspection {
            container: match container {
                0 => "WAV",
                1 => "xWMA",
                2 => "FUZ",
                _ => "Unknown",
            },
            sample_rate,
            channels,
            bits_per_sample,
            pcm_bytes: pcm_size,
            duration_seconds,
            bad_packets,
            is_pcm_wav,
        })
    }

    pub fn inspect_nif_bytes(&self, bytes: &[u8]) -> Result<NifInspection> {
        let fns = self.nif_fns()?;
        let (file_version, user_version, block_count) = self.read_nif_header_meta(fns, bytes);
        let has_skin = fns.skin_scan.and_then(|scan| {
            let mut flag: i32 = 2;
            (unsafe { scan(bytes.as_ptr(), bytes.len(), &mut flag) } == 0 && flag != 2)
                .then_some(flag == 1)
        });
        let mut raw_nif: *mut RadicleNif = ptr::null_mut();
        self.check_status(unsafe { (fns.read)(bytes.as_ptr(), bytes.len(), &mut raw_nif) })?;
        let guard = NifGuard {
            raw: raw_nif,
            destroy: fns.destroy,
        };
        let mut node_count = 0usize;
        let mut shape_count = 0usize;
        let mut collision_count = 0usize;
        let mut light_count = 0usize;
        self.check_status(unsafe { (fns.node_count)(guard.raw, &mut node_count) })?;
        self.check_status(unsafe { (fns.shape_count)(guard.raw, &mut shape_count) })?;
        self.check_status(unsafe { (fns.collision_count)(guard.raw, &mut collision_count) })?;
        if let Some(lc) = fns.light_count {
            let _ = unsafe { lc(guard.raw, &mut light_count) };
        }
        let shapes = self.read_nif_shapes(fns, guard.raw, shape_count.min(64));
        let audit_lines = self.read_nif_audit(fns, guard.raw);
        Ok(NifInspection {
            file_version,
            user_version,
            block_count,
            has_skin,
            node_count,
            shape_count,
            collision_count,
            light_count,
            shapes,
            audit_lines,
        })
    }

    pub fn inspect_hkx_bytes(&self, bytes: &[u8]) -> Result<HkxInspection> {
        let fns = self.hkx_fns()?;
        let mut raw_hkx: *mut RadicleHkx = ptr::null_mut();
        self.check_status(unsafe { (fns.read)(bytes.as_ptr(), bytes.len(), &mut raw_hkx) })?;
        let guard = HkxGuard {
            raw: raw_hkx,
            destroy: fns.destroy,
        };
        let skeleton_name = self.try_hkx_string(fns.skeleton_name, guard.raw);
        let bone_count = try_hkx_count(fns.skeleton_bone_count, guard.raw);
        let mut anim_hdr = RadicleHkxAnimationHeader::default();
        let has_anim = unsafe { (fns.read_animation_header)(guard.raw, &mut anim_hdr) } == 0;
        let animation_class = self.try_hkx_string(fns.animation_class_name, guard.raw);
        let mut motion_hdr = RadicleHkxMotionHeader::default();
        let has_motion = unsafe { (fns.read_motion_header)(guard.raw, &mut motion_hdr) } == 0;
        let project_character_count = fns
            .project_character_count
            .and_then(|f| try_hkx_count(f, guard.raw));
        let character_animation_count = fns
            .character_animation_count
            .and_then(|f| try_hkx_count(f, guard.raw));
        Ok(HkxInspection {
            skeleton_name,
            bone_count,
            animation_class,
            animation_duration: has_anim.then_some(anim_hdr.duration),
            animation_frames: has_anim.then_some(anim_hdr.frame_count),
            animation_tracks: has_anim.then_some(anim_hdr.track_count),
            motion_kind: has_motion.then_some(motion_hdr.kind),
            motion_duration: has_motion.then_some(motion_hdr.duration),
            project_character_count,
            character_animation_count,
        })
    }

    fn read_nif_header_meta(
        &self,
        fns: &NifFns,
        bytes: &[u8],
    ) -> (Option<u32>, Option<u32>, Option<u32>) {
        let Some(header_read) = fns.header_read else {
            return (None, None, None);
        };
        let mut file_ver: u32 = 0;
        let mut user_ver: u32 = 0;
        let mut block_count: u32 = 0;
        let mut readable: i32 = 0;
        let mut types_ptr: *mut u8 = ptr::null_mut();
        let mut types_size: usize = 0;
        let status = unsafe {
            header_read(
                bytes.as_ptr(),
                bytes.len(),
                &mut file_ver,
                &mut user_ver,
                &mut block_count,
                &mut readable,
                &mut types_ptr,
                &mut types_size,
            )
        };
        if !types_ptr.is_null() {
            unsafe { self.free_bytes_raw(types_ptr) };
        }
        if status == 0 && readable != 0 {
            (Some(file_ver), Some(user_ver), Some(block_count))
        } else {
            (None, None, None)
        }
    }

    fn read_nif_shapes(
        &self,
        fns: &NifFns,
        raw: *const RadicleNif,
        limit: usize,
    ) -> Vec<NifShapeSummary> {
        let mut out = Vec::with_capacity(limit);
        for index in 0..limit {
            let name = self.try_nif_indexed_string(fns.shape_name, raw, index);
            let material = self.try_nif_indexed_string(fns.shape_material, raw, index);
            let mut vertex_count: usize = 0;
            let _ = unsafe { (fns.shape_vertex_count)(raw, index, &mut vertex_count) };
            out.push(NifShapeSummary {
                name,
                vertex_count,
                material,
            });
        }
        out
    }

    fn read_nif_audit(&self, fns: &NifFns, raw: *const RadicleNif) -> Vec<String> {
        let Some(audit_fn) = fns.audit_text else {
            return Vec::new();
        };
        let mut out_ptr: *mut u8 = ptr::null_mut();
        let mut out_size: usize = 0;
        if unsafe { audit_fn(raw, &mut out_ptr, &mut out_size) } != 0 {
            return Vec::new();
        }
        let bytes = unsafe { self.take_bytes(out_ptr, out_size) };
        String::from_utf8_lossy(&bytes)
            .lines()
            .filter(|line| !line.trim().is_empty())
            .map(str::to_string)
            .collect()
    }

    fn try_nif_indexed_string(
        &self,
        func: FnNifIndexedBytes,
        raw: *const RadicleNif,
        index: usize,
    ) -> String {
        let mut ptr: *mut u8 = ptr::null_mut();
        let mut size: usize = 0;
        if unsafe { func(raw, index, &mut ptr, &mut size) } != 0 {
            return String::new();
        }
        let bytes = unsafe { self.take_bytes(ptr, size) };
        String::from_utf8_lossy(&bytes).into_owned()
    }

    fn try_hkx_string(&self, func: FnHkxBytes, raw: *const RadicleHkx) -> Option<String> {
        let mut ptr: *mut u8 = ptr::null_mut();
        let mut size: usize = 0;
        if unsafe { func(raw, &mut ptr, &mut size) } != 0 {
            return None;
        }
        let bytes = unsafe { self.take_bytes(ptr, size) };
        let text = String::from_utf8_lossy(&bytes).into_owned();
        (!text.is_empty()).then_some(text)
    }

    fn policy_fns(&self) -> Result<&PolicyFns> {
        self.assets_fns()
            .policy
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_policy",
            })
    }

    fn archive_fns(&self) -> Result<&ArchiveOpsFns> {
        self.assets_fns()
            .archive
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_archive_ops",
            })
    }

    fn fomod_fns(&self) -> Result<&FomodFns> {
        self.assets_fns()
            .fomod
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_fomod",
            })
    }

    fn material_fns(&self) -> Result<&MaterialFns> {
        self.assets_fns()
            .material
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_material_file",
            })
    }

    fn audio_fns(&self) -> Result<&AudioFns> {
        self.assets_fns()
            .audio
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_sound",
            })
    }

    fn nif_fns(&self) -> Result<&NifFns> {
        self.assets_fns()
            .nif
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_nif",
            })
    }

    fn hkx_fns(&self) -> Result<&HkxFns> {
        self.assets_fns()
            .hkx
            .as_ref()
            .ok_or(RadicleError::UnsupportedCapability {
                capability: "c_api_hkx",
            })
    }
}

fn try_hkx_count(func: FnHkxCount, raw: *const RadicleHkx) -> Option<usize> {
    let mut count: usize = 0;
    (unsafe { func(raw, &mut count) } == 0).then_some(count)
}

unsafe fn take_fomod_string(free_fn: FnFomodStringFree, ptr: *mut c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    let text = CStr::from_ptr(ptr).to_string_lossy().into_owned();
    free_fn(ptr);
    text
}
