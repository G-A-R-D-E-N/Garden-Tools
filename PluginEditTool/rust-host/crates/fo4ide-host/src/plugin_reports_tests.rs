use std::sync::{Arc, RwLock};

use serde_json::{json, Value};

use super::{decode, invoke, PapyrusLogTarget};
use crate::rpc::RpcTarget;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;
use crate::workspace_target::WorkspaceTarget;

fn workspace() -> WorkspaceTarget {
    WorkspaceTarget::new(
        RadicleRuntime::without_library(),
        Arc::new(RwLock::new(Settings::default())),
    )
}

fn refusal(method: &str, args: &[Value]) -> String {
    invoke(&workspace(), method, args)
        .expect("method is routed")
        .expect_err("refused")
        .kind
}

#[test]
fn replies_carry_the_native_result_or_refusal() {
    assert_eq!(decode(r#"{"result":"{\"Lines\":1}"}"#).unwrap(), json!("{\"Lines\":1}"));
    let error = decode(r#"{"error":{"code":"NoPluginsLoaded","message":"Load plugins."}}"#).unwrap_err();
    assert_eq!((error.kind.as_str(), error.message.as_str()), ("NoPluginsLoaded", "Load plugins."));
}

#[test]
fn patcher_ini_calls_are_routed() {
    assert_eq!(refusal("PatcherIniValidate", &[json!("robco"), json!(""), Value::Null]), "RadicleUnavailable");
    assert_eq!(refusal("PatcherIniAddEntry", &[json!("robco"), json!(""), json!([])]), "RadicleUnavailable");
    assert_eq!(refusal("LootCleaningReport", &[json!("A.esp")]), "RadicleUnavailable");
    assert!(invoke(&workspace(), "NotAReport", &[]).is_none());
}

// Catches an inspection report that the host never routes to Radicle.
#[test]
fn inspection_reports_are_routed() {
    for method in ["RuntimeHazards", "ExplainRecord", "QuestStatus"] {
        assert_eq!(refusal(method, &[json!("A.esp")]), "RadicleUnavailable", "{method}");
    }
}

#[test]
fn patch_rules_apply_needs_a_target_name() {
    assert_eq!(refusal("PatchRulesApply", &[json!("  "), json!("{}")]), "TargetPluginMissing");
    assert_eq!(refusal("PatchRulesApply", &[json!("../Fallout4"), json!("{}")]), "InvalidArgument");
    assert_eq!(refusal("PatchRulesPreview", &[json!("{}")]), "RadicleUnavailable");
}

#[test]
fn patch_rules_preview_checks_the_target_name_like_apply() {
    assert_eq!(
        refusal("PatchRulesPreview", &[json!("{}"), json!(""), json!("../Fallout4")]),
        "InvalidArgument"
    );
}

#[test]
fn papyrus_log_target_routes_only_its_methods() {
    let target = PapyrusLogTarget(Arc::new(workspace()));
    for (method, kind) in [("AnalyzeLog", "RadicleUnavailable"), ("ScriptShadows", "RadicleUnavailable"), ("Nope", "UnknownMethod")] {
        assert_eq!(target.invoke(method, &[]).unwrap_err().kind, kind, "{method}");
    }
}

#[test]
fn patcher_ini_refuses_to_read_a_path_that_leaves_the_roots() {
    let args = [json!("spid"), Value::Null, json!("../secret_DISTR.ini")];
    assert_eq!(refusal("PatcherIniPreview", &args), "PathOutsideAllowedRoots");
}
