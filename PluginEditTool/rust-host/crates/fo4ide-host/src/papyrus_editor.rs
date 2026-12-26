use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::Duration;

use radicle_ffi::papyrus_analysis::{PapyrusCompileOptions, PapyrusImports, PapyrusOffsetQuery};
use serde_json::{json, Value};

use crate::http::MAX_RPC_BODY_BYTES;
use crate::papyrus_target::PapyrusTarget;
use crate::plugin_save_guard::{game_data_dirs, refuse_running_game_write};
use crate::rpc::{bool_arg, string_arg, RpcError};
use crate::write_guard::{is_path_inside_directory, is_path_writable_under, normalize_for_comparison};

mod lookup_text;

const MAX_SCRIPT_BYTES: u64 = 4 * 1024 * 1024;
const SYMBOL_LOOKUP_LIMIT: i32 = 500;
static TEMP_SEQ: AtomicU64 = AtomicU64::new(0);
const STAGED_MAX_AGE: Duration = Duration::from_secs(60 * 60);

fn strip_quotes(raw: &str) -> &str {
    raw.trim().trim_matches('"').trim()
}

fn non_blank(raw: &str) -> Option<&str> {
    let trimmed = raw.trim();
    (!trimmed.is_empty()).then_some(trimmed)
}

fn int_arg(args: &[Value], index: usize, default: i32) -> i32 {
    args.get(index)
        .and_then(Value::as_i64)
        .and_then(|v| i32::try_from(v).ok())
        .unwrap_or(default)
}

fn analysis_error(kind: &str, err: impl std::fmt::Display) -> RpcError {
    RpcError::new(kind, err.to_string())
}

fn compile_failed(report: &str) -> bool {
    let Some(line) = report.lines().find(|l| l.trim_start().starts_with("RESULT:")) else {
        return true;
    };
    let Some((_, after)) = line.split_once("succeeded,") else {
        return line.contains("FAILED");
    };
    let failed: String = after
        .trim_start()
        .chars()
        .take_while(char::is_ascii_digit)
        .collect();
    failed.parse::<u32>().ok().is_none_or(|n| n != 0)
}

pub(crate) fn decode_base64(raw: &str) -> Result<Vec<u8>, String> {
    let mut out = Vec::with_capacity(raw.len() / 4 * 3);
    let mut acc: u32 = 0;
    let mut bits = 0u32;
    let mut symbols = 0usize;
    let mut padded = false;
    for byte in raw.bytes() {
        let value = match byte {
            b'A'..=b'Z' => byte - b'A',
            b'a'..=b'z' => byte - b'a' + 26,
            b'0'..=b'9' => byte - b'0' + 52,
            b'+' | b'-' => 62,
            b'/' | b'_' => 63,
            b'=' => {
                padded = true;
                continue;
            }
            b' ' | b'\r' | b'\n' | b'\t' => continue,
            _ => return Err("Invalid base64 payload".to_string()),
        };
        if padded {
            return Err("Invalid base64 payload".to_string());
        }
        symbols += 1;
        acc = (acc << 6) | u32::from(value);
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push(((acc >> bits) & 0xFF) as u8);
        }
        if out.len() > MAX_RPC_BODY_BYTES {
            return Err("Dropped file is too large".to_string());
        }
    }
    if symbols % 4 == 1 {
        return Err("Invalid base64 payload".to_string());
    }
    Ok(out)
}

fn write_atomic(target: &Path, bytes: &[u8]) -> std::io::Result<()> {
    let dir = target.parent().unwrap_or(Path::new("."));
    std::fs::create_dir_all(dir)?;
    let name = target.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let temp = dir.join(format!(".{name}.{}.{}.tmp", std::process::id(), TEMP_SEQ.fetch_add(1, Ordering::Relaxed)));
    let result = std::fs::write(&temp, bytes).and_then(|()| std::fs::rename(&temp, target));
    if result.is_err() {
        let _ = std::fs::remove_file(&temp);
    }
    result
}

fn has_extension(path: &Path, expected: &str) -> bool {
    path.extension()
        .and_then(|ext| ext.to_str())
        .is_some_and(|ext| ext.eq_ignore_ascii_case(expected))
}

