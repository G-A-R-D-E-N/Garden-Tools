use std::fs;
use std::path::Path;

use radicle_ffi::swf::SwfRect;

use super::args::{i32_at, idx, parse_hex_color, u16_at, u32_at};
use super::session::snapshot;
use super::{Call, Document, Out, Step, SwfError};

pub(super) fn rename_label(c: &Call, doc: &mut Document) -> Out {
    let result = doc
        .history
        .rename_label(u16_at(c.args, 0), idx(c.args, 1), c.text(2));
    c.edited(doc, result)
}

pub(super) fn add_label(c: &Call, doc: &mut Document) -> Out {
    let result = doc
        .history
        .add_label(u16_at(c.args, 2), u32_at(c.args, 0), c.text(1));
    c.edited(doc, result)
}

pub(super) fn remove_label(c: &Call, doc: &mut Document) -> Out {
    let result = doc.history.remove_label(u16_at(c.args, 0), idx(c.args, 1));
    c.edited(doc, result)
}

pub(super) fn edit_edit_text(c: &Call, doc: &mut Document) -> Out {
    let color = parse_hex_color(c.text(2))?;
    let bounds = SwfRect {
        x_min: i32_at(c.args, 3),
        x_max: i32_at(c.args, 4),
        y_min: i32_at(c.args, 5),
        y_max: i32_at(c.args, 6),
    };
    let result = doc
        .history
        .edit_text_apply(idx(c.args, 0), c.text(1), color, bounds);
    c.edited(doc, result)
}

const MAX_IMAGE_FILE_BYTES: u64 = 64 * 1024 * 1024;

pub(super) fn import_bitmap(c: &Call, doc: &mut Document) -> Out {
    let path = c.target.require_under_roots(c.text(0))?;
    let size = fs::metadata(&path)
        .map_err(|_| SwfError::text("no image was found at that path"))?
        .len();
    if size > MAX_IMAGE_FILE_BYTES {
        return Err(SwfError::text("the image file is larger than 64 MB"));
    }
    let png = fs::read(&path)
        .map_err(|e| SwfError::text(format!("the image could not be read: {e}")))?;
    let tenths = u16_at(c.args, 2);
    let result = doc.history.import_trace(
        &png,
        u32::from(u16_at(c.args, 1)),
        f64::from(tenths) / 10.0,
    );
    c.edited(doc, result)
}

pub(super) fn set_depth(c: &Call, doc: &mut Document) -> Out {
    let result = doc
        .history
        .set_placement_depth(idx(c.args, 0), u16_at(c.args, 1));
    c.edited(doc, result)
}

pub(super) fn set_transform(c: &Call, doc: &mut Document) -> Out {
    let fields = [1, 2, 3, 4, 5, 6].map(|i| i32_at(c.args, i));
    let result = doc.history.set_placement_transform(idx(c.args, 0), fields);
    c.edited(doc, result)
}

pub(super) fn insert_keyframe(c: &Call, doc: &mut Document) -> Out {
    let result = doc
        .history
        .insert_placement_keyframe(idx(c.args, 0), u32_at(c.args, 1));
    c.edited(doc, result)
}

fn abc_instruction(c: &Call, doc: &mut Document, insert: bool) -> Out {
    let result = doc.history.abc_text_edit(
        idx(c.args, 0),
        u32_at(c.args, 1),
        idx(c.args, 2),
        c.text(3),
        insert,
    );
    c.edited(doc, result)
}

pub(super) fn insert_abc_instruction(c: &Call, doc: &mut Document) -> Out {
    abc_instruction(c, doc, true)
}

pub(super) fn replace_abc_instruction(c: &Call, doc: &mut Document) -> Out {
    abc_instruction(c, doc, false)
}

pub(super) fn apply_abc_text(c: &Call, doc: &mut Document) -> Out {
    let result = doc.history.abc_apply_text(idx(c.args, 0), c.text(1));
    c.edited(doc, result)
}

pub(super) fn compile_abc_as3(c: &Call, doc: &mut Document) -> Out {
    let result = doc
        .history
        .abc_compile_as3(idx(c.args, 0), u32_at(c.args, 1), c.text(2));
    c.edited(doc, result)
}

pub(super) fn edit_abc_as3_class(c: &Call, doc: &mut Document) -> Out {
    let result = doc.history.abc_edit_as3_class(
        idx(c.args, 0),
        u32_at(c.args, 1),
        u32_at(c.args, 2),
        c.text(3),
    );
    c.edited(doc, result)
}

pub(super) fn undo(c: &Call, doc: &mut Document) -> Out {
    let result = doc.history.undo()?;
    c.target.refresh(c.lib, doc, Step::Undo, result.changed)?;
    snapshot(doc, result.changed)
}

pub(super) fn redo(c: &Call, doc: &mut Document) -> Out {
    let result = doc.history.redo()?;
    c.target.refresh(c.lib, doc, Step::Redo, result.changed)?;
    snapshot(doc, result.changed)
}

pub(super) fn save(c: &Call, doc: &mut Document) -> Out {
    if doc.archived {
        return Err(SwfError::text(
            "the SWF came from a game archive, so it can only be saved with Save As",
        ));
    }
    let path = doc
        .path
        .clone()
        .ok_or_else(|| SwfError::text("the document has no path to save to"))?;
    c.target.write_to(c.lib, doc, Path::new(&path))
}

pub(super) fn save_to(c: &Call, doc: &mut Document) -> Out {
    let destination = c.text(0);
    if destination.trim().is_empty() {
        return Err(SwfError::text("SaveTo needs a destination path"));
    }
    let destination = c.target.require_under_roots(destination)?;
    c.target.write_to(c.lib, doc, &destination)
}
