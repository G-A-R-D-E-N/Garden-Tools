use super::parser::extract_module_plus_offset;
use super::{
    Ba2FindingSummary, Confidence, CrashAnalysisResult, ParsedCrashReport, ReportKind, Suspect,
    Verdict,
};

const SYSTEM_MODULES: [&str; 6] = [
    "ntdll.dll",
    "kernel32.dll",
    "kernelbase.dll",
    "ucrtbase.dll",
    "vcruntime140.dll",
    "msvcp140.dll",
];

pub fn build_analysis(
    parsed: ParsedCrashReport,
    loaded_plugins: &[String],
    official_plugins: Option<&[String]>,
    ba2_findings: &[Ba2FindingSummary],
) -> CrashAnalysisResult {
    let mut verdicts = Vec::new();

    if let Some(v) = build_ba2_verdict(&parsed, ba2_findings) {
        verdicts.push(v);
    }
    if let Some(v) = build_missing_master_verdict(&parsed) {
        verdicts.push(v);
    }
    if let Some(v) = build_npc_cycle_verdict(&parsed) {
        verdicts.push(v);
    }
    if let Some(v) = build_dll_verdict(&parsed) {
        verdicts.push(v);
    }
    if let Some(v) = build_plugin_verdict(&parsed, loaded_plugins, official_plugins) {
        verdicts.push(v);
    }
    if let Some(v) = build_asset_verdict(&parsed) {
        verdicts.push(v);
    }
    if verdicts.is_empty() {
        verdicts.push(build_fallback_verdict(&parsed));
    }

    verdicts.sort_by(|a, b| b.confidence.cmp(&a.confidence));

    let top_confidence = verdicts
        .first()
        .map(|v| v.confidence)
        .unwrap_or(Confidence::Low);
    let summary = verdicts
        .first()
        .map(|v| format!("{}: {}", v.title, v.summary))
        .unwrap_or_else(|| "No actionable crash clues found.".to_string());

    let mut suspects = Vec::new();
    let mut evidence = Vec::new();
    for v in &verdicts {
        suspects.extend(v.suspects.clone());
        evidence.extend(v.evidence.clone());
    }

    let resolved_plugins = resolve_loaded_plugins(&parsed, loaded_plugins);

    CrashAnalysisResult {
        format: parsed.format,
        report_kind: parsed.report_kind,
        exception_code: parsed.exception_code,
        faulting_module: parsed.faulting_module,
        summary,
        top_confidence,
        verdicts,
        suspects,
        evidence,
        resolved_plugins,
        ba2_findings: ba2_findings.to_vec(),
    }
}

fn build_ba2_verdict(
    parsed: &ParsedCrashReport,
    ba2_findings: &[Ba2FindingSummary],
) -> Option<Verdict> {
    if ba2_findings.is_empty() && parsed.truncated_archives.is_empty() {
        return None;
    }
    let mut suspects = Vec::new();
    let mut evidence = Vec::new();
    for finding in ba2_findings {
        suspects.push(Suspect {
            kind: "archive".to_string(),
            name: finding.path.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: Confidence::High,
            reason: finding.message.clone(),
        });
        evidence.push(format!("BA2 integrity error in {}: {}", finding.path, finding.message));
    }
    for clue in &parsed.truncated_archives {
        suspects.push(Suspect {
            kind: "archive".to_string(),
            name: clue.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: Confidence::High,
            reason: "Report references a truncated or corrupt BA2 archive".to_string(),
        });
        evidence.push(format!("Report clue: {clue}"));
    }
    Some(Verdict {
        kind: "ba2_truncation".to_string(),
        title: "Truncated or Corrupt BA2 Archive".to_string(),
        summary: "A BA2 archive has an entry running past EOF or a corrupt header, which causes Fallout 4 to freeze indefinitely or crash while streaming assets.".to_string(),
        confidence: Confidence::High,
        suspects,
        evidence,
        advice: vec![
            "Re-download or repack the flagged .ba2 archive(s) and re-run BA2 integrity check.".to_string(),
            "Verify the archive's mod download completed cleanly and is not using an unsupported BA2 version for your runtime.".to_string(),
        ],
    })
}

