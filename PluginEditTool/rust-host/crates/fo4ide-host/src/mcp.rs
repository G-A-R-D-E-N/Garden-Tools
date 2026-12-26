
use std::io::{BufRead, Write};
use std::path::Path;
use std::sync::Arc;

use serde_json::{json, Value};

use crate::endpoint::{gui_endpoint_path, read_gui_endpoint};
use crate::mcp_tools::all_domain_tools;
pub use crate::mcp_tools::ToolDefinition;
use crate::rpc::{RpcDispatcher, RpcError, RpcResponse, RpcTarget};

pub const PROTOCOL_VERSION: &str = "2024-11-05";

pub struct McpServer {
    dispatcher: RpcDispatcher,
    tools: Vec<ToolDefinition>,
}

impl McpServer {
    pub(crate) fn tool_list() -> Vec<ToolDefinition> {
        Self::with_default_tools(RpcDispatcher::new()).tools
    }

    pub fn with_default_tools(dispatcher: RpcDispatcher) -> Self {
        let tools = vec![
            ToolDefinition {
                name: "get_health".to_string(),
                description: "Inspect FO4IDE Rust host health and Radicle C ABI status".to_string(),
                target: "app".to_string(),
                method: "GetHealth".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "list_plugins".to_string(),
                description: "List loaded plugins from the active Radicle environment".to_string(),
                target: "appInterop".to_string(),
                method: "GetPlugins".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "get_mo2_status".to_string(),
                description: "Return loaded Mod Organizer 2 / environment status".to_string(),
                target: "appInterop".to_string(),
                method: "GetMo2Status".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "get_settings".to_string(),
                description: "Return redacted FO4IDE settings JSON".to_string(),
                target: "settings".to_string(),
                method: "GetSettings".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "get_opencode_mcp_config".to_string(),
                description: "Generate OpenCode opencode.json MCP server configuration for FO4IDE".to_string(),
                target: "settings".to_string(),
                method: "GetOpenCodeMcpConfig".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "write_opencode_mcp_config".to_string(),
                description: "Write or merge FO4IDE MCP configuration into the default opencode.json".to_string(),
                target: "settings".to_string(),
                method: "WriteOpenCodeMcpConfig".to_string(),
                arg_order: vec![],
                input_schema: json!({"type": "object", "properties": {}, "additionalProperties": false}),
            },
            ToolDefinition {
                name: "scan_broken_refs".to_string(),
                description: "Run Radicle check_errors across loaded plugins".to_string(),
                target: "appInterop".to_string(),
                method: "ScanBrokenRefs".to_string(),
                arg_order: vec!["plugin".to_string(), "limit".to_string()],
                input_schema: json!({
                    "type": "object",
                    "properties": {
                        "plugin": {"type": "string", "description": "Optional plugin filename filter"},
                        "limit": {"type": "integer", "minimum": 0, "description": "Maximum findings limit"}
                    },
                    "additionalProperties": false
                }),
            },
        ];
        let mut all_tools = tools;
        all_tools.extend(all_domain_tools());
        Self {
            dispatcher,
            tools: all_tools,
        }
    }

    pub fn handle_line(&self, line: &str) -> Option<String> {
        let root: Value = match serde_json::from_str(line) {
            Ok(val) => val,
            Err(_) => {
                return Some(
                    json_error(Value::Null, -32700, "Parse error".to_string()).to_string(),
                );
            }
        };
        let obj = root.as_object()?;
        let id = obj.get("id")?.clone();
        let method = obj.get("method").and_then(Value::as_str).unwrap_or("");

        let reply = match method {
            "initialize" => json_result(
                id,
                json!({
                    "protocolVersion": PROTOCOL_VERSION,
                    "capabilities": { "tools": {} },
                    "serverInfo": { "name": "fo4editor", "version": env!("CARGO_PKG_VERSION") }
                }),
            ),
            "tools/list" => {
                let defs: Vec<Value> = self.tools.iter().map(ToolDefinition::to_mcp_json).collect();
                json_result(id, json!({ "tools": defs }))
            }
            "tools/call" => self.handle_tool_call(id, obj.get("params")),
            "ping" => json_result(id, json!({})),
            other => json_error(id, -32601, format!("Method not found: {other}")),
        };
        Some(reply.to_string())
    }

