use std::rc::Rc;

use mlua::{ChunkMode, Function, HookTriggers, Lua, LuaOptions, StdLib, Table, Value as LuaValue, VmState};

use crate::script::state::{Halt, RunContext};

const HOOK_INTERVAL: u32 = 1000;
const REMOVED: [&str; 14] = [
    "load", "loadfile", "dofile", "require", "collectgarbage", "xpcall", "warn", "print",
    "io", "os", "debug", "package", "module", "coroutine",
];

// Constraint: pcall must re-raise a halt, and __gc runs with hooks off so it must never be installed.
const GUARD: &str = r#"
local raw_pcall, check, raw_setmetatable = ...
local rawget, type, error = rawget, type, error
local function after(...) check(...) return ... end
function pcall(...) return after(raw_pcall(...)) end
function setmetatable(value, meta)
  if type(meta) == "table" and rawget(meta, "__gc") ~= nil then
    error("__gc metamethods are not allowed in scripts", 2)
  end
  return raw_setmetatable(value, meta)
end
"#;

pub(crate) fn out_of_memory(message: &str) -> bool {
    message.contains("not enough memory")
}

fn check_function(lua: &Lua, context: Rc<RunContext>) -> mlua::Result<Function> {
    lua.create_function(move |_, (ok, error): (bool, LuaValue)| {
        let exhausted = !ok && match &error {
            LuaValue::String(text) => out_of_memory(&text.to_string_lossy()),
            LuaValue::Error(inner) => out_of_memory(&inner.to_string()),
            _ => false,
        };
        if exhausted {
            context.halt(Halt::OutOfMemory);
        }
        context.alive().map_err(mlua::Error::runtime)
    })
}

pub(crate) fn load(lua: &Lua, name: &str, source: &str) -> mlua::Result<Function> {
    lua.load(source).set_name(format!("={name}")).set_mode(ChunkMode::Text).into_function()
}

pub(crate) fn create(context: &Rc<RunContext>) -> mlua::Result<Lua> {
    let libraries = StdLib::TABLE | StdLib::STRING | StdLib::MATH | StdLib::UTF8;
    let lua = Lua::new_with(libraries, LuaOptions::new().catch_rust_panics(false))?;
    lua.set_memory_limit(context.options.memory_limit)?;
    let globals = lua.globals();
    for name in REMOVED {
        globals.raw_set(name, LuaValue::Nil)?;
    }
    globals.get::<Table>("string")?.raw_set("dump", LuaValue::Nil)?;
    let guard = (
        globals.get::<Function>("pcall")?,
        check_function(&lua, context.clone())?,
        globals.get::<Function>("setmetatable")?,
    );
    load(&lua, "guard", GUARD)?.call::<()>(guard)?;
    let hook = context.clone();
    lua.set_hook(HookTriggers::new().every_nth_instruction(HOOK_INTERVAL), move |_, _| {
        hook.alive().map_err(mlua::Error::runtime)?;
        Ok(VmState::Continue)
    })?;
    Ok(lua)
}
