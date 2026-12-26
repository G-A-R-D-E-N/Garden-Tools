use std::collections::BTreeSet;

use super::listing::Creation;
use crate::rpc::RpcError;

pub(crate) struct DraftKind {
    pub id: &'static str,
    pub label: &'static str,
    pub extension: &'static str,
    separator: &'static str,
    builtin: &'static str,
}

impl DraftKind {
    pub(crate) fn default_template(&self) -> String {
        self.builtin.replace("\r\n", "\n")
    }
}

pub(crate) static KINDS: [DraftKind; 3] = [
    DraftKind {
        id: "discord",
        label: "Discord",
        extension: "md",
        separator: "\n\n",
        builtin: include_str!("templates/discord.md"),
    },
    DraftKind {
        id: "reddit",
        label: "Reddit",
        extension: "md",
        separator: "\n\n---\n\n",
        builtin: include_str!("templates/reddit.md"),
    },
    DraftKind {
        id: "wiki",
        label: "Wiki",
        extension: "wiki",
        separator: "\n\n",
        builtin: include_str!("templates/wiki.wiki"),
    },
];

pub(crate) const PLACEHOLDERS: [&str; 14] = [
    "title", "author", "summary", "description", "price", "platforms", "categories", "published", "updated",
    "version", "url", "image_url", "id", "platform_emojis",
];

const NOT_LISTED: &str = "not listed";

pub(crate) fn kind(id: &str) -> Result<&'static DraftKind, RpcError> {
    KINDS
        .iter()
        .find(|kind| kind.id == id)
        .ok_or_else(|| RpcError::new("InvalidArgument", format!("Unknown draft kind: {id}")))
}

pub(crate) fn render(kind: &DraftKind, template: &str, items: &[Creation]) -> (String, Vec<String>) {
    let template = template.replace("\r\n", "\n");
    let mut unknown = BTreeSet::new();
    let blocks: Vec<String> = items
        .iter()
        .map(|item| {
            let value_of = |name: &str| {
                value(item, name).map(|v| if kind.id == "discord" { without_mentions(&v) } else { v })
            };
            fill(&template, value_of, &mut unknown).trim_end().to_string()
        })
        .collect();
    (blocks.join(kind.separator), unknown.into_iter().collect())
}

fn or_missing(text: &str) -> String {
    if text.is_empty() {
        NOT_LISTED.to_string()
    } else {
        text.to_string()
    }
}

fn summary(item: &Creation) -> String {
    if !item.overview.is_empty() {
        return item.overview.clone();
    }
    or_missing(item.description.lines().map(str::trim).find(|line| !line.is_empty()).unwrap_or(""))
}

fn platform_names(platforms: &[String]) -> String {
    let mut names: Vec<&str> = Vec::new();
    for platform in platforms {
        let name = match platform.as_str() {
            "WINDOWS" => "PC",
            "XBOXONE" | "XBOXSERIESX" => "Xbox",
            "PLAYSTATION4" | "PLAYSTATION5" => "PlayStation",
            other => other,
        };
        if !names.contains(&name) {
            names.push(name);
        }
    }
    names.join(", ")
}

fn platform_emojis(platforms: &[String]) -> String {
    let mut emojis: Vec<&str> = Vec::new();
    for platform in platforms {
        let emoji = match platform.as_str() {
            "WINDOWS" => "\u{1f4bb}",
            "XBOXONE" | "XBOXSERIESX" => "\u{1f7e2}",
            "PLAYSTATION4" | "PLAYSTATION5" => "\u{1f535}",
            "ALL" => "\u{1f310}",
            _ => continue,
        };
        if !emojis.contains(&emoji) {
            emojis.push(emoji);
        }
    }
    emojis.join(" ")
}

fn value(item: &Creation, name: &str) -> Option<String> {
    Some(match name {
        "title" => item.title.clone(),
        "author" => or_missing(&item.author),
        "summary" => summary(item),
        "description" => or_missing(if item.description.is_empty() { &item.overview } else { &item.description }),
        "price" => or_missing(&item.price),
        "platforms" => or_missing(&platform_names(&item.platforms)),
        "categories" => or_missing(&item.categories.join(", ")),
        "published" => or_missing(&item.published),
        "updated" => or_missing(&item.updated),
        "version" => or_missing(&item.version),
        "url" => or_missing(&item.url),
        "image_url" => item.image_url.clone(),
        "id" => item.id.clone(),
        "platform_emojis" => platform_emojis(&item.platforms),
        _ => return None,
    })
}

fn without_mentions(text: &str) -> String {
    text.replace("@everyone", "@\u{200b}everyone")
        .replace("@here", "@\u{200b}here")
        .replace("<@", "<@\u{200b}")
}

fn fill(template: &str, value_of: impl Fn(&str) -> Option<String>, unknown: &mut BTreeSet<String>) -> String {
    let mut out = String::with_capacity(template.len());
    let mut rest = template;
    while let Some(open) = rest.find('{') {
        out.push_str(&rest[..open]);
        let after = &rest[open + 1..];
        let length = after.find(|c: char| !(c.is_ascii_lowercase() || c == '_')).unwrap_or(after.len());
        let name = &after[..length];
        if !name.is_empty() && after[length..].starts_with('}') {
            if let Some(value) = value_of(name) {
                out.push_str(&value);
                rest = &after[length + 1..];
                continue;
            }
            let wiki_call = out.ends_with('{') && after[length + 1..].starts_with('}');
            if !wiki_call {
                unknown.insert(format!("{{{name}}}"));
            }
        }
        out.push('{');
        rest = after;
    }
    out.push_str(rest);
    out
}
