use std::fs;
use std::io::Write;
use std::path::PathBuf;
use std::sync::{Arc, RwLock};
use std::time::{SystemTime, UNIX_EPOCH};

use fo4ide_host::diagnostics::{
    analyze_crash_report_text, Confidence, CrashReportFormat, ReportKind,
};
use fo4ide_host::diagnostics_target::DiagnosticsTarget;
use fo4ide_host::mcp::McpServer;
use fo4ide_host::rpc::{RpcDispatcher, RpcTarget};
use fo4ide_host::runtime::{LoadedEnvironmentState, RadicleRuntime};
use fo4ide_host::settings::Settings;
use serde_json::{json, Value};

fn make_temp_file(name: &str, bytes: &[u8]) -> PathBuf {
    let stamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap()
        .as_nanos();
    let path = std::env::temp_dir().join(format!("fo4ide_diag_{stamp}_{name}"));
    let mut f = fs::File::create(&path).unwrap();
    f.write_all(bytes).unwrap();
    path
}

fn unavailable_runtime() -> RadicleRuntime {
    RadicleRuntime {
        library: None,
        load_error: None,
        env_state: Arc::new(RwLock::new(LoadedEnvironmentState::default())),
    }
}

fn synthetic_hex_id(value: u32) -> String {
    format!("{value:08X}")
}

fn synthetic_prefixed_hex(value: u32) -> String {
    format!("0x{value:08X}")
}

#[test]
fn check_ba2_integrity_returns_radicle_unavailable_without_dll() {
    let sample_path = make_temp_file("sample.ba2", b"BTDX");
    let target = DiagnosticsTarget::new(
        unavailable_runtime(),
        Arc::new(RwLock::new(Settings::default())),
    );
    let err = target
        .invoke(
            "CheckBa2Integrity",
            &[json!([sample_path.to_string_lossy()])],
        )
        .unwrap_err();
    assert_eq!(err.kind, "RadicleUnavailable");
    let _ = fs::remove_file(sample_path);
}

#[test]
fn parses_buffout4_log_and_ranks_plugin_dll_and_mesh_verdicts() {
    let dll_addr = format!("0x{:012X}", 140_699_140_544_120u64);
    let exe_addr = format!("0x{:012X}", 140_694_538_686_464u64);
    let dll_offset = format!("+0x{:06X}", 4779u32);
    let exe_offset = format!("+0x{:06X}", 8192u32);
    let record_form_id = synthetic_prefixed_hex(83_890_740u32);
    let log = format!(
        r#"
GameRuntime v1.10.163
Buffout 4 v1.28.6
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at {dll_addr} BrokenModPlugin.dll{dll_offset}

PROBABLE CALL STACK:
    [ 0] {dll_addr} BrokenModPlugin.dll{dll_offset}
    [ 1] {exe_addr} GameRuntime.exe{exe_offset}

REGISTERS:
    RAX 0x1234 (TESNPC*)
        File: "BaseGame.esm"
    RBX 0x5678 (TESNPC*)
        File: "ExampleMod.esp"
        Form ID: {record_form_id}
        Editor ID: "OverhaulRaiderBoss"
        Name: "meshes\actors\character\RaiderBoss.nif"

PLUGINS:
    [00] BaseGame.esm
    [05] ExampleMod.esp
"#
    );
    let result = analyze_crash_report_text(
        &log,
        &["BaseGame.esm".to_string(), "ExampleMod.esp".to_string()],
        Some(&["BaseGame.esm".to_string()]),
        &[],
    );
    assert_eq!(result.format, CrashReportFormat::Buffout4Log);
    assert_eq!(result.report_kind, ReportKind::Crash);
    assert_eq!(
        result.exception_code.as_deref(),
        Some("EXCEPTION_ACCESS_VIOLATION")
    );
    assert_eq!(
        result.faulting_module.as_deref(),
        Some("BrokenModPlugin.dll")
    );
    assert_eq!(result.top_confidence, Confidence::High);
    assert!(result.verdicts.iter().any(|v| v.kind == "dll_crash"));
    let plugin_verdict = result
        .verdicts
        .iter()
        .find(|v| v.kind == "probable_plugin")
        .expect("should produce probable_plugin verdict");
    assert!(plugin_verdict.title.contains("ExampleMod.esp"));
    assert!(!plugin_verdict.title.contains("BaseGame.esm"));
    assert!(result.verdicts.iter().any(|v| v.kind == "asset_clue"));
    assert!(result.resolved_plugins.iter().any(|p| p == "ExampleMod.esp"));
}

