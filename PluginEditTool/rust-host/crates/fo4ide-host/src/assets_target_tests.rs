    use super::*;
    use crate::write_guard::evaluate_game_data_write_guard;
    use tempfile::tempdir;

    #[test]
    fn list_assets_scans_roots_and_filters_by_category_and_query() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        fs::create_dir_all(data.join("textures/props")).unwrap();
        fs::create_dir_all(data.join("fomod")).unwrap();
        fs::create_dir_all(data.join("docs")).unwrap();
        fs::write(data.join("textures/props/crate.png"), b"png").unwrap();
        fs::write(data.join("fomod/ModuleConfig.xml"), b"<config/>").unwrap();
        fs::write(data.join("docs/notes.txt"), b"notes").unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(settings)));

        let roots = target.invoke("GetAssetRoots", &[]).unwrap();
        assert_eq!(roots["roots"].as_array().unwrap().len(), 1);

        let all = target.invoke("ListAssets", &[]).unwrap();
        assert_eq!(all["total"], 3);
        assert_eq!(all["partial"], false);
        assert_eq!(all["skippedArchives"], json!([]));
        assert_eq!(all["categoryCounts"]["textures"], 1);
        assert_eq!(all["categoryCounts"]["fomod"], 1);
        assert_eq!(all["categoryCounts"]["other"], 1);

        let filtered = target
            .invoke("ListAssets", &[json!("fomod"), json!("module"), json!(50)])
            .unwrap();
        assert_eq!(filtered["total"], 1);
        assert_eq!(filtered["items"][0]["name"], "ModuleConfig.xml");
    }

    #[test]
    fn extract_ba2_refuses_output_outside_configured_roots() {
        let dir = tempdir().unwrap();
        let allowed = dir.path().join("Out");
        let outside = dir.path().join("Outside");
        fs::create_dir_all(&allowed).unwrap();
        fs::create_dir_all(&outside).unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.output_folder = allowed.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(settings)));

        let err = target
            .invoke(
                "ExtractBa2File",
                &[
                    json!("SampleArchive"),
                    json!("textures/crate.png"),
                    json!(outside.to_string_lossy()),
                ],
            )
            .unwrap_err();
        assert_eq!(err.kind, "OutputDirNotAllowed");

        let traversal = allowed.join("..").join("Outside");
        let err_trav = target
            .invoke(
                "ExtractBa2File",
                &[
                    json!("SampleArchive"),
                    json!("textures/crate.png"),
                    json!(traversal.to_string_lossy()),
                ],
            )
            .unwrap_err();
        assert_eq!(err_trav.kind, "OutputDirNotAllowed");
    }

    #[test]
    fn extract_ba2_allowed_root_reaches_radicle_check_and_write_guard_blocks_running_game() {
        let dir = tempdir().unwrap();
        let game_root = dir.path().join("GameRoot");
        let data = game_root.join("Data");
        fs::create_dir_all(&data).unwrap();
        fs::write(game_root.join("SampleGame.exe"), b"").unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(settings)));

        let err = target
            .invoke(
                "ExtractBa2File",
                &[
                    json!("SampleArchive"),
                    json!("textures/crate.png"),
                    json!(data.to_string_lossy()),
                ],
            )
            .unwrap_err();
        assert_eq!(err.kind, "RadicleUnavailable");

        let running = vec!["samplegame.exe".to_string()];
        let dest = data.join("textures").join("crate.png");
        let blocked = evaluate_game_data_write_guard(&dest, &data, false, Ok(&running));
        assert!(!blocked.allowed);
        assert_eq!(blocked.code, "GameOrCkRunning");

        let overridden = evaluate_game_data_write_guard(&dest, &data, true, Ok(&running));
        assert!(overridden.allowed);
        assert!(overridden.overridden);
    }

    #[test]
    fn get_official_policy_returns_empty_when_radicle_not_loaded() {
        let runtime = RadicleRuntime::without_library();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(Settings::default())));
        let policy = target.invoke("GetOfficialPolicy", &[json!(true)]).unwrap();
        assert_eq!(policy["available"], false);
        assert_eq!(policy["officialMasterPlugins"].as_array().unwrap().len(), 0);
    }

    #[test]
    fn inspect_asset_returns_metadata_without_full_read_for_non_radicle_types() {
        let dir = tempdir().unwrap();
        let img = dir.path().join("sample.png");
        fs::write(&img, b"12345678").unwrap();
        let runtime = RadicleRuntime::without_library();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(Settings::default())));
        let info = target
            .invoke("InspectAsset", &[json!(img.to_string_lossy())])
            .unwrap();
        assert_eq!(info["inspector"], "metadata");
        assert_eq!(info["size"], 8);
        assert_eq!(info["details"]["byteLength"], 8);
    }

    #[test]
    fn extract_asset_supports_winner_and_specific_provider_modes_with_safety_checks() {
        let dir = tempdir().unwrap();
        let mod_root = dir.path().join("ModA");
        let data_root = dir.path().join("Data");
        let out_dir = dir.path().join("Out");
        let secret_dir = dir.path().join("Secret");
        fs::create_dir_all(mod_root.join("scripts")).unwrap();
        fs::create_dir_all(data_root.join("scripts")).unwrap();
        fs::create_dir_all(&out_dir).unwrap();
        fs::create_dir_all(&secret_dir).unwrap();

        let mod_script = mod_root.join("scripts/test.psc");
        let data_script = data_root.join("scripts/test.psc");
        let secret_file = secret_dir.join("secret.txt");
        fs::write(&mod_script, b"Scriptname ModVersion").unwrap();
        fs::write(&data_script, b"Scriptname BaseVersion").unwrap();
        fs::write(&secret_file, b"do not copy").unwrap();

        let runtime = RadicleRuntime::without_library();
        runtime.env_state.write().unwrap().data_folder = mod_root.to_string_lossy().into_owned();
        let settings = Settings {
            data_folder: data_root.to_string_lossy().into_owned(),
            output_folder: out_dir.to_string_lossy().into_owned(),
            ..Settings::default()
        };
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(settings)));

        let listed = target
            .invoke("ListAssets", &[json!("all"), json!(""), json!(100), json!(true)])
            .unwrap();
        assert_eq!(listed["conflictCount"], 1);
        assert_eq!(listed["total"], 1);
        let item = &listed["items"][0];
        assert_eq!(item["hasConflict"], true);
        assert_eq!(item["overriddenCount"], 1);
        assert_eq!(item["providers"].as_array().unwrap().len(), 2);
        assert_eq!(item["winner"]["label"], "Loose (ModA)");

        let extract = |relative: &str, overwrite: bool, mode: &str, provider: &std::path::Path| {
            target.invoke(
                "ExtractAsset",
                &[
                    json!(relative),
                    json!(out_dir.to_string_lossy()),
                    json!(overwrite),
                    json!(false),
                    json!(mode),
                    json!(provider.to_string_lossy()),
                ],
            )
        };
        let none = std::path::Path::new("");
        let script = "scripts/test.psc";
        let extracted = out_dir.join(script);

        // 1. Extract Winner -> copies ModA version.
        let win = extract(script, false, "winner", none).unwrap();
        assert_eq!(win["ok"], true);
        assert_eq!(win["mode"], "winner");
        assert_eq!(fs::read_to_string(&extracted).unwrap(), "Scriptname ModVersion");

        // 2. Without overwrite, extracting again fails with OutputExists.
        let exists_err = extract(script, false, "loose", &data_script).unwrap_err();
        assert_eq!(exists_err.kind, "OutputExists");

        // 3. Extract Specific Provider with overwrite=true -> copies Data version.
        let specific = extract(script, true, "provider", &data_script).unwrap_err();
        assert_eq!(specific.kind, "InvalidArguments");

        let specific_ok = extract(script, true, "loose", &data_script).unwrap();
        assert_eq!(specific_ok["ok"], true);
        assert_eq!(specific_ok["mode"], "provider");
        assert_eq!(fs::read_to_string(&extracted).unwrap(), "Scriptname BaseVersion");

        // 4. Reject loose and archive providers outside configured asset roots.
        let outside_err = extract(script, true, "loose", &secret_file).unwrap_err();
        assert_eq!(outside_err.kind, "ProviderNotAllowed");

        let outside_archive_err = extract(script, true, "archive", &secret_file).unwrap_err();
        assert_eq!(outside_archive_err.kind, "ProviderNotAllowed");

        // 5. Reject path traversal in relativePath.
        let trav_err = extract("../escape.psc", true, "winner", none).unwrap_err();
        assert_eq!(trav_err.kind, "PathTraversalBlocked");
    }

    #[test]
    fn inspect_asset_returns_text_preview_for_text_and_script_files() {
        let dir = tempdir().unwrap();
        let script = dir.path().join("hello.psc");
        fs::write(&script, "Scriptname Hello\nEvent OnInit()\nEndEvent\n").unwrap();
        let runtime = RadicleRuntime::without_library();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(Settings::default())));

        let info = target
            .invoke("InspectAsset", &[json!(script.to_string_lossy())])
            .unwrap();
        assert_eq!(info["inspector"], "text_preview");
        assert_eq!(info["details"]["lineCount"], 3);
        assert_eq!(info["details"]["truncated"], false);
        assert!(info["details"]["text"]
            .as_str()
            .unwrap()
            .contains("Scriptname Hello"));
    }

    #[test]
    fn list_assets_cache_invalidates_on_file_add_edit_and_delete() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        fs::create_dir_all(data.join("textures")).unwrap();
        let file_path = data.join("textures/test.png");
        fs::write(&file_path, b"v1").unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime, Arc::new(RwLock::new(settings)));

        let res1 = target.invoke("ListAssets", &[json!("textures"), json!(""), json!(50), json!(false), json!(false)]).unwrap();
        assert_eq!(res1["total"], 1);

        // Add file
        let new_file = data.join("textures/added.png");
        fs::write(&new_file, b"added").unwrap();
        let res2 = target.invoke("ListAssets", &[json!("textures"), json!(""), json!(50), json!(false), json!(false)]).unwrap();
        assert_eq!(res2["total"], 2);

        // Edit file
        fs::write(&file_path, b"v2-edited").unwrap();
        let res3 = target.invoke("ListAssets", &[json!("textures"), json!(""), json!(50), json!(false), json!(false)]).unwrap();
        assert_eq!(res3["total"], 2);
        let item_size = res3["items"].as_array().unwrap().iter()
            .find(|i| i["name"] == "test.png")
            .and_then(|i| i["size"].as_u64())
            .unwrap_or(0);
        assert_eq!(item_size, 9);

        // Delete file
        let _ = fs::remove_file(&new_file);
        let res4 = target.invoke("ListAssets", &[json!("textures"), json!(""), json!(50), json!(false), json!(false)]).unwrap();
        assert_eq!(res4["total"], 1);
    }

    #[test]
    fn list_assets_cache_invalidates_on_root_layer_change_and_rejects_stale_generation() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        fs::create_dir_all(data.join("textures")).unwrap();
        fs::write(data.join("textures/a.png"), b"a").unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime.clone(), Arc::new(RwLock::new(settings.clone())));

        let r1 = target.invoke("ListAssets", &[json!(""), json!(""), json!(50), json!(false), json!(false)]).unwrap();
        assert_eq!(r1["total"], 1);
        let first_layer = r1["items"][0]["winner"]["rootLayer"].as_str().unwrap_or("");
        assert_eq!(first_layer, "data");

        let current_gen = target.index_cache.lock().unwrap().generation;
        let first_data_idx = target.cached_merged_index(&resolve_roots(&runtime, &settings), false);

        // Verify root layer change detection via different RootLayer on same path
        let roots_mo2 = vec![AssetRootEntry {
            path: data.clone(),
            kind: "Data",
            layer: RootLayer::Mo2,
            exists: true,
            archive_count: 0,
        }];
        let merged_mo2 = target.cached_merged_index(&roots_mo2, false);
        assert_eq!(merged_mo2.items[0].providers[0].root_layer, "mo2");

        // Stale generation with a different key keeps the newer cache entry and returns the caller's built index.
        let data_key = target.build_cache_key(&resolve_roots(&runtime, &settings));
        let published_other = target.publish_cached_index(current_gen.saturating_sub(1), data_key, first_data_idx);
        assert_eq!(published_other.items[0].providers[0].root_layer, "data");

        // Stale generation with the same key returns the newer cached index without downgrading generation.
        let mo2_key = target.build_cache_key(&roots_mo2);
        let published_same = target.publish_cached_index(current_gen.saturating_sub(1), mo2_key, merged_mo2.clone());
        assert_eq!(published_same.items[0].providers[0].root_layer, "mo2");
        let entry_gen = target.index_cache.lock().unwrap().entry.as_ref().unwrap().generation;
        assert!(entry_gen > current_gen);
    }

    #[test]
    fn list_assets_cache_skips_caching_when_archive_scan_fails() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        fs::create_dir_all(&data).unwrap();
        let archive_path = data.join("Sample - Textures.ba2");
        fs::File::create(&archive_path).unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime.clone(), Arc::new(RwLock::new(settings.clone())));
        let roots = resolve_roots(&runtime, &settings);

        let failed_report = target.cached_merged_index_with_report(&roots, false, |_, _| (Vec::new(), false));
        assert_eq!(failed_report.index.items.len(), 1);
        assert!(failed_report.partial);
        assert_eq!(failed_report.skipped_archives.len(), 1);
        assert!(failed_report.skipped_archives[0].contains("Sample - Textures.ba2"));
        let failed_json = build_list_assets_json(&[], &roots, &failed_report);
        assert_eq!(failed_json["partial"], true);
        assert_eq!(failed_json["skippedArchives"], json!(failed_report.skipped_archives));
        assert!(target.index_cache.lock().unwrap().entry.is_none());

        let succeeded_report = target.cached_merged_index_with_report(&roots, false, |_, _| {
            (
                vec![ArchiveEntryStub {
                    relative_path: "textures/from_ba2.dds".to_string(),
                    size: 128,
                }],
                true,
            )
        });
        assert_eq!(succeeded_report.index.items.len(), 2);
        assert!(!succeeded_report.partial);
        assert!(succeeded_report.skipped_archives.is_empty());
        assert!(target.index_cache.lock().unwrap().entry.is_some());

        let cached = target.cached_merged_index_with(&roots, false, |_, _| {
            panic!("subsequent non-refresh lookup should hit the cached index")
        });
        assert_eq!(cached.items.len(), 2);
    }

    #[test]
    fn list_assets_cache_skips_caching_when_tree_changes_during_build() {
        let dir = tempdir().unwrap();
        let data = dir.path().join("Data");
        fs::create_dir_all(data.join("textures")).unwrap();
        fs::write(data.join("textures/initial.png"), b"v1").unwrap();
        fs::File::create(data.join("Sample - Textures.ba2")).unwrap();

        let runtime = RadicleRuntime::without_library();
        let mut settings = Settings::default();
        settings.data_folder = data.to_string_lossy().into_owned();
        let target = AssetsTarget::new(runtime.clone(), Arc::new(RwLock::new(settings.clone())));
        let roots = resolve_roots(&runtime, &settings);

        let mid_build = target.cached_merged_index_with_report(&roots, false, |_, _| {
            fs::write(data.join("textures/added_mid_build.png"), b"new").unwrap();
            (Vec::new(), true)
        });
        assert_eq!(mid_build.index.items.len(), 2);
        assert!(target.index_cache.lock().unwrap().entry.is_none());

        let res = target.invoke("ListAssets", &[]).unwrap();
        assert_eq!(res["total"], 3);
        assert!(target.index_cache.lock().unwrap().entry.is_some());
    }
