use std::rc::Rc;
use std::sync::atomic::Ordering;
use std::sync::Arc;

use mlua::Function;
use serde_json::Value;

use crate::script::state::{clipped, file_key, Halt, HostCall, RunContext, RunControl, RunOptions, RunSummary};
use crate::script::{api, sandbox};

const PRELUDE: [(&str, &str); 2] = [
    ("prelude1", include_str!("prelude1.lua")),
    ("prelude2", include_str!("prelude2.lua")),
];
const LIFECYCLE: &str = include_str!("prelude3.lua");

fn run_lua(context: &Rc<RunContext>) -> mlua::Result<()> {
    let lua = sandbox::create(context)?;
    let shared = api::prelude_table(&lua, context)?;
    for (name, source) in PRELUDE {
        sandbox::load(&lua, name, source)?.call::<()>(shared.clone())?;
    }
    let lifecycle: Function = sandbox::load(&lua, "prelude3", LIFECYCLE)?.call(shared)?;
    let options = &context.options;
    sandbox::load(&lua, &options.chunk_name, &options.source)?.call::<()>(())?;
    lifecycle.call::<()>(())
}

fn error_text(error: &mlua::Error) -> String {
    let mut text = error.to_string();
    if let Some(end) = text.find("\nstack traceback:") {
        text.truncate(end);
    }
    clipped(text)
}

fn save(context: &RunContext, summary: &mut RunSummary) {
    let written = context.written.borrow().clone();
    for plugin in written {
        let result = context
            .alive()
            .and_then(|()| context.backend("SavePlugin", &[Value::from(plugin.as_str())]));
        if let Err(error) = result {
            summary.status = context.check().map_or("failed", Halt::status);
            summary.error = format!("save of {plugin} failed: {error}");
            return;
        }
        summary.saved.push(plugin);
    }
}

// Constraint: grid reads see saved files only, so a write run must not start over unsaved edits.
fn refuse_unsaved(context: &RunContext) -> mlua::Result<()> {
    let options = &context.options;
    if options.dry_run {
        return Ok(());
    }
    let reply = context.backend("ListDirtyPlugins", &[]).map_err(mlua::Error::runtime)?;
    let plugins = reply["plugins"]
        .as_array()
        .ok_or_else(|| mlua::Error::runtime("could not check for unsaved plugin edits"))?;
    let selected = [file_key(&options.target_plugin), file_key(&options.source_plugin)];
    let unsaved: Vec<&str> = plugins
        .iter()
        .filter(|plugin| plugin["dirty"] == true)
        .filter_map(|plugin| plugin["name"].as_str())
        .filter(|name| selected.contains(&file_key(name)))
        .collect();
    if unsaved.is_empty() {
        return Ok(());
    }
    let names = unsaved.join(", ");
    Err(mlua::Error::runtime(format!("{names} has unsaved edits; save first, or use a dry run")))
}

pub(crate) fn execute(options: RunOptions, host: HostCall, control: Arc<RunControl>) -> RunSummary {
    let context = Rc::new(RunContext::new(options, host, control));
    let outcome = refuse_unsaved(&context).and_then(|()| run_lua(&context));
    let mut summary = RunSummary {
        status: "completed",
        error: String::new(),
        processed: context.control.processed.load(Ordering::SeqCst),
        writes: context.control.writes.load(Ordering::SeqCst),
        would_change: context.control.would_change.load(Ordering::SeqCst),
        dry_run: context.options.dry_run,
        saved: Vec::new(),
    };
    if let Err(error) = &outcome {
        summary.status = "failed";
        summary.error = error_text(error);
        if sandbox::out_of_memory(&summary.error) {
            context.halt(Halt::OutOfMemory);
        }
    }
    if let Some(reason) = context.check() {
        summary.status = reason.status();
        summary.error = context.halt_message(reason);
    }
    if summary.status == "completed" && context.options.save && !context.options.dry_run {
        save(&context, &mut summary);
    }
    if summary.status != "completed" {
        context.control.log(format!("script {}: {}", summary.status, summary.error));
    }
    summary
}