impl PapyrusTarget {
    fn base_imports(&self) -> Vec<String> {
        let guard = self.settings.read().expect("settings lock poisoned");
        guard
            .papyrus_base_imports
            .split(';')
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .map(ToString::to_string)
            .collect()
    }

    fn validate_script_path(&self, target: &Path, action: &str) -> Result<PathBuf, RpcError> {
        let resolved = normalize_for_comparison(target);
        let staged_root = std::env::temp_dir().join("fo4ide-staged");
        let staged_is_real_dir =
            std::fs::symlink_metadata(&staged_root).is_ok_and(|m| m.file_type().is_dir());
        if staged_is_real_dir
            && is_path_writable_under(&resolved, &normalize_for_comparison(&staged_root))
        {
            return Ok(resolved);
        }
        let roots = self.allowed_pex_roots();
        if roots.is_empty() {
            return Err(RpcError::new(
                "PathNotAllowed",
                format!("Configure a Data, MO2, Output, or Papyrus import root before {action}"),
            ));
        }
        if roots.iter().any(|root| is_path_writable_under(&resolved, root)) {
            return Ok(resolved);
        }
        Err(RpcError::new(
            "PathNotAllowed",
            format!(
                "Refusing to {action} outside configured workspace/modding roots: {}",
                target.display()
            ),
        ))
    }

    fn validate_natural_roots(&self, start: &Path, action: &str) -> Result<(), RpcError> {
        let parts: Vec<_> = start.components().collect();
        for i in (1..parts.len()).rev() {
            if !parts[i].as_os_str().eq_ignore_ascii_case("Source") {
                continue;
            }
            let source_root: PathBuf = parts[..=i].iter().collect();
            self.validate_script_path(&source_root, action)?;
            let user = source_root.join("User");
            if user.is_dir() {
                self.validate_script_path(&user, action)?;
            }
            break;
        }
        Ok(())
    }

    pub(crate) fn checked_imports(&self, raw: &str) -> Result<Option<String>, RpcError> {
        let mut dirs = Vec::new();
        for dir in raw.split(';').map(strip_quotes).filter(|d| !d.is_empty()) {
            let resolved = self.validate_script_path(Path::new(dir), "use a Papyrus import folder")?;
            dirs.push(resolved.to_string_lossy().into_owned());
        }
        Ok((!dirs.is_empty()).then(|| dirs.join(";")))
    }

    fn checked_hint(&self, raw: &str) -> Result<Option<String>, RpcError> {
        let Some(hint) = non_blank(strip_quotes(raw)) else {
            return Ok(None);
        };
        let resolved = self.validate_script_path(Path::new(hint), "analyse a Papyrus source path")?;
        Ok(Some(resolved.to_string_lossy().into_owned()))
    }

    fn guard_compile_output(&self, folder: &Path) -> Result<(), RpcError> {
        self.guard_script_write(folder, false)?;
        for data_dir in self.game_data_dirs() {
            if is_path_inside_directory(&data_dir, folder) {
                self.guard_script_write(&data_dir, false)?;
            }
        }
        Ok(())
    }

    fn game_data_dirs(&self) -> Vec<PathBuf> {
        let cfg = self.settings.read().expect("settings lock poisoned").clone();
        game_data_dirs(&self.runtime, &cfg)
    }

    fn guard_script_write(&self, target: &Path, allow_override: bool) -> Result<(), RpcError> {
        refuse_running_game_write(target, &self.game_data_dirs(), allow_override).map(|_| ())
    }

