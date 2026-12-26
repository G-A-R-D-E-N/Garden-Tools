use mlua::{Lua, Table, Value as LuaValue};
use serde_json::{Map, Number, Value};

const MAX_DEPTH: usize = 32;
const MAX_NODES: usize = 100_000;
const MAX_TEXT_BYTES: usize = 16 * 1024 * 1024;

pub(crate) fn to_lua(lua: &Lua, value: &Value, depth: usize) -> mlua::Result<LuaValue> {
    if depth > MAX_DEPTH {
        return Err(mlua::Error::runtime("JSON value is nested too deeply"));
    }
    Ok(match value {
        Value::Null => LuaValue::NULL,
        Value::Bool(flag) => LuaValue::Boolean(*flag),
        Value::Number(number) => match number.as_i64() {
            Some(integer) => LuaValue::Integer(integer),
            None => LuaValue::Number(number.as_f64().unwrap_or_default()),
        },
        Value::String(text) => LuaValue::String(lua.create_string(text)?),
        Value::Array(items) => {
            let table = lua.create_table()?;
            for (index, item) in items.iter().enumerate() {
                table.raw_set(index + 1, to_lua(lua, item, depth + 1)?)?;
            }
            LuaValue::Table(table)
        }
        Value::Object(fields) => {
            let table = lua.create_table()?;
            for (name, field) in fields {
                table.raw_set(name.as_str(), to_lua(lua, field, depth + 1)?)?;
            }
            LuaValue::Table(table)
        }
    })
}

// Constraint: bounds Rust memory, which the Lua memory limit does not count.
struct Budget {
    nodes: usize,
    bytes: usize,
}

impl Budget {
    fn take(&mut self, bytes: usize) -> Result<(), String> {
        match (self.nodes.checked_sub(1), self.bytes.checked_sub(bytes)) {
            (Some(nodes), Some(left)) => {
                self.nodes = nodes;
                self.bytes = left;
                Ok(())
            }
            _ => Err("the table is too large to send to the editor".to_string()),
        }
    }
}

pub(crate) fn from_lua(value: &LuaValue) -> Result<Value, String> {
    convert(value, 0, &mut Budget { nodes: MAX_NODES, bytes: MAX_TEXT_BYTES })
}

fn text_of(text: &mlua::String, budget: &mut Budget) -> Result<String, String> {
    let bytes = text.as_bytes();
    budget.take(bytes.len())?;
    std::str::from_utf8(&bytes)
        .map(str::to_string)
        .map_err(|_| "text sent to the editor must be valid UTF-8".to_string())
}

fn number_of(number: f64) -> Result<Value, String> {
    if number.fract() == 0.0 && number.abs() < 9e15 {
        return Ok(Value::from(number as i64));
    }
    Number::from_f64(number)
        .map(Value::Number)
        .ok_or_else(|| "a non-finite number cannot be sent to the editor".to_string())
}

fn convert(value: &LuaValue, depth: usize, budget: &mut Budget) -> Result<Value, String> {
    if depth > MAX_DEPTH {
        return Err("table is nested too deeply to send".to_string());
    }
    if let LuaValue::String(text) = value {
        return text_of(text, budget).map(Value::String);
    }
    budget.take(0)?;
    match value {
        LuaValue::Nil => Ok(Value::Null),
        LuaValue::LightUserData(pointer) if pointer.0.is_null() => Ok(Value::Null),
        LuaValue::Boolean(flag) => Ok(Value::Bool(*flag)),
        LuaValue::Integer(integer) => Ok(Value::from(*integer)),
        LuaValue::Number(number) => number_of(*number),
        LuaValue::Table(table) => convert_table(table, depth, budget),
        other => Err(format!("a {} value cannot be sent to the editor", other.type_name())),
    }
}

fn convert_table(table: &Table, depth: usize, budget: &mut Budget) -> Result<Value, String> {
    let mut entries = Vec::new();
    for pair in table.pairs::<LuaValue, LuaValue>() {
        budget.take(0)?;
        entries.push(pair.map_err(|e| e.to_string())?);
    }
    let count = entries.len();
    let index_of = |key: &LuaValue| match key {
        LuaValue::Integer(i) => usize::try_from(*i).ok().filter(|i| (1..=count).contains(i)),
        _ => None,
    };
    if entries.iter().all(|(key, _)| index_of(key).is_some()) {
        entries.sort_by_key(|(key, _)| index_of(key));
        let items = entries.iter().map(|(_, item)| convert(item, depth + 1, budget));
        return items.collect::<Result<Vec<_>, _>>().map(Value::Array);
    }
    let mut fields = Map::new();
    for (key, item) in &entries {
        let LuaValue::String(key) = key else {
            return Err("table keys sent to the editor must be strings".to_string());
        };
        let name = text_of(key, budget)?;
        fields.insert(name, convert(item, depth + 1, budget)?);
    }
    Ok(Value::Object(fields))
}
