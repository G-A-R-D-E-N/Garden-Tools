use super::*;

#[test]
fn an_unreadable_archive_blocks_a_complete_load_only_when_it_ranks_above_a_source() {
    let Some(t) = OpenedTable::open() else {
        return;
    };
    let lib = t.strings.policy.require_radicle().unwrap();
    let empty = BinaryStringTable { entries: Vec::new(), payloads: Vec::new() };
    let inputs: Vec<Ba2PackInput> = StringSource::ALL
        .iter()
        .map(|&kind| Ba2PackInput {
            path: format!("Strings\\{}", string_table_filename("TestMod.esp", "en", kind)),
            data: match kind {
                StringSource::Normal => t.original.clone(),
                _ => empty.serialize(kind).unwrap(),
            },
            compression: Ba2Compression::Auto,
        })
        .collect();
    let options = Ba2PackOptions { textures: false, version: 1, compress: false, share_data: false, split_bytes: 0 };
    let parts = lib.ba2_pack_files(&inputs, &options).unwrap();
    std::fs::write(t.data().join("TestMod - Textures.ba2"), &parts[0].bytes).unwrap();
    std::fs::remove_file(&t.table).unwrap();

    let set = || {
        let args = [t.plugin.clone(), json!("en"), json!("STRINGS"), json!(2), json!("First")];
        t.strings.invoke("SetString", &args)
    };
    let above = t.data().join("TestMod - Main.ba2");
    std::fs::write(&above, b"corrupt").unwrap();
    assert_eq!(set().unwrap_err().kind, "StringTablesLoadFailed");
    std::fs::rename(&above, t.data().join("TestMod - ZZZ.ba2")).unwrap();
    // An apply may change IDs, so it reads every candidate archive for sibling languages.
    assert_eq!(t.try_apply("First").unwrap_err().kind, "StringTablesLoadFailed");
    assert_eq!(set().unwrap()["pending"], true);
}
