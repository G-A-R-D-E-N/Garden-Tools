use super::*;
use super::super::{request, Request};

#[test]
fn a_write_rechecks_read_only_on_the_session_it_locks() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let found = request(&t.strings, std::slice::from_ref(&t.plugin), 1).unwrap();
    let req = Request { data_dirs: vec![t.data().to_path_buf()], ..found };
    let mut sessions = t.strings.sessions.lock().unwrap();
    let error = t.strings.writable_session(&mut sessions, &req).err().unwrap();
    assert_eq!(error.kind, "PluginReadOnly");
}

#[test]
fn saving_the_tables_clears_an_earlier_write_over_an_outside_change() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.add_outside_row();
    assert_eq!(t.apply("Second"), "updated");
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");
    t.strings_call("SaveStringTables");
    let saved = t.bytes();
    assert_eq!(t.apply("Third"), "updated");
    assert_eq!(t.workspace_call("DiscardPlugin")["discarded"], true);
    assert_eq!(t.bytes(), saved);
}

#[test]
fn closing_with_discard_restores_the_tables_the_saved_plugin_uses() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    assert_eq!(t.apply("First"), "updated");
    t.workspace_call("SavePlugin");
    let saved = t.bytes();
    t.workspace_call("Undo");
    assert_eq!(t.bytes(), saved);
    t.workspace.invoke("ClosePlugin", &[t.plugin.clone(), json!(true)]).unwrap();
    assert_eq!(t.bytes(), saved);
}

#[test]
fn closing_with_discard_keeps_the_tables_saved_by_save_string_tables() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.stage();
    t.strings_call("SaveStringTables");
    let saved = t.bytes();
    assert_eq!(t.apply("Second"), "updated");
    t.workspace.invoke("ClosePlugin", &[t.plugin.clone(), json!(true)]).unwrap();
    assert_eq!(t.bytes(), saved);
}

#[test]
fn saving_a_newly_localized_plugin_waits_for_its_string_tables() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.strings_call("DelocalizePlugin");
    t.workspace_call("SavePlugin");
    t.strings_call("LocalizePlugin");

    let error = t.workspace.invoke("SavePlugin", std::slice::from_ref(&t.plugin)).unwrap_err();

    assert_eq!(error.kind, "UnsavedStringTables");
    t.strings_call("SaveStringTables");
    t.workspace_call("SavePlugin");
}

#[test]
fn saving_a_relocalized_plugin_waits_for_its_string_tables() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    t.strings_call("DelocalizePlugin");
    t.strings_call("LocalizePlugin");

    let error = t.workspace.invoke("SavePlugin", std::slice::from_ref(&t.plugin)).unwrap_err();

    assert_eq!(error.kind, "UnsavedStringTables");
    t.strings_call("SaveStringTables");
    t.workspace_call("SavePlugin");
}
