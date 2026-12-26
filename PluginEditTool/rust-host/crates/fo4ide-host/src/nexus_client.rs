//! HTTP transport, bounded response reader, TTL cache, and payload normalizers
//! for Nexus Mods public API lookups.

use std::collections::HashMap;
use std::future::Future;
use std::sync::Mutex;
use std::time::{Duration, Instant};

use serde_json::{json, Value};

use crate::rpc::RpcError;

pub const NEXUS_REST_BASE: &str = "https://api.nexusmods.com/v1";
pub const NEXUS_GRAPHQL_URL: &str = "https://api.nexusmods.com/v2/graphql";
pub const REQUEST_TIMEOUT: Duration = Duration::from_secs(12);
pub const MAX_RESPONSE_BYTES: usize = 2 * 1024 * 1024;
pub const CACHE_TTL: Duration = Duration::from_secs(300);
pub const MAX_CACHE_ENTRIES: usize = 128;

pub trait NexusHttpTransport: Send + Sync {
    fn get(&self, url: &str, api_key: Option<&str>) -> Result<String, RpcError>;
    fn post_json(&self, url: &str, body: &Value, api_key: Option<&str>) -> Result<String, RpcError>;
}

pub struct ReqwestNexusTransport {
    timeout: Duration,
    max_bytes: usize,
}

impl Default for ReqwestNexusTransport {
    fn default() -> Self {
        Self {
            timeout: REQUEST_TIMEOUT,
            max_bytes: MAX_RESPONSE_BYTES,
        }
    }
}

pub(crate) fn run_async_io<F, T>(future: F) -> Result<T, RpcError>
where
    F: Future<Output = Result<T, RpcError>> + Send + 'static,
    T: Send + 'static,
{
    std::thread::spawn(move || {
        let rt = tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
            .map_err(|e| RpcError::new("NexusRuntimeError", format!("Async runtime init failed: {e}")))?;
        rt.block_on(future)
    })
    .join()
    .map_err(|_| RpcError::new("NexusRuntimeError", "Nexus HTTP worker thread panicked"))?
}

fn map_status_error(status: reqwest::StatusCode, body: &str) -> RpcError {
    let snippet = body.trim().chars().take(200).collect::<String>();
    let detail = if snippet.is_empty() {
        format!("HTTP {}", status.as_u16())
    } else {
        format!("HTTP {}: {snippet}", status.as_u16())
    };
    match status.as_u16() {
        401 | 403 => RpcError::new("NexusAuthError", format!("Nexus API authentication failed ({detail})")),
        404 => RpcError::new("NexusNotFound", format!("Nexus resource not found ({detail})")),
        429 => RpcError::new("NexusRateLimited", format!("Nexus API rate limit exceeded ({detail})")),
        _ => RpcError::new("NexusHttpError", format!("Nexus API request failed ({detail})")),
    }
}

async fn read_bounded_response(
    mut response: reqwest::Response,
    max_bytes: usize,
) -> Result<String, RpcError> {
    let status = response.status();
    if let Some(len) = response.content_length() {
        if len as usize > max_bytes {
            return Err(RpcError::new(
                "NexusResponseTooLarge",
                format!("Nexus response ({len} bytes) exceeds {max_bytes}-byte cap"),
            ));
        }
    }
    let mut buf = Vec::new();
    while let Some(chunk) = response
        .chunk()
        .await
        .map_err(|e| RpcError::new("NexusNetworkError", format!("Failed reading Nexus response: {e}")))?
    {
        if buf.len().saturating_add(chunk.len()) > max_bytes {
            return Err(RpcError::new(
                "NexusResponseTooLarge",
                format!("Nexus response exceeded {max_bytes}-byte cap"),
            ));
        }
        buf.extend_from_slice(&chunk);
    }
    let text = String::from_utf8(buf)
        .map_err(|e| RpcError::new("NexusParseError", format!("Nexus response is not valid UTF-8: {e}")))?;
    if !status.is_success() {
        return Err(map_status_error(status, &text));
    }
    Ok(text)
}

fn build_client(timeout: Duration) -> Result<reqwest::Client, RpcError> {
    reqwest::Client::builder()
        .timeout(timeout)
        .user_agent("FO4IDE/0.1 (GardenTools)")
        .build()
        .map_err(|e| RpcError::new("NexusClientError", format!("Failed to build HTTP client: {e}")))
}

impl NexusHttpTransport for ReqwestNexusTransport {
    fn get(&self, url: &str, api_key: Option<&str>) -> Result<String, RpcError> {
        let url = url.to_string();
        let api_key = api_key.map(str::to_string);
        let timeout = self.timeout;
        let max_bytes = self.max_bytes;
        run_async_io(async move {
            let client = build_client(timeout)?;
            let mut req = client.get(&url).header("accept", "application/json");
            if let Some(key) = api_key.as_deref().filter(|k| !k.trim().is_empty()) {
                req = req.header("apikey", key.trim());
            }
            let resp = req
                .send()
                .await
                .map_err(|e| RpcError::new("NexusNetworkError", format!("Nexus GET failed: {e}")))?;
            read_bounded_response(resp, max_bytes).await
        })
    }

