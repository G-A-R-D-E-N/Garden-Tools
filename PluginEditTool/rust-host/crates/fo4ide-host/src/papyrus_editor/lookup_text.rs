use serde_json::Value;

use super::str_field;

// Constraint: the panel flags a failed lookup by the "No ... found for" opening.
pub(super) fn function_text(query: &str, matches: &[Value]) -> String {
    if matches.is_empty() {
        return format!("No Papyrus function found for {query} in the script sources.");
    }
    matches.iter().map(symbol_text).collect::<Vec<_>>().join("\n\n")
}

pub(super) fn script_missing(script: &str) -> String {
    format!("No Papyrus script found for {script} in the script sources.")
}

pub(super) fn script_text(symbol: &Value, summary: &[String]) -> String {
    let mut lines = vec![symbol_text(symbol), String::new()];
    lines.extend(summary.iter().filter_map(|row| summary_line(row)));
    lines.join("\n").trim_end().to_string()
}

fn symbol_text(row: &Value) -> String {
    let line = row.get("line").and_then(Value::as_i64).unwrap_or(0);
    let container = match str_field(row, "container") {
        "" => String::new(),
        name => format!("{name} -- "),
    };
    format!("{}\n  {container}{}:{line}", str_field(row, "signature"), str_field(row, "file"))
}

fn summary_line(row: &str) -> Option<String> {
    let cells: Vec<&str> = row.split('\t').collect();
    Some(match cells.as_slice() {
        ["error", line, column, message] => format!("Parse error at {line}:{column}: {message}"),
        ["import", name] => format!("Import {name}"),
        ["property", name, auto] => format!("Property {name}{}", if *auto == "1" { " (auto)" } else { "" }),
        ["state", name] => format!("State {name}"),
        ["function", name, state, native, event] => {
            let kind = if *event == "1" { "Event" } else { "Function" };
            let native = if *native == "1" { " (native)" } else { "" };
            let state = if state.is_empty() { String::new() } else { format!(" [state {state}]") };
            format!("{kind} {name}{native}{state}")
        }
        _ => return None,
    })
}

#[cfg(test)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn misses_open_with_the_phrase_the_panel_flags() {
        assert!(function_text("Actor.Nope", &[]).starts_with("No Papyrus function found for Actor.Nope"));
        assert!(script_missing("Nope").starts_with("No Papyrus script found for Nope"));
    }

    #[test]
    fn hits_show_signature_location_and_members() {
        let symbol = json!({"signature": "Scriptname Foo", "container": null, "file": "Foo.psc", "line": 1});
        let summary = ["script\tFoo\t\t", "property\tBar\t1", "function\tOnInit\tBusy\t0\t1"].map(String::from);
        assert_eq!(
            script_text(&symbol, &summary),
            "Scriptname Foo\n  Foo.psc:1\n\nProperty Bar (auto)\nEvent OnInit [state Busy]"
        );
        assert_eq!(function_text("Foo", &[symbol]), "Scriptname Foo\n  Foo.psc:1");
    }
}