    fn handle_tool_call(&self, id: Value, params: Option<&Value>) -> Value {
        let Some(params_obj) = params.and_then(Value::as_object) else {
            return json_error(id, -32602, "Invalid params".to_string());
        };
        let name = params_obj
            .get("name")
            .and_then(Value::as_str)
            .unwrap_or("");
        if name.is_empty() {
            return json_error(id, -32602, "Tool name is required".to_string());
        }
        let Some(tool) = self.tools.iter().find(|t| t.name == name) else {
            return json_result(
                id,
                json!({
                    "content": [{ "type": "text", "text": format!("Unknown MCP tool: {name}") }],
                    "isError": true
                }),
            );
        };
        let args = params_obj
            .get("arguments")
            .cloned()
            .unwrap_or_else(|| json!({}));
        let rpc_args = map_tool_arguments(tool, &args);
        let resp = self.dispatcher.invoke(&tool.target, &tool.method, &rpc_args);
        let (text, is_error) = format_rpc_tool_result(&tool.method, resp);
        json_result(
            id,
            json!({
                "content": tool_content(&tool.method, text, is_error),
                "isError": is_error
            }),
        )
    }

    pub fn run_stdio<R: BufRead, W: Write>(&self, reader: R, mut writer: W) -> std::io::Result<()> {
        for line_res in reader.lines() {
            let line = line_res?;
            if line.trim().is_empty() {
                continue;
            }
            if let Some(reply) = self.handle_line(&line) {
                writeln!(writer, "{reply}")?;
                writer.flush()?;
            }
        }
        Ok(())
    }
}

// Constraint: indices are RPC argument slots; no MCP client may set them.
fn locked_arguments(target: &str, method: &str) -> Vec<(usize, Value)> {
    let off = |slots: &[usize]| slots.iter().map(|slot| (*slot, json!(false))).collect::<Vec<_>>();
    match (target, method) {
        ("workspace", "SavePlugin") => vec![(1, json!(true)), (2, json!(false))],
        ("workspace", "ApplyRecordJson") => vec![(3, json!(0))],
        ("assets", "ExtractBa2File") => off(&[3, 4]),
        ("backend", "ImportModGroups" | "SetModGroups" | "ClosePlugin") => off(&[1]),
        ("backend", "ImportPluginText") => off(&[2]),
        ("backend", "CopyAsOverrideMany") => off(&[2, 3]),
        ("backend", "CopyAsOverride" | "CopyAsDisabledOverride" | "ResolveConflict") => off(&[3, 4]),
        ("backend", "DeepCopyAsOverride") => off(&[4, 6]),
        ("strings", "DiscardStringEdits") => off(&[2]),
        ("strings", "SaveStringTables") => off(&[2, 3]),
        ("strings", "ExportStrings") => vec![(5, json!(false)), (6, json!(true))],
        ("strings", "ImportStrings") => vec![(4, json!("merge"))],
        ("strings", "TranslationApply") => vec![(4, json!(true))],
        ("papyrus", "WriteScript") => off(&[2]),
        ("archive", "ExtractSelectedForMcp") => off(&[3, 4]),
        // Constraint: the last slot of Edit and Pack keeps the files they read inside the roots.
        ("archive", "Edit") => vec![(4, json!(false)), (5, json!(false)), (6, json!(true))],
        ("archive", "ExtractAllForMcp") => off(&[5, 6]),
        ("archive", "Pack") => vec![(5, json!(false)), (6, json!(false)), (8, json!(true))],
        // Constraint: the last slot of fomod Read and Validate keeps the mod folder inside the configured roots.
        ("fomod", "Read") => vec![(1, json!(true))],
        ("fomod", "Validate") => vec![(2, json!(true))],
        ("cell", "ExportWorldHeightmap") => vec![(3, json!(true))],
        ("graph", "CompileToPex") => vec![(1, json!(""))],
        ("settings", "WriteOpenCodeMcpConfig") => vec![(0, json!(""))],
        ("nif", "WeaponSheet") => off(&[4]),
        ("nif", "WeaponSave") => off(&[8]),
        _ => Vec::new(),
    }
}

// Constraint: these targets read a request object; no MCP client may set its overwrite guard.
fn lock_request_guards(target: &str, named: &mut [Value]) {
    if !matches!(target, "imageTools" | "modProject") {
        return;
    }
    let Some(slot) = named.first_mut() else {
        return;
    };
    if let Value::String(text) = slot {
        if let Ok(parsed @ Value::Object(_)) = serde_json::from_str(text) {
            *slot = parsed;
        }
    }
    if let Value::Object(request) = slot {
        request.remove("overwrite");
    }
}

