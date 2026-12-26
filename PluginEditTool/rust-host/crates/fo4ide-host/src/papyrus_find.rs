use std::collections::HashSet;
use std::fs;
use std::path::{Path, PathBuf};
use std::sync::atomic::Ordering;

use serde_json::{json, Value};

use crate::papyrus_target::PapyrusTarget;
use crate::rpc::{string_arg, RpcError};

const DEFAULT_FIND_LIMIT: usize = 200;
const MAX_FIND_LIMIT: usize = 2000;
const MAX_SCAN_FILE_BYTES: u64 = 4 * 1024 * 1024;
const MAX_SCAN_FILES: usize = 20_000;

struct FindScan<'a> {
    target: &'a PapyrusTarget,
    search_id: u64,
    needle: String,
    limit: usize,
    hits: Vec<Value>,
    seen_files: HashSet<String>,
    files_scanned: usize,
    skipped_oversized: usize,
    skipped_unreadable: usize,
    truncated: bool,
    cancelled: bool,
}

impl<'a> FindScan<'a> {
    fn new(target: &'a PapyrusTarget, search_id: u64, needle: String, limit: usize) -> Self {
        Self {
            target,
            search_id,
            needle,
            limit,
            hits: Vec::new(),
            seen_files: HashSet::new(),
            files_scanned: 0,
            skipped_oversized: 0,
            skipped_unreadable: 0,
            truncated: false,
            cancelled: false,
        }
    }

    fn stop(&mut self) -> bool {
        if self.cancelled {
            return true;
        }
        if self.target.is_find_cancelled(self.search_id) {
            self.cancelled = true;
            return true;
        }
        if self.files_scanned >= MAX_SCAN_FILES || self.hits.len() >= self.limit {
            self.truncated = true;
            return true;
        }
        false
    }

    fn process_file(&mut self, file: &Path) {
        let key = file.to_string_lossy().to_ascii_lowercase();
        if !self.seen_files.insert(key) {
            return;
        }
        match fs::metadata(file) {
            Ok(meta) if meta.len() > MAX_SCAN_FILE_BYTES => {
                self.skipped_oversized += 1;
                return;
            }
            Ok(_) => {}
            Err(_) => {
                self.skipped_unreadable += 1;
                return;
            }
        }
        self.files_scanned += 1;
        let Ok(text) = fs::read_to_string(file) else {
            self.skipped_unreadable += 1;
            return;
        };
        scan_file_lines(
            file,
            &text,
            &self.needle,
            self.limit,
            &mut self.hits,
            &mut self.truncated,
        );
        if self.hits.len() >= self.limit {
            self.truncated = true;
        }
    }

    fn scan_files(&mut self, script_files: Vec<PathBuf>) {
        for file in script_files {
            if self.stop() {
                break;
            }
            self.process_file(&file);
        }
    }

    fn scan_root(&mut self, root: PathBuf) {
        let mut stack = vec![root];
        while let Some(dir) = stack.pop() {
            if self.stop() {
                break;
            }
            let mut child_dirs = Vec::new();
            let mut script_files = Vec::new();
            if collect_psc_entries(
                &dir,
                &mut child_dirs,
                &mut script_files,
                &mut self.skipped_unreadable,
            )
            .is_err()
            {
                self.skipped_unreadable += 1;
                continue;
            }
            child_dirs.sort();
            script_files.sort();
            for sub in child_dirs.into_iter().rev() {
                stack.push(sub);
            }
            self.scan_files(script_files);
        }
    }
}

fn is_psc_file(path: &Path) -> bool {
    path.extension()
        .and_then(|e| e.to_str())
        .is_some_and(|e| e.eq_ignore_ascii_case("psc"))
}

fn collect_psc_entries(
    dir: &Path,
    child_dirs: &mut Vec<PathBuf>,
    script_files: &mut Vec<PathBuf>,
    skipped: &mut usize,
) -> Result<(), ()> {
    let entries = fs::read_dir(dir).map_err(|_| ())?;
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(file_type) = entry.file_type() else {
            *skipped += 1;
            continue;
        };
        if file_type.is_dir() {
            child_dirs.push(path);
        } else if file_type.is_file() && is_psc_file(&path) {
            script_files.push(path);
        }
    }
    Ok(())
}

impl PapyrusTarget {
    pub(crate) fn cancel_find_text(&self, args: &[Value]) -> Result<Value, RpcError> {
        let search_id = args.first().and_then(Value::as_u64).unwrap_or(0);
        let active = self
            .active_search_id
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        if search_id == 0 || *active == search_id {
            self.cancel_find.store(true, Ordering::SeqCst);
        }
        Ok(Value::String(json!({ "ok": true, "searchId": search_id }).to_string()))
    }

