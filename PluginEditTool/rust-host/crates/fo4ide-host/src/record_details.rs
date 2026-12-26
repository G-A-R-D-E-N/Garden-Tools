use serde_json::{json, Value};

use crate::backend_reads::friendly_record_name;
use crate::backend_target::BackendTarget;
use crate::records_target::parse_form_key_args;
use crate::rpc::RpcError;
use crate::workspace_session::parse_form_key;

fn text<'a>(row: &'a Value, key: &str) -> &'a str {
    row[key].as_str().unwrap_or_default()
}

/// The FormID as `file` stores it: the owner's slot in its master list, or one past the list for its own records.
fn stored_form_id(file: &str, masters: &[String], owner: &str, local_id: u32) -> u32 {
    let slot = masters
        .iter()
        .position(|master| master.eq_ignore_ascii_case(owner))
        .or_else(|| file.eq_ignore_ascii_case(owner).then_some(masters.len()));
    slot.map_or(local_id, |slot| ((slot as u32) << 24) | local_id)
}

// Constraint: versions are conflict matrix rows, lowest priority first.
fn details(
    versions: &[Value],
    plugin: &str,
    local_id: u32,
    masters: &[String],
    editor_id_of: impl FnOnce(&str, u32) -> Option<String>,
) -> Value {
    let Some(winner) = versions.last() else {
        return Value::Null;
    };
    let signature = text(winner, "signature");
    let base_path = format!("{signature}\\Base");
    let base = winner["fields"]
        .as_array()
        .into_iter()
        .flatten()
        .find(|field| field["path"] == base_path.as_str())
        .and_then(|field| parse_form_key(text(field, "value")).ok())
        .filter(|(id, _)| *id != 0);
    let (base_label, base_key) = match base {
        Some((id, owner)) => {
            let label = match editor_id_of(&owner, id).filter(|name| !name.is_empty()) {
                Some(name) => format!("{id:08X} <{name}>"),
                None => format!("{id:08X}"),
            };
            (label, format!("{id:06X}:{owner}"))
        }
        None => Default::default(),
    };
    let file = text(winner, "plugin");
    json!({
        "FormKey": format!("{local_id:06X}:{plugin}"),
        "FormId": format!("{:08X}", stored_form_id(file, masters, plugin, local_id)),
        "EditorId": text(winner, "editorId"),
        "Signature": signature,
        "ClassName": friendly_record_name(signature),
        "BaseForm": base_label,
        "BaseFormKey": base_key,
        "File": file,
        "Winner": file,
        "OverrideCount": versions.len() - 1,
    })
}

impl BackendTarget {
    pub(crate) fn get_record_details(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (plugin, local_id) = parse_form_key_args(args)?;
        let matrix = self.get_conflict_matrix(args)?;
        let versions: Vec<Value> = serde_json::from_str(matrix.as_str().unwrap_or_default())
            .map_err(|e| RpcError::new("GetRecordDetailsFailed", e.to_string()))?;
        let winner = versions.last();
        // Constraint: staged_header locks env_state, so it runs before with_env.
        let staged = winner.and_then(|row| self.workspace.staged_header(text(row, "plugin")).ok().flatten());
        self.with_env(|state, env| {
            let masters = match staged {
                Some(header) => header.masters,
                None => {
                    let index = winner.and_then(|row| row["pluginIndex"].as_u64()).unwrap_or_default() as usize;
                    let count = state.plugins.get(index).map_or(0, |info| info.master_count);
                    (0..count)
                        .map(|master| env.plugin_master(index, master).map(|m| m.filename).unwrap_or_default())
                        .collect()
                }
            };
            let found = details(&versions, &plugin, local_id, &masters, |owner, id| {
                env.winner_info(owner, id).ok().and_then(|info| info.editor_id)
            });
            Ok(Value::String(found.to_string()))
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn details_describe_the_winning_version_and_its_base_form() {
        let versions = [
            json!({ "plugin": "A.esm", "signature": "REFR", "editorId": "Old", "fields": [] }),
            json!({
                "plugin": "B.esp", "signature": "REFR", "editorId": null,
                "fields": [{ "path": "REFR\\Base", "value": "00001A:A.esm" }],
            }),
        ];
        let got = details(&versions, "A.esm", 0x800, &[], |_, _| Some("Crate".into()));
        assert_eq!(
            got,
            json!({
                "FormKey": "000800:A.esm", "FormId": "00000800", "EditorId": "", "Signature": "REFR",
                "ClassName": friendly_record_name("REFR"), "BaseForm": "0000001A <Crate>",
                "BaseFormKey": "00001A:A.esm", "File": "B.esp", "Winner": "B.esp", "OverrideCount": 1,
            })
        );
        let plain = details(&versions[..1], "A.esm", 0x800, &[], |_, _| None);
        assert_eq!((&plain["BaseForm"], &plain["BaseFormKey"]), (&json!(""), &json!("")));
        assert_eq!(details(&[], "A.esm", 0x800, &[], |_, _| None), Value::Null);
    }

    // Regression: the inspector shows the object id alone, so an own record with one master reads 00000800.
    #[test]
    fn form_id_carries_the_master_slot_of_the_winning_file() {
        let own = [json!({ "plugin": "Mod.esp", "signature": "WEAP", "fields": [] })];
        let form_id = |owner: &str| details(&own, owner, 0x800, &["Base.esm".to_string()], |_, _| None)["FormId"].clone();
        assert_eq!(form_id("mod.ESP"), "01000800");
        assert_eq!(form_id("Base.esm"), "00000800");
    }
}
