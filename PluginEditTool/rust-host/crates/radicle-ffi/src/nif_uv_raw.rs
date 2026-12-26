use crate::sym_table::sym_table;

type Status = i32;
type OutFloats = *mut *mut f32;
type OutRefs = *mut *mut u32;
type OutSize = *mut usize;
type Refs = *const u32;
type Floats = *const f32;

sym_table!(NifUvFns {
    free_floats: unsafe extern "C" fn(*mut f32) = "radicle_free_floats",
    free_refs: unsafe extern "C" fn(*mut u32) = "radicle_free_node_refs",
    islands: unsafe extern "C" fn(usize, Refs, usize, OutRefs, OutSize) -> Status = "radicle_uv_islands",
    resolve_pivot: unsafe extern "C" fn(Floats, usize, Refs, usize, u32, *mut f32, *mut f32) -> Status = "radicle_uv_resolve_pivot",
    transform: unsafe extern "C" fn(Floats, usize, Refs, usize, f64, f64, f64, f64, f64, f64, f64, OutFloats, OutSize) -> Status = "radicle_uv_transform",
    pack: unsafe extern "C" fn(Floats, usize, Refs, Refs, usize, f64, OutFloats, OutSize, *mut u8) -> Status = "radicle_uv_pack",
    average_scale: unsafe extern "C" fn(Floats, Floats, usize, Refs, usize, Refs, Refs, usize, OutFloats, OutSize) -> Status = "radicle_uv_average_scale",
    tri_stretch: unsafe extern "C" fn(Floats, Floats, usize, Refs, usize, OutFloats, OutSize) -> Status = "radicle_uv_tri_stretch",
    smart_project: unsafe extern "C" fn(Floats, Floats, usize, Refs, usize, Refs, Refs, usize, f64, OutFloats, OutSize, *mut u32, *mut u32, *mut u8) -> Status = "radicle_uv_smart_project",
    lscm_unwrap: unsafe extern "C" fn(Floats, Floats, usize, Refs, usize, Refs, Refs, usize, Refs, Floats, usize, OutFloats, OutSize, *mut u32, *mut u32) -> Status = "radicle_uv_lscm_unwrap",
    relax: unsafe extern "C" fn(Floats, usize, Refs, usize, Refs, usize, f64, OutFloats, OutSize) -> Status = "radicle_uv_relax",
    stitch: unsafe extern "C" fn(Floats, Floats, usize, Refs, Refs, usize, f64, OutFloats, OutSize) -> Status = "radicle_uv_stitch",
    overlapping_faces: unsafe extern "C" fn(Floats, usize, Refs, usize, Refs, usize, OutRefs, OutSize) -> Status = "radicle_uv_overlapping_faces",
    seams_in_selection: unsafe extern "C" fn(Refs, usize, Refs, usize, Refs, usize, OutRefs, OutSize) -> Status = "radicle_uv_seams_in_selection",
    split_plan: unsafe extern "C" fn(usize, Refs, usize, Refs, usize, OutRefs, OutSize, OutRefs, OutSize) -> Status = "radicle_uv_split_plan",
    merge_at_centre: unsafe extern "C" fn(Floats, usize, Refs, usize, OutFloats, OutSize) -> Status = "radicle_uv_merge_at_centre",
    merge_by_distance: unsafe extern "C" fn(Floats, usize, Refs, usize, f64, OutFloats, OutSize) -> Status = "radicle_uv_merge_by_distance",
    align: unsafe extern "C" fn(Floats, usize, Refs, usize, u32, u32, OutFloats, OutSize) -> Status = "radicle_uv_align",
    snap_grid: unsafe extern "C" fn(Floats, usize, Refs, usize, f64, OutFloats, OutSize) -> Status = "radicle_uv_snap_grid",
    snap_pixels: unsafe extern "C" fn(Floats, usize, Refs, usize, f64, f64, u8, OutFloats, OutSize) -> Status = "radicle_uv_snap_pixels",
    clamp_tile: unsafe extern "C" fn(Floats, usize, Refs, usize, OutFloats, OutSize) -> Status = "radicle_uv_clamp_tile",
});
