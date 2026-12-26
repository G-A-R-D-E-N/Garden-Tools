use serde_json::{json, Value};

use crate::script::gate::add_file;
use crate::script::ops::{list_values, version_in};
use crate::script::state::{file_key, RunContext};
use crate::workspace_session::parse_form_key;

const FLAG_BITS: [u32; 4] = [0x400, 0x8000, 0x800, 0x20];

fn text(args: &[Value], index: usize) -> &str {
    args.get(index).and_then(Value::as_str).unwrap_or_default()
}

fn arg(args: &[Value], index: usize) -> Value {
    args.get(index).cloned().unwrap_or_default()
}

fn no_host(what: &str) -> Result<(), String> {
    Err(format!("{what} has no host operation"))
}

/// Refuses before the dry-run shortcut, so a dry run never promises a write that cannot happen.
pub(crate) fn supported(op: &str, args: &[Value]) -> Result<(), String> {
    if op == "backend.CreateRecord" {
        creatable(text(args, 1), args.get(2))
    } else {
        Ok(())
    }
}

// Constraint: the host reads only these payload keys; anything else would be silently dropped.
fn creatable(signature: &str, payload: Option<&Value>) -> Result<(), String> {
    // Constraint: an empty Lua table converts to an empty array.
    let Some(payload) = payload.filter(|p| !p.as_array().is_some_and(Vec::is_empty)) else {
        return Ok(());
    };
    let Some(fields) = payload.as_object() else {
        return Err("backend.CreateRecord payload must be a table".to_string());
    };
    let cell = signature.eq_ignore_ascii_case("CELL");
    for (key, value) in fields {
        let known = match key.as_str() {
            "schema" => true,
            "editorId" => value.is_string(),
            "worldspace" | "x" | "y" => cell,
            _ => false,
        };
        if !known {
            return no_host(&format!("backend.CreateRecord payload field {key}"));
        }
    }
    Ok(())
}

/// Returns the reply and whether a plugin changed.
pub(crate) fn apply(context: &RunContext, op: &str, plugin: &str, args: &[Value]) -> Result<(Value, bool), String> {
    let reply = match op {
        "backend.CreatePlugin" => return create_plugin(context, plugin),
        "backend.SetField" => set_field(context, args),
        "backend.SetRecordName" => set_name(context, plugin, args),
        "records.SetRecordFlags" => set_flags(context, plugin, args),
        "backend.CopyAsOverride" => context.backend("CopyAsOverride", args),
        "backend.CopyAsNewRecord" => copy_as_new(context, args),
        "backend.CreateRecord" => context.backend("CreateRecord", args),
        "backend.DeleteRecord" => context.backend("DeleteRecord", args),
        "backend.AddListItem" => add_list_item(context, plugin, &arg(args, 1), text(args, 2), text(args, 3)),
        "backend.AddFormListEntry" => add_form_list_entry(context, plugin, args),
        "backend.RemoveListItem" => remove_list_item(context, plugin, args),
        "backend.RemoveFormListEntry" => remove_form_list_entry(context, plugin, args),
        "backend.AddMasters" => context.backend("AddMasters", args),
        _ => Err(format!("{op} has no host operation")),
    }?;
    Ok((reply, true))
}

fn create_plugin(context: &RunContext, name: &str) -> Result<(Value, bool), String> {
    let reply = context.backend("CreatePlugin", &[Value::from(name)])?;
    let created = reply.as_str().is_some_and(|message| message.starts_with("Created "));
    let target = file_key(name) == file_key(&context.options.target_plugin);
    if !created && !target {
        return Err(format!(
            "plugin {name} already exists; scripts write only to the target plugin or files they create"
        ));
    }
    add_file(context, name);
    Ok((reply, created))
}

/// Splits `Path[3]` into the path and index that `SetRecordField` takes.
fn split_index(path: &str) -> (&str, u64) {
    path.strip_suffix(']')
        .and_then(|head| head.rsplit_once('['))
        .and_then(|(head, index)| Some((head, index.parse().ok()?)))
        .unwrap_or((path, 0))
}

fn set_field(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    if ["edid", "editorid"].contains(&text(args, 2).to_lowercase().as_str()) {
        return context.backend("SetRecordEditorId", &[arg(args, 0), arg(args, 1), arg(args, 3)]);
    }
    let (path, index) = split_index(text(args, 2));
    let sent = [arg(args, 0), arg(args, 1), Value::from(path), arg(args, 3), Value::from(index)];
    context.backend("SetRecordField", &sent)
}

fn set_name(context: &RunContext, plugin: &str, args: &[Value]) -> Result<Value, String> {
    if text(args, 2).is_empty() {
        return Err("backend.SetRecordName needs non-empty text".to_string());
    }
    let version = version_in(context, plugin, &arg(args, 1))?;
    let signature = version.get("signature").and_then(Value::as_str).unwrap_or_default();
    let sent = [arg(args, 0), arg(args, 1), Value::from(format!("{signature}\\Full")), arg(args, 2)];
    context.backend("SetRecordField", &sent)
}

