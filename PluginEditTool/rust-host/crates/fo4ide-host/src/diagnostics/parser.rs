use serde_json::Value;

use super::{CrashReportFormat, ParsedCrashReport, RecordReference, ReportKind};

pub fn parse_report(content: &str) -> ParsedCrashReport {
    let trimmed = content.trim();
    if trimmed.starts_with('{') {
        if let Ok(json) = serde_json::from_str::<Value>(trimmed) {
            return parse_dump_diver_json(&json);
        }
    }
    parse_text_log(content)
}

fn parse_dump_diver_json(root: &Value) -> ParsedCrashReport {
    let report_kind = detect_json_kind(root);
    let exception_code = first_str(root, &["exceptionCode", "exception_code", "exception"]);
    let (faulting_module, faulting_offset) = extract_json_module(root);
    let probable_callstack = string_array_at(root, &["probableCallstack", "probable_callstack"]);
    let call_stack = string_array_at(root, &["callStack", "call_stack", "stack", "frames"]);
    let mut plugins = string_array_at(root, &["suspectedPlugins", "plugins", "suspects"]);
    let load_order_plugins = string_array_at(root, &["loadOrder", "load_order"]);
    let records = extract_json_records(root, &mut plugins);
    let meshes = string_array_at(root, &["meshes", "niObjects", "assets"]);
    let archives = string_array_at(root, &["archives", "ba2Archives", "ba2"]);
    let truncated_archives =
        string_array_at(root, &["truncatedArchives", "truncated_archives", "corruptBa2"]);
    let missing_masters = string_array_at(root, &["missingMasters", "missing_masters"]);
    let npc_cycle_clues = extract_json_npc_cycles(root);
    let raw_clues = extract_json_clues(root);

    ParsedCrashReport {
        format: CrashReportFormat::DumpDiverJson,
        report_kind,
        exception_code,
        faulting_module,
        faulting_offset,
        probable_callstack,
        call_stack,
        plugins: dedupe_ci(plugins),
        load_order_plugins: dedupe_ci(load_order_plugins),
        records,
        meshes: dedupe_ci(meshes),
        archives: dedupe_ci(archives),
        truncated_archives: dedupe_ci(truncated_archives),
        missing_masters: dedupe_ci(missing_masters),
        npc_cycle_clues,
        raw_clues,
    }
}

fn detect_json_kind(root: &Value) -> ReportKind {
    let raw = first_str(root, &["reportType", "report_type", "kind", "type"])
        .unwrap_or_default()
        .to_ascii_lowercase();
    if raw.contains("freeze") || raw.contains("hang") || raw.contains("deadlock") {
        return ReportKind::Freeze;
    }
    if raw.contains("crash") || raw.contains("exception") || root.get("exception").is_some() {
        return ReportKind::Crash;
    }
    if root
        .get("isFreeze")
        .or_else(|| root.get("is_freeze"))
        .and_then(Value::as_bool)
        .unwrap_or(false)
    {
        return ReportKind::Freeze;
    }
    ReportKind::Unknown
}

fn extract_json_module(root: &Value) -> (Option<String>, Option<String>) {
    let module = first_str(
        root,
        &["faultingModule", "faulting_module", "module", "moduleName"],
    )
    .or_else(|| {
        root.get("exception")
            .and_then(|e| first_str(e, &["module", "moduleName"]))
    });
    let offset = first_str(
        root,
        &["faultingOffset", "faulting_offset", "offset", "moduleOffset"],
    )
    .or_else(|| {
        root.get("exception")
            .and_then(|e| first_str(e, &["offset", "address"]))
    });
    (module, offset)
}

fn extract_json_records(root: &Value, plugins: &mut Vec<String>) -> Vec<RecordReference> {
    let mut out = Vec::new();
    for key in ["forms", "records", "objects", "suspectRecords"] {
        let Some(arr) = root.get(key).and_then(Value::as_array) else {
            continue;
        };
        for item in arr {
            let form_id = first_str(item, &["formId", "form_id", "id"]);
            let editor_id = first_str(item, &["editorId", "editor_id", "edid", "name"]);
            let plugin = first_str(item, &["plugin", "file", "ownerPlugin"]);
            let record_type = first_str(item, &["type", "signature", "recordType"]);
            if let Some(p) = &plugin {
                if looks_like_plugin(p) {
                    plugins.push(p.clone());
                }
            }
            if form_id.is_some() || editor_id.is_some() || plugin.is_some() {
                out.push(RecordReference {
                    form_id,
                    editor_id,
                    plugin,
                    record_type,
                });
            }
        }
    }
    out
}

