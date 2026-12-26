use serde_json::json;

use super::*;
use crate::runtime::RadicleRuntime;

fn target() -> CellTarget {
    CellTarget::new(RadicleRuntime::without_library())
}

#[test]
fn every_ported_read_reaches_a_handler() {
    for method in [
        "GetReferenceRelations",
        "CheckNavmesh",
        "GetNavmeshAudit",
        "PlanCellCleanup",
        "GetWorldRegions",
        "FindPlacedBatchTargets",
        "PlanCollection",
        "ValidateWorkshopSetup",
        "GetWorldTerrain",
        "GetDistantLand",
        "ExportWorldHeightmap",
    ] {
        let err = target().invoke_reads(method, &[]).unwrap_err();
        assert_ne!(err.kind, "UnknownMethod", "{method}");
    }
}

#[test]
fn audit_counts_every_finding_but_pages_the_items() {
    let report = json!({
        "navmeshes": 1,
        "findings": [{ "kind": "brokenLink" }, { "kind": "island" }, { "kind": "island" }],
    });
    let paging = NavPaging { offset: 1, limit: 1 };
    let out = audit_json(report, "cell", "000800:A.esm".to_string(), &paging);
    assert_eq!(out["total"], 3);
    assert_eq!(out["islands"], 2);
    assert_eq!(out["brokenLinks"], 1);
    assert_eq!(out["items"], json!([{ "kind": "island" }]));
    assert_eq!(out["truncated"], true);
}

#[test]
fn a_workshop_reply_keeps_the_context_keywords() {
    let keywords = json!([{ "name": "WorkshopLinkedPrimitive", "required": true, "found": true }]);
    let report = json!({ "issues": [], "linkedPrimitive": null, "location": null });
    let out = workshop_report(report, &json!({ "keywords": keywords }));
    assert_eq!(out["keywords"], keywords);
    assert_eq!(out["location"], "");
}

#[test]
fn cleanup_refuses_excess_without_a_count() {
    let args = [json!("000800:A.esm"), json!("Patch.esp"), json!("excess")];
    let err = target().invoke_reads("PlanCellCleanup", &args).unwrap_err();
    assert_eq!(err.kind, "CellCleanupArgumentsInvalid");
}

#[test]
fn heightmap_export_refuses_another_file_type_whatever_the_format() {
    let args = [json!("000800:A.esm"), json!("C:/out/Patch.esp"), json!({"format": "png"})];
    let err = target().invoke_reads("ExportWorldHeightmap", &args).unwrap_err();
    assert_eq!(err.kind, "HeightmapFormatUnknown");
}

#[test]
fn heightmap_export_for_a_new_file_stays_in_the_roots_and_replaces_nothing() {
    let (root, outside) = (tempfile::tempdir().unwrap(), tempfile::tempdir().unwrap());
    let target = target();
    target.settings.write().unwrap().output_folder = root.path().to_string_lossy().into_owned();
    let kind = |path: std::path::PathBuf, new_files_only: bool| {
        let args = [json!("000800:A.esm"), json!(path.to_string_lossy()), json!({}), json!(new_files_only)];
        target.invoke_reads("ExportWorldHeightmap", &args).unwrap_err().kind
    };
    assert_eq!(kind(outside.path().join("world.png"), true), "OutputDirNotAllowed");

    std::fs::write(root.path().join("taken.png"), b"image").unwrap();
    assert_eq!(kind(root.path().join("taken.png"), true), "OutputExists");
    std::fs::write(root.path().join("half.png.heightmap.json"), b"{}").unwrap();
    assert_eq!(kind(root.path().join("half.png"), true), "OutputExists");
    assert_eq!(kind(root.path().join("new.png"), true), "EnvironmentNotLoaded");

    assert_eq!(kind(root.path().join("taken.png"), false), "EnvironmentNotLoaded");
    assert_eq!(kind(outside.path().join("world.png"), false), "EnvironmentNotLoaded");
}

#[test]
fn heightmap_export_refuses_a_stream_name() {
    let args = [json!("000800:A.esm"), json!("C:/out/taken.png:x.png"), json!({})];
    let err = target().invoke_reads("ExportWorldHeightmap", &args).unwrap_err();
    assert_eq!(err.kind, "InvalidArguments");
}

#[test]
fn heightmap_export_refuses_the_game_data_folder() {
    let target = target();
    let data = std::env::temp_dir().join("fo4ide-heightmap-data");
    target.runtime.env_state.write().unwrap().data_folder = data.to_string_lossy().into_owned();
    let args = [json!("000800:A.esm"), json!(data.join("world.png").to_string_lossy()), json!({})];
    let err = target.invoke_reads("ExportWorldHeightmap", &args).unwrap_err();
    assert_eq!(err.kind, "GameDataWriteBlocked");
}
