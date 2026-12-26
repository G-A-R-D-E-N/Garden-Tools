use serde::{Deserialize, Serialize};
use serde_json::{Map, Value};

use crate::debug_tools_target::iso_utc;
use crate::rpc::RpcError;

pub(crate) const PRODUCT: &str = "FALLOUT4";
const MAX_EPOCH_SECONDS: f64 = 1e11;

#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
pub(crate) struct Creation {
    pub id: String,
    pub title: String,
    pub author: String,
    pub overview: String,
    pub description: String,
    pub price: String,
    pub platforms: Vec<String>,
    pub categories: Vec<String>,
    pub published: String,
    pub updated: String,
    pub version: String,
    pub url: String,
    pub image_url: String,
    #[serde(skip)]
    pub images: Vec<String>,
}

pub(crate) struct Listing {
    pub items: Vec<Creation>,
    pub entry_count: usize,
}

pub(crate) fn changed(detail: impl std::fmt::Display) -> RpcError {
    RpcError::new(
        "CreationsListingChanged",
        format!("The Creations listing is not in the expected form: {detail}. It is an unofficial Bethesda.net service and has probably changed."),
    )
}

pub(crate) fn parse_json(body: &str) -> Result<Value, RpcError> {
    serde_json::from_str(body).map_err(|e| changed(format!("the reply is not JSON ({e})")))
}

pub(crate) fn parse_page(body: &str) -> Result<Listing, RpcError> {
    let payload = parse_json(body)?;
    let entries = payload
        .pointer("/platform/response/data")
        .and_then(Value::as_array)
        .ok_or_else(|| changed("platform.response.data is not a list"))?;
    let mut items = Vec::with_capacity(entries.len());
    for (index, entry) in entries.iter().enumerate() {
        if let Some(item) = parse_entry(index, entry)? {
            items.push(item);
        }
    }
    if !items.is_empty() && items.iter().all(|item| item.author.is_empty()) {
        return Err(changed("no entry names an author_displayname"));
    }
    if !items.is_empty() && items.iter().all(|item| item.published.is_empty()) {
        return Err(changed("no entry has a publish date (first_ptime or ptime)"));
    }
    Ok(Listing { items, entry_count: entries.len() })
}

fn parse_entry(index: usize, entry: &Value) -> Result<Option<Creation>, RpcError> {
    let number = index + 1;
    let outer = entry.as_object().ok_or_else(|| changed(format!("entry {number} is not an object")))?;
    let fields = match outer.get("data") {
        None | Some(Value::Null) => outer,
        Some(Value::Object(inner)) => inner,
        Some(_) => return Err(changed(format!("entry {number} has a data field that is not an object"))),
    };
    let entry = Entry { number, fields };
    let product = entry.text("product")?;
    if !product.is_empty() && !product.eq_ignore_ascii_case(PRODUCT) {
        return Ok(None);
    }
    let id = match entry.get("content_id") {
        Some(Value::String(id)) if !id.trim().is_empty() => id.trim().to_string(),
        Some(Value::Number(id)) => id.to_string(),
        _ => return Err(changed(format!("entry {number} has no content_id"))),
    };
    let title = entry.text("title")?;
    if title.is_empty() {
        return Err(changed(format!("entry {number} has no title")));
    }
    let first_published = entry.date("first_ptime")?;
    let published = if first_published.is_empty() { entry.date("ptime")? } else { first_published };
    let preview = entry.image("preview_image")?;
    let cover = entry.image("cover_image")?;
    let image_url = preview.clone().or_else(|| cover.clone()).unwrap_or_default();
    let mut images = Vec::new();
    for url in [preview, cover].into_iter().flatten().chain(entry.screenshots()?) {
        if !images.contains(&url) {
            images.push(url);
        }
    }
    Ok(Some(Creation {
        url: details_url(&id),
        title,
        author: entry.text("author_displayname")?,
        overview: entry.text("overview")?,
        description: entry.text("description")?,
        price: entry.price()?,
        platforms: entry.strings("hardware_platforms")?,
        categories: entry.strings("categories")?,
        published,
        updated: entry.date("utime")?,
        version: entry.latest_version()?,
        image_url,
        images,
        id,
    }))
}

fn details_url(id: &str) -> String {
    let plain = id.chars().all(|c| c.is_ascii_alphanumeric() || c == '-' || c == '_');
    if plain {
        format!("https://creations.bethesda.net/en/fallout4/details/{id}")
    } else {
        String::new()
    }
}

fn cdn_image_url(bucket: &str, key: &str) -> String {
    let request = serde_json::json!({
        "bucket": bucket,
        "key": key,
        "edits": { "resize": {} },
        "outputFormat": "webp",
    });
    format!("https://ugcmods.bethesda.net/image/{}", crate::base64::encode(request.to_string().as_bytes()))
}

fn as_number(value: &Value) -> Option<f64> {
    match value {
        Value::Number(n) => n.as_f64(),
        Value::String(s) => s.trim().parse().ok(),
        _ => None,
    }
}

struct Entry<'a> {
    number: usize,
    fields: &'a Map<String, Value>,
}

impl<'a> Entry<'a> {
    fn wrong(&self, field: &str, expected: &str) -> RpcError {
        changed(format!("entry {} has a {field} that is not {expected}", self.number))
    }

