use std::fs;
use std::io::Write;
use std::path::Path;

use flate2::{write::DeflateEncoder, Compression};

use super::{apply, download, install_dir, roll_back, sha256_hex, swap_in, Offer, Staged, APP_FILES};
use crate::rpc::RpcError;
use crate::update_fetch::{is_allowed_download_url, is_release_asset_url, Hop};
use crate::update_zip::{extract, safe_relative_path};

const ASSET: &str = "https://github.com/G-A-R-D-E-N/Garden-Tools/releases/download/fo4ide-v1.0.0/FO4IDE-1.0.0-windows-x64.zip";
const ABC_SHA256: &str = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

struct Entry<'a> {
    name: &'a str,
    data: &'a [u8],
    deflate: bool,
    attributes: u32,
}

fn file<'a>(name: &'a str, data: &'a [u8]) -> Entry<'a> {
    Entry { name, data, deflate: false, attributes: 0 }
}

fn zip(entries: &[Entry]) -> Vec<u8> {
    let (mut body, mut central) = (Vec::new(), Vec::new());
    for entry in entries {
        let packed = if entry.deflate {
            let mut encoder = DeflateEncoder::new(Vec::new(), Compression::default());
            encoder.write_all(entry.data).unwrap();
            encoder.finish().unwrap()
        } else {
            entry.data.to_vec()
        };
        let mut shared = Vec::new();
        shared.extend(0u16.to_le_bytes());
        shared.extend(if entry.deflate { 8u16 } else { 0 }.to_le_bytes());
        shared.extend(0u32.to_le_bytes());
        shared.extend(crc32fast::hash(entry.data).to_le_bytes());
        shared.extend((packed.len() as u32).to_le_bytes());
        shared.extend((entry.data.len() as u32).to_le_bytes());
        shared.extend((entry.name.len() as u16).to_le_bytes());
        shared.extend(0u16.to_le_bytes());

        let offset = body.len() as u32;
        body.extend(b"PK\x03\x04");
        body.extend(20u16.to_le_bytes());
        body.extend(&shared);
        body.extend(entry.name.as_bytes());
        body.extend(&packed);

        central.extend(b"PK\x01\x02");
        central.extend(20u16.to_le_bytes());
        central.extend(20u16.to_le_bytes());
        central.extend(&shared);
        central.extend([0u8; 6]);
        central.extend(entry.attributes.to_le_bytes());
        central.extend(offset.to_le_bytes());
        central.extend(entry.name.as_bytes());
    }
    let (offset, size) = (body.len() as u32, central.len() as u32);
    body.extend(central);
    body.extend(b"PK\x05\x06");
    body.extend([0u8; 4]);
    body.extend((entries.len() as u16).to_le_bytes());
    body.extend((entries.len() as u16).to_le_bytes());
    body.extend(size.to_le_bytes());
    body.extend(offset.to_le_bytes());
    body.extend(0u16.to_le_bytes());
    body
}

fn offer(asset_url: &str, digest: &str) -> Offer {
    Offer {
        version: "1.0.0".to_string(),
        asset_url: asset_url.to_string(),
        metadata_url: String::new(),
        digest: digest.to_string(),
    }
}

fn reply(status: u16, location: &str, body: &[u8]) -> Result<Hop, RpcError> {
    Ok(Hop { status, location: location.to_string(), body: body.to_vec() })
}

fn refused<T>(result: Result<T, RpcError>) -> String {
    result.err().expect("refused").kind
}

#[test]
fn accepts_only_gardentools_release_assets_and_github_cdn_hops() {
    assert!(is_release_asset_url(ASSET));
    let base = "https://github.com/G-A-R-D-E-N/Garden-Tools/releases/download";
    for url in [
        "http://github.com/G-A-R-D-E-N/Garden-Tools/releases/download/t/a.zip".to_string(),
        "https://github.com/evil/Garden-Tools/releases/download/t/a.zip".to_string(),
        "https://github.com.evil.example/G-A-R-D-E-N/Garden-Tools/releases/download/t/a.zip".to_string(),
        format!("{base}/../a.zip"),
        format!("{base}/t/%2e%2e"),
        format!("{base}/t/a.zip?x=1"),
        format!("{base}/t/sub/a.zip"),
        format!("{base}/t"),
    ] {
        assert!(!is_release_asset_url(&url), "{url}");
        assert!(!is_allowed_download_url(&url), "{url}");
    }
    assert!(is_allowed_download_url("https://release-assets.githubusercontent.com/x?sig=1"));
    assert!(is_allowed_download_url("https://objects.githubusercontent.com/x"));
    for url in [
        "http://objects.githubusercontent.com/x",
        "https://objects.githubusercontent.com@evil.example/x",
        "https://raw.githubusercontent.com/x",
        "https://api.github.com/x",
    ] {
        assert!(!is_allowed_download_url(url), "{url}");
    }
}