// Constraint: take the stamp before reading, so the host refuses a write computed from older data.
fn edit_stamp(context: &RunContext, plugin: &str) -> Result<Value, String> {
    context.backend("GetEditStamp", &[Value::from(plugin)])
}

fn set_flags(context: &RunContext, plugin: &str, args: &[Value]) -> Result<Value, String> {
    let stamp = edit_stamp(context, plugin)?;
    let version = version_in(context, plugin, &arg(args, 1))?;
    let current = version.get("flags").and_then(Value::as_u64);
    let mut flags = current.ok_or("records.SetRecordFlags could not read the current flags")?;
    for (index, bit) in FLAG_BITS.iter().enumerate() {
        match args.get(index + 2) {
            None | Some(Value::Null) => {}
            Some(Value::Bool(true)) => flags |= u64::from(*bit),
            Some(Value::Bool(false)) => flags &= !u64::from(*bit),
            Some(_) => return Err("Record flag arguments must be boolean or omitted".to_string()),
        }
    }
    context.backend("SetRecordFlags", &[arg(args, 0), arg(args, 1), Value::from(flags), stamp])
}

fn copy_as_new(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let status = context.backend("CopyAsNewRecord", args)?;
    let key = status.get("formKey").and_then(Value::as_str);
    let key = key.ok_or("backend.CopyAsNewRecord reported no new FormKey")?;
    Ok(json!(format!("NEW record {key}")))
}

/// Turns a short field name such as `Keywords` into the schema path of that list.
fn list_path(version: &Value, field: &str) -> String {
    if field.contains('\\') {
        return field.to_string();
    }
    let suffix = format!("\\{}", field.to_lowercase());
    version
        .get("fields")
        .and_then(Value::as_array)
        .into_iter()
        .flatten()
        .filter_map(|cell| cell.get("path")?.as_str()?.strip_suffix("\\Count"))
        .find(|path| path.to_lowercase().ends_with(&suffix))
        .unwrap_or(field)
        .to_string()
}

fn form_key_of(context: &RunContext, value: &str) -> Result<String, String> {
    if parse_form_key(value).is_ok() {
        return Ok(value.to_string());
    }
    let info = context.host("records", "FindByEditorId", &[Value::from(value)])?;
    let key = info.get("formKey").and_then(Value::as_str);
    key.map(str::to_string)
        .ok_or_else(|| format!("'{value}' is not a FormKey and no loaded record has that EditorID"))
}

fn add_list_item(context: &RunContext, plugin: &str, key: &Value, field: &str, value: &str) -> Result<Value, String> {
    let path = list_path(&version_in(context, plugin, key)?, field);
    let target = form_key_of(context, value)?;
    let sent = [Value::from(plugin), key.clone(), Value::from(path), Value::from(target)];
    context.backend("AddListItem", &sent)
}

fn form_list_in(context: &RunContext, plugin: &str, key: &Value, op: &str) -> Result<Value, String> {
    let version = version_in(context, plugin, key)?;
    if version.get("signature").and_then(Value::as_str) != Some("FLST") {
        return Err(format!("{op} needs a FLST record"));
    }
    Ok(version)
}

fn add_form_list_entry(context: &RunContext, plugin: &str, args: &[Value]) -> Result<Value, String> {
    form_list_in(context, plugin, &arg(args, 1), "backend.AddFormListEntry")?;
    add_list_item(context, plugin, &arg(args, 1), "FLST\\Items", text(args, 2))
}

fn remove_form_list_entry(context: &RunContext, plugin: &str, args: &[Value]) -> Result<Value, String> {
    let index = args.get(2).and_then(Value::as_u64);
    let index = index.ok_or("backend.RemoveFormListEntry needs a whole, non-negative index")?;
    let stamp = edit_stamp(context, plugin)?;
    form_list_in(context, plugin, &arg(args, 1), "backend.RemoveFormListEntry")?;
    let sent = [arg(args, 0), arg(args, 1), Value::from("FLST\\Items"), Value::from(index), stamp];
    context.backend("RemoveFormLinkListElement", &sent)
}

fn same_key(left: &str, right: &str) -> bool {
    match (parse_form_key(left), parse_form_key(right)) {
        (Ok((id, plugin)), Ok((other, owner))) => id == other && plugin.eq_ignore_ascii_case(&owner),
        _ => false,
    }
}

fn remove_list_item(context: &RunContext, plugin: &str, args: &[Value]) -> Result<Value, String> {
    let stamp = edit_stamp(context, plugin)?;
    let version = version_in(context, plugin, &arg(args, 1))?;
    let path = list_path(&version, text(args, 2));
    let target = form_key_of(context, text(args, 3))?;
    let index = list_values(&version, &path)
        .iter()
        .position(|item| same_key(item, &target))
        .ok_or_else(|| format!("{} is not in {path}", text(args, 3)))?;
    let sent = [arg(args, 0), arg(args, 1), Value::from(path), Value::from(index), stamp];
    context.backend("RemoveFormLinkListElement", &sent)
}
