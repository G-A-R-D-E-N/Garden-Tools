use radicle_ffi::swf::{As3Language, As3Scope, SwfAbcBlock, SwfEditText};
use serde_json::{json, Value};

use super::args::{idx, integer_arg, parse_label_row, u16_at, u32_at};
use super::session::snapshot;
use super::{Call, Document, Out, SwfError};
use crate::preview_target::encode_base64;

pub(super) fn kind_name(kind: u8) -> String {
    match kind {
        0 => "Shape",
        1 => "Morph",
        2 => "Bitmap",
        3 => "Text",
        4 => "EditText",
        5 => "Font",
        6 => "Sprite",
        7 => "Button",
        8 => "Sound",
        9 => "Video",
        10 => "Imported",
        other => return other.to_string(),
    }
    .to_string()
}

fn parse_array(text: &str, what: &str) -> Result<Vec<Value>, SwfError> {
    match serde_json::from_str::<Value>(text) {
        Ok(Value::Array(items)) => Ok(items),
        _ => Err(SwfError::text(format!("the {what} list did not parse"))),
    }
}

fn edit_text_json(text: SwfEditText) -> Value {
    json!({
        "id": text.character_id,
        "text": text.text,
        "color": text.color.map(|c| format!("{c:08X}")).unwrap_or_default(),
        "x0": text.bounds.x_min,
        "x1": text.bounds.x_max,
        "y0": text.bounds.y_min,
        "y1": text.bounds.y_max,
    })
}

fn abc_block_json(block: SwfAbcBlock) -> Value {
    let methods: Vec<Value> = block
        .methods
        .into_iter()
        .map(|m| {
            json!({
                "index": m.index,
                "name": m.name,
                "returnType": m.return_type,
                "hasBody": m.has_body,
            })
        })
        .collect();
    json!({
        "abc": block.index,
        "name": block.name,
        "classes": block.classes,
        "scripts": block.scripts,
        "methods": methods,
    })
}

fn parse_language(name: &str) -> Result<As3Language, SwfError> {
    match name {
        "as3" => Ok(As3Language::As3),
        "csharp" => Ok(As3Language::CSharp),
        other => Err(SwfError::text(format!(
            "unknown decompile language: {other}"
        ))),
    }
}

fn parse_scope(name: &str) -> Result<As3Scope, SwfError> {
    match name {
        "file" => Ok(As3Scope::File),
        "class" => Ok(As3Scope::Class),
        "method" => Ok(As3Scope::Method),
        other => Err(SwfError::text(format!("unknown decompile scope: {other}"))),
    }
}

fn i64_field(item: &Value, key: &str) -> i64 {
    item.get(key).and_then(Value::as_i64).unwrap_or(0)
}

fn bool_field(item: &Value, key: &str) -> bool {
    item.get(key).and_then(Value::as_bool).unwrap_or(false)
}

pub(super) fn state(_c: &Call, doc: &mut Document) -> Out {
    snapshot(doc, false)
}

pub(super) fn characters(_c: &Call, doc: &mut Document) -> Out {
    let rows: Vec<Value> = doc
        .movie
        .characters()?
        .into_iter()
        .map(|c| {
            json!({
                "id": c.id,
                "tagIndex": c.tag_index,
                "name": c.name,
                "imported": c.imported_name,
                "kind": kind_name(c.kind),
            })
        })
        .collect();
    Ok(json!({ "characters": rows }))
}

pub(super) fn timeline(c: &Call, doc: &mut Document) -> Out {
    let timeline = doc.movie.timeline(idx(c.args, 0))?;
    Ok(json!({
        "characterId": timeline.character_id,
        "frameCount": timeline.frame_count,
        "count": timeline.count,
    }))
}

pub(super) fn frame_labels(c: &Call, doc: &mut Document) -> Out {
    let rows = doc.history.frame_label_rows(u16_at(c.args, 0))?;
    let mut labels = Vec::with_capacity(rows.len());
    for row in &rows {
        let (label_index, frame, name) = parse_label_row(row)
            .ok_or_else(|| SwfError::text("the frame label row did not parse"))?;
        labels.push(json!({ "labelIndex": label_index, "frame": frame, "name": name }));
    }
    Ok(json!({ "labels": labels }))
}

pub(super) fn frame(c: &Call, doc: &mut Document) -> Out {
    let rows: Vec<Value> = doc
        .movie
        .frame_instances(idx(c.args, 0), idx(c.args, 1))?
        .into_iter()
        .map(|i| {
            json!({
                "depth": i.depth,
                "character": i.character_id,
                "name": i.name,
                "x": i.x,
                "y": i.y,
                "scaleX": i.scale_x,
                "scaleY": i.scale_y,
                "rotation": i.rotation,
                "instanceId": i.instance_id,
                "boundsX": i.bounds[0],
                "boundsY": i.bounds[1],
                "boundsWidth": i.bounds[2],
                "boundsHeight": i.bounds[3],
                "hasBounds": i.has_bounds,
                "clipDepth": i.clip_depth,
            })
        })
        .collect();
    Ok(json!({ "rows": rows }))
}

