
use std::io;
use std::path::PathBuf;

use clap::Parser;
use fo4ide_host::cli::Cli;
use fo4ide_host::endpoint::{
    generate_access_token, gui_endpoint_path, remove_gui_endpoint, write_gui_endpoint, GuiEndpoint,
};
use fo4ide_host::http::{start_http_server, HttpConfig};
use fo4ide_host::mcp::{attach_to_remote, McpServer, RemoteEndpoint};
use fo4ide_host::HostServices;
use tracing_subscriber::EnvFilter;

#[tokio::main]
async fn main() -> Result<(), Box<dyn std::error::Error>> {
    fo4ide_host::vst3_host::run_worker_if_requested();
    tracing_subscriber::fmt()
        .with_env_filter(EnvFilter::from_default_env())
        .with_writer(io::stderr)
        .init();

    let cli = Cli::parse();
    let config_dir = cli.resolved_config_dir();
    let host_exe = std::env::current_exe().unwrap_or_else(|_| PathBuf::from("fo4ide-host"));

    if cli.headless.mode().is_some() {
        std::process::exit(fo4ide_host::headless::run(&cli));
    }
    if cli.mcp {
        return run_mcp_mode(&cli, config_dir, host_exe).await;
    }
    if cli.papyrus_lsp {
        let code = fo4ide_host::papyrus_lsp::run(
            &config_dir,
            cli.radicle_dll.as_deref(),
            &host_exe,
            &cli.papyrus_import,
            &mut io::stdin().lock(),
            &mut io::stdout().lock(),
        )?;
        std::process::exit(code);
    }

    let services = HostServices::build(config_dir.clone(), cli.radicle_dll.as_deref(), host_exe)?;
    if cli.print_health {
        println!("{}", serde_json::to_string_pretty(&services.runtime.health_json())?);
        return Ok(());
    }

    let web_root = cli.resolved_web_root();
    let view = if cli.headless.vqsc { "&view=conflicts" } else { "" };
    let token = cli.token.unwrap_or_else(generate_access_token);
    let server = start_http_server(
        HttpConfig {
            host: cli.host.clone(),
            port: cli.port,
            token: token.clone(),
            web_root,
        },
        services.dispatcher.clone(),
        services.events.clone(),
    )
    .await?;

    let endpoint_file = gui_endpoint_path(&config_dir);
    let pid = std::process::id();
    let ep = GuiEndpoint {
        pid,
        port: server.port(),
        token: token.clone(),
        instance: String::new(),
    };
    write_gui_endpoint(&endpoint_file, &ep)?;

    println!(
        "FO4IDE Rust host listening at http://{}:{}/#/main?t={}{view}",
        cli.host,
        server.port(),
        token
    );

    tokio::signal::ctrl_c().await?;
    remove_gui_endpoint(&endpoint_file, pid);
    server.shutdown().await;
    Ok(())
}

async fn run_mcp_mode(
    cli: &Cli,
    config_dir: PathBuf,
    host_exe: PathBuf,
) -> Result<(), Box<dyn std::error::Error>> {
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
