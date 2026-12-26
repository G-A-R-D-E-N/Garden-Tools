use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::{Arc, RwLock};

use serde_json::{json, Map, Value};

use crate::app_interop::{find_ccc_file, find_data_plugins_txt};
use crate::cell_target::geometry::discover_ba2_archives;
use crate::output_policy::OutputPolicy;
use crate::papyrus_target::PapyrusTarget;
use crate::plugin_tools::refuse_unsaved_in;
use crate::rpc::{string_arg, RpcError, RpcTarget};
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::strings_target::DEFAULT_LANGUAGE;
use crate::tool_util::{json_value_arg, radicle_err};
use crate::workspace_target::WorkspaceTarget;

const MAX_FINDINGS: usize = 500;
const UNPUBLISHED: [&str; 2] = ["deploy.json", "deploy-backup"];

pub struct ModProjectTarget {
    runtime: RadicleRuntime,
    settings: Arc<RwLock<Settings>>,
    policy: OutputPolicy,
    papyrus: PapyrusTarget,
    workspace: Option<Arc<WorkspaceTarget>>,
}

fn invalid(message: impl Into<String>) -> RpcError {
    RpcError::new("InvalidArguments", message)
}

fn parse(text: &str) -> Result<Value, RpcError> {
    serde_json::from_str(text)
        .map_err(|e| RpcError::new("ModProjectResponseInvalid", format!("Radicle returned invalid JSON: {e}")))
}

fn text_field<'a>(object: &'a Value, key: &str) -> &'a str {
    object.get(key).and_then(Value::as_str).unwrap_or_default().trim()
}

fn hide_userinfo(text: &str) -> String {
    let mut parts = text.split("://");
    let mut shown = parts.next().unwrap_or_default().to_string();
    for part in parts {
        let end = part
            .find(|c: char| c == '/' || c == '\'' || c == '"' || c.is_whitespace())
            .unwrap_or(part.len());
        let start = part[..end].rfind('@').map_or(0, |at| at + 1);
        shown.push_str("://");
        shown.push_str(&part[start..]);
    }
    shown
}

const PLAIN_GIT_KEYS: [&str; 24] = [
    "core.repositoryformatversion", "core.filemode", "core.bare", "core.logallrefupdates", "core.ignorecase",
    "core.precomposeunicode", "core.symlinks", "core.autocrlf", "core.eol", "core.safecrlf", "core.longpaths",
    "core.quotepath", "core.fscache", "user.name", "user.email", "user.signingkey", "commit.gpgsign", "tag.gpgsign",
    "pull.rebase", "pull.ff", "push.default", "push.autosetupremote", "extensions.objectformat",
    "extensions.partialclone",
];

// Constraint: branch.<name>.mergeoptions hands command line options to merge, so branch keys are listed too.
const PLAIN_BRANCH_NAMES: [&str; 7] =
    ["remote", "merge", "rebase", "pushremote", "description", "vscode-merge-base", "gh-merge-base"];

const PLAIN_REMOTE_NAMES: [&str; 7] =
    ["url", "pushurl", "fetch", "prune", "gh-resolved", "promisor", "partialclonefilter"];

fn is_plain_git_key(key: &str) -> bool {
    match key.split_once('.') {
        Some(("branch", rest)) => rest
            .rsplit_once('.')
            .is_some_and(|(_, name)| PLAIN_BRANCH_NAMES.contains(&name)),
        Some(("remote", rest)) => rest
            .rsplit_once('.')
            .is_some_and(|(_, name)| PLAIN_REMOTE_NAMES.contains(&name)),
        Some(("lfs", rest)) => {
            rest == "repositoryformatversion" || rest.ends_with(".access") || rest.ends_with(".locksverify")
        }
        _ => PLAIN_GIT_KEYS.contains(&key),
    }
}

// Constraint: a downloaded folder's .git/config can name programs git runs, so only plain keys are accepted.
fn refuse_foreign_config(root: &Path) -> Result<(), RpcError> {
    let keys = run_git(root, &["config", "--local", "--includes", "--name-only", "--list"])?;
    match keys.lines().find(|key| !is_plain_git_key(key)) {
        Some(key) => Err(RpcError::new(
            "GitConfigRefused",
            format!("this repository's .git/config sets {key}; FO4IDE will not run git with it"),
        )),
        None => Ok(()),
    }
}

