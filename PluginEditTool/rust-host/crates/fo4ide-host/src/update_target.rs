//! `updater` RPC target: reports the installed build, checks GitHub Releases and installs an update.

use std::cmp::Ordering;
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, RwLock};

use serde_json::{json, Value};

use crate::{
    previs_target::dirty_sessions,
    rpc::{RpcError, RpcTarget},
    runtime::RadicleRuntime,
    settings::Settings,
    update_fetch::{self, Hop},
    update_install::{self, Offer, Staged},
    workspace_session::SessionStore,
};

const DEFAULT_REPOSITORY: &str = "G-A-R-D-E-N/Garden-Tools";
const NO_UPDATE_FEED: &str = "No update feed is available; check the Nexus page for new versions.";

pub(crate) struct UpdateTarget {
    settings: Arc<RwLock<Settings>>,
    radicle_abi: String,
    sessions: Arc<SessionStore>,
    state: Mutex<State>,
}

#[derive(Default)]
struct State {
    offer: Option<Offer>,
    staged: Option<Staged>,
}

fn require_windows() -> Result<(), RpcError> {
    if cfg!(windows) {
        return Ok(());
    }
    let message = "Installing updates is only supported on Windows. Download the release from GitHub.";
    Err(RpcError::new("UnsupportedPlatform", message))
}

impl UpdateTarget {
    pub(crate) fn new(runtime: &RadicleRuntime, settings: Arc<RwLock<Settings>>, sessions: Arc<SessionStore>) -> Self {
        let abi = runtime.library.as_ref().map(|library| library.abi_version().to_string());
        Self {
            settings,
            radicle_abi: abi.unwrap_or_default(),
            sessions,
            state: Mutex::default(),
        }
    }

    fn state(&self) -> MutexGuard<'_, State> {
        self.state.lock().unwrap_or_else(PoisonError::into_inner)
    }

    fn download(&self) -> Result<Value, RpcError> {
        require_windows()?;
        let offer = self.state().offer.clone().ok_or_else(|| {
            let message = "Check for updates first; the last check found no Windows update to download.";
            RpcError::new("NoUpdateAvailable", message)
        })?;
        let staged =
            update_install::download(&offer, |url| update_fetch::get_once(url, update_fetch::MAX_ASSET_BYTES))?;
        let out = json!({
            "stagedZipPath": staged.zip().to_string_lossy(),
            "sha256": staged.sha256,
            "version": staged.version,
        });
        self.state().staged = Some(staged);
        Ok(Value::String(out.to_string()))
    }

    fn apply(&self, force: bool) -> Result<Value, RpcError> {
        require_windows()?;
        let mut pending: Vec<String> = dirty_sessions(&self.sessions).into_iter().map(|(_, name)| name).collect();
        if !force && !pending.is_empty() {
            pending.sort();
            let message = format!("Unsaved plugin edits would be lost on restart: {}", pending.join(", "));
            return Err(RpcError::new("PluginHasPendingChanges", message));
        }
        let unavailable = || {
            let message = "Updates can only be installed into a packaged FO4IDE folder.";
            RpcError::new("InstallDirUnavailable", message)
        };
        let exe = std::env::current_exe().map_err(|_| unavailable())?;
        let install = update_install::install_dir(&exe).ok_or_else(unavailable)?;
        let mut state = self.state();
        let staged = state
            .staged
            .as_ref()
            .ok_or_else(|| RpcError::new("NothingStaged", "Download the update first."))?;
        update_install::apply(staged, install)?;
        *state = State::default();
        update_install::restart_after_reply(exe);
        let out = json!({
            "scheduled": true,
            "unsupported": false,
            "message": "Update installed. FO4IDE will restart shortly.",
        });
        Ok(Value::String(out.to_string()))
    }

    fn repository(&self, args: &[Value]) -> String {
        let requested = args
            .first()
            .and_then(|arg| arg.as_str().or_else(|| arg.get("repository")?.as_str()))
            .map(str::trim)
            .unwrap_or_default();
        if !requested.is_empty() {
            return requested.to_string();
        }
        let saved = self
            .settings
            .read()
            .map(|settings| settings.update_repository.trim().to_string())
            .unwrap_or_default();
        if saved.is_empty() {
            DEFAULT_REPOSITORY.to_string()
        } else {
            saved
        }
    }

    fn installed(&self) -> BuildInfo {
        let text = std::env::current_exe()
            .ok()
            .and_then(|exe| std::fs::read_to_string(exe.parent()?.join("build-info.txt")).ok())
            .unwrap_or_default();
        parse_build_info(&text, &self.radicle_abi)
    }
}

