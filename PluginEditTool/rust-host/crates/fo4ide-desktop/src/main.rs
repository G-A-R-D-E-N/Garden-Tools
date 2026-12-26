#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::io;
use std::path::PathBuf;

use clap::Parser;
use fo4ide_host::cli::Cli;
use fo4ide_host::mcp::{attach_to_remote, McpServer, RemoteEndpoint};
use fo4ide_host::HostServices;
use tracing_subscriber::EnvFilter;

fn main() -> Result<(), Box<dyn std::error::Error>> {
    fo4ide_host::vst3_host::run_worker_if_requested();
    tracing_subscriber::fmt()
        .with_env_filter(EnvFilter::from_default_env())
        .with_writer(io::stderr)
        .init();

    let cli = Cli::parse();
    if cli.headless.mode().is_some() {
        std::process::exit(fo4ide_host::headless::run(&cli));
    }
    if cli.mcp {
        let rt = tokio::runtime::Runtime::new()?;
        return rt.block_on(run_mcp(&cli));
    }
    if cli.papyrus_lsp {
        let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-desktop"));
        let code = fo4ide_host::papyrus_lsp::run(
            &cli.resolved_config_dir(),
            cli.radicle_dll.as_deref(),
            &host_exe,
            &cli.papyrus_import,
            &mut io::stdin().lock(),
            &mut io::stdout().lock(),
        )?;
        std::process::exit(code);
    }
    if cli.print_health {
        let config_dir = cli.resolved_config_dir();
        let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-desktop"));
        let services = HostServices::build(config_dir, cli.radicle_dll.as_deref(), host_exe)?;
        println!("{}", serde_json::to_string_pretty(&services.runtime.health_json())?);
        return Ok(());
    }
    fo4ide_desktop_lib::run_desktop(cli)
}

async fn run_mcp(cli: &Cli) -> Result<(), Box<dyn std::error::Error>> {
    let config_dir = cli.resolved_config_dir();
    let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-desktop"));
    let dispatcher = if let Some(attach_port) = cli.attach {
        let endpoint = RemoteEndpoint::resolve(&config_dir, attach_port, cli.token.as_deref())?;
        attach_to_remote(endpoint).await?
    } else {
        HostServices::build(config_dir, cli.radicle_dll.as_deref(), host_exe)?.dispatcher
    };
    let mcp = McpServer::with_default_tools(dispatcher);
    tokio::task::spawn_blocking(move || {
        let stdin = io::stdin();
        let stdout = io::stdout();
        mcp.run_stdio(stdin.lock(), stdout.lock())
    })
    .await??;
    Ok(())
}
