use std::fs;
use std::path::{Path, PathBuf};

use serde_json::{json, Value};

use crate::file_guard::read_bounded_file;
use crate::hkx_target::{limit_arg, HkxTarget};
use crate::nif_io::{json_arg, radicle_error, radicle_json, whole_number};
use crate::rpc::{bool_arg, string_arg, RpcError};

const MAPPER_ROW_LIMIT: usize = 2000;

fn is_hkx_name(path: &Path) -> bool {
    path.file_name().is_some_and(|name| !name.to_string_lossy().contains(':'))
        && path.extension().is_some_and(|ext| ext.eq_ignore_ascii_case("hkx"))
}

fn same_file(a: &Path, b: &Path) -> bool {
    matches!((fs::canonicalize(a), fs::canonicalize(b)), (Ok(a), Ok(b)) if a == b)
}

fn limit_rows(reply: &mut Value, limit: usize) {
    for mapper in reply.get_mut("mappers").and_then(Value::as_array_mut).into_iter().flatten() {
        for key in ["rows", "chains"] {
            if let Some(rows) = mapper.get_mut(key).and_then(Value::as_array_mut) {
                rows.truncate(limit);
            }
        }
    }
}

impl HkxTarget {
    fn optional_hkx_output(&self, raw: &str, input: &Path, overwrite: bool) -> Result<Option<PathBuf>, RpcError> {
        let raw = raw.trim();
        if raw.is_empty() {
            return Ok(None);
        }
        if !is_hkx_name(Path::new(raw)) {
            return Err(RpcError::new("InvalidPath", "the output must be a .hkx file"));
        }
        self.guard.prepare_output(raw, Some(input), overwrite).map(Some)
    }

    fn publish_hkx(&self, target: &Path, bytes: &[u8], overwrite: bool) -> Result<(), RpcError> {
        self.guard.write_output(target, bytes, overwrite)?;
        if fs::read(target).is_ok_and(|written| written == bytes) {
            return Ok(());
        }
        Err(RpcError::new(
            "WriteVerifyFailed",
            format!("The written file does not match the validated bytes: {}", target.display()),
        ))
    }

    pub(crate) fn behavior_authoring(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        radicle_json(self.lib()?.hkx_behavior_authoring(&bytes), "HkxRead")
    }

    pub(crate) fn edit_behavior_graph(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (source, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let edits = json_arg(args, 1, "edits")?.to_string();
        let overwrite = bool_arg(args, 3);
        let target = self.optional_hkx_output(string_arg(args, 2), &source, overwrite)?;
        let (edited, report) =
            self.lib()?.hkx_behavior_edit(&bytes, &edits).map_err(|e| radicle_error("BehaviorEditRefused", e))?;
        let mut reply = radicle_json(Ok(report), "BehaviorEditRefused")?;
        reply["written"] = json!(false);
        if let Some(target) = target {
            self.publish_hkx(&target, &edited, overwrite)?;
            reply["written"] = json!(true);
            reply["path"] = json!(target.to_string_lossy());
        }
        Ok(reply)
    }

    pub(crate) fn read_mappers(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (_, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let mut reply = radicle_json(self.lib()?.hkx_mappers(&bytes, bool_arg(args, 1)), "HkxRead")?;
        limit_rows(&mut reply, limit_arg(args, 2, MAPPER_ROW_LIMIT));
        Ok(reply)
    }

    pub(crate) fn edit_mapper(&self, args: &[Value]) -> Result<Value, RpcError> {
        let (source, bytes) = self.guard.read_input(string_arg(args, 0))?;
        let mapper = whole_number(args.get(1), "mapper", "InvalidMapper")? as usize;
        let edits = json_arg(args, 2, "edits")?;
        let applied = edits.as_array().map_or(0, Vec::len);
        let overwrite = bool_arg(args, 4);
        let target = self.optional_hkx_output(string_arg(args, 3), &source, overwrite)?;
        let library = self.lib()?;

        let before = radicle_json(library.hkx_mappers(&bytes, false), "HkxRead")?;
        let expected = string_arg(args, 5);
        if !expected.is_empty() && before["source_sha256"] != expected {
            return Err(RpcError::new(
                "MapperSourceChanged",
                format!("Not edited: {} changed on disk after it was read; read it again", source.display()),
            ));
        }
        let edited = library
            .hkx_mapper_edit(&bytes, mapper, &edits.to_string())
            .map_err(|e| radicle_error("MapperEditRefused", e))?;
        let mut after = radicle_json(library.hkx_mappers(&edited, false), "HkxRead")?;
        limit_rows(&mut after, limit_arg(args, 6, MAPPER_ROW_LIMIT));

        let changed = edited != bytes;
        let mut saved = false;
        if let Some(target) = &target {
            let in_place = same_file(target, &source);
            if in_place && read_bounded_file(&source)? != bytes {
                return Err(RpcError::new(
                    "MapperSourceChanged",
                    format!("Not saved: {} changed on disk while it was edited", source.display()),
                ));
            }
            if changed || !in_place {
                self.publish_hkx(target, &edited, overwrite)?;
                saved = true;
            }
        }
        Ok(json!({
            "preview": target.is_none(),
            "saved": saved,
            "changed": changed,
            "out_path": target.map(|t| t.to_string_lossy().into_owned()).unwrap_or_default(),
            "mapper": mapper,
            "edits_applied": applied,
            "source_sha256": before["source_sha256"],
            "output_sha256": after["source_sha256"],
            "mapper_count": after["mapper_count"],
            "mappers": after["mappers"].take(),
        }))
    }
}

#[cfg(test)]
#[path = "hkx_graph_edit_tests.rs"]
mod tests;