    fn get(&self, field: &str) -> Option<&'a Value> {
        self.fields.get(field).filter(|value| !value.is_null())
    }

    fn text(&self, field: &str) -> Result<String, RpcError> {
        match self.get(field) {
            None => Ok(String::new()),
            Some(Value::String(text)) => Ok(clean(text)),
            Some(_) => Err(self.wrong(field, "text")),
        }
    }

    fn list(&self, field: &str) -> Result<&'a [Value], RpcError> {
        match self.get(field) {
            None => Ok(&[]),
            Some(Value::Array(items)) => Ok(items),
            Some(_) => Err(self.wrong(field, "a list")),
        }
    }

    fn strings(&self, field: &str) -> Result<Vec<String>, RpcError> {
        self.list(field)?
            .iter()
            .map(|value| value.as_str().map(clean).ok_or_else(|| self.wrong(field, "a list of text")))
            .collect()
    }

    fn date(&self, field: &str) -> Result<String, RpcError> {
        let Some(value) = self.get(field) else {
            return Ok(String::new());
        };
        let seconds = as_number(value)
            .filter(|seconds| (0.0..MAX_EPOCH_SECONDS).contains(seconds))
            .ok_or_else(|| self.wrong(field, "a time in seconds"))? as u64;
        if seconds == 0 {
            return Ok(String::new());
        }
        Ok(iso_utc(seconds * 1000).chars().take(10).collect())
    }

    fn price(&self) -> Result<String, RpcError> {
        for catalog in self.list("catalog_info")? {
            let prices = match catalog.get("prices") {
                None | Some(Value::Null) => continue,
                Some(Value::Array(prices)) => prices,
                Some(_) => return Err(self.wrong("catalog_info.prices", "a list")),
            };
            for amount in prices.iter().filter_map(|price| price.get("amount")).filter(|a| !a.is_null()) {
                let amount = as_number(amount)
                    .filter(|a| a.is_finite() && *a >= 0.0)
                    .ok_or_else(|| self.wrong("price amount", "a number"))?;
                return Ok(if amount == 0.0 { "Free".to_string() } else { format!("{amount} Credits") });
            }
        }
        Ok(String::new())
    }

    fn latest_version(&self) -> Result<String, RpcError> {
        let mut latest: Option<(f64, String)> = None;
        let notes = self
            .list("release_notes")?
            .iter()
            .filter_map(|group| group.get("release_notes").and_then(Value::as_array))
            .flatten();
        for note in notes {
            if note.get("published") == Some(&Value::Bool(false)) {
                continue;
            }
            let Some(name) = note.get("version_name").and_then(Value::as_str).map(clean) else {
                continue;
            };
            let time = note.get("utime").and_then(as_number).unwrap_or(0.0);
            let older = matches!(&latest, Some((best, _)) if time <= *best);
            if !name.is_empty() && !older {
                latest = Some((time, name));
            }
        }
        Ok(latest.map(|(_, name)| name).unwrap_or_default())
    }

    fn image(&self, field: &str) -> Result<Option<String>, RpcError> {
        self.get(field).map_or(Ok(None), |value| self.image_url(field, value))
    }

    fn screenshots(&self) -> Result<Vec<String>, RpcError> {
        let mut urls = Vec::new();
        for value in self.list("screenshot_images")?.iter().filter(|value| !value.is_null()) {
            urls.extend(self.image_url("screenshot_images", value)?);
        }
        Ok(urls)
    }

    fn image_url(&self, field: &str, value: &Value) -> Result<Option<String>, RpcError> {
        let image = value.as_object().ok_or_else(|| self.wrong(field, "an object"))?;
        let text = |key: &str| image.get(key).and_then(Value::as_str).filter(|v| !v.is_empty());
        if let Some(url) = text("url").filter(|url| url.starts_with("https://")) {
            return Ok(Some(url.to_string()));
        }
        Ok(text("s3bucket").zip(text("s3key")).map(|(bucket, key)| cdn_image_url(bucket, key)))
    }
}

fn clean(raw: &str) -> String {
    unescape_entities(&raw.replace("\r\n", "\n").replace('\r', "\n")).trim().to_string()
}

fn unescape_entities(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    let mut rest = text;
    while let Some(start) = rest.find('&') {
        out.push_str(&rest[..start]);
        rest = &rest[start + 1..];
        let decoded = rest
            .bytes()
            .take(9)
            .position(|byte| byte == b';')
            .and_then(|end| entity(&rest[..end]).map(|c| (c, end + 1)));
        match decoded {
            Some((c, length)) => {
                out.push(c);
                rest = &rest[length..];
            }
            None => out.push('&'),
        }
    }
    out.push_str(rest);
    out
}

fn entity(name: &str) -> Option<char> {
    Some(match name {
        "amp" => '&',
        "lt" => '<',
        "gt" => '>',
        "quot" => '"',
        "apos" => '\'',
        "nbsp" => '\u{a0}',
        "lsquo" => '\u{2018}',
        "rsquo" => '\u{2019}',
        "ldquo" => '\u{201c}',
        "rdquo" => '\u{201d}',
        "ndash" => '\u{2013}',
        "mdash" => '\u{2014}',
        "hellip" => '\u{2026}',
        _ => {
            let code = name.strip_prefix('#')?;
            let code = match code.strip_prefix(['x', 'X']) {
                Some(hex) => u32::from_str_radix(hex, 16).ok()?,
                None => code.parse().ok()?,
            };
            return char::from_u32(code);
        }
    })
}
