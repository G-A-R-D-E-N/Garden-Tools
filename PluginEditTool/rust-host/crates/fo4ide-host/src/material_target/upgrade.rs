use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use super::MaterialTarget;
use crate::folder_files;
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::tool_util::{display, extension_lower, radicle_err};

const MAX_LISTED_ITEMS: usize = 500;

fn upgrade_inputs(source: &Path) -> Result<Vec<PathBuf>, RpcError> {
    if !source.is_dir() {
        return Ok(vec![source.to_path_buf()]);
    }
    let mut files = Vec::new();
    if folder_files::collect_regular_files(source, &mut files)? {
        return Err(RpcError::new(
            "MaterialFolderTooLarge",
            "The folder holds too many files; choose a smaller folder",
        ));
    }
    files.retain(|path| {
        matches!(
            extension_lower(&path.to_string_lossy()).as_str(),
            "bgsm" | "nif"
        )
    });
    if files.is_empty() {
        return Err(RpcError::new(
            "InvalidArguments",
            "The folder holds no .bgsm or .nif files",
        ));
    }
    files.sort();
    Ok(files)
}

fn upgrade_reply(raw: &str) -> Result<Value, RpcError> {
    let mut report: Value = serde_json::from_str(raw)
        .map_err(|e| RpcError::new("MaterialUpgradeFailed", e.to_string()))?;
    report["ok"] = json!(report["failed"].as_u64() == Some(0));
    if let Some(items) = report["items"].as_array_mut() {
        items.truncate(MAX_LISTED_ITEMS);
    }
    Ok(Value::String(report.to_string()))
}

impl MaterialTarget {
    pub(super) fn upgrade_pbr(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = string_arg(args, 0).trim();
        let output = string_arg(args, 1).trim();
        let data_folder = string_arg(args, 2).trim();
        let dry_run = bool_arg(args, 3);
        let overwrite = bool_arg(args, 4);
        if source.is_empty() {
            return Err(RpcError::new(
                "InvalidArguments",
                "A source material, mesh or folder is required",
            ));
        }
        if !dry_run {
            if output.is_empty() {
                return Err(RpcError::new(
                    "OutputPathRequired",
                    "An output folder is required",
                ));
            }
            self.policy.ensure_inside_roots(Path::new(output))?;
            self.policy.check_write_guard(Path::new(output), false)?;
        }
        let lib = self.policy.require_radicle()?;
        let inputs: Vec<String> = upgrade_inputs(Path::new(source))?
            .iter()
            .map(|path| display(path))
            .collect();
        let data_folders: Vec<&str> = [data_folder]
            .into_iter()
            .filter(|folder| !folder.is_empty())
            .collect();
        let request = json!({
            "inputs": inputs,
            "dataFolders": data_folders,
            "output": output,
            "dryRun": dry_run,
            "overwrite": overwrite,
        });
        let raw = lib
            .asset_pbr_upgrade(&request.to_string())
            .map_err(|e| radicle_err("MaterialUpgradeFailed", e))?;
        upgrade_reply(&raw)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn folder_inputs_take_only_materials_and_meshes() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::create_dir_all(dir.path().join("props")).unwrap();
        std::fs::write(dir.path().join("props/a.BGSM"), b"x").unwrap();
        std::fs::write(dir.path().join("props/b.nif"), b"x").unwrap();
        std::fs::write(dir.path().join("props/c.bgem"), b"x").unwrap();
        assert_eq!(
            upgrade_inputs(dir.path()).unwrap(),
            vec![
                dir.path().join("props").join("a.BGSM"),
                dir.path().join("props").join("b.nif"),
            ]
        );
        let file = dir.path().join("props/c.bgem");
        assert_eq!(upgrade_inputs(&file).unwrap(), vec![file]);
        let empty = tempfile::tempdir().unwrap();
        assert_eq!(
            upgrade_inputs(empty.path()).unwrap_err().kind,
            "InvalidArguments"
        );
    }

    #[test]
    fn reply_marks_failures_and_caps_the_item_list() {
        let items: Vec<Value> = (0..=MAX_LISTED_ITEMS).map(|n| json!(n)).collect();
        let raw = json!({"failed": 1, "items": items}).to_string();
        let reply = upgrade_reply(&raw).unwrap();
        let reply: Value = serde_json::from_str(reply.as_str().unwrap()).unwrap();
        assert_eq!(reply["ok"], json!(false));
        assert_eq!(reply["items"].as_array().unwrap().len(), MAX_LISTED_ITEMS);
    }
}