#[test]
fn refuses_foreign_assets_and_redirects_before_staging() {
    let digest = format!("sha256:{ABC_SHA256}");
    let foreign = download(&offer("https://evil.example/a.zip", &digest), |url| panic!("requested {url}"));
    assert_eq!(refused(foreign), "DisallowedUrl");
    let redirected = download(&offer(ASSET, &digest), |_| reply(302, "https://evil.example/a.zip", b""));
    assert_eq!(refused(redirected), "DisallowedUrl");
}

#[test]
fn stages_only_an_archive_that_matches_every_checksum() {
    assert_eq!(sha256_hex(b"abc"), ABC_SHA256);
    let digest = format!("sha256:{ABC_SHA256}");
    let cdn = "https://release-assets.githubusercontent.com/x";
    let staged = download(&offer(ASSET, &digest), |url| {
        if url == ASSET { reply(302, cdn, b"") } else { reply(200, "", b"abc") }
    })
    .expect("staged");
    assert_eq!(fs::read(staged.zip()).unwrap(), b"abc");

    let changed = download(&offer(ASSET, &digest), |_| reply(200, "", b"abd"));
    assert_eq!(refused(changed), "ChecksumMismatch");
    for missing in ["", "sha256:12", "md5:abc"] {
        let result = download(&offer(ASSET, missing), |url| panic!("requested {url}"));
        assert_eq!(refused(result), "MissingChecksum", "{missing}");
    }
    let mut listed = offer(ASSET, &digest);
    listed.metadata_url = ASSET.replace("FO4IDE-1.0.0-windows-x64.zip", "release-metadata.txt");
    let disagreeing = format!("sha256={}\n", "0".repeat(64));
    let result = download(&listed, |url| {
        reply(200, "", if url.ends_with(".txt") { disagreeing.as_bytes() } else { b"abc" })
    });
    assert_eq!(refused(result), "ChecksumMismatch");
}

#[test]
fn rehashes_the_staged_archive_before_extracting() {
    let dir = tempfile::tempdir().unwrap();
    let staged = Staged { dir, sha256: ABC_SHA256.to_string(), version: "1.0.0".to_string() };
    fs::write(staged.zip(), b"abd").unwrap();
    let install = tempfile::tempdir().unwrap();
    assert_eq!(refused(apply(&staged, install.path())), "ChecksumMismatch");
    assert!(!staged.dir.path().join("payload").exists());
}

#[test]
fn rejects_unsafe_entry_names_and_links() {
    for name in [
        "../a", "a/../../b", "..\\a", "/etc/a", "\\\\server\\share", "C:/a", "c:a", "a//b", "a/./b", "a/..", "a.",
        "a ", "a:stream", "NUL", "con.txt", "x/COM1", "",
    ] {
        assert!(safe_relative_path(name).is_none(), "{name:?}");
        let out = tempfile::tempdir().unwrap();
        assert!(extract(&zip(&[file(name, b"x")]), out.path()).is_err(), "{name:?}");
    }
    assert_eq!(safe_relative_path("web\\dist\\.vite"), Some(Path::new("web").join("dist").join(".vite")));
    for attributes in [0o120777u32 << 16, 0x400] {
        let out = tempfile::tempdir().unwrap();
        let link = Entry { attributes, ..file("link", b"target") };
        assert!(extract(&zip(&[link]), out.path()).unwrap_err().starts_with("link entry"));
    }
}

