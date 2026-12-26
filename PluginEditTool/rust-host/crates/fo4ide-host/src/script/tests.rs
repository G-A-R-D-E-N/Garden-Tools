use std::sync::atomic::Ordering;
use std::sync::{Arc, Mutex};
use std::time::Duration;

use serde_json::{json, Value};

use crate::events::EventBus;
use crate::script::gate;
use crate::script::run::execute;
use crate::script::runs::ScriptRuns;
use crate::script::state::{HostCall, RunContext, RunControl, RunOptions, RunSummary};

type Calls = Arc<Mutex<Vec<String>>>;

fn fake_host() -> (HostCall, Calls) {
    let calls = Calls::default();
    let seen = calls.clone();
    let host: HostCall = Arc::new(move |target: &str, method: &str, _: &[Value]| -> Result<Value, String> {
        seen.lock().unwrap().push(format!("{target}.{method}"));
        Ok(match method {
            "GetEditablePlugins" => json!(["Patch.esp", "Other.esp"]),
            "GetActivePlugins" => json!(["Base.esm", "Patch.esp"]),
            "GetLoadOrderSummary" => json!({ "pluginDetails": [
                { "Name": "Base.esm", "LoadOrder": 0 }, { "Name": "Patch.esp", "LoadOrder": 1 } ] }),
            "List" => json!({ "masters": [] }),
            "CreateRecord" => json!({ "formKey": "000800:Patch.esp" }),
            "SavePlugin" => json!("Saved"),
            "AddMasters" => json!({ "ok": true }),
            "GetEditStamp" => json!("1:0"),
            "ListDirtyPlugins" => json!({ "plugins": [{ "name": "Other.esp", "dirty": true }] }),
            "GetConflictMatrix" => json!([{ "plugin": "Patch.esp", "flags": 0, "fields": [] }]),
            "SetRecordFlags" => json!({ "ok": true }),
            other => return Err(format!("unexpected {other}")),
        })
    });
    (host, calls)
}

fn options(source: &str, extra: Value) -> RunOptions {
    let mut object = json!({ "source": source, "targetPlugin": "Patch.esp", "dryRun": false });
    for (key, value) in extra.as_object().into_iter().flatten() {
        object[key.as_str()] = value.clone();
    }
    RunOptions::parse(&[object]).unwrap()
}

fn run_with(options: RunOptions) -> (RunSummary, Vec<String>) {
    let (host, calls) = fake_host();
    let summary = execute(options, host, Arc::new(RunControl::default()));
    let calls = calls.lock().unwrap().clone();
    (summary, calls)
}

fn run(source: &str, extra: Value) -> (RunSummary, Vec<String>) {
    run_with(options(source, extra))
}

fn count(calls: &[String], name: &str) -> usize {
    calls.iter().filter(|call| *call == name).count()
}

#[test]
fn sandbox_exposes_only_the_whitelisted_libraries() {
    let source = r#"
        for _, name in ipairs({ "io", "os", "debug", "package", "module", "load", "loadfile", "dofile",
            "require", "collectgarbage", "coroutine", "xpcall", "warn", "xe", "X" }) do
          assert(_G[name] == nil, name .. " is reachable")
        end
        assert(string.dump == nil and ("").dump == nil)
        assert(table.concat and math.floor and utf8.char and pcall and print)
    "#;
    let (summary, _) = run(source, json!({}));
    assert_eq!(summary.status, "completed", "{}", summary.error);
}

#[test]
fn finalizers_bytecode_and_bad_syntax_are_refused() {
    let (summary, _) = run("setmetatable({}, { __gc = function() end })", json!({}));
    assert_eq!(summary.status, "failed");
    assert!(summary.error.contains("__gc"), "{}", summary.error);
    for source in ["\u{1b}Lua", "this is not lua"] {
        assert_eq!(run(source, json!({})).0.status, "failed", "{source:?}");
    }
}

#[test]
fn time_and_memory_limits_cannot_be_swallowed() {
    let mut limited = options("while true do pcall(function() while true do end end) end", json!({}));
    limited.time_limit = Duration::from_millis(200);
    assert_eq!(run_with(limited).0.status, "timedOut");

    let source = "local t = {} while true do pcall(function() t[#t + 1] = string.rep('x', 1000) end) end";
    let mut limited = options(source, json!({ "timeLimitSeconds": 60 }));
    limited.memory_limit = 8 * 1024 * 1024;
    assert_eq!(run_with(limited).0.status, "outOfMemory");
}

#[test]
fn the_write_limit_stops_the_run_even_under_pcall() {
    let source = "local f = TargetFile() for i = 1, 5 do pcall(function() f:AddRecord('GLOB', 'G' .. i) end) end";
    let (summary, calls) = run(source, json!({ "maxWrites": 2 }));
    assert_eq!(summary.status, "writeCapReached");
    assert_eq!(summary.writes, 2);
    assert_eq!(count(&calls, "backend.CreateRecord"), 2);
}

