use super::*;
use tempfile::tempdir;

fn output(code: i32, stdout: &str, stderr: &str) -> Result<CliOutput, String> {
    Ok(CliOutput {
        timed_out: false,
        code,
        stdout: stdout.to_string(),
        stderr: stderr.to_string(),
    })
}

fn install(target: &Path, model: &str) -> Value {
    install_mcp(
        target,
        Path::new("C:/FO4IDE/fo4ide-desktop.exe"),
        Path::new("C:/cfg"),
        None,
        model,
    )
}

fn read_json(path: &Path) -> Value {
    serde_json::from_str(&fs::read_to_string(path).unwrap()).unwrap()
}

#[test]
fn auth_reply_counts_credentials_without_returning_them() {
    let listing = "\u{1b}[0m\n┌  Credentials \u{1b}[90m~/.local/share/opencode/auth.json\n│\n\
                   ●  Anthropic \u{1b}[90mapi\n│\n└  1 credentials\n\n┌  Environment\n│\n\
                   •  OpenAI OPENAI_API_KEY\n│\n└  1 environment variable\n";
    let reply = auth_reply(output(0, listing, ""));
    assert_eq!(
        reply,
        json!({ "ok": true, "loggedIn": true, "summary": "Signed in (2 credentials)" })
    );

    let empty = auth_reply(output(0, "┌  Credentials ~/auth.json\n│\n└  0 credentials\n", ""));
    assert_eq!(empty["loggedIn"], false);
    assert_eq!(empty["ok"], true);
    assert_eq!(auth_reply(output(1, "●  Anthropic api\n", ""))["loggedIn"], false);
}

#[test]
fn model_list_keeps_only_provider_model_lines() {
    let listing = "\u{1b}[32manthropic/claude-sonnet\u{1b}[0m\r\nopenrouter/meta/llama\nDatabase migration complete\n\
                   see docs/models here\n/abs\ntrailing/\nanthropic/claude-sonnet\n";
    assert_eq!(
        parse_model_list(listing),
        ["anthropic/claude-sonnet", "openrouter/meta/llama"]
    );
}

#[test]
fn model_errors_mask_long_tokens() {
    let secret = ["sk", "unit", "test", "value", "that", "is", "long"].join("-");
    let reply = models_reply(output(1, "", &format!("bad key {secret}")));
    assert_eq!(reply["ok"], false);
    assert_eq!(reply["error"], "opencode models failed: bad key ***");
}

#[test]
fn a_missing_cli_is_reported_not_thrown() {
    let dir = tempdir().unwrap();
    let missing = dir.path().join("nope").join("opencode.exe");
    let missing = missing.to_str().unwrap();
    assert_eq!(auth_status(missing)["ok"], false);
    assert_eq!(list_models(missing)["models"], json!([]));
    #[cfg(windows)]
    assert_eq!(login(missing)["ok"], false);
}

#[test]
fn login_command_line_quotes_the_path_and_refuses_expansion() {
    assert_eq!(
        login_command_line(r"C:\A & B\opencode.exe").unwrap(),
        r#"/d /c start "" "C:\A & B\opencode.exe" auth login"#
    );
    assert!(login_command_line(r"C:\%TEMP%\opencode.exe").is_err());
    assert!(login_command_line("C:\\a\" & calc & \"").is_err());
}

