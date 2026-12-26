use serde_json::Value;

use crate::rpc::RpcError;

pub(crate) fn name_list(value: Option<&Value>) -> Vec<String> {
    let raw: Vec<String> = match value {
        Some(Value::String(text)) => serde_json::from_str(text)
            .unwrap_or_else(|_| text.split(',').map(str::to_string).collect()),
        Some(Value::Array(items)) => items.iter().filter_map(Value::as_str).map(str::to_string).collect(),
        _ => Vec::new(),
    };
    let mut names: Vec<String> = Vec::new();
    for name in raw.iter().map(|name| name.trim()) {
        if !name.is_empty() && !names.iter().any(|seen| seen.eq_ignore_ascii_case(name)) {
            names.push(name.to_string());
        }
    }
    names
}

fn position(names: &[String], wanted: &str) -> Option<usize> {
    names.iter().position(|name| name.eq_ignore_ascii_case(wanted))
}

fn ordered_chain(
    names: &[String],
    masters: &[Vec<String>],
    patch: &str,
    order: &[String],
) -> Result<Vec<usize>, RpcError> {
    let chain = order
        .iter()
        .filter(|name| !name.eq_ignore_ascii_case(patch))
        .map(|name| {
            position(names, name)
                .ok_or_else(|| RpcError::new("ListMergeOrderUnknownPlugin", format!("'{name}' is not loaded.")))
        })
        .collect::<Result<Vec<_>, _>>()?;
    if chain.len() < 2 {
        return Err(RpcError::new(
            "ListMergeNeedsSources",
            format!("A list merge needs at least two source plugins; the order names {}.", chain.len()),
        ));
    }
    for (at, &early) in chain.iter().enumerate() {
        let master = chain[at + 1..]
            .iter()
            .find(|&&later| masters[early].iter().any(|m| m.eq_ignore_ascii_case(&names[later])));
        if let Some(&later) = master {
            return Err(RpcError::new(
                "ListMergeOrderBeforeMaster",
                format!(
                    "'{}' is placed before its master '{}'; a plugin must come after the plugins it overrides.",
                    names[early], names[later]
                ),
            ));
        }
    }
    Ok(chain)
}

fn selected_chain(names: &[String], patch: &str, selected: &[String]) -> Result<Vec<usize>, RpcError> {
    let chain: Vec<usize> = (0..names.len())
        .filter(|&index| !names[index].eq_ignore_ascii_case(patch))
        .filter(|&index| selected.is_empty() || position(selected, &names[index]).is_some())
        .collect();
    if !selected.is_empty() && chain.len() < 2 {
        return Err(RpcError::new(
            "ListMergeNeedsSources",
            format!("A list merge needs at least two source plugins; matched {}.", chain.len()),
        ));
    }
    Ok(chain)
}

// Constraint: masters outside a chosen order go first, so each source diffs against what it overrides.
pub(crate) fn merge_chain(
    names: &[String],
    masters: &[Vec<String>],
    patch: &str,
    selected: &[String],
    order: &[String],
) -> Result<Vec<usize>, RpcError> {
    let chain = if order.is_empty() {
        selected_chain(names, patch, selected)?
    } else {
        ordered_chain(names, masters, patch, order)?
    };
    let mut needed = vec![false; names.len()];
    let mut queue = chain.clone();
    while let Some(index) = queue.pop() {
        for found in masters[index].iter().filter_map(|master| position(names, master)) {
            if !needed[found] && !names[found].eq_ignore_ascii_case(patch) {
                needed[found] = true;
                queue.push(found);
            }
        }
    }
    if order.is_empty() {
        chain.iter().for_each(|&index| needed[index] = true);
        return Ok((0..names.len()).filter(|&index| needed[index]).collect());
    }
    let mut result: Vec<usize> = (0..names.len())
        .filter(|&index| needed[index] && !chain.contains(&index))
        .collect();
    result.extend(chain);
    Ok(result)
}

fn failure_text(failures: &[String]) -> String {
    if failures.is_empty() {
        return String::new();
    }
    let first = failures[..failures.len().min(5)].join("; ");
    format!(" {} failed: {first}.", failures.len())
}

fn report_failures(report: &Value) -> Vec<String> {
    report["failures"]
        .as_array()
        .into_iter()
        .flatten()
        .filter_map(|failure| failure.as_str().map(str::to_string))
        .collect()
}

