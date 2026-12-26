//! RPC target (`nexus`) for Fallout 4 Nexus Mods catalogue search, mod details,
//! file lookup, and version update checks.

use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use crate::nexus_client::{
    is_newer_version, normalize_graphql_mod_node, normalize_rest_mod_details,
    normalize_rest_mod_files, parse_mod_id, sanitize_game_domain, NexusHttpTransport,
    ReqwestNexusTransport, TtlCache, CACHE_TTL, MAX_CACHE_ENTRIES, NEXUS_GRAPHQL_URL,
    NEXUS_REST_BASE,
};
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::settings::Settings;

const MAX_SEARCH_LIMIT: usize = 50;
const DEFAULT_SEARCH_LIMIT: usize = 20;
const MAX_UPDATE_BATCH: usize = 50;

const GRAPHQL_SEARCH_QUERY: &str = r#"
query SearchMods($gameDomain: String!, $query: String!, $count: Int!) {
  mods(
    filter: {
      gameDomainName: [{ value: $gameDomain, op: EQUALS }]
      name: [{ value: $query, op: WILDCARD }]
    }
    count: $count
  ) {
    totalCount
    nodes {
      modId
      name
      summary
      author
      version
      endorsements
      downloads
      pictureUrl
      updatedAt
      createdAt
      status
      uploader { name }
    }
  }
}
"#;

const GRAPHQL_GAME_ID_QUERY: &str = r#"
query GameId($domain: String!) {
  game(domainName: $domain) {
    id
  }
}
"#;

const GRAPHQL_MOD_BY_ID_QUERY: &str = r#"
query ModById($gameId: String!, $modId: String!) {
  mods(
    filter: {
      gameId: [{ value: $gameId, op: EQUALS }]
      modId: [{ value: $modId, op: EQUALS }]
    }
    count: 1
  ) {
    nodes {
      modId
      name
      summary
      description
      author
      version
      endorsements
      downloads
      pictureUrl
      updatedAt
      createdAt
      status
      uploader { name }
    }
  }
}
"#;

pub struct NexusTarget {
    _settings: Arc<RwLock<Settings>>,
    transport: Arc<dyn NexusHttpTransport>,
    cache: TtlCache,
}

impl NexusTarget {
    pub fn new(settings: Arc<RwLock<Settings>>) -> Self {
        Self::with_transport(settings, Arc::new(ReqwestNexusTransport::default()))
    }

    pub fn with_transport(
        settings: Arc<RwLock<Settings>>,
        transport: Arc<dyn NexusHttpTransport>,
    ) -> Self {
        Self {
            _settings: settings,
            transport,
            cache: TtlCache::new(CACHE_TTL, MAX_CACHE_ENTRIES),
        }
    }

    fn resolve_api_key(&self, explicit: Option<&str>) -> Option<String> {
        if let Some(key) = explicit.map(str::trim).filter(|s| !s.is_empty()) {
            return Some(key.to_string());
        }
        std::env::var("NEXUS_API_KEY")
            .ok()
            .map(|s| s.trim().to_string())
            .filter(|s| !s.is_empty())
    }

    fn parse_json_body(raw: &str) -> Result<Value, RpcError> {
        serde_json::from_str::<Value>(raw)
            .map_err(|e| RpcError::new("NexusParseError", format!("Invalid JSON from Nexus API: {e}")))
    }

    fn json_id_to_string(value: &Value) -> Option<String> {
        match value {
            Value::String(s) => {
                let trimmed = s.trim();
                (!trimmed.is_empty()).then(|| trimmed.to_string())
            }
            Value::Number(n) => n.as_u64().map(|id| id.to_string()),
            _ => None,
        }
    }

    fn resolve_game_id(&self, domain: &str) -> Result<String, RpcError> {
        let domain_key = domain.to_ascii_lowercase();
        let cache_key = format!("gameid:{domain_key}");
        if let Some(id) = self.cache.get(&cache_key).and_then(|v| Self::json_id_to_string(&v)) {
            return Ok(id);
        }
        let body = json!({
            "query": GRAPHQL_GAME_ID_QUERY,
            "variables": { "domain": domain }
        });
        let raw_text = self.transport.post_json(NEXUS_GRAPHQL_URL, &body, None)?;
        let raw_json = Self::parse_json_body(&raw_text)?;
        if let Some(err_msg) = raw_json.pointer("/errors/0/message").and_then(Value::as_str) {
            return Err(RpcError::new(
                "NexusGraphQLError",
                format!("{err_msg} (or enter an optional Nexus API key for REST lookup)"),
            ));
        }
        let game_id = raw_json
            .pointer("/data/game/id")
            .and_then(Self::json_id_to_string)
            .ok_or_else(|| {
                RpcError::new(
                    "NexusNotFound",
                    format!("Nexus game '{domain}' not found in public GraphQL (try entering an optional Nexus API key)"),
                )
            })?;
        self.cache.insert(cache_key, Value::String(game_id.clone()));
        Ok(game_id)
    }