fn build_missing_master_verdict(parsed: &ParsedCrashReport) -> Option<Verdict> {
    if parsed.missing_masters.is_empty() {
        return None;
    }
    let suspects: Vec<Suspect> = parsed
        .missing_masters
        .iter()
        .map(|m| Suspect {
            kind: "plugin".to_string(),
            name: m.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: Confidence::High,
            reason: "Missing or unresolved master plugin referenced in report".to_string(),
        })
        .collect();
    let evidence = parsed
        .missing_masters
        .iter()
        .map(|m| format!("Missing master clue: {m}"))
        .collect();
    Some(Verdict {
        kind: "missing_master".to_string(),
        title: "Missing Master Plugin".to_string(),
        summary: "One or more required master plugins are missing or disabled in the active load order, causing an immediate startup or load crash.".to_string(),
        confidence: Confidence::High,
        suspects,
        evidence,
        advice: vec![
            "Install or enable the missing master plugin(s) in Mod Organizer 2 above the dependent mod.".to_string(),
            "Run Check for Errors in FO4IDE to confirm all master headers resolve.".to_string(),
        ],
    })
}

fn build_npc_cycle_verdict(parsed: &ParsedCrashReport) -> Option<Verdict> {
    if parsed.npc_cycle_clues.is_empty() {
        return None;
    }
    let suspects: Vec<Suspect> = parsed
        .npc_cycle_clues
        .iter()
        .map(|clue| Suspect {
            kind: "npc_cycle".to_string(),
            name: clue.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: Confidence::High,
            reason: "Circular or broken NPC_ faceNPC template chain detected".to_string(),
        })
        .collect();
    Some(Verdict {
        kind: "npc_face_cycle".to_string(),
        title: "Circular NPC faceNPC Template Chain".to_string(),
        summary: "An NPC_ record's faceNPC / template chain loops back on itself, causing an infinite recursion crash or freeze when building FaceGen.".to_string(),
        confidence: Confidence::High,
        suspects,
        evidence: parsed.npc_cycle_clues.clone(),
        advice: vec![
            "Inspect the conflicting NPC_ overrides in FO4IDE Records view and break the circular faceNPC reference.".to_string(),
            "Check NPC overhaul patches to ensure they match the base mod version.".to_string(),
        ],
    })
}

fn build_dll_verdict(parsed: &ParsedCrashReport) -> Option<Verdict> {
    let mut dlls = Vec::new();
    if let Some(module) = &parsed.faulting_module {
        if is_third_party_dll(module) {
            dlls.push((module.clone(), Confidence::High, "Faulting module in exception header".to_string()));
        }
    }
    for frame in parsed.probable_callstack.iter().chain(parsed.call_stack.iter()).take(6) {
        if let Some((module, offset)) = extract_module_plus_offset(frame) {
            if is_third_party_dll(&module)
                && !dlls.iter().any(|(m, _, _)| m.eq_ignore_ascii_case(&module))
            {
                dlls.push((
                    module,
                    Confidence::Medium,
                    format!("Appears near top of call stack (+{offset})"),
                ));
            }
        }
    }
    if dlls.is_empty() {
        return None;
    }
    let top_conf = dlls.iter().map(|(_, c, _)| *c).max().unwrap_or(Confidence::Medium);
    let names: Vec<String> = dlls.iter().map(|(m, _, _)| m.clone()).collect();
    let suspects = dlls
        .iter()
        .map(|(m, conf, reason)| Suspect {
            kind: "dll".to_string(),
            name: m.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: *conf,
            reason: reason.clone(),
        })
        .collect();
    let evidence = dlls
        .iter()
        .map(|(m, _, r)| format!("DLL suspect {m}: {r}"))
        .collect();
    Some(Verdict {
        kind: "dll_crash".to_string(),
        title: format!("Native / F4SE DLL Involved ({})", names.join(", ")),
        summary: format!(
            "A third-party native DLL ({}) was directly on the faulting stack. This typically indicates a game-version mismatch, conflicting F4SE hook, or bug in that DLL plugin.",
            names.join(", ")
        ),
        confidence: top_conf,
        suspects,
        evidence,
        advice: vec![
            "Confirm the DLL matches your exact Fallout 4 runtime version (1.10.163 vs Next-Gen 1.10.984).".to_string(),
            "Temporarily disable the suspect F4SE DLL plugin to verify whether the crash stops.".to_string(),
        ],
    })
}

