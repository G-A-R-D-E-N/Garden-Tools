use std::fs;
use std::path::{Component, Path, PathBuf};

use serde_json::{json, Value};

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WriteGuardVerdict {
    pub allowed: bool,
    pub overridden: bool,
    pub targets_game_data: bool,
    pub blocking_processes: Vec<String>,
    pub code: String,
    pub message: String,
}

impl WriteGuardVerdict {
    pub fn to_json(&self) -> Value {
        json!({
            "allowed": self.allowed,
            "overridden": self.overridden,
            "targetsGameData": self.targets_game_data,
            "blockingProcesses": self.blocking_processes,
            "code": self.code,
            "message": self.message,
        })
    }
}

fn is_path_sep(b: u8) -> bool {
    matches!(b, b'\\' | b'/')
}

fn is_unc_extended_prefix(bytes: &[u8]) -> bool {
    bytes.len() >= 8
        && is_path_sep(bytes[0])
        && is_path_sep(bytes[1])
        && bytes[2] == b'?'
        && is_path_sep(bytes[3])
        && bytes[4..7].eq_ignore_ascii_case(b"unc")
        && is_path_sep(bytes[7])
}

fn is_device_extended_prefix(bytes: &[u8]) -> bool {
    bytes.len() >= 4
        && is_path_sep(bytes[0])
        && is_path_sep(bytes[1])
        && matches!(bytes[2], b'?' | b'.')
        && is_path_sep(bytes[3])
}

pub fn strip_extended_path_prefix(raw: &str) -> String {
    let bytes = raw.as_bytes();
    if is_unc_extended_prefix(bytes) {
        return format!(r"\\{}", &raw[8..]);
    }
    if is_device_extended_prefix(bytes) {
        return raw[4..].to_string();
    }
    raw.to_string()
}

fn lexically_clean(path: &Path) -> PathBuf {
    let mut out = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                if !out.pop() {
                    out.push(comp.as_os_str());
                }
            }
            other => out.push(other.as_os_str()),
        }
    }
    out
}

fn resolve_filesystem_order(path: &Path) -> PathBuf {
    // Invariant: Windows collapses `..` before it follows a link, so the check must too.
    #[cfg(windows)]
    let path = &lexically_clean(path);
    if let Ok(canon) = fs::canonicalize(path) {
        return canon;
    }

    let mut resolved = PathBuf::new();
    for comp in path.components() {
        match comp {
            Component::CurDir => {}
            Component::ParentDir => {
                if !resolved.pop() && !resolved.has_root() {
                    resolved.push(comp.as_os_str());
                }
            }
            other => {
                // Invariant: try every step, so `missing/..` cannot leave a later link unfollowed.
                resolved.push(other.as_os_str());
                if let Ok(canon) = fs::canonicalize(&resolved) {
                    resolved = canon;
                }
            }
        }
    }
    resolved
}

pub fn normalize_for_comparison(path: &Path) -> PathBuf {
    if path.as_os_str().is_empty() {
        return PathBuf::new();
    }
    let stripped = PathBuf::from(strip_extended_path_prefix(&path.to_string_lossy()));
    let abs = if stripped.is_absolute() {
        stripped
    } else if let Ok(cwd) = std::env::current_dir() {
        cwd.join(stripped)
    } else {
        stripped
    };
    let resolved = resolve_filesystem_order(&abs);
    let final_str = strip_extended_path_prefix(&resolved.to_string_lossy());
    lexically_clean(Path::new(&final_str))
}

fn component_key(comp: Component<'_>) -> String {
    let text = comp.as_os_str().to_string_lossy();
    #[cfg(windows)]
    {
        text.to_ascii_lowercase()
    }
    #[cfg(not(windows))]
    {
        text.into_owned()
    }
}

pub fn is_path_inside_directory(target_path: &Path, directory: &Path) -> bool {
    if target_path.as_os_str().is_empty() || directory.as_os_str().is_empty() {
        return false;
    }
    let norm_target = normalize_for_comparison(target_path);
    let norm_dir = normalize_for_comparison(directory);

    let dir_parts: Vec<String> = norm_dir
        .components()
        .filter(|c| !matches!(c, Component::CurDir))
        .map(component_key)
        .collect();
    if dir_parts.is_empty() {
        return false;
    }
    let target_parts: Vec<String> = norm_target
        .components()
        .filter(|c| !matches!(c, Component::CurDir))
        .map(component_key)
        .collect();

    target_parts.len() >= dir_parts.len() && target_parts[..dir_parts.len()] == dir_parts[..]
}

