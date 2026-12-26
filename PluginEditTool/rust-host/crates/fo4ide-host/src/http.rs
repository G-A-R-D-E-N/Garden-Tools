
use std::{
    convert::Infallible,
    net::SocketAddr,
    path::PathBuf,
    sync::Arc,
    time::Duration,
};

use axum::{
    body::Bytes,
    extract::{DefaultBodyLimit, State},
    http::{header, HeaderMap, StatusCode},
    middleware::map_response,
    response::{
        sse::{Event, KeepAlive, Sse},
        IntoResponse, Response,
    },
    routing::{get, post},
    Json, Router,
};
use futures_util::stream::{self, Stream};
use serde_json::{json, Value};
use tokio::{
    net::TcpListener,
    sync::{
        broadcast::{error::RecvError, Receiver},
        watch,
    },
};
use tower_http::services::{ServeDir, ServeFile};

pub(crate) const MAX_RPC_BODY_BYTES: usize = 64 * 1024 * 1024;
// Constraint: keep in step with app.security.csp in fo4ide-desktop/tauri.conf.json.
const WEB_UI_CSP: &str = "default-src 'self'; worker-src 'self' blob:; connect-src 'self'; img-src 'self' data: blob:; media-src 'self' data:; style-src 'self' 'unsafe-inline'";

use crate::{
    endpoint::constant_time_eq,
    events::{EventBus, HostEvent},
    rpc::{RpcDispatcher, RpcResponse},
};

#[derive(Clone)]
pub struct HttpConfig {
    pub host: String,
    pub port: u16,
    pub token: String,
    pub web_root: Option<PathBuf>,
}

#[derive(Clone)]
struct HttpState {
    dispatcher: RpcDispatcher,
    events: EventBus,
    bound_port: u16,
    token: String,
    shutdown: watch::Receiver<bool>,
}

pub struct RunningHttpServer {
    pub addr: SocketAddr,
    shutdown_tx: watch::Sender<bool>,
    handle: tokio::task::JoinHandle<()>,
}

impl RunningHttpServer {
    pub fn port(&self) -> u16 {
        self.addr.port()
    }

    pub async fn shutdown(self) {
        let _ = self.shutdown_tx.send(true);
        let _ = self.handle.await;
    }
}

pub fn validate_loopback_host(host: &str) -> Result<(), String> {
    if host == "127.0.0.1" || host.eq_ignore_ascii_case("localhost") {
        Ok(())
    } else {
        Err(format!(
            "UnsafeHttpBind: only IPv4 loopback binds (127.0.0.1, localhost) are permitted, got '{host}'"
        ))
    }
}

pub async fn start_http_server(
    config: HttpConfig,
    dispatcher: RpcDispatcher,
    events: EventBus,
) -> Result<RunningHttpServer, String> {
    validate_loopback_host(&config.host)?;
    if config.token.is_empty() {
        return Err("HttpTokenMissing: HTTP server requires an access token".to_string());
    }
    if let Some(root) = &config.web_root {
        if !root.is_dir() {
            return Err(format!(
                "WebRootMissing: Web UI directory not found: {}",
                root.display()
            ));
        }
        let index = root.join("index.html");
        if !index.is_file() {
            return Err(format!(
                "WebRootMissing: Web UI entry point not found: {}",
                index.display()
            ));
        }
    }

    let listener = TcpListener::bind(("127.0.0.1", config.port))
        .await
        .map_err(|e| format!("HttpBindFailed: {e}"))?;
    let addr = listener
        .local_addr()
        .map_err(|e| format!("HttpBindFailed: {e}"))?;

    let (shutdown_tx, mut shutdown_rx) = watch::channel(false);
    let state = Arc::new(HttpState {
        dispatcher,
        events,
        bound_port: addr.port(),
        token: config.token,
        shutdown: shutdown_rx.clone(),
    });

    let router = build_router(state, config.web_root);
    let handle = tokio::spawn(async move {
        let server = axum::serve(listener, router).with_graceful_shutdown(async move {
            while !*shutdown_rx.borrow() {
                if shutdown_rx.changed().await.is_err() {
                    break;
                }
            }
        });
        let _ = server.await;
    });

    Ok(RunningHttpServer {
        addr,
        shutdown_tx,
        handle,
    })
}

