use std::ffi::{c_char, CStr, CString};
use std::ptr;

use serde_json::{json, Map, Value};

use crate::error::RadicleError;
use crate::papyrus_raw::{RadicleFormKey as Key, RadicleRecord, RadicleRecordInfo};
use crate::papyrus_types::parse_form_key_str;
use crate::raw::RadicleStatus;
use crate::read_raw as rr;
use crate::EnvHandle;

#[derive(Debug, thiserror::Error)]
pub enum ReadError {
    #[error("Plugin is not loaded: {0}")]
    PluginNotLoaded(String),
    #[error("Record is not present in {0}")]
    RecordNotFound(String),
    #[error("{0}")]
    RecordTypeMismatch(String),
    #[error(transparent)]
    Radicle(#[from] RadicleError),
}

impl From<std::ffi::NulError> for ReadError {
    fn from(err: std::ffi::NulError) -> Self {
        Self::Radicle(err.into())
    }
}

pub const READ_SYMBOLS: &[&str] = &[
    "radicle_env_find_plugin",
    "radicle_env_versions",
    "radicle_free_record_array",
    "radicle_record_get_info",
    "radicle_env_winner",
    "radicle_env_plugin_records",
    "radicle_record_topic_children",
    "radicle_dialogue_topic_get_info",
    "radicle_dialogue_info_decode",
    "radicle_dialogue_info_free",
    "radicle_dialogue_info_presentation_decode",
    "radicle_dialogue_info_presentation_free",
    "radicle_info_result_decode",
    "radicle_info_result_free",
    "radicle_scene_decode",
    "radicle_scene_free",
    "radicle_scene_fragments_free",
    "radicle_pack_fragments_free",
    "radicle_package_procedure_free",
    "radicle_package_procedure_tree_get_meta",
    "radicle_scene_targets_decode",
    "radicle_scene_targets_free",
    "radicle_scene_fragments_decode",
    "radicle_scene_action_type_name",
    "radicle_pack_fragments_decode",
    "radicle_package_procedure_decode",
    "radicle_package_procedure_node_get_detail",
    "radicle_quest_runtime_rows_record",
    "radicle_condition_function_info",
];

pub type ReadResult<T> = std::result::Result<T, ReadError>;

pub(crate) unsafe fn cstr(ptr: *const c_char) -> String {
    if ptr.is_null() {
        return String::new();
    }
    CStr::from_ptr(ptr).to_string_lossy().into_owned()
}

pub(crate) unsafe fn cstr_json(ptr: *const c_char) -> Value {
    if ptr.is_null() {
        Value::Null
    } else {
        Value::String(cstr(ptr))
    }
}

pub(crate) unsafe fn items<'a, T>(ptr: *const T, count: usize) -> &'a [T] {
    if ptr.is_null() || count == 0 {
        &[]
    } else {
        std::slice::from_raw_parts(ptr, count)
    }
}

pub(crate) unsafe fn key_json(key: Key) -> Value {
    if key.plugin.is_null() {
        return Value::Null;
    }
    Value::String(format!("{:06X}:{}", key.local_id, cstr(key.plugin)))
}

pub(crate) fn put_key(out: &mut Map<String, Value>, name: &str, key: Key) {
    let value = unsafe { key_json(key) };
    if !value.is_null() {
        out.insert(name.to_string(), value);
    }
}

pub(crate) fn put_text(out: &mut Map<String, Value>, name: &str, text: &rr::Text) {
    match text.kind {
        1 => {
            out.insert(name.to_string(), Value::String(unsafe { cstr(text.text) }));
        }
        2 => {
            out.insert(format!("{name}Id"), json!(text.string_id));
        }
        3 => {
            out.insert(format!("{name}Malformed"), Value::Bool(true));
        }
        _ => {}
    }
}

pub(crate) fn condition_json(row: &rr::Condition, info: Option<rr::FnFunctionInfo>) -> Value {
    let mut facts = rr::FunctionFacts { name: ptr::null(), takes_form_param: 0, first_param_is_quest: 0 };
    let name = match info {
        Some(f) if unsafe { f(row.function, &mut facts) } == 0 => unsafe { cstr_json(facts.name) },
        _ => Value::Null,
    };
    json!({
        "function": name,
        "functionId": row.function,
        "flags": row.flags_byte,
        "comparisonRaw": row.comparison_raw,
        "param1": row.param1,
        "param2": row.param2,
        "runOn": row.run_on,
        "reference": row.reference,
        "unknown2": row.unknown2,
        "unknown3": row.unknown3,
        "cis1": unsafe { cstr_json(row.parameter1_string) },
        "cis2": unsafe { cstr_json(row.parameter2_string) },
    })
}

pub(crate) fn conditions_json(rows: *const rr::Condition, count: usize, info: Option<rr::FnFunctionInfo>) -> Value {
    Value::Array(unsafe { items(rows, count) }.iter().map(|c| condition_json(c, info)).collect())
}

pub(crate) fn signature_of(info: &RadicleRecordInfo) -> String {
    info.signature.iter().take(4).map(|&c| c as u8 as char).collect()
}

pub(crate) struct Held<T> {
    pub(crate) ptr: *const T,
    free: rr::FnFree<T>,
}

impl<T> Held<T> {
    pub(crate) fn decode(env: &EnvHandle, decode: rr::FnDecode<T>, free: rr::FnFree<T>, rec: *const RadicleRecord) -> ReadResult<Self> {
        let mut ptr = ptr::null();
        env.lib.check_status(unsafe { decode(env.raw, rec, &mut ptr) })?;
        if ptr.is_null() {
            return Err(RadicleError::Api { status: RadicleStatus::InternalError, detail: "decoder returned no result".into() }.into());
        }
        Ok(Self { ptr, free })
    }

