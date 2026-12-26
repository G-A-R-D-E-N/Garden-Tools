use super::*;

#[test]
fn abi_constants_match_header() {
    let header_path = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../../Radicle/include/fo4/c_api.h");
    let header = std::fs::read_to_string(&header_path)
        .expect("Radicle/include/fo4/c_api.h should be readable from repo");
    let parse_define = |name: &str| -> u32 {
        header
            .lines()
            .find_map(|line| {
                let rest = line.trim().strip_prefix(&format!("#define {name} "))?;
                rest.trim().trim_end_matches('u').parse::<u32>().ok()
            })
            .unwrap_or_else(|| panic!("missing #define {name} in c_api.h"))
    };
    let major = parse_define("RADICLE_ABI_MAJOR");
    let minor = parse_define("RADICLE_ABI_MINOR");
    assert_eq!(RADICLE_ABI_MAJOR, major);
    assert_eq!(RADICLE_ABI_MINOR, minor);
    assert_eq!(RADICLE_ABI_VERSION, major * 100_000 + minor);
}

#[test]
fn status_codes_roundtrip() {
    assert_eq!(RadicleStatus::from_raw(0), RadicleStatus::Ok);
    assert_eq!(RadicleStatus::from_raw(1), RadicleStatus::InvalidArgument);
    assert_eq!(RadicleStatus::from_raw(2), RadicleStatus::IoError);
    assert_eq!(RadicleStatus::from_raw(3), RadicleStatus::ParseError);
    assert_eq!(RadicleStatus::from_raw(4), RadicleStatus::NotFound);
    assert_eq!(RadicleStatus::from_raw(5), RadicleStatus::OutOfMemory);
    assert_eq!(RadicleStatus::from_raw(6), RadicleStatus::Cancelled);
    assert_eq!(RadicleStatus::from_raw(255), RadicleStatus::InternalError);
    assert_eq!(RadicleStatus::from_raw(999), RadicleStatus::InternalError);
}

#[test]
fn loading_missing_dll_returns_library_load_error() {
    let missing = Path::new("definitely_missing_radicle_12345.dll");
    let err = RadicleLibrary::load(missing).unwrap_err();
    assert!(matches!(err, RadicleError::LibraryLoad { .. }));
}

#[test]
fn default_filename_is_platform_library() {
    let name = default_library_filename();
    assert!(name.contains("radicle"));
}

#[test]
fn candidate_library_paths_excludes_working_directory() {
    let name = default_library_filename();
    let exe_dir = Path::new("isolated_exe_dir_for_discovery_test");
    let candidates = candidate_library_paths(Some(exe_dir));
    assert!(candidates.contains(&exe_dir.join(name)));
    assert!(candidates.contains(&exe_dir.join("lib").join(name)));
    if let Ok(cwd) = std::env::current_dir() {
        assert!(!candidates.contains(&cwd.join(name)));
    }
}

#[test]
fn path_to_cstring_preserves_valid_and_rejects_unrepresentable_paths() {
    let valid = path_to_cstring(Path::new("plugin.esp")).unwrap();
    assert_eq!(valid.as_bytes(), b"plugin.esp");

    let nul = path_to_cstring(Path::new("bad\0path.esp")).unwrap_err();
    assert!(matches!(nul, RadicleError::InteriorNul(_)));

    #[cfg(unix)]
    {
        use std::ffi::OsStr;
        use std::os::unix::ffi::OsStrExt;
        let raw = OsStr::from_bytes(b"dest_\xff.esp");
        let converted = path_to_cstring(Path::new(raw)).unwrap();
        assert_eq!(converted.as_bytes(), b"dest_\xff.esp");
    }

    #[cfg(windows)]
    {
        use std::ffi::OsString;
        use std::os::windows::ffi::OsStringExt;
        let unpaired = OsString::from_wide(&[b'a' as u16, 0xD800, b'.' as u16]);
        let err = path_to_cstring(Path::new(&unpaired)).unwrap_err();
        assert!(matches!(err, RadicleError::InvalidPath { .. }));
    }
}

