use std::collections::BTreeMap;

use radicle_ffi::records::RecordInfo;
use serde_json::{json, Value};

pub(crate) fn split_tree_path(path: &str) -> (&str, Option<&str>) {
    let Some((plugin, rest)) = path.split_once(['/', '\\']) else {
        return (path, None);
    };
    let signature = rest.split(" (").next().unwrap_or(rest).trim();
    (plugin, (!signature.is_empty()).then_some(signature))
}

pub(crate) fn open_record_key(path: &str) -> &str {
    path.rfind(['\\', '/']).map_or("", |at| &path[at + 1..])
}

/// One plugin's records cut down to what the tree shows, so the next expand copies nothing from Radicle.
pub(crate) struct PluginTree {
    owners: Vec<String>,
    // Constraint: each entry is (local id, index into owners), kept in plugin order.
    types: BTreeMap<String, Vec<(u32, u32)>>,
}

impl PluginTree {
    pub(crate) fn new(records: Vec<RecordInfo>) -> Self {
        let mut owners: Vec<String> = Vec::new();
        let mut types: BTreeMap<String, Vec<(u32, u32)>> = BTreeMap::new();
        for info in records.into_iter().filter(|info| info.signature != "TES4") {
            let owner = owners.iter().position(|owner| *owner == info.owner_plugin).unwrap_or_else(|| {
                owners.push(info.owner_plugin);
                owners.len() - 1
            });
            types.entry(info.signature).or_default().push((info.local_id, owner as u32));
        }
        Self { owners, types }
    }

    pub(crate) fn signature_rows(&self, file_path: &str) -> Vec<Value> {
        self.types
            .iter()
            .map(|(signature, records)| {
                json!({
                    "Key": format!("{signature} ({})", records.len()),
                    "ConflictStatus": 0,
                    "IsRecordNode": false,
                    "HasChildren": true,
                    "FilePath": file_path,
                })
            })
            .collect()
    }

    pub(crate) fn record_rows(&self, file_path: &str, signature: &str) -> Vec<Value> {
        self.types
            .get(signature)
            .into_iter()
            .flatten()
            .map(|&(local_id, owner)| {
                json!({
                    "Key": format!("{local_id:06X}:{}", self.owners[owner as usize]),
                    "ConflictStatus": 0,
                    "IsRecordNode": true,
                    "HasChildren": false,
                    "FilePath": file_path,
                })
            })
            .collect()
    }
}
