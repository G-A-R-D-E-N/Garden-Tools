
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

static ENDPOINT_TMP_SEQ: AtomicU64 = AtomicU64::new(1);

use serde::{Deserialize, Serialize};
use thiserror::Error;

pub const ENDPOINT_FILE_NAME: &str = "gui-endpoint.json";

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct GuiEndpoint {
    pub pid: u32,
    pub port: u16,
    pub token: String,
    #[serde(default)]
    pub instance: String,
}

#[derive(Debug, Error)]
pub enum EndpointError {
    #[error("GUI endpoint file not found: {0}")]
    Missing(PathBuf),
    #[error("GUI endpoint file cannot be read: {0}")]
    Io(#[from] std::io::Error),
    #[error("GUI endpoint file is invalid JSON: {0}")]
    Json(#[from] serde_json::Error),
    #[error("GUI endpoint is invalid: {0}")]
    Invalid(String),
}

pub fn gui_endpoint_path(config_dir: &Path) -> PathBuf {
    config_dir.join(ENDPOINT_FILE_NAME)
}

pub fn is_access_token(token: &str) -> bool {
    token.len() == 32 && token.bytes().all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f'))
}

pub fn generate_access_token() -> String {
    use std::collections::hash_map::RandomState;
    use std::hash::{BuildHasher, Hasher};

    let mut bytes = [0u8; 16];
    let now = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let pid = std::process::id();
    for (idx, chunk) in bytes.as_chunks_mut::<8>().0.iter_mut().enumerate() {
        let mut hasher = RandomState::new().build_hasher();
        hasher.write_u128(now);
        hasher.write_u32(pid);
        hasher.write_usize(idx);
        *chunk = hasher.finish().to_le_bytes();
    }
    let mut out = String::with_capacity(32);
    for b in bytes {
        use std::fmt::Write as _;
        let _ = write!(&mut out, "{b:02x}");
    }
    out
}

pub fn constant_time_eq(provided: &str, expected: &str) -> bool {
    let a = provided.as_bytes();
    let b = expected.as_bytes();
    let mut diff: u8 = u8::from(a.len() != b.len());
    let len = a.len().min(b.len());
    for i in 0..len {
        diff |= a[i] ^ b[i];
    }
    diff == 0
}

pub fn validate_endpoint(endpoint: &GuiEndpoint) -> Result<(), EndpointError> {
    if endpoint.pid == 0 {
        return Err(EndpointError::Invalid(
            "GUI endpoint pid must be a positive integer".to_string(),
        ));
    }
    if endpoint.port == 0 {
        return Err(EndpointError::Invalid(
            "GUI endpoint port must be in 1..=65535".to_string(),
        ));
    }
    if !is_access_token(&endpoint.token) {
        return Err(EndpointError::Invalid(
            "GUI endpoint token must be 32 lowercase hex characters".to_string(),
        ));
    }
    Ok(())
}

pub fn read_gui_endpoint(file: &Path) -> Result<GuiEndpoint, EndpointError> {
    if !file.is_file() {
        return Err(EndpointError::Missing(file.to_path_buf()));
    }
    let text = fs::read_to_string(file)?;
    let endpoint: GuiEndpoint = serde_json::from_str(&text)?;
    validate_endpoint(&endpoint)?;
    Ok(endpoint)
}

pub fn write_gui_endpoint(file: &Path, endpoint: &GuiEndpoint) -> Result<(), EndpointError> {
    validate_endpoint(endpoint)?;
    if let Some(parent) = file.parent() {
        fs::create_dir_all(parent)?;
    }
    let seq = ENDPOINT_TMP_SEQ.fetch_add(1, Ordering::Relaxed);
    let temp = PathBuf::from(format!(
        "{}.{}.{}.tmp",
        file.display(),
        std::process::id(),
        seq
    ));
    let body = serde_json::to_string_pretty(endpoint)?;
    let mut opts = OpenOptions::new();
    opts.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        opts.mode(0o600);
    }
    let mut tmp_file = opts.open(&temp)?;
    if let Err(err) = tmp_file
        .write_all(body.as_bytes())
        .and_then(|()| tmp_file.sync_all())
    {
        drop(tmp_file);
        let _ = fs::remove_file(&temp);
        return Err(EndpointError::Io(err));
    }
    drop(tmp_file);
    if let Err(err) = fs::rename(&temp, file) {
        let _ = fs::remove_file(&temp);
        return Err(EndpointError::Io(err));
    }
    Ok(())
}

pub fn remove_gui_endpoint(file: &Path, owner_pid: u32) {
    if let Ok(current) = read_gui_endpoint(file) {
        if current.pid == owner_pid {
            let _ = fs::remove_file(file);
        }
    }
}

pub fn is_pid_alive(pid: u32) -> bool {
    if pid == 0 {
        return false;
    }
    #[cfg(target_os = "windows")]
    {
        const PROCESS_QUERY_LIMITED_INFORMATION: u32 = 0x1000;
        const STILL_ACTIVE: u32 = 259;
        const ERROR_ACCESS_DENIED: u32 = 5;

        #[link(name = "kernel32")]
        extern "system" {
            fn OpenProcess(
                dw_desired_access: u32,
                b_inherit_handle: i32,
                dw_process_id: u32,
            ) -> *mut std::ffi::c_void;
            fn GetExitCodeProcess(
                h_process: *mut std::ffi::c_void,
                lp_exit_code: *mut u32,
            ) -> i32;
            fn CloseHandle(h_object: *mut std::ffi::c_void) -> i32;
            fn GetLastError() -> u32;
        }

        // SAFETY: Win32 handle is checked for null before querying and closed via CloseHandle.
        unsafe {
            let handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid);
            if handle.is_null() {
                return GetLastError() == ERROR_ACCESS_DENIED;
            }
            let mut exit_code: u32 = 0;
            let ok = GetExitCodeProcess(handle, &mut exit_code);
            CloseHandle(handle);
            ok != 0 && exit_code == STILL_ACTIVE
        }
    }
    #[cfg(target_os = "linux")]
    {
        Path::new(&format!("/proc/{pid}")).exists()
    }
    #[cfg(all(unix, not(target_os = "linux")))]
    {
        std::process::Command::new("kill")
            .args(["-0", &pid.to_string()])
            .stdout(std::process::Stdio::null())
            .stderr(std::process::Stdio::null())
            .status()
            .is_ok_and(|s| s.success())
    }
    #[cfg(all(not(target_os = "windows"), not(unix)))]
    {
        false
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use tempfile::tempdir;

    #[test]
    fn generated_token_is_valid_lowercase_hex() {
        let token = generate_access_token();
        assert!(is_access_token(&token));
        assert!(constant_time_eq(&token, &token));
        assert!(!constant_time_eq(&token, "00000000000000000000000000000000"));
    }

    #[test]
    fn endpoint_roundtrip_and_owner_cleanup() {
        let dir = tempdir().unwrap();
        let file = gui_endpoint_path(dir.path());
        let sample = generate_access_token();
        let ep = GuiEndpoint {
            pid: 4242,
            port: 18080,
            token: sample,
            instance: "test".to_string(),
        };
        write_gui_endpoint(&file, &ep).unwrap();
        assert_eq!(read_gui_endpoint(&file).unwrap(), ep);

        remove_gui_endpoint(&file, 9999);
        assert!(file.is_file());

        remove_gui_endpoint(&file, 4242);
        assert!(!file.is_file());
    }

    #[test]
    fn pid_liveness_checks_self_zero_and_max() {
        assert!(is_pid_alive(std::process::id()));
        assert!(!is_pid_alive(0));
        assert!(!is_pid_alive(u32::MAX));
    }
}
