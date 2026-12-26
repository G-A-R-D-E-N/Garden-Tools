use super::check_listing;

const HEADER: &str = "Path = mod.7z\r\nType = 7z\r\n\r\n----------\r\n";

fn listing(entry: &str) -> String {
    format!("{HEADER}{entry}")
}

// Detects: an archive entry that climbs out of the extraction folder or plants a link being unpacked.
#[test]
fn a_listing_with_an_escaping_or_link_entry_is_refused() {
    assert!(check_listing(&listing("Path = textures\\a.dds\r\nSize = 4\r\nAttributes = A\r\n")).is_ok());
    for entry in [
        "Path = ..\\evil.dll\r\n",
        "Path = C:\\evil.dll\r\n",
        "Path = a\r\nSymbolic Link = C:\\Windows\r\n",
        "Path = a\r\nAttributes = A lrwxrwxrwx\r\n",
        "Path = a\r\nEncrypted = +\r\n",
    ] {
        assert!(check_listing(&listing(entry)).is_err(), "{entry}");
    }
}