// Constraint: no `DRY RUN:` prefix, or the UI would offer to build.
pub(crate) fn nothing_merged(patch: &str, probe: &Value) -> String {
    format!("Nothing was written to {patch}.{}", failure_text(&report_failures(probe)))
}

// Constraint: the UI matches `DRY RUN:` and `forwarded N of`.
pub(crate) fn merged_report(report: &Value) -> String {
    let count = |key: &str| report[key].as_u64().unwrap_or(0);
    let patch = report["patch"].as_str().unwrap_or("");
    let (sources, contested) = (count("sources"), count("contested"));
    if contested == 0 {
        return format!("No records are touched by two or more of the {sources} selected plugin(s); nothing to merge.");
    }
    let failures = report_failures(report);
    if report["applied"] != true {
        let mut wins: Vec<(u64, &str)> = report["wins"]
            .as_array()
            .into_iter()
            .flatten()
            .map(|row| (row["records"].as_u64().unwrap_or(0), row["plugin"].as_str().unwrap_or("")))
            .collect();
        wins.sort_by(|a, b| b.0.cmp(&a.0));
        let lines: String = wins.iter().map(|(won, plugin)| format!("\n  {plugin}: {won} record(s) win")).collect();
        let writable = report["forwarded"].as_u64().filter(|_| !failures.is_empty()).unwrap_or(contested);
        let problems = match failure_text(&failures) {
            text if text.is_empty() => text,
            text => format!("\n{}", text.trim_start()),
        };
        return format!(
            "DRY RUN: {writable} conflicting record(s) across {sources} plugin(s) would be forwarded into {patch}.{lines}{problems}\nRe-run with apply=true to write them."
        );
    }
    format!(
        "Merged patch {patch}: forwarded {} of {contested} conflicting record(s). Ensure {patch} loads last. SavePlugin to persist.{}",
        count("forwarded"),
        failure_text(&failures)
    )
}

pub(crate) struct Copied {
    pub changed: bool,
    pub replaced: usize,
    pub kept: usize,
    pub failures: Vec<String>,
}

pub(crate) struct ListSummary<'a> {
    pub patch: &'a str,
    pub unchanged: usize,
    pub per_signature: Vec<(&'static str, usize)>,
    pub order_text: &'a str,
    pub skipped: &'a [String],
}

pub(crate) fn list_report(summary: &ListSummary, copied: Option<&Copied>, applied: bool) -> String {
    let patch = summary.patch;
    let merged: usize = summary.per_signature.iter().map(|(_, count)| count).sum();
    let skipped = if summary.skipped.is_empty() {
        String::new()
    } else {
        format!("\nNot merged, the winner is kept: {}.", summary.skipped.join("; "))
    };
    let replaced = copied.map_or(0, |copy| copy.replaced);
    let overwrite = if replaced == 0 {
        String::new()
    } else {
        let verb = if applied { "were" } else { "would be" };
        format!("\n{replaced} record(s) already in {patch} {verb} replaced.")
    };
    let same = copied.is_some_and(|copy| !copy.changed && copy.failures.is_empty());
    if merged == 0 || same {
        return format!(
            "No leveled list or form list needs merging ({} already match their winner, {merged} already merged in {patch}); nothing to merge.{skipped}",
            summary.unchanged
        );
    }
    if let (true, Some(copy)) = (applied, copied) {
        if !copy.changed {
            return format!("Nothing was written to {patch}.{}{skipped}", failure_text(&copy.failures));
        }
        let forwarded = merged.saturating_sub(copy.failures.len());
        return format!(
            "List merge patch {patch}: forwarded {forwarded} of {merged} merged list(s). Ensure {patch} loads last. SavePlugin to persist.{}{overwrite}{skipped}",
            failure_text(&copy.failures)
        );
    }
    let lines: String = summary
        .per_signature
        .iter()
        .map(|(signature, count)| format!("\n  {signature}: {count} list(s) merged"))
        .collect();
    let failures = copied.map_or_else(String::new, |copy| failure_text(&copy.failures));
    format!(
        "DRY RUN: {merged} list(s) would be merged into {patch} ({} more already match their winner).{lines}{overwrite}\nMerge order: {}.{skipped}{failures}\nRe-run with apply=true to write them.",
        summary.unchanged, summary.order_text
    )
}