    pub(crate) fn check_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = strip_quotes(string_arg(args, 0));
        if source.is_empty() {
            return Err(RpcError::new("InvalidArgument", "Papyrus source path is required"));
        }
        let source_path = self.validate_script_path(Path::new(source), "check Papyrus source")?;
        let start_dir = if source_path.is_dir() { source_path.as_path() } else { source_path.parent().unwrap_or(source_path.as_path()) };
        self.validate_natural_roots(start_dir, "check Papyrus source")?;
        let source = source_path.to_string_lossy().into_owned();
        let semantic = args.get(1).is_none_or(|v| v.is_null() || v.as_bool().unwrap_or(true));
        let imports = self.checked_imports(string_arg(args, 2))?;
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: imports.as_deref(),
            base_imports: &base,
        };
        let text = self
            .require_library()?
            .papyrus_check(&source, semantic, ctx)
            .map_err(|e| analysis_error("PapyrusCheckFailed", e))?;
        Ok(Value::String(text))
    }

    pub(crate) fn analyze_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let text = string_arg(args, 0);
        let path = self.checked_hint(string_arg(args, 1))?;
        let out = self
            .require_library()?
            .papyrus_analyze_json(text, path.as_deref())
            .map_err(|e| analysis_error("PapyrusAnalyzeFailed", e))?;
        Ok(Value::String(out))
    }

    pub(crate) fn query_at(&self, query: PapyrusOffsetQuery, args: &[Value]) -> Result<Value, RpcError> {
        let text = string_arg(args, 0);
        let path = self.checked_hint(string_arg(args, 1))?;
        let position = int_arg(args, 2, 0);
        let imports = self.checked_imports(string_arg(args, 3))?;
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: imports.as_deref(),
            base_imports: &base,
        };
        let out = self
            .require_library()?
            .papyrus_query_at(query, text, path.as_deref(), position, ctx)
            .map_err(|e| analysis_error("PapyrusAnalysisFailed", e))?;
        Ok(Value::String(out))
    }

    pub(crate) fn rename_symbol(&self, args: &[Value]) -> Result<Value, RpcError> {
        let new_name = string_arg(args, 3).trim();
        if new_name.is_empty() {
            return Err(RpcError::new("InvalidArgument", "A new symbol name is required"));
        }
        let path = self.checked_hint(string_arg(args, 1))?;
        let imports = self.checked_imports(string_arg(args, 4))?;
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: imports.as_deref(),
            base_imports: &base,
        };
        let out = self
            .require_library()?
            .papyrus_rename_json(
                string_arg(args, 0),
                path.as_deref(),
                int_arg(args, 2, 0),
                new_name,
                ctx,
            )
            .map_err(|e| analysis_error("PapyrusRenameFailed", e))?;
        Ok(Value::String(out))
    }

    pub(crate) fn workspace_symbols(&self, args: &[Value]) -> Result<Value, RpcError> {
        let query = string_arg(args, 0).trim();
        if query.is_empty() {
            return Err(RpcError::new("InvalidArgument", "A symbol query is required"));
        }
        let imports = self.checked_imports(string_arg(args, 2))?;
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: imports.as_deref(),
            base_imports: &base,
        };
        let out = self
            .require_library()?
            .papyrus_workspace_symbols(query, int_arg(args, 1, 0), ctx)
            .map_err(|e| analysis_error("PapyrusSymbolsFailed", e))?;
        Ok(Value::String(out))
    }

    pub(crate) fn compile_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = strip_quotes(string_arg(args, 0));
        if source.is_empty() {
            return Err(RpcError::new(
                "PapyrusCompileFailed",
                "Provide 'source' (a .psc file or a folder of scripts).",
            ));
        }
        let source = self.validate_script_path(Path::new(source), "compile Papyrus source")?;
        let start_dir = if source.is_dir() { source.as_path() } else { source.parent().unwrap_or(source.as_path()) };
        self.validate_natural_roots(start_dir, "compile Papyrus source")?;
        let output = non_blank(strip_quotes(string_arg(args, 1)))
            .map(|out| self.validate_script_path(Path::new(out), "write compiled scripts"))
            .transpose()?;
        let out_dir = match &output {
            Some(out) => out.clone(),
            None if source.is_dir() => source.clone(),
            None => source.parent().unwrap_or(source.as_path()).to_path_buf(),
        };
        self.guard_compile_output(&out_dir)?;
        let imports = self.checked_imports(string_arg(args, 2))?;
        let flags = non_blank(strip_quotes(string_arg(args, 3)))
            .map(|flag_file| self.validate_script_path(Path::new(flag_file), "read a Papyrus flags file"))
            .transpose()?;
        let source_text = source.to_string_lossy().into_owned();
        let output_text = output.map(|out| out.to_string_lossy().into_owned());
        let flags_text = flags.map(|flag_file| flag_file.to_string_lossy().into_owned());
        let options = PapyrusCompileOptions {
            output_path: output_text.as_deref(),
            release: bool_arg(args, 6),
            no_debug_info: !args.get(9).and_then(Value::as_bool).unwrap_or(true),
            flag_file: flags_text.as_deref(),
        };
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: imports.as_deref(),
            base_imports: &base,
        };
        let report = self
            .require_library()?
            .papyrus_compile_path(&source_text, options, ctx)
            .map_err(|e| analysis_error("PapyrusCompileFailed", e))?;
        if compile_failed(&report) {
            return Err(RpcError::new("PapyrusCompileFailed", report));
        }
        Ok(Value::String(report))
    }

    pub(crate) fn decompile_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let pex = strip_quotes(string_arg(args, 0));
        let output = strip_quotes(string_arg(args, 1));
        let assembly = bool_arg(args, 2);
        let write = bool_arg(args, 3);
        let decoded = self.decompile_pex_file(&[json!(pex), json!(assembly)])?;
        let text = decoded
            .get("output")
            .and_then(Value::as_str)
            .unwrap_or_default()
            .to_string();
        if !write {
            return Ok(Value::String(text));
        }
        let pex_path = Path::new(pex);
        let folder = if output.is_empty() {
            pex_path.parent().unwrap_or(pex_path).to_path_buf()
        } else {
            PathBuf::from(output)
        };
        let stem = pex_path
            .file_stem()
            .and_then(|s| s.to_str())
            .filter(|s| !s.is_empty())
            .ok_or_else(|| RpcError::new("InvalidArgument", "PEX file name is required"))?;
        let expected_ext = if assembly { "pas" } else { "psc" };
        let target = folder.join(format!("{stem}.{expected_ext}"));
        let target = self.validate_script_path(&target, "write decompiled scripts")?;
        if !has_extension(&target, expected_ext) {
            return Err(RpcError::new(
                "PexDecompileFailed",
                format!("Refusing to write '{}' -- resolved path must end in .{expected_ext}", target.display()),
            ));
        }
        self.guard_script_write(&target, false)?;
        if !fits_script_limit(&text) {
            return Err(RpcError::new(
                "PexDecompileFailed",
                format!("Decompiled script is larger than {MAX_SCRIPT_BYTES} bytes"),
            ));
        }
        write_atomic(&target, text.as_bytes())
            .map_err(|e| RpcError::new("PexDecompileFailed", e.to_string()))?;
        Ok(Value::String(format!("Wrote {}\n\n{text}", target.display())))
    }

    pub(crate) fn lookup_function(&self, args: &[Value]) -> Result<Value, RpcError> {
        let script = string_arg(args, 0).trim();
        let function = string_arg(args, 1).trim();
        if function.is_empty() {
            return Err(RpcError::new("InvalidArgument", "A function name is required"));
        }
        let query = if script.is_empty() {
            function.to_string()
        } else {
            format!("{script}.{function}")
        };
        let matches: Vec<Value> = self
            .symbol_rows(&query)?
            .into_iter()
            .filter(|row| matches!(str_field(row, "kind"), "Function" | "Event"))
            .filter(|row| str_field(row, "name").eq_ignore_ascii_case(function))
            .collect();
        Ok(Value::String(lookup_text::function_text(&query, &matches)))
    }

    pub(crate) fn lookup_script_info(&self, args: &[Value]) -> Result<Value, RpcError> {
        let script = string_arg(args, 0).trim();
        if script.is_empty() {
            return Err(RpcError::new("InvalidArgument", "A script name is required"));
        }
        let rows = self.symbol_rows(script)?;
        let Some(found) = rows
            .into_iter()
            .find(|row| str_field(row, "kind") == "Script" && str_field(row, "name").eq_ignore_ascii_case(script))
        else {
            return Ok(Value::String(lookup_text::script_missing(script)));
        };
        let file = str_field(&found, "file").to_string();
        let summary = if file.is_empty() {
            Vec::new()
        } else {
            let checked = self.validate_script_path(Path::new(&file), "read Papyrus source")?;
            let text = read_script_text(&checked).map_err(|e| RpcError::new("PapyrusSourceReadFailed", e))?;
            self.require_library()?
                .papyrus_source_summary(&text)
                .map_err(|e| analysis_error("PapyrusSummaryFailed", e))?
        };
        Ok(Value::String(lookup_text::script_text(&found, &summary)))
    }

    fn symbol_rows(&self, query: &str) -> Result<Vec<Value>, RpcError> {
        let base = self.base_imports();
        let ctx = PapyrusImports {
            imports: None,
            base_imports: &base,
        };
        let raw = self
            .require_library()?
            .papyrus_workspace_symbols(query, SYMBOL_LOOKUP_LIMIT, ctx)
            .map_err(|e| analysis_error("PapyrusSymbolsFailed", e))?;
        let parsed: Value = serde_json::from_str(&raw)
            .map_err(|e| RpcError::new("PapyrusSymbolsFailed", format!("Unreadable symbol reply: {e}")))?;
        Ok(parsed
            .get("results")
            .and_then(Value::as_array)
            .cloned()
            .unwrap_or_default())
    }

    pub(crate) fn read_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = strip_quotes(string_arg(args, 0));
        if path.is_empty() {
            return Ok(Value::String("ERR:No path.".to_string()));
        }
        let target = self.validate_script_path(Path::new(path), "read Papyrus source")?;
        if !has_extension(&target, "psc") {
            let name = target.file_name().and_then(|n| n.to_str()).unwrap_or(path);
            return Ok(Value::String(format!(
                "ERR:Refusing to read '{name}' -- this reads Papyrus source, so the path must end in .psc."
            )));
        }
        if !target.is_file() {
            return Ok(Value::String(format!("ERR:Not found: {path}")));
        }
        Ok(Value::String(
            read_script_text(&target).unwrap_or_else(|e| format!("ERR:{e}")),
        ))
    }

    pub(crate) fn write_script(&self, args: &[Value]) -> Result<Value, RpcError> {
        let path = strip_quotes(string_arg(args, 0));
        if path.is_empty() {
            return Ok(Value::String("ERR:No path.".to_string()));
        }
        let target = Path::new(path);
        if !path.to_ascii_lowercase().ends_with(".psc") {
            let name = target.file_name().and_then(|n| n.to_str()).unwrap_or(path);
            return Ok(Value::String(format!(
                "ERR:Refusing to write '{name}' -- this saves Papyrus source, so the path must end in .psc."
            )));
        }
        let target = self.validate_script_path(target, "write Papyrus source")?;
        if !has_extension(&target, "psc") {
            let name = target.file_name().and_then(|n| n.to_str()).unwrap_or(path);
            return Ok(Value::String(format!(
                "ERR:Refusing to write '{name}' -- this saves Papyrus source, so the path must end in .psc."
            )));
        }
        self.guard_script_write(&target, bool_arg(args, 2))?;
        let Some(text) = args.get(1).and_then(Value::as_str) else {
            return Err(RpcError::new("InvalidArgument", "Script text is required"));
        };
        if !fits_script_limit(text) {
            return Ok(Value::String(format!("ERR:Script is larger than {MAX_SCRIPT_BYTES} bytes")));
        }
        Ok(Value::String(match write_atomic(&target, text.as_bytes()) {
            Ok(()) => String::new(),
            Err(e) => format!("ERR:{e}"),
        }))
    }

    pub(crate) fn open_folder(&self, args: &[Value]) -> Result<Value, RpcError> {
        let raw = strip_quotes(string_arg(args, 0));
        if raw.is_empty() {
            return Ok(Value::String("No path.".to_string()));
        }
        let mut folder = PathBuf::from(raw);
        if folder.is_file() {
            folder = folder.parent().map(Path::to_path_buf).unwrap_or(folder);
        }
        let previs = PathBuf::from(self.settings.read().expect("settings lock poisoned").previs_output_folder.trim());
        let resolved = normalize_for_comparison(&folder);
        // Only opening reaches the previs folder; the script read and write roots do not.
        let folder = if is_path_writable_under(&resolved, &previs) {
            resolved
        } else {
            self.validate_script_path(&folder, "open a folder")?
        };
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

    pub(crate) fn stage_dropped_file(&self, args: &[Value]) -> Result<Value, RpcError> {
        let name = Path::new(string_arg(args, 0))
            .file_name()
            .and_then(|n| n.to_str())
            .filter(|n| !n.is_empty())
            .unwrap_or("dropped.bin")
            .to_string();
        let bytes = match decode_base64(string_arg(args, 1)) {
            Ok(bytes) => bytes,
            Err(msg) => return Ok(Value::String(format!("ERR:{msg}"))),
        };
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map_or(0, |d| d.as_nanos());
        let root = std::env::temp_dir().join("fo4ide-staged");
        purge_stale_staging(&root, STAGED_MAX_AGE);
        let dir = root.join(format!("{}-{nanos}-{}", std::process::id(), TEMP_SEQ.fetch_add(1, Ordering::Relaxed)));
        let path = dir.join(&name);
        let result = std::fs::create_dir_all(&dir).and_then(|()| std::fs::write(&path, &bytes));
        Ok(Value::String(match result {
            Ok(()) => path.to_string_lossy().into_owned(),
            Err(e) => format!("ERR:{e}"),
        }))
    }
}