#[test]
fn install_keeps_the_users_config_order_and_values() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    let original = r#"{
  "theme": "nord",
  "permission": { "rm *": "deny", "*": "allow" },
  "mcp": { "other": { "type": "remote", "url": "https://example.invalid" },
           "fo4editor": { "command": ["old.exe", "--mcp"], "environment": { "A": "1" }, "timeout": 5 } },
  "model": "keep/me"
}"#;
    fs::write(&target, original).unwrap();

    let reply = install(&target, "");
    assert_eq!(reply["ok"], true);
    let body = fs::read_to_string(&target).unwrap();
    assert!(body.contains(r#""permission": { "rm *": "deny", "*": "allow" }"#));
    assert!(body.find("\"theme\"").unwrap() < body.find("\"permission\"").unwrap());

    let written = read_json(&target);
    assert_eq!(written["model"], "keep/me");
    assert_eq!(written["mcp"]["other"]["url"], "https://example.invalid");
    let server = &written["mcp"]["fo4editor"];
    assert_eq!(server["environment"]["A"], "1");
    assert_eq!(server["timeout"], 5);
    assert_eq!(server["enabled"], true);
    assert_eq!(server["command"], reply["command"]);
    assert_eq!(server["command"][1], "--mcp");
    assert!(!server["command"].as_array().unwrap().contains(&json!("--attach")));
    assert_eq!(
        fs::read_to_string(dir.path().join("opencode.json.fo4ide.bak")).unwrap(),
        original
    );
}

#[test]
fn install_creates_a_new_config_with_the_chosen_model() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode").join("opencode.json");
    assert_eq!(install(&target, "anthropic/x")["ok"], true);
    let written = read_json(&target);
    assert_eq!(written["$schema"], "https://opencode.ai/config.json");
    assert_eq!(written["model"], "anthropic/x");
    assert_eq!(written["mcp"]["fo4editor"]["timeout"], MCP_TIMEOUT_MS);
    assert!(!target.with_extension("json.fo4ide.bak").exists());
}

#[test]
fn install_reuses_a_fo4ide_entry_and_drops_attach() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    fs::write(
        &target,
        r#"{"mcp":{"fo4ide":{"command":["old.exe","--mcp","--attach"]}}}"#,
    )
    .unwrap();
    assert_eq!(install(&target, "")["ok"], true);
    let written = read_json(&target);
    assert!(written["mcp"].get("fo4editor").is_none());
    let command = written["mcp"]["fo4ide"]["command"].as_array().unwrap();
    assert!(!command.contains(&json!("--attach")));
    assert_ne!(command[0], "old.exe");
}

#[test]
fn write_after_install_keeps_one_server_entry() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    assert_eq!(install(&target, "")["ok"], true);
    let written = write_opencode_mcp_config(&target, Path::new("C:/new.exe"), Path::new("C:/cfg"), None).unwrap();
    assert_eq!(written["mcp"].as_object().unwrap().len(), 1);
    assert_eq!(written["mcp"]["fo4editor"]["timeout"], MCP_TIMEOUT_MS);
}

#[test]
fn a_later_write_keeps_the_first_backup() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    fs::write(&target, r#"{"theme":"nord"}"#).unwrap();
    assert_eq!(install(&target, "a/b")["ok"], true);
    assert_eq!(install(&target, "c/d")["ok"], true);
    let backup = target.with_extension("json.fo4ide.bak");
    assert_eq!(fs::read_to_string(backup).unwrap(), r#"{"theme":"nord"}"#);
}

#[cfg(unix)]
#[test]
fn a_symlinked_config_stays_a_link() {
    let dir = tempdir().unwrap();
    let real = dir.path().join("dotfiles.json");
    let target = dir.path().join("opencode.json");
    fs::write(&real, "{}").unwrap();
    std::os::unix::fs::symlink(&real, &target).unwrap();
    assert_eq!(install(&target, "")["ok"], true);
    assert!(fs::symlink_metadata(&target).unwrap().file_type().is_symlink());
    assert!(read_json(&real)["mcp"]["fo4editor"].is_object());
}

#[test]
fn install_leaves_configs_it_cannot_merge_untouched() {
    let dir = tempdir().unwrap();
    let target = dir.path().join("opencode.json");
    for original in ["{ // mine\n}", r#"{"mcp": []}"#, r#"["a"]"#] {
        fs::write(&target, original).unwrap();
        assert_eq!(install(&target, "m/x")["ok"], false, "{original}");
        assert_eq!(fs::read_to_string(&target).unwrap(), original);
    }

    fs::write(&target, "{}").unwrap();
    fs::write(dir.path().join("opencode.jsonc"), "{}").unwrap();
    let reply = install(&target, "");
    assert!(reply["message"].as_str().unwrap().contains("opencode.jsonc"));
    assert_eq!(fs::read_to_string(&target).unwrap(), "{}");
}