#[test]
fn extracts_stored_and_deflated_entries_and_rejects_damage() {
    let text = b"hello hello hello hello".as_slice();
    let archive = zip(&[file("a.txt", b"stored"), Entry { deflate: true, ..file("web\\b.txt", text) }]);
    let out = tempfile::tempdir().unwrap();
    extract(&archive, out.path()).expect("extracted");
    assert_eq!(fs::read(out.path().join("a.txt")).unwrap(), b"stored");
    assert_eq!(fs::read(out.path().join("web").join("b.txt")).unwrap(), text);

    let mut damaged = zip(&[file("a.txt", b"stored")]);
    damaged[35] ^= 1;
    let out = tempfile::tempdir().unwrap();
    assert!(extract(&damaged, out.path()).unwrap_err().starts_with("damaged entry"));
    assert!(extract(b"not a zip", out.path()).is_err());
}

fn write(root: &Path, name: &str, text: &str) {
    let path = root.join(name);
    fs::create_dir_all(path.parent().unwrap()).unwrap();
    fs::write(path, text).unwrap();
}

fn read(root: &Path, name: &str) -> String {
    fs::read_to_string(root.join(name)).unwrap()
}

#[test]
fn applies_a_verified_package_and_keeps_user_files() {
    let archive = zip(&[
        file("FO4IDE-1.0.0/fo4ide-desktop.exe", b"new"),
        file("FO4IDE-1.0.0/fo4ide-host.exe", b"new"),
        file("FO4IDE-1.0.0/radicle.dll", b"new"),
    ]);
    let dir = tempfile::tempdir().unwrap();
    let staged = Staged { dir, sha256: sha256_hex(&archive), version: "1.0.0".to_string() };
    fs::write(staged.zip(), &archive).unwrap();
    let install = tempfile::tempdir().unwrap();
    let root = install.path();
    for name in APP_FILES {
        write(root, name, "old");
    }
    write(root, "tools/mine.exe", "mine");
    write(root, ".fo4ide-previous-1/radicle.dll", "older");
    apply(&staged, root).expect("applied");
    assert_eq!(read(root, "radicle.dll"), "new");
    assert_eq!(read(root, "tools/mine.exe"), "mine");
    assert!(read(root, "build-info.txt").contains("version=1.0.0"));
    assert!(!root.join(".fo4ide-previous-1").exists());
    assert_eq!(install_dir(&root.join("fo4ide-desktop.exe")), Some(root));
    assert_eq!(install_dir(&root.join("cargo.exe")), None);
}

#[test]
fn restores_the_install_when_a_file_cannot_be_replaced() {
    let payload = tempfile::tempdir().unwrap();
    write(payload.path(), "a.dll", "new");
    write(payload.path(), "added.txt", "new");
    write(payload.path(), "web/index.html", "new");
    let install = tempfile::tempdir().unwrap();
    write(install.path(), "a.dll", "old");
    write(install.path(), "web", "a file where a folder is needed");
    let backup = install.path().join("backup");
    assert!(swap_in(payload.path(), install.path(), &backup).is_err());
    assert_eq!(read(install.path(), "a.dll"), "old");
    assert!(!install.path().join("added.txt").exists());
}

#[test]
fn a_failed_update_keeps_old_backups_and_names_a_stuck_one() {
    let archive = zip(&[
        file("fo4ide-desktop.exe", b"new"),
        file("fo4ide-host.exe", b"new"),
        file("radicle.dll", b"new"),
        file("web/index.html", b"new"),
    ]);
    let dir = tempfile::tempdir().unwrap();
    let staged = Staged { dir, sha256: sha256_hex(&archive), version: "1.0.0".to_string() };
    fs::write(staged.zip(), &archive).unwrap();
    let install = tempfile::tempdir().unwrap();
    let root = install.path();
    write(root, "web", "a file where a folder is needed");
    write(root, ".fo4ide-previous-1/radicle.dll", "only original");
    assert_eq!(refused(apply(&staged, root)), "IoError");
    assert_eq!(read(root, ".fo4ide-previous-1/radicle.dll"), "only original");

    let backup = root.join("gone");
    let done = [("radicle.dll".into(), true)];
    let error = roll_back(root, &backup, &done, std::io::Error::other("copy failed"));
    assert!(error.to_string().contains(&backup.display().to_string()), "{error}");
}

#[test]
fn rejects_superscript_device_names() {
    for name in ["COM\u{b9}", "lpt\u{b2}.txt", "x/LPT\u{b3}"] {
        assert!(safe_relative_path(name).is_none(), "{name}");
    }
    assert!(safe_relative_path("COMMA").is_some());
}
