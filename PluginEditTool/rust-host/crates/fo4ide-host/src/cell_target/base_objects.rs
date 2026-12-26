use std::cmp::Ordering;
use std::collections::BTreeMap;

use serde_json::{json, Value};

use crate::backend_reads::friendly_record_name;
use crate::rpc::RpcError;
use crate::runtime::RadicleRuntime;

const DEFAULT_LIMIT: usize = 100;
const MAX_LIMIT: usize = 200;

// Constraint: a subset of the schema sigBaseObjects set that radicle_plugin_place_reference accepts.
const PLACEABLE_SIGNATURES: &[&str] = &[
    "ACTI", "ADDN", "ALCH", "AMMO", "ARMO", "BNDS", "BOOK", "CONT", "DOOR", "FLOR",
    "FURN", "HAZD", "IDLM", "INGR", "KEYM", "LIGH", "LVLI", "MISC", "MSTT", "NOTE",
    "NPC_", "PROJ", "SCOL", "SCRL", "STAT", "TACT", "TERM", "TREE", "WEAP",
];

struct BaseObjectQueryArgs {
    sig_filter: String,
    text: String,
    text_lower: String,
    match_mode: String,
    scopes: Vec<String>,
    active_plugin: String,
    hide_deleted: bool,
    placeable_with_model: bool,
    sort_by: String,
    sort_dir: String,
    offset: usize,
    limit: usize,
}

impl BaseObjectQueryArgs {
    fn from_arg(val: Option<&Value>) -> Result<Self, RpcError> {
        let obj: Value = match val {
            None | Some(Value::Null) => json!({}),
            Some(Value::String(raw)) => serde_json::from_str(raw)
                .map_err(|e| RpcError::new("InvalidArgument", format!("query JSON invalid: {e}")))?,
            Some(v @ Value::Object(_)) => v.clone(),
            _ => return Err(RpcError::new("InvalidArgument", "query must be an object or JSON string")),
        };
        let s = |k: &str| obj.get(k).and_then(Value::as_str).unwrap_or("").trim().to_string();
        let text = {
            let q = s("query");
            if q.is_empty() { s("text") } else { q }
        };
        let scopes = obj
            .get("scopes")
            .and_then(Value::as_array)
            .map(|arr| {
                arr.iter()
                    .filter_map(Value::as_str)
                    .map(|x| x.trim().to_ascii_lowercase())
                    .filter(|x| !x.is_empty())
                    .collect::<Vec<_>>()
            })
            .filter(|v| !v.is_empty())
            .unwrap_or_else(|| vec!["editorid".into(), "name".into(), "hexid".into()]);
        let limit = obj
            .get("limit")
            .and_then(Value::as_u64)
            .map(|n| (n as usize).clamp(1, MAX_LIMIT))
            .unwrap_or(DEFAULT_LIMIT);
        let offset = obj
            .get("offset")
            .and_then(Value::as_u64)
            .map(|n| n as usize)
            .unwrap_or(0);
        let sort_by = {
            let raw = s("sortBy");
            if raw.is_empty() { "editorId".to_string() } else { raw }
        };
        let sort_dir = if s("sortDir").eq_ignore_ascii_case("desc") {
            "desc".to_string()
        } else {
            "asc".to_string()
        };
        let match_mode = {
            let raw = s("match").to_ascii_lowercase();
            if raw.is_empty() { "contains".to_string() } else { raw }
        };
        Ok(Self {
            sig_filter: s("type").to_ascii_uppercase(),
            text_lower: text.to_ascii_lowercase(),
            text,
            match_mode,
            scopes,
            active_plugin: s("activePlugin"),
            hide_deleted: obj.get("hideDeleted").and_then(Value::as_bool).unwrap_or(false),
            placeable_with_model: obj.get("placeableWithModel").and_then(Value::as_bool).unwrap_or(false),
            sort_by,
            sort_dir,
            offset,
            limit,
        })
    }

