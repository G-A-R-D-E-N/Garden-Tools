use std::sync::{Arc, RwLock};

use super::*;
use crate::settings::Settings;

fn guard(root: &Path) -> FileGuard {
    let mut settings = Settings::default();
    settings.output_folder = root.to_string_lossy().into_owned();
    FileGuard::new(RadicleRuntime::without_library(), Arc::new(RwLock::new(settings)))
}

fn export(textures: &[&str]) -> NifGltfExport {
    NifGltfExport {
        glb: b"new glb".to_vec(),
        files: textures.iter().map(|name| (name.to_string(), b"new".to_vec())).collect(),
        warnings: Vec::new(),
    }
}

#[test]
fn existing_outputs_are_all_listed_and_nothing_is_written() {
    let root = tempfile::tempdir().unwrap();
    let dir = root.path();
    fs::create_dir_all(dir.join("textures")).unwrap();
    fs::write(dir.join("textures/a.dds"), b"old").unwrap();
    fs::write(dir.join("thing.glb"), b"old glb").unwrap();
    let out = dir.join("thing.glb").to_string_lossy().into_owned();
    let made = export(&["textures/a.dds", "textures/b.dds"]);

    let reply = publish_gltf(&guard(dir), &dir.join("thing.nif"), &out, &made, false).unwrap();

    let text = reply.as_str().unwrap();
    assert!(text.starts_with("EXISTS:"), "{text}");
    assert!(text.contains("a.dds") && text.contains("thing.glb") && !text.contains("b.dds"), "{text}");
    assert_eq!(fs::read(dir.join("textures/a.dds")).unwrap(), b"old");
    assert!(!dir.join("textures/b.dds").exists());
}

#[test]
fn the_source_nif_is_never_replaced_even_with_overwrite() {
    let root = tempfile::tempdir().unwrap();
    let input = root.path().join("thing.nif");
    fs::write(&input, b"nif").unwrap();
    let out = input.to_string_lossy().into_owned();

    for overwrite in [false, true] {
        let err = publish_gltf(&guard(root.path()), &input, &out, &export(&[]), overwrite).unwrap_err();
        assert_eq!(err.kind, "OutputIsInput");
    }
    assert_eq!(fs::read(&input).unwrap(), b"nif");
}

#[test]
fn a_failed_overwrite_restores_replaced_textures_and_removes_new_ones() {
    let root = tempfile::tempdir().unwrap();
    let dir = root.path();
    fs::create_dir_all(dir.join("textures")).unwrap();
    fs::write(dir.join("textures/a.dds"), b"old").unwrap();
    fs::write(dir.join("thing.glb"), b"old glb").unwrap();
    // A directory in the backup's place makes the .glb write, the last one, fail.
    fs::create_dir_all(dir.join("thing.glb.bak1")).unwrap();
    let out = dir.join("thing.glb").to_string_lossy().into_owned();
    let made = export(&["textures/a.dds", "textures/b.dds"]);

    let err = publish_gltf(&guard(dir), &dir.join("thing.nif"), &out, &made, true).unwrap_err();

    assert_eq!(err.kind, "WriteFailed");
    assert_eq!(fs::read(dir.join("textures/a.dds")).unwrap(), b"old");
    assert!(!dir.join("textures/b.dds").exists());
    assert_eq!(fs::read(dir.join("thing.glb")).unwrap(), b"old glb");
}

#[test]
fn an_unsafe_texture_path_is_refused_before_any_write() {
    let root = tempfile::tempdir().unwrap();
    let dir = root.path().join("out");
    fs::create_dir_all(&dir).unwrap();
    let out = dir.join("thing.glb").to_string_lossy().into_owned();
    let made = export(&["textures/a.dds", "../evil.dds"]);

    let err = publish_gltf(&guard(root.path()), &dir.join("thing.nif"), &out, &made, true).unwrap_err();

    assert_eq!(err.kind, "NifExportFailed");
    assert!(!root.path().join("evil.dds").exists());
    assert!(!dir.join("textures/a.dds").exists());
}

#[test]
fn a_linked_texture_folder_is_refused_before_any_write() {
    let root = tempfile::tempdir().unwrap();
    let dir = root.path().join("out");
    let elsewhere = root.path().join("elsewhere");
    fs::create_dir_all(&dir).unwrap();
    fs::create_dir_all(&elsewhere).unwrap();
    super::tests::link_dir(&elsewhere, &dir.join("textures"));
    let out = dir.join("thing.glb").to_string_lossy().into_owned();
    let made = export(&["textures/a.dds"]);

    let err = publish_gltf(&guard(root.path()), &dir.join("thing.nif"), &out, &made, true).unwrap_err();

    assert_eq!(err.kind, "OutputIsLink");
    assert!(!elsewhere.join("a.dds").exists());
    assert!(!dir.join("thing.glb").exists());
}