    fn post_json(&self, url: &str, body: &Value, api_key: Option<&str>) -> Result<String, RpcError> {
        let url = url.to_string();
        let body = body.clone();
        let api_key = api_key.map(str::to_string);
        let timeout = self.timeout;
        let max_bytes = self.max_bytes;
        run_async_io(async move {
            let client = build_client(timeout)?;
            let mut req = client
                .post(&url)
                .header("accept", "application/json")
                .json(&body);
            if let Some(key) = api_key.as_deref().filter(|k| !k.trim().is_empty()) {
                req = req.header("apikey", key.trim());
            }
            let resp = req
                .send()
                .await
                .map_err(|e| RpcError::new("NexusNetworkError", format!("Nexus POST failed: {e}")))?;
            read_bounded_response(resp, max_bytes).await
        })
    }
}

struct CacheEntry {
    value: Value,
    inserted_at: Instant,
}

pub struct TtlCache {
    ttl: Duration,
    max_entries: usize,
    entries: Mutex<HashMap<String, CacheEntry>>,
}

impl TtlCache {
    pub fn new(ttl: Duration, max_entries: usize) -> Self {
        Self {
            ttl,
            max_entries: max_entries.max(1),
            entries: Mutex::new(HashMap::new()),
        }
    }

    pub fn get(&self, key: &str) -> Option<Value> {
        let mut guard = self.entries.lock().expect("nexus cache lock poisoned");
        let expired = guard
            .get(key)
            .is_some_and(|entry| entry.inserted_at.elapsed() >= self.ttl);
        if expired {
            guard.remove(key);
            return None;
        }
        guard.get(key).map(|entry| entry.value.clone())
    }

    pub fn insert(&self, key: String, value: Value) {
        let mut guard = self.entries.lock().expect("nexus cache lock poisoned");
        let ttl = self.ttl;
        guard.retain(|_, entry| entry.inserted_at.elapsed() < ttl);
        if guard.len() >= self.max_entries {
            if let Some(oldest_key) = guard
                .iter()
                .min_by_key(|(_, entry)| entry.inserted_at)
                .map(|(k, _)| k.clone())
            {
                guard.remove(&oldest_key);
            }
        }
        guard.insert(
            key,
            CacheEntry {
                value,
                inserted_at: Instant::now(),
            },
        );
    }

    pub fn clear(&self) -> usize {
        let mut guard = self.entries.lock().expect("nexus cache lock poisoned");
        let count = guard.len();
        guard.clear();
        count
    }
}

pub fn sanitize_game_domain(raw: &str) -> Result<String, RpcError> {
    let candidate = raw.trim().to_ascii_lowercase();
    let trimmed = if candidate.is_empty() {
        std::env::var("NEXUS_GAME_DOMAIN")
            .ok()
            .map(|s| s.trim().to_ascii_lowercase())
            .filter(|s| !s.is_empty())
            .ok_or_else(|| {
                RpcError::new(
                    "InvalidArgument",
                    "A Nexus gameDomain is required (or set NEXUS_GAME_DOMAIN)",
                )
            })?
    } else {
        candidate
    };
    if trimmed.len() > 64 || !trimmed.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'_' || b == b'-') {
        return Err(RpcError::new(
            "InvalidArgument",
            format!("Invalid Nexus game domain: {raw}"),
        ));
    }
    Ok(trimmed)
}

pub fn parse_mod_id(val: Option<&Value>) -> Result<u64, RpcError> {
    let id = match val {
        Some(Value::Number(n)) => n.as_u64(),
        Some(Value::String(s)) => s.trim().parse::<u64>().ok(),
        _ => None,
    };
    id.filter(|&v| v > 0)
        .ok_or_else(|| RpcError::new("InvalidArgument", "modId must be a positive integer"))
}

pub fn normalize_rest_mod_details(domain: &str, raw: &Value) -> Value {
    let mod_id = raw.get("mod_id").and_then(Value::as_u64).unwrap_or(0);
    let url = format!("https://www.nexusmods.com/{domain}/mods/{mod_id}");
    json!({
        "modId": mod_id,
        "gameDomain": domain,
        "name": raw.get("name").and_then(Value::as_str).unwrap_or(""),
        "summary": raw.get("summary").and_then(Value::as_str).unwrap_or(""),
        "description": raw.get("description").and_then(Value::as_str).unwrap_or(""),
        "author": raw.get("author").and_then(Value::as_str).unwrap_or(""),
        "uploadedBy": raw.get("uploaded_by").and_then(Value::as_str).unwrap_or(""),
        "version": raw.get("version").and_then(Value::as_str).unwrap_or(""),
        "endorsements": raw.get("endorsement_count").and_then(Value::as_u64).unwrap_or(0),
        "downloads": raw.get("mod_downloads").and_then(Value::as_u64).unwrap_or(0),
        "pictureUrl": raw.get("picture_url").and_then(Value::as_str).unwrap_or(""),
        "updatedAt": raw.get("updated_time").and_then(Value::as_str).unwrap_or(""),
        "createdAt": raw.get("created_time").and_then(Value::as_str).unwrap_or(""),
        "status": raw.get("status").and_then(Value::as_str).unwrap_or(""),
        "available": raw.get("available").and_then(Value::as_bool).unwrap_or(true),
        "url": url,
    })
}