    fn matches_text(&self, candidate: &str) -> bool {
        if self.text_lower.is_empty() {
            return true;
        }
        let c = candidate.to_ascii_lowercase();
        match self.match_mode.as_str() {
            "exact" => c == self.text_lower,
            "startswith" => c.starts_with(&self.text_lower),
            _ => c.contains(&self.text_lower),
        }
    }
}

struct Row {
    form_key: String,
    hex_id: String,
    editor_id: String,
    name: String,
    signature: &'static str,
    type_name: &'static str,
    model_path: String,
    winning_plugin: String,
    deleted: bool,
    has_model: bool,
}

fn row_matches_text(
    query: &BaseObjectQueryArgs,
    editor_id: &str,
    name: &str,
    hex_id: &str,
    model_path: &str,
    owner_plugin: &str,
) -> bool {
    if query.text.is_empty() {
        return true;
    }
    query.scopes.iter().any(|scope| match scope.as_str() {
        "editorid" => query.matches_text(editor_id),
        "name" => query.matches_text(name),
        "hexid" => query.matches_text(hex_id),
        "modelpath" => query.matches_text(model_path),
        "plugin" => query.matches_text(owner_plugin),
        _ => false,
    })
}

fn row_for_winner(
    env: &radicle_ffi::EnvHandle,
    w: radicle_ffi::cells::RecordSummary,
    sig: &'static str,
    type_name: &'static str,
    query: &BaseObjectQueryArgs,
) -> Option<Row> {
    if query.hide_deleted && w.deleted {
        return None;
    }
    if !query.active_plugin.is_empty() && !w.owner_plugin.eq_ignore_ascii_case(&query.active_plugin)
    {
        return None;
    }
    let editor_id = w.editor_id.unwrap_or_default();
    let name = w.name_text.unwrap_or_default();
    let hex_id = format!("{:08X}", w.local_id);
    let model_path = env
        .winner_info(&w.owner_plugin, w.local_id)
        .ok()
        .and_then(|info| info.model_path)
        .unwrap_or_default();
    let has_model = !model_path.is_empty();
    if query.placeable_with_model && !has_model {
        return None;
    }
    if !row_matches_text(query, &editor_id, &name, &hex_id, &model_path, &w.owner_plugin) {
        return None;
    }
    let winning_plugin = w.owner_plugin;
    let form_key = format!("{:06X}:{}", w.local_id, winning_plugin);
    Some(Row {
        form_key,
        hex_id,
        editor_id,
        name,
        signature: sig,
        type_name,
        model_path,
        winning_plugin,
        deleted: w.deleted,
        has_model,
    })
}

fn collect_signature_rows(
    env: &radicle_ffi::EnvHandle,
    sig: &'static str,
    type_name: &'static str,
    query: &BaseObjectQueryArgs,
    type_counts: &mut BTreeMap<String, usize>,
    matched: &mut Vec<Row>,
    total_all: &mut usize,
) {
    let Ok(winners) = env.winners_of(sig) else {
        return;
    };
    if winners.is_empty() {
        return;
    }
    type_counts.insert(sig.to_string(), winners.len());
    *total_all += winners.len();
    if !query.sig_filter.is_empty() && query.sig_filter != sig {
        return;
    }
    for winner in winners {
        if let Some(row) = row_for_winner(env, winner, sig, type_name, query) {
            matched.push(row);
        }
    }
}

fn sort_rows(rows: &mut [Row], query: &BaseObjectQueryArgs) {
    let sort_key = query.sort_by.to_ascii_lowercase();
    rows.sort_by(|a, b| {
        let ord = match sort_key.as_str() {
            "hexid" => a.hex_id.cmp(&b.hex_id),
            "name" => a.name.to_ascii_lowercase().cmp(&b.name.to_ascii_lowercase()),
            "type" => a.signature.cmp(b.signature),
            "modelpath" => a
                .model_path
                .to_ascii_lowercase()
                .cmp(&b.model_path.to_ascii_lowercase()),
            "plugin" => a
                .winning_plugin
                .to_ascii_lowercase()
                .cmp(&b.winning_plugin.to_ascii_lowercase()),
            _ => a
                .editor_id
                .to_ascii_lowercase()
                .cmp(&b.editor_id.to_ascii_lowercase()),
        };
        let ord = if ord == Ordering::Equal {
            a.form_key.cmp(&b.form_key)
        } else {
            ord
        };
        if query.sort_dir == "desc" {
            ord.reverse()
        } else {
            ord
        }
    });
}