    fn fetch_mod_details_value(
        &self,
        domain: &str,
        mod_id: u64,
        api_key: Option<&str>,
    ) -> Result<(Value, bool), RpcError> {
        let mode = if api_key.is_some() { "rest" } else { "gql" };
        let cache_key = format!("mod:{mode}:{domain}:{mod_id}");
        if let Some(cached) = self.cache.get(&cache_key) {
            return Ok((cached, true));
        }

        let normalized = if let Some(key) = api_key {
            let url = format!("{NEXUS_REST_BASE}/games/{domain}/mods/{mod_id}.json");
            let raw_text = self.transport.get(&url, Some(key))?;
            let raw_json = Self::parse_json_body(&raw_text)?;
            normalize_rest_mod_details(domain, &raw_json)
        } else {
            let game_id = self.resolve_game_id(domain)?;
            let body = json!({
                "query": GRAPHQL_MOD_BY_ID_QUERY,
                "variables": {
                    "gameId": game_id,
                    "modId": mod_id.to_string(),
                }
            });
            let raw_text = self.transport.post_json(NEXUS_GRAPHQL_URL, &body, None)?;
            let raw_json = Self::parse_json_body(&raw_text)?;
            if let Some(err_msg) = raw_json
                .pointer("/errors/0/message")
                .and_then(Value::as_str)
            {
                return Err(RpcError::new(
                    "NexusGraphQLError",
                    format!("{err_msg} (or enter an optional Nexus API key for REST lookup)"),
                ));
            }
            let node = raw_json
                .pointer("/data/mods/nodes/0")
                .ok_or_else(|| {
                    RpcError::new(
                        "NexusNotFound",
                        format!("Nexus mod {mod_id} not found in {domain} (public GraphQL returned no match; try entering an optional Nexus API key)"),
                    )
                })?;
            normalize_graphql_mod_node(domain, node)
        };

        self.cache.insert(cache_key, normalized.clone());
        Ok((normalized, false))
    }

    fn search_mods(&self, args: &[Value]) -> Result<Value, RpcError> {
        let query = string_arg(args, 0).trim().to_string();
        if query.is_empty() {
            return Err(RpcError::new("InvalidArgument", "Search query is required"));
        }
        let domain = sanitize_game_domain(string_arg(args, 1))?;
        let limit = args
            .get(2)
            .and_then(Value::as_u64)
            .map(|n| (n as usize).clamp(1, MAX_SEARCH_LIMIT))
            .unwrap_or(DEFAULT_SEARCH_LIMIT);
        let api_key = self.resolve_api_key(args.get(3).and_then(Value::as_str));

        let cache_key = format!("search:{domain}:{}:{limit}", query.to_ascii_lowercase());
        if let Some(cached) = self.cache.get(&cache_key) {
            return Ok(json!({
                "gameDomain": domain,
                "query": query,
                "cached": true,
                "totalCount": cached.get("totalCount").and_then(Value::as_u64).unwrap_or(0),
                "count": cached.get("results").and_then(Value::as_array).map_or(0, Vec::len),
                "results": cached.get("results").cloned().unwrap_or_else(|| json!([])),
            }));
        }

        let body = json!({
            "query": GRAPHQL_SEARCH_QUERY,
            "variables": {
                "gameDomain": domain,
                "query": query,
                "count": limit,
            }
        });
        let raw_text = self
            .transport
            .post_json(NEXUS_GRAPHQL_URL, &body, api_key.as_deref())?;
        let raw_json = Self::parse_json_body(&raw_text)?;
        if let Some(err_msg) = raw_json
            .pointer("/errors/0/message")
            .and_then(Value::as_str)
        {
            return Err(RpcError::new("NexusGraphQLError", err_msg));
        }

        let total_count = raw_json
            .pointer("/data/mods/totalCount")
            .and_then(Value::as_u64)
            .unwrap_or(0);
        let nodes = raw_json
            .pointer("/data/mods/nodes")
            .and_then(Value::as_array)
            .cloned()
            .unwrap_or_default();
        let results: Vec<Value> = nodes
            .iter()
            .map(|node| normalize_graphql_mod_node(&domain, node))
            .collect();

        let payload = json!({
            "totalCount": total_count,
            "results": results,
        });
        self.cache.insert(cache_key, payload.clone());

        Ok(json!({
            "gameDomain": domain,
            "query": query,
            "cached": false,
            "totalCount": total_count,
            "count": results.len(),
            "results": results,
        }))
    }

