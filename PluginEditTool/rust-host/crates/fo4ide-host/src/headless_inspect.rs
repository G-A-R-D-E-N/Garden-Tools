//! `--hazards`, `--explain` and `--quest-status`: Radicle's inspection reports as switches.

use serde_json::{json, Value};

use crate::headless::{error_text, file_name, load_for_report, rpc, HeadlessArgs, Outcome};
use crate::HostServices;

fn report(
    services: &HostServices,
    args: &HeadlessArgs,
    plugin: &str,
    method: &str,
    rest: &[Value],
) -> Result<(String, Value), String> {
    let name = file_name(&load_for_report(services, args, plugin)?);
    let mut call = vec![json!(name)];
    call.extend_from_slice(rest);
    let body = rpc(services, "plugin", method, &call).map_err(error_text)?;
    Ok((name, body))
}

fn part<'a>(row: &'a Value, key: &str) -> &'a str {
    row[key].as_str().unwrap_or_default()
}

fn rows(body: &Value) -> impl Iterator<Item = &Value> {
    body["rows"].as_array().into_iter().flatten()
}

fn outcome(findings: bool, mut lines: Vec<String>, body: Value) -> Outcome {
    for warning in body["warnings"].as_array().into_iter().flatten() {
        lines.push(format!("warning: {}", warning.as_str().unwrap_or_default()));
    }
    Outcome { exit: i32::from(findings), text: lines.join("\n"), body }
}

pub(crate) fn hazards(services: &HostServices, args: &HeadlessArgs, plugin: &str) -> Result<Outcome, String> {
    let (name, body) = report(services, args, plugin, "RuntimeHazards", &[])?;
    Ok(hazards_outcome(&name, body))
}

pub(crate) fn hazards_outcome(name: &str, body: Value) -> Outcome {
    let found = rows(&body).count();
    let mut lines = vec![format!("{name}: {found} runtime hazard(s)")];
    lines.extend(rows(&body).map(|row| {
        format!(
            "{} {} {} ({}): {} [{}]",
            part(row, "severity"),
            part(row, "code"),
            part(row, "formKey"),
            part(row, "editorId"),
            part(row, "message"),
            part(row, "basis")
        )
    }));
    outcome(found > 0, lines, body)
}

pub(crate) fn quest_status(services: &HostServices, args: &HeadlessArgs, plugin: &str) -> Result<Outcome, String> {
    let (name, body) = report(services, args, plugin, "QuestStatus", &[json!(args.record)])?;
    Ok(quest_outcome(&name, body))
}

pub(crate) fn quest_outcome(name: &str, body: Value) -> Outcome {
    let flagged = rows(&body).filter(|row| row["issueCount"].as_u64() > Some(0)).count();
    let mut lines = vec![format!("{name}: {} quest(s), {flagged} with issues", rows(&body).count())];
    for row in rows(&body) {
        lines.push(format!(
            "{} ({}): start {}, seq {}",
            part(row, "formKey"),
            part(row, "editorId"),
            part(row, "start"),
            part(row, "seq")
        ));
        let codes = row["issues"].as_array().into_iter().flatten();
        let details = row["details"].as_array().into_iter().flatten();
        lines.extend(codes.zip(details).map(|(code, detail)| {
            format!("  {}: {}", code.as_str().unwrap_or_default(), detail.as_str().unwrap_or_default())
        }));
    }
    outcome(flagged > 0, lines, body)
}

pub(crate) fn explain(services: &HostServices, args: &HeadlessArgs, plugin: &str) -> Result<Outcome, String> {
    let record = args
        .record
        .as_deref()
        .ok_or("RecordMissing: give --record <FormKey|EditorID>")?;
    let rest = [json!(record), json!(args.depth)];
    let (_, body) = report(services, args, plugin, "ExplainRecord", &rest)?;
    Ok(explain_outcome(body))
}

pub(crate) fn explain_outcome(body: Value) -> Outcome {
    let subject = &body["record"];
    let mut lines = vec![format!(
        "{} {} {} [{}]",
        part(subject, "formKey"),
        part(subject, "signature"),
        part(subject, "editorId"),
        part(subject, "plugin")
    )];
    let mut broken = false;
    for row in rows(&body) {
        let status = part(row, "status");
        broken |= status == "missing" || status == "invalid";
        let indent = "  ".repeat(usize::try_from(row["depth"].as_u64().unwrap_or(0)).unwrap_or(0));
        lines.push(match part(row, "kind") {
            "reference" => format!(
                "{indent}{} -> {} {} {}: {status}",
                part(row, "via"),
                part(row, "formKey"),
                part(row, "signature"),
                part(row, "editorId")
            ),
            "script" => format!("{indent}  script {}: {status}", part(row, "name")),
            _ => format!("{indent}  asset {}: {status}", part(row, "path")),
        });
    }
    let truncated = body["truncated"] == true;
    if truncated {
        lines.push("truncated: lower --depth to see a complete list".to_string());
    }
    outcome(broken || truncated, lines, body)
}
