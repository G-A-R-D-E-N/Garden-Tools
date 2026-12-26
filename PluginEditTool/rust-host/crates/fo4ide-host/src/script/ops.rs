use std::collections::HashSet;

use serde_json::{json, Value};

use crate::script::state::{file_key, RunContext};

fn text<'a>(value: &'a Value, key: &str) -> &'a str {
    value.get(key).and_then(Value::as_str).unwrap_or_default()
}

fn items<'a>(value: &'a Value, key: &str) -> &'a [Value] {
    value.get(key).and_then(Value::as_array).map_or(&[], Vec::as_slice)
}

fn arg(args: &[Value], index: usize) -> Value {
    args.get(index).cloned().unwrap_or_else(|| Value::String(String::new()))
}

pub(crate) fn read(context: &RunContext, op: &str, args: &[Value]) -> Result<Value, String> {
    match op {
        "backend.GetEditablePlugins" => context.backend("GetEditablePlugins", args),
        "backend.GetLoadOrderSummary" => context.backend("GetLoadOrderSummary", args),
        "backend.GetRecordsGrid" => context.backend("GetRecordsGrid", args),
        "backend.GetRecordPluginMatrix" => context.backend("GetRecordPluginMatrix", args),
        "masters.List" => context.backend("List", args),
        "backend.GetActivePlugins" => active_plugins(context),
        "backend.GetPluginRecordTypes" => record_types(context, args),
        "backend.GetRecordsOfType" => records_of_type(context, args),
        "backend.GetRecordDetails" => record_details(context, args),
        "backend.GetConflictMatrix" => conflict_matrix(context, args),
        "backend.GetReferencedBy" => referenced_by(context, args),
        "backend.SearchRecords" => search(context, args),
        "backend.ResolveEditorId" => resolve_editor_id(context, args),
        "backend.GetFormListEntries" => form_list_entries(context, args),
        _ => Err(format!("operation is not available to scripts: {op}")),
    }
}

fn active_plugins(context: &RunContext) -> Result<Value, String> {
    let summary = context.backend("GetLoadOrderSummary", &[])?;
    let editable = context.backend("GetEditablePlugins", &[])?;
    let editable: HashSet<String> =
        editable.as_array().into_iter().flatten().filter_map(Value::as_str).map(file_key).collect();
    let mut rows: Vec<Value> = items(&summary, "pluginDetails")
        .iter()
        .map(|row| {
            let mut row = row.clone();
            row["Editable"] = Value::Bool(editable.contains(&file_key(text(&row, "Name"))));
            row
        })
        .collect();
    for name in context.added.borrow().iter() {
        if !rows.iter().any(|row| file_key(text(row, "Name")) == file_key(name)) {
            rows.push(json!({ "Name": name, "LoadOrder": rows.len(), "Editable": true }));
        }
    }
    Ok(Value::Array(rows))
}

fn record_types(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let reply = context.backend("GetPluginRecordTypes", args)?;
    let rows = reply.as_array().into_iter().flatten().map(|row| {
        let count = row.get("count").and_then(Value::as_u64).unwrap_or_default();
        Value::String(format!("{} ({count})", text(row, "signature")))
    });
    Ok(Value::Array(rows.collect()))
}

/// Names in load order, the order `pluginIndex` counts in.
fn plugin_names(context: &RunContext) -> Result<Vec<Value>, String> {
    let reply = context.backend("GetActivePlugins", &[])?;
    Ok(reply.as_array().cloned().unwrap_or_default())
}

fn plugin_at(names: &[Value], row: &Value) -> Value {
    let index = row.get("pluginIndex").and_then(Value::as_u64);
    index.and_then(|i| names.get(i as usize)).cloned().unwrap_or(Value::Null)
}

fn winner_row(names: &[Value], row: &Value) -> Value {
    json!({
        "FormKey": text(row, "formKey"),
        "EditorID": text(row, "editorId"),
        "Type": text(row, "signature"),
        "Plugin": plugin_at(names, row),
    })
}

fn records_of_type(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let reply = context.backend("GetRecordsOfType", args)?;
    let names = plugin_names(context)?;
    Ok(items(&reply, "rows").iter().map(|row| winner_row(&names, row)).collect())
}

fn search(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let limit = args.get(8).cloned().unwrap_or(Value::Null);
    let reply = context.host("records", "SearchRecords", &[arg(args, 0), arg(args, 1), limit])?;
    let names = plugin_names(context)?;
    Ok(items(&reply, "hits").iter().map(|row| winner_row(&names, row)).collect())
}