    fn get_mod_details(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mod_id = parse_mod_id(args.first())?;
        let domain = sanitize_game_domain(string_arg(args, 1))?;
        let api_key = self.resolve_api_key(args.get(2).and_then(Value::as_str));
        let (mod_value, cached) =
            self.fetch_mod_details_value(&domain, mod_id, api_key.as_deref())?;
        Ok(json!({
            "gameDomain": domain,
            "modId": mod_id,
            "cached": cached,
            "mod": mod_value,
        }))
    }

    fn get_mod_files(&self, args: &[Value]) -> Result<Value, RpcError> {
        let mod_id = parse_mod_id(args.first())?;
        let domain = sanitize_game_domain(string_arg(args, 1))?;
        let category = args
            .get(2)
            .and_then(Value::as_str)
            .map(str::trim)
            .filter(|s| !s.is_empty());
        let api_key = self.resolve_api_key(args.get(3).and_then(Value::as_str));
        let Some(key) = api_key else {
            return Err(RpcError::new(
                "NexusApiKeyRequired",
                "Listing mod files via Nexus v1 REST requires an optional Nexus API key (pass apiKey or set NEXUS_API_KEY)",
            ));
        };

        let cache_key = format!(
            "files:{domain}:{mod_id}:{}",
            category.unwrap_or("all").to_ascii_lowercase()
        );
        if let Some(cached) = self.cache.get(&cache_key) {
            let count = cached.as_array().map_or(0, Vec::len);
            return Ok(json!({
                "gameDomain": domain,
                "modId": mod_id,
                "cached": true,
                "count": count,
                "files": cached,
            }));
        }

        let url = format!("{NEXUS_REST_BASE}/games/{domain}/mods/{mod_id}/files.json");
        let raw_text = self.transport.get(&url, Some(&key))?;
        let raw_json = Self::parse_json_body(&raw_text)?;
        let files = normalize_rest_mod_files(&raw_json, category);
        let files_value = Value::Array(files);
        let count = files_value.as_array().map_or(0, Vec::len);
        self.cache.insert(cache_key, files_value.clone());

        Ok(json!({
            "gameDomain": domain,
            "modId": mod_id,
            "cached": false,
            "count": count,
            "files": files_value,
        }))
    }

    fn parse_update_entries(arg: Option<&Value>) -> Result<Vec<(u64, String, String)>, RpcError> {
        let parsed_owned: Value;
        let arr = match arg {
            Some(Value::Array(items)) => items,
            Some(Value::String(text)) => {
                parsed_owned = serde_json::from_str::<Value>(text).map_err(|e| {
                    RpcError::new("InvalidArgument", format!("mods JSON is invalid: {e}"))
                })?;
                parsed_owned.as_array().ok_or_else(|| {
                    RpcError::new("InvalidArgument", "mods must be a JSON array of {modId, installedVersion}")
                })?
            }
            _ => {
                return Err(RpcError::new(
                    "InvalidArgument",
                    "mods array is required for CheckModUpdates",
                ));
            }
        };
        if arr.len() > MAX_UPDATE_BATCH {
            return Err(RpcError::new(
                "InvalidArgument",
                format!("CheckModUpdates accepts at most {MAX_UPDATE_BATCH} mods per request"),
            ));
        }

        let mut out = Vec::with_capacity(arr.len());
        for item in arr {
            let mod_id = parse_mod_id(item.get("modId").or_else(|| item.get("mod_id")))?;
            let installed = item
                .get("installedVersion")
                .or_else(|| item.get("version"))
                .and_then(Value::as_str)
                .unwrap_or("")
                .trim()
                .to_string();
            let label = item
                .get("name")
                .and_then(Value::as_str)
                .unwrap_or("")
                .trim()
                .to_string();
            out.push((mod_id, installed, label));
        }
        Ok(out)
    }

