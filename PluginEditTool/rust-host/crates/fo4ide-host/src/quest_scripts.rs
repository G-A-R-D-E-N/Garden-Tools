use radicle_ffi::workspace::FormKeyRef;
use radicle_ffi::PluginHandle;
use serde_json::{json, Number, Value};

use crate::quest_target::{failed, finite_f32, invalid, opt_index, opt_unum, spec_num, text, unum, QuestTarget};
use crate::rpc::RpcError;
use crate::workspace_session::parse_form_key;

enum VmadValue<'a> {
    Object { owner: String, local_id: u32, alias: i16 },
    Bool(bool),
    Text(&'a str),
    Number(&'a Number),
}

impl<'a> VmadValue<'a> {
    fn parse(value: &'a Value) -> Result<Self, RpcError> {
        match value {
            Value::Object(map) => {
                let (local_id, owner) = parse_form_key(map.get("formKey").and_then(Value::as_str).unwrap_or(""))?;
                Ok(Self::Object { owner, local_id, alias: spec_num(map, "alias", -1i16)? })
            }
            Value::Bool(b) => Ok(Self::Bool(*b)),
            Value::String(t) => Ok(Self::Text(t)),
            Value::Number(num) => Ok(Self::Number(num)),
            _ => Err(invalid("Argument 4 (value) must be bool, number, string or {formKey, alias}")),
        }
    }

    fn apply(&self, p: &mut PluginHandle, k: FormKeyRef<'_>, slot: (usize, usize, usize)) -> Result<(), String> {
        let (script, property, element) = slot;
        let done = match self {
            Self::Object { owner, local_id, alias } => {
                let target = FormKeyRef { plugin: owner, local_id: *local_id };
                p.set_vmad_object(k, script, property, element, target, *alias)
            }
            Self::Bool(b) => p.set_vmad_bool(k, script, property, element, *b),
            Self::Text(t) => p.set_vmad_string(k, script, property, element, t),
            Self::Number(num) => {
                let declared = p.vmad_scripts(k).ok().and_then(|list| {
                    list.get(script).and_then(|sc| sc.properties.get(property).map(|pr| pr.property_type))
                });
                match number_value(num, declared)? {
                    NumberValue::Float(v) => p.set_vmad_float(k, script, property, element, v),
                    NumberValue::Int(v) => p.set_vmad_int(k, script, property, element, v),
                }
            }
        };
        done.map_err(failed)
    }
}

#[derive(Debug, PartialEq)]
enum NumberValue {
    Float(f32),
    Int(i32),
}

fn number_value(num: &Number, declared: Option<u8>) -> Result<NumberValue, String> {
    let float = match declared {
        Some(4 | 14) => true,
        Some(3 | 13) => false,
        _ => !(num.is_i64() || num.is_u64()),
    };
    if float {
        num.as_f64()
            .and_then(finite_f32)
            .map(NumberValue::Float)
            .ok_or_else(|| "Value does not fit a float property".to_string())
    } else {
        num.as_i64()
            .and_then(|v| i32::try_from(v).ok())
            .map(NumberValue::Int)
            .ok_or_else(|| "Value must be a 32-bit whole number for an integer property".to_string())
    }
}

impl QuestTarget {
    fn add_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let name = text(args, 2, "scriptName")?;
        let flags: u8 = opt_unum(args, 3, "flags")?;
        let at = opt_index(args, 4, "index")?;
        self.with_key(args, "AddScriptFailed", |p, k| {
            let count = match p.vmad_scripts(k) {
                Ok(list) => list.len(),
                Err(_) => {
                    p.add_vmad(k).map_err(failed)?;
                    0
                }
            };
            let script = p.add_vmad_script(k, at.unwrap_or(count), &name, flags).map_err(failed)?;
            Ok(json!({ "scriptIndex": script }))
        })
    }

    fn add_script_property(&self, args: &[Value]) -> Result<Value, RpcError> {
        let script: usize = unum(args, 2, "scriptIndex")?;
        let name = text(args, 3, "name")?;
        let ty: u8 = unum(args, 4, "type")?;
        let flags: u8 = opt_unum(args, 5, "flags")?;
        let at = opt_index(args, 6, "index")?;
        self.with_key(args, "AddScriptPropertyFailed", |p, k| {
            let count = p.vmad_scripts(k).map_err(failed)?.get(script).map_or(0, |sc| sc.properties.len());
            let property = p.add_vmad_property(k, script, at.unwrap_or(count), &name, ty, flags).map_err(failed)?;
            Ok(json!({ "propertyIndex": property }))
        })
    }

    fn set_script_value(&self, args: &[Value]) -> Result<Value, RpcError> {
        let script: usize = unum(args, 2, "scriptIndex")?;
        let property: usize = unum(args, 3, "propertyIndex")?;
        let element = opt_index(args, 5, "element")?.unwrap_or(0);
        let value = VmadValue::parse(args.get(4).unwrap_or(&Value::Null))?;
        self.unit(args, "SetScriptValueFailed", |p, k| value.apply(p, k, (script, property, element)))
    }

    pub(crate) fn scripts(&self, args: &[Value]) -> Result<Value, RpcError> {
        let plugin = text(args, 0, "plugin")?;
        let (local_id, owner) = parse_form_key(&text(args, 1, "formKey")?)?;
        let scripts = self
            .workspace
            .read_open_plugin(&plugin, |p| p.vmad_scripts(FormKeyRef { plugin: &owner, local_id }).map_err(failed))?;
        Ok(Value::Array(
            scripts
                .iter()
                .map(|sc| {
                    json!({
                        "name": sc.name, "flags": sc.flags, "unsupported": sc.unsupported, "trailingBytes": sc.trailing_bytes,
                        "properties": sc.properties.iter().map(|pr| json!({
                            "name": pr.name, "type": pr.property_type, "flags": pr.flags, "valueKind": pr.value_kind,
                            "objectFormId": pr.object_form_id, "alias": pr.alias, "text": pr.text, "integer": pr.integer,
                            "real": pr.real, "boolean": pr.boolean, "declaredElementCount": pr.declared_element_count,
                            "elementTotal": pr.element_total,
                        })).collect::<Vec<_>>(),
                    })
                })
                .collect(),
        ))
    }

    pub(crate) fn script_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "AddScript" => self.add_script(args),
            "RemoveScript" => {
                let i: usize = unum(args, 2, "scriptIndex")?;
                self.unit(args, "RemoveScriptFailed", |p, k| p.remove_vmad_script(k, i))
            }
            "AddScriptProperty" => self.add_script_property(args),
            "RemoveScriptProperty" => {
                let (sc, pr): (usize, usize) = (unum(args, 2, "scriptIndex")?, unum(args, 3, "propertyIndex")?);
                self.unit(args, "RemoveScriptPropertyFailed", |p, k| p.remove_vmad_property(k, sc, pr))
            }
            "SetScriptValue" => self.set_script_value(args),
            _ => self.unit(args, "AddVmadFailed", |p, k| p.add_vmad(k)),
        }
    }

    pub(crate) fn fragment_edit(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SetInfoFragment" | "AddInfoFragment" => {
                let (fk, sc, func): (u32, _, _) = (unum(args, 2, "fragmentKey")?, text(args, 3, "script")?, text(args, 4, "function")?);
                let replace = method == "SetInfoFragment";
                self.unit(args, "InfoFragmentFailed", |p, k| {
                    if replace {
                        p.set_vmad_fragment(k, fk, &sc, &func)
                    } else {
                        p.add_vmad_fragment(k, fk, &sc, &func)
                    }
                })
            }
            "RemoveInfoFragment" | "RemoveVmadFragment" => {
                let fk: u32 = unum(args, 2, "fragmentKey")?;
                self.unit(args, "RemoveFragmentFailed", |p, k| p.remove_vmad_fragment(k, fk))
            }
            "BootstrapVmadFragment" => {
                let sc = text(args, 2, "script")?;
                self.unit(args, "BootstrapFragmentFailed", |p, k| p.bootstrap_vmad_fragment(k, &sc))
            }
            "SetScenePhaseFragment" | "AddScenePhaseFragment" => {
                let (ph, fl, sc, func): (u32, u8, _, _) =
                    (unum(args, 2, "phaseIndex")?, unum(args, 3, "phaseFlag")?, text(args, 4, "script")?, text(args, 5, "function")?);
                let replace = method == "SetScenePhaseFragment";
                self.unit(args, "ScenePhaseFragmentFailed", |p, k| {
                    if replace {
                        p.set_scene_phase_fragment(k, ph, fl, &sc, &func)
                    } else {
                        p.add_scene_phase_fragment(k, ph, fl, &sc, &func)
                    }
                })
            }
            "RemoveScenePhaseFragment" => {
                let (ph, fl): (u32, u8) = (unum(args, 2, "phaseIndex")?, unum(args, 3, "phaseFlag")?);
                self.unit(args, "ScenePhaseFragmentFailed", |p, k| p.remove_scene_phase_fragment(k, ph, fl))
            }
            "SetQuestVmadFragment" | "AddQuestVmadFragment" => {
                let (st, si, sc, func): (u16, i32, _, _) =
                    (unum(args, 2, "stage")?, unum(args, 3, "stageIndex")?, text(args, 4, "script")?, text(args, 5, "function")?);
                let add = method == "AddQuestVmadFragment";
                self.unit(args, "QuestFragmentFailed", |p, k| p.set_quest_fragment(k, st, si, &sc, &func, add))
            }
            _ => {
                let (st, si): (u16, i32) = (unum(args, 2, "stage")?, unum(args, 3, "stageIndex")?);
                self.unit(args, "QuestFragmentFailed", |p, k| p.remove_quest_fragment(k, st, si))
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn numbers_follow_the_declared_property_type() {
        let num = |v: f64| Number::from_f64(v).unwrap();
        let big = Number::from(5_000_000_000_i64);
        assert_eq!(number_value(&big, Some(4)), Ok(NumberValue::Float(5e9)));
        assert!(number_value(&big, Some(3)).is_err());
        assert!(number_value(&big, None).is_err());
        assert!(number_value(&num(1e39), Some(4)).is_err());
        assert!(number_value(&num(1.5), Some(3)).is_err());
    }
}