pub fn is_dangling_link(path: &Path) -> bool {
    path.ancestors().any(|step| {
        fs::symlink_metadata(step).is_ok_and(|m| m.file_type().is_symlink()) && fs::metadata(step).is_err()
    })
}

// Invariant: allow-lists use this; refusal rules keep `is_path_inside_directory`.
pub fn is_path_writable_under(target: &Path, root: &Path) -> bool {
    !is_dangling_link(target) && !is_dangling_link(&normalize_for_comparison(target)) && is_path_inside_directory(target, root)
}

pub fn discover_game_root_executables(game_data_dir: &Path) -> Vec<String> {
    let resolved_data = normalize_for_comparison(game_data_dir);
    let Some(game_root) = resolved_data.parent() else {
        return Vec::new();
    };
    let Ok(entries) = fs::read_dir(game_root) else {
        return Vec::new();
    };
    let mut names = Vec::new();
    for entry in entries.flatten() {
        let path = entry.path();
        if !path.is_file() {
            continue;
        }
        let is_exe = path
            .extension()
            .and_then(|ext| ext.to_str())
            .is_some_and(|ext| ext.eq_ignore_ascii_case("exe"));
        if !is_exe {
            continue;
        }
        if let Some(name) = path.file_name().and_then(|n| n.to_str()) {
            names.push(name.to_string());
        }
    }
    names.sort_by_key(|a| a.to_ascii_lowercase());
    names.dedup_by(|a, b| a.eq_ignore_ascii_case(b));
    names
}

pub fn filter_protected_processes(raw: &[String], protected_exes: &[String]) -> Vec<String> {
    let mut matched = Vec::new();
    for entry in raw {
        if let Some(canonical) = protected_exes
            .iter()
            .find(|exe| exe.eq_ignore_ascii_case(entry))
        {
            if !matched
                .iter()
                .any(|existing: &String| existing.eq_ignore_ascii_case(canonical))
            {
                matched.push(canonical.clone());
            }
        }
    }
    matched.sort();
    matched
}

#[cfg(windows)]
pub fn detect_running_processes() -> Result<Vec<String>, String> {
    use std::ffi::c_void;
    const TH32CS_SNAPPROCESS: u32 = 0x0000_0002;
    const INVALID_HANDLE_VALUE: *mut c_void = -1isize as *mut c_void;

    #[repr(C)]
    struct ProcessEntry32W {
        dw_size: u32,
        cnt_usage: u32,
        th32_process_id: u32,
        th32_default_heap_id: usize,
        th32_module_id: u32,
        cnt_threads: u32,
        th32_parent_process_id: u32,
        pc_pri_class_base: i32,
        dw_flags: u32,
        sz_exe_file: [u16; 260],
    }

    extern "system" {
        fn CreateToolhelp32Snapshot(flags: u32, pid: u32) -> *mut c_void;
        fn Process32FirstW(snapshot: *mut c_void, entry: *mut ProcessEntry32W) -> i32;
        fn Process32NextW(snapshot: *mut c_void, entry: *mut ProcessEntry32W) -> i32;
        fn CloseHandle(handle: *mut c_void) -> i32;
    }

    let snapshot = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
    if snapshot.is_null() || snapshot == INVALID_HANDLE_VALUE {
        return Err("CreateToolhelp32Snapshot failed".to_string());
    }

    let mut found = Vec::new();
    let mut entry = ProcessEntry32W {
        dw_size: std::mem::size_of::<ProcessEntry32W>() as u32,
        cnt_usage: 0,
        th32_process_id: 0,
        th32_default_heap_id: 0,
        th32_module_id: 0,
        cnt_threads: 0,
        th32_parent_process_id: 0,
        pc_pri_class_base: 0,
        dw_flags: 0,
        sz_exe_file: [0u16; 260],
    };

    if unsafe { Process32FirstW(snapshot, &mut entry) } == 0 {
        unsafe { CloseHandle(snapshot) };
        return Err("Process32FirstW failed".to_string());
    }
    loop {
        let len = entry
            .sz_exe_file
            .iter()
            .position(|&c| c == 0)
            .unwrap_or(entry.sz_exe_file.len());
        let name = String::from_utf16_lossy(&entry.sz_exe_file[..len]);
        if !name.is_empty() {
            found.push(name);
        }
        if unsafe { Process32NextW(snapshot, &mut entry) } == 0 {
            break;
        }
    }
    unsafe { CloseHandle(snapshot) };
    Ok(found)
}

