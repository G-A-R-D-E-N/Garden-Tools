use std::fs;
use std::path::Path;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::thread;
use std::time::Duration;

use radicle_ffi::records::RecordSearchQuery;
use tempfile::tempdir;

use super::{IndexedRecord, RecordIndex, SyncStatus};

fn sample_record(
    owner: &str,
    local_id: u32,
    signature: &str,
    editor_id: Option<&str>,
    name_text: Option<&str>,
) -> IndexedRecord {
    IndexedRecord {
        form_key: format!("{local_id:06X}:{owner}"),
        owner_plugin: owner.to_string(),
        local_id,
        signature: signature.to_string(),
        editor_id: editor_id.map(str::to_string),
        name_text: name_text.map(str::to_string),
        record_flags: 0,
        deleted: false,
    }
}

fn write_dummy_plugin(dir: &Path, name: &str, bytes: &[u8]) -> std::path::PathBuf {
    let path = dir.join(name);
    fs::write(&path, bytes).expect("write dummy plugin");
    path
}

#[test]
fn cold_build_and_warm_cache_hit_across_reopen() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("cache").join("record_index.sqlite");
    let plugin_path = write_dummy_plugin(dir.path(), "SampleMod.esp", b"TES4_v1");

    let calls = AtomicUsize::new(0);
    {
        let index = RecordIndex::open(db_path.clone()).unwrap();
        let status = index
            .ensure_plugin_indexed(&plugin_path, "SampleMod.esp", || {
                calls.fetch_add(1, Ordering::SeqCst);
                Ok(vec![
                    sample_record("SampleMod.esp", 0x0, "TES4", None, None),
                    sample_record("SampleMod.esp", 0x800, "WEAP", Some("LaserPistol"), Some("Laser Pistol")),
                    sample_record("SampleMod.esp", 0x801, "AMMO", Some("FusionCell"), Some("Fusion Cell")),
                ])
            })
            .unwrap();
        assert_eq!(status, SyncStatus::Rebuilt);
        assert_eq!(calls.load(Ordering::SeqCst), 1);
    }

    // Reopen from disk — should be a warm cache hit without calling the loader.
    let reopened = RecordIndex::open(db_path).unwrap();
    let status = reopened
        .ensure_plugin_indexed(&plugin_path, "SampleMod.esp", || {
            calls.fetch_add(1, Ordering::SeqCst);
            Ok(Vec::new())
        })
        .unwrap();
    assert_eq!(status, SyncStatus::CacheHit);
    assert_eq!(calls.load(Ordering::SeqCst), 1);

    let counts = reopened.signature_counts(&plugin_path).unwrap();
    assert_eq!(counts, vec![("AMMO".to_string(), 1), ("WEAP".to_string(), 1)]);
}