#[test]
fn a_dry_run_calls_no_mutating_operation() {
    let source = "local r = TargetFile():AddRecord('GLOB', 'A') r:Remove() AddNewFile('Fresh'):AddRecord('GLOB', 'B')";
    let (summary, calls) = run(source, json!({ "dryRun": true, "save": true }));
    assert_eq!(summary.status, "completed", "{}", summary.error);
    assert_eq!((summary.writes, summary.would_change), (0, 4));
    assert!(summary.saved.is_empty());
    let reads = ["backend.GetLoadOrderSummary", "backend.GetEditablePlugins"];
    assert!(calls.iter().all(|call| reads.contains(&call.as_str())), "{calls:?}");
    assert!(RunOptions::parse(&[json!({ "source": "x" })]).unwrap().dry_run);
}

#[test]
fn operations_outside_the_allowlists_are_denied() {
    let (host, calls) = fake_host();
    let context = RunContext::new(options("x", json!({ "dryRun": true })), host, Arc::default());
    for op in ["backend.SavePlugin", "workspace.SavePlugin", "backend.ApplyRecordJson", "records.SetRecordFlagBits"] {
        let error = gate::call(&context, op, &[json!("Patch.esp")]).unwrap_err();
        assert!(error.contains("not available"), "{op}: {error}");
    }
    assert!(calls.lock().unwrap().is_empty());
}

#[test]
fn writes_outside_the_target_or_without_a_host_operation_are_refused() {
    let cases = [
        ("AddRecord(FileByName('Base.esm'), 'GLOB', 'X')", "not writable"),
        ("TargetFile():AddRecord('GLOB', 'A', { value = 1 })", "payload field value"),
    ];
    for (source, expected) in cases {
        for dry_run in [false, true] {
            let (summary, calls) = run(source, json!({ "dryRun": dry_run }));
            assert_eq!(summary.status, "failed", "{source}");
            assert!(summary.error.contains(expected), "{source}: {}", summary.error);
            assert_eq!(count(&calls, "backend.SetRecordField"), 0);
        }
    }
}

#[test]
fn saves_only_after_a_completed_run() {
    let source = "TargetFile():AddRecord('GLOB', 'A')";
    let (summary, calls) = run(source, json!({ "save": true }));
    assert_eq!(summary.saved, vec!["Patch.esp".to_string()], "{}", summary.error);
    assert_eq!(calls.last().map(String::as_str), Some("backend.SavePlugin"));

    let (summary, calls) = run(&format!("{source} error('boom')"), json!({ "save": true }));
    assert_eq!(summary.status, "failed");
    assert!(summary.error.contains("boom"), "{}", summary.error);
    assert_eq!(count(&calls, "backend.SavePlugin"), 0);
}

#[test]
fn a_script_adds_a_missing_master_to_its_target() {
    let (summary, calls) = run("assert(TargetFile():AddMaster('Base.esm'))", json!({}));
    assert_eq!(summary.status, "completed", "{}", summary.error);
    assert_eq!(count(&calls, "backend.AddMasters"), 1);
}

type Sent = Arc<Mutex<Vec<Value>>>;

fn recording_host(signature: &'static str) -> (HostCall, Sent) {
    let (inner, _) = fake_host();
    let sent = Sent::default();
    let seen = sent.clone();
    let host: HostCall = Arc::new(move |target: &str, method: &str, args: &[Value]| -> Result<Value, String> {
        match method {
            "GetConflictMatrix" => Ok(json!([{ "plugin": "Patch.esp", "signature": signature, "fields": [] }])),
            "RemoveFormLinkListElement" | "SetRecordEditorId" | "SetRecordField" => {
                seen.lock().unwrap().push(json!([method, args]));
                Ok(json!({ "ok": true }))
            }
            _ => inner(target, method, args),
        }
    });
    (host, sent)
}

#[test]
fn a_script_changes_an_editor_id_through_its_own_host_operation() {
    let (host, sent) = recording_host("GLOB");
    let source = "TargetFile():AddRecord('GLOB', 'A'):SetEditorID('B')";
    let summary = execute(options(source, json!({})), host, Arc::new(RunControl::default()));
    assert_eq!(summary.status, "completed", "{}", summary.error);
    let expected = json!(["SetRecordEditorId", ["Patch.esp", "000800:Patch.esp", "B"]]);
    assert_eq!(*sent.lock().unwrap(), vec![expected]);
}

#[test]
fn a_user_script_removes_a_form_list_entry() {
    let (host, sent) = recording_host("FLST");
    let source = "TargetFile():AddRecord('FLST', 'A'):RemoveFormListEntry(2)";
    let summary = execute(options(source, json!({})), host, Arc::new(RunControl::default()));
    assert_eq!(summary.status, "completed", "{}", summary.error);
    let expected = json!([
        "RemoveFormLinkListElement",
        ["Patch.esp", "000800:Patch.esp", "FLST\\Items", 2, "1:0"]
    ]);
    assert_eq!(*sent.lock().unwrap(), vec![expected]);
}