#[cfg(target_os = "linux")]
pub fn detect_running_processes() -> Result<Vec<String>, String> {
    let mut found = Vec::new();
    let entries = fs::read_dir("/proc").map_err(|e| format!("Could not read /proc: {e}"))?;
    for entry in entries.flatten() {
        let name = entry.file_name().to_string_lossy().into_owned();
        if name.is_empty() || !name.bytes().all(|b| b.is_ascii_digit()) {
            continue;
        }
        if let Ok(exe_path) = fs::read_link(entry.path().join("exe")) {
            if let Some(base) = exe_path.file_name().and_then(|n| n.to_str()) {
                let clean = base.strip_suffix(" (deleted)").unwrap_or(base);
                if !clean.is_empty() {
                    found.push(clean.to_string());
                    continue;
                }
            }
        }
        if let Ok(comm) = fs::read_to_string(entry.path().join("comm")) {
            let trimmed = comm.trim_end_matches(&['\r', '\n'][..]);
            if !trimmed.is_empty() {
                found.push(trimmed.to_string());
            }
        }
    }
    Ok(found)
}

#[cfg(not(any(windows, target_os = "linux")))]
pub fn detect_running_processes() -> Result<Vec<String>, String> {
    Err("Process scanning is not supported on this platform".to_string())
}

pub fn evaluate_game_data_write_guard(
    target_path: &Path,
    game_data_dir: &Path,
    allow_override: bool,
    running_processes: Result<&[String], &str>,
) -> WriteGuardVerdict {
    let targets_game_data = is_path_inside_directory(target_path, game_data_dir);
    if !targets_game_data {
        return WriteGuardVerdict {
            allowed: true,
            overridden: false,
            targets_game_data: false,
            blocking_processes: Vec::new(),
            code: String::new(),
            message: String::new(),
        };
    }

    let target_display = target_path.to_string_lossy();
    let running = match running_processes {
        Ok(list) => list,
        Err(scan_err) => {
            return WriteGuardVerdict {
                allowed: allow_override,
                overridden: allow_override,
                targets_game_data: true,
                blocking_processes: Vec::new(),
                code: if allow_override {
                    "ProcessScanFailedOverridden".to_string()
                } else {
                    "ProcessScanFailed".to_string()
                },
                message: format!(
                    "Could not verify running game/editor processes ({scan_err}) before writing into game Data/ ({target_display})."
                ),
            };
        }
    };

    let protected_exes = discover_game_root_executables(game_data_dir);
    let blocking_processes = filter_protected_processes(running, &protected_exes);
    if blocking_processes.is_empty() {
        return WriteGuardVerdict {
            allowed: true,
            overridden: false,
            targets_game_data: true,
            blocking_processes,
            code: String::new(),
            message: String::new(),
        };
    }

    let names = blocking_processes.join(", ");
    if allow_override {
        return WriteGuardVerdict {
            allowed: true,
            overridden: true,
            targets_game_data: true,
            blocking_processes,
            code: "GameOrCkRunningOverridden".to_string(),
            message: format!(
                "Override enabled: writing to game Data/ while {names} is running ({target_display})."
            ),
        };
    }

    WriteGuardVerdict {
        allowed: false,
        overridden: false,
        targets_game_data: true,
        blocking_processes,
        code: "GameOrCkRunning".to_string(),
        message: format!(
            "Refusing to write into game Data/ while {names} is running ({target_display}). Close the game/editor or pass allowOverride=true to proceed."
        ),
    }
}