fn build_router(state: Arc<HttpState>, web_root: Option<PathBuf>) -> Router {
    let mut router = Router::new()
        .route("/api/health", get(handle_health))
        .route("/rpc", post(handle_rpc).layer(DefaultBodyLimit::max(MAX_RPC_BODY_BYTES)))
        .route("/events", get(handle_events))
        .with_state(state);

    if let Some(root) = web_root {
        let index = root.join("index.html");
        let service = ServeDir::new(root).not_found_service(ServeFile::new(index));
        let files: Router = Router::new()
            .fallback_service(service)
            .layer(map_response(with_content_security_policy));
        router = router.fallback_service(files);
    }
    router
}

async fn with_content_security_policy(mut resp: Response) -> Response {
    resp.headers_mut().insert(
        header::CONTENT_SECURITY_POLICY,
        header::HeaderValue::from_static(WEB_UI_CSP),
    );
    resp
}

fn host_allowed(headers: &HeaderMap, port: u16) -> bool {
    let Some(host) = headers.get(header::HOST).and_then(|v| v.to_str().ok()) else {
        return false;
    };
    let (name, port_matches) = match host.rsplit_once(':') {
        Some((h, p)) => (h, p.parse::<u16>().ok() == Some(port)),
        None => (host, port == 80),
    };
    port_matches && (name == "127.0.0.1" || name.eq_ignore_ascii_case("localhost"))
}

fn token_allowed(headers: &HeaderMap, expected: &str) -> bool {
    let Some(provided) = headers.get("X-FO4IDE-Token").and_then(|v| v.to_str().ok()) else {
        return false;
    };
    constant_time_eq(provided, expected)
}

fn is_json_content_type(headers: &HeaderMap) -> bool {
    let Some(raw) = headers
        .get(header::CONTENT_TYPE)
        .and_then(|v| v.to_str().ok())
    else {
        return false;
    };
    let media_type = raw.split(';').next().unwrap_or("").trim();
    media_type.eq_ignore_ascii_case("application/json")
}

fn reject(status: StatusCode, kind: &str, message: impl Into<String>) -> Response {
    (
        status,
        Json(json!({
            "ok": false,
            "error": message.into(),
            "type": kind,
        })),
    )
        .into_response()
}