    pub(crate) fn get(&self) -> &T {
        unsafe { &*self.ptr }
    }
}

impl<T> Drop for Held<T> {
    fn drop(&mut self) {
        unsafe { (self.free)(self.ptr) };
    }
}

pub(crate) fn identity(out: &mut Map<String, Value>, info: &RadicleRecordInfo) {
    out.insert("formKey".into(), json!(format!("{:06X}:{}", info.local_id, unsafe { cstr(info.owner_plugin) })));
    out.insert("editorId".into(), unsafe { cstr_json(info.editor_id) });
    match info.name_kind {
        1 => {
            out.insert("name".into(), unsafe { cstr_json(info.name_text) });
        }
        2 => {
            out.insert("nameId".into(), json!(info.name_string_id));
        }
        _ => {}
    }
}

pub fn fragment_state_name(state: i32) -> &'static str {
    match state {
        0 => "noVmad",
        1 => "noSection",
        2 => "unreadable",
        3 => "present",
        _ => "unknown",
    }
}

pub fn parse_runtime_rows(rows: &[String]) -> Value {
    let mut out = json!({ "fragments": [], "unsupported": [] });
    for row in rows {
        let cols: Vec<&str> = row.split('\t').collect();
        match cols.as_slice() {
            ["fragment-script", name] => out["fragmentScript"] = json!(name),
            ["fragment", stage, index, script, function] => {
                let (Ok(stage), Ok(index)) = (stage.parse::<i64>(), index.parse::<i64>()) else {
                    out["unsupported"].as_array_mut().unwrap().push(json!(format!("unparsed row: {row}")));
                    continue;
                };
                out["fragments"].as_array_mut().unwrap().push(
                    json!({ "stage": stage, "stageIndex": index, "logEntryIndex": index, "script": script, "function": function }),
                );
            }
            ["unsupported", reason] => out["unsupported"].as_array_mut().unwrap().push(json!(reason)),
            _ => {}
        }
    }
    out
}

impl EnvHandle {
    pub(crate) fn with_version<T>(
        &self,
        plugin: &str,
        form_key: &str,
        signature: &str,
        read: impl FnOnce(*const RadicleRecord, &RadicleRecordInfo) -> ReadResult<T>,
    ) -> ReadResult<T> {
        let find_plugin: rr::FnFindPlugin = self.lib.symbol("radicle_env_find_plugin")?;
        let versions: rr::FnVersions = self.lib.symbol("radicle_env_versions")?;
        let free_records: rr::FnFreeRecords = self.lib.symbol("radicle_free_record_array")?;
        let record_info: rr::FnRecordInfo = self.lib.symbol("radicle_record_get_info")?;

        let (local_id, owner) = parse_form_key_str(form_key)?;
        let c_plugin = CString::new(plugin)?;
        let mut index = 0usize;
        let status = unsafe { find_plugin(self.raw, c_plugin.as_ptr(), &mut index) };
        if status == RadicleStatus::NotFound as i32 {
            return Err(ReadError::PluginNotLoaded(plugin.to_string()));
        }
        self.lib.check_status(status)?;

        let c_owner = CString::new(owner)?;
        let key = Key { plugin: c_owner.as_ptr(), local_id };
        let mut array: *mut *const RadicleRecord = ptr::null_mut();
        let mut count = 0usize;
        let status = unsafe { versions(self.raw, key, &mut array, &mut count) };
        self.lib.check_status(status)?;

        let found = unsafe { items(array as *const *const RadicleRecord, count) }.iter().find_map(|&rec| {
            let mut info = RadicleRecordInfo::default();
            (unsafe { record_info(self.raw, rec, &mut info) } == 0 && info.plugin_index == index).then_some((rec, info))
        });
        let outcome = match found {
            None => Err(ReadError::RecordNotFound(format!("{plugin}: {form_key}"))),
            Some((_, info)) if signature_of(&info) != signature => Err(ReadError::RecordTypeMismatch(format!(
                "{form_key} is a {} record, expected {signature}",
                signature_of(&info)
            ))),
            Some((rec, info)) => read(rec, &info),
        };
        if !array.is_null() {
            unsafe { free_records(array) };
        }
        outcome
    }

