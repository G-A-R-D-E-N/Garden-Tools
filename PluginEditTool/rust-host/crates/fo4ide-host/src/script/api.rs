use std::rc::Rc;
use std::sync::atomic::Ordering;

use mlua::{Function, Lua, Table, Value as LuaValue};

use crate::script::convert::{from_lua, to_lua};
use crate::script::gate;
use crate::script::sandbox::load;
use crate::script::state::RunContext;

// Constraint: scripts expect host errors as plain strings, so they are raised from Lua.
const CALL_SHIM: &str = r#"
local invoke = ...
local error = error
return function(op, args)
  local ok, value, mode = invoke(op, args)
  if not ok then error(value, 0) end
  return value, mode
end
"#;

type Reply = (bool, LuaValue, Option<&'static str>);

fn reply(lua: &Lua, context: &RunContext, op: &str, args: &LuaValue) -> mlua::Result<Reply> {
    let args = from_lua(args).map(|value| match value {
        serde_json::Value::Array(items) => items,
        serde_json::Value::Null => Vec::new(),
        other => vec![other],
    });
    Ok(match args.and_then(|args| gate::call(context, op, &args)) {
        Ok(Some(value)) => (true, to_lua(lua, &value, 0)?, None),
        Ok(None) => (true, LuaValue::Nil, Some("dry")),
        Err(message) => (false, LuaValue::String(lua.create_string(message)?), None),
    })
}

fn call_function(lua: &Lua, context: Rc<RunContext>) -> mlua::Result<Function> {
    let invoke = lua.create_function(move |lua, (op, args): (String, LuaValue)| {
        reply(lua, &context, &op, &args)
    })?;
    load(lua, "call", CALL_SHIM)?.call(invoke)
}

fn whole(number: f64) -> u64 {
    if number > 0.0 { number as u64 } else { 0 }
}

fn text(value: Option<mlua::String>) -> String {
    value.map(|value| value.to_string_lossy()).unwrap_or_default()
}

fn editor_table(lua: &Lua, context: &Rc<RunContext>) -> mlua::Result<Table> {
    let xe = lua.create_table()?;
    xe.set("null", LuaValue::NULL)?;
    xe.set("call", call_function(lua, context.clone())?)?;
    let run = context.clone();
    xe.set("log", lua.create_function(move |_, line: Option<mlua::String>| {
        run.control.log(text(line));
        Ok(())
    })?)?;
    let run = context.clone();
    xe.set("progress", lua.create_function(move |_, (done, total, label): (f64, f64, Option<mlua::String>)| {
        run.control.progress(whole(done), whole(total), text(label));
        Ok(())
    })?)?;
    let run = context.clone();
    xe.set("isDry", lua.create_function(move |_, ()| Ok(run.options.dry_run))?)?;
    let run = context.clone();
    xe.set("stopped", lua.create_function(move |_, ()| Ok(run.control.stop.load(Ordering::SeqCst)))?)?;
    let run = context.clone();
    xe.set("stats", lua.create_function(move |_, ()| {
        let control = &run.control;
        Ok((control.writes.load(Ordering::SeqCst), control.would_change.load(Ordering::SeqCst)))
    })?)?;
    let run = context.clone();
    xe.set("count", lua.create_function(move |_, ()| {
        run.control.processed.fetch_add(1, Ordering::SeqCst);
        Ok(())
    })?)?;
    Ok(xe)
}

pub(crate) fn prelude_table(lua: &Lua, context: &Rc<RunContext>) -> mlua::Result<Table> {
    let options = &context.options;
    let values = lua.create_table()?;
    values.set("targetPlugin", options.target_plugin.as_str())?;
    values.set("sourcePlugin", options.source_plugin.as_str())?;
    values.set("formKeys", lua.create_sequence_from(options.form_keys.iter().map(String::as_str))?)?;
    values.set("signatures", lua.create_sequence_from(options.signatures.iter().map(String::as_str))?)?;
    values.set("dryRun", options.dry_run)?;
    values.set("maxWrites", options.max_writes)?;
    let shared = lua.create_table()?;
    shared.set("xe", editor_table(lua, context)?)?;
    shared.set("options", values)?;
    Ok(shared)
}
