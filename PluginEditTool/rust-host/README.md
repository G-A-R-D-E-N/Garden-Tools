# FO4IDE Rust + Tauri v2 Desktop Host (`PluginEditTool/rust-host`)

Thin Rust "waiter" desktop host handling the OS/window/HTTP/RPC/MCP shell while keeping all Fallout 4 domain logic inside `radicle.dll` (`Radicle/include/fo4/c_api.h`) and serving the React + TypeScript + Vite + Tailwind UI (`PluginEditTool/rust-host/frontend/`).

## Workspace Crates

- **`crates/radicle-ffi`**: Dynamic loader (`libloading`) and safe RAII bindings over `radicle.dll` (`c_api.h`, `c_api_env.h`, `c_api_loadorder.h`), enforcing `RADICLE_ABI_MAJOR == 7`.
- **`crates/fo4ide-host`**: Headless waiter runtime & CLI binary providing:
  - Loopback HTTP server (`/api/health`, `/rpc`, `/events` SSE, static SPA serving for `PluginEditTool/rust-host/frontend/dist`) with `Host` header validation and constant-time `X-FO4IDE-Token` auth.
  - `app`, `appInterop`, and `settings` RPC targets (including OpenCode CLI/MCP configuration via `TestOpenCode`, `GetOpenCodeMcpConfig`, `WriteOpenCodeMcpConfig`).
  - `gui-endpoint.json` discovery file for `--attach`.
  - Stdio JSON-RPC 2.0 `--mcp` server (`protocolVersion: "2024-11-05"`) with `--attach[=PORT]`.
- **`crates/fo4ide-desktop`**: Tauri v2 native desktop shell (`tauri.conf.json`, `capabilities/default.json`) rendering through OS WebView2 (Windows) / WebKitGTK (Linux) — no Electron. Runs offline by default via Tauri v2 `custom-protocol` (embedded `frontend/dist`) and native Tauri IPC with no local HTTP server started; `--enable-loopback` (or `--port <N>`) is opt-in for MCP `--attach` workflows.

## Commands

```powershell
# Run tests across all workspace crates
cargo test --workspace

# Run clippy lints
cargo clippy --workspace --all-targets

# Build release desktop binary (run after `npm run build` in frontend/)
cargo build --release --workspace --features fo4ide-desktop/custom-protocol

# Run headless HTTP waiter serving PluginEditTool/rust-host/frontend/dist
cargo run -p fo4ide-host -- --port 0 --web-root frontend/dist

# Run stdio MCP server attached to a running GUI host
cargo run -p fo4ide-host -- --mcp --attach

# Print health JSON (including radicle.dll ABI detection)
cargo run -p fo4ide-host -- --print-health
```

See [MIGRATION.md](./MIGRATION.md) for the completed Radicle C ABI migration record.
