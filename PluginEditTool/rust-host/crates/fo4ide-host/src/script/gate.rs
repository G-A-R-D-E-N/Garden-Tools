use std::sync::atomic::Ordering;

use serde_json::Value;

use crate::script::state::{file_key, Halt, RunContext};
use crate::script::{edits, ops};

const CREATE_PLUGIN: &str = "backend.CreatePlugin";

// Constraint: default deny. Only operations listed here may run during a dry run.
const READS: [&str; 14] = [
    "backend.GetEditablePlugins",
    "backend.GetActivePlugins",
    "backend.GetLoadOrderSummary",
    "backend.GetPluginRecordTypes",
    "backend.GetRecordsOfType",
    "backend.GetRecordsGrid",
    "backend.GetRecordDetails",
    "backend.GetConflictMatrix",
    "backend.GetReferencedBy",
    "backend.SearchRecords",
    "backend.ResolveEditorId",
    "backend.GetFormListEntries",
    "backend.GetRecordPluginMatrix",
    "masters.List",
];

/// Mutating operations with the position of the plugin they write.
const WRITES: [(&str, usize); 13] = [
    (CREATE_PLUGIN, 0),
    ("backend.SetField", 0),
    ("backend.CopyAsOverride", 2),
    ("backend.CopyAsNewRecord", 2),
    ("backend.CreateRecord", 0),
    ("backend.DeleteRecord", 0),
    ("backend.AddMasters", 0),
    ("backend.AddListItem", 0),
    ("backend.RemoveListItem", 0),
    ("backend.AddFormListEntry", 0),
    ("backend.RemoveFormListEntry", 0),
    ("backend.SetRecordName", 0),
    ("records.SetRecordFlags", 0),
];

/// `Ok(None)` is a dry run that skipped a write.
pub(crate) fn call(context: &RunContext, op: &str, args: &[Value]) -> Result<Option<Value>, String> {
    context.alive()?;
    if READS.contains(&op) {
        return ops::read(context, op, args).map(Some);
    }
    match WRITES.iter().find(|(name, _)| *name == op) {
        Some((_, position)) => write(context, op, *position, args),
        None => Err(format!("operation is not available to scripts: {op}")),
    }
}

fn editable(context: &RunContext, key: &str) -> Result<bool, String> {
    if context.added.borrow().iter().any(|name| file_key(name) == key) {
        return Ok(true);
    }
    if context.editable.borrow().is_none() {
        let reply = context.backend("GetEditablePlugins", &[])?;
        let names = reply.as_array().into_iter().flatten().filter_map(Value::as_str);
        let set = names.map(file_key).collect();
        context.editable.replace(Some(set));
    }
    Ok(context.editable.borrow().as_ref().is_some_and(|set| set.contains(key)))
}

fn require_target(context: &RunContext, plugin: &str) -> Result<(), String> {
    let key = file_key(plugin);
    if !context.writable.borrow().contains(&key) {
        return Err(format!(
            "plugin {plugin} is not writable in this run; scripts write only to the target plugin or files they create"
        ));
    }
    if !editable(context, &key)? {
        return Err(format!("plugin {plugin} is read-only"));
    }
    Ok(())
}

fn preview(args: &[Value]) -> String {
    let mut text = Value::from(args.to_vec()).to_string();
    if let Some((end, _)) = text.char_indices().nth(200) {
        text.truncate(end);
        text.push_str("...");
    }
    text
}

pub(crate) fn add_file(context: &RunContext, name: &str) {
    context.writable.borrow_mut().insert(file_key(name));
    let mut added = context.added.borrow_mut();
    if !added.iter().any(|known| file_key(known) == file_key(name)) {
        added.push(name.to_string());
    }
}

fn record_written(context: &RunContext, plugin: &str) {
    let mut written = context.written.borrow_mut();
    if !written.iter().any(|known| file_key(known) == file_key(plugin)) {
        written.push(plugin.to_string());
    }
}

fn write(context: &RunContext, op: &str, position: usize, args: &[Value]) -> Result<Option<Value>, String> {
    let plugin = args
        .get(position)
        .and_then(Value::as_str)
        .filter(|name| !name.is_empty())
        .ok_or_else(|| format!("{op} needs a plugin name argument"))?;
    let creating = op == CREATE_PLUGIN;
    if !creating {
        require_target(context, plugin)?;
    }
    edits::supported(op, args)?;
    let control = &context.control;
    let used = control.writes.load(Ordering::SeqCst) + control.would_change.load(Ordering::SeqCst);
    if used >= context.options.max_writes {
        context.halt(Halt::WriteCap);
        context.alive()?;
    }
    if context.options.dry_run {
        control.would_change.fetch_add(1, Ordering::SeqCst);
        control.log(format!("[dry run] would {op} {}", preview(args)));
        if creating {
            add_file(context, plugin);
        }
        return Ok(None);
    }
    let (reply, changed) = edits::apply(context, op, plugin, args)?;
    if changed {
        control.writes.fetch_add(1, Ordering::SeqCst);
        record_written(context, plugin);
    }
    Ok(Some(reply))
}