#[test]
fn parses_dump_diver_json_freeze_with_ba2_and_facenpc_cycle() {
    let first_id = synthetic_hex_id(107_187u32);
    let second_id = synthetic_hex_id(83_888_128u32);
    let prefixed_second = synthetic_prefixed_hex(83_888_128u32);
    let report = json!({
        "reportType": "freeze",
        "faultingModule": "GameRuntime.exe",
        "truncatedArchives": ["BrokenTextures - Main.ba2"],
        "faceNpcCycle": [first_id, second_id, first_id],
        "missingMasters": ["MissingFramework.esm"],
        "records": [
            {
                "formId": prefixed_second,
                "editorId": "BrokenFaceNpc",
                "plugin": "FacePatch.esp",
                "type": "NPC_"
            }
        ]
    })
    .to_string();

    let result = analyze_crash_report_text(&report, &["FacePatch.esp".to_string()], None, &[]);
    assert_eq!(result.format, CrashReportFormat::DumpDiverJson);
    assert_eq!(result.report_kind, ReportKind::Freeze);
    assert_eq!(result.top_confidence, Confidence::High);
    assert!(result.verdicts.iter().any(|v| v.kind == "ba2_truncation"));
    assert!(result.verdicts.iter().any(|v| v.kind == "npc_face_cycle"));
    assert!(result.verdicts.iter().any(|v| v.kind == "missing_master"));
    assert!(result.verdicts.iter().any(|v| v.kind == "probable_plugin"));
}

#[test]
fn rpc_target_analyzes_inline_and_file_reports() {
    let target = DiagnosticsTarget::new(
        unavailable_runtime(),
        Arc::new(RwLock::new(Settings::default())),
    );
    let inline = target
        .invoke(
            "AnalyzeCrashReport",
            &[json!("Unhandled exception EXCEPTION_ACCESS_VIOLATION at GameRuntime.exe+0x10")],
        )
        .unwrap();
    assert_eq!(inline["reportKind"], "crash");
    assert_eq!(inline["topConfidence"], "low");
    assert_eq!(inline["verdicts"][0]["kind"], "unclassified_crash");

    let path = make_temp_file(
        "report.json",
        br#"{"reportType":"freeze","missingMasters":["WorkshopFramework.esm"]}"#,
    );
    let from_file = target
        .invoke("AnalyzeCrashReport", &[json!(path.to_string_lossy())])
        .unwrap();
    assert_eq!(from_file["reportKind"], "freeze");
    assert_eq!(from_file["topConfidence"], "high");
    assert_eq!(from_file["verdicts"][0]["kind"], "missing_master");
    let _ = fs::remove_file(path);
}

#[test]
fn mcp_server_exposes_and_invokes_diagnostics_tools() {
    let dispatcher = RpcDispatcher::new();
    dispatcher
        .register_target(
            "diagnostics",
            Arc::new(DiagnosticsTarget::new(
                unavailable_runtime(),
                Arc::new(RwLock::new(Settings::default())),
            )),
        )
        .unwrap();
    let mcp = McpServer::with_default_tools(dispatcher);
    let list_reply: Value = serde_json::from_str(
        &mcp.handle_line(r#"{"jsonrpc":"2.0","id":1,"method":"tools/list"}"#)
            .unwrap(),
    )
    .unwrap();
    let names: Vec<&str> = list_reply["result"]["tools"]
        .as_array()
        .unwrap()
        .iter()
        .filter_map(|t| t["name"].as_str())
        .collect();
    assert!(names.contains(&"analyze_crash_report"));
    assert!(names.contains(&"check_ba2_integrity"));

    let call_req = json!({
        "jsonrpc": "2.0",
        "id": 2,
        "method": "tools/call",
        "params": {
            "name": "analyze_crash_report",
            "arguments": {
                "report": "{\"reportType\":\"crash\",\"missingMasters\":[\"DlcPack.esm\"]}"
            }
        }
    })
    .to_string();
    let call_reply: Value =
        serde_json::from_str(&mcp.handle_line(&call_req).unwrap()).unwrap();
    assert_eq!(call_reply["result"]["isError"], false);
    let text = call_reply["result"]["content"][0]["text"].as_str().unwrap();
    assert!(text.contains("missing_master"));
    assert!(text.contains("DlcPack.esm"));
}

#[test]
fn unavailable_official_plugins_lowers_confidence_and_avoids_mod_culprit_claim() {
    let record_form_id = synthetic_prefixed_hex(0x0001_0001u32);
    let log = format!(
        r#"
GameRuntime v1.10.163
Buffout 4 v1.28.6
Unhandled exception "EXCEPTION_ACCESS_VIOLATION" at 0x00007FF700001000 GameRuntime.exe+0x1000

REGISTERS:
    RAX 0x1234 (TESNPC*)
        File: "BaseGame.esm"
        Form ID: {record_form_id}
        Editor ID: "VanillaNpc"

PLUGINS:
    [00] BaseGame.esm
"#
    );
    let result = analyze_crash_report_text(
        &log,
        &["BaseGame.esm".to_string()],
        None,
        &[],
    );
    let plugin_verdict = result
        .verdicts
        .iter()
        .find(|v| v.kind == "probable_plugin")
        .expect("should produce plugin verdict");
    assert_eq!(plugin_verdict.confidence, Confidence::Low);
    assert!(!plugin_verdict.title.contains("Mod Plugin Culprit"));
    assert!(plugin_verdict
        .summary
        .contains("official master classification was unavailable"));
    assert!(plugin_verdict
        .suspects
        .iter()
        .all(|s| s.confidence == Confidence::Low));
}
