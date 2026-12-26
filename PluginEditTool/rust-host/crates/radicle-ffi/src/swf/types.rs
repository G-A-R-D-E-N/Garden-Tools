#[derive(Debug, Clone, PartialEq)]
pub struct SwfInfo {
    pub format: u8,
    pub compression: u8,
    pub version: u8,
    pub action_script3: bool,
    pub frame_count: u16,
    pub file_length: u32,
    pub frame_rate: f32,
    pub tag_count: usize,
    pub symbol_count: usize,
    pub export_count: usize,
    pub frame_label_count: usize,
    pub abc_count: usize,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SwfCharacter {
    pub id: u16,
    pub kind: u8,
    pub tag_index: usize,
    pub name: String,
    pub imported_name: String,
}

#[derive(Debug, Clone, PartialEq)]
pub struct SwfInstance {
    pub instance_id: u32,
    pub depth: u16,
    pub character_id: u16,
    pub clip_depth: u16,
    pub has_bounds: bool,
    pub name: String,
    pub x: f64,
    pub y: f64,
    pub scale_x: f64,
    pub scale_y: f64,
    pub rotation: f64,
    pub bounds: [f64; 4],
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SwfTimeline {
    pub count: usize,
    pub character_id: u16,
    pub frame_count: usize,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SwfPlanResult {
    pub changed: bool,
    pub revision: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct SwfRect {
    pub x_min: i32,
    pub x_max: i32,
    pub y_min: i32,
    pub y_max: i32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SwfEditText {
    pub character_id: u16,
    pub text: String,
    pub color: Option<u32>,
    pub bounds: SwfRect,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SwfPlacementMatrix {
    pub scale: Option<(i32, i32)>,
    pub rotate: Option<(i32, i32)>,
    pub translate_x: i32,
    pub translate_y: i32,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SwfAbcMethod {
    pub index: usize,
    pub name: String,
    pub return_type: String,
    pub has_body: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SwfAbcBlock {
    pub index: usize,
    pub name: String,
    pub classes: Vec<String>,
    pub scripts: Vec<String>,
    pub methods: Vec<SwfAbcMethod>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum As3Language {
    As3 = 0,
    CSharp = 1,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum As3Scope {
    File = 0,
    Class = 1,
    Method = 2,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct As3Issue {
    pub status_name: String,
    pub message: String,
    pub method: Option<u32>,
    pub body: Option<u32>,
    pub offset: Option<u32>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct As3Decompile {
    pub text: String,
    pub class_count: usize,
    pub function_count: usize,
    pub issues: Vec<As3Issue>,
}