async fn handle_health(State(state): State<Arc<HttpState>>, headers: HeaderMap) -> Response {
    if !host_allowed(&headers, state.bound_port) {
        return reject(
            StatusCode::FORBIDDEN,
            "Forbidden",
            "Host header must name this loopback server",
        );
    }
    let dispatcher = state.dispatcher.clone();
    let targets = dispatcher.target_names();
    let rpc_resp = tokio::task::spawn_blocking(move || dispatcher.invoke("app", "GetHealth", &[]))
        .await
        .unwrap_or_else(|err| {
            RpcResponse::err("DispatchJoinError", format!("RPC worker failed: {err}"))
        });
    let mut payload = match rpc_resp {
        RpcResponse::Ok { value, .. } if value.is_object() => value,
        RpcResponse::Err { error, r#type, .. } => {
            return reject(StatusCode::INTERNAL_SERVER_ERROR, &r#type, error);
        }
        _ => {
            return reject(
                StatusCode::INTERNAL_SERVER_ERROR,
                "InvalidHealthPayload",
                "app.GetHealth returned a non-object payload",
            );
        }
    };
    if let Some(obj) = payload.as_object_mut() {
        obj.insert("targets".to_string(), json!(targets));
    }
    Json(payload).into_response()
}

async fn handle_rpc(
    State(state): State<Arc<HttpState>>,
    headers: HeaderMap,
    body: Bytes,
) -> Response {
    if !host_allowed(&headers, state.bound_port) {
        return reject(
            StatusCode::FORBIDDEN,
            "Forbidden",
            "Host header must name this loopback server",
        );
    }
    if !token_allowed(&headers, &state.token) {
        return reject(
            StatusCode::UNAUTHORIZED,
            "Unauthorized",
            "Missing or invalid X-FO4IDE-Token",
        );
    }
    if !is_json_content_type(&headers) {
        return reject(
            StatusCode::UNSUPPORTED_MEDIA_TYPE,
            "UnsupportedMediaType",
            "RPC requests must use application/json",
        );
    }

    let parsed: Value = match serde_json::from_slice(&body) {
        Ok(val) => val,
        Err(err) => return reject(StatusCode::BAD_REQUEST, "InvalidRequest", err.to_string()),
    };

    let dispatcher = state.dispatcher.clone();
    let payload = parsed.clone();
    let response = match tokio::task::spawn_blocking(move || dispatcher.invoke_json(&payload)).await
    {
        Ok(resp) => resp,
        Err(err) => {
            return reject(
                StatusCode::INTERNAL_SERVER_ERROR,
                "DispatchJoinError",
                format!("RPC worker failed: {err}"),
            );
        }
    };
    let is_mcp_client = headers
        .get("X-FO4IDE-Client")
        .and_then(|v| v.to_str().ok())
        == Some("mcp");
    if response.is_ok() && is_mcp_client {
        let target = parsed.get("target").and_then(Value::as_str).unwrap_or("");
        let method = parsed.get("method").and_then(Value::as_str).unwrap_or("");
        let args = parsed
            .get("args")
            .and_then(Value::as_array)
            .map(Vec::as_slice)
            .unwrap_or(&[]);
        state.events.publish_mcp_mutation(target, method, args);
    }

    with_file_dialogs_header(Json(response).into_response())
}

async fn handle_events(State(state): State<Arc<HttpState>>, headers: HeaderMap) -> Response {
    if !host_allowed(&headers, state.bound_port) {
        return reject(
            StatusCode::FORBIDDEN,
            "Forbidden",
            "Host header must name this loopback server",
        );
    }
    if !token_allowed(&headers, &state.token) {
        return reject(
            StatusCode::UNAUTHORIZED,
            "Unauthorized",
            "Missing or invalid X-FO4IDE-Token",
        );
    }

    let stream = broadcast_event_stream(state.events.subscribe(), state.shutdown.clone());
    with_file_dialogs_header(
        Sse::new(stream)
            .keep_alive(
                KeepAlive::new()
                    .interval(Duration::from_secs(1))
                    .text("keep-alive"),
            )
            .into_response(),
    )
}

fn with_file_dialogs_header(mut resp: Response) -> Response {
    resp.headers_mut().insert(
        header::HeaderName::from_static("x-fo4ide-file-dialogs"),
        header::HeaderValue::from_static("false"),
    );
    resp
}

fn broadcast_event_stream(
    rx: Receiver<HostEvent>,
    shutdown: watch::Receiver<bool>,
) -> impl Stream<Item = Result<Event, Infallible>> {
    stream::unfold((rx, shutdown), |(mut rx, mut shutdown)| async move {
        if *shutdown.borrow() {
            return None;
        }
        loop {
            tokio::select! {
                biased;
                changed = shutdown.changed() => {
                    if changed.is_err() || *shutdown.borrow() {
                        return None;
                    }
                }
                msg = rx.recv() => {
                    match msg {
                        Ok(ev) => {
                            let data = ev.to_json().to_string();
                            return Some((Ok(Event::default().data(data)), (rx, shutdown)));
                        }
                        Err(RecvError::Lagged(_) | RecvError::Closed) => return None,
                    }
                }
            }
        }
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::RwLock;
    use tempfile::tempdir;

    use crate::{
        app_interop::{AppInteropTarget, AppTarget},
        endpoint::generate_access_token,
        runtime::RadicleRuntime,
        settings::{Settings, SettingsStore, SettingsTarget},
    };

    #[tokio::test]
    async fn health_rpc_and_auth_guards_work() {
        let dir = tempdir().unwrap();
        let token = generate_access_token();
        let dispatcher = RpcDispatcher::new();
        let runtime = RadicleRuntime::without_library();
        let shared = Arc::new(RwLock::new(Settings::default()));
        dispatcher
            .register_target("app", Arc::new(AppTarget::new(runtime.clone())))
            .unwrap();
        dispatcher
            .register_target(
                "appInterop",
                Arc::new(AppInteropTarget::new(runtime.clone(), shared.clone())),
            )
            .unwrap();
        dispatcher
            .register_target(
                "settings",
                Arc::new(SettingsTarget::new(
                    SettingsStore::new(dir.path().join("settings.json")),
                    shared,
                    runtime,
                    dir.path().to_path_buf(),
                    PathBuf::from("fo4ide-host"),
                    None,
                )),
            )
            .unwrap();

        let server = start_http_server(
            HttpConfig {
                host: "127.0.0.1".to_string(),
                port: 0,
                token: token.clone(),
                web_root: None,
            },
            dispatcher,
            EventBus::default(),
        )
        .await
        .unwrap();

        let base = format!("http://127.0.0.1:{}", server.port());
        let client = reqwest::Client::builder().no_proxy().build().unwrap();

        let health: Value = client
            .get(format!("{base}/api/health"))
            .send()
            .await
            .unwrap()
            .json()
            .await
            .unwrap();
        assert_eq!(health["ok"], true);
        assert_eq!(health["native"], true);
        assert_eq!(health["host"], "rust-tauri-waiter");
        assert!(health.get("pluginBackend").is_some());
        assert!(health.get("pluginRead").is_some());
        assert!(health.get("pluginWrite").is_some());
        assert!(health.get("radicleAbi").is_some());
        assert!(health.get("radicleEnvSupported").is_some());
        assert!(health.get("radicleLoadOrderSupported").is_some());
        assert!(health.get("radicleLoadError").is_some());
        assert!(health.get("environmentLoaded").is_some());
        assert!(health["targets"].as_array().is_some());

        let unauth = client
            .post(format!("{base}/rpc"))
            .json(&json!({"target": "app", "method": "GetHealth", "args": []}))
            .send()
            .await
            .unwrap();
        assert_eq!(unauth.status(), StatusCode::UNAUTHORIZED);

        let ok: Value = client
            .post(format!("{base}/rpc"))
            .header("X-FO4IDE-Token", &token)
            .json(&json!({"target": "app", "method": "GetHealth", "args": []}))
            .send()
            .await
            .unwrap()
            .json()
            .await
            .unwrap();
        assert_eq!(ok["ok"], true);
        assert_eq!(ok["value"]["host"], "rust-tauri-waiter");
        assert_eq!(health["pluginBackend"], ok["value"]["pluginBackend"]);
        assert_eq!(health["radicleAbi"], ok["value"]["radicleAbi"]);
        assert_eq!(health["environmentLoaded"], ok["value"]["environmentLoaded"]);

        server.shutdown().await;
    }

    #[tokio::test]
    async fn static_responses_carry_a_content_security_policy() {
        let dir = tempdir().unwrap();
        std::fs::write(dir.path().join("index.html"), "<!doctype html>").unwrap();
        std::fs::write(dir.path().join("app.js"), "").unwrap();
        let server = start_http_server(
            HttpConfig {
                host: "127.0.0.1".to_string(),
                port: 0,
                token: generate_access_token(),
                web_root: Some(dir.path().to_path_buf()),
            },
            RpcDispatcher::new(),
            EventBus::default(),
        )
        .await
        .unwrap();

        let base = format!("http://127.0.0.1:{}", server.port());
        let client = reqwest::Client::builder().no_proxy().build().unwrap();
        for path in ["/", "/app.js", "/some/app/route"] {
            let resp = client.get(format!("{base}{path}")).send().await.unwrap();
            let csp = resp.headers().get("content-security-policy").expect(path);
            let csp = csp.to_str().unwrap();
            assert!(csp.starts_with("default-src 'self';"), "{path}: {csp}");
            assert!(csp.contains("connect-src 'self';"), "{path}: {csp}");
            assert!(!csp.contains("unsafe-eval"), "{path}: {csp}");
        }

        server.shutdown().await;
    }

    #[tokio::test]
    async fn health_returns_error_when_app_get_health_fails() {
        let token = generate_access_token();
        let server = start_http_server(
            HttpConfig {
                host: "127.0.0.1".to_string(),
                port: 0,
                token,
                web_root: None,
            },
            RpcDispatcher::new(),
            EventBus::default(),
        )
        .await
        .unwrap();

        let base = format!("http://127.0.0.1:{}", server.port());
        let client = reqwest::Client::builder().no_proxy().build().unwrap();
        let resp = client.get(format!("{base}/api/health")).send().await.unwrap();
        assert_eq!(resp.status(), StatusCode::INTERNAL_SERVER_ERROR);
        let body: Value = resp.json().await.unwrap();
        assert_eq!(body["ok"], false);
        assert!(body["error"].as_str().is_some_and(|s| !s.is_empty()));
        assert!(body["type"].as_str().is_some_and(|s| !s.is_empty()));

        server.shutdown().await;
    }
}
