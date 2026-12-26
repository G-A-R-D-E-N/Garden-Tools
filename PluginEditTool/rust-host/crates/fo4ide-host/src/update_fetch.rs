//! HTTPS GET for the release feed and release assets, with a host allowlist on every redirect hop.

use std::time::Duration;

use reqwest::header;

use crate::rpc::RpcError;

const MAX_REDIRECTS: usize = 5;
pub(crate) const MAX_API_BYTES: usize = 8 * 1024 * 1024;
pub(crate) const MAX_ASSET_BYTES: usize = 512 * 1024 * 1024;
const ASSET_PREFIX: &str = "https://github.com/G-A-R-D-E-N/Garden-Tools/releases/download/";
const ASSET_HOSTS: [&str; 2] = ["objects.githubusercontent.com", "release-assets.githubusercontent.com"];

pub(crate) struct Hop {
    pub status: u16,
    pub location: String,
    pub body: Vec<u8>,
}

fn https_host(url: &str) -> Option<&str> {
    if url.bytes().any(|byte| byte <= 0x20 || byte == 0x7f) {
        return None;
    }
    let (scheme, rest) = url.split_once("://")?;
    // Constraint: callers compare the whole authority, which excludes userinfo, ports and backslashes.
    let authority = rest.split(['/', '?', '#']).next()?;
    scheme.eq_ignore_ascii_case("https").then_some(authority)
}

pub(crate) fn is_allowed_api_url(url: &str) -> bool {
    https_host(url).is_some_and(|host| host.eq_ignore_ascii_case("api.github.com"))
}

pub(crate) fn is_release_asset_url(url: &str) -> bool {
    let plain = |part: &str| {
        !part.is_empty()
            && !part.starts_with('.')
            && part.chars().all(|c| c.is_ascii_alphanumeric() || "-_.".contains(c))
    };
    url.strip_prefix(ASSET_PREFIX)
        .and_then(|rest| rest.split_once('/'))
        .is_some_and(|(tag, name)| plain(tag) && plain(name))
}

pub(crate) fn is_allowed_download_url(url: &str) -> bool {
    is_release_asset_url(url)
        || https_host(url).is_some_and(|host| ASSET_HOSTS.iter().any(|allowed| host.eq_ignore_ascii_case(allowed)))
}

fn http_error(message: impl Into<String>) -> RpcError {
    RpcError::new("HttpError", message)
}

pub(crate) fn follow(
    start: &str,
    allowed: fn(&str) -> bool,
    mut get: impl FnMut(&str) -> Result<Hop, RpcError>,
) -> Result<Hop, RpcError> {
    let mut url = start.to_string();
    let mut hop = 0;
    loop {
        if !allowed(&url) {
            let message = format!("Refused URL outside GitHub HTTPS allowlist: {url}");
            return Err(RpcError::new("DisallowedUrl", message));
        }
        let response = get(&url)?;
        if !matches!(response.status, 301 | 302 | 303 | 307 | 308) {
            return Ok(response);
        }
        let location = response.location.trim();
        if location.is_empty() {
            return Err(http_error("Redirect response missing Location header"));
        }
        if hop == MAX_REDIRECTS {
            return Err(http_error("Too many HTTP redirects"));
        }
        url = location.to_string();
        hop += 1;
    }
}

pub(crate) fn get_once(url: &str, max_bytes: usize) -> Result<Hop, RpcError> {
    let url = url.to_string();
    std::thread::spawn(move || {
        let runtime = tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()
            .map_err(|e| http_error(format!("Async runtime init failed: {e}")))?;
        runtime.block_on(request(&url, max_bytes))
    })
    .join()
    .map_err(|_| http_error("Update worker thread panicked"))?
}

async fn request(url: &str, max_bytes: usize) -> Result<Hop, RpcError> {
    let failed = |_: reqwest::Error| http_error(format!("HTTPS request failed for {url}"));
    let seconds = if max_bytes > MAX_API_BYTES { 1800 } else { 60 };
    let client = reqwest::Client::builder()
        .user_agent("FO4IDE-Updater/1.0")
        .redirect(reqwest::redirect::Policy::none())
        .https_only(true)
        .connect_timeout(Duration::from_secs(15))
        .timeout(Duration::from_secs(seconds))
        .build()
        .map_err(failed)?;
    let mut request = client.get(url);
    if is_allowed_api_url(url) {
        request = request
            .header(header::ACCEPT, "application/vnd.github+json")
            .header("X-GitHub-Api-Version", "2022-11-28");
    }
    let mut response = request.send().await.map_err(failed)?;
    let status = response.status().as_u16();
    let location = response
        .headers()
        .get(header::LOCATION)
        .and_then(|value| value.to_str().ok())
        .unwrap_or_default()
        .to_string();
    // ponytail: the body is held in memory (up to MAX_ASSET_BYTES); stream to disk if releases grow large.
    let mut body = Vec::new();
    while let Some(chunk) = response.chunk().await.map_err(failed)? {
        if body.len() + chunk.len() > max_bytes {
            let message = "Remote update payload exceeded size limit";
            return Err(RpcError::new("PayloadTooLarge", message));
        }
        body.extend_from_slice(&chunk);
    }
    Ok(Hop { status, location, body })
}
