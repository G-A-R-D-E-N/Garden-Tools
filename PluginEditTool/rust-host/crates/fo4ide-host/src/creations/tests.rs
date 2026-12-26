use std::collections::HashMap;
use std::sync::{Arc, Mutex};

use serde_json::{json, Value};

use super::client::{Header, Image, ListingTransport, CONTENT_URL, CORE_URL, MAX_IMAGE_BYTES};
use super::drafts;
use super::listing::{parse_page, Creation};
use super::CreationsTarget;
use crate::rpc::{RpcError, RpcTarget};

type Request = (String, Vec<Header>);

#[derive(Default)]
struct FakeTransport {
    requests: Mutex<Vec<Request>>,
    core: Mutex<String>,
    listings: Mutex<Vec<Result<String, RpcError>>>,
    images: Mutex<HashMap<String, (&'static str, Vec<u8>)>>,
}

impl FakeTransport {
    fn serve(&self, url: &str, content_type: &'static str, bytes: Vec<u8>) {
        self.images.lock().unwrap().insert(url.to_string(), (content_type, bytes));
    }

    fn requests_for(&self, wanted: &str) -> usize {
        self.requests.lock().unwrap().iter().filter(|(url, _)| url == wanted).count()
    }
}

impl ListingTransport for FakeTransport {
    fn get(&self, url: &str, headers: &[Header]) -> Result<String, RpcError> {
        self.requests.lock().unwrap().push((url.to_string(), headers.to_vec()));
        if url == CORE_URL {
            return Ok(self.core.lock().unwrap().clone());
        }
        assert!(url.starts_with(CONTENT_URL), "unexpected request: {url}");
        self.listings.lock().unwrap().remove(0)
    }

