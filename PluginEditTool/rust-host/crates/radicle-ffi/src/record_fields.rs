use std::ffi::{c_char, CString};
use std::ptr;

use serde_json::{json, Value};

use crate::papyrus_raw::RadicleRecord;
use crate::raw::{RadicleEnv, RadicleStatus};
use crate::read::{cstr, items, ReadResult};
use crate::EnvHandle;

const FORMLINK: i32 = 2;
const FORMLINK_LIST: i32 = 3;
const COUNTED_ARRAY: i32 = 4;
const SUBRECORD_GROUP: i32 = 5;
const ENUMERATION: i32 = 2;
const FLAGS: i32 = 3;

#[repr(C)]
struct SchemaName {
    name: *const c_char,
    value: i64,
}

#[repr(C)]
#[allow(dead_code)]
struct SchemaRow {
    path: *const c_char,
    kind: i32,
    can_insert: i32,
    repeated: i32,
    subrecord: *const c_char,
    count_subrecord: *const c_char,
    storage: i32,
    presentation: i32,
    embedded: i32,
    localized: i32,
    offset: usize,
    payload_size: usize,
    stride: usize,
    minimum: f64,
    maximum: f64,
    min_form_version: u16,
    max_form_version: u16,
    names: *const SchemaName,
    name_count: usize,
}

type FnSchema = unsafe extern "C" fn(*const c_char, *mut *mut SchemaRow, *mut usize) -> i32;
type FnSchemaFree = unsafe extern "C" fn(*mut SchemaRow);
type FnGetField =
    unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *const c_char, usize, *mut *mut c_char) -> i32;
type FnTextFree = unsafe extern "C" fn(*mut c_char);
type FnGetList =
    unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *const c_char, *mut *mut c_char) -> i32;
type FnSemantic = unsafe extern "C" fn(*const RadicleEnv, *const RadicleRecord, *mut *mut c_char) -> i32;

#[derive(Default)]
struct Field {
    path: String,
    kind: i32,
    many: bool,
    localized: bool,
    presentation: Value,
}

fn presentation_json(kind: i32, names: &[(String, i64)]) -> Value {
    match kind {
        ENUMERATION => json!({
            "kind": "enum",
            "names": names.iter().map(|(name, value)| json!({ "value": value, "name": name })).collect::<Vec<_>>(),
        }),
        FLAGS => json!({
            "kind": "flags",
            "names": names
                .iter()
                .filter(|(_, mask)| *mask != 0)
                .map(|(name, mask)| json!({ "bit": mask.trailing_zeros(), "name": name }))
                .collect::<Vec<_>>(),
        }),
        _ => Value::Null,
    }
}

// Constraint: every element of the list text ends with '\n', so an empty line is a null link.
fn list_values(text: &str) -> Vec<String> {
    text.split_terminator('\n').map(str::to_string).collect()
}

// Constraint: read(index) is Ok(None) past the last occurrence and Err for a value that cannot be shown.
fn field_cells(field: &Field, mut read: impl FnMut(usize) -> Result<Option<String>, ()>) -> Vec<Value> {
    let list = field.kind == FORMLINK_LIST;
    let many = list || field.many;
    let link = list || field.kind == FORMLINK;
    let mut cells = Vec::new();
    let mut readable = true;
    for index in 0.. {
        let value = match read(index) {
            Ok(Some(value)) => value,
            Ok(None) => break,
            Err(()) => {
                readable = false;
                String::from(if field.localized { "<opaque/localized>" } else { "<opaque>" })
            }
        };
        let path = if many { format!("{}[{index}]", field.path) } else { field.path.clone() };
        cells.push(json!({
            "path": path, "value": value, "editable": readable, "ref": link, "presentation": field.presentation,
        }));
        if !many || !readable {
            break;
        }
    }
    if many && readable && (list || !cells.is_empty()) {
        let count = cells.len().to_string();
        cells.push(json!({ "path": format!("{}\\Count", field.path), "value": count, "editable": false, "ref": false }));
    }
    cells
}