fn collect_plugin_suspects(
    mod_plugins: &[String],
    loaded_plugins: &[String],
    official_known: bool,
    suspects: &mut Vec<Suspect>,
    evidence: &mut Vec<String>,
) {
    let label = if official_known {
        "Mod plugin"
    } else {
        "Referenced plugin"
    };
    for plugin in mod_plugins {
        let in_load_order = loaded_plugins
            .iter()
            .any(|lp| lp.eq_ignore_ascii_case(plugin));
        let conf = if official_known && in_load_order {
            Confidence::Medium
        } else {
            Confidence::Low
        };
        let reason = if !official_known {
            "Referenced in crash registers/stack (official master classification unavailable; may include vanilla/DLC masters)".to_string()
        } else if in_load_order {
            "Referenced in crash registers/stack and present in active load order".to_string()
        } else {
            "Referenced in crash registers/stack".to_string()
        };
        suspects.push(Suspect {
            kind: "plugin".to_string(),
            name: plugin.clone(),
            form_id: None,
            editor_id: None,
            plugin: Some(plugin.clone()),
            confidence: conf,
            reason: reason.clone(),
        });
        evidence.push(format!("{label} {plugin}: {reason}"));
    }
}

fn collect_record_suspects(
    parsed: &ParsedCrashReport,
    official_known: bool,
    suspects: &mut Vec<Suspect>,
    evidence: &mut Vec<String>,
) {
    let confidence = if official_known {
        Confidence::Medium
    } else {
        Confidence::Low
    };
    for rec in parsed.records.iter().take(8) {
        let label = rec
            .editor_id
            .clone()
            .or_else(|| rec.form_id.clone())
            .unwrap_or_else(|| "UnknownRecord".to_string());
        suspects.push(Suspect {
            kind: "record".to_string(),
            name: label.clone(),
            form_id: rec.form_id.clone(),
            editor_id: rec.editor_id.clone(),
            plugin: rec.plugin.clone(),
            confidence,
            reason: "Active record referenced in crash context".to_string(),
        });
        evidence.push(format!(
            "Record {} (FormID: {}, Plugin: {})",
            label,
            rec.form_id.as_deref().unwrap_or("?"),
            rec.plugin.as_deref().unwrap_or("?")
        ));
    }
}

fn build_plugin_verdict(
    parsed: &ParsedCrashReport,
    loaded_plugins: &[String],
    official_plugins: Option<&[String]>,
) -> Option<Verdict> {
    let official_known = official_plugins.is_some();
    let mod_plugins: Vec<String> = match official_plugins {
        Some(list) => parsed
            .plugins
            .iter()
            .filter(|p| !is_official_plugin(p, list))
            .cloned()
            .collect(),
        None => parsed.plugins.clone(),
    };
    if mod_plugins.is_empty() && parsed.records.is_empty() {
        return None;
    }
    let mut suspects = Vec::new();
    let mut evidence = Vec::new();
    collect_plugin_suspects(&mod_plugins, loaded_plugins, official_known, &mut suspects, &mut evidence);
    collect_record_suspects(parsed, official_known, &mut suspects, &mut evidence);

    let confidence = if official_known && !mod_plugins.is_empty() && !parsed.records.is_empty() {
        Confidence::Medium
    } else {
        Confidence::Low
    };
    let title = if mod_plugins.is_empty() {
        "Referenced Game Record in Crash Context".to_string()
    } else if official_known {
        format!("Probable Mod Plugin Culprit ({})", mod_plugins.join(", "))
    } else {
        format!("Referenced Plugins in Crash Context ({})", mod_plugins.join(", "))
    };
    let summary = if official_known {
        "Non-vanilla plugin(s) or records appeared directly in the crash stack/registers and are the primary suspects to inspect.".to_string()
    } else {
        "Plugin(s) or records appeared in the crash stack/registers, but official master classification was unavailable (Radicle not loaded), so vanilla/DLC masters could not be filtered out.".to_string()
    };
    let mut advice = vec![
        "Open the suspect plugin(s) and FormID(s) in FO4IDE Records view to inspect overrides and broken references.".to_string(),
        "Run Scan Conflicts in FO4IDE to check for conflicting edits on the referenced FormIDs.".to_string(),
    ];
    if !official_known {
        advice.push(
            "Load radicle.dll to enable official master classification and separate vanilla masters from third-party mod suspects.".to_string(),
        );
    }
    Some(Verdict {
        kind: "probable_plugin".to_string(),
        title,
        summary,
        confidence,
        suspects,
        evidence,
        advice,
    })
}