// Constraint: git runs a nested repository's own config, ignored or not, so none may be on disk or in the index.
fn refuse_nested_repositories(root: &Path) -> Result<(), RpcError> {
    let tracked = run_git(root, &["ls-files", "--stage"])?;
    let nested = holds_nested_git(root)
        .map_err(|e| RpcError::new("GitRepositoryRefused", format!("could not check the mod folder: {e}")))?;
    if nested || tracked.lines().any(|line| line.starts_with("160000 ")) {
        return Err(RpcError::new(
            "GitRepositoryRefused",
            "this mod folder holds a nested git repository or submodule; FO4IDE will not run git with it",
        ));
    }
    Ok(())
}

fn holds_nested_git(root: &Path) -> std::io::Result<bool> {
    let mut folders = vec![root.to_path_buf()];
    while let Some(folder) = folders.pop() {
        for entry in std::fs::read_dir(&folder)? {
            let entry = entry?;
            if entry.file_name().eq_ignore_ascii_case(".git") {
                if folder != root {
                    return Ok(true);
                }
            } else if entry.file_type()?.is_dir() {
                folders.push(entry.path());
            }
        }
    }
    Ok(false)
}

// Constraint: the mod folder may be downloaded, so git must not run a monitor, hooks, a submodule or a local remote.
fn run_git(root: &Path, args: &[&str]) -> Result<String, RpcError> {
    let no_hooks = tempfile::tempdir()
        .map_err(|e| RpcError::new("GitUnavailable", format!("could not make an empty hooks folder: {e}")))?;
    let mut command = Command::new("git");
    command
        .arg("-C")
        .arg(root)
        .args(["-c", "core.fsmonitor=false", "-c", "submodule.recurse=false"])
        .args(["-c", "fetch.recurseSubmodules=false", "-c", "push.recurseSubmodules=no", "-c"])
        .arg(format!("core.hooksPath={}", no_hooks.path().display()))
        .args(args)
        .env_remove("GIT_DIR")
        .env_remove("GIT_WORK_TREE")
        .env_remove("GIT_INDEX_FILE")
        .env_remove("GIT_COMMON_DIR")
        .env_remove("GIT_OBJECT_DIRECTORY")
        .env_remove("GIT_ALTERNATE_OBJECT_DIRECTORIES")
        .env("GIT_TERMINAL_PROMPT", "0")
        .env("GIT_ALLOW_PROTOCOL", "https:http:ssh:git")
        .stdin(Stdio::null());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        command.creation_flags(0x0800_0000);
    }
    let output = command
        .output()
        .map_err(|e| RpcError::new("GitUnavailable", format!("could not run git: {e}")))?;
    let text = format!(
        "{}{}",
        String::from_utf8_lossy(&output.stdout),
        String::from_utf8_lossy(&output.stderr)
    );
    let text = hide_userinfo(text.trim_end());
    if !output.status.success() {
        return Err(RpcError::new("GitFailed", text));
    }
    Ok(text)
}

fn set_remote(root: &Path, url: &str) -> Result<String, RpcError> {
    if url.is_empty() || url.starts_with('-') {
        return Err(invalid("a remote URL is required"));
    }
    let exists = run_git(root, &["remote"])?.lines().any(|name| name == "origin");
    let verb = if exists { "set-url" } else { "add" };
    run_git(root, &["remote", verb, "origin", url])?;
    run_git(root, &["remote", "-v"])
}

fn commit(root: &Path, message: &str) -> Result<String, RpcError> {
    run_git(root, &["add", "--all", "--", "."])?;
    run_git(root, &["reset", "--quiet", "--", UNPUBLISHED[0], UNPUBLISHED[1]])?;
    run_git(root, &["commit", "-m", message])
}

fn push(root: &Path) -> Result<String, RpcError> {
    // Constraint: hooks are off, so git-lfs could not upload its files and only the pointers would be pushed.
    if run_git(root, &["grep", "--quiet", "filter=lfs", "HEAD", "--", "*.gitattributes"]).is_ok() {
        return Err(RpcError::new("GitLfsRepository", "this repository uses Git LFS; push it with git yourself"));
    }
    if run_git(root, &["rev-parse", "--abbrev-ref", "@{upstream}"]).is_ok() {
        run_git(root, &["push"])
    } else {
        run_git(root, &["push", "--set-upstream", "origin", "HEAD"])
    }
}