// Constraint: an unset cell is writable only while it is empty, so "<opaque>" placeholders never are.
fn matrix_cell(cell: &Value, fields: &[Field]) -> Option<Value> {
    let path = cell["path"].as_str()?;
    let value = cell["value"].as_str().unwrap_or_default();
    let available = cell["available"] == true;
    let base = match path.rfind('[') {
        Some(open) if path.ends_with(']') => &path[..open],
        _ => path,
    };
    let presentation = fields
        .iter()
        .find(|field| field.path == base)
        .map(|field| field.presentation.clone())
        .unwrap_or_default();
    Some(json!({
        "path": path,
        "value": value,
        "editable": cell["writable"] == true && (available || value.is_empty()),
        "ref": cell["reference"] == true,
        "available": available,
        "presentation": presentation,
    }))
}

impl EnvHandle {
    fn schema_fields(&self, signature: &str) -> ReadResult<Vec<Field>> {
        let schema: FnSchema = self.lib.symbol("radicle_record_field_schema_ex")?;
        let free: FnSchemaFree = self.lib.symbol("radicle_field_schema_ex_free")?;
        let signature = CString::new(signature)?;
        let mut rows: *mut SchemaRow = ptr::null_mut();
        let mut count = 0usize;
        self.lib.check_status(unsafe { schema(signature.as_ptr(), &mut rows, &mut count) })?;
        let fields = unsafe { items(rows as *const SchemaRow, count) }
            .iter()
            .filter(|row| row.kind != COUNTED_ARRAY && row.kind != SUBRECORD_GROUP)
            .map(|row| {
                let names: Vec<_> = unsafe { items(row.names, row.name_count) }
                    .iter()
                    .map(|n| (unsafe { cstr(n.name) }, n.value))
                    .collect();
                Field {
                    path: unsafe { cstr(row.path) },
                    kind: row.kind,
                    many: row.repeated != 0 || row.stride != 0,
                    localized: row.localized != 0,
                    presentation: presentation_json(row.presentation, &names),
                }
            })
            .collect();
        unsafe { free(rows) };
        Ok(fields)
    }

    /// The record's cells, unset ones included, and one row per raw subrecord.
    // Constraint: an older radicle without the projection export falls back to the set fields and no raw rows.
    pub fn record_matrix(
        &self,
        plugin: &str,
        form_key: &str,
        signature: &str,
    ) -> ReadResult<(Vec<Value>, Vec<Value>)> {
        let Ok(semantic) = self.lib.symbol::<FnSemantic>("radicle_record_semantic_fields_json") else {
            return Ok((self.record_fields(plugin, form_key, signature)?, Vec::new()));
        };
        let free: FnTextFree = self.lib.symbol("radicle_record_scalar_free")?;
        let fields = self.schema_fields(signature)?;
        let projected = self.with_version(plugin, form_key, signature, |record, _| {
            let mut text: *mut c_char = ptr::null_mut();
            self.lib.check_status(unsafe { semantic(self.raw, record, &mut text) })?;
            let json = unsafe { cstr(text) };
            unsafe { free(text) };
            Ok(serde_json::from_str::<Value>(&json).unwrap_or_default())
        })?;
        let cells = match projected["cells"].as_array() {
            Some(cells) => cells.iter().filter_map(|cell| matrix_cell(cell, &fields)).collect(),
            None => self.record_fields(plugin, form_key, signature)?,
        };
        Ok((cells, projected["raw"].as_array().cloned().unwrap_or_default()))
    }