    pub(crate) fn find_text(&self, args: &[Value]) -> Result<Value, RpcError> {
        let query = string_arg(args, 0);
        if query.trim().is_empty() {
            return Ok(Value::String(
                json!({ "Hits": [], "Truncated": false, "Cancelled": false, "filesScanned": 0 })
                    .to_string(),
            ));
        }
        let search_id = args.get(1).and_then(Value::as_u64).unwrap_or(0);
        let limit = args
            .get(2)
            .and_then(Value::as_u64)
            .map(|n| n as usize)
            .unwrap_or(DEFAULT_FIND_LIMIT)
            .clamp(1, MAX_FIND_LIMIT);
        let explicit_imports = self.checked_imports(string_arg(args, 3))?;

        {
            let mut active = self
                .active_search_id
                .lock()
                .unwrap_or_else(|poisoned| poisoned.into_inner());
            *active = search_id;
            self.cancel_find.store(false, Ordering::SeqCst);
        }

        let roots = self.find_text_roots(explicit_imports.as_deref());
        let mut scan = FindScan::new(self, search_id, query.to_ascii_lowercase(), limit);
        for root in roots {
            if scan.stop() {
                break;
            }
            scan.scan_root(root);
        }

        Ok(Value::String(
            json!({
                "searchId": search_id,
                "Hits": scan.hits,
                "filesScanned": scan.files_scanned,
                "skippedOversized": scan.skipped_oversized,
                "skippedUnreadable": scan.skipped_unreadable,
                "Truncated": scan.truncated,
                "Cancelled": scan.cancelled,
            })
            .to_string(),
        ))
    }

    fn is_find_cancelled(&self, search_id: u64) -> bool {
        if self.cancel_find.load(Ordering::SeqCst) {
            return true;
        }
        let active = self
            .active_search_id
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        search_id != 0 && *active != search_id
    }

    fn find_text_roots(&self, explicit_imports: Option<&str>) -> Vec<PathBuf> {
        let mut out = Vec::new();
        if let Some(imports) = explicit_imports {
            for part in imports.split(';').map(str::trim).filter(|s| !s.is_empty()) {
                out.push(PathBuf::from(part));
            }
            return out;
        }
        let roots = self.allowed_pex_roots();
        for root in roots {
            let scripts_src = root.join("Scripts").join("Source");
            if scripts_src.is_dir() {
                out.push(scripts_src);
            } else if root.join("Scripts").is_dir() {
                out.push(root.join("Scripts"));
            } else if root.is_dir() {
                out.push(root);
            }
        }
        out
    }
}

fn scan_file_lines(
    file: &Path,
    text: &str,
    needle_lower: &str,
    limit: usize,
    hits: &mut Vec<Value>,
    truncated: &mut bool,
) {
    let file_str = file.to_string_lossy();
    for (idx, line) in text.lines().enumerate() {
        let lower = line.to_ascii_lowercase();
        if let Some(col) = lower.find(needle_lower) {
            if hits.len() >= limit {
                *truncated = true;
                return;
            }
            let preview = if line.len() > 240 {
                let mut end = 240;
                while !line.is_char_boundary(end) {
                    end -= 1;
                }
                &line[..end]
            } else {
                line
            };
            hits.push(json!({
                "Path": file_str,
                "Script": file.file_stem().map(|s| s.to_string_lossy()),
                "Line": idx + 1,
                "Column": col + 1,
                "Text": preview,
            }));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::runtime::RadicleRuntime;
    use crate::settings::Settings;
    use std::sync::{Arc, RwLock};

    #[test]
    fn find_text_searches_psc_files_respects_limit_and_cancel() {
        let dir = tempfile::tempdir().unwrap();
        let src = dir.path().join("Scripts").join("Source");
        fs::create_dir_all(&src).unwrap();
        fs::write(
            src.join("Alpha.psc"),
            "Scriptname Alpha extends Quest\nFunction Run()\n    Debug.Trace(\"HelloWorld\")\nEndFunction\n",
        )
        .unwrap();
        fs::write(
            src.join("Beta.psc"),
            "Scriptname Beta\n; helloworld comment\n",
        )
        .unwrap();
        fs::write(src.join("Ignore.txt"), "helloworld").unwrap();

        let settings = Settings {
            data_folder: dir.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let target = PapyrusTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));

        let raw = target
            .find_text(&[json!("HelloWorld"), json!(42), json!(10)])
            .unwrap();
        let parsed: Value = serde_json::from_str(raw.as_str().unwrap()).unwrap();
        assert_eq!(parsed["Cancelled"], false);
        assert_eq!(parsed["Truncated"], false);
        assert_eq!(parsed["Hits"].as_array().unwrap().len(), 2);
        let mut scripts: Vec<&str> = parsed["Hits"]
            .as_array()
            .unwrap()
            .iter()
            .map(|hit| hit["Script"].as_str().unwrap())
            .collect();
        scripts.sort_unstable();
        assert_eq!(scripts, ["Alpha", "Beta"]);

        let limited = target
            .find_text(&[json!("helloworld"), json!(43), json!(1)])
            .unwrap();
        let lim_json: Value = serde_json::from_str(limited.as_str().unwrap()).unwrap();
        assert_eq!(lim_json["Hits"].as_array().unwrap().len(), 1);
        assert_eq!(lim_json["Truncated"], true);

        let cancelled_res = target.cancel_find_text(&[json!(43)]).unwrap();
        let cancel_json: Value = serde_json::from_str(cancelled_res.as_str().unwrap()).unwrap();
        assert_eq!(cancel_json["ok"], true);
    }

    #[test]
    fn find_text_rejects_explicit_imports_outside_allowed_roots() {
        let allowed = tempfile::tempdir().unwrap();
        let outside = tempfile::tempdir().unwrap();
        let settings = Settings {
            data_folder: allowed.path().to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let target = PapyrusTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(settings)),
        );
        let err = target
            .find_text(&[
                json!("x"),
                json!(1),
                json!(10),
                json!(outside.path().to_string_lossy()),
            ])
            .unwrap_err();
        assert_eq!(err.kind, "PathNotAllowed");
    }
}