#[test]
fn file_modification_invalidates_cache_and_updates_fts() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let plugin_path = write_dummy_plugin(dir.path(), "Dynamic.esp", b"v1_payload");

    let index = RecordIndex::open(db_path).unwrap();
    let status1 = index
        .ensure_plugin_indexed(&plugin_path, "Dynamic.esp", || {
            Ok(vec![sample_record(
                "Dynamic.esp",
                0x800,
                "WEAP",
                Some("OldBlaster"),
                Some("Old Blaster"),
            )])
        })
        .unwrap();
    assert_eq!(status1, SyncStatus::Rebuilt);

    // Modify file size and mtime on disk.
    thread::sleep(Duration::from_millis(20));
    fs::write(&plugin_path, b"v2_payload_longer").unwrap();

    let status2 = index
        .ensure_plugin_indexed(&plugin_path, "Dynamic.esp", || {
            Ok(vec![sample_record(
                "Dynamic.esp",
                0x802,
                "WEAP",
                Some("NewPlasmaRifle"),
                Some("Plasma Rifle"),
            )])
        })
        .unwrap();
    assert_eq!(status2, SyncStatus::Rebuilt);

    let plugins = vec![(0usize, plugin_path.clone(), "Dynamic.esp".to_string())];
    let old_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("OldBlaster".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert!(old_hits.hits.is_empty(), "stale FTS entry should be purged on rebuild");

    let new_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("Plasma".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(new_hits.hits.len(), 1);
    assert_eq!(new_hits.hits[0].editor_id, "NewPlasmaRifle");
}

#[test]
fn fts5_and_structured_search_cover_editor_id_form_id_signature_and_name() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let p1 = write_dummy_plugin(dir.path(), "Base.esm", b"base");
    let p2 = write_dummy_plugin(dir.path(), "Patch.esp", b"patch");

    let index = RecordIndex::open(db_path).unwrap();
    index
        .ensure_plugin_indexed(&p1, "Base.esm", || {
            Ok(vec![
                sample_record("Base.esm", 0x001001, "WEAP", Some("Weap10mmPistol"), Some("10mm Pistol")),
                sample_record("Base.esm", 0x001002, "WEAP", Some("WeapPipeRifle"), Some("Pipe Rifle")),
                sample_record("Base.esm", 0x002001, "ARMO", Some("ArmoVaultSuit"), Some("Vault 111 Jumpsuit")),
            ])
        })
        .unwrap();
    index
        .ensure_plugin_indexed(&p2, "Patch.esp", || {
            Ok(vec![sample_record(
                "Patch.esp",
                0x000800,
                "WEAP",
                Some("Custom_Pistol_Mk2"),
                Some("Tactical Pistol"),
            )])
        })
        .unwrap();

    let plugins = vec![
        (0usize, p1.clone(), "Base.esm".to_string()),
        (1usize, p2.clone(), "Patch.esp".to_string()),
    ];

    // Full-text search across plugins by display name token.
    let by_text = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("Pistol".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(by_text.hits.len(), 2);
    assert!(!by_text.truncated);

    // Search by FormID hex (with 0x prefix).
    let by_form_id = index
        .search(
            &plugins,
            &RecordSearchQuery {
                form_id: Some("0x002001".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(by_form_id.hits.len(), 1);
    assert_eq!(by_form_id.hits[0].signature, "ARMO");

    // Search by signature + editor_id_pattern wildcard.
    let by_pattern = index
        .search(
            &plugins,
            &RecordSearchQuery {
                signatures: vec!["WEAP".to_string()],
                editor_id_pattern: Some("weap*rifle".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(by_pattern.hits.len(), 1);
    assert_eq!(by_pattern.hits[0].editor_id, "WeapPipeRifle");

    // Limit + truncated flag.
    let limited = index
        .search(
            &plugins,
            &RecordSearchQuery {
                signatures: vec!["WEAP".to_string()],
                limit: 2,
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(limited.hits.len(), 2);
    assert!(limited.truncated);

    // Paginated plugin listing.
    let (total, page) = index.list_plugin_records(&p1, Some("WEAP"), 1, Some(1)).unwrap();
    assert_eq!(total, 2);
    assert_eq!(page.len(), 1);
    assert_eq!(page[0].editor_id.as_deref(), Some("WeapPipeRifle"));
}

#[test]
fn recovers_cleanly_from_corrupt_database_file() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let plugin_path = write_dummy_plugin(dir.path(), "Recover.esp", b"data");

    // Write garbage bytes where the SQLite file should be.
    fs::write(&db_path, b"not a valid sqlite database header at all!").unwrap();

    let index = RecordIndex::open(db_path.clone()).unwrap();
    let status = index
        .ensure_plugin_indexed(&plugin_path, "Recover.esp", || {
            Ok(vec![sample_record(
                "Recover.esp",
                0x800,
                "MISC",
                Some("RecoveredItem"),
                Some("Recovered Item"),
            )])
        })
        .unwrap();
    assert_eq!(status, SyncStatus::Rebuilt);

    let (total, rows) = index.list_plugin_records(&plugin_path, None, 0, None).unwrap();
    assert_eq!(total, 1);
    assert_eq!(rows[0].editor_id.as_deref(), Some("RecoveredItem"));
}

#[test]
fn can_handle_query_gates_subrecord_and_conflict_queries() {
    assert!(RecordIndex::can_handle_query(&RecordSearchQuery::default()));
    assert!(!RecordIndex::can_handle_query(&RecordSearchQuery {
        field_value: Some("damage".to_string()),
        ..RecordSearchQuery::default()
    }));
    assert!(!RecordIndex::can_handle_query(&RecordSearchQuery {
        conflict_category_mask: 1,
        ..RecordSearchQuery::default()
    }));
}

#[test]
fn trigram_fts_and_short_token_fallback_match_substrings() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let p1 = write_dummy_plugin(dir.path(), "Weapons.esp", b"weap");

    let index = RecordIndex::open(db_path).unwrap();
    index
        .ensure_plugin_indexed(&p1, "Weapons.esp", || {
            Ok(vec![
                sample_record("Weapons.esp", 0x001001, "WEAP", Some("Weap10mmPistol"), None),
                sample_record("Weapons.esp", 0x001002, "WEAP", Some("WeapPipeRifle"), None),
                sample_record("Weapons.esp", 0x001003, "WEAP", Some("OldBlasterMk2"), None),
            ])
        })
        .unwrap();

    let plugins = vec![(0usize, p1.clone(), "Weapons.esp".to_string())];

    // Mid-token CamelCase substring match via FTS5 trigram.
    let sub_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("Blast".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(sub_hits.hits.len(), 1);
    assert_eq!(sub_hits.hits[0].editor_id, "OldBlasterMk2");

    // Multi-token substring + short (<3 char) token fallback.
    let short_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("Pistol 10".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(short_hits.hits.len(), 1);
    assert_eq!(short_hits.hits[0].editor_id, "Weap10mmPistol");
}

#[test]
fn form_id_search_uses_exact_and_load_order_semantics() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let p0 = write_dummy_plugin(dir.path(), "Base.esm", b"base");
    let p1 = write_dummy_plugin(dir.path(), "Patch.esp", b"patch");

    let index = RecordIndex::open(db_path).unwrap();
    index
        .ensure_plugin_indexed(&p0, "Base.esm", || {
            Ok(vec![
                sample_record("Base.esm", 0x000800, "WEAP", Some("BaseGun"), None),
                sample_record("Base.esm", 0x001800, "WEAP", Some("BaseGunExtended"), None),
                sample_record("Base.esm", 0x080012, "WEAP", Some("BaseGunSuperset"), None),
            ])
        })
        .unwrap();
    index
        .ensure_plugin_indexed(&p1, "Patch.esp", || {
            Ok(vec![sample_record(
                "Patch.esp",
                0x000800,
                "WEAP",
                Some("PatchGun"),
                None,
            )])
        })
        .unwrap();

    let plugins = vec![
        (0usize, p0.clone(), "Base.esm".to_string()),
        (1usize, p1.clone(), "Patch.esp".to_string()),
    ];

    // Local hex ID matches exact local_id (0x800), not substring matches like 0x1800 or 0x80012.
    let local_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                form_id: Some("0x800".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(local_hits.hits.len(), 2);
    assert!(local_hits.hits.iter().all(|h| h.editor_id == "BaseGun" || h.editor_id == "PatchGun"));

    // 8-digit load-order FormID restricts to plugin_index 1.
    let load_order_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                form_id: Some("0x01000800".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(load_order_hits.hits.len(), 1);
    assert_eq!(load_order_hits.hits[0].editor_id, "PatchGun");
    assert_eq!(load_order_hits.hits[0].plugin_index, 1);

    // Canonical FormKey matches exact owner_plugin + local_id.
    let form_key_hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                form_id: Some("000800:Base.esm".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(form_key_hits.hits.len(), 1);
    assert_eq!(form_key_hits.hits[0].editor_id, "BaseGun");
}

#[test]
fn search_applies_limit_in_current_load_order() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let p_a = write_dummy_plugin(dir.path(), "Alpha.esm", b"alpha");
    let p_b = write_dummy_plugin(dir.path(), "Beta.esp", b"beta");

    let index = RecordIndex::open(db_path).unwrap();
    // Index Beta FIRST so Beta has smaller SQLite row IDs than Alpha.
    index
        .ensure_plugin_indexed(&p_b, "Beta.esp", || {
            Ok(vec![sample_record("Beta.esp", 0x000800, "WEAP", Some("BetaGun"), None)])
        })
        .unwrap();
    index
        .ensure_plugin_indexed(&p_a, "Alpha.esm", || {
            Ok(vec![sample_record("Alpha.esm", 0x000800, "WEAP", Some("AlphaGun"), None)])
        })
        .unwrap();

    // Load order is [Alpha, Beta] — limit: 1 must return Alpha, not Beta.
    let plugins = vec![
        (0usize, p_a.clone(), "Alpha.esm".to_string()),
        (1usize, p_b.clone(), "Beta.esp".to_string()),
    ];
    let limited = index
        .search(
            &plugins,
            &RecordSearchQuery {
                signatures: vec!["WEAP".to_string()],
                limit: 1,
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(limited.hits.len(), 1);
    assert!(limited.truncated);
    assert_eq!(limited.hits[0].editor_id, "AlphaGun");
    assert_eq!(limited.hits[0].plugin_index, 0);
}

#[test]
fn snapshot_stamp_prevents_disk_edit_from_poisoning_cached_records() {
    let dir = tempdir().unwrap();
    let db_path = dir.path().join("record_index.sqlite");
    let plugin_path = write_dummy_plugin(dir.path(), "Mod.esp", b"loaded_v1");
    let loaded_stamp = super::FileStamp::capture(&plugin_path);

    // Edit file on disk AFTER Radicle loaded v1, BEFORE the first index query.
    thread::sleep(Duration::from_millis(20));
    fs::write(&plugin_path, b"edited_on_disk_v2_longer").unwrap();
    let new_disk_stamp = super::FileStamp::capture(&plugin_path);
    assert_ne!(loaded_stamp, new_disk_stamp);

    let index = RecordIndex::open(db_path).unwrap();
    // Index using the loaded snapshot stamp — must label v1 records with loaded_stamp.
    let status_v1 = index
        .ensure_plugin_indexed_with_stamp(&plugin_path, "Mod.esp", &loaded_stamp, || {
            Ok(vec![sample_record("Mod.esp", 0x800, "WEAP", Some("LoadedV1Gun"), None)])
        })
        .unwrap();
    assert_eq!(status_v1, SyncStatus::Rebuilt);

    // After reload, new_disk_stamp must NOT hit the stale v1 cache; it must rebuild.
    let status_v2 = index
        .ensure_plugin_indexed_with_stamp(&plugin_path, "Mod.esp", &new_disk_stamp, || {
            Ok(vec![sample_record("Mod.esp", 0x800, "WEAP", Some("ReloadedV2Gun"), None)])
        })
        .unwrap();
    assert_eq!(status_v2, SyncStatus::Rebuilt);

    let plugins = vec![(0usize, plugin_path, "Mod.esp".to_string())];
    let hits = index
        .search(
            &plugins,
            &RecordSearchQuery {
                text: Some("ReloadedV2Gun".to_string()),
                ..RecordSearchQuery::default()
            },
        )
        .unwrap();
    assert_eq!(hits.hits.len(), 1);
    assert_eq!(hits.hits[0].editor_id, "ReloadedV2Gun");
}
