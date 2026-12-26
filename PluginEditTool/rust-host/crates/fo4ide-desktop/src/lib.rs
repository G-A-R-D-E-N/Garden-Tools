
#[cfg(all(not(debug_assertions), not(feature = "custom-protocol")))]
compile_error!(
    "Release builds of fo4ide-desktop must enable the `custom-protocol` feature so the desktop app loads embedded frontend assets instead of http://localhost:5173."
);

mod dialogs;
mod external;
mod popout;

use std::path::PathBuf;
use std::sync::Arc;

use fo4ide_host::cli::Cli;
use fo4ide_host::endpoint::{
    generate_access_token, gui_endpoint_path, remove_gui_endpoint, write_gui_endpoint, GuiEndpoint,
};
use fo4ide_host::events::HostEvent;
use fo4ide_host::http::{start_http_server, HttpConfig};
use fo4ide_host::rpc::RpcResponse;
use fo4ide_host::HostServices;
use serde_json::{json, Value};
use tauri::{Emitter, Manager, State};
use tokio::sync::broadcast::{self, error::RecvError};

const HOST_EVENT: &str = "fo4ide-host-event";

fn forward_events(app: tauri::AppHandle, mut events: broadcast::Receiver<HostEvent>) {
    tauri::async_runtime::spawn(async move {
        loop {
            let payload = match events.recv().await {
                Ok(event) => event.to_json().to_string(),
                Err(RecvError::Lagged(_)) => {
                    json!({ "Type": "EventStreamReconnected" }).to_string()
                }
                Err(RecvError::Closed) => return,
            };
            let _ = app.emit(HOST_EVENT, payload);
        }
    });
}

pub struct DesktopState {
    pub services: HostServices,
    pub loopback_port: Option<u16>,
    pub access_token: Option<String>,
    pub endpoint_file: Option<PathBuf>,
    pub owner_pid: u32,
}

fn host_connection_json(loopback_port: Option<u16>, access_token: Option<&str>) -> Value {
    if let (Some(port), Some(token)) = (loopback_port, access_token) {
        json!({
            "mode": "tauri-ipc+loopback",
            "host": "127.0.0.1",
            "port": port,
            "token": token,
            "url": format!("http://127.0.0.1:{port}/#/?t={token}"),
        })
    } else {
        json!({
            "mode": "tauri-ipc",
            "host": null,
            "port": null,
            "token": null,
            "url": null,
        })
    }
}

#[tauri::command]
fn get_host_connection(state: State<'_, Arc<DesktopState>>) -> Value {
    host_connection_json(state.loopback_port, state.access_token.as_deref())
}

fn desktop_health_json(services: &HostServices, loopback_enabled: bool) -> Value {
    let mut health = services.runtime.health_json();
    if let Some(obj) = health.as_object_mut() {
        obj.insert("fileDialogsSupported".to_string(), Value::Bool(true));
        obj.insert(
            "transport".to_string(),
            Value::String(if loopback_enabled {
                "tauri-ipc+loopback".to_string()
            } else {
                "tauri-ipc".to_string()
            }),
        );
        obj.insert("loopbackServer".to_string(), Value::Bool(loopback_enabled));
    }
    health
}

#[tauri::command]
fn get_health(state: State<'_, Arc<DesktopState>>) -> Value {
    desktop_health_json(&state.services, state.loopback_port.is_some())
}

async fn dispatch_blocking(
    state: Arc<DesktopState>,
    target: String,
    method: String,
    args: Vec<Value>,
) -> RpcResponse {
    tauri::async_runtime::spawn_blocking(move || state.services.dispatcher.invoke(&target, &method, &args))
        .await
        .unwrap_or_else(|err| RpcResponse::err("TaskJoinError", format!("RPC worker panicked: {err}")))
}

#[tauri::command]
async fn rpc_invoke(
    state: State<'_, Arc<DesktopState>>,
    target: String,
    method: String,
    args: Option<Vec<Value>>,
) -> Result<RpcResponse, String> {
    Ok(dispatch_blocking(state.inner().clone(), target, method, args.unwrap_or_default()).await)
}

#[tauri::command]
async fn get_settings(state: State<'_, Arc<DesktopState>>) -> Result<RpcResponse, String> {
    Ok(dispatch_blocking(
        state.inner().clone(),
        "settings".to_string(),
        "GetSettings".to_string(),
        Vec::new(),
    )
    .await)
}