fn map_tool_arguments(tool: &ToolDefinition, arguments: &Value) -> Vec<Value> {
    let mut named: Vec<Value> = match arguments {
        Value::Array(items) => items.iter().take(tool.arg_order.len()).cloned().collect(),
        Value::Object(obj) => tool
            .arg_order
            .iter()
            .map(|key| obj.get(key).cloned().unwrap_or(Value::Null))
            .collect(),
        _ => Vec::new(),
    };
    lock_request_guards(&tool.target, &mut named);
    let locked = locked_arguments(&tool.target, &tool.method);
    if locked.is_empty() {
        return named;
    }
    let last = locked.iter().map(|(slot, _)| slot + 1).max().unwrap_or(0);
    let total = last.max(tool.arg_order.len() + locked.len());
    let mut named = named.into_iter();
    (0..total)
        .map(|index| match locked.iter().find(|(slot, _)| *slot == index) {
            Some((_, value)) => value.clone(),
            None => named.next().unwrap_or(Value::Null),
        })
        .collect()
}

// Invariant: a sheet's base64 "png" leaves as an MCP image block, so it is never repeated as text.
fn tool_content(method: &str, text: String, is_error: bool) -> Value {
    if method == "WeaponSheet" && !is_error {
        if let Ok(Value::Object(mut reply)) = serde_json::from_str::<Value>(&text) {
            if let Some(Value::String(png)) = reply.remove("png") {
                return json!([
                    { "type": "image", "data": png, "mimeType": "image/png" },
                    { "type": "text", "text": Value::Object(reply).to_string() }
                ]);
            }
        }
    }
    json!([{ "type": "text", "text": text }])
}

fn format_rpc_tool_result(method: &str, response: RpcResponse) -> (String, bool) {
    match response {
        RpcResponse::Ok { value, .. } if method == "RunSync" => {
            let failure = value["status"] != "completed";
            (value.to_string(), failure)
        }
        RpcResponse::Ok { value: Value::String(s), .. } => {
            let json_err = s.starts_with('{')
                && serde_json::from_str::<Value>(&s)
                    .ok()
                    .and_then(|v| {
                        let obj = v.as_object()?;
                        Some(obj.get("error")?.is_string() && obj.get("type")?.is_string())
                    })
                    .unwrap_or(false);
            let failure = s.starts_with("Error:") || s.starts_with("ERR:") || s.starts_with("EXISTS:") || json_err;
            (s, failure)
        }
        RpcResponse::Ok { value: Value::Null, .. } => (String::new(), false),
        RpcResponse::Ok { value, .. } => (value.to_string(), false),
        RpcResponse::Err { error, r#type, .. } => {
            let prefix = if r#type.is_empty() {
                String::new()
            } else {
                format!("{type_name}: ", type_name = r#type)
            };
            (format!("{prefix}{error}"), true)
        }
    }
}

fn json_result(id: Value, value: Value) -> Value {
    json!({
        "jsonrpc": "2.0",
        "id": id,
        "result": value,
    })
}

fn json_error(id: Value, code: i64, message: String) -> Value {
    json!({
        "jsonrpc": "2.0",
        "id": id,
        "error": { "code": code, "message": message },
    })
}

#[derive(Debug, Clone)]
pub struct RemoteEndpoint {
    pub host: String,
    pub port: u16,
    pub token: String,
}

impl RemoteEndpoint {
    pub fn resolve(
        config_dir: &Path,
        explicit_port: u16,
        explicit_token: Option<&str>,
    ) -> Result<Self, String> {
        if explicit_port > 0 {
            let token = explicit_token
                .filter(|t| !t.is_empty())
                .ok_or_else(|| "--attach=<port> requires --token".to_string())?;
            return Ok(Self {
                host: "127.0.0.1".to_string(),
                port: explicit_port,
                token: token.to_string(),
            });
        }
        let ep = read_gui_endpoint(&gui_endpoint_path(config_dir)).map_err(|e| e.to_string())?;
        if !crate::endpoint::is_pid_alive(ep.pid) {
            return Err(format!(
                "gui-endpoint.json points to exited PID {}; launch fo4ide-desktop with --enable-loopback (or run fo4ide-host) before using --attach",
                ep.pid
            ));
        }
        Ok(Self {
            host: "127.0.0.1".to_string(),
            port: ep.port,
            token: explicit_token
                .filter(|t| !t.is_empty())
                .unwrap_or(&ep.token)
                .to_string(),
        })
    }
}

pub struct RemoteRpcTarget {
    endpoint: RemoteEndpoint,
    target_name: String,
    client: reqwest::Client,
    runtime: tokio::runtime::Handle,
}

impl RemoteRpcTarget {
    pub fn new(
        endpoint: RemoteEndpoint,
        target_name: String,
        client: reqwest::Client,
        runtime: tokio::runtime::Handle,
    ) -> Self {
        Self {
            endpoint,
            target_name,
            client,
            runtime,
        }
    }
}