#[test]
fn parse_form_key_str_accepts_valid_and_rejects_malformed() {
    let sample_id = 0x800u32;
    let sample_key = format!("{sample_id:06X}:SampleMaster.esm");
    let (id, plugin) = papyrus::parse_form_key_str(&sample_key).unwrap();
    assert_eq!(id, sample_id);
    assert_eq!(plugin, "SampleMaster.esm");

    let prefixed_id = 0x1A2Bu32;
    let prefixed_key = format!("0x{prefixed_id:X}:SampleMod.esp");
    let (id_prefixed, plugin2) = papyrus::parse_form_key_str(&prefixed_key).unwrap();
    assert_eq!(id_prefixed, prefixed_id);
    assert_eq!(plugin2, "SampleMod.esp");

    assert!(papyrus::parse_form_key_str("missing_colon").is_err());
    assert!(papyrus::parse_form_key_str("ZZZZ:SampleMaster.esm").is_err());
    assert!(papyrus::parse_form_key_str("000001:").is_err());
}

#[test]
fn papyrus_form_key_owned_formats_canonical_hex() {
    let local_id = 0x1234u32;
    let key = papyrus::FormKeyOwned {
        plugin: "SampleMaster.esm".to_string(),
        local_id,
    };
    assert_eq!(key.format_key(), format!("{local_id:06X}:SampleMaster.esm"));

    let empty = papyrus::FormKeyOwned {
        plugin: String::new(),
        local_id: 0,
    };
    assert_eq!(empty.format_key(), "");
}

fn dll_from_env() -> RadicleLibrary {
    let path = std::env::var("RADICLE_DLL_PATH").expect("RADICLE_DLL_PATH must point at a radicle library");
    RadicleLibrary::load(Path::new(path.trim())).expect("RADICLE_DLL_PATH must load")
}

#[test]
#[ignore = "needs RADICLE_DLL_PATH"]
fn nif_uv_tables_load_when_dll_present() {
    let lib = dll_from_env();
    assert!(lib.supports_nif());
    assert!(lib.supports_nif_uv());
}

#[test]
#[ignore = "needs RADICLE_DLL_PATH"]
fn uv_islands_rejects_ragged_triangles_when_dll_present() {
    let lib = dll_from_env();
    assert!(lib.supports_nif_uv());
    assert!(lib.uv_islands(3, &[0, 1]).is_err());
}

#[test]
#[ignore = "needs RADICLE_DLL_PATH"]
fn nif_open_rejects_garbage_when_dll_present() {
    let lib = dll_from_env();
    assert!(lib.supports_nif());
    assert!(lib.nif_open(b"not a nif").is_err());
}

#[test]
fn runtime_rows_parse_into_fragments_and_unsupported() {
    let rows: Vec<String> = [
        "quest\t000800:Mod.esp\t1",
        "fragment-script\tQF_Mod_000800",
        "fragment\t10\t2\tQF_Mod_000800\tFragment_10",
        "fragment\tbad\t2\tS\tF",
        "unsupported\tno VMAD",
    ]
    .iter()
    .map(|r| r.to_string())
    .collect();
    let out = read::parse_runtime_rows(&rows);
    assert_eq!(out["fragmentScript"], "QF_Mod_000800");
    assert_eq!(out["fragments"].as_array().unwrap().len(), 1);
    assert_eq!(out["fragments"][0]["stage"], 10);
    assert_eq!(out["fragments"][0]["stageIndex"], 2);
    assert_eq!(out["fragments"][0]["logEntryIndex"], 2);
    assert_eq!(out["fragments"][0]["function"], "Fragment_10");
    assert_eq!(out["unsupported"].as_array().unwrap().len(), 2);
}

#[test]
fn fragment_states_and_link_slots_follow_the_header_enums() {
    assert_eq!(read::fragment_state_name(0), "noVmad");
    assert_eq!(read::fragment_state_name(3), "present");
    assert_eq!(read::fragment_state_name(9), "unknown");
    assert_eq!(crate::read_dialogue::link_slot_name(0), Some("topic"));
    assert_eq!(crate::read_dialogue::link_slot_name(20), Some("npcQuestionDialogueSubtype"));
    assert_eq!(crate::read_dialogue::link_slot_name(21), None);
    assert_eq!(crate::read_dialogue::link_slot_name(-1), None);
}

#[test]
fn quest_read_symbols_resolve_when_a_dll_is_configured() {
    let Some(path) = std::env::var_os("RADICLE_DLL_PATH") else {
        return;
    };
    let lib = RadicleLibrary::load(path).expect("RADICLE_DLL_PATH should load");
    for name in read::READ_SYMBOLS.iter().copied() {
        assert!(lib.symbol::<unsafe extern "C" fn()>(name).is_ok(), "missing export {name}");
    }
}