    fn image(&self, url: &str) -> Result<Image, RpcError> {
        self.requests.lock().unwrap().push((url.to_string(), Vec::new()));
        let images = self.images.lock().unwrap();
        let (content_type, bytes) = images.get(url).unwrap_or_else(|| panic!("unexpected image request: {url}"));
        Ok(Image { content_type: content_type.to_string(), bytes: bytes.clone() })
    }
}

fn entry(id: &str) -> Value {
    json!({
        "content_id": id,
        "product": "FALLOUT4",
        "title": "Rust &amp; Ruin &#8211; Part 1",
        "author_displayname": "Builder",
        "overview": "A short pitch.",
        "description": "Line one.\r\nLine two.",
        "hardware_platforms": ["WINDOWS", "XBOXONE", "XBOXSERIESX"],
        "categories": ["Weapons"],
        "first_ptime": 1_700_000_000,
        "ptime": 1_750_000_000,
        "utime": "1750000000",
        "catalog_info": [{ "prices": [{ "amount": 500 }] }],
        "release_notes": [{ "release_notes": [
            { "version_name": "1.0", "utime": 1, "published": true },
            { "version_name": "1.2", "utime": 3, "published": true },
            { "version_name": "2.0-draft", "utime": 9, "published": false }
        ] }],
        "preview_image": { "s3bucket": "bucket", "s3key": "a/b.png" }
    })
}

fn listing(entries: Vec<Value>) -> String {
    json!({ "platform": { "response": { "data": entries } } }).to_string()
}

fn target(listings: Vec<Result<String, RpcError>>) -> (CreationsTarget, Arc<FakeTransport>, tempfile::TempDir) {
    let transport = Arc::new(FakeTransport::default());
    *transport.core.lock().unwrap() = json!({ "ugc": { "bnetKey": "public-key" } }).to_string();
    *transport.listings.lock().unwrap() = listings;
    let dir = tempfile::tempdir().unwrap();
    let target = CreationsTarget::with_transport(dir.path().join("creations"), transport.clone());
    (target, transport, dir)
}

#[test]
fn fetch_sends_the_public_key_maps_the_fields_and_reuses_a_cached_page() {
    let wrapped = json!({ "data": entry("abc-1") });
    let (target, transport, _dir) = target(vec![Ok(listing(vec![wrapped])), Ok(listing(vec![]))]);

    let first = target.invoke("FetchListing", &[json!(1)]).unwrap();
    assert_eq!(first["cached"], false);
    assert_eq!(first["hasMore"], false);
    let item = &first["items"][0];
    assert_eq!(item["title"], "Rust & Ruin \u{2013} Part 1");
    assert_eq!(item["price"], "500 Credits");
    assert_eq!(item["published"], "2023-11-14");
    assert_eq!(item["updated"], "2025-06-15");
    assert_eq!(item["version"], "1.2");
    assert_eq!(item["description"], "Line one.\nLine two.");
    assert_eq!(item["url"], "https://creations.bethesda.net/en/fallout4/details/abc-1");
    let image = item["imageUrl"].as_str().unwrap().strip_prefix("https://ugcmods.bethesda.net/image/").unwrap();
    let image: Value = serde_json::from_slice(&crate::base64::decode(image).unwrap()).unwrap();
    assert_eq!(image["bucket"], "bucket");
    assert_eq!(image["key"], "a/b.png");

    assert_eq!(target.invoke("FetchListing", &[json!(1)]).unwrap()["cached"], true);
    target.invoke("FetchListing", &[json!(2)]).unwrap();

    let requests = transport.requests.lock().unwrap();
    let urls: Vec<&str> = requests.iter().map(|(url, _)| url.as_str()).collect();
    assert_eq!(urls.len(), 3, "one key read and one request per new page: {urls:?}");
    assert_eq!(urls[0], CORE_URL);
    assert!(urls[1].contains("product=FALLOUT4") && urls[1].contains("marketplace=true") && urls[1].ends_with("&page=1"));
    assert!(urls[2].ends_with("&page=2"));
    assert!(requests[1].1.contains(&("x-bnet-key", "public-key".to_string())));
}

#[test]
fn a_changed_listing_shape_fails_and_names_what_is_missing() {
    let without = |field: &str| {
        let mut broken = entry("abc-1");
        broken.as_object_mut().unwrap().remove(field);
        listing(vec![broken])
    };
    let with = |field: &str, value: Value| {
        let mut broken = entry("abc-1");
        broken[field] = value;
        listing(vec![broken])
    };
    let mut undated = entry("abc-1");
    undated.as_object_mut().unwrap().remove("first_ptime");
    undated.as_object_mut().unwrap().remove("ptime");
    let cases = [
        ("<html>".to_string(), "not JSON"),
        (json!({ "results": [] }).to_string(), "platform.response.data"),
        (without("content_id"), "content_id"),
        (without("title"), "title"),
        (without("author_displayname"), "author_displayname"),
        (listing(vec![undated]), "publish date"),
        (with("first_ptime", json!(1_700_000_000_000_u64)), "first_ptime"),
        (with("catalog_info", json!({})), "catalog_info"),
        (with("categories", json!([{ "name": "Weapons" }])), "categories"),
        (with("screenshot_images", json!({})), "screenshot_images"),
    ];
    for (body, named) in cases {
        let error = parse_page(&body).err().unwrap_or_else(|| panic!("accepted a listing without {named}"));
        assert_eq!(error.kind, "CreationsListingChanged");
        assert!(error.message.contains(named), "{named}: {}", error.message);
    }

    let (target, transport, _dir) = target(vec![]);
    *transport.core.lock().unwrap() = json!({ "ugc": {} }).to_string();
    let error = target.invoke("FetchListing", &[]).unwrap_err();
    assert!(error.message.contains("bnetKey"), "{}", error.message);
}

#[test]
fn a_refused_request_reads_the_key_again_on_the_next_press() {
    let refused = RpcError::new("CreationsRefused", "HTTP 403");
    let (target, transport, _dir) = target(vec![Err(refused), Ok(listing(vec![entry("abc-1")]))]);
    assert_eq!(target.invoke("FetchListing", &[]).unwrap_err().kind, "CreationsRefused");
    target.invoke("FetchListing", &[]).unwrap();
    let reads = transport.requests.lock().unwrap().iter().filter(|(url, _)| url == CORE_URL).count();
    assert_eq!(reads, 2);
}

#[test]
fn drafts_fill_known_fields_once_and_defuse_discord_mentions() {
    let item = Creation {
        title: "Loud @everyone {author}".to_string(),
        author: "Builder".to_string(),
        price: "500 Credits".to_string(),
        ..Creation::default()
    };
    let template = "{title} / {{credits|{price}}} {{stub}} {titel} {version}\n";
    let kind = drafts::kind("discord").unwrap();
    let (text, unknown) = drafts::render(kind, template, &[item.clone(), item.clone()]);
    let block = "Loud @\u{200b}everyone {author} / {{credits|500 Credits}} {{stub}} {titel} not listed";
    assert_eq!(text, format!("{block}\n\n{block}"));
    assert_eq!(unknown, ["{titel}"]);

    let (reddit, _) = drafts::render(drafts::kind("reddit").unwrap(), "{title}", &[item.clone(), item.clone()]);
    assert_eq!(reddit, "Loud @everyone {author}\n\n---\n\nLoud @everyone {author}");

    let ported = Creation {
        platforms: ["WINDOWS", "XBOXONE", "XBOXSERIESX"].map(String::from).to_vec(),
        ..Creation::default()
    };
    let (text, _) = drafts::render(kind, &kind.default_template(), &[ported]);
    assert!(text.contains("Platforms: PC, Xbox \u{1f4bb} \u{1f7e2}\n"), "{text}");

    for kind in &drafts::KINDS {
        let (text, unknown) = drafts::render(kind, &kind.default_template(), &[item.clone()]);
        assert!(unknown.is_empty(), "{}: {unknown:?}", kind.id);
        assert!(text.contains("Builder"), "{}", kind.id);
    }
}

#[test]
fn an_edited_template_persists_until_it_is_reset() {
    let (target, _, dir) = target(vec![]);
    let saved = target.invoke("SetTemplate", &[json!("wiki"), json!("== {title} ==")]).unwrap();
    assert_eq!(saved["customized"], true);
    let item = json!([{ "title": "Lamp" }]);
    let draft = target.invoke("RenderDrafts", &[json!("wiki"), json!(""), item]).unwrap();
    assert_eq!(draft["text"], "== Lamp ==");

    let reset = target.invoke("SetTemplate", &[json!("wiki"), json!("")]).unwrap();
    assert_eq!(reset["customized"], false);
    assert!(!dir.path().join("creations").join("wiki.template").exists());
    assert_eq!(target.invoke("RenderDrafts", &[json!("wiki"), json!(""), json!([])]).unwrap_err().kind, "InvalidArgument");
}

#[test]
fn saving_a_draft_cannot_overwrite_other_kinds_of_file() {
    let (target, _, dir) = target(vec![]);
    let plugin = dir.path().join("Mod.esp");
    std::fs::write(&plugin, b"TES4").unwrap();
    for path in [plugin.to_string_lossy().into_owned(), "relative.md".to_string()] {
        let error = target.invoke("SaveDraft", &[json!(path), json!("text")]).unwrap_err();
        assert_eq!(error.kind, "InvalidArgument", "{path}");
    }
    assert_eq!(std::fs::read(&plugin).unwrap(), b"TES4");

    let draft = dir.path().join("post.md");
    target.invoke("SaveDraft", &[json!(draft.to_string_lossy()), json!("hello")]).unwrap();
    assert_eq!(std::fs::read_to_string(draft).unwrap(), "hello");
}

#[test]
fn images_are_saved_under_safe_names_and_only_when_they_are_images() {
    let mut listed = entry("abc-1");
    listed["title"] = json!("..\\..\\Evil: *Lamp?");
    listed["preview_image"] = json!({ "url": "https://img.example/preview" });
    listed["cover_image"] = json!({ "url": "https://img.example/page" });
    listed["screenshot_images"] =
        json!([{ "url": "https://img.example/huge" }, { "url": "https://img.example/preview" }]);
    let (target, transport, dir) = target(vec![Ok(listing(vec![listed]))]);
    transport.serve("https://img.example/preview", "image/png; charset=binary", b"png".to_vec());
    transport.serve("https://img.example/page", "text/html", b"<html>".to_vec());
    transport.serve("https://img.example/huge", "image/jpeg", vec![0; MAX_IMAGE_BYTES + 1]);
    let out = dir.path().join("out");
    std::fs::create_dir(&out).unwrap();
    let args = [json!(out.to_string_lossy()), json!(["abc-1"])];

    assert_eq!(target.invoke("SaveImages", &args).unwrap_err().kind, "InvalidArgument", "not fetched yet");
    target.invoke("FetchListing", &[]).unwrap();
    let relative = [json!("out"), json!(["abc-1"])];
    assert_eq!(target.invoke("SaveImages", &relative).unwrap_err().kind, "InvalidArgument");

    let first = target.invoke("SaveImages", &args).unwrap();
    assert_eq!(first["saved"], 1);
    assert_eq!(first["failed"].as_array().unwrap().len(), 2, "{first}");
    let names: Vec<String> = std::fs::read_dir(&out)
        .unwrap()
        .map(|file| file.unwrap().file_name().to_string_lossy().into_owned())
        .collect();
    assert_eq!(names, ["Evil___Lamp_abc-1_01.png"]);

    let second = target.invoke("SaveImages", &args).unwrap();
    assert_eq!((&second["saved"], &second["skipped"]), (&json!(0), &json!(1)));
    assert_eq!(transport.requests_for("https://img.example/preview"), 1);
}

#[test]
fn the_released_since_date_survives_a_restart_until_cleared() {
    let (first, transport, dir) = target(vec![]);
    assert_eq!(first.invoke("GetCutoff", &[]).unwrap(), "");
    first.invoke("SetCutoff", &[json!("2025-06-15")]).unwrap();
    assert_eq!(first.invoke("SetCutoff", &[json!("June")]).unwrap_err().kind, "InvalidArgument");

    let restarted = CreationsTarget::with_transport(dir.path().join("creations"), transport);
    assert_eq!(restarted.invoke("GetCutoff", &[]).unwrap(), "2025-06-15");
    restarted.invoke("SetCutoff", &[json!("")]).unwrap();
    assert_eq!(restarted.invoke("GetCutoff", &[]).unwrap(), "");
}
