use super::*;

#[test]
fn classify_asset_path_maps_all_categories_including_fomod() {
    assert_eq!(classify_asset_path("meshes/props/crate.nif", "nif"), "nif");
    assert_eq!(classify_asset_path("interface/hud.swf", "swf"), "swf");
    assert_eq!(classify_asset_path("textures/crate.dds", "dds"), "textures");
    assert_eq!(classify_asset_path("materials/crate.bgsm", "bgsm"), "materials");
    assert_eq!(classify_asset_path("sound/fx/hit.wav", "wav"), "audio");
    assert_eq!(classify_asset_path("meshes/actors/idle.hkx", "hkx"), "hkx");
    assert_eq!(classify_asset_path("scripts/myquest.psc", "psc"), "scripts");
    assert_eq!(classify_asset_path("SampleMod - Main.ba2", "ba2"), "ba2");
    assert_eq!(classify_asset_path("fomod/ModuleConfig.xml", "xml"), "fomod");
    assert_eq!(classify_asset_path("mods/a/fomod/info.xml", "xml"), "fomod");
    assert_eq!(classify_asset_path("readme.txt", "txt"), "other");
}

#[test]
fn roots_by_priority_puts_high_mo2_roots_first_then_data() {
    let entry = |name: &str, layer: RootLayer| AssetRootEntry {
        path: PathBuf::from(name),
        kind: layer.label(),
        layer,
        exists: false,
        archive_count: 0,
    };
    let ordered = roots_by_priority(vec![
        entry("low", RootLayer::Mo2),
        entry("high", RootLayer::Mo2),
        entry("game", RootLayer::Data),
    ]);
    let names: Vec<_> = ordered.iter().map(|r| r.path.to_str().unwrap()).collect();
    assert_eq!(names, ["high", "low", "game"]);
}

#[test]
fn merged_index_tracks_loose_over_archive_and_mo2_priority_order() {
    let dir = tempfile::tempdir().unwrap();
    let mod_low = dir.path().join("ModLow");
    let mod_high = dir.path().join("ModHigh");
    let data = dir.path().join("Data");
    fs::create_dir_all(mod_low.join("textures")).unwrap();
    fs::create_dir_all(mod_high.join("textures")).unwrap();
    fs::create_dir_all(&data).unwrap();

    fs::write(mod_low.join("textures/crate.png"), b"low-loose").unwrap();
    fs::write(mod_high.join("textures/crate.png"), b"high-loose-bytes").unwrap();

    let make_root = |path: &Path, layer: RootLayer, archive_count: usize| AssetRootEntry {
        path: path.to_path_buf(),
        kind: layer.label(),
        layer,
        exists: true,
        archive_count,
    };
    let roots = vec![
        make_root(&mod_low, RootLayer::Mo2, 0),
        make_root(&mod_high, RootLayer::Mo2, 0),
        make_root(&data, RootLayer::Data, 1),
    ];
    let synthetic_archive = DiscoveredArchive {
        path: data.join("Base - Textures.ba2"),
        file_name: "Base - Textures.ba2".to_string(),
        root_path: data.to_string_lossy().into_owned(),
        root_layer: RootLayer::Data.label(),
        is_official: true,
    };

    let merged = build_merged_index_with_archives(
        &roots,
        None,
        MAX_SCAN_ENTRIES,
        &[synthetic_archive.clone()],
        |ba2, _| {
            if ba2.file_name().and_then(|n| n.to_str()) == Some("Base - Textures.ba2") {
                vec![
                    ArchiveEntryStub {
                        relative_path: "Textures\\Crate.png".to_string(),
                        size: 4096,
                    },
                    ArchiveEntryStub {
                        relative_path: "textures/only_in_archive.png".to_string(),
                        size: 2048,
                    },
                ]
            } else {
                Vec::new()
            }
        },
    );

    assert_eq!(merged.conflict_count, 1);
    let crate_item = merged
        .items
        .iter()
        .find(|i| i.relative_path.eq_ignore_ascii_case("textures/crate.png"))
        .expect("merged crate.png");
    assert_eq!(crate_item.providers.len(), 3);
    assert_eq!(crate_item.providers[0].label, "Loose (ModHigh)");
    assert!(crate_item.providers[0].is_winner);
    assert_eq!(crate_item.providers[1].label, "Loose (ModLow)");
    assert!(!crate_item.providers[1].is_winner);
    assert_eq!(crate_item.providers[2].label, "Base - Textures.ba2");
    assert_eq!(crate_item.providers[2].kind, "archive");
    assert!(crate_item.providers[2].archive_path.is_some());

    let archive_only = merged
        .items
        .iter()
        .find(|i| i.relative_path == "textures/only_in_archive.png")
        .expect("archive-only entry");
    assert_eq!(archive_only.source, "archive");
    assert!(archive_only.archive_path.is_some());
    assert_eq!(archive_only.providers.len(), 1);
    assert!(archive_only.providers[0].is_winner);

    // Direct winner resolution matches without building a full index.
    let ordered = roots_by_priority(roots);
    let loose_win = resolve_winner_for_path_with_archives(
        &ordered,
        &[synthetic_archive.clone()],
        "Textures\\Crate.png",
        |_, _| true,
    );
    assert_eq!(
        loose_win,
        Some(WinnerSource::Loose(mod_high.join("textures/crate.png")))
    );

    let archive_win = resolve_winner_for_path_with_archives(
        &ordered,
        &[synthetic_archive.clone()],
        "textures/only_in_archive.png",
        |_, key| key == "textures/only_in_archive.png",
    );
    assert_eq!(
        archive_win,
        Some(WinnerSource::Archive(synthetic_archive.path))
    );
}

#[test]
fn data_dir_prefers_the_loaded_environment_then_settings() {
    let runtime = RadicleRuntime::without_library();
    let mut settings = Settings::default();
    assert_eq!(resolve_data_dir(&runtime, &settings), None);
    settings.fallout4_path = "game".to_string();
    assert_eq!(
        resolve_data_dir(&runtime, &settings),
        Some(PathBuf::from("game").join("Data"))
    );
    settings.data_folder = "configured".to_string();
    assert_eq!(
        resolve_data_dir(&runtime, &settings),
        Some(PathBuf::from("configured"))
    );
    runtime.env_state.write().unwrap().data_folder = "loaded".to_string();
    assert_eq!(
        resolve_data_dir(&runtime, &settings),
        Some(PathBuf::from("loaded"))
    );
}
