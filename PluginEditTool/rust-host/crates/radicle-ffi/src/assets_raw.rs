use std::ffi::c_char;
use std::ptr;

use libloading::Library;

use crate::try_load_sym;

#[repr(C)]
pub struct RadicleBa2 {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleMaterialFile {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleNif {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleHkx {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2Info {
    pub kind: i32,
    pub version: u32,
    pub has_name_table: i32,
    pub entry_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleBa2EntryInfo {
    pub path: *const c_char,
    pub name_hash: u32,
    pub extension_hash: u32,
    pub directory_hash: u32,
    pub unpacked_size: u64,
    pub chunk_count: usize,
    pub width: u16,
    pub height: u16,
    pub mip_count: u8,
    pub dxgi_format: u8,
    pub texture_flags: u8,
    pub tile_mode: u8,
}

impl Default for RadicleBa2EntryInfo {
    fn default() -> Self {
        Self {
            path: ptr::null(),
            name_hash: 0,
            extension_hash: 0,
            directory_hash: 0,
            unpacked_size: 0,
            chunk_count: 0,
            width: 0,
            height: 0,
            mip_count: 0,
            dxgi_format: 0,
            texture_flags: 0,
            tile_mode: 0,
        }
    }
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxAnimationHeader {
    pub kind: i32,
    pub r#type: i32,
    pub duration: f32,
    pub frame_count: usize,
    pub frame_duration: f32,
    pub float_track_count: i32,
    pub block_count: usize,
    pub block_max_frames_per_block: usize,
    pub block_duration: f32,
    pub track_count: usize,
    pub annotation_track_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleHkxMotionHeader {
    pub kind: i32,
    pub duration: f32,
    pub up: [f32; 3],
    pub forward: [f32; 3],
    pub sample_count: usize,
    pub net_translation: [f32; 3],
    pub net_turn_radians: f32,
    pub mean_planar_speed: f32,
    pub mean_turn_rate: f32,
}

pub(crate) type FnPolicyCheck = unsafe extern "C" fn(name: *const c_char) -> i32;
pub(crate) type FnPolicyList = unsafe extern "C" fn(
    include_ae: i32,
    out_names: *mut *mut *mut c_char,
    out_count: *mut usize,
) -> i32;

pub(crate) type FnBa2ExtractFile = unsafe extern "C" fn(
    archive_path: *const c_char,
    inner_path: *const c_char,
    output_path: *const c_char,
    overwrite: i32,
) -> i32;
pub(crate) type FnBa2SanitizePath = unsafe extern "C" fn(
    raw_path: *const c_char,
    out_utf8: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnBa2Open =
    unsafe extern "C" fn(path: *const c_char, out_ba2: *mut *mut RadicleBa2) -> i32;
pub(crate) type FnBa2Close = unsafe extern "C" fn(ba2: *mut RadicleBa2);
pub(crate) type FnBa2GetInfo =
    unsafe extern "C" fn(ba2: *const RadicleBa2, out_info: *mut RadicleBa2Info) -> i32;
pub(crate) type FnBa2GetEntry = unsafe extern "C" fn(
    ba2: *const RadicleBa2,
    index: usize,
    out_entry: *mut RadicleBa2EntryInfo,
) -> i32;
pub(crate) type FnBa2Find = unsafe extern "C" fn(
    ba2: *const RadicleBa2,
    path: *const c_char,
    out_index: *mut usize,
) -> i32;
pub(crate) type FnBa2Extract = unsafe extern "C" fn(
    ba2: *const RadicleBa2,
    index: usize,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnFomodStringFree = unsafe extern "C" fn(text: *mut c_char);
pub(crate) type FnFomodReadFolder =
    unsafe extern "C" fn(mod_folder: *const c_char, out_json: *mut *mut c_char) -> i32;
pub(crate) type FnFomodValidate = unsafe extern "C" fn(
    mod_folder: *const c_char,
    document_json: *const c_char,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnFomodWrite = unsafe extern "C" fn(
    mod_folder: *const c_char,
    document_json: *const c_char,
    dry_run: i32,
    out_json: *mut *mut c_char,
) -> i32;
pub(crate) type FnFomodListDir = unsafe extern "C" fn(
    mod_folder: *const c_char,
    relative_path: *const c_char,
    out_json: *mut *mut c_char,
) -> i32;

pub(crate) type FnMaterialRead = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_file: *mut *mut RadicleMaterialFile,
) -> i32;
pub(crate) type FnMaterialDestroy = unsafe extern "C" fn(file: *mut RadicleMaterialFile);
pub(crate) type FnMaterialFormat =
    unsafe extern "C" fn(file: *const RadicleMaterialFile, out_format: *mut i32) -> i32;
pub(crate) type FnMaterialVersion =
    unsafe extern "C" fn(file: *const RadicleMaterialFile, out_version: *mut u32) -> i32;
pub(crate) type FnMaterialFieldCount =
    unsafe extern "C" fn(file: *const RadicleMaterialFile, out_count: *mut usize) -> i32;
pub(crate) type FnMaterialToJson = unsafe extern "C" fn(
    file: *const RadicleMaterialFile,
    out_utf8: *mut *mut u8,
    out_size: *mut usize,
) -> i32;

pub(crate) type FnAudioDecodeSound = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_pcm: *mut *mut u8,
    out_pcm_size: *mut usize,
    out_sample_rate: *mut u32,
    out_channels: *mut u16,
    out_bits_per_sample: *mut u16,
    out_container: *mut i32,
    out_bad_packets: *mut usize,
) -> i32;
pub(crate) type FnAudioIsPcmWav =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_is_pcm: *mut i32) -> i32;

pub(crate) type FnNifRead =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_nif: *mut *mut RadicleNif) -> i32;
pub(crate) type FnNifDestroy = unsafe extern "C" fn(nif: *mut RadicleNif);
pub(crate) type FnNifCount =
    unsafe extern "C" fn(nif: *const RadicleNif, out_count: *mut usize) -> i32;
pub(crate) type FnNifIndexedBytes = unsafe extern "C" fn(
    nif: *const RadicleNif,
    index: usize,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnNifIndexedCount =
    unsafe extern "C" fn(nif: *const RadicleNif, index: usize, out_count: *mut usize) -> i32;
pub(crate) type FnNifAuditText = unsafe extern "C" fn(
    nif: *const RadicleNif,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnNifHeaderRead = unsafe extern "C" fn(
    bytes: *const u8,
    size: usize,
    out_file_version: *mut u32,
    out_user_version: *mut u32,
    out_block_count: *mut u32,
    out_readable: *mut i32,
    out_type_names: *mut *mut u8,
    out_type_names_size: *mut usize,
) -> i32;
pub(crate) type FnNifSkinScan =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_scan: *mut i32) -> i32;

pub(crate) type FnHkxRead =
    unsafe extern "C" fn(bytes: *const u8, size: usize, out_hkx: *mut *mut RadicleHkx) -> i32;
pub(crate) type FnHkxDestroy = unsafe extern "C" fn(hkx: *mut RadicleHkx);
pub(crate) type FnHkxBytes = unsafe extern "C" fn(
    hkx: *const RadicleHkx,
    out_bytes: *mut *mut u8,
    out_size: *mut usize,
) -> i32;
pub(crate) type FnHkxCount =
    unsafe extern "C" fn(hkx: *const RadicleHkx, out_count: *mut usize) -> i32;
pub(crate) type FnHkxAnimHeader = unsafe extern "C" fn(
    hkx: *const RadicleHkx,
    out_header: *mut RadicleHkxAnimationHeader,
) -> i32;
pub(crate) type FnHkxMotionHeader = unsafe extern "C" fn(
    hkx: *const RadicleHkx,
    out_header: *mut RadicleHkxMotionHeader,
) -> i32;

pub(crate) struct PolicyFns {
    pub(crate) is_official_plugin: FnPolicyCheck,
    pub(crate) is_official_master_plugin: FnPolicyCheck,
    pub(crate) is_creation_club_plugin: FnPolicyCheck,
    pub(crate) is_official_archive: FnPolicyCheck,
    pub(crate) is_creation_club_archive: FnPolicyCheck,
    pub(crate) official_master_plugins: FnPolicyList,
    pub(crate) official_archive_stems: FnPolicyList,
}

pub(crate) struct ArchiveOpsFns {
    pub(crate) extract_file: FnBa2ExtractFile,
    pub(crate) sanitize_relative_path: FnBa2SanitizePath,
    pub(crate) ba2_open: Option<FnBa2Open>,
    pub(crate) ba2_close: Option<FnBa2Close>,
    pub(crate) ba2_get_info: Option<FnBa2GetInfo>,
    pub(crate) ba2_get_entry: Option<FnBa2GetEntry>,
    pub(crate) ba2_find: Option<FnBa2Find>,
    pub(crate) ba2_extract: Option<FnBa2Extract>,
}

pub(crate) struct FomodFns {
    pub(crate) string_free: FnFomodStringFree,
    pub(crate) read_folder_json: FnFomodReadFolder,
    pub(crate) validate_json: FnFomodValidate,
    pub(crate) list_directory_json: FnFomodListDir,
    pub(crate) write_folder_json: Option<FnFomodWrite>,
}

pub(crate) struct MaterialFns {
    pub(crate) read: FnMaterialRead,
    pub(crate) destroy: FnMaterialDestroy,
    pub(crate) format: FnMaterialFormat,
    pub(crate) version: FnMaterialVersion,
    pub(crate) field_count: FnMaterialFieldCount,
    pub(crate) to_json: FnMaterialToJson,
}

pub(crate) struct AudioFns {
    pub(crate) decode_sound: FnAudioDecodeSound,
    pub(crate) is_pcm_wav: Option<FnAudioIsPcmWav>,
}

pub(crate) struct NifFns {
    pub(crate) read: FnNifRead,
    pub(crate) destroy: FnNifDestroy,
    pub(crate) node_count: FnNifCount,
    pub(crate) shape_count: FnNifCount,
    pub(crate) collision_count: FnNifCount,
    pub(crate) light_count: Option<FnNifCount>,
    pub(crate) shape_name: FnNifIndexedBytes,
    pub(crate) shape_vertex_count: FnNifIndexedCount,
    pub(crate) shape_material: FnNifIndexedBytes,
    pub(crate) audit_text: Option<FnNifAuditText>,
    pub(crate) header_read: Option<FnNifHeaderRead>,
    pub(crate) skin_scan: Option<FnNifSkinScan>,
}

pub(crate) struct HkxFns {
    pub(crate) read: FnHkxRead,
    pub(crate) destroy: FnHkxDestroy,
    pub(crate) skeleton_name: FnHkxBytes,
    pub(crate) skeleton_bone_count: FnHkxCount,
    pub(crate) read_animation_header: FnHkxAnimHeader,
    pub(crate) animation_class_name: FnHkxBytes,
    pub(crate) read_motion_header: FnHkxMotionHeader,
    pub(crate) project_character_count: Option<FnHkxCount>,
    pub(crate) character_animation_count: Option<FnHkxCount>,
}

pub(crate) struct AssetsFns {
    pub(crate) policy: Option<PolicyFns>,
    pub(crate) archive: Option<ArchiveOpsFns>,
    pub(crate) fomod: Option<FomodFns>,
    pub(crate) material: Option<MaterialFns>,
    pub(crate) audio: Option<AudioFns>,
    pub(crate) nif: Option<NifFns>,
    pub(crate) hkx: Option<HkxFns>,
}

impl AssetsFns {
    pub(crate) fn load(library: &Library) -> Self {
        Self {
            policy: load_policy_fns(library),
            archive: load_archive_fns(library),
            fomod: load_fomod_fns(library),
            material: load_material_fns(library),
            audio: load_audio_fns(library),
            nif: load_nif_fns(library),
            hkx: load_hkx_fns(library),
        }
    }

    pub(crate) fn any_supported(&self) -> bool {
        self.policy.is_some()
            || self.archive.is_some()
            || self.fomod.is_some()
            || self.material.is_some()
            || self.audio.is_some()
            || self.nif.is_some()
            || self.hkx.is_some()
    }
}

fn load_policy_fns(lib: &Library) -> Option<PolicyFns> {
    unsafe {
        Some(PolicyFns {
            is_official_plugin: try_load_sym(lib, "radicle_policy_is_official_plugin_name")?,
            is_official_master_plugin: try_load_sym(
                lib,
                "radicle_policy_is_official_master_plugin_name",
            )?,
            is_creation_club_plugin: try_load_sym(
                lib,
                "radicle_policy_is_creation_club_plugin_name",
            )?,
            is_official_archive: try_load_sym(lib, "radicle_policy_is_official_archive_name")?,
            is_creation_club_archive: try_load_sym(
                lib,
                "radicle_policy_is_creation_club_archive_name",
            )?,
            official_master_plugins: try_load_sym(lib, "radicle_policy_official_master_plugins")?,
            official_archive_stems: try_load_sym(lib, "radicle_policy_official_archive_stems")?,
        })
    }
}

fn load_archive_fns(lib: &Library) -> Option<ArchiveOpsFns> {
    unsafe {
        Some(ArchiveOpsFns {
            extract_file: try_load_sym(lib, "radicle_ba2_extract_file")?,
            sanitize_relative_path: try_load_sym(lib, "radicle_ba2_sanitize_relative_path")?,
            ba2_open: try_load_sym(lib, "radicle_ba2_open"),
            ba2_close: try_load_sym(lib, "radicle_ba2_close"),
            ba2_get_info: try_load_sym(lib, "radicle_ba2_get_info"),
            ba2_get_entry: try_load_sym(lib, "radicle_ba2_get_entry"),
            ba2_find: try_load_sym(lib, "radicle_ba2_find"),
            ba2_extract: try_load_sym(lib, "radicle_ba2_extract"),
        })
    }
}

fn load_fomod_fns(lib: &Library) -> Option<FomodFns> {
    unsafe {
        Some(FomodFns {
            string_free: try_load_sym(lib, "radicle_fomod_string_free")?,
            read_folder_json: try_load_sym(lib, "radicle_fomod_read_folder_json")?,
            validate_json: try_load_sym(lib, "radicle_fomod_validate_json")?,
            list_directory_json: try_load_sym(lib, "radicle_fomod_list_directory_json")?,
            write_folder_json: try_load_sym(lib, "radicle_fomod_write_folder_json"),
        })
    }
}

fn load_material_fns(lib: &Library) -> Option<MaterialFns> {
    unsafe {
        Some(MaterialFns {
            read: try_load_sym(lib, "radicle_material_file_read")?,
            destroy: try_load_sym(lib, "radicle_material_file_destroy")?,
            format: try_load_sym(lib, "radicle_material_file_format")?,
            version: try_load_sym(lib, "radicle_material_file_version")?,
            field_count: try_load_sym(lib, "radicle_material_file_field_count")?,
            to_json: try_load_sym(lib, "radicle_material_file_to_json")?,
        })
    }
}

fn load_audio_fns(lib: &Library) -> Option<AudioFns> {
    unsafe {
        Some(AudioFns {
            decode_sound: try_load_sym(lib, "radicle_audio_decode_sound")?,
            is_pcm_wav: try_load_sym(lib, "radicle_audio_is_pcm_wav"),
        })
    }
}

fn load_nif_fns(lib: &Library) -> Option<NifFns> {
    unsafe {
        Some(NifFns {
            read: try_load_sym(lib, "radicle_nif_read")?,
            destroy: try_load_sym(lib, "radicle_nif_destroy")?,
            node_count: try_load_sym(lib, "radicle_nif_node_count")?,
            shape_count: try_load_sym(lib, "radicle_nif_shape_count")?,
            collision_count: try_load_sym(lib, "radicle_nif_collision_count")?,
            light_count: try_load_sym(lib, "radicle_nif_light_count"),
            shape_name: try_load_sym(lib, "radicle_nif_shape_name")?,
            shape_vertex_count: try_load_sym(lib, "radicle_nif_shape_vertex_count")?,
            shape_material: try_load_sym(lib, "radicle_nif_shape_material")?,
            audit_text: try_load_sym(lib, "radicle_nif_audit_text"),
            header_read: try_load_sym(lib, "radicle_nif_header_read"),
            skin_scan: try_load_sym(lib, "radicle_nif_skin_scan"),
        })
    }
}

fn load_hkx_fns(lib: &Library) -> Option<HkxFns> {
    unsafe {
        Some(HkxFns {
            read: try_load_sym(lib, "radicle_hkx_read")?,
            destroy: try_load_sym(lib, "radicle_hkx_destroy")?,
            skeleton_name: try_load_sym(lib, "radicle_hkx_skeleton_name")?,
            skeleton_bone_count: try_load_sym(lib, "radicle_hkx_skeleton_bone_count")?,
            read_animation_header: try_load_sym(lib, "radicle_hkx_read_animation_header")?,
            animation_class_name: try_load_sym(lib, "radicle_hkx_animation_class_name")?,
            read_motion_header: try_load_sym(lib, "radicle_hkx_read_motion_header")?,
            project_character_count: try_load_sym(lib, "radicle_hkx_project_character_count"),
            character_animation_count: try_load_sym(lib, "radicle_hkx_character_animation_count"),
        })
    }
}
