use radicle_ffi::{EnvHandle, PluginHandle, RadicleLibrary};
use serde_json::{Map, Value};

use crate::rpc::RpcError;
use crate::target_args::i64_arg;
use crate::workspace_session::WorkspaceSession;

// Constraint: each name's position is its radicle_destructible_stage_field value.
const STAGE_FIELDS: [&str; 6] =
    ["healthPercent", "index", "modelDamageStage", "flags", "selfDamage", "debrisCount"];
const MEMBER_CODE_LEN: usize = 4;
const PRINTABLE_ASCII: std::ops::RangeInclusive<u8> = 0x20..=0x7E;

pub(crate) struct ActionCtx<'a> {
    pub owner: &'a str,
    pub local_id: u32,
    pub args: &'a [Value],
    pub env: Option<&'a EnvHandle>,
}

pub(crate) type Handler = fn(&ActionCtx<'_>, &RadicleLibrary, &mut WorkspaceSession) -> Result<String, RpcError>;

pub(crate) const ACTIONS: [(&str, Handler); 10] = [
    ("SetGroupHeader", set_header),
    ("InsertGroupHeader", insert_header),
    ("RemoveGroupHeader", remove_header),
    ("InsertGroupStage", insert_stage),
    ("RemoveGroupStage", remove_stage),
    ("InsertGroupStageMember", insert_member),
    ("RemoveGroupStageMember", remove_member),
    ("SetGroupStageValue", set_stage_value),
    ("SetGroupResistanceValue", set_resistance_value),
    ("SetGroupResistanceDamageType", set_resistance_damage_type),
];

pub(crate) fn stage_values(
    plugin: &PluginHandle,
    owner: &str,
    local_id: u32,
    index: usize,
) -> radicle_ffi::Result<Value> {
    let mut values = Map::new();
    for (code, name) in (0..).zip(STAGE_FIELDS) {
        if let Some(text) = plugin.destructible_stage_value(owner, local_id, index, code)? {
            values.insert(name.to_owned(), Value::String(text));
        }
    }
    Ok(Value::Object(values))
}

impl ActionCtx<'_> {
    fn index(&self) -> Result<usize, RpcError> {
        i64_arg(self.args, 1)
            .filter(|i| *i >= 0)
            .map(|i| i as usize)
            .ok_or_else(|| RpcError::new("InvalidIndex", "the index must be a non-negative whole number"))
    }

    fn text(&self, i: usize) -> String {
        match self.args.get(i) {
            Some(Value::String(s)) => s.clone(),
            Some(other) => other.to_string(),
            None => String::new(),
        }
    }

    fn number(&self, i: usize) -> Result<i64, RpcError> {
        self.text(i)
            .trim()
            .parse()
            .map_err(|_| RpcError::new("InvalidValue", "the value must be a whole number"))
    }

    fn member(&self) -> Result<(usize, String), RpcError> {
        let (index, member) = (self.index()?, self.text(2));
        if member.len() != MEMBER_CODE_LEN || !member.bytes().all(|b| PRINTABLE_ASCII.contains(&b)) {
            return Err(RpcError::new("InvalidMember", "member must be a four-character subrecord code"));
        }
        Ok((index, member))
    }
}

type PluginOp<'a> = &'a dyn Fn(&mut PluginHandle) -> radicle_ffi::Result<&'static str>;

fn step(lib: &RadicleLibrary, session: &mut WorkspaceSession, op: PluginOp<'_>) -> Result<String, RpcError> {
    session.run_transactional(lib, "DestructibleFailed", |plugin| {
        let bytes = |p: &PluginHandle| p.write_bytes().map_err(|e| e.to_string());
        let before = bytes(plugin)?;
        let status = op(plugin).map_err(|e| e.to_string())?;
        let changed = status == "Updated" && bytes(plugin)? != before;
        let status = if status == "Updated" && !changed { "Unchanged" } else { status };
        Ok((status.to_owned(), changed))
    })
}

fn insert_header(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    step(lib, s, &|p| p.insert_destructible_header(c.owner, c.local_id))
}

fn remove_header(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    step(lib, s, &|p| p.remove_destructible_header(c.owner, c.local_id))
}

fn insert_stage(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let i = c.index()?;
    step(lib, s, &|p| p.insert_destructible_stage(c.owner, c.local_id, i))
}

fn remove_stage(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let i = c.index()?;
    step(lib, s, &|p| p.remove_destructible_stage(c.owner, c.local_id, i))
}

fn insert_member(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let (i, member) = c.member()?;
    step(lib, s, &|p| p.insert_destructible_stage_member(c.owner, c.local_id, i, &member))
}

fn remove_member(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let (i, member) = c.member()?;
    step(lib, s, &|p| p.remove_destructible_stage_member(c.owner, c.local_id, i, &member))
}

fn set_header(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let health = c.args.get(1).and_then(Value::as_i64);
    let flags = c.args.get(2).and_then(Value::as_i64);
    let (Some(health), Some(flags)) = (health, flags) else {
        return Err(RpcError::new("InvalidHealth", "the DEST health and flags must be whole numbers"));
    };
    step(lib, s, &|p| p.set_destructible_header(c.owner, c.local_id, health, flags))
}

fn set_stage_value(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let (i, key) = (c.index()?, c.text(2));
    let field = STAGE_FIELDS
        .iter()
        .zip(0..)
        .find_map(|(name, code)| (*name == key).then_some(code))
        .ok_or_else(|| RpcError::new("UnknownField", format!("unknown destructible stage field: {key}")))?;
    let value = c.number(3)?;
    step(lib, s, &|p| p.set_destructible_stage_value(c.owner, c.local_id, i, field, value))
}

fn set_resistance_value(c: &ActionCtx<'_>, lib: &RadicleLibrary, s: &mut WorkspaceSession) -> Result<String, RpcError> {
    let (i, value) = (c.index()?, c.number(2)?);
    step(lib, s, &|p| p.set_destructible_resistance_value(c.owner, c.local_id, i, value))
}

fn set_resistance_damage_type(
    c: &ActionCtx<'_>,
    lib: &RadicleLibrary,
    s: &mut WorkspaceSession,
) -> Result<String, RpcError> {
    let (i, link) = (c.index()?, c.text(2));
    step(lib, s, &|p| p.set_destructible_resistance_damage_type(c.env, c.owner, c.local_id, i, &link))
}