fn page_rows(rows: Vec<Row>, query: &BaseObjectQueryArgs) -> Vec<Value> {
    rows.into_iter()
        .skip(query.offset)
        .take(query.limit)
        .map(|r| {
            json!({
                "formKey": r.form_key,
                "hexId": r.hex_id,
                "editorId": r.editor_id,
                "name": r.name,
                "signature": r.signature,
                "typeName": r.type_name,
                "modelPath": r.model_path,
                "winningPlugin": r.winning_plugin,
                "deleted": r.deleted,
                "hasModel": r.has_model,
            })
        })
        .collect()
}

pub(crate) fn list_base_objects(runtime: &RadicleRuntime, args: &[Value]) -> Result<Value, RpcError> {
    let query = BaseObjectQueryArgs::from_arg(args.first())?;
    let guard = runtime.env_state.read().expect("env_state lock poisoned");
    let Some(env) = guard.env.as_ref() else {
        return Err(RpcError::new(
            "EnvironmentNotLoaded",
            "Load a Fallout 4 Data folder or MO2 profile before listing base objects",
        ));
    };

    let mut type_counts: BTreeMap<String, usize> = BTreeMap::new();
    let mut matched: Vec<Row> = Vec::new();
    let mut total_all = 0usize;
    for &sig in PLACEABLE_SIGNATURES {
        collect_signature_rows(
            env,
            sig,
            friendly_record_name(sig),
            &query,
            &mut type_counts,
            &mut matched,
            &mut total_all,
        );
    }

    sort_rows(&mut matched, &query);
    let matched_count = matched.len();
    let page = page_rows(matched, &query);
    let payload = json!({
        "total": matched_count,
        "totalUnfiltered": total_all,
        "matched": matched_count,
        "offset": query.offset,
        "limit": query.limit,
        "sortBy": query.sort_by,
        "sortDir": query.sort_dir,
        "typeCounts": type_counts,
        "items": page,
    });
    Ok(Value::String(payload.to_string()))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;

    #[test]
    fn every_placeable_signature_has_a_name() {
        for sig in PLACEABLE_SIGNATURES {
            assert_ne!(friendly_record_name(sig), "Record", "{sig}");
        }
    }

    #[test]
    fn query_args_clamp_limit_and_parse_json_string() {
        let q = BaseObjectQueryArgs::from_arg(Some(&json!(r#"{"type":"stat","limit":999,"sortDir":"desc"}"#))).unwrap();
        assert_eq!(q.sig_filter, "STAT");
        assert_eq!(q.limit, 200);
        assert_eq!(q.sort_dir, "desc");
        assert!(q.matches_text("MyStatic"));
    }

    #[test]
    fn match_modes_behave_as_expected() {
        let q_exact = BaseObjectQueryArgs::from_arg(Some(&json!({"query":"Chair","match":"exact"}))).unwrap();
        assert!(q_exact.matches_text("chair"));
        assert!(!q_exact.matches_text("Chair01"));

        let q_start = BaseObjectQueryArgs::from_arg(Some(&json!({"query":"Chair","match":"startsWith"}))).unwrap();
        assert!(q_start.matches_text("Chair01"));
        assert!(!q_start.matches_text("OldChair"));
    }

    #[test]
    fn list_base_objects_reports_environment_not_loaded() {
        let runtime = RadicleRuntime::without_library();
        let err = list_base_objects(&runtime, &[json!({})]).unwrap_err();
        assert_eq!(err.kind, "EnvironmentNotLoaded");
    }
}
