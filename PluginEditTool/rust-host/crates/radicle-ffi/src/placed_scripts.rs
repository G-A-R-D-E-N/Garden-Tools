use std::ffi::c_char;

use crate::cell_read_raw::{RadiclePlacedRef, RadicleScript, RadicleScriptProperty};
use crate::cells::{form_key_from_raw, opt_cstr, FormKeyData};
use crate::papyrus_raw::{RadicleScriptElement, RadicleScriptStruct};

#[derive(Debug, Clone, PartialEq)]
pub enum ScriptValue {
    Null,
    Object(Option<FormKeyData>, i16),
    Text(String),
    Int(i32),
    Float(f32),
    Bool(bool),
    List(Vec<ScriptValue>),
    Struct(Vec<ScriptMember>),
}

#[derive(Debug, Clone, PartialEq)]
pub struct ScriptMember {
    pub name: String,
    pub kind: u8,
    pub flags: u8,
    pub value: ScriptValue,
}

#[derive(Debug, Clone, PartialEq)]
pub struct PlacedProperty {
    pub name: String,
    pub kind: u8,
    pub flags: u8,
    pub element_count: Option<u32>,
    pub value: ScriptValue,
    pub elements: ScriptValue,
}

#[derive(Debug, Clone, PartialEq)]
pub struct PlacedScript {
    pub name: String,
    pub flags: u8,
    pub properties: Vec<PlacedProperty>,
}

/// Scripts in VMAD order, so their positions are the indices a script edit takes.
#[derive(Debug, Clone, Default, PartialEq)]
pub struct PlacedScripts {
    pub version: i16,
    pub object_format: i16,
    pub unsupported: bool,
    pub scripts: Vec<PlacedScript>,
}

unsafe fn items<'a, T>(ptr: *const T, count: usize) -> &'a [T] {
    if ptr.is_null() || count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(ptr, count)
    }
}

unsafe fn text(ptr: *const c_char) -> String {
    opt_cstr(ptr).unwrap_or_default()
}

unsafe fn element_value(kind: u8, element: &RadicleScriptElement) -> ScriptValue {
    match kind {
        1 | 11 => ScriptValue::Object(form_key_from_raw(element.object), element.alias),
        2 | 12 => ScriptValue::Text(text(element.text)),
        3 | 13 => ScriptValue::Int(element.integer),
        4 | 14 => ScriptValue::Float(element.real),
        5 | 15 => ScriptValue::Bool(element.boolean != 0),
        _ => ScriptValue::Null,
    }
}

unsafe fn struct_value(structure: &RadicleScriptStruct) -> ScriptValue {
    ScriptValue::Struct(
        items(structure.members, structure.member_count)
            .iter()
            .map(|m| ScriptMember {
                name: text(m.name),
                kind: m.r#type,
                flags: m.flags,
                value: element_value(m.r#type, &m.value),
            })
            .collect(),
    )
}

unsafe fn property(raw: &RadicleScriptProperty) -> PlacedProperty {
    let value = if raw.r#type == 1 && (raw.has_alias != 0 || !raw.object.plugin.is_null()) {
        ScriptValue::Object(form_key_from_raw(raw.object), raw.alias)
    } else if !raw.text.is_null() {
        let bytes = items(raw.text.cast::<u8>(), raw.text_size);
        ScriptValue::Text(String::from_utf8_lossy(bytes).into_owned())
    } else if raw.has_integer != 0 {
        ScriptValue::Int(raw.integer)
    } else if raw.has_real != 0 {
        ScriptValue::Float(raw.real)
    } else if raw.has_boolean != 0 {
        ScriptValue::Bool(raw.boolean != 0)
    } else {
        ScriptValue::Null
    };
    let element_count = (raw.has_element_count != 0).then_some(raw.element_count);
    let elements = if raw.has_elements != 0 {
        let list = items(raw.elements, raw.element_value_count);
        ScriptValue::List(list.iter().map(|e| element_value(raw.r#type, e)).collect())
    } else if raw.has_structs != 0 {
        ScriptValue::List(items(raw.structs, raw.struct_count).iter().map(|s| struct_value(s)).collect())
    } else if element_count == Some(0) && (11..=17).contains(&raw.r#type) {
        ScriptValue::List(Vec::new())
    } else {
        ScriptValue::Null
    };
    PlacedProperty { name: text(raw.name), kind: raw.r#type, flags: raw.flags, element_count, value, elements }
}

unsafe fn script(raw: &RadicleScript) -> PlacedScript {
    PlacedScript {
        name: text(raw.name),
        flags: raw.flags,
        properties: items(raw.properties, raw.property_count).iter().map(|p| property(p)).collect(),
    }
}

pub(crate) unsafe fn placed_scripts(raw: &RadiclePlacedRef) -> Option<PlacedScripts> {
    (raw.has_scripts != 0).then(|| PlacedScripts {
        version: raw.script_version,
        object_format: raw.script_object_format,
        unsupported: raw.scripts_unsupported != 0,
        scripts: items(raw.scripts, raw.script_count).iter().map(|s| script(s)).collect(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::cells_raw::RadicleFormKey;

    #[test]
    fn properties_keep_their_type_and_value() {
        let mut raw: RadicleScriptProperty = unsafe { std::mem::zeroed() };
        raw.name = c"Count".as_ptr();
        raw.r#type = 3;
        raw.has_integer = 1;
        raw.integer = 7;
        let out = unsafe { property(&raw) };
        assert_eq!((out.name.as_str(), out.value, out.elements), ("Count", ScriptValue::Int(7), ScriptValue::Null));

        raw.r#type = 1;
        raw.has_integer = 0;
        raw.object = RadicleFormKey { plugin: c"Base.esm".as_ptr(), local_id: 0x800 };
        raw.alias = -1;
        let target = FormKeyData { plugin: "Base.esm".into(), local_id: 0x800 };
        assert_eq!(unsafe { property(&raw) }.value, ScriptValue::Object(Some(target), -1));

        raw.r#type = 13;
        raw.object.plugin = std::ptr::null();
        raw.has_element_count = 1;
        assert_eq!(unsafe { property(&raw) }.elements, ScriptValue::List(Vec::new()));
    }
}
