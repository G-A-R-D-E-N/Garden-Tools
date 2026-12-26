
use std::path::PathBuf;

use clap::Parser;

use crate::headless::HeadlessArgs;

#[derive(Debug, Clone, Parser)]
#[clap(
    name = "fo4ide-host",
    version,
    about = "Thin Rust desktop host waiter for FO4IDE (loopback HTTP/RPC/SSE + stdio MCP + Radicle C ABI)"
)]
pub struct Cli {
    #[arg(long, default_value = "127.0.0.1")]
    pub host: String,

    #[arg(long, default_value_t = 0)]
    pub port: u16,

    #[arg(long)]
    pub web_root: Option<PathBuf>,

    #[arg(long)]
    pub config_dir: Option<PathBuf>,

    #[arg(long, env = "RADICLE_DLL_PATH")]
    pub radicle_dll: Option<PathBuf>,

    #[arg(long)]
    pub token: Option<String>,

    #[arg(long)]
    pub mcp: bool,

    /// Serve the Papyrus Language Server Protocol over stdio for external editors.
    #[arg(long)]
    pub papyrus_lsp: bool,

    /// Extra Papyrus import root for --papyrus-lsp; repeat for several.
    #[arg(long, value_name = "DIR")]
    pub papyrus_import: Vec<PathBuf>,

    #[arg(long, value_name = "PORT", num_args = 0..=1, default_missing_value = "0")]
    pub attach: Option<u16>,

    #[arg(long)]
    pub print_health: bool,

    /// Allow editing and saving plugins inside the game Data folder; official and Creation Club plugins stay read-only.
    #[arg(long)]
    pub allow_direct_saves: bool,

    /// Start the optional loopback HTTP/RPC bridge in fo4ide-desktop (for --attach); fo4ide-host always runs the loopback server.
    #[arg(long, default_value_t = false)]
    pub enable_loopback: bool,

    #[command(flatten)]
    pub headless: HeadlessArgs,
}

impl Cli {
    pub fn should_start_loopback(&self) -> bool {
        self.enable_loopback || self.port != 0
    }

    pub fn resolved_config_dir(&self) -> PathBuf {
        if let Some(dir) = &self.config_dir {
            return dir.clone();
        }
        default_config_dir()
    }

    pub fn resolved_web_root(&self) -> Option<PathBuf> {
        if let Some(root) = &self.web_root {
            return Some(root.clone());
        }
        if let Ok(exe) = std::env::current_exe() {
            if let Some(dir) = exe.parent() {
                let beside = dir.join("web").join("dist");
                if beside.is_dir() {
                    return Some(beside);
                }
            }
        }
        let relative = PathBuf::from("frontend/dist");
        if relative.is_dir() {
            return Some(relative);
        }
        None
    }
}

pub fn default_config_dir() -> PathBuf {
    #[cfg(target_os = "windows")]
    {
        if let Ok(appdata) = std::env::var("APPDATA") {
            if !appdata.is_empty() {
                return PathBuf::from(appdata).join("FO4RecordEditor");
            }
        }
    }
    #[cfg(not(target_os = "windows"))]
    {
        if let Ok(xdg) = std::env::var("XDG_CONFIG_HOME") {
            if !xdg.is_empty() {
                return PathBuf::from(xdg).join("FO4RecordEditor");
            }
        }
        if let Ok(home) = std::env::var("HOME") {
            if !home.is_empty() {
                return PathBuf::from(home).join(".config").join("FO4RecordEditor");
            }
        }
    }
    std::env::current_dir()
        .unwrap_or_else(|_| PathBuf::from("."))
        .join(".fo4ide")
}

#[cfg(test)]
mod tests {
    use clap::Parser;

    #[test]
    fn the_direct_saves_launch_argument_is_accepted() {
        let cli = super::Cli::try_parse_from(["fo4ide-host", "--allow-direct-saves"]).unwrap();
        assert!(cli.allow_direct_saves);
    }

    #[test]
    fn the_language_server_arguments_keep_every_import_root() {
        let cli = super::Cli::try_parse_from([
            "fo4ide-host",
            "--papyrus-lsp",
            "--papyrus-import",
            "a",
            "--papyrus-import",
            "b",
        ])
        .unwrap();
        assert!(cli.papyrus_lsp);
        assert_eq!(cli.papyrus_import.len(), 2);
    }

    #[test]
    fn each_headless_switch_parses_and_two_jobs_are_refused() {
        for (switch, mode) in [
            ("--check", "check"),
            ("--quick-auto-clean", "quick-auto-clean"),
            ("--generate-previs", "generate-previs"),
            ("--generate-precombined", "generate-previs"),
            ("--build-cdx", "build-cdx"),
            ("--compile-papyrus", "compile-papyrus"),
            ("--compress-psg", "compress-psg"),
        ] {
            let cli = super::Cli::try_parse_from(["fo4ide-host", switch, "A.esp"]).unwrap();
            assert_eq!(cli.headless.mode(), Some(mode), "{switch}");
        }
        for window in ["--vqsc", "--conflicts"] {
            let cli = super::Cli::try_parse_from(["fo4ide-host", window]).unwrap();
            assert!(cli.headless.vqsc);
            assert_eq!(cli.headless.mode(), None);
        }
        assert!(super::Cli::try_parse_from([
            "fo4ide-host",
            "--check",
            "A.esp",
            "--quick-auto-clean",
            "A.esp"
        ])
        .is_err());
    }
}