#[cfg(test)]
pub(crate) fn link_dir(target: &Path, link: &Path) {
    #[cfg(unix)]
    std::os::unix::fs::symlink(target, link).unwrap();
    #[cfg(windows)]
    assert!(std::process::Command::new("cmd")
        .args(["/C", "mklink", "/J"])
        .arg(link)
        .arg(target)
        .status()
        .unwrap()
        .success());
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[cfg(windows)]
    #[test]
    fn dot_dot_after_a_junction_is_collapsed_as_windows_does() {
        let root = tempdir().unwrap();
        let data = root.path().join("Data");
        let other = root.path().join("Other").join("sub");
        fs::create_dir_all(&data).unwrap();
        fs::create_dir_all(&other).unwrap();
        link_dir(&other, &data.join("link"));
        let target = data.join("link").join("..").join("new.esp");
        assert!(is_path_inside_directory(&target, &data));
        assert!(!is_path_inside_directory(&target, &other));
    }

    #[cfg(unix)]
    #[test]
    fn a_link_reached_back_through_a_missing_folder_is_followed() {
        let root = tempdir().unwrap();
        let data = root.path().join("Data");
        let other = root.path().join("Other");
        fs::create_dir_all(&data).unwrap();
        fs::create_dir_all(&other).unwrap();
        link_dir(&other, &data.join("link"));
        let target = data.join("missing").join("..").join("link").join("new.esp");
        assert!(!is_path_inside_directory(&target, &data));
        assert!(is_path_inside_directory(&target, &other));
    }

    #[test]
    fn a_link_to_a_missing_target_is_refused_anywhere_on_the_path() {
        let root = tempdir().unwrap();
        let out = root.path().join("out");
        let gone = root.path().join("gone");
        fs::create_dir_all(&out).unwrap();
        fs::create_dir_all(&gone).unwrap();
        link_dir(&gone, &out.join("link"));
        fs::remove_dir(&gone).unwrap();
        assert!(!is_path_writable_under(&out.join("link").join("a.txt"), &out));
        assert!(!is_path_writable_under(&out.join("missing").join("..").join("link").join("a.txt"), &out));
        assert!(is_path_writable_under(&out.join("new").join("a.txt"), &out));
    }

    #[test]
    fn strip_extended_path_prefix_handles_utf8_safely() {
        assert_eq!(strip_extended_path_prefix("/tmp/abé/Data"), "/tmp/abé/Data");
        assert_eq!(
            strip_extended_path_prefix(r"\\?\C:\Game\Data"),
            r"C:\Game\Data"
        );
        assert_eq!(
            strip_extended_path_prefix(r"\\?\UNC\server\share"),
            r"\\server\share"
        );
    }

    #[test]
    fn path_inside_directory_handles_traversal_and_verbatim_prefixes() {
        let root = tempdir().unwrap();
        let data = root.path().join("GameRoot").join("Data");
        let sibling = root.path().join("Other");
        fs::create_dir_all(&data).unwrap();
        fs::create_dir_all(&sibling).unwrap();

        let direct = data.join("Test.esp");
        assert!(is_path_inside_directory(&direct, &data));

        let traversal = sibling.join("..").join("GameRoot").join("Data").join("Test.esp");
        assert!(is_path_inside_directory(&traversal, &data));

        let verbatim = PathBuf::from(format!(r"\\?\{}", direct.display()));
        assert!(is_path_inside_directory(&verbatim, &data));

        let slash_verbatim = PathBuf::from(format!("//?/{}", direct.display()));
        assert!(is_path_inside_directory(&slash_verbatim, &data));

        let outside = sibling.join("Safe.esp");
        assert!(!is_path_inside_directory(&outside, &data));
    }

    #[cfg(windows)]
    #[test]
    fn path_inside_directory_is_case_insensitive_on_windows() {
        let root = tempdir().unwrap();
        let data = root.path().join("GameRoot").join("Data");
        fs::create_dir_all(&data).unwrap();
        let upper = PathBuf::from(data.to_string_lossy().to_uppercase()).join("MOD.ESP");
        assert!(is_path_inside_directory(&upper, &data));
    }

    #[test]
    fn evaluate_matches_native_process_guard_semantics() {
        let root = tempdir().unwrap();
        let game_root = root.path().join("GameRoot");
        let data = game_root.join("Data");
        fs::create_dir_all(&data).unwrap();
        fs::write(game_root.join("Game.exe"), b"").unwrap();
        fs::write(game_root.join("Editor.exe"), b"").unwrap();
        let target = data.join("MyMod.esp");

        let idle = evaluate_game_data_write_guard(&target, &data, false, Ok(&[]));
        assert!(idle.allowed);
        assert!(idle.targets_game_data);
        assert!(idle.code.is_empty());

        let scan_failed = evaluate_game_data_write_guard(&target, &data, false, Err("scan err"));
        assert!(!scan_failed.allowed);
        assert_eq!(scan_failed.code, "ProcessScanFailed");

        let running = vec!["game.exe".to_string(), "notepad.exe".to_string()];
        let blocked = evaluate_game_data_write_guard(&target, &data, false, Ok(&running));
        assert!(!blocked.allowed);
        assert!(!blocked.overridden);
        assert_eq!(blocked.code, "GameOrCkRunning");
        assert_eq!(blocked.blocking_processes, vec!["Game.exe"]);

        let overridden = evaluate_game_data_write_guard(&target, &data, true, Ok(&running));
        assert!(overridden.allowed);
        assert!(overridden.overridden);
        assert_eq!(overridden.code, "GameOrCkRunningOverridden");

        let nested_data = data.join("child").join("..");
        let nested_blocked =
            evaluate_game_data_write_guard(&target, &nested_data, false, Ok(&running));
        assert!(!nested_blocked.allowed);
        assert_eq!(nested_blocked.blocking_processes, vec!["Game.exe"]);
    }
}