#[tauri::command]
async fn save_settings(
    state: State<'_, Arc<DesktopState>>,
    payload_json: String,
) -> Result<RpcResponse, String> {
    Ok(dispatch_blocking(
        state.inner().clone(),
        "settings".to_string(),
        "SaveSettings".to_string(),
        vec![Value::String(payload_json)],
    )
    .await)
}

#[tauri::command]
async fn get_opencode_mcp_config(state: State<'_, Arc<DesktopState>>) -> Result<RpcResponse, String> {
    Ok(dispatch_blocking(
        state.inner().clone(),
        "settings".to_string(),
        "GetOpenCodeMcpConfig".to_string(),
        Vec::new(),
    )
    .await)
}

#[tauri::command]
async fn write_opencode_mcp_config(
    state: State<'_, Arc<DesktopState>>,
    path: Option<String>,
) -> Result<RpcResponse, String> {
    let args = path.map(|p| vec![Value::String(p)]).unwrap_or_default();
    Ok(dispatch_blocking(
        state.inner().clone(),
        "settings".to_string(),
        "WriteOpenCodeMcpConfig".to_string(),
        args,
    )
    .await)
}

#[tauri::command]
async fn list_plugins(state: State<'_, Arc<DesktopState>>) -> Result<RpcResponse, String> {
    Ok(dispatch_blocking(
        state.inner().clone(),
        "appInterop".to_string(),
        "GetPlugins".to_string(),
        Vec::new(),
    )
    .await)
}

#[tauri::command]
async fn pick_folder(
    title: Option<String>,
    initial_dir: Option<String>,
) -> Result<Option<String>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        dialogs::run_native_folder_picker(title.as_deref(), initial_dir.as_deref())
    })
    .await
    .map_err(|err| format!("Folder picker worker panicked: {err}"))?
}

// Constraint: runs on every page load in every window; a pop-out's hash must be left alone.
const CONFLICTS_VIEW_SCRIPT: &str = "if (!location.hash && !sessionStorage.getItem('fo4ide.vqsc')) { \
    sessionStorage.setItem('fo4ide.vqsc', '1'); \
    history.replaceState(null, '', '#/main?view=conflicts'); }";

// The address is fixed here so this command can never make the host open anything else.
const INVITE_URL: &str = include_str!("../../../frontend/src/shell/community-invite.txt");

#[tauri::command]
async fn open_community_invite() -> Result<(), String> {
    tauri::async_runtime::spawn_blocking(|| external::open_in_browser(INVITE_URL.trim()))
        .await
        .map_err(|err| format!("Failed to open the browser: {err}"))?
}