pub fn normalize_graphql_mod_node(domain: &str, node: &Value) -> Value {
    let mod_id = node.get("modId").and_then(Value::as_u64).unwrap_or(0);
    let url = format!("https://www.nexusmods.com/{domain}/mods/{mod_id}");
    json!({
        "modId": mod_id,
        "gameDomain": domain,
        "name": node.get("name").and_then(Value::as_str).unwrap_or(""),
        "summary": node.get("summary").and_then(Value::as_str).unwrap_or(""),
        "description": node.get("description").and_then(Value::as_str).unwrap_or(""),
        "author": node.get("author").and_then(Value::as_str).unwrap_or(""),
        "uploadedBy": node.get("uploader").and_then(|u| u.get("name")).and_then(Value::as_str).unwrap_or(""),
        "version": node.get("version").and_then(Value::as_str).unwrap_or(""),
        "endorsements": node.get("endorsements").and_then(Value::as_u64).unwrap_or(0),
        "downloads": node.get("downloads").and_then(Value::as_u64).unwrap_or(0),
        "pictureUrl": node.get("pictureUrl").and_then(Value::as_str).unwrap_or(""),
        "updatedAt": node.get("updatedAt").and_then(Value::as_str).unwrap_or(""),
        "createdAt": node.get("createdAt").and_then(Value::as_str).unwrap_or(""),
        "status": node.get("status").and_then(Value::as_str).unwrap_or(""),
        "available": true,
        "url": url,
    })
}

pub fn normalize_rest_mod_files(raw: &Value, category_filter: Option<&str>) -> Vec<Value> {
    let filter_lc = category_filter.map(|s| s.trim().to_ascii_lowercase()).filter(|s| !s.is_empty());
    let Some(files) = raw.get("files").and_then(Value::as_array) else {
        return Vec::new();
    };
    files
        .iter()
        .filter(|file| {
            let Some(ref target) = filter_lc else {
                return true;
            };
            file.get("category_name")
                .and_then(Value::as_str)
                .is_some_and(|cat| cat.to_ascii_lowercase() == *target)
        })
        .map(|file| {
            json!({
                "fileId": file.get("file_id").and_then(Value::as_u64).unwrap_or(0),
                "name": file.get("name").and_then(Value::as_str).unwrap_or(""),
                "version": file.get("version").and_then(Value::as_str).unwrap_or(""),
                "categoryName": file.get("category_name").and_then(Value::as_str).unwrap_or(""),
                "fileName": file.get("file_name").and_then(Value::as_str).unwrap_or(""),
                "sizeKb": file.get("size_kb").and_then(Value::as_u64).unwrap_or(0),
                "uploadedAt": file.get("uploaded_time").and_then(Value::as_str).unwrap_or(""),
                "isPrimary": file.get("is_primary").and_then(Value::as_bool).unwrap_or(false),
                "description": file.get("description").and_then(Value::as_str).unwrap_or(""),
            })
        })
        .collect()
}

fn parse_version_parts(raw: &str) -> Option<Vec<u64>> {
    let trimmed = raw.trim().trim_start_matches(['v', 'V']);
    if trimmed.is_empty() {
        return None;
    }
    let mut parts = Vec::new();
    for segment in trimmed.split('.') {
        let digits: String = segment.chars().take_while(char::is_ascii_digit).collect();
        if digits.is_empty() {
            return None;
        }
        parts.push(digits.parse::<u64>().ok()?);
    }
    Some(parts)
}

pub fn is_newer_version(installed: &str, latest: &str) -> bool {
    let inst = installed.trim();
    let lat = latest.trim();
    if lat.is_empty() || inst.eq_ignore_ascii_case(lat) {
        return false;
    }
    if inst.is_empty() {
        return true;
    }
    if let (Some(a), Some(b)) = (parse_version_parts(inst), parse_version_parts(lat)) {
        let max_len = a.len().max(b.len());
        for i in 0..max_len {
            let av = a.get(i).copied().unwrap_or(0);
            let bv = b.get(i).copied().unwrap_or(0);
            if bv != av {
                return bv > av;
            }
        }
        return false;
    }
    inst != lat
}