impl RpcTarget for RemoteRpcTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let url = format!("http://{}:{}/rpc", self.endpoint.host, self.endpoint.port);
        let body = json!({
            "target": self.target_name,
            "method": method,
            "args": args,
        });
        let client = self.client.clone();
        let token = self.endpoint.token.clone();

        let resp = self.runtime.block_on(async move {
            client
                .post(url)
                .header("X-FO4IDE-Token", token)
                .header("X-FO4IDE-Client", "mcp")
                .json(&body)
                .send()
                .await
        });

        let http_resp = resp.map_err(|e| RpcError::new("AttachTransportError", e.to_string()))?;
        let parsed: RpcResponse = self
            .runtime
            .block_on(http_resp.json())
            .map_err(|e| RpcError::new("AttachDecodeError", e.to_string()))?;
        match parsed {
            RpcResponse::Ok { value, .. } => Ok(value),
            RpcResponse::Err { error, r#type, .. } => Err(RpcError::new(r#type, error)),
        }
    }
}

pub async fn attach_to_remote(endpoint: RemoteEndpoint) -> Result<RpcDispatcher, String> {
    let client = reqwest::Client::builder()
        .no_proxy()
        .build()
        .map_err(|e| format!("Failed to build loopback HTTP client: {e}"))?;
    let health_url = format!("http://{}:{}/api/health", endpoint.host, endpoint.port);
    let health: Value = client
        .get(&health_url)
        .send()
        .await
        .map_err(|e| format!("Failed to reach GUI host at {health_url}: {e}"))?
        .json()
        .await
        .map_err(|e| format!("Invalid /api/health JSON: {e}"))?;

    let targets = health
        .get("targets")
        .and_then(Value::as_array)
        .ok_or_else(|| "GUI /api/health returned no targets array".to_string())?;

    let handle = tokio::runtime::Handle::current();
    let dispatcher = RpcDispatcher::new();
    for item in targets {
        if let Some(name) = item.as_str() {
            let proxy = Arc::new(RemoteRpcTarget::new(
                endpoint.clone(),
                name.to_string(),
                client.clone(),
                handle.clone(),
            ));
            dispatcher
                .register_target(name, proxy)
                .map_err(|e| e.message)?;
        }
    }
    Ok(dispatcher)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::app_interop::{AppInteropTarget, AppTarget};
    use crate::records_target::RecordsTarget;
    use crate::runtime::RadicleRuntime;
    use crate::settings::{Settings, SettingsStore, SettingsTarget};
    use std::path::PathBuf;
    use std::sync::RwLock;
    use tempfile::tempdir;

    #[test]
    fn mcp_stdio_initialize_list_and_call() {
        let dir = tempdir().unwrap();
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
            .register_target("records", Arc::new(RecordsTarget::new(runtime.clone())))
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

        let server = McpServer::with_default_tools(dispatcher);
        let init: Value = serde_json::from_str(
            &server
                .handle_line(r#"{"jsonrpc":"2.0","id":1,"method":"initialize"}"#)
                .unwrap(),
        )
        .unwrap();
        assert_eq!(init["result"]["protocolVersion"], PROTOCOL_VERSION);

        let list: Value = serde_json::from_str(
            &server
                .handle_line(r#"{"jsonrpc":"2.0","id":2,"method":"tools/list"}"#)
                .unwrap(),
        )
        .unwrap();
        let tools = list["result"]["tools"].as_array().unwrap();
        assert!(tools.len() >= 13);
        let names: Vec<&str> = tools
            .iter()
            .filter_map(|t| t.get("name").and_then(Value::as_str))
            .collect();
        assert!(names.contains(&"search_records"));
        assert!(names.contains(&"get_record_json"));
        assert!(names.contains(&"scan_conflicts"));
        assert!(names.contains(&"list_quests"));
        assert!(names.contains(&"get_quest_structure"));
        assert!(names.contains(&"compile_papyrus"));
        assert!(names.contains(&"get_nif_preview_mesh"));
        assert!(names.contains(&"get_dds_preview_info"));
        assert!(names.contains(&"preview_weapon_alignment"));
        assert!(names.contains(&"save_weapon_alignment"));
        assert!(names.contains(&"find_weapon_animations"));
        assert!(names.contains(&"check_weapon_clipping"));
        assert!(names.contains(&"render_weapon_contact_sheet"));

        let reply = r#"{"png":"iVBORw==","width":1472}"#.to_string();
        let content = tool_content("WeaponSheet", reply.clone(), false);
        assert_eq!(content[0], json!({"type": "image", "data": "iVBORw==", "mimeType": "image/png"}));
        assert_eq!(content[1]["text"], json!(r#"{"width":1472}"#));
        assert_eq!(tool_content("WeaponReport", reply.clone(), false)[0]["text"], json!(reply));
        assert!(names.contains(&"open_plugin"));
        assert!(names.contains(&"edit_record_json"));
        assert!(names.contains(&"undo_plugin_edit"));
        assert!(names.contains(&"redo_plugin_edit"));
        assert!(names.contains(&"save_plugin"));

        let scan_tool = tools.iter().find(|t| t.get("name").and_then(Value::as_str) == Some("scan_broken_refs")).unwrap();
        let scan_schema = scan_tool.get("inputSchema").unwrap();
        assert!(scan_schema.pointer("/properties/plugin").is_some());
        assert!(scan_schema.pointer("/properties/limit").is_some());
        let scan_def = server.tools.iter().find(|t| t.name == "scan_broken_refs").unwrap();
        assert_eq!(map_tool_arguments(scan_def, &json!({})), vec![Value::Null, Value::Null]);
        assert_eq!(
            map_tool_arguments(scan_def, &json!({"plugin": "Mod.esp", "limit": 25})),
            vec![json!("Mod.esp"), json!(25)]
        );

        let call: Value = serde_json::from_str(
            &server
                .handle_line(
                    r#"{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"get_health","arguments":{}}}"#,
                )
                .unwrap(),
        )
        .unwrap();
        assert_eq!(call["result"]["isError"], false);

        let parse_err: Value = serde_json::from_str(&server.handle_line("{").unwrap()).unwrap();
        assert_eq!(parse_err["id"], Value::Null);
        assert_eq!(parse_err["error"]["code"], -32700);
        assert!(server
            .handle_line(r#"{"jsonrpc":"2.0","method":"notifications/initialized"}"#)
            .is_none());
    }

    #[derive(Default)]
    struct Recorder(std::sync::Mutex<Vec<Vec<Value>>>);

    impl RpcTarget for Recorder {
        fn invoke(&self, _method: &str, args: &[Value]) -> Result<Value, RpcError> {
            self.0.lock().unwrap().push(args.to_vec());
            Ok(Value::Null)
        }
    }

    fn sent_arguments(tool: &str, target: &str, arguments: Value) -> Vec<Value> {
        let recorder = Arc::new(Recorder::default());
        let dispatcher = RpcDispatcher::new();
        dispatcher.register_target(target, recorder.clone()).unwrap();
        let request = json!({
            "jsonrpc": "2.0",
            "id": 1,
            "method": "tools/call",
            "params": { "name": tool, "arguments": arguments }
        });
        McpServer::with_default_tools(dispatcher)
            .handle_line(&request.to_string())
            .unwrap();
        let mut calls = recorder.0.lock().unwrap();
        assert_eq!(calls.len(), 1);
        calls.remove(0)
    }

    #[test]
    fn save_plugin_guards_are_fixed_for_array_and_object_arguments() {
        let sent = |arguments| sent_arguments("save_plugin", "workspace", arguments);
        let safe = vec![json!("Mod.esp"), json!(true), json!(false)];
        assert_eq!(sent(json!(["Mod.esp", true, true])), safe);
        assert_eq!(sent(json!(["Mod.esp", false, true, true])), safe);
        assert_eq!(
            sent(json!({"pluginPath": "Mod.esp", "overwrite": false, "allowOverride": true, "force": true})),
            safe
        );
        let unnamed = vec![Value::Null, json!(true), json!(false)];
        assert_eq!(sent(json!([])), unnamed);
        assert_eq!(sent(json!("Mod.esp")), unnamed);
    }

    #[test]
    fn extract_ba2_file_guards_are_fixed_for_array_and_object_arguments() {
        let sent = |arguments| sent_arguments("extract_ba2_file", "assets", arguments);
        let safe = vec![json!("a.ba2"), json!("x.dds"), json!("out"), json!(false), json!(false)];
        assert_eq!(sent(json!(["a.ba2", "x.dds", "out", true, true])), safe);
        assert_eq!(
            sent(json!({"archivePath": "a.ba2", "innerPath": "x.dds", "outputDir": "out", "overwrite": true, "allowOverride": true})),
            safe
        );
        assert_eq!(
            sent(json!(["a.ba2", "x.dds"])),
            vec![json!("a.ba2"), json!("x.dds"), Value::Null, json!(false), json!(false)]
        );
    }

    #[test]
    fn edit_record_json_import_options_are_fixed_for_array_and_object_arguments() {
        let sent = |arguments| sent_arguments("edit_record_json", "workspace", arguments);
        let safe = vec![json!("Mod.esp"), json!("{}"), json!("800:Mod.esp"), json!(0)];
        assert_eq!(sent(json!(["Mod.esp", "{}", "800:Mod.esp", 7])), safe);
        assert_eq!(
            sent(json!({"pluginPath": "Mod.esp", "recordJson": "{}", "formKey": "800:Mod.esp", "options": 7})),
            safe
        );
    }

    #[test]
    fn weapon_writes_keep_overwrite_off_and_later_arguments_in_their_slots() {
        let sheet = json!({"weapon": "a.nif", "output": "s.png", "overwrite": true});
        assert_eq!(sent_arguments("render_weapon_contact_sheet", "nif", sheet)[3..], [json!("s.png"), json!(false)]);
        let save = json!({"sourceHash": "h", "overwrite": true, "base": "b.hkx", "sources": {}});
        assert_eq!(
            sent_arguments("save_weapon_alignment", "nif", save)[7..],
            [json!("h"), json!(false), json!("b.hkx"), json!({})]
        );
    }

    #[test]
    fn no_tool_accepts_or_advertises_slots_beyond_its_arg_order() {
        let server = McpServer::with_default_tools(RpcDispatcher::new());
        for tool in &server.tools {
            for key in tool.input_schema["properties"].as_object().unwrap().keys() {
                assert!(tool.arg_order.contains(key), "{} advertises {key}", tool.name);
            }
            for key in &tool.arg_order {
                assert!(!["force", "allowOverride", "overwrite"].contains(&key.as_str()), "{}", tool.name);
            }
            let flood = vec![Value::Bool(true); 16];
            let named = flood[..tool.arg_order.len()].to_vec();
            assert_eq!(
                map_tool_arguments(tool, &Value::from(flood)),
                map_tool_arguments(tool, &Value::from(named)),
                "{}",
                tool.name
            );
        }
    }

    #[test]
    fn a_script_run_that_did_not_complete_is_an_error() {
        let failed = |status: &str| {
            format_rpc_tool_result("RunSync", RpcResponse::ok(json!({ "status": status }))).1
        };
        assert!(!failed("completed"));
        assert!(failed("failed"));
        assert!(failed("stopped"));
        let other = RpcResponse::ok(json!({ "status": "stopped" }));
        assert!(!format_rpc_tool_result("Poll", other).1);
    }

    #[test]
    fn cell_writes_send_the_client_session_id_to_the_slot_their_handler_reads() {
        let cases = [
            (1usize, "undo_cell_edit redo_cell_edit"),
            (2, "delete_placed_reference create_interior_cell create_worldspace delete_cell"),
            (
                3,
                "edit_placed_reference duplicate_placed_reference set_placed_references_persistent set_cell_properties \
                 set_cell_land set_world_properties paste_placed_references duplicate_interior_cell",
            ),
            (
                4,
                "move_cell_to_grid place_references import_settlement_blueprint create_navmesh set_navmesh_geometry \
                 generate_navmesh finalize_navmesh find_navmesh_cover set_navmesh_cover drop_navmesh_to_ground \
                 sink_navmesh delete_navmesh",
            ),
            (5, "place_reference create_placed_object cleanup_cell import_world_heightmap"),
            (8, "set_placed_reference_transform"),
        ];
        const READS: [&str; 2] = ["plan_cell_cleanup", "get_cell_edit_history"];
        let server = McpServer::with_default_tools(RpcDispatcher::new());
        let writes: std::collections::BTreeSet<&str> = server
            .tools
            .iter()
            .filter(|tool| tool.target == "cell" && tool.arg_order.iter().any(|key| key == "patch_plugin"))
            .map(|tool| tool.name.as_str())
            .filter(|name| !READS.contains(name))
            .collect();
        let covered: std::collections::BTreeSet<&str> =
            cases.iter().flat_map(|(_, tools)| tools.split_whitespace()).collect();
        assert_eq!(writes, covered);
        for (slot, tools) in cases {
            for tool in tools.split_whitespace() {
                let sent = sent_arguments(tool, "cell", json!({"sessionId": 41}));
                assert_eq!(sent.get(slot), Some(&json!(41)), "{tool}");
                assert_eq!(sent_arguments(tool, "cell", json!({}))[slot], Value::Null, "{tool}");
            }
        }
    }

    #[test]
    fn remote_endpoint_resolve_rejects_stale_pid_and_accepts_live_pid() {
        use crate::endpoint::{generate_access_token, write_gui_endpoint, GuiEndpoint};

        let dir = tempdir().unwrap();
        let file = gui_endpoint_path(dir.path());
        let token = generate_access_token();

        write_gui_endpoint(
            &file,
            &GuiEndpoint {
                pid: u32::MAX,
                port: 18080,
                token: token.clone(),
                instance: String::new(),
            },
        )
        .unwrap();
        let err = RemoteEndpoint::resolve(dir.path(), 0, None).unwrap_err();
        assert!(err.contains("exited PID"));

        write_gui_endpoint(
            &file,
            &GuiEndpoint {
                pid: std::process::id(),
                port: 18080,
                token: token.clone(),
                instance: String::new(),
            },
        )
        .unwrap();
        let resolved = RemoteEndpoint::resolve(dir.path(), 0, None).unwrap();
        assert_eq!(resolved.port, 18080);
        assert_eq!(resolved.token, token);
    }

    // Constraint: path prefixes under src of the files that hold each target's dispatch.
    const DISPATCH_SOURCES: &[(&str, &[&str])] = &[
        ("app", &["app_interop"]),
        ("appInterop", &["app_interop"]),
        ("archive", &["archive_"]),
        ("assets", &["assets_"]),
        (
            "backend",
            &[
                "backend_", "classic_", "dialogue_", "fragment_", "innr_", "mod_groups", "patch_", "plugin_",
                "reference_", "targets", "typed_records", "workspace_",
            ],
        ),
        ("cell", &["cell_"]),
        ("diagnostics", &["diagnostics_"]),
        ("fomod", &["fomod_"]),
        ("graph", &["graph_"]),
        ("imageTools", &["image_tools_target"]),
        ("modProject", &["mod_project_target"]),
        ("nexus", &["nexus_"]),
        ("nif", &["nif_target"]),
        ("papyrus", &["papyrus_"]),
        ("papyrusLog", &["plugin_reports"]),
        ("plugin", &["plugin_"]),
        ("preview", &["preview_"]),
        ("quest", &["quest_"]),
        ("records", &["records_"]),
        ("script", &["script_"]),
        ("settings", &["settings"]),
        ("strings", &["strings_target/"]),
        ("workspace", &["workspace_"]),
    ];

    fn crate_sources(dir: &Path, prefix: &str, out: &mut Vec<(String, String)>) {
        for entry in std::fs::read_dir(dir).unwrap() {
            let path = entry.unwrap().path();
            let name = format!("{prefix}{}", path.file_name().unwrap().to_string_lossy());
            if path.is_dir() {
                crate_sources(&path, &format!("{name}/"), out);
            } else if name.ends_with(".rs") && !name.ends_with("tests.rs") && !name.starts_with("mcp") {
                let text = std::fs::read_to_string(&path).unwrap();
                let code = text.split("mod tests {").next().unwrap_or_default().to_string();
                out.push((name, code));
            }
        }
    }

    #[test]
    fn every_tool_names_a_method_its_target_dispatches() {
        let mut sources = Vec::new();
        crate_sources(&Path::new(env!("CARGO_MANIFEST_DIR")).join("src"), "", &mut sources);
        let server = McpServer::with_default_tools(RpcDispatcher::new());
        for tool in &server.tools {
            let Some((_, prefixes)) = DISPATCH_SOURCES.iter().find(|(target, _)| *target == tool.target) else {
                panic!("{}: no dispatch sources for target {}", tool.name, tool.target);
            };
            let literal = format!("\"{}\"", tool.method);
            assert!(
                sources.iter().any(|(name, code)| {
                    prefixes.iter().any(|prefix| name.starts_with(prefix)) && code.contains(&literal)
                }),
                "{}: {}.{} is not dispatched",
                tool.name,
                tool.target,
                tool.method
            );
        }
    }

    // Regression: the navmesh tools catalogued their `params` object as a string.
    #[test]
    fn navmesh_tools_advertise_params_as_an_object() {
        let server = McpServer::with_default_tools(RpcDispatcher::new());
        let navmesh: Vec<_> = server
            .tools
            .iter()
            .filter(|tool| tool.target == "cell" && tool.arg_order.iter().any(|key| key == "params"))
            .collect();
        assert_eq!(navmesh.len(), 9);
        for tool in navmesh {
            assert_eq!(tool.input_schema["properties"]["params"]["type"], "object", "{}", tool.name);
        }
    }

    #[test]
    fn request_object_tools_drop_the_overwrite_guard() {
        let request = json!({"input": "a.dds", "output": "b.dds", "overwrite": true});
        let safe = vec![json!({"input": "a.dds", "output": "b.dds"})];
        for (tool, target) in [("image_process", "imageTools"), ("mod_project", "modProject")] {
            assert_eq!(sent_arguments(tool, target, json!({"request": request.clone()})), safe, "{tool}");
            assert_eq!(sent_arguments(tool, target, json!([request.to_string()])), safe, "{tool}");
        }
    }

    #[test]
    fn tool_names_are_unique_and_no_schema_advertises_a_guard_argument() {
        const GUARDS: [&str; 10] = [
            "force",
            "overwrite",
            "allowOverride",
            "allow_override",
            "allow_losing",
            "forceGameDataOverride",
            "recover",
            "discard",
            "replace",
            "fill_untranslated",
        ];
        let server = McpServer::with_default_tools(RpcDispatcher::new());
        let mut names = std::collections::HashSet::new();
        for tool in &server.tools {
            assert!(names.insert(tool.name.as_str()), "duplicate tool {}", tool.name);
            let properties = tool.input_schema["properties"].as_object().unwrap();
            for key in tool.arg_order.iter().chain(properties.keys()) {
                assert!(!GUARDS.contains(&key.as_str()), "{} advertises {key}", tool.name);
            }
        }
    }

    #[test]
    fn paged_tools_send_each_named_argument_to_the_slot_its_handler_reads() {
        // Constraint: each list is the handler's argument order, not the catalogue's.
        let cases: [(&str, &str, &[&str]); 8] = [
            ("list_records", "backend", &["signature", "filter", "limit", "offset"]),
            ("list_records_summary", "backend", &["plugin", "signature", "limit", "offset"]),
            ("list_plugin_worklist", "backend", &["plugin", "filter", "signature", "limit", "offset"]),
            ("strings_get", "strings", &["plugin", "language", "source", "filter", "offset", "limit"]),
            (
                "translation_collect",
                "strings",
                &["plugin", "source_language", "target_language", "filter", "state", "offset", "limit", "dictionary", "format"],
            ),
            ("get_navmesh_vertices", "cell", &["navmesh", "offset", "limit"]),
            ("get_navmesh_triangles", "cell", &["navmesh", "offset", "limit"]),
            ("audit_navmesh", "cell", &["world_or_cell", "offset", "limit"]),
        ];
        for (tool, target, names) in cases {
            let arguments = names.iter().map(|name| (name.to_string(), json!(name))).collect();
            let expected: Vec<Value> = names.iter().map(|name| json!(name)).collect();
            assert_eq!(sent_arguments(tool, target, Value::Object(arguments)), expected, "{tool}");
        }
    }

    #[test]
    fn guard_slots_reach_the_target_at_their_safe_values() {
        // Constraint: 7 is a client value passed through; F, T, M and E are locked slots.
        let cases = [
            ("import_mod_groups", "backend", "7F"),
            ("close_plugin", "backend", "7F"),
            ("set_mod_groups", "backend", "7F"),
            ("plugin_import_text", "backend", "77F"),
            ("copy_as_override_many", "backend", "77FF"),
            ("copy_as_override", "backend", "777FF"),
            ("copy_as_disabled_override", "backend", "777FF"),
            ("resolve_conflict", "backend", "777FF"),
            ("deep_copy_as_override", "backend", "7777F7F"),
            ("strings_discard", "strings", "77F"),
            ("strings_save", "strings", "77FF"),
            ("strings_export", "strings", "77777FT"),
            ("export_world_heightmap", "cell", "777T"),
            ("strings_import", "strings", "7777M"),
            ("translation_apply", "strings", "7777T7"),
            ("script_write_script", "papyrus", "77F"),
            ("archive_extract_selected", "archive", "777FF"),
            ("archive_edit", "archive", "7777FFT"),
            ("archive_extract_all", "archive", "77777FF"),
            ("archive_pack", "archive", "77777FF7T"),
            ("graph_compile_to_pex", "graph", "7E"),
            ("write_opencode_mcp_config", "settings", "E"),
            // Regression: fomod_read and fomod_validate reached their handlers without the confine flag.
            ("fomod_read", "fomod", "7T"),
            ("fomod_validate", "fomod", "77T"),
        ];
        for (tool, target, slots) in cases {
            let expected: Vec<Value> = slots
                .chars()
                .map(|slot| match slot {
                    'F' => json!(false),
                    'T' => json!(true),
                    'M' => json!("merge"),
                    'E' => json!(""),
                    _ => json!(7),
                })
                .collect();
            let sent = sent_arguments(tool, target, Value::from(vec![json!(7); 16]));
            assert_eq!(sent, expected, "{tool}");
        }
    }
}