fn extract_json_npc_cycles(root: &Value) -> Vec<String> {
    let mut out = string_array_at(root, &["faceNpcCycles", "npcCycles", "face_npc_cycles"]);
    if let Some(chain) = root.get("npcChain").or_else(|| root.get("faceNpcCycle")) {
        if let Some(s) = chain.as_str() {
            out.push(s.to_string());
        } else if let Some(arr) = chain.as_array() {
            let parts: Vec<String> = arr
                .iter()
                .filter_map(|v| v.as_str().map(str::to_string))
                .collect();
            if !parts.is_empty() {
                out.push(format!("faceNPC cycle: {}", parts.join(" -> ")));
            }
        }
    }
    out
}

fn extract_json_clues(root: &Value) -> Vec<String> {
    let mut clues = string_array_at(root, &["clues", "evidence", "notes", "warnings"]);
    if let Some(verdict) = root.get("verdict").and_then(Value::as_str) {
        clues.push(verdict.to_string());
    }
    clues
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum LogSection {
    Header,
    ProbableCallStack,
    CallStack,
    RegistersOrStack,
    Plugins,
    Other,
}

fn parse_text_log(content: &str) -> ParsedCrashReport {
    let lower = content.to_ascii_lowercase();
    let mut report = empty_report(detect_text_format(&lower), detect_text_kind(&lower));
    let mut section = LogSection::Header;
    let mut pending_record = RecordReference::default();

    for raw_line in content.lines() {
        process_log_line(raw_line.trim(), &mut section, &mut pending_record, &mut report);
    }
    flush_record(&mut pending_record, &mut report.records);
    finalize_report(&mut report);
    report
}

fn detect_text_format(lower: &str) -> CrashReportFormat {
    if lower.contains("buffout 4") {
        CrashReportFormat::Buffout4Log
    } else if lower.contains("crash logger") || lower.contains("probable call stack") {
        CrashReportFormat::CrashLoggerLog
    } else {
        CrashReportFormat::GenericText
    }
}

fn detect_text_kind(lower: &str) -> ReportKind {
    if lower.contains("freeze")
        || lower.contains("deadlock")
        || lower.contains("infinite hang")
    {
        ReportKind::Freeze
    } else if lower.contains("unhandled exception") || lower.contains("exception_") {
        ReportKind::Crash
    } else {
        ReportKind::Unknown
    }
}

fn empty_report(format: CrashReportFormat, report_kind: ReportKind) -> ParsedCrashReport {
    ParsedCrashReport {
        format,
        report_kind,
        exception_code: None,
        faulting_module: None,
        faulting_offset: None,
        probable_callstack: Vec::new(),
        call_stack: Vec::new(),
        plugins: Vec::new(),
        load_order_plugins: Vec::new(),
        records: Vec::new(),
        meshes: Vec::new(),
        archives: Vec::new(),
        truncated_archives: Vec::new(),
        missing_masters: Vec::new(),
        npc_cycle_clues: Vec::new(),
        raw_clues: Vec::new(),
    }
}

fn process_log_line(
    line: &str,
    section: &mut LogSection,
    pending_record: &mut RecordReference,
    report: &mut ParsedCrashReport,
) {
    if line.is_empty() {
        flush_record(pending_record, &mut report.records);
        return;
    }
    if let Some(next_sec) = detect_section_header(line) {
        flush_record(pending_record, &mut report.records);
        *section = next_sec;
        return;
    }
    parse_header_line(line, report);
    dispatch_section_line(*section, line, pending_record, report);
    scan_diagnostic_clues(line, report);
}

fn parse_header_line(line: &str, report: &mut ParsedCrashReport) {
    if report.exception_code.is_some() {
        return;
    }
    extract_exception_header(line, report);
    if report.exception_code.is_some() && report.report_kind == ReportKind::Unknown {
        report.report_kind = ReportKind::Crash;
    }
}

fn dispatch_section_line(
    section: LogSection,
    line: &str,
    pending_record: &mut RecordReference,
    report: &mut ParsedCrashReport,
) {
    match section {
        LogSection::ProbableCallStack => report.probable_callstack.push(line.to_string()),
        LogSection::CallStack => report.call_stack.push(line.to_string()),
        LogSection::Plugins => {
            if let Some(plugin) = extract_plugin_from_list_line(line) {
                report.load_order_plugins.push(plugin);
            }
        }
        LogSection::RegistersOrStack | LogSection::Header | LogSection::Other => {
            scan_object_line(line, pending_record, report);
        }
    }
}

fn finalize_report(report: &mut ParsedCrashReport) {
    report.plugins = dedupe_ci(std::mem::take(&mut report.plugins));
    report.load_order_plugins = dedupe_ci(std::mem::take(&mut report.load_order_plugins));
    report.meshes = dedupe_ci(std::mem::take(&mut report.meshes));
    report.archives = dedupe_ci(std::mem::take(&mut report.archives));
    report.truncated_archives = dedupe_ci(std::mem::take(&mut report.truncated_archives));
    report.missing_masters = dedupe_ci(std::mem::take(&mut report.missing_masters));
}

fn detect_section_header(line: &str) -> Option<LogSection> {
    let upper = line.to_ascii_uppercase();
    if upper.starts_with("PROBABLE CALL STACK") {
        Some(LogSection::ProbableCallStack)
    } else if upper.starts_with("CALL STACK") {
        Some(LogSection::CallStack)
    } else if upper.starts_with("REGISTERS:") || upper.starts_with("STACK:") {
        Some(LogSection::RegistersOrStack)
    } else if upper.starts_with("PLUGINS:") {
        Some(LogSection::Plugins)
    } else if upper.starts_with("MODULES:")
        || upper.starts_with("F4SE PLUGINS:")
        || upper.starts_with("SYSTEM SPECS:")
    {
        Some(LogSection::Other)
    } else {
        None
    }
}

fn extract_exception_header(line: &str, report: &mut ParsedCrashReport) {
    if let Some(idx) = line.find("EXCEPTION_") {
        let rest = &line[idx..];
        let code: String = rest
            .chars()
            .take_while(|c| c.is_ascii_alphanumeric() || *c == '_')
            .collect();
        if !code.is_empty() {
            report.exception_code = Some(code);
        }
    }
    if let Some((module, offset)) = extract_module_plus_offset(line) {
        if report.faulting_module.is_none() {
            report.faulting_module = Some(module);
            report.faulting_offset = Some(offset);
        }
    }
}

fn scan_object_line(line: &str, pending: &mut RecordReference, report: &mut ParsedCrashReport) {
    if let Some(plugin) = extract_quoted_after(line, "File:") {
        if looks_like_plugin(&plugin) {
            report.plugins.push(plugin.clone());
            pending.plugin = Some(plugin);
        }
    }
    if let Some(fid) = extract_hex_after(line, "Form ID:") {
        pending.form_id = Some(fid);
    }
    if let Some(edid) = extract_quoted_after(line, "Editor ID:") {
        pending.editor_id = Some(edid);
    }
    if let Some(name) = extract_quoted_after(line, "Name:") {
        if looks_like_mesh_asset(&name) {
            report.meshes.push(name);
        }
    }
    scan_line_tokens(line, report);
}

fn looks_like_mesh_asset(name: &str) -> bool {
    let lower = name.to_ascii_lowercase();
    lower.ends_with(".nif") || lower.ends_with(".hkx") || lower.contains("meshes\\")
}

fn scan_line_tokens(line: &str, report: &mut ParsedCrashReport) {
    for token in line.split_whitespace() {
        let clean = token.trim_matches(|c: char| matches!(c, '"' | '\'' | '(' | ')' | ',' | ';'));
        let lower = clean.to_ascii_lowercase();
        if lower.ends_with(".ba2") {
            report.archives.push(clean.to_string());
        } else if lower.ends_with(".nif") || lower.ends_with(".hkx") {
            report.meshes.push(clean.to_string());
        }
    }
}

fn scan_diagnostic_clues(line: &str, report: &mut ParsedCrashReport) {
    let lower = line.to_ascii_lowercase();
    if is_missing_master_clue(&lower) {
        report.missing_masters.push(line.to_string());
    }
    if is_npc_cycle_clue(&lower) {
        report.npc_cycle_clues.push(line.to_string());
    }
    if is_truncated_ba2_clue(&lower) {
        report.truncated_archives.push(line.to_string());
    }
}

fn is_missing_master_clue(lower: &str) -> bool {
    lower.contains("missing master") || lower.contains("unresolved master")
}

fn is_npc_cycle_clue(lower: &str) -> bool {
    lower.contains("facenpc")
        || lower.contains("face template cycle")
        || (lower.contains("circular") && lower.contains("npc"))
}

fn is_truncated_ba2_clue(lower: &str) -> bool {
    const ARCHIVE_MARKERS: [&str; 3] = [".ba2", "ba2_integrity", "archive2"];
    const ERROR_MARKERS: [&str; 4] = ["truncat", "past eof", "corrupt", "unexpected eof"];
    ARCHIVE_MARKERS.iter().any(|m| lower.contains(m))
        && ERROR_MARKERS.iter().any(|m| lower.contains(m))
}

fn flush_record(pending: &mut RecordReference, out: &mut Vec<RecordReference>) {
    if pending.form_id.is_some() || pending.editor_id.is_some() || pending.plugin.is_some() {
        out.push(std::mem::take(pending));
    }
}

pub(crate) fn extract_module_plus_offset(line: &str) -> Option<(String, String)> {
    for token in line.split_whitespace() {
        let clean = token.trim_matches(|c: char| matches!(c, '(' | ')' | ',' | '"' | '\''));
        let Some((module, offset)) = clean.split_once('+') else {
            continue;
        };
        let lower = module.to_ascii_lowercase();
        if (lower.ends_with(".dll") || lower.ends_with(".exe")) && !offset.is_empty() {
            return Some((module.to_string(), offset.to_string()));
        }
    }
    None
}

fn extract_plugin_from_list_line(line: &str) -> Option<String> {
    let rest = if let Some(idx) = line.find(']') {
        line[idx + 1..].trim()
    } else {
        line
    };
    if looks_like_plugin(rest) {
        Some(rest.to_string())
    } else {
        None
    }
}

fn extract_quoted_after(line: &str, marker: &str) -> Option<String> {
    let idx = line.find(marker)?;
    let rest = line[idx + marker.len()..].trim();
    if let Some(stripped) = rest.strip_prefix('"') {
        let end = stripped.find('"')?;
        let val = stripped[..end].trim();
        return (!val.is_empty()).then(|| val.to_string());
    }
    let val = rest.split_whitespace().next().unwrap_or("").trim();
    (!val.is_empty()).then(|| val.to_string())
}

fn extract_hex_after(line: &str, marker: &str) -> Option<String> {
    let idx = line.find(marker)?;
    let rest = line[idx + marker.len()..].trim();
    let token = rest.split_whitespace().next()?;
    let trimmed = token.trim_matches(|c: char| matches!(c, ',' | ')' | ';'));
    if trimmed.starts_with("0x") || trimmed.starts_with("0X") {
        Some(trimmed.to_uppercase().replace("0X", "0x"))
    } else if !trimmed.is_empty() && trimmed.chars().all(|c| c.is_ascii_hexdigit()) {
        Some(format!("0x{}", trimmed.to_ascii_uppercase()))
    } else {
        None
    }
}

fn first_str(obj: &Value, keys: &[&str]) -> Option<String> {
    for key in keys {
        if let Some(s) = obj.get(*key).and_then(Value::as_str) {
            let trimmed = s.trim();
            if !trimmed.is_empty() {
                return Some(trimmed.to_string());
            }
        }
    }
    None
}

fn string_array_at(obj: &Value, keys: &[&str]) -> Vec<String> {
    let mut out = Vec::new();
    for key in keys {
        let Some(arr) = obj.get(*key).and_then(Value::as_array) else {
            continue;
        };
        for item in arr {
            if let Some(s) = item.as_str() {
                let trimmed = s.trim();
                if !trimmed.is_empty() {
                    out.push(trimmed.to_string());
                }
            } else if let Some(name) = first_str(item, &["name", "path", "plugin", "frame", "symbol"])
            {
                out.push(name);
            }
        }
    }
    out
}

pub(crate) fn looks_like_plugin(name: &str) -> bool {
    let lower = name.trim().to_ascii_lowercase();
    lower.ends_with(".esp") || lower.ends_with(".esm") || lower.ends_with(".esl")
}

fn dedupe_ci(items: Vec<String>) -> Vec<String> {
    let mut seen = Vec::new();
    let mut out = Vec::new();
    for item in items {
        let key = item.to_ascii_lowercase();
        if !seen.contains(&key) {
            seen.push(key);
            out.push(item);
        }
    }
    out
}
