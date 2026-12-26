use std::path::PathBuf;

use serde_json::{json, Value};

use super::{is_safe_base_ref, is_safe_check_name, resolve_tier, DebugChecksTarget};
use crate::debug_checks_run::Run;
use crate::rpc::RpcTarget;

fn missing() -> DebugChecksTarget {
    DebugChecksTarget::new(PathBuf::from("no-such-folder/rdf.ps1"))
}

fn reply(method: &str) -> Value {
    let reply = missing().invoke(method, &[]).unwrap();
    serde_json::from_str(reply.as_str().unwrap()).unwrap()
}

#[test]
fn a_missing_script_refuses_work_but_still_reports_status() {
    for method in ["List", "Results", "Tests", "Start"] {
        assert_eq!(missing().invoke(method, &[]).unwrap_err().kind, "RdfMissing", "{method}");
    }
    assert_eq!(reply("Status")["scriptFound"], json!(false));
    assert_eq!(reply("Status")["run"]["exitCode"], json!(-1));
    assert_eq!(reply("Cancel"), json!({"cancelled": false}));
    assert_eq!(missing().invoke("Nope", &[]).unwrap_err().kind, "UnknownMethod");
}

#[test]
fn names_that_could_reach_the_shell_are_refused() {
    assert!(is_safe_check_name("Ns.Class.Test(x: 1)"));
    for name in ["", "-All", "a\"b", "a`b", "a$b", "a\nb"] {
        assert!(!is_safe_check_name(name), "{name}");
    }
    assert!(is_safe_base_ref("origin/main~1"));
    for reference in ["", "-x", "a..b", "a b", "a;b"] {
        assert!(!is_safe_base_ref(reference), "{reference}");
    }
}

#[test]
fn the_default_tier_is_fast_and_unknown_tiers_are_refused() {
    let found = json!({"id": "quests", "tiers": ["full", "fast"]});
    assert_eq!(resolve_tier(&found, "").unwrap(), "fast");
    assert_eq!(resolve_tier(&found, "FULL").unwrap(), "full");
    assert_eq!(resolve_tier(&found, "deep").unwrap_err().kind, "UnknownTier");
}

#[test]
fn events_update_one_row_per_test_and_missing_boxes_are_reported() {
    let mut run = Run { active: true, ..Run::default() };
    run.apply(&json!({"event": "plan", "boxes": ["a", "b"]}), Value::Null);
    run.apply(&json!({"event": "start", "box": "a"}), Value::Null);
    run.apply(&json!({"event": "test", "name": "t", "status": "run"}), Value::Null);
    run.apply(&json!({"event": "test", "name": "t", "status": "pass", "seconds": 2}), Value::Null);
    run.apply(&json!({"event": "done", "status": "PASS", "exit_code": 0}), Value::Null);
    run.finish(Ok(1));
    assert_eq!(run.tests, vec![json!({"box": "a", "name": "t", "status": "pass", "seconds": 2})]);
    assert_eq!(run.results[0]["box"], "a");
    assert_eq!(run.error, "1 of 2 boxes did not report");
}