fn resolve_editor_id(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let info = context.host("records", "FindByEditorId", &[arg(args, 0)])?;
    Ok(winner_row(&plugin_names(context)?, &info))
}

fn referenced_by(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let hits = context.host("records", "GetReferencedBy", &[arg(args, 0)])?;
    let mut seen = HashSet::new();
    let mut rows = Vec::new();
    for hit in hits.as_array().into_iter().flatten() {
        context.alive()?;
        let key = text(hit, "formKey");
        if !seen.insert(key.to_lowercase()) {
            continue;
        }
        let info = context.host("records", "GetRecordInfo", &[Value::from(key)]).unwrap_or_default();
        rows.push(json!({
            "Plugin": text(hit, "plugin"),
            "FormKey": key,
            "EditorID": text(&info, "editorId"),
            "Type": text(&info, "signature"),
        }));
    }
    Ok(Value::Array(rows))
}

/// Every version of a record, lowest load order first, unsaved edits included.
pub(crate) fn versions(context: &RunContext, key: &Value) -> Result<Vec<Value>, String> {
    let reply = context.backend("GetConflictMatrix", std::slice::from_ref(key))?;
    match reply {
        Value::Array(rows) if !rows.is_empty() => Ok(rows),
        _ => Err(format!("RecordNotFound: no loaded plugin contains {}", key.as_str().unwrap_or("?"))),
    }
}

pub(crate) fn version_in(context: &RunContext, plugin: &str, key: &Value) -> Result<Value, String> {
    versions(context, key)?
        .into_iter()
        .rev()
        .find(|row| text(row, "plugin").eq_ignore_ascii_case(plugin))
        .ok_or_else(|| format!("RecordNotFound: the record is not present in {plugin}"))
}

fn record_details(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let key = arg(args, 0);
    let rows = versions(context, &key)?;
    let winner = rows.last().cloned().unwrap_or_default();
    Ok(json!({
        "FormKey": key,
        "EditorId": text(&winner, "editorId"),
        "Signature": text(&winner, "signature"),
        "Winner": text(&winner, "plugin"),
        "File": text(&winner, "plugin"),
    }))
}

fn field<'a>(version: &'a Value, path: &str) -> Option<&'a Value> {
    items(version, "fields").iter().find(|field| text(field, "path") == path)
}

fn conflict_matrix(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let versions = versions(context, &arg(args, 0))?;
    let mut seen = HashSet::new();
    let paths: Vec<&str> = versions
        .iter()
        .flat_map(|version| items(version, "fields"))
        .map(|field| text(field, "path"))
        .filter(|path| seen.insert(*path))
        .collect();
    let rows: Vec<Value> = paths
        .into_iter()
        .map(|path| {
            let cells: Vec<Option<&Value>> = versions.iter().map(|v| field(v, path)).collect();
            let values: Vec<&str> = cells.iter().map(|c| c.map_or("", |c| text(c, "value"))).collect();
            let editable: Vec<bool> = cells
                .iter()
                .map(|c| c.and_then(|c| c.get("editable")).and_then(Value::as_bool).unwrap_or(false))
                .collect();
            json!({ "Field": path, "Values": values, "Editable": editable, "Group": "Semantic" })
        })
        .collect();
    let plugins: Vec<&str> = versions.iter().map(|v| text(v, "plugin")).collect();
    Ok(json!({ "Plugins": plugins, "Rows": rows }))
}

/// The items of one list field, in list order.
pub(crate) fn list_values<'a>(version: &'a Value, path: &str) -> Vec<&'a str> {
    let prefix = format!("{path}[");
    items(version, "fields")
        .iter()
        .filter(|field| text(field, "path").starts_with(&prefix))
        .map(|field| text(field, "value"))
        .collect()
}

fn form_list_entries(context: &RunContext, args: &[Value]) -> Result<Value, String> {
    let plugin = arg(args, 0);
    let key = arg(args, 1);
    let version = version_in(context, plugin.as_str().unwrap_or_default(), &key)?;
    if text(&version, "signature") != "FLST" {
        return Err("backend.GetFormListEntries needs a FLST record".to_string());
    }
    let entries = list_values(&version, "FLST\\Items");
    Ok(json!({ "formKey": key, "count": entries.len(), "entries": entries }))
}
