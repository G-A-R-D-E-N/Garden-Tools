use serde_json::json;

use crate::mcp_tools::ToolDefinition;

fn tool(name: &str, method: &str, description: &str, required: &str) -> ToolDefinition {
    ToolDefinition {
        name: name.to_string(),
        description: description.to_string(),
        target: "imageTools".to_string(),
        method: method.to_string(),
        arg_order: vec!["request".to_string()],
        input_schema: json!({
            "type": "object",
            "properties": { "request": {"type": "object", "description": required} },
            "required": ["request"],
            "additionalProperties": false
        }),
    }
}

pub(crate) fn image_tool_definitions() -> Vec<ToolDefinition> {
    vec![
        tool(
            "image_process",
            "Process",
            "Convert, resize or colour-quantize one DDS or PNG file and write the result (.dds or .png by output extension). Optional keys: max_side, width, height, no_upscale, filter (nearest, box, bilinear, lanczos), format (auto, rgba8, bc1, bc3, bc4, bc5, bc7), mips, colours (2-256), archive (a .ba2; input is then an entry path inside it).",
            "input and output are required",
        ),
        tool(
            "image_batch_resize",
            "BatchResize",
            "Resize every DDS and PNG in a folder to each listed longest-side size. Optional keys: ignore (file name parts to skip), recurse, per_size_folders, no_upscale, filter, format, mips, colours, archive (a .ba2; folder is then a folder inside it, empty for all of it with recurse).",
            "folder and sizes are required; output_folder defaults to the configured OutputFolder",
        ),
        tool(
            "image_colour_report",
            "ColourReport",
            "Count the colours of one DDS or PNG, or of all of them in a folder: unique colours, most used colours with share, average and alpha totals.",
            "path is required; optional recurse, top and archive (a .ba2; path is then an entry or folder inside it)",
        ),
        tool(
            "palette_generate",
            "Palette",
            "Build the greyscale remap texture and palette gradient texture of a diffuse. Set write with output_remap and output_gradient (.dds) to save them. Optional keys: manual, zones (1-16), merge (0-1), edits [{op: brush|flood|erase, zone, x, y, radius, tolerance}], variants [{name, colours: [\"#rrggbb\" or null per zone id]}], gradient_width, row_height, gradient_style (shaded keeps source shading, banded is one flat colour per zone, smooth blends between zones), remap_format (default rgba8, lossless), gradient_format (default rgba8), preview_size. The reply lists the grayscale-to-palette scale of each variant. archive (a .ba2) makes input an entry path inside it.",
            "input is required",
        ),
        tool(
            "image_list_archive",
            "ListArchiveImages",
            "List the .dds and .png entries of a BA2 archive, at most 2000. Optional query keeps entries whose path contains it.",
            "archive is required; optional query",
        ),
    ]
}
