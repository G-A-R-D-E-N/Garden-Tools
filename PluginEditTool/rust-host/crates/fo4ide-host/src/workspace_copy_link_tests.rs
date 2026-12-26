use std::path::{Path, PathBuf};
use std::sync::{Arc, RwLock};

use serde_json::{json, Value};
use tempfile::TempDir;

use super::WorkspaceTarget;
use crate::cell_read_target::tests::{fixture_group, fixture_record, fixture_subrecord};
use crate::rpc::RpcTarget;
use crate::runtime::RadicleRuntime;
use crate::settings::Settings;

fn header(flags: u32, master: Option<&str>) -> Vec<u8> {
    let hedr = [1.0f32.to_le_bytes(), 5u32.to_le_bytes(), 0x900u32.to_le_bytes()].concat();
    let mut body = fixture_subrecord(b"HEDR", &hedr);
    if let Some(name) = master {
        body.extend(fixture_subrecord(b"MAST", format!("{name}\0").as_bytes()));
        body.extend(fixture_subrecord(b"DATA", &[0; 8]));
    }
    fixture_record(b"TES4", flags, 0, &body)
}

fn record(signature: &[u8; 4], form_id: u32, links: &[u32]) -> Vec<u8> {
    let mut body = fixture_subrecord(b"EDID", format!("Record{form_id:X}\0").as_bytes());
    for link in links {
        body.extend(fixture_subrecord(b"LNAM", &link.to_le_bytes()));
    }
    fixture_record(signature, 0, form_id, &body)
}

fn topic_children(info: u32) -> Vec<u8> {
    fixture_group(0x803u32.to_le_bytes(), 7, record(b"INFO", info, &[]))
}

/// Keyword 0x800; list 0x801 links it; list 0x802 also links the INFO, which cannot be copied alone; topic 0x803.
fn source_plugin() -> Vec<u8> {
    let lists = [record(b"FLST", 0x801, &[0x800]), record(b"FLST", 0x802, &[0x800, 0x804])].concat();
    let topic = [record(b"DIAL", 0x803, &[]), topic_children(0x804)].concat();
    [
        header(1, None),
        fixture_group(*b"KYWD", 0, record(b"KYWD", 0x800, &[])),
        fixture_group(*b"FLST", 0, lists),
        fixture_group(*b"DIAL", 0, topic),
    ]
    .concat()
}

struct Fixture {
    target: WorkspaceTarget,
    dir: TempDir,
}

impl Fixture {
    fn new() -> Option<Self> {
        let dll = std::env::var("RADICLE_DLL_PATH").ok()?;
        let runtime = RadicleRuntime::from_discovery(Some(Path::new(dll.trim())), None);
        runtime.library.as_ref()?;
        let dir = tempfile::tempdir().unwrap();
        let data = dir.path().join("Data");
        std::fs::create_dir_all(&data).unwrap();
        std::fs::write(data.join("Source.esm"), source_plugin()).unwrap();
        let mut cfg = Settings::default();
        cfg.output_folder = data.to_string_lossy().into_owned();
        let target = WorkspaceTarget::new(runtime, Arc::new(RwLock::new(cfg)));
        Some(Self { target, dir })
    }

    fn path(&self, name: &str) -> PathBuf {
        self.dir.path().join("Data").join(name)
    }

    fn arg(&self, name: &str) -> Value {
        json!(self.path(name).to_string_lossy())
    }

    fn empty(&self, name: &str) -> Value {
        std::fs::write(self.path(name), header(0, None)).unwrap();
        self.arg(name)
    }

    fn held(&self, name: &str) -> Vec<String> {
        let path = self.path(name);
        let mut keys = self.target.read_source_plugin(&path.to_string_lossy()).unwrap().collect_form_keys().unwrap();
        keys.sort();
        keys
    }

    fn deep(&self, id: u32, patch: &Value, apply: bool, max: Value, allow_losing: bool) -> Result<String, String> {
        let form_key = json!(format!("{id:06X}:Source.esm"));
        let args = [self.arg("Source.esm"), form_key, patch.clone(), json!(apply), json!(false), max, json!(allow_losing)];
        let reply = self.target.invoke("DeepCopyAsOverride", &args).map_err(|e| e.kind.to_string())?;
        Ok(reply["message"].as_str().unwrap().to_string())
    }
}

#[test]
fn linked_records_arrive_with_the_root_and_a_refusal_writes_nothing() {
    let Some(fx) = Fixture::new() else {
        return;
    };
    let patch = fx.empty("Patch.esp");

    let preview = fx.deep(0x802, &patch, false, Value::Null, false).unwrap();
    assert!(preview.contains("would be refused: 000804:Source.esm"), "{preview}");
    assert!(fx.deep(0x802, &patch, true, Value::Null, false).is_err());
    assert!(fx.held("Patch.esp").is_empty());

    let preview = fx.deep(0x801, &patch, false, json!(1), false).unwrap();
    assert!(preview.contains("would be refused") && preview.contains("max_records=1"), "{preview}");
    let refused = fx.deep(0x801, &patch, true, json!(1), false).unwrap_err();
    assert_eq!(refused, "DeepCopyLimitExceeded");
    assert!(fx.held("Patch.esp").is_empty());

    fx.deep(0x801, &patch, true, Value::Null, false).unwrap();
    assert_eq!(fx.held("Patch.esp"), ["000800:Source.esm", "000801:Source.esm"]);

    let other = fx.empty("Held.esp");
    let keyword = [fx.arg("Source.esm"), json!("000800:Source.esm"), other.clone(), json!(false)];
    fx.target.invoke("CopyAsOverride", &keyword).unwrap();
    for root in [0x801, 0x800] {
        let preview = fx.deep(root, &other, false, Value::Null, false).unwrap();
        assert!(preview.contains("would be refused: EXISTS:"), "{preview}");
        let exists = fx.deep(root, &other, true, Value::Null, false).unwrap();
        assert!(exists.starts_with("EXISTS:"), "{exists}");
    }
    let exists = fx.deep(0x801, &other, true, Value::Null, false).unwrap();
    assert!(exists.starts_with("EXISTS:"), "{exists}");
    assert_eq!(fx.held("Held.esp"), ["000800:Source.esm"]);
}

#[test]
fn a_later_override_of_a_child_record_stops_the_deep_copy() {
    let Some(fx) = Fixture::new() else {
        return;
    };
    let patch = fx.empty("Patch.esp");
    let later = [header(0, Some("Source.esm")), fixture_group(*b"DIAL", 0, topic_children(0x804))].concat();
    std::fs::write(fx.path("Later.esp"), later).unwrap();
    let paths = ["Source.esm", "Patch.esp", "Later.esp"].map(|name| fx.path(name));
    let env = fx.target.require_library().unwrap().load_env(&paths).unwrap();
    {
        let mut state = fx.target.runtime.env_state.write().unwrap();
        state.plugins = (0..env.plugin_count()).map(|index| env.plugin_info(index).unwrap()).collect();
        state.env = Some(env);
    }

    let preview = fx.deep(0x803, &patch, false, Value::Null, false).unwrap();
    assert!(preview.contains("would be refused: LOSES:"), "{preview}");
    let losing = fx.deep(0x803, &patch, true, Value::Null, false).unwrap();
    assert!(losing.starts_with("LOSES:") && losing.contains("000804:Source.esm"), "{losing}");
    assert!(fx.held("Patch.esp").is_empty());

    fx.deep(0x803, &patch, true, Value::Null, true).unwrap();
    assert_eq!(fx.held("Patch.esp"), ["000803:Source.esm", "000804:Source.esm"]);
}