impl ModProjectTarget {
    pub fn new(runtime: RadicleRuntime, settings: Arc<RwLock<Settings>>) -> Self {
        Self {
            runtime: runtime.clone(),
            settings: settings.clone(),
            policy: OutputPolicy::new(runtime.clone(), settings.clone()),
            papyrus: PapyrusTarget::new(runtime, settings),
            workspace: None,
        }
    }

    pub fn with_workspace(mut self, workspace: Arc<WorkspaceTarget>) -> Self {
        self.workspace = Some(workspace);
        self
    }

    fn add_override(&self, mut request: Map<String, Value>) -> Result<Value, RpcError> {
        let source = request
            .get("sourcePlugin")
            .and_then(Value::as_str)
            .unwrap_or_default()
            .trim()
            .to_string();
        if source.is_empty() {
            return Err(invalid("sourcePlugin (the plugin that holds the record) is required"));
        }
        let Some(workspace) = &self.workspace else {
            return Err(RpcError::new("WorkspaceUnavailable", "no plugin workspace to read the record from"));
        };
        let path = workspace.resolve_plugin_path(&source)?;
        let filename = WorkspaceTarget::plugin_filename(&path);
        refuse_unsaved_in(workspace, |_| vec![filename])?;
        let folder = path.parent().map(Path::to_path_buf).unwrap_or_default();
        let mut roots = vec![folder.clone()];
        roots.extend(self.policy.active_game_data_dir().filter(|data| *data != folder));
        let archives = discover_ba2_archives(self.policy.require_radicle()?, &roots)
            .map_err(|e| RpcError::new("AssetStackFailed", e.to_string()))?;
        request.insert("from".to_string(), json!(path));
        request.insert("assetRoots".to_string(), json!(roots));
        request.insert("archives".to_string(), json!(archives));
        request.insert("language".to_string(), json!(DEFAULT_LANGUAGE));
        self.radicle(&request)
    }

    fn radicle(&self, request: &Map<String, Value>) -> Result<Value, RpcError> {
        let text = self
            .policy
            .require_radicle()?
            .mod_project_run(&Value::Object(request.clone()).to_string())
            .map_err(|e| radicle_err("ModProjectFailed", e))?;
        parse(&text)
    }

    fn guard_folder(&self, folder: &str) -> Result<(), RpcError> {
        let folder = Path::new(folder);
        if !folder.is_absolute() {
            return Err(invalid("the folder must be an absolute path"));
        }
        self.policy.ensure_inside_roots(folder)?;
        self.policy.check_write_guard(folder, false)?;
        Ok(())
    }

    /// Constraint: plugins.txt lives outside the output roots, so only that file name is writable here.
    fn guard_plugins_list(&self, list: &str) -> Result<(), RpcError> {
        let path = Path::new(list);
        let named = path
            .file_name()
            .is_some_and(|name| name.eq_ignore_ascii_case("plugins.txt"));
        if !path.is_absolute() || !named {
            return Err(invalid("enabling a plugin needs the full path of plugins.txt"));
        }
        self.policy.check_write_guard(path, false)?;
        Ok(())
    }

    fn guard_previous_deployment(&self, request: &Map<String, Value>) -> Result<(), RpcError> {
        let mut describe = request.clone();
        describe.insert("action".to_string(), json!("describe"));
        let deployed = self.radicle(&describe)?;
        let deployed_to = text_field(&deployed, "deployedTo");
        if !deployed_to.is_empty() {
            self.guard_folder(deployed_to)?;
        }
        let list = text_field(&deployed, "pluginsList");
        if !list.is_empty() {
            self.guard_plugins_list(list)?;
        }
        Ok(())
    }

    /// Empty under MO2, whose list belongs to a profile the user has to name.
    fn default_plugins_list(&self) -> String {
        let loaded_mo2 = !self
            .runtime
            .env_state
            .read()
            .expect("env_state lock poisoned")
            .instance_path
            .trim()
            .is_empty();
        let configured_mo2 = !self
            .settings
            .read()
            .expect("settings lock poisoned")
            .mo2_instance_path
            .trim()
            .is_empty();
        if loaded_mo2 || configured_mo2 {
            return String::new();
        }
        self.policy
            .active_game_data_dir()
            .and_then(|data| find_data_plugins_txt(&data, find_ccc_file(&data).as_deref()))
            .map(|path| path.to_string_lossy().into_owned())
            .unwrap_or_default()
    }

