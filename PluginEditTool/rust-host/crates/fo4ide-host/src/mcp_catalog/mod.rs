mod editing;
mod files;
mod plugin;
mod quest;
mod records;
mod world;

use serde_json::{json, Map, Value};

use crate::mcp_tools::ToolDefinition;

// Constraint: (name, target, method, fields in RPC argument order, description); locked slots are never listed.
type Spec = (&'static str, &'static str, &'static str, &'static str, &'static str);

pub(crate) fn catalog_tools() -> impl Iterator<Item = ToolDefinition> {
    [records::TOOLS, plugin::TOOLS, editing::TOOLS, quest::TOOLS, world::TOOLS, files::TOOLS]
        .into_iter()
        .flatten()
        .map(define)
}

fn field_schema(kind: &str) -> Value {
    match kind {
        "i" => json!({"type": "integer"}),
        "n" => json!({"type": "number"}),
        "b" => json!({"type": "boolean"}),
        "o" => json!({"type": "object"}),
        "a" => json!({"type": "array"}),
        "j" => json!({}),
        "sid" => json!({"type": "integer", "description": "sessionId that open_plugin returned for patch_plugin; required when the call writes"}),
        _ => json!({"type": "string"}),
    }
}

fn define(spec: &Spec) -> ToolDefinition {
    let &(name, target, method, fields, description) = spec;
    let mut arg_order = Vec::new();
    let mut properties = Map::new();
    let mut required = Vec::new();
    for field in fields.split_whitespace() {
        let bare = field.trim_end_matches('?');
        let (key, kind) = bare.split_once(':').unwrap_or((bare, "s"));
        arg_order.push(key.to_string());
        properties.insert(key.to_string(), field_schema(kind));
        if !field.ends_with('?') {
            required.push(key.to_string());
        }
    }
    ToolDefinition {
        name: name.to_string(),
        description: description.to_string(),
        target: target.to_string(),
        method: method.to_string(),
        arg_order,
        input_schema: json!({
            "type": "object",
            "properties": properties,
            "required": required,
            "additionalProperties": false
        }),
    }
}
