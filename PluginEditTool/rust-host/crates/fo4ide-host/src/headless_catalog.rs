//! `--capabilities` and `--help-search`: the switches and MCP tools as report rows.

use clap::{ArgAction, CommandFactory};
use serde_json::{json, Value};

use crate::cli::Cli;
use crate::headless::{HeadlessArgs, Outcome};
use crate::mcp::McpServer;

fn switch_rows() -> Vec<Value> {
    Cli::command()
        .get_arguments()
        .filter_map(|arg| {
            let long = arg.get_long()?;
            let takes_value = arg.get_action().takes_values();
            let value = arg
                .get_value_names()
                .filter(|_| takes_value)
                .map(|names| names.iter().map(ToString::to_string).collect::<Vec<_>>().join(" "));
            Some(json!({
                "kind": "switch",
                "name": format!("--{long}"),
                "mode": HeadlessArgs::MODES.contains(&long),
                "value": value,
                "repeatable": matches!(arg.get_action(), ArgAction::Append),
                "aliases": arg.get_all_aliases().unwrap_or_default(),
                "help": arg.get_help().map(ToString::to_string).unwrap_or_default(),
            }))
        })
        .collect()
}

fn tool_rows() -> Vec<Value> {
    McpServer::tool_list()
        .into_iter()
        .map(|tool| {
            json!({
                "kind": "tool",
                "name": tool.name,
                "rpc": format!("{}.{}", tool.target, tool.method),
                "parameters": tool.input_schema,
                "help": tool.description,
            })
        })
        .collect()
}

fn mentions(row: &Value, words: &[String]) -> bool {
    let text = ["name", "aliases", "help"]
        .iter()
        .map(|key| row[*key].to_string())
        .collect::<Vec<_>>()
        .join(" ")
        .to_lowercase();
    words.iter().all(|word| text.contains(word))
}

fn outcome(exit: i32, rows: Vec<Value>) -> Outcome {
    let text = rows
        .iter()
        .map(|row| {
            let part = |key: &str| row[key].as_str().unwrap_or_default().to_string();
            format!("{} {}: {}", part("kind"), part("name"), part("help"))
        })
        .collect::<Vec<_>>()
        .join("\n");
    Outcome { exit, text, body: json!({"rows": rows}) }
}

pub(crate) fn capabilities() -> Outcome {
    let mut rows = switch_rows();
    rows.extend(tool_rows());
    let mut listed = outcome(0, rows);
    // The document is the point of this switch, so plain output is JSON too.
    listed.text = format!("{:#}", listed.body);
    listed
}

pub(crate) fn help_search(query: &str) -> Result<Outcome, String> {
    let words: Vec<String> = query.split_whitespace().map(str::to_lowercase).collect();
    if words.is_empty() {
        return Err("EmptySearch: give --help-search the words to look for".to_string());
    }
    let mut rows = switch_rows();
    rows.extend(tool_rows());
    rows.retain(|row| mentions(row, &words));
    let exit = i32::from(rows.is_empty());
    Ok(outcome(exit, rows))
}