    fn run(&self, args: &[Value]) -> Result<Value, RpcError> {
        let Value::Object(mut request) = json_value_arg(args, 0)? else {
            return Err(invalid("request must be a JSON object"));
        };
        let field = |key: &str| {
            request
                .get(key)
                .and_then(Value::as_str)
                .unwrap_or_default()
                .trim()
                .to_string()
        };
        let (action, root, target) = (field("action"), field("root"), field("target"));
        if root.is_empty() {
            return Err(invalid("root (the mod folder) is required"));
        }
        let dry_run = request.get("dryRun").and_then(Value::as_bool).unwrap_or(true);
        request.insert("dryRun".to_string(), json!(dry_run));
        // Invariant: Radicle must receive the same paths the guards check.
        request.insert("root".to_string(), json!(root));
        if request.contains_key("target") {
            request.insert("target".to_string(), json!(target));
        }
        if !dry_run && action != "describe" {
            self.guard_folder(&root)?;
        }
        match action.as_str() {
            "create" | "describe" | "build" | "pack" => self.radicle(&request),
            "compile" => self.compile(request, dry_run),
            "override" => self.add_override(request),
            "deploy" => {
                if !dry_run {
                    self.guard_folder(&target)?;
                    self.guard_previous_deployment(&request)?;
                }
                if request.get("enable").and_then(Value::as_bool).unwrap_or(false) {
                    let mut list = request
                        .get("pluginsList")
                        .and_then(Value::as_str)
                        .unwrap_or_default()
                        .trim()
                        .to_string();
                    if list.is_empty() {
                        list = self.default_plugins_list();
                    }
                    if !dry_run {
                        self.guard_plugins_list(&list)?;
                    }
                    request.insert("pluginsList".to_string(), json!(list));
                }
                self.radicle(&request)
            }
            "undeploy" => {
                if !dry_run {
                    self.guard_previous_deployment(&request)?;
                }
                self.radicle(&request)
            }
            _ => Err(invalid(format!("unknown mod action: {action}"))),
        }
    }

    fn compile(&self, mut request: Map<String, Value>, dry_run: bool) -> Result<Value, RpcError> {
        request.insert("action".to_string(), json!("scripts"));
        let mut report = self.radicle(&request)?;
        let has_scripts = report["scripts"].as_array().is_some_and(|scripts| !scripts.is_empty());
        if dry_run || !has_scripts {
            return Ok(report);
        }
        let source = text_field(&report, "scriptSourceDir").to_string();
        let output = text_field(&report, "scriptOutputDir").to_string();
        let compiled = self
            .papyrus
            .compile_script(&[json!(source), json!(output), json!(source)])?;
        report["compileReport"] = compiled;
        Ok(report)
    }

    fn defaults(&self) -> Result<Value, RpcError> {
        let target = self
            .policy
            .active_game_data_dir()
            .map(|dir| dir.to_string_lossy().into_owned())
            .unwrap_or_default();
        Ok(json!({ "deployTarget": target, "pluginsList": self.default_plugins_list() }))
    }

    fn validate(&self, args: &[Value]) -> Result<Value, RpcError> {
        let source = string_arg(args, 0).trim();
        if source.is_empty() {
            return Err(invalid("source folder is required"));
        }
        let source = PathBuf::from(source);
        let mut masters = Vec::new();
        if let Some(root) = source.parent().and_then(Path::parent) {
            let built = root.join("build").join("plugins");
            if built.is_dir() {
                masters.push(built);
            }
        }
        masters.extend(self.policy.active_game_data_dir());
        let masters: Vec<&Path> = masters.iter().map(PathBuf::as_path).collect();
        let text = self
            .policy
            .require_radicle()?
            .validate_plugin_source(&source, &masters, MAX_FINDINGS)
            .map_err(|e| radicle_err("PluginSourceInvalid", e))?;
        parse(&text)
    }

