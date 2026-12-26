use std::ffi::c_char;

use libloading::Library;

use crate::try_load_sym;

macro_rules! opaque {
    ($($name:ident),* $(,)?) => {
        $(#[repr(C)] pub struct $name { _private: [u8; 0] })*
    };
}

opaque!(
    RadicleSwf,
    RadicleSwfFrames,
    RadicleSwfHistory,
    RadicleSwfAs3
);

macro_rules! zeroed_default {
    ($($name:ident),* $(,)?) => {
        $(impl Default for $name {
            fn default() -> Self {
                unsafe { std::mem::zeroed() }
            }
        })*
    };
}

#[repr(C)]
pub struct RadicleStringList {
    pub items: *const *const c_char,
    pub count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfInfo {
    pub format: u8,
    pub compression: u8,
    pub version: u8,
    pub action_script3: u8,
    pub has_metadata: u8,
    pub use_network: u8,
    pub use_gpu: u8,
    pub use_direct_blit: u8,
    pub declared_length_matches: u8,
    pub frame_count: u16,
    pub file_length: u32,
    pub frame_rate: f32,
    pub tag_count: usize,
    pub shape_tags: usize,
    pub bitmap_tags: usize,
    pub font_tags: usize,
    pub text_tags: usize,
    pub sound_tags: usize,
    pub exporter_info_tags: usize,
    pub external_image_tags: usize,
    pub font_texture_tags: usize,
    pub symbol_count: usize,
    pub export_count: usize,
    pub frame_label_count: usize,
    pub abc_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct RadicleSwfRect {
    pub x_min: i32,
    pub x_max: i32,
    pub y_min: i32,
    pub y_max: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfCharacter {
    pub character_id: u16,
    pub kind: u8,
    pub has_bounds: u8,
    pub has_bitmap_size: u8,
    pub reserved: u8,
    pub tag_index: usize,
    pub bounds: RadicleSwfRect,
    pub bitmap_width: u16,
    pub bitmap_height: u16,
    pub name: *const c_char,
    pub imported_from: *const c_char,
    pub imported_name: *const c_char,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfAbcInfo {
    pub name: *const c_char,
    pub flags: u32,
    pub tag_index: usize,
    pub payload_size: usize,
    pub parsed: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfClass {
    pub name: *const c_char,
    pub super_name: *const c_char,
    pub interface_count: usize,
    pub method_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfMethod {
    pub name: *const c_char,
    pub return_type: *const c_char,
    pub flags: u32,
    pub instruction_count: usize,
    pub call_count: usize,
    pub multiname_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfMethodPool {
    pub name: *const c_char,
    pub return_type: *const c_char,
    pub param_count: u32,
    pub flags: u8,
    pub has_body: i32,
    pub max_stack: u32,
    pub local_count: u32,
    pub init_scope_depth: u32,
    pub max_scope_depth: u32,
    pub code_size: u32,
    pub exception_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfTransform {
    pub scale_x: f64,
    pub rotate_skew0: f64,
    pub rotate_skew1: f64,
    pub scale_y: f64,
    pub translate_x: f64,
    pub translate_y: f64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfBounds {
    pub x: f64,
    pub y: f64,
    pub width: f64,
    pub height: f64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfFramesInstance {
    pub instance_id: u32,
    pub timeline_frame: u32,
    pub depth: u16,
    pub character_id: u16,
    pub timeline_id: u16,
    pub clip_depth: u16,
    pub is_sprite: u8,
    pub has_bounds: u8,
    pub has_clip_depth: u8,
    pub has_ratio: u8,
    pub ratio: u16,
    pub transform: RadicleSwfTransform,
    pub world_transform: RadicleSwfTransform,
    pub bounds: RadicleSwfBounds,
    pub name: *const c_char,
    pub path: *const c_char,
    pub create_tag_index: u32,
    pub transform_tag_index: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfPlanResult {
    pub changed: u8,
    pub revision: u64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
#[allow(dead_code)]
pub struct RadicleSwfTraceResult {
    pub character_id: u16,
    pub depth: u16,
    pub colours: u32,
    pub edges: u32,
    pub changed: u8,
    pub revision: u64,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfEditTextInfo {
    pub character_id: u16,
    pub bounds: RadicleSwfRect,
    pub has_color: u8,
    pub color: u32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfEditTextFields {
    pub has_text: u8,
    pub text: *const u8,
    pub text_size: usize,
    pub has_color: u8,
    pub color: u32,
    pub has_bounds: u8,
    pub bounds: RadicleSwfRect,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfPlacementMatrixFields {
    pub has_scale: u8,
    pub scale_x: i32,
    pub scale_y: i32,
    pub has_rotate: u8,
    pub rotate0: i32,
    pub rotate1: i32,
    pub translate_x: i32,
    pub translate_y: i32,
}

#[repr(C)]
#[derive(Debug, Clone, Copy, Default)]
pub struct RadicleSwfAs3Info {
    pub hash: u64,
    pub text_size: usize,
    pub class_count: usize,
    pub function_count: usize,
    pub refused_count: usize,
}

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct RadicleSwfAs3Issue {
    pub status: u8,
    pub method: u32,
    pub body: u32,
    pub offset: u32,
    pub status_name: *const c_char,
    pub message: *const c_char,
}

zeroed_default!(
    RadicleSwfInfo,
    RadicleSwfCharacter,
    RadicleSwfAbcInfo,
    RadicleSwfClass,
    RadicleSwfMethod,
    RadicleSwfMethodPool,
    RadicleSwfFramesInstance,
    RadicleSwfEditTextFields,
    RadicleSwfAs3Issue,
);

pub(crate) type HistoryTextOut =
    unsafe extern "C" fn(*const RadicleSwfHistory, *mut *mut u8, *mut usize) -> i32;
pub(crate) type HistoryEdit =
    unsafe extern "C" fn(*mut RadicleSwfHistory, *mut RadicleSwfPlanResult) -> i32;
pub(crate) type HistoryCount = unsafe extern "C" fn(*const RadicleSwfHistory, *mut usize) -> i32;
pub(crate) type SwfIndexTextOut =
    unsafe extern "C" fn(*const RadicleSwf, usize, *mut *mut u8, *mut usize) -> i32;
pub(crate) type SwfCount = unsafe extern "C" fn(*const RadicleSwf, usize) -> usize;

macro_rules! swf_api {
    (
        $($field:ident : $symbol:literal => $ty:ty),* $(,)?
        ; optional $($opt_field:ident : $opt_symbol:literal => $opt_ty:ty),* $(,)?
    ) => {
        pub(crate) struct SwfFns {
            $(pub(crate) $field: $ty,)*
            $(pub(crate) $opt_field: Option<$opt_ty>,)*
        }

        impl SwfFns {
            #[cfg(test)]
            pub(crate) const SYMBOLS: &'static [&'static str] = &[$($symbol,)* $($opt_symbol),*];

            pub(crate) fn load(library: &Library) -> Option<Self> {
                unsafe {
                    Some(Self {
                        $($field: try_load_sym(library, $symbol)?,)*
                        $($opt_field: try_load_sym(library, $opt_symbol),)*
                    })
                }
            }
        }
    };
}

swf_api! {
    open_bytes: "radicle_swf_open_bytes" => unsafe extern "C" fn(*const u8, usize, *mut *mut RadicleSwf) -> i32,
    open_path: "radicle_swf_open_path" => unsafe extern "C" fn(*const c_char, *mut *mut RadicleSwf) -> i32,
    destroy: "radicle_swf_destroy" => unsafe extern "C" fn(*mut RadicleSwf),
    get_info: "radicle_swf_get_info" => unsafe extern "C" fn(*const RadicleSwf, *mut RadicleSwfInfo) -> i32,
    inspect_text: "radicle_swf_inspect_text" => unsafe extern "C" fn(*const RadicleSwf, *const c_char, *mut *mut u8, *mut usize) -> i32,
    avm1_disassemble: "radicle_swf_avm1_disassemble" => SwfIndexTextOut,
    bitmap_png: "radicle_swf_bitmap_png" => SwfIndexTextOut,
    bitmap_jpeg: "radicle_swf_bitmap_jpeg" => SwfIndexTextOut,
    shape_svg: "radicle_swf_shape_svg" => unsafe extern "C" fn(*const RadicleSwf, u16, *mut *mut u8, *mut usize) -> i32,
    morph_shape_svg: "radicle_swf_morph_shape_svg" => unsafe extern "C" fn(*const RadicleSwf, u16, u16, *mut *mut u8, *mut usize) -> i32,
    frame_svg: "radicle_swf_frame_svg" => unsafe extern "C" fn(*const RadicleSwf, u32, *mut *mut u8, *mut usize) -> i32,
    character_count: "radicle_swf_character_count" => unsafe extern "C" fn(*const RadicleSwf, *mut usize) -> i32,
    character_at: "radicle_swf_character_at" => unsafe extern "C" fn(*const RadicleSwf, usize, *mut RadicleSwfCharacter) -> i32,
    abc_count: "radicle_swf_abc_count" => unsafe extern "C" fn(*const RadicleSwf) -> usize,
    abc_info_at: "radicle_swf_abc_info_at" => unsafe extern "C" fn(*const RadicleSwf, usize, *mut RadicleSwfAbcInfo) -> i32,
    abc_class_count: "radicle_swf_abc_class_count" => SwfCount,
    abc_class_at: "radicle_swf_abc_class_at" => unsafe extern "C" fn(*const RadicleSwf, usize, usize, *mut RadicleSwfClass) -> i32,
    abc_script_count: "radicle_swf_abc_script_count" => SwfCount,
    abc_script_at: "radicle_swf_abc_script_at" => unsafe extern "C" fn(*const RadicleSwf, usize, usize, *mut RadicleSwfMethod) -> i32,
    abc_method_count: "radicle_swf_abc_method_count" => SwfCount,
    abc_method_at: "radicle_swf_abc_method_at" => unsafe extern "C" fn(*const RadicleSwf, usize, usize, *mut RadicleSwfMethodPool) -> i32,
    abc_method_disassemble: "radicle_swf_abc_method_disassemble" => unsafe extern "C" fn(*const RadicleSwf, usize, usize, *mut *mut u8, *mut usize) -> i32,
    abc_text: "radicle_swf_abc_text" => SwfIndexTextOut,
    abc_decompile_ex: "radicle_swf_abc_decompile_ex" => unsafe extern "C" fn(*const RadicleSwf, usize, i32, i32, u32, *mut *mut RadicleSwfAs3) -> i32,
    as3_destroy: "radicle_swf_as3_destroy" => unsafe extern "C" fn(*mut RadicleSwfAs3),
    as3_get_info: "radicle_swf_as3_get_info" => unsafe extern "C" fn(*const RadicleSwfAs3, *mut RadicleSwfAs3Info) -> i32,
    as3_text: "radicle_swf_as3_text" => unsafe extern "C" fn(*const RadicleSwfAs3, *mut *const c_char, *mut usize) -> i32,
    as3_issue_at: "radicle_swf_as3_issue_at" => unsafe extern "C" fn(*const RadicleSwfAs3, usize, *mut RadicleSwfAs3Issue) -> i32,
    frames_open: "radicle_swf_frames_open" => unsafe extern "C" fn(*const RadicleSwf, *mut *mut RadicleSwfFrames) -> i32,
    frames_destroy: "radicle_swf_frames_destroy" => unsafe extern "C" fn(*mut RadicleSwfFrames),
    frames_timeline_count: "radicle_swf_frames_timeline_count" => unsafe extern "C" fn(*const RadicleSwfFrames) -> usize,
    frames_timeline_at: "radicle_swf_frames_timeline_at" => unsafe extern "C" fn(*const RadicleSwfFrames, usize, *mut u16, *mut usize) -> i32,
    frames_instance_count: "radicle_swf_frames_instance_count" => unsafe extern "C" fn(*const RadicleSwfFrames, usize, usize, *mut usize) -> i32,
    frames_instance_at: "radicle_swf_frames_instance_at" => unsafe extern "C" fn(*const RadicleSwfFrames, usize, usize, usize, *mut RadicleSwfFramesInstance) -> i32,
    history_create: "radicle_swf_history_create" => unsafe extern "C" fn(*const RadicleSwf, *mut *mut RadicleSwfHistory) -> i32,
    history_destroy: "radicle_swf_history_destroy" => unsafe extern "C" fn(*mut RadicleSwfHistory),
    history_undo: "radicle_swf_history_undo" => HistoryEdit,
    history_redo: "radicle_swf_history_redo" => HistoryEdit,
    history_import_trace: "radicle_swf_history_import_trace" => unsafe extern "C" fn(*mut RadicleSwfHistory, *const u8, usize, u32, f64, *mut RadicleSwfTraceResult) -> i32,
    history_revision: "radicle_swf_history_revision" => unsafe extern "C" fn(*const RadicleSwfHistory) -> u64,
    history_undo_count: "radicle_swf_history_undo_count" => HistoryCount,
    history_redo_count: "radicle_swf_history_redo_count" => HistoryCount,
    history_write_bytes: "radicle_swf_history_write_bytes" => HistoryTextOut,
    placements_json: "radicle_swf_placements_json" => HistoryTextOut,
    action_tags_json: "radicle_swf_action_tags_json" => HistoryTextOut,
    placement_list_json: "radicle_swf_placement_list_json" => unsafe extern "C" fn(*const RadicleSwfHistory, u16, *mut *mut u8, *mut usize) -> i32,
    placement_matrix_at: "radicle_swf_placement_matrix_at" => unsafe extern "C" fn(*const RadicleSwfHistory, usize, *mut RadicleSwfPlacementMatrixFields) -> i32,
    set_placement_depth: "radicle_swf_set_placement_depth" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, u16, *mut RadicleSwfPlanResult) -> i32,
    set_placement_transform: "radicle_swf_set_placement_transform" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, i32, i32, i32, i32, i32, i32, *mut RadicleSwfPlanResult) -> i32,
    insert_placement_keyframe: "radicle_swf_insert_placement_keyframe" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, u32, *mut RadicleSwfPlanResult) -> i32,
    frame_label_rows: "radicle_swf_frame_label_rows" => unsafe extern "C" fn(*const RadicleSwfHistory, u16, *mut *mut *mut c_char, *mut usize) -> i32,
    frame_label_add: "radicle_swf_frame_label_add" => unsafe extern "C" fn(*mut RadicleSwfHistory, u16, u32, *const c_char, *mut RadicleSwfPlanResult) -> i32,
    frame_label_rename: "radicle_swf_frame_label_rename" => unsafe extern "C" fn(*mut RadicleSwfHistory, u16, usize, *const c_char, *mut RadicleSwfPlanResult) -> i32,
    frame_label_remove: "radicle_swf_frame_label_remove" => unsafe extern "C" fn(*mut RadicleSwfHistory, u16, usize, *mut RadicleSwfPlanResult) -> i32,
    edit_text_read: "radicle_swf_edit_text_read" => unsafe extern "C" fn(*const RadicleSwfHistory, usize, *mut RadicleSwfEditTextInfo, *mut *mut u8, *mut usize) -> i32,
    edit_text_apply: "radicle_swf_edit_text_apply" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, *const RadicleSwfEditTextFields, *mut RadicleSwfPlanResult) -> i32,
    history_abc_text_edit: "radicle_swf_history_abc_text_edit" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, u32, usize, *const u8, usize, u8, *mut RadicleSwfPlanResult) -> i32,
    history_abc_apply_text: "radicle_swf_history_abc_apply_text" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, *const u8, usize, *mut RadicleSwfPlanResult) -> i32,
    history_abc_compile_as3: "radicle_swf_history_abc_compile_as3" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, u32, *const u8, usize, *mut RadicleSwfPlanResult) -> i32,
    history_abc_edit_as3_class: "radicle_swf_history_abc_edit_as3_class" => unsafe extern "C" fn(*mut RadicleSwfHistory, usize, u32, u32, *const u8, usize, *mut RadicleSwfPlanResult) -> i32,
    archive_load_order: "radicle_archive_load_order" => unsafe extern "C" fn(*const c_char, *const *const c_char, usize, *const *const c_char, usize, *mut *mut *mut c_char, *mut usize) -> i32,
    ; optional
    archive_load_order_roots: "radicle_archive_load_order_roots" => unsafe extern "C" fn(*const RadicleStringList, *const RadicleStringList, *const RadicleStringList, *mut *mut *mut c_char, *mut usize) -> i32,
    ini_archive_list: "radicle_ini_archive_list" => unsafe extern "C" fn(*const c_char, *const c_char, *mut *mut *mut c_char, *mut usize) -> i32,
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::mem::{align_of, size_of};
    use std::path::Path;

    #[test]
    fn struct_layouts_match_the_64_bit_c_abi() {
        if size_of::<usize>() != 8 {
            return;
        }
        assert_eq!(size_of::<RadicleSwfRect>(), 16);
        assert_eq!(size_of::<RadicleSwfTransform>(), 48);
        assert_eq!(size_of::<RadicleSwfBounds>(), 32);
        assert_eq!(size_of::<RadicleSwfPlanResult>(), 16);
        assert_eq!(size_of::<RadicleSwfEditTextInfo>(), 28);
        assert_eq!(size_of::<RadicleSwfPlacementMatrixFields>(), 32);
        assert_eq!(size_of::<RadicleSwfCharacter>(), 64);
        assert_eq!(size_of::<RadicleSwfAbcInfo>(), 40);
        assert_eq!(size_of::<RadicleSwfMethodPool>(), 56);
        assert_eq!(size_of::<RadicleSwfFramesInstance>(), 176);
        assert_eq!(size_of::<RadicleSwfInfo>(), 128);
        assert_eq!(align_of::<RadicleSwfFramesInstance>(), 8);
    }

    #[test]
    fn every_bound_symbol_is_declared_in_a_header() {
        if size_of::<usize>() != 8 {
            return;
        }
        let include = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../../Radicle/include/fo4");
        let headers: String = [
            "c_api_swf.h",
            "c_api_swf_as3.h",
            "c_api_swf_verbs.h",
            "c_api_env.h",
            "c_api_loadorder.h",
        ]
        .iter()
        .map(|name| std::fs::read_to_string(include.join(name)).expect("swf header readable"))
        .collect();
        for symbol in SwfFns::SYMBOLS {
            let declared = headers
                .lines()
                .any(|line| line.contains("RADICLE_API") && line.contains(&format!("{symbol}(")));
            assert!(
                declared,
                "{symbol} is not declared in the Radicle SWF headers"
            );
        }
    }
}