    pub fn read_package_procedure(&self, plugin: &str, form_key: &str) -> ReadResult<Value> {
        let decode: rr::FnDecode<rr::ProcedureTree> = self.lib.symbol("radicle_package_procedure_decode")?;
        let free: rr::FnFree<rr::ProcedureTree> = self.lib.symbol("radicle_package_procedure_free")?;
        let meta_fn: rr::FnProcedureMeta = self.lib.symbol("radicle_package_procedure_tree_get_meta")?;
        let detail_fn: rr::FnProcedureNode = self.lib.symbol("radicle_package_procedure_node_get_detail")?;
        self.with_version(plugin, form_key, "PACK", |rec, _| {
            let tree = Held::decode(self, decode, free, rec)?;
            self.package_tree_json(tree.ptr, meta_fn, detail_fn)
        })
    }

    fn package_tree_json(
        &self,
        tree: *const rr::ProcedureTree,
        meta_fn: rr::FnProcedureMeta,
        detail_fn: rr::FnProcedureNode,
    ) -> ReadResult<Value> {
        let view = unsafe { &*tree };
        let mut meta = rr::TreeMeta {
            version: 0,
            template_package: Key::default(),
            resolved_from_template: 0,
        };
        self.lib.check_status(unsafe { meta_fn(tree, &mut meta) })?;
        let mut nodes = Vec::new();
        for (index, node) in unsafe { items(view.nodes, view.node_count) }.iter().enumerate() {
            let mut detail: rr::NodeDetail = unsafe { std::mem::zeroed() };
            self.lib.check_status(unsafe { detail_fn(tree, index, &mut detail) })?;
            let mut row = json!({
                "index": index,
                "container": node.is_leaf == 0,
                "branchType": detail.branch_type,
                "name": unsafe { cstr(node.name) },
                "conditionCount": node.condition_count,
                "children": unsafe { items(node.children, node.children_count) },
            });
            if node.has_flags != 0 {
                row["flags"] = json!(node.flags);
            }
            if detail.has_leaf_flags != 0 {
                row["leafFlags"] = json!(detail.leaf_flags);
            }
            nodes.push(row);
        }
        let mut out = json!({ "decoded": view.decoded != 0, "version": meta.version, "nodes": nodes });
        if let Some(template) = unsafe { key_json(meta.template_package) }.as_str() {
            out["template"] = json!(template);
        }
        Ok(out)
    }

    pub fn read_package_fragments(&self, plugin: &str, form_key: &str) -> ReadResult<Value> {
        let decode: rr::FnDecode<rr::PackFragments> = self.lib.symbol("radicle_pack_fragments_decode")?;
        let free: rr::FnFree<rr::PackFragments> = self.lib.symbol("radicle_pack_fragments_free")?;
        self.with_version(plugin, form_key, "PACK", |rec, _| {
            let frags = Held::decode(self, decode, free, rec)?;
            let view = frags.get();
            let mut out = json!({ "state": fragment_state_name(view.state), "fragments": fragment_rows(view.rows, view.row_count) });
            if view.state == 3 && !view.script_name.is_null() {
                out["script"] = unsafe { cstr_json(view.script_name) };
            }
            if view.state == 2 {
                out["failure"] = unsafe { cstr_json(view.failure) };
            }
            Ok(out)
        })
    }

    pub fn read_quest_fragments(&self, plugin: &str, form_key: &str) -> ReadResult<Value> {
        let rows_fn: rr::FnRuntimeRowsRecord = self.lib.symbol("radicle_quest_runtime_rows_record")?;
        self.with_version(plugin, form_key, "QUST", |rec, _| {
            let mut rows: *mut *mut c_char = ptr::null_mut();
            let mut count = 0usize;
            self.lib.check_status(unsafe { rows_fn(self.raw, rec, &mut rows, &mut count) })?;
            let lines = unsafe { self.lib.take_string_array(rows, count) };
            Ok(parse_runtime_rows(&lines))
        })
    }

    pub fn record_names(&self, form_key: &str) -> ReadResult<Value> {
        let winner: crate::papyrus_raw::FnEnvWinner = self.lib.symbol("radicle_env_winner")?;
        let record_info: rr::FnRecordInfo = self.lib.symbol("radicle_record_get_info")?;
        let (local_id, owner) = parse_form_key_str(form_key)?;
        let c_owner = CString::new(owner)?;
        let mut record: *const RadicleRecord = ptr::null();
        let status = unsafe { winner(self.raw, Key { plugin: c_owner.as_ptr(), local_id }, &mut record) };
        if status == RadicleStatus::NotFound as i32 || (status == 0 && record.is_null()) {
            return Err(ReadError::RecordNotFound(form_key.to_string()));
        }
        self.lib.check_status(status)?;
        let mut info = RadicleRecordInfo::default();
        self.lib.check_status(unsafe { record_info(self.raw, record, &mut info) })?;
        let mut out = Map::new();
        identity(&mut out, &info);
        out.remove("formKey");
        Ok(Value::Object(out))
    }
}

pub(crate) fn fragment_rows(rows: *const rr::FragmentRow, count: usize) -> Value {
    Value::Array(
        unsafe { items(rows, count) }
            .iter()
            .map(|r| {
                json!({
                    "kind": r.kind,
                    "script": unsafe { cstr(r.script) },
                    "function": unsafe { cstr(r.function) },
                })
            })
            .collect(),
    )
}