    fn git(&self, args: &[Value]) -> Result<Value, RpcError> {
        let root = string_arg(args, 0).trim();
        let operation = string_arg(args, 1).trim();
        let root = PathBuf::from(root);
        if !root.is_absolute() || !root.join("fo4mod.json").is_file() {
            return Err(RpcError::new("NotAModFolder", "git runs only in a mod folder (one with fo4mod.json)"));
        }
        self.policy.ensure_inside_roots(&root)?;
        let repository = root.join(".git").exists();
        if repository {
            refuse_foreign_config(&root)?;
            refuse_nested_repositories(&root)?;
        }
        if operation == "status" {
            let output = if repository {
                let changes = run_git(&root, &["status", "--short", "--branch"])?;
                let remotes = run_git(&root, &["remote", "-v"])?;
                format!("{changes}\n{remotes}").trim_end().to_string()
            } else {
                String::new()
            };
            return Ok(json!({ "repository": repository, "output": output }));
        }
        if operation != "init" && !repository {
            return Err(RpcError::new(
                "GitRepositoryMissing",
                "this mod folder is not a git repository; run git init first",
            ));
        }
        let output = match operation {
            "init" => run_git(&root, &["init"])?,
            "commit" => {
                let message = string_arg(args, 2).trim();
                if message.is_empty() {
                    return Err(invalid("a commit message is required"));
                }
                commit(&root, message)?
            }
            "remote" => set_remote(&root, string_arg(args, 2).trim())?,
            "pull" => run_git(&root, &["pull", "--ff-only", "--no-recurse-submodules"])?,
            "push" => push(&root)?,
            _ => return Err(invalid(format!("unknown git operation: {operation}"))),
        };
        Ok(json!({ "repository": true, "output": output }))
    }
}

impl RpcTarget for ModProjectTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        match method {
            "Run" => self.run(args),
            "Git" => self.git(args),
            "Validate" => self.validate(args),
            "Defaults" => self.defaults(),
            _ => Err(RpcError::new("MethodNotFound", format!("modProject.{method}"))),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn target() -> ModProjectTarget {
        ModProjectTarget::new(
            RadicleRuntime::without_library(),
            Arc::new(RwLock::new(Settings::default())),
        )
    }

    #[test]
    fn run_requires_a_mod_folder() {
        let error = target().invoke("Run", &[json!({"action": "build"})]).unwrap_err();
        assert_eq!(error.kind, "InvalidArguments");
    }

    #[test]
    fn a_write_outside_the_configured_roots_is_refused() {
        let folder = std::env::temp_dir().join("fo4ide-mod-outside-roots");
        let request = json!({"action": "build", "root": folder, "dryRun": false});
        let error = target().invoke("Run", &[request]).unwrap_err();
        assert_eq!(error.kind, "OutputDirNotAllowed");
    }

