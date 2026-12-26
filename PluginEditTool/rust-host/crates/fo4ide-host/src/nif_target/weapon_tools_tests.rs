use std::fs;
use std::sync::{Arc, RwLock};

use serde_json::json;

use super::*;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

#[test]
fn no_input_mesh_is_replaced_even_with_overwrite() {
    let root = tempfile::tempdir().unwrap();
    let weapon = root.path().join("rifle.nif");
    let scope = root.path().join("scope.nif");
    fs::write(&weapon, b"rifle").unwrap();
    fs::write(&scope, b"scope").unwrap();
    let mut settings = Settings::default();
    settings.output_folder = root.path().to_string_lossy().into_owned();
    let target = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));

    for out in [&weapon, &scope] {
        let args = [
            json!(weapon), json!(scope), json!(""), json!(""), json!(""),
            json!({ "mode": "scope" }), json!(out), json!(""), json!(true),
        ];
        assert_eq!(target.weapon_save(&args).unwrap_err().kind, "OutputIsInput");
    }

    assert_eq!(fs::read(&weapon).unwrap(), b"rifle");
    assert_eq!(fs::read(&scope).unwrap(), b"scope");
}

#[test]
fn the_sheet_is_refused_for_a_bad_output_before_anything_is_drawn() {
    let root = tempfile::tempdir().unwrap();
    let weapon = root.path().join("rifle.nif");
    let fresh = root.path().join("mine.nif");
    let taken = root.path().join("sheet.png");
    fs::write(&weapon, b"rifle").unwrap();
    fs::write(&fresh, b"mine").unwrap();
    fs::write(&taken, b"kept").unwrap();
    let mut settings = Settings::default();
    settings.output_folder = root.path().to_string_lossy().into_owned();
    let target = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)));
    let refusal = |output: &std::path::Path| {
        let args = [json!(weapon), json!(fresh), json!({}), json!(output), json!(false)];
        let reply = target.weapon_sheet(&args).unwrap();
        serde_json::from_str::<serde_json::Value>(reply.as_str().unwrap()).unwrap()["type"].clone()
    };

    assert_eq!(refusal(&taken), "OutputExists");
    assert_eq!(refusal(&fresh), "InvalidArgument");
    assert_eq!(fs::read(&taken).unwrap(), b"kept");
    assert_eq!(fs::read(&fresh).unwrap(), b"mine");
}

#[test]
fn the_clipping_batch_checks_each_filtered_clip_once_with_its_preferred_base() {
    let search = json!({ "sets": [
        { "clips": [{ "path": "A/_1stPerson/Aim.hkx", "base": "" }, { "path": "A/_1stPerson/Reload.hkx", "base": "A/_1stPerson/Aim.hkx" }] },
        { "clips": [{ "path": "A/_1stPerson/Reload.hkx", "base": "other.hkx" }, { "path": "A/Third.hkx", "base": "" }] }
    ] });

    assert_eq!(
        listed_clips(&search, "_1STPERSON"),
        [
            ("A/_1stPerson/Aim.hkx".to_string(), String::new()),
            ("A/_1stPerson/Reload.hkx".to_string(), "A/_1stPerson/Aim.hkx".to_string()),
        ]
    );
}

#[test]
fn a_clip_is_flagged_only_for_overlap_beyond_the_reference_or_between_parts() {
    let frame = |time: f64, body: u32, base: u32, depth: f64| {
        json!({ "time": time, "body_vertices": body, "base_body_vertices": base, "body_depth": depth, "part_vertices": 0 })
    };

    let (row, body, parts) = clip_row("a.hkx", &json!({ "frames": [frame(0.0, 4, 4, 9.0), frame(0.1, 6, 4, 1.0), frame(0.2, 8, 4, 2.0)] }));

    assert!(body && !parts);
    assert_eq!(row["body_frames"], 2);
    assert_eq!(row["worst_body"]["time"], 0.2);
}

#[test]
fn the_clipping_batch_needs_a_skeleton() {
    let target = NifTarget::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(Settings::default())));
    let args = [json!("rifle.nif"), json!("mine.nif"), json!(""), json!(""), json!({})];

    let reply = target.weapon_clipping_batch(&args).unwrap();

    assert!(reply.as_str().unwrap().contains("skeleton is required"));
}
