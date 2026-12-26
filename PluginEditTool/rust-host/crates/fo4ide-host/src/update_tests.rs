use serde_json::{json, Value};

use super::{check, parse_build_info, BuildInfo, Offer, SemVer};
use crate::rpc::RpcError;
use crate::update_fetch::{is_allowed_api_url, Hop};

fn installed(version: &str) -> BuildInfo {
    parse_build_info(&format!("version={version}\ncommit=abc\n"), "0.798")
}

fn reply(status: u16, location: &str, body: &str) -> Result<Hop, RpcError> {
    Ok(Hop {
        status,
        location: location.to_string(),
        body: body.as_bytes().to_vec(),
    })
}

fn kind(result: Result<(Value, Option<Offer>), RpcError>) -> String {
    result.err().expect("refused").kind
}

#[test]
fn allows_only_the_github_api_host_over_https() {
    assert!(is_allowed_api_url("HTTPS://API.GITHUB.COM/repos/a/b"));
    for url in [
        "http://api.github.com/x",
        "https://api.github.com:443/x",
        "https://user@api.github.com/x",
        "https://api.github.com\\@evil.example/x",
        "https://api.github.com.evil.example/x",
        "https://github.com/x",
        "https://api.github.com/x y",
        "/repos/a/b",
    ] {
        assert!(!is_allowed_api_url(url), "{url}");
    }
}

#[test]
fn refuses_redirects_off_the_allowlist_and_redirect_loops() {
    let build = installed("0.1.0");
    let off_host = check("a/b", &build, |_| reply(302, "https://evil.example/releases", ""));
    assert_eq!(kind(off_host), "DisallowedUrl");

    let mut requests = 0;
    let looping = check("a/b", &build, |url| {
        requests += 1;
        reply(301, url, "")
    });
    assert_eq!(kind(looping), "HttpError");
    assert_eq!(requests, 6);
}

#[test]
fn refuses_bad_repositories_and_bad_feeds() {
    let build = installed("0.1.0");
    for repo in ["a", "a/", "/b", "a/b/c", "a/..", "a/b?x=1"] {
        let result = check(repo, &build, |_| panic!("no request for {repo}"));
        assert_eq!(kind(result), "InvalidRepository", "{repo}");
    }
    for (status, body, expected) in [
        (404, "", "NoUpdateFeed"),
        (200, "[]", "NoUpdateFeed"),
        (500, "", "HttpError"),
        (200, "{}", "ParseError"),
        (200, "nope", "ParseError"),
    ] {
        assert_eq!(kind(check("a/b", &build, |_| reply(status, "", body))), expected, "{body}");
    }
}

#[test]
fn picks_the_newest_prefixed_release() {
    let releases = json!([
        { "tag_name": "v9.0.0", "assets": [{ "name": "other.zip", "browser_download_url": "u9" }] },
        { "tag_name": "fo4ide-v0.1.0-alpha.9", "body": null },
        { "tag_name": "fo4ide-v0.1.0-alpha.10", "html_url": "page", "assets": [
            { "name": "a.zip", "browser_download_url": "first" },
            { "name": "FO4RecordEditor-10.zip", "browser_download_url": "zip" },
            { "name": "release-metadata.txt", "browser_download_url": "meta" }
        ] },
        { "tag_name": "fo4ide-v2.0.0", "draft": true }
    ])
    .to_string();
    let (value, offer) = check("a/b", &installed("0.1.0-alpha.9"), |_| reply(200, "", &releases)).unwrap();
    assert!(offer.is_none(), "not a Windows package name");
    let out: Value = serde_json::from_str(value.as_str().unwrap()).unwrap();
    assert_eq!(out["latestVersion"], "0.1.0-alpha.10");
    assert_eq!(out["updateAvailable"], true);
    assert_eq!(out["assetUrl"], "zip");
    assert_eq!(out["metadataUrl"], "meta");
    assert_eq!(out["releaseUrl"], "page");
    assert_eq!(out["currentCommit"], "abc");
    assert_eq!(out["radicleAbi"], "0.798");
}

#[test]
fn orders_versions_like_semver() {
    let parse = |text| SemVer::parse(text).expect(text);
    assert!(parse("0.1.0-alpha.9") < parse("0.1.0-alpha.10"));
    assert!(parse("0.1.0-alpha.10") < parse("0.1.0"));
    assert!(parse("0.1.0-1") < parse("0.1.0-alpha"));
    assert!(parse("v0.1.0-alpha") < parse("fo4ide-v0.1.0-alpha.1+build"));
    for bad in ["", "1.2", "1.2.3.4", "1.2.x", "1.2.3-", "1.2.3-a..b", "1.2.+3"] {
        assert!(SemVer::parse(bad).is_none(), "{bad}");
    }
}

#[test]
fn offers_the_windows_zip_with_its_digest_only_when_newer() {
    let releases = json!([{ "tag_name": "fo4ide-v0.1.0-alpha.15", "assets": [
        { "name": "radicle-0.1.0-alpha.15-source.zip", "browser_download_url": "source", "digest": "sha256:bb" },
        { "name": "FO4IDE-0.1.0-alpha.15-windows-x64.zip", "browser_download_url": "windows", "digest": "sha256:aa" }
    ] }])
    .to_string();
    let offered = |version| check("a/b", &installed(version), |_| reply(200, "", &releases)).unwrap().1;
    let offer = offered("0.1.0-alpha.14").expect("offer");
    assert_eq!((offer.asset_url.as_str(), offer.digest.as_str()), ("windows", "sha256:aa"));
    assert_eq!(offer.version, "0.1.0-alpha.15");
    assert!(offered("0.1.0-alpha.15").is_none());
}