pub(crate) fn full_report(report: &Value, copied: Option<&Copied>, applied: bool) -> String {
    let count = |key: &str| report[key].as_u64().unwrap_or(0) as usize;
    let patch = report["patch"].as_str().unwrap_or("");
    let merged = count("merged");
    let kinds: Vec<String> = report["merged_by_signature"]
        .as_object()
        .into_iter()
        .flatten()
        .map(|(signature, records)| format!("{signature} {records}"))
        .collect();
    let problems: Vec<&str> = report["problems"].as_array().into_iter().flatten().filter_map(Value::as_str).take(5).collect();
    let mut summary = format!(
        "{merged} record(s) merged ({}); {} unchanged, {} faulty, {} failed",
        kinds.join(", "),
        count("unchanged"),
        count("faulty"),
        count("failed")
    );
    if !problems.is_empty() {
        summary += &format!(" [{}]", problems.join("; "));
    }
    let kept = copied.map_or(0, |copy| copy.kept);
    let left = if kept == 0 {
        String::new()
    } else {
        format!(" {kept} record(s) already in {patch} are left as they are; use a new patch name to rebuild them.")
    };
    if merged == 0 || copied.is_some_and(|copy| !copy.changed && copy.failures.is_empty()) {
        let head = if kept == 0 { "No list needs merging into" } else { "Nothing new to add to" };
        return format!("{head} {patch}: {summary}; nothing to merge.{left}");
    }
    if let (true, Some(copy)) = (applied, copied) {
        if !copy.changed {
            return format!("Nothing was written to {patch}: {summary}.{left}{}", failure_text(&copy.failures));
        }
        let added = merged.saturating_sub(kept + copy.failures.len());
        return format!(
            "Merged patch {patch}: added {added} record(s); {summary}.{left}{} Ensure {patch} loads last. SavePlugin to persist.",
            failure_text(&copy.failures)
        );
    }
    let failures = copied.map_or_else(String::new, |copy| failure_text(&copy.failures));
    format!(
        "DRY RUN: list merge of {} plugin(s) into {patch}: {summary}.{left}{failures}\nRe-run with apply=true to write them.",
        count("sources")
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn owned(names: &[&str]) -> Vec<String> {
        names.iter().map(|name| name.to_string()).collect()
    }

    #[test]
    fn an_apply_that_copies_nothing_does_not_ask_for_a_save() {
        let copied = Copied { changed: false, replaced: 0, kept: 0, failures: vec!["X: refused".to_string()] };
        let summary = ListSummary {
            patch: "P.esp",
            unchanged: 0,
            per_signature: vec![("FLST", 1)],
            order_text: "load order",
            skipped: &[],
        };
        let full = json!({"patch": "P.esp", "merged": 1});
        for text in [list_report(&summary, Some(&copied), true), full_report(&full, Some(&copied), true)] {
            assert!(text.starts_with("Nothing was written to P.esp"), "{text}");
            assert!(!text.contains("SavePlugin") && text.contains("X: refused"), "{text}");
        }
    }

    #[test]
    fn a_winners_preview_counts_only_what_can_be_written() {
        let failures: Vec<String> = (0..7).map(|at| format!("R{at}: already present")).collect();
        let preview = json!({"patch": "P.esp", "sources": 2, "contested": 9, "forwarded": 2, "failures": failures});
        let text = merged_report(&preview);
        assert!(text.starts_with("DRY RUN: 2 conflicting"), "{text}");
        assert!(text.contains("\n7 failed: R0"), "{text}");
        let none = nothing_merged("P.esp", &preview);
        assert!(none.starts_with("Nothing was written to P.esp. 7 failed:"), "{none}");
        assert!(!none.contains("R5"), "{none}");
    }

    #[test]
    fn name_list_reads_csv_and_json_and_drops_repeats() {
        assert_eq!(name_list(Some(&json!(" A.esp, b.esp ,,a.ESP"))), owned(&["A.esp", "b.esp"]));
        assert_eq!(name_list(Some(&json!(r#"["B.esp","A.esp"]"#))), owned(&["B.esp", "A.esp"]));
        assert_eq!(name_list(Some(&json!(["A.esp"]))), owned(&["A.esp"]));
        assert!(name_list(Some(&json!(""))).is_empty());
        assert!(name_list(None).is_empty());
    }

    #[test]
    fn merge_chain_keeps_masters_drops_the_patch_and_checks_order() {
        let names = owned(&["Base.esm", "A.esp", "B.esp", "Other.esp", "Patch.esp"]);
        let masters = vec![
            vec![],
            owned(&["Base.esm"]),
            owned(&["base.esm"]),
            vec![],
            owned(&["Base.esm", "A.esp"]),
        ];
        let chain = |selected: &[&str], order: &[&str]| {
            merge_chain(&names, &masters, "patch.esp", &owned(selected), &owned(order))
        };
        assert_eq!(chain(&[], &[]).unwrap(), vec![0, 1, 2, 3]);
        assert_eq!(chain(&["b.esp", "A.esp"], &[]).unwrap(), vec![0, 1, 2]);
        assert_eq!(chain(&[], &["B.esp", "A.esp", "Patch.esp"]).unwrap(), vec![0, 2, 1]);
        assert_eq!(chain(&["A.esp"], &[]).unwrap_err().kind, "ListMergeNeedsSources");
        assert_eq!(chain(&[], &["A.esp"]).unwrap_err().kind, "ListMergeNeedsSources");
        assert_eq!(chain(&[], &["A.esp", "Gone.esp"]).unwrap_err().kind, "ListMergeOrderUnknownPlugin");
        assert_eq!(chain(&[], &["A.esp", "Base.esm"]).unwrap_err().kind, "ListMergeOrderBeforeMaster");
    }

    #[test]
    fn merged_report_matches_what_the_ui_looks_for() {
        let mut report = json!({"applied": false, "patch": "P.esp", "sources": 3, "contested": 2,
            "wins": [{"plugin": "A.esp", "records": 1}, {"plugin": "B.esp", "records": 5}],
            "forwarded": 0, "failures": []});
        let preview = merged_report(&report);
        assert!(preview.starts_with("DRY RUN:"), "{preview}");
        assert!(preview.find("B.esp").unwrap() < preview.find("A.esp").unwrap());
        report["applied"] = json!(true);
        report["forwarded"] = json!(1);
        report["failures"] = json!(["X: exists"]);
        let done = merged_report(&report);
        assert!(done.contains("forwarded 1 of 2") && done.contains("1 failed: X: exists."), "{done}");
        assert!(done.contains(" Ensure P.esp loads last. SavePlugin to persist."));
        report["contested"] = json!(0);
        assert!(merged_report(&report).ends_with("nothing to merge."));
    }

    #[test]
    fn list_report_covers_preview_apply_and_nothing_to_do() {
        let summary = ListSummary {
            patch: "L.esp",
            unchanged: 4,
            per_signature: vec![("LVLI", 2), ("FLST", 1)],
            order_text: "load order",
            skipped: &[],
        };
        let mut copied = Copied { changed: true, replaced: 1, kept: 0, failures: Vec::new() };
        let preview = list_report(&summary, Some(&copied), false);
        assert!(preview.starts_with("DRY RUN: 3 list(s)"), "{preview}");
        assert!(preview.contains("1 record(s) already in L.esp would be replaced."));
        let done = list_report(&summary, Some(&copied), true);
        assert!(done.contains("forwarded 3 of 3"), "{done}");
        assert!(done.contains("1 record(s) already in L.esp were replaced."), "{done}");
        copied.changed = false;
        assert!(list_report(&summary, Some(&copied), false).ends_with("nothing to merge."));
        copied.failures.push("X: no owner type".to_string());
        let preview = list_report(&summary, Some(&copied), false);
        assert!(preview.starts_with("DRY RUN:") && preview.contains("1 failed: X: no owner type."), "{preview}");
    }

    #[test]
    fn full_report_says_which_records_stay_untouched() {
        let report = json!({"patch": "F.esp", "sources": 2, "merged": 3, "unchanged": 1, "faulty": 0,
            "failed": 0, "merged_by_signature": {"LVLI": 3}, "problems": []});
        let mut copied = Copied { changed: true, replaced: 0, kept: 1, failures: Vec::new() };
        let preview = full_report(&report, Some(&copied), false);
        assert!(preview.starts_with("DRY RUN:") && preview.contains("LVLI 3"), "{preview}");
        assert!(preview.contains("1 record(s) already in F.esp are left as they are; use a new patch name"));
        assert!(full_report(&report, Some(&copied), true).contains("added 2 record(s)"));
        assert!(full_report(&report, None, false).starts_with("DRY RUN:"));
        copied.changed = false;
        let kept = full_report(&report, Some(&copied), false);
        assert!(kept.starts_with("Nothing new to add to F.esp") && kept.contains("use a new patch name"), "{kept}");
        copied.failures.push("X: no owner type".to_string());
        let failed = full_report(&report, Some(&copied), false);
        assert!(failed.starts_with("DRY RUN:") && failed.contains("1 failed: X: no owner type."), "{failed}");
    }
}
