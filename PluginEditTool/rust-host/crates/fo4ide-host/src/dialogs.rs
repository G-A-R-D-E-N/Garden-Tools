use std::path::PathBuf;
use std::sync::Arc;

use serde_json::Value;

use crate::rpc::{string_arg, RpcError};

pub trait FileDialogs: Send + Sync {
    fn supported(&self) -> bool;
    fn pick_folder(&self, title: Option<&str>, initial_dir: Option<&str>)
        -> Result<Option<String>, String>;
    fn pick_file(
        &self,
        title: Option<&str>,
        filter: Option<&str>,
        initial_path: Option<&str>,
    ) -> Result<Option<String>, String>;
    fn pick_save(
        &self,
        title: Option<&str>,
        filter: Option<&str>,
        initial_path: Option<&str>,
    ) -> Result<Option<String>, String>;
}

pub struct NoDialogs;

impl FileDialogs for NoDialogs {
    fn supported(&self) -> bool {
        false
    }

    fn pick_folder(&self, _: Option<&str>, _: Option<&str>) -> Result<Option<String>, String> {
        Err(unsupported())
    }

    fn pick_file(
        &self,
        _: Option<&str>,
        _: Option<&str>,
        _: Option<&str>,
    ) -> Result<Option<String>, String> {
        Err(unsupported())
    }

    fn pick_save(
        &self,
        _: Option<&str>,
        _: Option<&str>,
        _: Option<&str>,
    ) -> Result<Option<String>, String> {
        Err(unsupported())
    }
}

fn unsupported() -> String {
    "File dialogs are only available in the desktop shell".to_string()
}

pub fn no_dialogs() -> Arc<dyn FileDialogs> {
    Arc::new(NoDialogs)
}

pub fn dialog_result(picked: Result<Option<String>, String>) -> Result<Value, RpcError> {
    picked
        .map(|path| Value::String(path.unwrap_or_default()))
        .map_err(|message| RpcError::new("FileDialogUnavailable", message))
}

pub fn non_empty(arg: &str) -> Option<&str> {
    let trimmed = arg.trim();
    (!trimmed.is_empty()).then_some(trimmed)
}

pub fn browse_file(dialogs: &dyn FileDialogs, args: &[Value]) -> Result<Value, RpcError> {
    dialog_result(dialogs.pick_file(
        non_empty(string_arg(args, 0)).or(Some("Open file")),
        non_empty(string_arg(args, 1)),
        None,
    ))
}

pub fn browse_folder(dialogs: &dyn FileDialogs, args: &[Value]) -> Result<Value, RpcError> {
    dialog_result(dialogs.pick_folder(
        non_empty(string_arg(args, 0)).or(Some("Select folder")),
        None,
    ))
}

pub fn browse_save(dialogs: &dyn FileDialogs, args: &[Value]) -> Result<Value, RpcError> {
    dialog_result(dialogs.pick_save(
        non_empty(string_arg(args, 0)).or(Some("Save as")),
        non_empty(string_arg(args, 1)),
        None,
    ))
}

pub fn open_in_shell(args: &[Value]) -> Result<Value, RpcError> {
    let raw = string_arg(args, 0);
    let raw = raw.trim().trim_matches('"').trim();
    if raw.is_empty() {
        return Ok(Value::String("No path.".to_string()));
    }
    let mut folder = PathBuf::from(raw);
    if folder.is_file() {
        if let Some(parent) = folder.parent() {
            folder = parent.to_path_buf();
        }
    }
    if !folder.is_dir() {
        return Ok(Value::String(format!("Folder not found: {}", folder.display())));
    }
    let launcher = if cfg!(target_os = "windows") {
        "explorer.exe"
    } else if cfg!(target_os = "macos") {
        "open"
    } else {
        "xdg-open"
    };
    Ok(Value::String(match std::process::Command::new(launcher).arg(&folder).spawn() {
        Ok(_) => String::new(),
        Err(e) => format!("Error: {e}"),
    }))
}

#[cfg(test)]
pub struct ScriptedDialogs {
    pub folder: Option<String>,
    pub file: Option<String>,
}

#[cfg(test)]
impl FileDialogs for ScriptedDialogs {
    fn supported(&self) -> bool {
        true
    }

    fn pick_folder(&self, _: Option<&str>, _: Option<&str>) -> Result<Option<String>, String> {
        Ok(self.folder.clone())
    }

    fn pick_file(
        &self,
        _: Option<&str>,
        _: Option<&str>,
        _: Option<&str>,
    ) -> Result<Option<String>, String> {
        Ok(self.file.clone())
    }

    fn pick_save(
        &self,
        _: Option<&str>,
        _: Option<&str>,
        _: Option<&str>,
    ) -> Result<Option<String>, String> {
        Ok(self.file.clone())
    }
}