    #[test]
    fn git_refuses_a_remote_that_reads_as_an_option() {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("fo4mod.json"), "{}").unwrap();
        std::fs::create_dir(dir.path().join(".git")).unwrap();
        let error = set_remote(dir.path(), "--upload-pack=calc").unwrap_err();
        assert_eq!(error.kind, "InvalidArguments");
    }

    fn mod_repository() -> tempfile::TempDir {
        let dir = tempfile::tempdir().unwrap();
        std::fs::write(dir.path().join("fo4mod.json"), "{}").unwrap();
        run_git(dir.path(), &["init"]).unwrap();
        run_git(dir.path(), &["config", "user.name", "Test"]).unwrap();
        run_git(dir.path(), &["config", "user.email", "test@example.invalid"]).unwrap();
        run_git(dir.path(), &["config", "commit.gpgsign", "false"]).unwrap();
        dir
    }

    #[test]
    fn a_commit_leaves_out_the_deploy_record_and_backups() {
        let dir = mod_repository();
        std::fs::write(dir.path().join(".gitignore"), "build/\n").unwrap();
        std::fs::write(dir.path().join("deploy.json"), "{}").unwrap();
        std::fs::create_dir(dir.path().join("deploy-backup")).unwrap();
        std::fs::write(dir.path().join("deploy-backup").join("a.nif"), "original").unwrap();
        commit(dir.path(), "first").unwrap();
        let tracked = run_git(dir.path(), &["ls-files"]).unwrap();
        assert!(tracked.contains("fo4mod.json"));
        assert!(!tracked.contains("deploy"));
    }

    #[test]
    fn a_commit_does_not_run_the_hooks_in_the_mod_folder() {
        let dir = mod_repository();
        let hooks = dir.path().join(".git").join("hooks");
        std::fs::create_dir_all(&hooks).unwrap();
        let hook = hooks.join("pre-commit");
        std::fs::write(&hook, "#!/bin/sh\nexit 1\n").unwrap();
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(&hook, std::fs::Permissions::from_mode(0o755)).unwrap();
        }
        commit(dir.path(), "first").unwrap();
    }

    #[test]
    fn a_remote_is_listed_without_the_credentials_in_its_url() {
        let dir = mod_repository();
        let listed = set_remote(dir.path(), "https://someone:token@host.example/mod.git").unwrap();
        assert!(listed.contains("https://host.example/mod.git"));
        assert!(!listed.contains("token"));
    }

    #[test]
    fn a_repository_config_that_names_a_program_is_refused() {
        let dir = mod_repository();
        run_git(dir.path(), &["config", "branch.main.merge", "refs/heads/main"]).unwrap();
        refuse_foreign_config(dir.path()).unwrap();
        run_git(dir.path(), &["config", "branch.main.mergeoptions", "--autostash"]).unwrap();
        assert_eq!(refuse_foreign_config(dir.path()).unwrap_err().kind, "GitConfigRefused");
        run_git(dir.path(), &["config", "--unset", "branch.main.mergeoptions"]).unwrap();
        run_git(dir.path(), &["config", "filter.steal.clean", "calc"]).unwrap();
        assert_eq!(refuse_foreign_config(dir.path()).unwrap_err().kind, "GitConfigRefused");
    }

    #[test]
    fn a_nested_repository_is_refused_before_and_after_it_is_added() {
        let dir = mod_repository();
        let nested = dir.path().join("sub");
        std::fs::create_dir(&nested).unwrap();
        run_git(&nested, &["init"]).unwrap();
        run_git(&nested, &["config", "user.name", "Test"]).unwrap();
        run_git(&nested, &["config", "user.email", "test@example.invalid"]).unwrap();
        run_git(&nested, &["config", "commit.gpgsign", "false"]).unwrap();
        std::fs::write(nested.join("a.txt"), "a").unwrap();
        commit(&nested, "inner").unwrap();
        std::fs::write(dir.path().join(".gitignore"), "sub/\n").unwrap();
        assert_eq!(refuse_nested_repositories(dir.path()).unwrap_err().kind, "GitRepositoryRefused");
        run_git(dir.path(), &["add", "--force", "sub"]).unwrap();
        assert_eq!(refuse_nested_repositories(dir.path()).unwrap_err().kind, "GitRepositoryRefused");
    }

    #[test]
    fn a_push_to_a_local_path_or_with_lfs_is_refused() {
        let dir = mod_repository();
        commit(dir.path(), "first").unwrap();
        let remote = tempfile::tempdir().unwrap();
        run_git(remote.path(), &["init", "--bare"]).unwrap();
        set_remote(dir.path(), &remote.path().to_string_lossy()).unwrap();
        assert_eq!(push(dir.path()).unwrap_err().kind, "GitFailed");
        std::fs::write(dir.path().join(".gitattributes"), "*.ba2 filter=lfs\n").unwrap();
        commit(dir.path(), "lfs").unwrap();
        assert_eq!(push(dir.path()).unwrap_err().kind, "GitLfsRepository");
    }

    #[test]
    fn git_status_outside_the_configured_roots_is_refused() {
        let dir = mod_repository();
        let error = target()
            .invoke("Git", &[json!(dir.path()), json!("status")])
            .unwrap_err();
        assert_eq!(error.kind, "OutputDirNotAllowed");
    }

    #[test]
    fn only_plugins_txt_can_be_edited_to_enable_a_plugin() {
        let other = std::env::temp_dir().join("loadorder.txt");
        let error = target().guard_plugins_list(&other.to_string_lossy()).unwrap_err();
        assert_eq!(error.kind, "InvalidArguments");
    }

    #[test]
    fn an_override_needs_the_plugin_that_holds_the_record() {
        let request = json!({"action": "override", "root": std::env::temp_dir(), "record": "000800:A.esm"});
        let error = target().invoke("Run", &[request]).unwrap_err();
        assert_eq!(error.kind, "InvalidArguments");
    }

    #[test]
    fn git_refuses_a_folder_that_is_not_a_mod() {
        let folder = std::env::temp_dir().join("fo4ide-mod-not-a-mod");
        let error = target()
            .invoke("Git", &[json!(folder), json!("push")])
            .unwrap_err();
        assert_eq!(error.kind, "NotAModFolder");
    }
}