impl RpcTarget for UpdateTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "GetInstalledInfo" => {
                let installed = self.installed();
                let info = json!({
                    "currentVersion": installed.version,
                    "currentCommit": installed.commit,
                    "radicleAbi": installed.radicle_abi,
                });
                Ok(Value::String(info.to_string()))
            }
            "CheckForUpdates" => {
                let get = |url: &str| update_fetch::get_once(url, update_fetch::MAX_API_BYTES);
                let (report, offer) = check(&self.repository(args), &self.installed(), get)?;
                self.state().offer = offer;
                Ok(report)
            }
            // Constraint: no URL or path from the caller is used by either call.
            "DownloadAndVerifyUpdate" => self.download(),
            "ApplyUpdateAndRestart" => self.apply(args.get(1).and_then(Value::as_bool).unwrap_or(false)),
            _ => Err(RpcError::unknown_method("updater", method)),
        }
    }
}

pub(crate) struct BuildInfo {
    pub version: String,
    pub commit: String,
    pub radicle_abi: String,
}

pub(crate) fn parse_build_info(text: &str, fallback_abi: &str) -> BuildInfo {
    let field = |wanted: &str| {
        text.lines()
            .filter_map(|line| line.split_once('='))
            .filter(|(key, _)| key.trim() == wanted)
            .map(|(_, value)| value.trim())
            .last()
            .unwrap_or_default()
    };
    let or = |value: &str, fallback: &str| {
        let known = !value.is_empty() && value != "unknown";
        if known { value } else { fallback }.to_string()
    };
    BuildInfo {
        version: or(field("version"), env!("CARGO_PKG_VERSION")),
        commit: or(field("commit"), "unknown"),
        radicle_abi: or(field("radicle_abi"), fallback_abi),
    }
}

fn is_valid_repository(repo: &str) -> bool {
    let two_parts = repo
        .split_once('/')
        .is_some_and(|(owner, name)| !owner.is_empty() && !name.is_empty() && !name.contains('/'));
    two_parts
        && !repo.contains("..")
        && repo.chars().all(|c| c.is_ascii_alphanumeric() || "-_./".contains(c))
}

pub(crate) fn check(
    repo: &str,
    installed: &BuildInfo,
    get: impl FnMut(&str) -> Result<Hop, RpcError>,
) -> Result<(Value, Option<Offer>), RpcError> {
    if !is_valid_repository(repo) {
        let message = format!("Invalid GitHub repository setting: {repo}");
        return Err(RpcError::new("InvalidRepository", message));
    }
    let url = format!("https://api.github.com/repos/{repo}/releases?per_page=100");
    let response = update_fetch::follow(&url, update_fetch::is_allowed_api_url, get)?;
    let no_feed = || RpcError::new("NoUpdateFeed", NO_UPDATE_FEED);
    match response.status {
        200 => {}
        404 => return Err(no_feed()),
        status => {
            let message = format!("GitHub Releases API returned HTTP {status}");
            return Err(RpcError::new("HttpError", message));
        }
    }
    let releases: Value = serde_json::from_slice(&response.body)
        .map_err(|e| RpcError::new("ParseError", format!("Invalid GitHub Releases JSON: {e}")))?;
    let releases = releases.as_array().ok_or_else(|| {
        RpcError::new("ParseError", "GitHub Releases API response was not a JSON array")
    })?;
    if releases.is_empty() {
        return Err(no_feed());
    }
    let best = releases.iter().filter_map(candidate).reduce(|best, next| {
        let better = (next.prefixed && !best.prefixed)
            || (next.prefixed == best.prefixed && best.version < next.version);
        if better {
            next
        } else {
            best
        }
    });
    let digest = best.as_ref().map(|best| best.zip_digest.to_string()).unwrap_or_default();
    let report = report(repo, installed, best);
    let field = |key: &str| text(&report, key).to_string();
    let version = field("latestVersion");
    let names = [windows_zip(&version), format!("FO4RecordEditor-{version}.zip")];
    let offered = report["updateAvailable"] == true && names.contains(&field("assetName"));
    let offer = offered.then(|| Offer {
        asset_url: field("assetUrl"),
        metadata_url: field("metadataUrl"),
        version,
        digest,
    });
    Ok((Value::String(report.to_string()), offer))
}

fn windows_zip(version: &str) -> String {
    format!("FO4IDE-{version}-windows-x64.zip")
}

struct Candidate<'a> {
    release: &'a Value,
    version: SemVer,
    prefixed: bool,
    zip_name: &'a str,
    zip_url: &'a str,
    zip_digest: &'a str,
    metadata_url: &'a str,
}

fn text<'a>(value: &'a Value, key: &str) -> &'a str {
    value.get(key).and_then(Value::as_str).unwrap_or_default()
}