    fn check_mod_updates(&self, args: &[Value]) -> Result<Value, RpcError> {
        let entries = Self::parse_update_entries(args.first())?;
        let domain = sanitize_game_domain(string_arg(args, 1))?;
        let api_key = self.resolve_api_key(args.get(2).and_then(Value::as_str));

        let mut results = Vec::with_capacity(entries.len());
        let mut updates_available = 0usize;

        for (mod_id, installed, fallback_name) in entries {
            match self.fetch_mod_details_value(&domain, mod_id, api_key.as_deref()) {
                Ok((details, cached)) => {
                    let latest = details
                        .get("version")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .to_string();
                    let name = details
                        .get("name")
                        .and_then(Value::as_str)
                        .filter(|s| !s.is_empty())
                        .unwrap_or(&fallback_name)
                        .to_string();
                    let url = details
                        .get("url")
                        .and_then(Value::as_str)
                        .unwrap_or("")
                        .to_string();
                    let has_update = is_newer_version(&installed, &latest);
                    if has_update {
                        updates_available += 1;
                    }
                    results.push(json!({
                        "modId": mod_id,
                        "name": name,
                        "installedVersion": installed,
                        "latestVersion": latest,
                        "updateAvailable": has_update,
                        "cached": cached,
                        "url": url,
                        "error": Value::Null,
                    }));
                }
                Err(err) => {
                    results.push(json!({
                        "modId": mod_id,
                        "name": fallback_name,
                        "installedVersion": installed,
                        "latestVersion": "",
                        "updateAvailable": false,
                        "cached": false,
                        "url": format!("https://www.nexusmods.com/{domain}/mods/{mod_id}"),
                        "error": err.message,
                    }));
                }
            }
        }

        Ok(json!({
            "gameDomain": domain,
            "checkedCount": results.len(),
            "updatesAvailable": updates_available,
            "results": results,
        }))
    }

    fn clear_cache(&self) -> Result<Value, RpcError> {
        let cleared = self.cache.clear();
        Ok(json!({ "ok": true, "cleared": cleared }))
    }
}

impl RpcTarget for NexusTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "SearchMods" => self.search_mods(args),
            "GetModDetails" => self.get_mod_details(args),
            "GetModFiles" => self.get_mod_files(args),
            "CheckModUpdates" => self.check_mod_updates(args),
            "ClearCache" => self.clear_cache(),
            _ => Err(RpcError::unknown_method("nexus", method)),
        }
    }
}

#[cfg(test)]
mod tests {
    use std::sync::atomic::{AtomicUsize, Ordering};
    use std::sync::Mutex;

    use super::*;

    type Responder = Box<dyn Fn(&str, &str, Option<&Value>, Option<&str>) -> Result<String, RpcError> + Send>;

    struct MockTransport {
        calls: AtomicUsize,
        bodies: Mutex<Vec<Value>>,
        responder: Mutex<Responder>,
    }

    impl MockTransport {
        fn new<F>(f: F) -> Self
        where
            F: Fn(&str, &str, Option<&Value>, Option<&str>) -> Result<String, RpcError> + Send + 'static,
        {
            Self {
                calls: AtomicUsize::new(0),
                bodies: Mutex::new(Vec::new()),
                responder: Mutex::new(Box::new(f)),
            }
        }

        fn call_count(&self) -> usize {
            self.calls.load(Ordering::SeqCst)
        }

        fn post_bodies(&self) -> Vec<Value> {
            self.bodies.lock().unwrap().clone()
        }
    }

    impl NexusHttpTransport for MockTransport {
        fn get(&self, url: &str, api_key: Option<&str>) -> Result<String, RpcError> {
            self.calls.fetch_add(1, Ordering::SeqCst);
            (self.responder.lock().unwrap())("GET", url, None, api_key)
        }

        fn post_json(&self, url: &str, body: &Value, api_key: Option<&str>) -> Result<String, RpcError> {
            self.calls.fetch_add(1, Ordering::SeqCst);
            self.bodies.lock().unwrap().push(body.clone());
            (self.responder.lock().unwrap())("POST", url, Some(body), api_key)
        }
    }

    fn target_with_body<F>(f: F) -> (NexusTarget, Arc<MockTransport>)
    where
        F: Fn(&str, &str, Option<&Value>, Option<&str>) -> Result<String, RpcError> + Send + 'static,
    {
        let transport = Arc::new(MockTransport::new(f));
        let settings = Arc::new(RwLock::new(Settings::default()));
        (NexusTarget::with_transport(settings, transport.clone()), transport)
    }

