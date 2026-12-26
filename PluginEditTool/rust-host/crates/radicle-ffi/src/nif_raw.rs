use std::ffi::{c_char, c_void};

use crate::assets_raw::RadicleNif;
use crate::hkx_raw::RadicleAssetStack;
use crate::raw::RadicleEnv;
use crate::sym_table::sym_table;

type Nif = *const RadicleNif;
type OutBytes = *mut *mut u8;
type OutFloats = *mut *mut f32;
type OutRefs = *mut *mut u32;
type OutSize = *mut usize;
type Status = i32;

pub(crate) type FnNifRead = unsafe extern "C" fn(*const u8, usize, *mut *mut RadicleNif) -> Status;
pub(crate) type FnNifDestroy = unsafe extern "C" fn(*mut RadicleNif);
type FnCount = unsafe extern "C" fn(Nif, OutSize) -> Status;
type FnIndexCount = unsafe extern "C" fn(Nif, usize, OutSize) -> Status;
type FnIndexBytes = unsafe extern "C" fn(Nif, usize, OutBytes, OutSize) -> Status;
type FnIndexFloats = unsafe extern "C" fn(Nif, usize, OutFloats, OutSize) -> Status;
type FnIndexU32 = unsafe extern "C" fn(Nif, usize, *mut u32) -> Status;
type FnIndexI32 = unsafe extern "C" fn(Nif, usize, *mut i32) -> Status;
type FnIndexTransform = unsafe extern "C" fn(Nif, usize, *mut f32, *mut f32, *mut f32) -> Status;
type FnBlockBytes = unsafe extern "C" fn(Nif, u32, OutBytes, OutSize) -> Status;

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifCollisionOwner {
    pub owner_block: i32,
    pub flags: u16,
    pub body_id: u32,
    pub target_block: i32,
    pub target_node: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifSegmentTable {
    pub primitives: u32,
    pub total_segments: u32,
    pub segment_count: usize,
    pub segment_start_count: usize,
    pub user_data_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifSegment {
    pub start_index: u32,
    pub primitives: u32,
    pub parent_array_index: u32,
    pub sub_segment_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifSubSegment {
    pub start_index: u32,
    pub primitives: u32,
    pub parent_array_index: u32,
    pub unused: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifSegmentUserData {
    pub user_index: u32,
    pub bone_id: u32,
    pub cut_offset_count: usize,
}

#[repr(C)]
pub struct RadicleNifConnectPoint {
    pub block: u32,
    pub block_name: *const c_char,
    pub parent: *const c_char,
    pub name: *const c_char,
    pub rotation: [f32; 4],
    pub translation: [f32; 3],
    pub scale: f32,
    pub world_position: [f32; 3],
    pub resolution: i32,
    pub is_cpa: u8,
}

#[repr(C)]
pub struct RadicleNifConnectPointList {
    pub points: *const RadicleNifConnectPoint,
    pub point_count: usize,
    pub child_targets: *const *const c_char,
    pub child_target_count: usize,
    pub has_skinned_children: u8,
    pub internal: *mut std::ffi::c_void,
}

#[repr(C)]
pub struct RadicleCollisionPlain {
    _private: [u8; 0],
}

#[repr(C)]
pub struct RadicleCollisionNames {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleCollisionPlainBody {
    pub collision_index: u32,
    pub body: u32,
    pub layer: u32,
    pub dynamic: u8,
    pub trigger_type: u8,
    pub has_mass: u8,
    pub mass: f32,
    pub has_center_of_mass: u8,
    pub center_of_mass: [f32; 3],
    pub origin: [f32; 3],
    pub basis: [f32; 9],
    pub first_shape: usize,
    pub shape_count: usize,
    pub skipped_shapes: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleCollisionPlainShape {
    pub collision_index: u32,
    pub body: u32,
    pub kind: u32,
    pub material: u32,
    pub origin: [f32; 3],
    pub basis: [f32; 9],
    pub half_extents: [f32; 3],
    pub radius: f32,
    pub point_a: [f32; 3],
    pub point_b: [f32; 3],
    pub margin: f32,
    pub point_count: usize,
    pub triangle_count: usize,
}

sym_table!(NifCoreFns {
    read: FnNifRead = "radicle_nif_read",
    destroy: FnNifDestroy = "radicle_nif_destroy",
    free_floats: unsafe extern "C" fn(*mut f32) = "radicle_free_floats",
    free_triangles: unsafe extern "C" fn(*mut u16) = "radicle_free_triangles",
    free_refs: unsafe extern "C" fn(*mut u32) = "radicle_free_node_refs",
    node_count: FnCount = "radicle_nif_node_count",
    node_block: FnIndexU32 = "radicle_nif_node_block",
    node_type: FnIndexBytes = "radicle_nif_node_type",
    node_name: FnIndexBytes = "radicle_nif_node_name",
    node_parent: FnIndexI32 = "radicle_nif_node_parent",
    node_children: unsafe extern "C" fn(Nif, usize, OutRefs, OutSize) -> Status = "radicle_nif_node_children",
    node_transform: FnIndexTransform = "radicle_nif_node_transform",
    shape_count: FnCount = "radicle_nif_shape_count",
    shape_name: FnIndexBytes = "radicle_nif_shape_name",
    shape_block: FnIndexU32 = "radicle_nif_shape_block",
    shape_transform: FnIndexTransform = "radicle_nif_shape_transform",
    shape_parent_node: FnIndexI32 = "radicle_nif_shape_parent_node",
    shape_refs: unsafe extern "C" fn(Nif, usize, *mut i32, *mut i32, *mut i32) -> Status = "radicle_nif_shape_refs",
    shape_warning: FnIndexBytes = "radicle_nif_shape_warning",
    audit_text: unsafe extern "C" fn(Nif, OutBytes, OutSize) -> Status = "radicle_nif_audit_text",
    shape_vertex_count: FnIndexCount = "radicle_nif_shape_vertex_count",
    shape_positions: FnIndexFloats = "radicle_nif_shape_positions",
    shape_normals: FnIndexFloats = "radicle_nif_shape_normals",
    shape_tangents: FnIndexFloats = "radicle_nif_shape_tangents",
    shape_uvs: FnIndexFloats = "radicle_nif_shape_uvs",
    shape_uvs2: FnIndexFloats = "radicle_nif_shape_uvs2",
    shape_colors: FnIndexFloats = "radicle_nif_shape_colors",
    shape_triangles: unsafe extern "C" fn(Nif, usize, *mut *mut u16, OutSize) -> Status = "radicle_nif_shape_triangles",
    shape_material: FnIndexBytes = "radicle_nif_shape_material",
    shape_texture_count: FnIndexCount = "radicle_nif_shape_texture_count",
    shape_texture: unsafe extern "C" fn(Nif, usize, usize, OutBytes, OutSize) -> Status = "radicle_nif_shape_texture",
    shape_skinned: FnIndexI32 = "radicle_nif_shape_skinned",
    shape_weights: FnIndexFloats = "radicle_nif_shape_weights",
    shape_bone_indices: unsafe extern "C" fn(Nif, usize, OutBytes, OutSize) -> Status = "radicle_nif_shape_bone_indices",
    shape_bone_count: FnIndexCount = "radicle_nif_shape_bone_count",
    shape_bone_name: unsafe extern "C" fn(Nif, usize, usize, OutBytes, OutSize) -> Status = "radicle_nif_shape_bone_name",
    shape_bone_transform: unsafe extern "C" fn(Nif, usize, usize, *mut f32, *mut f32, *mut f32, *mut f32, *mut f32) -> Status = "radicle_nif_shape_bone_transform",
});

sym_table!(NifEditFns {
    apply_edits_json: unsafe extern "C" fn(Nif, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_apply_edits_json",
    verify_file_text: unsafe extern "C" fn(*const c_char, OutBytes, OutSize, OutSize) -> Status = "radicle_nif_verify_file_text",
    import_obj_file: unsafe extern "C" fn(*const c_char, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_import_obj_file_options",
    connect_points_decode: unsafe extern "C" fn(Nif, *mut *const RadicleNifConnectPointList) -> Status = "radicle_nif_connect_points_decode",
    connect_points_free: unsafe extern "C" fn(*const RadicleNifConnectPointList) = "radicle_nif_connect_points_free",
    header_read: unsafe extern "C" fn(*const u8, usize, *mut u32, *mut u32, *mut u32, *mut i32, OutBytes, OutSize) -> Status = "radicle_nif_header_read",
});

sym_table!(NifGeometryFns {
    geometry_json: unsafe extern "C" fn(Nif, OutBytes, OutSize) -> Status = "radicle_nif_geometry_json",
});

sym_table!(NifGeometryAssetsFns {
    geometry_json_with_assets: unsafe extern "C" fn(Nif, *const c_void, OutBytes, OutSize) -> Status = "radicle_nif_geometry_json_with_assets",
});

sym_table!(NifReportFns {
    describe_json: unsafe extern "C" fn(Nif, OutBytes, OutSize) -> Status = "radicle_nif_describe_json",
    collision_report_json: unsafe extern "C" fn(Nif, OutBytes, OutSize) -> Status = "radicle_nif_collision_report_json",
    controller_keys_json: unsafe extern "C" fn(Nif, u32, OutBytes, OutSize) -> Status = "radicle_nif_controller_keys_json",
    skin_influences_json: unsafe extern "C" fn(Nif, u32, u32, OutBytes, OutSize) -> Status = "radicle_nif_skin_influences_json",
    skin_influenced_by_json: unsafe extern "C" fn(Nif, u32, i32, f32, OutBytes, OutSize) -> Status = "radicle_nif_skin_influenced_by_json",
    skin_report_json: unsafe extern "C" fn(Nif, u32, OutBytes, OutSize) -> Status = "radicle_nif_skin_report_json",
    skin_binding_json: unsafe extern "C" fn(Nif, *const u32, *const c_char, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_skin_binding_json",
});

sym_table!(NifSegmentFns {
    read_segments: unsafe extern "C" fn(Nif, u32, *mut RadicleNifSegmentTable) -> Status = "radicle_nif_read_segments",
    read_segment: unsafe extern "C" fn(Nif, u32, usize, *mut RadicleNifSegment) -> Status = "radicle_nif_read_segment",
    read_sub_segment: unsafe extern "C" fn(Nif, u32, usize, usize, *mut RadicleNifSubSegment) -> Status = "radicle_nif_read_sub_segment",
    segment_start: unsafe extern "C" fn(Nif, u32, usize, *mut u32) -> Status = "radicle_nif_segment_start",
    read_segment_user_data: unsafe extern "C" fn(Nif, u32, usize, *mut RadicleNifSegmentUserData) -> Status = "radicle_nif_read_segment_user_data",
    cut_offsets: unsafe extern "C" fn(Nif, u32, usize, OutFloats, OutSize) -> Status = "radicle_nif_segment_cut_offsets",
    ssf_file: FnBlockBytes = "radicle_nif_segment_ssf_file",
});

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleNifSkinReportInfo {
    pub block: u32,
    pub bones: usize,
    pub bind_transforms: usize,
    pub used_bones: usize,
    pub errors: usize,
    pub warnings: usize,
}

sym_table!(NifSkinFns {
    brush: unsafe extern "C" fn(
        *const f32, usize, *const u16, usize, *const u8, *const f32, u32, u32, f32, f32, f32, f32, f32, u32, f32,
        *const u8, usize, OutBytes, OutFloats, OutSize, OutSize, OutSize, OutSize, *mut f32,
    ) -> Status = "radicle_nif_skin_brush",
    read: unsafe extern "C" fn(Nif, u32, OutBytes, OutFloats, OutSize) -> Status = "radicle_nif_skin_read",
    write: unsafe extern "C" fn(Nif, u32, *const u8, *const f32, usize, OutBytes, OutSize) -> Status = "radicle_nif_skin_write",
    transfer: unsafe extern "C" fn(
        *const u8, usize, u32, *const u8, usize, u32, u32, f32, OutBytes, OutSize, OutSize, OutSize, OutSize,
    ) -> Status = "radicle_nif_skin_transfer",
    validate: unsafe extern "C" fn(
        Nif, u32, *mut RadicleNifSkinReportInfo, OutBytes, OutSize, *mut *mut *mut c_char, *mut *mut *mut c_char,
    ) -> Status = "radicle_nif_skin_validate",
});

sym_table!(NifClothFns {
    block_count: FnCount = "radicle_nif_cloth_block_count",
    describe: unsafe extern "C" fn(Nif, usize, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_cloth_describe",
    edit: unsafe extern "C" fn(Nif, usize, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_cloth_edit",
    simulate: unsafe extern "C" fn(Nif, usize, *const c_char, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_cloth_simulate",
    attach: unsafe extern "C" fn(Nif, Nif, OutBytes, OutSize) -> Status = "radicle_nif_cloth_attach",
    generate: unsafe extern "C" fn(Nif, Nif, Nif, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_cloth_generate",
});

sym_table!(NifCollisionFns {
    count: FnCount = "radicle_nif_collision_count",
    block: FnIndexU32 = "radicle_nif_collision_block",
    kind: FnIndexBytes = "radicle_nif_collision_type",
    owner_block: FnIndexI32 = "radicle_nif_collision_owner_block",
    flags: unsafe extern "C" fn(Nif, usize, *mut u16) -> Status = "radicle_nif_collision_flags",
    system_ref: FnIndexI32 = "radicle_nif_collision_system_ref",
    body_id: FnIndexU32 = "radicle_nif_collision_body_id",
    target_block: FnIndexI32 = "radicle_nif_collision_target_block",
    target_node: FnIndexI32 = "radicle_nif_collision_target_node",
    owner_count: FnIndexCount = "radicle_nif_collision_owner_count",
    owner_read: unsafe extern "C" fn(Nif, usize, usize, *mut RadicleNifCollisionOwner) -> Status = "radicle_nif_collision_owner_read",
});

sym_table!(CollisionPlainFns {
    build: unsafe extern "C" fn(Nif, *mut *mut RadicleCollisionPlain) -> Status = "radicle_nif_collision_plain",
    destroy: unsafe extern "C" fn(*mut RadicleCollisionPlain) = "radicle_collision_plain_destroy",
    body_count: unsafe extern "C" fn(*const RadicleCollisionPlain, OutSize) -> Status = "radicle_collision_plain_body_count",
    read_body: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, *mut RadicleCollisionPlainBody) -> Status = "radicle_collision_plain_read_body",
    shape_count: unsafe extern "C" fn(*const RadicleCollisionPlain, OutSize) -> Status = "radicle_collision_plain_shape_count",
    read_shape: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, *mut RadicleCollisionPlainShape) -> Status = "radicle_collision_plain_read_shape",
    shape_points: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, OutFloats, OutSize) -> Status = "radicle_collision_plain_shape_points",
    shape_indices: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, OutRefs, OutSize) -> Status = "radicle_collision_plain_shape_indices",
    shape_triangle_materials: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, OutRefs, OutSize) -> Status = "radicle_collision_plain_shape_triangle_materials",
    body_owner: unsafe extern "C" fn(*const RadicleCollisionPlain, usize, *mut i32, *mut i32, *mut f32, *mut f32, *mut f32) -> Status = "radicle_collision_plain_body_owner",
    counts: unsafe extern "C" fn(*const RadicleCollisionPlain, *mut u32, *mut u32) -> Status = "radicle_collision_plain_counts",
});

sym_table!(CollisionNamesFns {
    build: unsafe extern "C" fn(*const RadicleEnv, *mut *mut RadicleCollisionNames) -> Status = "radicle_collision_names_build",
    destroy: unsafe extern "C" fn(*mut RadicleCollisionNames) = "radicle_collision_names_destroy",
    layer: unsafe extern "C" fn(*const RadicleCollisionNames, u32, *mut *const c_char) -> Status = "radicle_collision_names_layer",
    material: unsafe extern "C" fn(*const RadicleCollisionNames, u32, *mut *const c_char) -> Status = "radicle_collision_names_material",
    material_at: unsafe extern "C" fn(*const RadicleCollisionNames, usize, *mut u32, *mut *const c_char) -> Status = "radicle_collision_names_material_at",
    counts: unsafe extern "C" fn(*const RadicleCollisionNames, OutSize, OutSize) -> Status = "radicle_collision_names_counts",
});

#[repr(C)]
pub(crate) struct RadicleNifReportOutput {
    pub(crate) bytes: *mut u8,
    pub(crate) size: usize,
    pub(crate) report: *mut u8,
    pub(crate) report_size: usize,
}

pub(crate) type FnRequestBytes = unsafe extern "C" fn(Nif, *const c_char, OutBytes, OutSize) -> Status;
pub(crate) type FnRequestPair = unsafe extern "C" fn(Nif, *const c_char, OutBytes, OutSize, OutBytes, OutSize) -> Status;
pub(crate) type FnRequestOnly = unsafe extern "C" fn(*const c_char, OutBytes, OutSize) -> Status;
type OutStrings = *mut *mut *mut c_char;

#[repr(C)]
pub(crate) struct RadicleNifGltfOutput {
    pub glb: *mut u8,
    pub glb_size: usize,
    pub files: *mut u8,
    pub files_size: usize,
    pub report: *mut u8,
    pub report_size: usize,
}

sym_table!(NifStudioFns {
    file_sha256: FnRequestOnly = "radicle_nif_file_sha256",
    verify_file_checks: unsafe extern "C" fn(*const c_char, OutStrings, OutStrings, OutBytes, OutSize) -> Status = "radicle_nif_verify_file_checks",
    fix: FnRequestBytes = "radicle_nif_fix",
    shape_op: FnRequestPair = "radicle_nif_shape_op_json",
    block_op: FnRequestPair = "radicle_nif_block_op_json",
    vertex_color: FnRequestBytes = "radicle_nif_vertex_color_json",
    connect_points_apply: FnRequestBytes = "radicle_nif_connect_points_apply_json",
    collision_set: unsafe extern "C" fn(Nif, *const c_char, *const u8, usize, u32, OutBytes, OutSize) -> Status = "radicle_nif_collision_set",
    collision_remove: FnRequestBytes = "radicle_nif_collision_remove",
    collision_generate: unsafe extern "C" fn(Nif, *const c_char, *const c_char, f32, OutBytes, OutSize) -> Status = "radicle_nif_collision_generate",
    collision_bytes: FnIndexBytes = "radicle_nif_collision_bytes",
    pose_list: FnRequestBytes = "radicle_nif_pose_list_json",
    material_link: unsafe extern "C" fn(Nif, *const c_void, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_material_link_json",
    gltf_import: unsafe extern "C" fn(*const u8, usize, *const u8, usize, *const c_char, OutBytes, OutSize) -> Status = "radicle_nif_gltf_import",
    slider_list: FnRequestBytes = "radicle_nif_slider_list_json",
    slider_apply: FnRequestPair = "radicle_nif_slider_apply_json",
    slider_conform: unsafe extern "C" fn(*const u8, usize, *const u8, usize, *const c_char, *mut RadicleNifReportOutput) -> Status = "radicle_nif_slider_conform_json",
    slider_preset_weights: FnRequestBytes = "radicle_nif_slider_preset_weights_json",
    slider_presets_list: FnRequestOnly = "radicle_slider_presets_list_json",
    slider_preset_save: FnRequestOnly = "radicle_slider_preset_save_json",
    slider_categories: FnRequestOnly = "radicle_slider_categories_json",
    slider_batch_build: FnRequestOnly = "radicle_slider_batch_build_json",
    gltf_export: unsafe extern "C" fn(Nif, *const RadicleAssetStack, *const c_char, *mut RadicleNifGltfOutput) -> Status = "radicle_nif_gltf_export",
});

sym_table!(NifFbxTurnFns {
    fbx_import: unsafe extern "C" fn(*const u8, usize, *const u8, usize, *const c_char, *mut RadicleNifReportOutput) -> Status = "radicle_nif_fbx_import",
    fbx_export: unsafe extern "C" fn(Nif, *mut RadicleNifReportOutput) -> Status = "radicle_nif_fbx_export",
    turn: unsafe extern "C" fn(Nif, *const c_char, *mut RadicleNifReportOutput) -> Status = "radicle_nif_turn",
});

pub(crate) struct NifFns {
    pub(crate) core: NifCoreFns,
    pub(crate) studio: Option<NifStudioFns>,
    pub(crate) fbx_turn: Option<NifFbxTurnFns>,
    pub(crate) edit: Option<NifEditFns>,
    pub(crate) segments: Option<NifSegmentFns>,
    pub(crate) skin: Option<NifSkinFns>,
    pub(crate) cloth: Option<NifClothFns>,
    pub(crate) collision: Option<NifCollisionFns>,
    pub(crate) collision_plain: Option<CollisionPlainFns>,
    pub(crate) collision_names: Option<CollisionNamesFns>,
    pub(crate) report: Option<NifReportFns>,
    pub(crate) vehicle: Option<crate::nif_vehicle::NifVehicleFns>,
    pub(crate) geometry: Option<NifGeometryFns>,
    pub(crate) geometry_assets: Option<NifGeometryAssetsFns>,
}

impl NifFns {
    pub(crate) fn load(library: &libloading::Library) -> Option<Self> {
        Some(Self {
            core: NifCoreFns::load(library)?,
            edit: NifEditFns::load(library),
            studio: NifStudioFns::load(library),
            fbx_turn: NifFbxTurnFns::load(library),
            segments: NifSegmentFns::load(library),
            skin: NifSkinFns::load(library),
            cloth: NifClothFns::load(library),
            collision: NifCollisionFns::load(library),
            collision_plain: CollisionPlainFns::load(library),
            collision_names: CollisionNamesFns::load(library),
            report: NifReportFns::load(library),
            vehicle: crate::nif_vehicle::NifVehicleFns::load(library),
            geometry: NifGeometryFns::load(library),
            geometry_assets: NifGeometryAssetsFns::load(library),
        })
    }
}
