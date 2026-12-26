use std::path::PathBuf;

use serde_json::Value;

use crate::hkx_target::{limit_arg, HkxTarget, MAX_LIMIT};
use crate::nif_io::radicle_json;
use crate::rpc::{string_arg, RpcError};

const DEFAULT_CHECK_FILES: usize = 2000;

fn form_id_arg(args: &[Value], index: usize) -> Result<u32, RpcError> {
    let text = string_arg(args, index).trim();
    let (digits, radix) = text
        .strip_prefix("0x")
        .or_else(|| text.strip_prefix("0X"))
        .map_or((text, 10), |hex| (hex, 16));
    Some(digits)
        .filter(|d| d.chars().all(|c| c.is_digit(radix)))
        .and_then(|d| u32::from_str_radix(d, radix).ok())
        .filter(|id| *id != 0)
        .ok_or_else(|| RpcError::new("InvalidFormId", "form id must be a nonzero number, hex with 0x or decimal"))
}

impl HkxTarget {
    fn optional_folder(&self, raw: &str) -> Result<Option<PathBuf>, RpcError> {
        let folder = raw.trim();
        if folder.is_empty() {
            return Ok(None);
        }
        self.guard.validate_read_path(folder).map(Some)
    }

    pub(crate) fn validate_behavior_graph(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        radicle_json(self.lib()?.hkx_behavior_validate(&bytes), "HkxRead")
    }

    pub(crate) fn subgraph(&self, args: &[Value]) -> Result<Value, RpcError> {
        // Radicle reads the plugin itself, and master files exceed the preview byte cap.
        let plugin = self.guard.validate_read_path(string_arg(args, 0))?;
        if !plugin.is_file() {
            return Err(RpcError::new("FileNotFound", format!("{} is not a file", plugin.display())));
        }
        let form_id = form_id_arg(args, 1)?;
        let data = self.optional_folder(string_arg(args, 2))?;
        radicle_json(self.lib()?.hkx_race_subgraph(&plugin, form_id, data.as_deref()), "SubgraphFailed")
    }

    pub(crate) fn project_check(&self, args: &[Value]) -> Result<Value, RpcError> {
        let project = string_arg(args, 0).trim().replace('\\', "/");
        if project.is_empty() {
            return Err(RpcError::new("InvalidArguments", "project path is required"));
        }
        let data = self.optional_folder(string_arg(args, 1))?;
        let mo2 = self.optional_folder(string_arg(args, 2))?;
        let reply = self.lib()?.hkx_project_check(
            &project,
            data.as_deref(),
            mo2.as_deref(),
            string_arg(args, 3).trim(),
            limit_arg(args, 4, DEFAULT_CHECK_FILES),
            string_arg(args, 5).trim(),
        );
        radicle_json(reply, "ProjectCheckFailed")
    }

    pub(crate) fn project_index(&self, args: &[Value]) -> Result<Value, RpcError> {
        let root = self.guard.validate_read_path(string_arg(args, 0))?;
        let limit = limit_arg(args, 2, MAX_LIMIT);
        radicle_json(self.lib()?.hkx_project_index(&root, string_arg(args, 1), limit), "ProjectIndexFailed")
    }
}