#[test]
fn a_form_list_entry_is_removed_by_index_under_the_edit_stamp() {
    let (host, sent) = recording_host("FLST");
    let context = RunContext::new(options("x", json!({})), host, Arc::default());
    let remove = |index: Value| {
        let args = [json!("Patch.esp"), json!("000800:Patch.esp"), index];
        gate::call(&context, "backend.RemoveFormListEntry", &args)
    };
    for bad in [json!(-1), json!(1.5), json!("2"), Value::Null] {
        assert!(remove(bad.clone()).unwrap_err().contains("index"), "{bad}");
    }
    assert!(sent.lock().unwrap().is_empty());
    remove(json!(2)).unwrap();
    let expected = json!([
        "RemoveFormLinkListElement",
        ["Patch.esp", "000800:Patch.esp", "FLST\\Items", 2, "1:0"]
    ]);
    assert_eq!(*sent.lock().unwrap(), vec![expected]);
}

#[test]
fn a_form_list_removal_refuses_other_record_types() {
    let (host, sent) = recording_host("KYWD");
    let context = RunContext::new(options("x", json!({})), host, Arc::default());
    let args = [json!("Patch.esp"), json!("000800:Patch.esp"), json!(0)];
    let error = gate::call(&context, "backend.RemoveFormListEntry", &args).unwrap_err();
    assert!(error.contains("FLST"), "{error}");
    assert!(sent.lock().unwrap().is_empty());
}

#[test]
fn a_huge_error_is_clipped_like_a_log_line() {
    let (summary, _) = run("error(string.rep('x', 200000))", json!({}));
    assert_eq!(summary.status, "failed");
    assert!(summary.error.len() <= 64 * 1024, "{}", summary.error.len());
}

#[test]
fn a_successful_pcall_may_return_the_out_of_memory_text() {
    let source = "assert(pcall(function() return 'not enough memory' end))";
    assert_eq!(run(source, json!({})).0.status, "completed");
}

#[test]
fn a_write_run_refuses_a_selected_plugin_with_unsaved_edits() {
    let (summary, calls) = run("x = 1", json!({ "targetPlugin": "other.ESP" }));
    assert_eq!(summary.status, "failed");
    assert!(summary.error.contains("Other.esp has unsaved edits; save first"), "{}", summary.error);
    assert_eq!(calls, ["backend.ListDirtyPlugins"]);
    let (dry, _) = run("x = 1", json!({ "targetPlugin": "Other.esp", "dryRun": true }));
    assert_eq!(dry.status, "completed", "{}", dry.error);
}

#[test]
fn run_sync_returns_the_summary_with_its_log() {
    let runs = ScriptRuns::new(fake_host().0, EventBus::default());
    let reply = runs.run_sync(&[json!({ "source": "print('hello')" })]).unwrap();
    assert_eq!(reply["status"], json!("completed"), "{reply}");
    assert_eq!((&reply["log"], &reply["logOmitted"]), (&json!(["hello"]), &json!(0)));
    assert!(runs.run_sync(&[json!({ "source": "x = 1" })]).is_ok());
}

#[test]
fn a_flag_write_takes_the_edit_stamp_before_it_reads() {
    let (host, calls) = fake_host();
    let context = RunContext::new(options("x", json!({})), host, Arc::default());
    let args = [json!("Patch.esp"), json!("000800:Patch.esp"), json!(true)];
    gate::call(&context, "records.SetRecordFlags", &args).unwrap();
    let calls = calls.lock().unwrap();
    let at = |name: &str| calls.iter().position(|call| call == name).unwrap();
    assert!(at("backend.GetEditStamp") < at("backend.GetConflictMatrix"), "{calls:?}");
    assert!(at("backend.GetConflictMatrix") < at("backend.SetRecordFlags"), "{calls:?}");
}

#[test]
fn a_running_script_blocks_a_second_one_and_can_be_stopped() {
    let runs = ScriptRuns::new(fake_host().0, EventBus::default());
    let endless = [json!({ "source": "print('go') while true do end", "timeLimitSeconds": 60 })];
    let id = runs.start(&endless).unwrap()["runId"].clone();
    assert_eq!(runs.start(&endless).unwrap_err().kind, "ScriptBusy");
    assert_eq!(runs.poll(&[json!("run-9")]).unwrap_err().kind, "UnknownScriptRun");
    assert_eq!(runs.stop(std::slice::from_ref(&id)).unwrap(), json!({ "stopping": true }));
    let mut reply = runs.poll(std::slice::from_ref(&id)).unwrap();
    for _ in 0..1000 {
        if reply["running"] == json!(false) {
            break;
        }
        std::thread::sleep(Duration::from_millis(10));
        reply = runs.poll(std::slice::from_ref(&id)).unwrap();
    }
    assert_eq!(reply["summary"]["status"], json!("stopped"));
    let next = runs.poll(&[id, reply["cursor"].clone()]).unwrap();
    assert_eq!(next["lines"], json!([]));
}

#[test]
fn a_stop_requested_before_the_script_body_is_honoured() {
    let control = Arc::new(RunControl::default());
    control.stop.store(true, Ordering::SeqCst);
    let summary = execute(options("while true do end", json!({})), fake_host().0, control);
    assert_eq!(summary.status, "stopped");
}