fn build_asset_verdict(parsed: &ParsedCrashReport) -> Option<Verdict> {
    if parsed.meshes.is_empty() {
        return None;
    }
    let suspects: Vec<Suspect> = parsed
        .meshes
        .iter()
        .take(8)
        .map(|m| Suspect {
            kind: "mesh".to_string(),
            name: m.clone(),
            form_id: None,
            editor_id: None,
            plugin: None,
            confidence: Confidence::Medium,
            reason: "Mesh or animation asset referenced in crash context".to_string(),
        })
        .collect();
    let evidence = parsed
        .meshes
        .iter()
        .take(8)
        .map(|m| format!("Asset clue: {m}"))
        .collect();
    Some(Verdict {
        kind: "asset_clue".to_string(),
        title: "Referenced Mesh / Animation Asset".to_string(),
        summary: "A NIF mesh or HKX animation file appeared in the crash context; malformed meshes or mismatched skeletons frequently cause instant CTDs.".to_string(),
        confidence: Confidence::Medium,
        suspects,
        evidence,
        advice: vec![
            "Inspect the referenced .nif / .hkx asset in FO4IDE Assets / Preview to verify it parses cleanly.".to_string(),
        ],
    })
}

fn build_fallback_verdict(parsed: &ParsedCrashReport) -> Verdict {
    let is_freeze = parsed.report_kind == ReportKind::Freeze;
    let title = if is_freeze {
        "Unclassified Freeze / Hang Report".to_string()
    } else {
        "Unclassified Crash Report".to_string()
    };
    let summary = match (&parsed.exception_code, &parsed.faulting_module) {
        (Some(code), Some(module)) => format!(
            "Report recorded {code} in {module} with no specific mod plugin, BA2, or asset culprit isolated."
        ),
        (Some(code), None) => format!(
            "Report recorded {code} with no specific mod plugin, BA2, or asset culprit isolated."
        ),
        _ => "Report did not contain a recognizable faulting mod, DLL, or corrupt archive signature.".to_string(),
    };
    let mut evidence = Vec::new();
    if let Some(code) = &parsed.exception_code {
        evidence.push(format!("Exception: {code}"));
    }
    if let Some(module) = &parsed.faulting_module {
        evidence.push(format!("Faulting module: {module}"));
    }
    for frame in parsed.probable_callstack.iter().take(3) {
        evidence.push(format!("Top frame: {frame}"));
    }
    Verdict {
        kind: if is_freeze {
            "unclassified_freeze".to_string()
        } else {
            "unclassified_crash".to_string()
        },
        title,
        summary,
        confidence: Confidence::Low,
        suspects: Vec::new(),
        evidence,
        advice: vec![
            "Run BA2 integrity checks across your Data/MO2 archives and Check for Errors on the active load order.".to_string(),
            "If using Dump Diver or Buffout 4, ensure PDB symbols and full stack/register logging are enabled.".to_string(),
        ],
    }
}

fn resolve_loaded_plugins(parsed: &ParsedCrashReport, loaded_plugins: &[String]) -> Vec<String> {
    let mut out = Vec::new();
    for p in parsed.plugins.iter().chain(parsed.load_order_plugins.iter()) {
        if loaded_plugins.iter().any(|lp| lp.eq_ignore_ascii_case(p))
            && !out.iter().any(|x: &String| x.eq_ignore_ascii_case(p))
        {
            out.push(p.clone());
        }
    }
    out
}

fn is_official_plugin(name: &str, official_plugins: &[String]) -> bool {
    let trimmed = name.trim();
    official_plugins
        .iter()
        .any(|official| official.eq_ignore_ascii_case(trimmed))
}

fn is_third_party_dll(module: &str) -> bool {
    let lower = module.trim().to_ascii_lowercase();
    lower.ends_with(".dll") && !SYSTEM_MODULES.contains(&lower.as_str())
}