    pub fn record_fields(&self, plugin: &str, form_key: &str, signature: &str) -> ReadResult<Vec<Value>> {
        let get: FnGetField = self.lib.symbol("radicle_record_get_field")?;
        let free: FnTextFree = self.lib.symbol("radicle_record_scalar_free")?;
        let get_list: FnGetList = self.lib.symbol("radicle_record_get_field_list")?;
        let fields = self.schema_fields(signature)?;
        self.with_version(plugin, form_key, signature, |record, _| {
            let mut cells = Vec::new();
            for field in &fields {
                let path = CString::new(field.path.as_str())?;
                let owned = |status: i32, text: *mut c_char| {
                    if status == RadicleStatus::NotFound as i32 {
                        return Ok(None);
                    }
                    if status != 0 || text.is_null() {
                        return Err(());
                    }
                    let value = unsafe { cstr(text) };
                    unsafe { free(text) };
                    Ok(Some(value))
                };
                if field.kind == FORMLINK_LIST {
                    let mut text: *mut c_char = ptr::null_mut();
                    let status = unsafe { get_list(self.raw, record, path.as_ptr(), &mut text) };
                    let values = owned(status, text).map(|t| t.map(|t| list_values(&t)).unwrap_or_default());
                    cells.extend(field_cells(field, |index| match &values {
                        Ok(values) => Ok(values.get(index).cloned()),
                        Err(()) => Err(()),
                    }));
                    continue;
                }
                cells.extend(field_cells(field, |index| {
                    let mut text: *mut c_char = ptr::null_mut();
                    let status = unsafe { get(self.raw, record, path.as_ptr(), index, &mut text) };
                    owned(status, text)
                }));
            }
            Ok(cells)
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn run(kind: i32, many: bool, values: &[&str]) -> Vec<(String, String)> {
        let field = Field { path: "OMOD\\X".into(), kind, many, ..Field::default() };
        field_cells(&field, |i| Ok(values.get(i).map(|v| v.to_string())))
            .iter()
            .map(|c| (c["path"].as_str().unwrap().to_string(), c["value"].as_str().unwrap().to_string()))
            .collect()
    }

    fn pair(path: &str, value: &str) -> (String, String) {
        (path.into(), value.into())
    }

    #[test]
    fn single_fields_use_the_schema_path_and_absent_ones_are_skipped() {
        assert_eq!(run(0, false, &["5"]), vec![pair("OMOD\\X", "5")]);
        assert!(run(0, false, &[]).is_empty());
    }

    #[test]
    fn repeated_fields_and_lists_are_indexed_and_counted() {
        let two = vec![pair("OMOD\\X[0]", "a"), pair("OMOD\\X[1]", "b"), pair("OMOD\\X\\Count", "2")];
        assert_eq!(run(0, true, &["a", "b"]), two);
        assert!(run(0, true, &[]).is_empty());
        assert_eq!(run(FORMLINK_LIST, false, &[]), vec![pair("OMOD\\X\\Count", "0")]);
    }

    #[test]
    fn list_text_keeps_null_links_and_an_empty_list_has_no_elements() {
        assert_eq!(list_values("000800:A.esp\n\n"), vec!["000800:A.esp".to_string(), String::new()]);
        assert!(list_values("").is_empty());
    }

    #[test]
    fn unreadable_values_are_opaque_and_read_only() {
        let field = Field { path: "BOOK\\Name".into(), localized: true, ..Field::default() };
        let cells = field_cells(&field, |_| Err(()));
        assert_eq!(cells.len(), 1);
        assert_eq!(cells[0]["value"], "<opaque/localized>");
        assert_eq!(cells[0]["editable"], false);
    }

    // Regression: an unset field turning read-only (nothing can be added) or an opaque one turning editable.
    #[test]
    fn unset_cells_are_writable_only_while_empty_and_insertable() {
        let fields = [Field { path: "MISC\\X".into(), presentation: json!("p"), ..Field::default() }];
        let cell = |value: &str, writable: bool| {
            let source = json!({ "path": "MISC\\X[0]", "value": value, "available": false, "writable": writable });
            matrix_cell(&source, &fields).unwrap()
        };
        assert_eq!(cell("", true)["editable"], true);
        assert_eq!(cell("", false)["editable"], false);
        assert_eq!(cell("<opaque>", true)["editable"], false);
        assert_eq!(cell("", true)["presentation"], "p");
    }

    #[test]
    fn flag_masks_become_bit_positions() {
        let out = presentation_json(FLAGS, &[("None".into(), 0), ("Hidden".into(), 4)]);
        assert_eq!(out, json!({ "kind": "flags", "names": [{ "bit": 2, "name": "Hidden" }] }));
    }
}