    fn target_with<F>(f: F) -> (NexusTarget, Arc<MockTransport>)
    where
        F: Fn(&str, &str, Option<&str>) -> Result<String, RpcError> + Send + 'static,
    {
        target_with_body(move |method, url, _body, api_key| f(method, url, api_key))
    }

    #[test]
    fn search_mods_parses_graphql_and_caches_repeat_query() {
        let (target, transport) = target_with(|method, url, _| {
            assert_eq!(method, "POST");
            assert_eq!(url, NEXUS_GRAPHQL_URL);
            Ok(json!({
                "data": {
                    "mods": {
                        "totalCount": 1,
                        "nodes": [{
                            "modId": 4598,
                            "name": "Example Bugfix Patch",
                            "summary": "Comprehensive bugfixing mod",
                            "author": "Arthmoor",
                            "version": "2.1.6",
                            "endorsements": 120000,
                            "downloads": 5000000,
                            "pictureUrl": "https://staticdelivery.nexusmods.com/img.jpg",
                            "updatedAt": "2025-01-01T00:00:00Z",
                            "uploader": { "name": "Arthmoor" }
                        }]
                    }
                }
            })
            .to_string())
        });

        let first = target
            .invoke("SearchMods", &[json!("ExampleMod"), json!("testgame"), json!(10)])
            .unwrap();
        assert_eq!(first["cached"], false);
        assert_eq!(first["count"], 1);
        assert_eq!(first["results"][0]["modId"], 4598);
        assert_eq!(transport.call_count(), 1);

        let second = target
            .invoke("SearchMods", &[json!("examplemod"), json!("testgame"), json!(10)])
            .unwrap();
        assert_eq!(second["cached"], true);
        assert_eq!(transport.call_count(), 1);

        let cleared = target.invoke("ClearCache", &[]).unwrap();
        assert_eq!(cleared["cleared"], 1);
    }

    #[test]
    fn get_mod_details_uses_rest_with_key_and_graphql_without_key() {
        let (target, _) = target_with_body(|method, url, body, api_key| {
            if method == "GET" {
                assert!(url.ends_with("/games/testgame/mods/4598.json"));
                assert_eq!(api_key, Some("secret-key"));
                Ok(json!({
                    "mod_id": 4598,
                    "name": "ExampleMod",
                    "version": "2.1.6",
                    "author": "TestAuthor",
                    "endorsement_count": 120000
                })
                .to_string())
            } else if body
                .and_then(|b| b.get("query"))
                .and_then(Value::as_str)
                .is_some_and(|q| q.contains("query GameId"))
            {
                assert_eq!(api_key, None);
                Ok(json!({ "data": { "game": { "id": 1 } } }).to_string())
            } else {
                assert_eq!(api_key, None);
                Ok(json!({
                    "data": {
                        "mods": {
                            "nodes": [{
                                "modId": 4598,
                                "name": "ExampleMod Public",
                                "version": "2.1.6",
                                "author": "TestAuthor"
                            }]
                        }
                    }
                })
                .to_string())
            }
        });

        let rest = target
            .invoke("GetModDetails", &[json!(4598), json!("testgame"), json!("secret-key")])
            .unwrap();
        assert_eq!(rest["mod"]["name"], "ExampleMod");

        let public = target
            .invoke("GetModDetails", &[json!(4598), json!("testgame")])
            .unwrap();
        assert_eq!(public["mod"]["name"], "ExampleMod Public");
    }

