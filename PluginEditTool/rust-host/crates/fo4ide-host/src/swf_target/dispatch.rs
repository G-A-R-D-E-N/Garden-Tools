use radicle_ffi::RadicleLibrary;
use serde_json::Value;

use super::{edit_ops, lock, query};
use super::{Call, Document, Out, SwfError, SwfTarget};

type OpenHandler = fn(&Call, &mut Option<Document>) -> Out;
type DocHandler = fn(&Call, &mut Document) -> Out;

fn open(c: &Call, slot: &mut Option<Document>) -> Out {
    let (movie, label) = c.target.open_loose(c.lib, c.text(0))?;
    c.target.adopt(slot, movie, label, false)
}

fn open_archived(c: &Call, slot: &mut Option<Document>) -> Out {
    let (movie, label) = c.target.open_from_archives(c.lib, c.text(0))?;
    c.target.adopt(slot, movie, label, true)
}

fn open_asset(c: &Call, slot: &mut Option<Document>) -> Out {
    let (movie, label, archived) = c.target.open_asset(c.lib, c.text(0))?;
    c.target.adopt(slot, movie, label, archived)
}

fn archive_swfs(c: &Call, _slot: &mut Option<Document>) -> Out {
    c.target.list_archives(c.lib)
}

const OPEN_HANDLERS: &[(&str, OpenHandler)] = &[
    ("Open", open),
    ("OpenArchived", open_archived),
    ("OpenAsset", open_asset),
    ("ArchiveSwfs", archive_swfs),
];

const DOC_HANDLERS: &[(&str, DocHandler)] = &[
    ("State", query::state),
    ("Characters", query::characters),
    ("Timeline", query::timeline),
    ("FrameLabels", query::frame_labels),
    ("Frame", query::frame),
    ("ReadEditText", query::read_edit_text),
    ("Placements", query::placements),
    ("PlacementList", query::placement_list),
    ("PlacementMatrix", query::placement_matrix),
    ("AbcBlocks", query::abc_blocks),
    ("Disassemble", query::disassemble),
    ("AbcText", query::abc_text),
    ("Decompile", query::decompile),
    ("InspectText", query::inspect_text),
    ("ActionTags", query::action_tags),
    ("Avm1Disassemble", query::avm1_disassemble),
    ("ShapeSvg", query::shape_svg),
    ("FrameSvg", query::frame_svg),
    ("BitmapPng", query::bitmap_png),
    ("BitmapJpeg", query::bitmap_jpeg),
    ("RenameLabel", edit_ops::rename_label),
    ("AddLabel", edit_ops::add_label),
    ("RemoveLabel", edit_ops::remove_label),
    ("EditEditText", edit_ops::edit_edit_text),
    ("SetDepth", edit_ops::set_depth),
    ("SetTransform", edit_ops::set_transform),
    ("InsertKeyframe", edit_ops::insert_keyframe),
    ("ImportBitmap", edit_ops::import_bitmap),
    ("InsertAbcInstruction", edit_ops::insert_abc_instruction),
    ("ReplaceAbcInstruction", edit_ops::replace_abc_instruction),
    ("ApplyAbcText", edit_ops::apply_abc_text),
    ("CompileAbcAs3", edit_ops::compile_abc_as3),
    ("EditAbcAs3Class", edit_ops::edit_abc_as3_class),
    ("Undo", edit_ops::undo),
    ("Redo", edit_ops::redo),
    ("Save", edit_ops::save),
    ("SaveTo", edit_ops::save_to),
];

fn find<T: Copy>(table: &[(&str, T)], method: &str) -> Option<T> {
    table
        .iter()
        .find(|(name, _)| *name == method)
        .map(|(_, handler)| *handler)
}

impl SwfTarget {
    pub(super) fn dispatch(&self, lib: &RadicleLibrary, method: &str, args: &[Value]) -> Out {
        let call = Call {
            target: self,
            lib,
            args,
        };
        let mut slot = lock(&self.document);
        if let Some(handler) = find(OPEN_HANDLERS, method) {
            return handler(&call, &mut slot);
        }
        let handler = find(DOC_HANDLERS, method)
            .ok_or_else(|| SwfError::text(format!("Unknown swf RPC method: {method}")))?;
        let doc = slot
            .as_mut()
            .ok_or_else(|| SwfError::text("no SWF document is open"))?;
        handler(&call, doc)
    }
}