pub(super) fn read_edit_text(c: &Call, doc: &mut Document) -> Out {
    Ok(edit_text_json(doc.history.edit_text_read(idx(c.args, 0))?))
}

pub(super) fn placements(_c: &Call, doc: &mut Document) -> Out {
    let parsed = parse_array(&doc.history.placements_json()?, "placement")?;
    let rows: Vec<Value> = parsed
        .iter()
        .map(|item| {
            json!({
                "tagIndex": i64_field(item, "tag_index"),
                "depth": i64_field(item, "depth"),
                "insideSprite": bool_field(item, "inside_sprite"),
                "character": item.get("character_id").cloned().unwrap_or(Value::Null),
            })
        })
        .collect();
    Ok(json!({ "placements": rows }))
}

pub(super) fn placement_list(c: &Call, doc: &mut Document) -> Out {
    let parsed = parse_array(
        &doc.history.placement_list_json(u16_at(c.args, 0))?,
        "placement",
    )?;
    Ok(json!({ "placements": parsed }))
}

pub(super) fn placement_matrix(c: &Call, doc: &mut Document) -> Out {
    let m = doc.history.placement_matrix(idx(c.args, 0))?;
    Ok(json!({
        "hasScale": m.scale.is_some(),
        "scaleX": m.scale.map_or(0, |s| s.0),
        "scaleY": m.scale.map_or(0, |s| s.1),
        "hasRotate": m.rotate.is_some(),
        "rotate0": m.rotate.map_or(0, |r| r.0),
        "rotate1": m.rotate.map_or(0, |r| r.1),
        "x": m.translate_x,
        "y": m.translate_y,
    }))
}

pub(super) fn abc_blocks(_c: &Call, doc: &mut Document) -> Out {
    let blocks: Vec<Value> = doc
        .movie
        .abc_blocks()?
        .into_iter()
        .map(abc_block_json)
        .collect();
    Ok(json!({ "blocks": blocks }))
}

pub(super) fn disassemble(c: &Call, doc: &mut Document) -> Out {
    let text = doc
        .movie
        .abc_method_disassemble(idx(c.args, 0), idx(c.args, 1))?;
    Ok(json!({ "text": text }))
}

pub(super) fn abc_text(c: &Call, doc: &mut Document) -> Out {
    Ok(json!({ "text": doc.movie.abc_text(idx(c.args, 0))? }))
}

pub(super) fn decompile(c: &Call, doc: &mut Document) -> Out {
    let language = parse_language(c.text(1))?;
    let scope = parse_scope(c.text(2))?;
    let out = doc
        .movie
        .abc_decompile(idx(c.args, 0), language, scope, u32_at(c.args, 3))?;
    let issues: Vec<Value> = out
        .issues
        .iter()
        .map(|i| {
            json!({
                "status": i.status_name,
                "message": i.message,
                "method": i.method,
                "body": i.body,
                "offset": i.offset,
            })
        })
        .collect();
    Ok(json!({
        "text": out.text,
        "classCount": out.class_count,
        "functionCount": out.function_count,
        "issues": issues,
    }))
}

pub(super) fn inspect_text(_c: &Call, doc: &mut Document) -> Out {
    let label = doc.path.clone().unwrap_or_else(|| "<bytes>".to_string());
    Ok(json!({ "text": doc.movie.inspect_text(&label)? }))
}

pub(super) fn action_tags(_c: &Call, doc: &mut Document) -> Out {
    let parsed = parse_array(&doc.history.action_tags_json()?, "action tag")?;
    let tags: Vec<Value> = parsed
        .iter()
        .map(|item| {
            json!({
                "tagIndex": i64_field(item, "tag_index"),
                "code": i64_field(item, "code"),
                "insideSprite": bool_field(item, "inside_sprite"),
            })
        })
        .collect();
    Ok(json!({ "tags": tags }))
}

pub(super) fn avm1_disassemble(c: &Call, doc: &mut Document) -> Out {
    Ok(json!({ "text": doc.movie.avm1_disassemble(idx(c.args, 0))? }))
}

pub(super) fn shape_svg(c: &Call, doc: &mut Document) -> Out {
    let svg = match c.args.get(1) {
        None => doc.movie.shape_svg(u16_at(c.args, 0))?,
        Some(ratio) => match integer_arg(ratio).and_then(|r| u16::try_from(r).ok()) {
            Some(ratio) => doc.movie.morph_shape_svg(u16_at(c.args, 0), ratio)?,
            None => {
                return Err(SwfError::text(
                    "argument 1 must be an integer from 0..65535",
                ))
            }
        },
    };
    Ok(json!({ "svg": svg }))
}

pub(super) fn frame_svg(c: &Call, doc: &mut Document) -> Out {
    Ok(json!({ "svg": doc.movie.frame_svg(u32_at(c.args, 0))? }))
}

pub(super) fn bitmap_png(c: &Call, doc: &mut Document) -> Out {
    Ok(json!({ "png": encode_base64(&doc.movie.bitmap_png(idx(c.args, 0))?) }))
}

pub(super) fn bitmap_jpeg(c: &Call, doc: &mut Document) -> Out {
    Ok(json!({ "jpeg": encode_base64(&doc.movie.bitmap_jpeg(idx(c.args, 0))?) }))
}