    #[test]
    fn get_mod_details_resolves_and_caches_game_id_for_graphql() {
        let (target, transport) = target_with_body(|_, _, body, _| {
            let query = body.and_then(|b| b.get("query")).and_then(Value::as_str).unwrap_or("");
            if query.contains("query GameId") {
                let domain = body
                    .and_then(|b| b.pointer("/variables/domain"))
                    .and_then(Value::as_str)
                    .unwrap_or("");
                let id = if domain.eq_ignore_ascii_case("game-alpha") { 1151 } else { 1704 };
                return Ok(json!({ "data": { "game": { "id": id } } }).to_string());
            }
            let mod_id = body
                .and_then(|b| b.pointer("/variables/modId"))
                .and_then(Value::as_str)
                .unwrap_or("0");
            Ok(json!({
                "data": {
                    "mods": {
                        "nodes": [{
                            "modId": mod_id.parse::<u64>().unwrap_or(0),
                            "name": format!("Mod {mod_id}"),
                            "version": "1.0.0"
                        }]
                    }
                }
            })
            .to_string())
        });

        let alpha1 = target.invoke("GetModDetails", &[json!(112714), json!("game-alpha")]).unwrap();
        assert_eq!(alpha1["mod"]["name"], "Mod 112714");

        let alpha2 = target.invoke("GetModDetails", &[json!(112715), json!("game-alpha")]).unwrap();
        assert_eq!(alpha2["mod"]["name"], "Mod 112715");

        let beta1 = target.invoke("GetModDetails", &[json!(123), json!("game-beta")]).unwrap();
        assert_eq!(beta1["mod"]["name"], "Mod 123");

        let beta2 = target.invoke("GetModDetails", &[json!(456), json!("game-beta")]).unwrap();
        assert_eq!(beta2["mod"]["name"], "Mod 456");

        let bodies = transport.post_bodies();
        assert_eq!(bodies.len(), 6);
        assert_eq!(bodies[0]["variables"], json!({ "domain": "game-alpha" }));
        assert_eq!(bodies[1]["variables"], json!({ "gameId": "1151", "modId": "112714" }));
        assert_eq!(bodies[2]["variables"], json!({ "gameId": "1151", "modId": "112715" }));
        assert_eq!(bodies[3]["variables"], json!({ "domain": "game-beta" }));
        assert_eq!(bodies[4]["variables"], json!({ "gameId": "1704", "modId": "123" }));
        assert_eq!(bodies[5]["variables"], json!({ "gameId": "1704", "modId": "456" }));
    }

    #[test]
    fn get_mod_files_filters_category_and_requires_key() {
        let (target, _) = target_with(|_, _, _| {
            Ok(json!({
                "files": [
                    { "file_id": 10, "name": "Main", "version": "2.1.6", "category_name": "MAIN", "size_kb": 4096, "is_primary": true },
                    { "file_id": 11, "name": "Patch", "version": "2.1.6", "category_name": "OPTIONAL", "size_kb": 128, "is_primary": false }
                ]
            })
            .to_string())
        });

        let err = target
            .invoke("GetModFiles", &[json!(4598), json!("testgame")])
            .unwrap_err();
        assert_eq!(err.kind, "NexusApiKeyRequired");

        let filtered = target
            .invoke("GetModFiles", &[json!(4598), json!("testgame"), json!("MAIN"), json!("k")])
            .unwrap();
        assert_eq!(filtered["count"], 1);
        assert_eq!(filtered["files"][0]["fileId"], 10);
    }

    #[test]
    fn check_mod_updates_detects_newer_versions_and_isolates_errors() {
        let (target, _) = target_with(|_, url, _| {
            if url.ends_with("/mods/100.json") {
                Ok(json!({ "mod_id": 100, "name": "Mod A", "version": "2.0.0" }).to_string())
            } else if url.ends_with("/mods/200.json") {
                Ok(json!({ "mod_id": 200, "name": "Mod B", "version": "1.5" }).to_string())
            } else {
                Err(RpcError::new("NexusNotFound", "Not found"))
            }
        });

        let result = target
            .invoke(
                "CheckModUpdates",
                &[
                    json!([
                        { "modId": 100, "installedVersion": "1.9.5", "name": "Mod A" },
                        { "modId": 200, "installedVersion": "1.5", "name": "Mod B" },
                        { "modId": 300, "installedVersion": "1.0", "name": "Missing" }
                    ]),
                    json!("testgame"),
                    json!("api-key"),
                ],
            )
            .unwrap();

        assert_eq!(result["checkedCount"], 3);
        assert_eq!(result["updatesAvailable"], 1);
        assert_eq!(result["results"][0]["updateAvailable"], true);
        assert_eq!(result["results"][1]["updateAvailable"], false);
        assert_eq!(result["results"][2]["error"], "Not found");
    }

    #[test]
    fn rejects_invalid_arguments() {
        let (target, _) = target_with(|_, _, _| unreachable!());
        assert_eq!(
            target.invoke("SearchMods", &[json!("   "), json!("testgame")]).unwrap_err().kind,
            "InvalidArgument"
        );
        assert_eq!(
            target
                .invoke("GetModDetails", &[json!(0), json!("testgame")])
                .unwrap_err()
                .kind,
            "InvalidArgument"
        );
        assert_eq!(
            target
                .invoke("GetModDetails", &[json!(1), json!("../bad")])
                .unwrap_err()
                .kind,
            "InvalidArgument"
        );
    }
}
