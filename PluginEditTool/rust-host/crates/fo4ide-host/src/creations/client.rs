use std::collections::HashMap;
use std::sync::{Arc, Mutex};

use serde_json::{json, Value};

use super::listing::{changed, parse_json, parse_page, PRODUCT};
use crate::nexus_client::{run_async_io, TtlCache, CACHE_TTL, MAX_CACHE_ENTRIES, REQUEST_TIMEOUT};
use crate::rpc::RpcError;

pub(crate) const CORE_URL: &str = "https://cdn.bethesda.net/data/core";
pub(crate) const CONTENT_URL: &str = "https://api.bethesda.net/ugcmods/v2/content";
pub(crate) const PAGE_SIZE: usize = 20;
const MAX_RESPONSE_BYTES: usize = 8 * 1024 * 1024;
pub(crate) const MAX_IMAGE_BYTES: usize = 10 * 1024 * 1024;

pub(crate) type Header = (&'static str, String);

pub(crate) struct Image {
    pub content_type: String,
    pub bytes: Vec<u8>,
}

#[derive(Clone)]
pub(crate) struct Gallery {
    pub title: String,
    pub urls: Vec<String>,
}

pub(crate) trait ListingTransport: Send + Sync {
    fn get(&self, url: &str, headers: &[Header]) -> Result<String, RpcError>;
    fn image(&self, url: &str) -> Result<Image, RpcError>;
}

pub(crate) struct ReqwestListingTransport;

fn network(error: impl std::fmt::Display) -> RpcError {
    RpcError::new("CreationsNetworkError", format!("Could not reach the Creations service: {error}"))
}

fn status_error(status: u16) -> RpcError {
    let kind = match status {
        401 | 403 => "CreationsRefused",
        429 => "CreationsRateLimited",
        _ => "CreationsHttpError",
    };
    RpcError::new(kind, format!("The Creations service answered HTTP {status}"))
}

fn too_large(cap: usize) -> RpcError {
    RpcError::new("CreationsResponseTooLarge", format!("A Creations reply exceeded the {cap}-byte cap"))
}

async fn send(url: &str, headers: Vec<Header>) -> Result<reqwest::Response, RpcError> {
    let client = reqwest::Client::builder()
        .https_only(true)
        .timeout(REQUEST_TIMEOUT)
        .user_agent("FO4IDE/0.1 (GardenTools)")
        .build()
        .map_err(network)?;
    let mut request = client.get(url);
    for (name, value) in headers {
        request = request.header(name, value);
    }
    let response = request.send().await.map_err(network)?;
    if !response.status().is_success() {
        return Err(status_error(response.status().as_u16()));
    }
    Ok(response)
}

async fn read_capped(mut response: reqwest::Response, cap: usize) -> Result<Vec<u8>, RpcError> {
    let mut body = Vec::new();
    while let Some(chunk) = response.chunk().await.map_err(network)? {
        if body.len().saturating_add(chunk.len()) > cap {
            return Err(too_large(cap));
        }
        body.extend_from_slice(&chunk);
    }
    Ok(body)
}

impl ListingTransport for ReqwestListingTransport {
    fn get(&self, url: &str, headers: &[Header]) -> Result<String, RpcError> {
        let url = url.to_string();
        let headers = headers.to_vec();
        run_async_io(async move {
            let body = read_capped(send(&url, headers).await?, MAX_RESPONSE_BYTES).await?;
            String::from_utf8(body).map_err(|e| changed(format!("the reply is not UTF-8 text ({e})")))
        })
    }

    fn image(&self, url: &str) -> Result<Image, RpcError> {
        let url = url.to_string();
        run_async_io(async move {
            let response = send(&url, Vec::new()).await?;
            let content_type = response
                .headers()
                .get(reqwest::header::CONTENT_TYPE)
                .and_then(|value| value.to_str().ok())
                .unwrap_or_default()
                .to_string();
            let bytes = read_capped(response, MAX_IMAGE_BYTES).await?;
            Ok(Image { content_type, bytes })
        })
    }
}

pub(crate) struct ListingClient {
    transport: Arc<dyn ListingTransport>,
    key: Mutex<Option<String>>,
    cache: TtlCache,
    galleries: Mutex<HashMap<String, Gallery>>,
}

impl ListingClient {
    pub(crate) fn new(transport: Arc<dyn ListingTransport>) -> Self {
        Self {
            transport,
            key: Mutex::new(None),
            cache: TtlCache::new(CACHE_TTL, MAX_CACHE_ENTRIES),
            galleries: Mutex::new(HashMap::new()),
        }
    }

    pub(crate) fn gallery(&self, id: &str) -> Option<Gallery> {
        self.galleries.lock().expect("creations gallery lock poisoned").get(id).cloned()
    }

    pub(crate) fn image(&self, url: &str) -> Result<Image, RpcError> {
        self.transport.image(url)
    }

    fn public_key(&self) -> Result<String, RpcError> {
        let mut key = self.key.lock().expect("creations key lock poisoned");
        if let Some(key) = key.as_ref() {
            return Ok(key.clone());
        }
        let body = self.transport.get(CORE_URL, &[])?;
        let found = parse_json(&body)?
            .pointer("/ugc/bnetKey")
            .and_then(Value::as_str)
            .filter(|found| !found.is_empty())
            .map(str::to_string)
            .ok_or_else(|| changed("the site settings carry no ugc.bnetKey"))?;
        *key = Some(found.clone());
        Ok(found)
    }

    pub(crate) fn page(&self, page: u64) -> Result<Value, RpcError> {
        let cache_key = format!("page:{page}");
        if let Some(mut cached) = self.cache.get(&cache_key) {
            cached["cached"] = Value::Bool(true);
            return Ok(cached);
        }
        let headers = [
            ("accept", "application/json".to_string()),
            ("x-bnet-product", PRODUCT.to_string()),
            ("x-bnet-key", self.public_key()?),
        ];
        let url = format!(
            "{CONTENT_URL}?product={PRODUCT}&sort=-ctime&marketplace=true&time_period=all_time&counts_platform=ALL&size={PAGE_SIZE}&page={page}"
        );
        let body = match self.transport.get(&url, &headers) {
            Ok(body) => body,
            Err(error) => {
                if error.kind == "CreationsRefused" {
                    *self.key.lock().expect("creations key lock poisoned") = None;
                }
                return Err(error);
            }
        };
        let listing = parse_page(&body)?;
        self.galleries.lock().expect("creations gallery lock poisoned").extend(listing.items.iter().map(|item| {
            (item.id.clone(), Gallery { title: item.title.clone(), urls: item.images.clone() })
        }));
        let reply = json!({
            "page": page,
            "cached": false,
            "hasMore": listing.entry_count >= PAGE_SIZE,
            "items": listing.items,
        });
        self.cache.insert(cache_key, reply.clone());
        Ok(reply)
    }
}
