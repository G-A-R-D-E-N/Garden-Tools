use std::fmt::Display;
use std::path::{Path, PathBuf};

const BINDING_SOURCES: &[(&str, &str)] = &[
    ("classic_ops.rs", include_str!("classic_ops.rs")),
    ("fragment.rs", include_str!("fragment.rs")),
    ("graph_raw.rs", include_str!("graph_raw.rs")),
    ("plugin_tools.rs", include_str!("plugin_tools.rs")),
    ("mod_project.rs", include_str!("mod_project.rs")),
    ("hkx/pose.rs", include_str!("hkx/pose.rs")),
    ("hkx_project.rs", include_str!("hkx_project.rs")),
    ("hkx_graph_edit.rs", include_str!("hkx_graph_edit.rs")),
    ("hkx_inspect.rs", include_str!("hkx_inspect.rs")),
    ("hkx_scene.rs", include_str!("hkx_scene.rs")),

    ("hkx_library.rs", include_str!("hkx_library.rs")),
    ("previs_raw.rs", include_str!("previs_raw.rs")),
    ("lod_raw.rs", include_str!("lod_raw.rs")),
    ("destructible_raw.rs", include_str!("destructible_raw.rs")),
    ("maintenance_raw.rs", include_str!("maintenance_raw.rs")),
    ("workspace.rs", include_str!("workspace.rs")),
    ("record_fields.rs", include_str!("record_fields.rs")),
    ("nif_raw.rs", include_str!("nif_raw.rs")),
    ("nif_vehicle.rs", include_str!("nif_vehicle.rs")),
    ("translation.rs", include_str!("translation.rs")),
    ("string_edit.rs", include_str!("string_edit.rs")),
    ("cell_edit_raw.rs", include_str!("cell_edit_raw.rs")),
    ("mod_groups.rs", include_str!("mod_groups.rs")),
    ("mods.rs", include_str!("mods.rs")),
    ("patch_build.rs", include_str!("patch_build.rs")),
    ("editor_reports.rs", include_str!("editor_reports.rs")),
    ("conditions.rs", include_str!("conditions.rs")),
    ("cell_tools_raw.rs", include_str!("cell_tools_raw.rs")),
    ("cell_writes.rs", include_str!("cell_writes.rs")),
    ("element_ops.rs", include_str!("element_ops.rs")),
    ("filtered.rs", include_str!("filtered.rs")),
    ("host_ports.rs", include_str!("host_ports.rs")),
    ("typed_records.rs", include_str!("typed_records.rs")),
    ("weapon.rs", include_str!("weapon.rs")),
    ("image_tools.rs", include_str!("image_tools.rs")),
    ("voice_studio.rs", include_str!("voice_studio.rs")),
    ("papyrus_lsp.rs", include_str!("papyrus_lsp.rs")),
];

fn unreadable(what: &str, dir: &Path, e: impl Display) -> ! {
    panic!("cannot read the Radicle headers ({what}) under {}: {e}", dir.display())
}

fn header_text() -> String {
    let dir = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../../../../Radicle/include/fo4");
    let mut text = String::new();
    for entry in std::fs::read_dir(&dir).unwrap_or_else(|e| unreadable("directory", &dir, e)) {
        let path = entry.unwrap_or_else(|e| unreadable("entry", &dir, e)).path();
        if path.extension().is_some_and(|e| e == "h") {
            text.push_str(&std::fs::read_to_string(&path).unwrap_or_else(|e| unreadable("file", &dir, e)));
        }
    }
    assert!(!text.is_empty(), "no Radicle headers found under {}", dir.display());
    text
}

fn quoted_symbols(source: &str) -> Vec<String> {
    source
        .split('"')
        .skip(1)
        .step_by(2)
        .filter(|s| s.starts_with("radicle_") && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_'))
        .map(str::to_owned)
        .collect()
}

#[test]
fn bound_symbols_are_declared_in_headers() {
    let headers = header_text();
    let mut missing = Vec::new();
    for (file, source) in BINDING_SOURCES {
        let symbols = quoted_symbols(source);
        assert!(!symbols.is_empty(), "{file} binds no symbols");
        for symbol in symbols {
            if !headers.contains(&format!("{symbol}(")) {
                missing.push(format!("{file}: {symbol}"));
            }
        }
    }
    assert!(missing.is_empty(), "symbols not declared in headers: {missing:?}");
}