pub fn run_desktop(cli: Cli) -> Result<(), Box<dyn std::error::Error>> {
    let config_dir = cli.resolved_config_dir();
    let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-desktop"));
    let services = HostServices::build_with_dialogs(
        config_dir.clone(),
        cli.radicle_dll.as_deref(),
        host_exe,
        std::sync::Arc::new(dialogs::NativeDialogs),
    )?;

    let pid = std::process::id();
    let (loopback_runtime_and_server, loopback_port, access_token, endpoint_file) =
        if cli.should_start_loopback() {
            let token = cli.token.clone().unwrap_or_else(generate_access_token);
            let web_root = cli.resolved_web_root();

            let runtime = tokio::runtime::Runtime::new()?;
            let server = runtime.block_on(start_http_server(
                HttpConfig {
                    host: cli.host.clone(),
                    port: cli.port,
                    token: token.clone(),
                    web_root,
                },
                services.dispatcher.clone(),
                services.events.clone(),
            ))?;

            let endpoint_file = gui_endpoint_path(&config_dir);
            write_gui_endpoint(
                &endpoint_file,
                &GuiEndpoint {
                    pid,
                    port: server.port(),
                    token: token.clone(),
                    instance: String::new(),
                },
            )?;

            let port = server.port();
            (
                Some((runtime, server)),
                Some(port),
                Some(token),
                Some(endpoint_file),
            )
        } else {
            (None, None, None, None)
        };

    let desktop_state = Arc::new(DesktopState {
        services,
        loopback_port,
        access_token,
        endpoint_file,
        owner_pid: pid,
    });

    let cleanup_state = desktop_state.clone();
    let events = desktop_state.services.events.subscribe();
    let mut builder = tauri::Builder::default();
    if cli.headless.vqsc {
        builder = builder.plugin(
            tauri::plugin::Builder::<tauri::Wry>::new("fo4ide-startup-view")
                .js_init_script(CONFLICTS_VIEW_SCRIPT)
                .build(),
        );
    }
    builder
        .manage(desktop_state)
        .invoke_handler(tauri::generate_handler![
            get_host_connection,
            get_health,
            rpc_invoke,
            get_settings,
            save_settings,
            get_opencode_mcp_config,
            write_opencode_mcp_config,
            list_plugins,
            pick_folder,
            open_community_invite,
        ])
        .setup(move |app| {
            external::build_main_window(app)?;
            if let Some(window) = app.get_webview_window("main") {
                let _ = window.set_title("FO4IDE");
            }
            forward_events(app.handle().clone(), events);
            Ok(())
        })
        .run(tauri::generate_context!())?;

    if let Some(ref endpoint_file) = cleanup_state.endpoint_file {
        remove_gui_endpoint(endpoint_file, cleanup_state.owner_pid);
    }
    if let Some((runtime, server)) = loopback_runtime_and_server {
        runtime.block_on(server.shutdown());
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use clap::Parser;
    use tempfile::tempdir;

    #[test]
    fn desktop_state_builds_and_dispatches_rpc() {
        let dir = tempdir().unwrap();
        let services =
            HostServices::build(dir.path().to_path_buf(), None, PathBuf::from("fo4ide-desktop"))
                .unwrap();
        let resp = services.dispatcher.invoke("app", "GetHealth", &[]);
        assert!(resp.is_ok());

        let oc = services
            .dispatcher
            .invoke("settings", "GetOpenCodeMcpConfig", &[]);
        assert!(oc.is_ok());

        let health = desktop_health_json(&services, false);
        assert_eq!(health["ok"], true);
        assert_eq!(health["fileDialogsSupported"], true);
        assert_eq!(health["transport"], "tauri-ipc");
        assert_eq!(health["loopbackServer"], false);
        assert!(health.get("pluginBackend").is_some());
        assert!(health.get("radicleAbi").is_some());

        let health_loopback = desktop_health_json(&services, true);
        assert_eq!(health_loopback["ok"], true);
        assert_eq!(health_loopback["fileDialogsSupported"], true);
        assert_eq!(health_loopback["transport"], "tauri-ipc+loopback");
        assert_eq!(health_loopback["loopbackServer"], true);
    }

    #[test]
    fn main_window_may_destroy_itself_so_the_close_guard_can_let_it_close() {
        let capability: Value =
            serde_json::from_str(include_str!("../capabilities/default.json")).unwrap();
        let permissions = capability["permissions"].as_array().unwrap();
        assert!(permissions.iter().any(|p| p == "core:window:allow-destroy"));
    }

    // Regression: the shared invite file changes or gains a byte order mark, and the host opens something else.
    #[test]
    fn the_host_opens_only_the_project_invite() {
        assert_eq!(INVITE_URL.trim(), "https://discord.gg/cGJWkWBfPC");
    }

    // Regression: an auto-created `main` window has no link handlers, and building it again fails startup.
    #[test]
    fn main_window_is_left_for_the_host_to_build() {
        let config: Value = serde_json::from_str(include_str!("../tauri.conf.json")).unwrap();
        assert_eq!(config["app"]["windows"][0]["label"], "main");
        assert_eq!(config["app"]["windows"][0]["create"], false);
    }

    #[test]
    fn cli_should_start_loopback_defaults_off_and_respects_flags() {
        let default_cli = Cli::try_parse_from(["fo4ide-desktop"]).unwrap();
        assert!(!default_cli.should_start_loopback());

        let enabled_cli = Cli::try_parse_from(["fo4ide-desktop", "--enable-loopback"]).unwrap();
        assert!(enabled_cli.should_start_loopback());

        let port_cli = Cli::try_parse_from(["fo4ide-desktop", "--port", "4242"]).unwrap();
        assert!(port_cli.should_start_loopback());
    }

    #[test]
    fn host_connection_json_formats_offline_and_loopback_modes() {
        let offline = host_connection_json(None, None);
        assert_eq!(offline["mode"], "tauri-ipc");
        assert_eq!(offline["host"], Value::Null);
        assert_eq!(offline["port"], Value::Null);
        assert_eq!(offline["token"], Value::Null);
        assert_eq!(offline["url"], Value::Null);

        let loopback = host_connection_json(Some(4242), Some("tok"));
        assert_eq!(loopback["mode"], "tauri-ipc+loopback");
        assert_eq!(loopback["host"], "127.0.0.1");
        assert_eq!(loopback["port"], 4242);
        assert_eq!(loopback["token"], "tok");
        assert_eq!(loopback["url"], "http://127.0.0.1:4242/#/?t=tok");
    }
}