fn candidate(release: &Value) -> Option<Candidate<'_>> {
    if !release.is_object() || release["draft"].as_bool().unwrap_or(false) {
        return None;
    }
    let tag = text(release, "tag_name");
    let mut found = Candidate {
        release,
        version: SemVer::parse(tag)?,
        prefixed: tag.starts_with("fo4ide-v"),
        zip_name: "",
        zip_url: "",
        zip_digest: "",
        metadata_url: "",
    };
    let wanted = windows_zip(tag.strip_prefix("fo4ide-v").unwrap_or(tag));
    for asset in release["assets"].as_array().into_iter().flatten() {
        let name = text(asset, "name");
        let url = text(asset, "browser_download_url");
        if name == "release-metadata.txt" {
            found.metadata_url = url;
        } else if name.ends_with(".zip")
            && found.zip_name != wanted
            && (found.zip_name.is_empty() || name == wanted || name.starts_with("FO4RecordEditor-"))
        {
            found.zip_name = name;
            found.zip_url = url;
            found.zip_digest = text(asset, "digest");
        }
    }
    (found.prefixed || !found.zip_name.is_empty()).then_some(found)
}

fn report(repo: &str, installed: &BuildInfo, best: Option<Candidate<'_>>) -> Value {
    let mut out = json!({
        "currentVersion": installed.version,
        "latestVersion": installed.version,
        "updateAvailable": false,
        "releaseUrl": "",
        "releaseNotes": "",
        "assetName": "",
        "assetUrl": "",
        "metadataUrl": "",
        "radicleAbi": installed.radicle_abi,
        "currentCommit": installed.commit,
        "repository": repo,
    });
    let Some(best) = best else {
        return out;
    };
    let tag = text(best.release, "tag_name");
    let latest = tag
        .strip_prefix("fo4ide-v")
        .or_else(|| tag.strip_prefix(['v', 'V']))
        .unwrap_or(tag);
    let available = match SemVer::parse(&installed.version) {
        Some(current) => current < best.version,
        None => !latest.is_empty() && latest != installed.version,
    };
    out["latestVersion"] = latest.into();
    out["updateAvailable"] = available.into();
    out["releaseUrl"] = text(best.release, "html_url").into();
    out["releaseNotes"] = text(best.release, "body").into();
    out["assetName"] = best.zip_name.into();
    out["assetUrl"] = best.zip_url.into();
    out["metadataUrl"] = best.metadata_url.into();
    out
}

#[derive(Debug, PartialEq, Eq)]
pub(crate) struct SemVer {
    core: [i32; 3],
    pre: Vec<String>,
}

fn all_digits(text: &str) -> bool {
    text.bytes().all(|byte| byte.is_ascii_digit())
}

fn number(text: &str) -> Option<i32> {
    all_digits(text).then(|| text.parse().ok()).flatten()
}

fn identifier(text: &str) -> Option<String> {
    let valid = !text.is_empty() && text.chars().all(|c| c.is_ascii_alphanumeric() || c == '-');
    valid.then(|| text.to_string())
}

fn compare_identifiers(a: &str, b: &str) -> Ordering {
    match (all_digits(a), all_digits(b)) {
        (true, true) => {
            let (a, b) = (a.trim_start_matches('0'), b.trim_start_matches('0'));
            a.len().cmp(&b.len()).then_with(|| a.cmp(b))
        }
        (true, false) => Ordering::Less,
        (false, true) => Ordering::Greater,
        (false, false) => a.cmp(b),
    }
}

impl SemVer {
    pub(crate) fn parse(text: &str) -> Option<Self> {
        let text = text.trim();
        let text = ["fo4ide-v", "fo4ide-V", "fo4ide-", "v", "V"]
            .iter()
            .find_map(|prefix| text.strip_prefix(prefix))
            .unwrap_or(text);
        let text = text.split('+').next().unwrap_or_default();
        let (core, pre) = match text.split_once('-') {
            Some((core, pre)) => (core, Some(pre)),
            None => (text, None),
        };
        let mut parts = core.split('.');
        let core = [number(parts.next()?)?, number(parts.next()?)?, number(parts.next()?)?];
        if parts.next().is_some() {
            return None;
        }
        let pre = match pre {
            Some(pre) => pre.split('.').map(identifier).collect::<Option<Vec<_>>>()?,
            None => Vec::new(),
        };
        Some(Self { core, pre })
    }
}

impl Ord for SemVer {
    fn cmp(&self, other: &Self) -> Ordering {
        self.core.cmp(&other.core).then_with(|| {
            if self.pre.is_empty() || other.pre.is_empty() {
                return self.pre.is_empty().cmp(&other.pre.is_empty());
            }
            self.pre
                .iter()
                .zip(&other.pre)
                .find(|(a, b)| a != b)
                .map_or_else(|| self.pre.len().cmp(&other.pre.len()), |(a, b)| compare_identifiers(a, b))
        })
    }
}

impl PartialOrd for SemVer {
    fn partial_cmp(&self, other: &Self) -> Option<Ordering> {
        Some(self.cmp(other))
    }
}

#[cfg(test)]
#[path = "update_tests.rs"]
mod tests;
