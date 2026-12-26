//! The Lua script library (bundled and user scripts) and the runner calls.

use std::fs;
use std::path::PathBuf;

use serde_json::{json, Value};

use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::script::ScriptRuns;
use crate::tool_util::publish;

pub(crate) const MAX_SCRIPT_BYTES: u64 = 1024 * 1024;

macro_rules! bundled {
    ($($file:literal),+) => {
        [$(($file, include_str!(concat!("../../../../scripts/", $file)))),+]
    };
}

const BUNDLED: [(&str, &str); 5] = bundled!(
    "add-keyword-to-selected.lua",
    "export-ids.lua",
    "list-itms.lua",
    "rename-edid-prefix.lua",
    "weapon-damage-by-keyword.lua"
);

pub struct ScriptTarget {
    user_dir: PathBuf,
    runs: Option<ScriptRuns>,
}

fn script_file(name: &str) -> Result<String, RpcError> {
    let mut file = name.to_string();
    if !file.ends_with(".lua") {
        file.push_str(".lua");
    }
    let safe = file.len() <= 100
        && !file.starts_with('.')
        && !file.contains("..")
        && file.chars().all(|c| c.is_ascii_alphanumeric() || " _-.()".contains(c));
    if !safe {
        return Err(RpcError::new("InvalidScriptName", "Script name is not allowed"));
    }
    Ok(file)
}

fn description(text: &str) -> String {
    let first = text.lines().map(str::trim).find(|line| !line.is_empty()).unwrap_or_default();
    let body = first.strip_prefix("--").unwrap_or_default().trim();
    body.chars().take(200).collect()
}

fn row(file: &str, origin: &str, text: &str) -> Value {
    json!({
        "file": file,
        "name": file.strip_suffix(".lua").unwrap_or(file),
        "origin": origin,
        "description": description(text),
    })
}

impl ScriptTarget {
    pub fn new(user_dir: PathBuf) -> Self {
        Self { user_dir, runs: None }
    }

    pub(crate) fn with_runner(mut self, runs: ScriptRuns) -> Self {
        self.runs = Some(runs);
        self
    }

    fn runner(&self) -> Result<&ScriptRuns, RpcError> {
        self.runs
            .as_ref()
            .ok_or_else(|| RpcError::new("ScriptRunnerUnavailable", "This host has no script runner"))
    }

    fn read_user(&self, file: &str) -> Result<String, RpcError> {
        let path = self.user_dir.join(file);
        let meta = fs::metadata(&path)
            .map_err(|_| RpcError::new("ScriptNotFound", format!("Could not read {file}")))?;
        if meta.len() > MAX_SCRIPT_BYTES {
            return Err(RpcError::new("ScriptTooLarge", "Script is larger than 1 MiB"));
        }
        let bytes = fs::read(&path).map_err(|e| RpcError::new("ScriptNotFound", format!("{file}: {e}")))?;
        Ok(String::from_utf8_lossy(&bytes).into_owned())
    }

    fn list(&self) -> Value {
        let mut names: Vec<String> = fs::read_dir(&self.user_dir)
            .into_iter()
            .flatten()
            .flatten()
            .filter_map(|entry| entry.file_name().into_string().ok())
            .filter(|name| name.ends_with(".lua") && script_file(name).is_ok())
            .collect();
        names.sort();
        let mut rows: Vec<Value> = names
            .iter()
            .filter_map(|name| self.read_user(name).ok().map(|text| row(name, "user", &text)))
            .collect();
        rows.extend(BUNDLED.iter().map(|(file, text)| row(file, "bundled", text)));
        Value::Array(rows)
    }

    fn read(&self, args: &[Value]) -> Result<Value, RpcError> {
        let file = script_file(string_arg(args, 0))?;
        let bundled = string_arg(args, 1) == "bundled";
        let text = if bundled {
            let found = BUNDLED.iter().find(|(name, _)| *name == file);
            let (_, text) =
                found.ok_or_else(|| RpcError::new("ScriptNotFound", format!("Could not read {file}")))?;
            (*text).to_string()
        } else {
            self.read_user(&file)?
        };
        let origin = if bundled { "bundled" } else { "user" };
        Ok(json!({ "file": file, "origin": origin, "text": text }))
    }

    fn save(&self, args: &[Value]) -> Result<Value, RpcError> {
        let file = script_file(string_arg(args, 0))?;
        let text = string_arg(args, 1);
        if text.len() as u64 > MAX_SCRIPT_BYTES {
            return Err(RpcError::new("ScriptTooLarge", "Script is larger than 1 MiB"));
        }
        publish(&self.user_dir.join(&file), text.as_bytes(), true, "OutputExists")?;
        Ok(json!({ "file": file, "origin": "user" }))
    }

    fn delete(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = self.user_dir.join(script_file(string_arg(args, 0))?);
        if !path.is_file() {
            return Ok(json!({ "deleted": false }));
        }
        fs::remove_file(&path).map_err(|e| RpcError::new("ScriptDeleteFailed", e.to_string()))?;
        Ok(json!({ "deleted": true }))
    }
}

impl RpcTarget for ScriptTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "ListScripts" => Ok(self.list()),
            "ReadScript" => self.read(args),
            "SaveScript" => self.save(args),
            "DeleteScript" => self.delete(args),
            "Start" => self.runner()?.start(args),
            "Poll" => self.runner()?.poll(args),
            "Stop" => self.runner()?.stop(args),
            "RunSync" => self.runner()?.run_sync(args),
            _ => Err(RpcError::unknown_method("script", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn saves_lists_reads_and_deletes_user_scripts_only_inside_the_folder() {
        let dir = tempfile::tempdir().unwrap();
        let target = ScriptTarget::new(dir.path().join("scripts"));
        target.invoke("SaveScript", &[json!("mine"), json!("-- Says hi\nLog('hi')\n")]).unwrap();
        let rows = target.invoke("ListScripts", &[]).unwrap();
        assert_eq!(rows[0], json!({"file": "mine.lua", "name": "mine", "origin": "user", "description": "Says hi"}));
        assert_eq!(rows.as_array().unwrap().len(), 1 + BUNDLED.len());
        let read = target.invoke("ReadScript", &[json!("export-ids.lua"), json!("bundled")]).unwrap();
        assert!(!read["text"].as_str().unwrap().is_empty());
        for bad in ["../x", "a/b", "a\\b", ".hidden"] {
            let err = target.invoke("SaveScript", &[json!(bad), json!("x")]).unwrap_err();
            assert_eq!(err.kind, "InvalidScriptName", "{bad}");
        }
        assert_eq!(target.invoke("DeleteScript", &[json!("mine.lua")]).unwrap(), json!({"deleted": true}));
        assert_eq!(target.invoke("Start", &[]).unwrap_err().kind, "ScriptRunnerUnavailable");
    }
}