fn purge_stale_staging(root: &Path, max_age: Duration) {
    let Ok(entries) = std::fs::read_dir(root) else {
        return;
    };
    for entry in entries.flatten() {
        let stale = entry
            .metadata()
            .and_then(|m| m.modified())
            .ok()
            .and_then(|t| t.elapsed().ok())
            .is_some_and(|age| age >= max_age);
        if stale {
            let _ = std::fs::remove_dir_all(entry.path());
        }
    }
}

fn str_field<'a>(row: &'a Value, key: &str) -> &'a str {
    row.get(key).and_then(Value::as_str).unwrap_or("")
}

fn fits_script_limit(text: &str) -> bool {
    text.len() as u64 <= MAX_SCRIPT_BYTES
}

fn read_script_text(path: &Path) -> Result<String, String> {
    let meta = std::fs::metadata(path).map_err(|e| e.to_string())?;
    if meta.len() > MAX_SCRIPT_BYTES {
        return Err(format!("File is larger than {MAX_SCRIPT_BYTES} bytes"));
    }
    let bytes = std::fs::read(path).map_err(|e| e.to_string())?;
    Ok(String::from_utf8_lossy(&bytes).into_owned())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rpc::RpcTarget;

    #[test]
    fn base64_decodes_padded_and_whitespace_input() {
        assert_eq!(decode_base64("SGVsbG8=").unwrap(), b"Hello");
        assert_eq!(decode_base64("SGVs\nbG8h").unwrap(), b"Hello!");
        assert!(decode_base64("@@@").is_err());
        assert!(decode_base64("A").is_err());
        assert!(decode_base64("QQ==QQ").is_err());
    }

    #[test]
    fn compile_report_failure_detection_reads_the_result_line() {
        assert!(!compile_failed("RESULT: 2 succeeded, 0 failed\n"));
        assert!(compile_failed("RESULT: 1 succeeded, 1 failed\n"));
        assert!(compile_failed("no summary at all"));
    }

    fn target_with_data(data: &Path) -> PapyrusTarget {
        let runtime = crate::runtime::RadicleRuntime::without_library();
        let mut cfg = crate::settings::Settings::default();
        cfg.data_folder = data.to_string_lossy().into_owned();
        PapyrusTarget::new(runtime, std::sync::Arc::new(std::sync::RwLock::new(cfg)))
    }

    #[test]
    fn analysis_methods_validate_args_then_require_radicle() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let inside = dir.path().join("Scripts").join("Foo.psc");
        let inside = inside.to_string_lossy().into_owned();
        let outside = dir.path().parent().unwrap().join("Elsewhere.psc");
        let outside = outside.to_string_lossy().into_owned();

        assert_eq!(target.invoke("Check", &[json!("")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("Check", &[json!(outside)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(target.invoke("Check", &[json!(inside)]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(target.invoke("Rename", &[json!("x"), json!(""), json!(0), json!("")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("WorkspaceSymbols", &[json!("  ")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("LookupFunction", &[json!("")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("LookupScriptInfo", &[json!("")]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("BrowseForFile", &[]).unwrap_err().kind, "FileDialogUnavailable");
        assert_eq!(target.invoke("BrowseForFolder", &[]).unwrap_err().kind, "FileDialogUnavailable");
        let with_dialog = target_with_data(dir.path()).with_dialogs(std::sync::Arc::new(crate::dialogs::ScriptedDialogs {
            folder: Some("C:/Data/Scripts".into()), file: Some("C:/Data/Scripts/Foo.psc".into()),
        }));
        assert_eq!(with_dialog.invoke("BrowseForFile", &[]).unwrap(), json!("C:/Data/Scripts/Foo.psc"));
        assert_eq!(with_dialog.invoke("BrowseForFolder", &[]).unwrap(), json!("C:/Data/Scripts"));
    }

    #[test]
    fn script_write_read_roundtrip_stays_inside_roots() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let file = dir.path().join("Scripts").join("Source").join("Foo.psc");
        let path = file.to_string_lossy().into_owned();

        let wrong_ext = dir.path().join("Foo.txt");
        let refused = target.invoke("WriteScript", &[json!(wrong_ext.to_string_lossy().as_ref()), json!("x")]).unwrap();
        assert!(refused.as_str().unwrap().starts_with("ERR:"));

        let wrote = target.invoke("WriteScript", &[json!(path), json!("Scriptname Foo")]).unwrap();
        assert_eq!(wrote, json!(""));
        assert_eq!(target.invoke("ReadScript", &[json!(path)]).unwrap(), json!("Scriptname Foo"));
        assert_eq!(target.invoke("WriteScript", &[json!(path)]).unwrap_err().kind, "InvalidArgument");
        assert_eq!(target.invoke("ReadScript", &[json!(path)]).unwrap(), json!("Scriptname Foo"));

        let missing = dir.path().join("Missing.psc");
        let reply = target.invoke("ReadScript", &[json!(missing.to_string_lossy().as_ref())]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("ERR:"));

        let outside = dir.path().parent().unwrap().join("Elsewhere.psc");
        let err = target.invoke("WriteScript", &[json!(outside.to_string_lossy().as_ref()), json!("x")]).unwrap_err();
        assert_eq!(err.kind, "PathNotAllowed");
    }

    #[test]
    fn import_folders_flags_and_open_folder_follow_the_root_policy() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let outside = dir.path().parent().unwrap().join("Elsewhere");
        let outside = outside.to_string_lossy().into_owned();
        let inside = dir.path().join("Scripts").to_string_lossy().into_owned();
        let source = dir.path().join("Foo.psc").to_string_lossy().into_owned();
        let outside_script = dir.path().parent().unwrap().join("Elsewhere.psc").to_string_lossy().into_owned();

        let listed = format!("{inside};{outside}");
        assert_eq!(target.invoke("Check", &[json!(source), json!(true), json!(listed)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(target.invoke("WorkspaceSymbols", &[json!("x"), json!(0), json!(outside)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(target.invoke("SymbolAt", &[json!("t"), json!(""), json!(0), json!(outside)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(target.invoke("SymbolAt", &[json!("t"), json!(outside_script)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(target.invoke("Rename", &[json!("t"), json!(""), json!(0), json!("n"), json!(outside)]).unwrap_err().kind, "PathNotAllowed");
        let compile = |imports: &str, flags: &str| {
            target
                .invoke("Compile", &[json!(source), json!(""), json!(imports), json!(flags)])
                .unwrap_err()
                .kind
        };
        assert_eq!(compile(&outside, ""), "PathNotAllowed");
        assert_eq!(compile(&inside, &outside), "PathNotAllowed");
        assert_eq!(compile(&inside, ""), "RadicleUnavailable");
        assert_eq!(target.invoke("OpenFolder", &[json!(outside)]).unwrap_err().kind, "PathNotAllowed");
    }

    #[test]
    fn quoted_import_folders_are_checked_and_forwarded_unquoted() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let first = dir.path().join("A").to_string_lossy().into_owned();
        let second = dir.path().join("B").to_string_lossy().into_owned();
        let listed = target.checked_imports(&format!("\"{first}\";\"{second}\"")).unwrap().unwrap();
        assert_eq!(listed.split(';').count(), 2);
        assert!(!listed.contains('"'));
        let outside = dir.path().parent().unwrap().join("Elsewhere").to_string_lossy().into_owned();
        assert_eq!(target.checked_imports(&format!("\"{first}\";\"{outside}\"")).unwrap_err().kind, "PathNotAllowed");
    }

    #[test]
    fn script_size_limit_matches_the_read_limit() {
        assert!(fits_script_limit(&"a".repeat(MAX_SCRIPT_BYTES as usize)));
        assert!(!fits_script_limit(&"a".repeat(MAX_SCRIPT_BYTES as usize + 1)));
    }

    #[test]
    fn stale_staging_folders_are_purged() {
        let root = tempfile::tempdir().unwrap();
        std::fs::create_dir_all(root.path().join("old-1")).unwrap();
        std::fs::create_dir_all(root.path().join("old-2")).unwrap();
        purge_stale_staging(root.path(), STAGED_MAX_AGE);
        assert_eq!(std::fs::read_dir(root.path()).unwrap().count(), 2);
        purge_stale_staging(root.path(), Duration::ZERO);
        assert_eq!(std::fs::read_dir(root.path()).unwrap().count(), 0);
    }

    #[test]
    fn stage_dropped_file_writes_decoded_bytes() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let reply = target.invoke("StageDroppedFile", &[json!("a/b/Drop.txt"), json!("SGVsbG8=")]).unwrap();
        let staged = PathBuf::from(reply.as_str().unwrap());
        assert_eq!(std::fs::read(&staged).unwrap(), b"Hello");
        assert_eq!(staged.file_name().unwrap(), "Drop.txt");
        std::fs::remove_dir_all(staged.parent().unwrap()).unwrap();
        let bad = target.invoke("StageDroppedFile", &[json!("x"), json!("@@@")]).unwrap();
        assert!(bad.as_str().unwrap().starts_with("ERR:"));
    }

    #[test]
    fn check_and_compile_refuse_unauthorized_source_ancestors() {
        let dir = tempfile::tempdir().unwrap();
        let source_root = dir.path().join("Source");
        let mod_dir = source_root.join("Mod");
        std::fs::create_dir_all(&mod_dir).unwrap();
        let script = mod_dir.join("Foo.psc");
        std::fs::write(&script, "Scriptname Foo").unwrap();
        let script_str = script.to_string_lossy().into_owned();

        let restricted = target_with_data(&mod_dir);
        assert_eq!(restricted.invoke("Check", &[json!(script_str)]).unwrap_err().kind, "PathNotAllowed");
        assert_eq!(restricted.invoke("Compile", &[json!(script_str)]).unwrap_err().kind, "PathNotAllowed");

        let allowed = target_with_data(&source_root);
        assert_eq!(allowed.invoke("Check", &[json!(script_str)]).unwrap_err().kind, "RadicleUnavailable");
        assert_eq!(allowed.invoke("Compile", &[json!(script_str)]).unwrap_err().kind, "RadicleUnavailable");
    }

    #[test]
    fn read_script_rejects_non_psc_files() {
        let dir = tempfile::tempdir().unwrap();
        let target = target_with_data(dir.path());
        let esp = dir.path().join("Important.esp");
        std::fs::write(&esp, "TES4").unwrap();
        let reply = target.invoke("ReadScript", &[json!(esp.to_string_lossy().as_ref())]).unwrap();
        assert!(reply.as_str().unwrap().starts_with("ERR:"));
    }
}
