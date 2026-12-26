use serde_json::{json, Value};

use crate::settings::Settings;

const MAX_QUESTION_BYTES: usize = 4000;
const MAX_CONTEXT_BYTES: usize = 2000;
pub(crate) const MAX_PASSAGES: usize = 6;
const MAX_PASSAGE_BYTES: usize = 2500;
const MAX_TITLE_BYTES: usize = 200;
const MAX_ANSWER_TOKENS: u32 = 1024;
const DEFAULT_ANTHROPIC_MODEL: &str = "claude-sonnet-5-5";
const DEFAULT_GEMINI_MODEL: &str = "gemini-2.0-flash";
const DEFAULT_OLLAMA_URL: &str = "http://localhost:11434";

pub(crate) const SYSTEM_PROMPT: &str = "You are the friendly helper inside FO4IDE, a Fallout 4 modding tool. \
Answer questions about Fallout 4 modding (plugins, masters, load order, FormIDs, ESL flag, \
cleaning ITM and UDR records, BA2 archives, previs, Papyrus) and about using FO4IDE. \
Prefer the reference passages supplied with the question; if they do not cover it, say so \
instead of guessing. Be short and practical, use markdown, and never ask for API keys or passwords.";

#[derive(Default)]
pub(crate) struct Question {
    pub question: String,
    pub context: String,
    pub passages: Vec<(String, String)>,
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum Provider {
    Anthropic,
    Gemini,
    Ollama,
    OpenCode,
}

impl Provider {
    pub(crate) fn name(self) -> &'static str {
        match self {
            Self::Anthropic => "anthropic",
            Self::Gemini => "gemini",
            Self::Ollama => "ollama",
            Self::OpenCode => "opencode",
        }
    }
}

// Invariant: headers and secret hold the API key, so this type must never be printed or logged.
pub(crate) struct Plan {
    pub provider: Provider,
    pub model: String,
    pub url: String,
    pub headers: Vec<(&'static str, String)>,
    pub body: String,
    pub secret: String,
}

impl Plan {
    fn new(provider: Provider, model: String) -> Self {
        Self {
            provider,
            model,
            url: String::new(),
            headers: Vec::new(),
            body: String::new(),
            secret: String::new(),
        }
    }
}

pub(crate) fn trimmed(value: &str) -> &str {
    value.trim_matches(|c: char| matches!(c, ' ' | '\t'..='\r'))
}

pub(crate) fn truncate(value: &str, max_bytes: usize) -> &str {
    if value.len() <= max_bytes {
        return value;
    }
    let mut cut = max_bytes;
    while !value.is_char_boundary(cut) {
        cut -= 1;
    }
    &value[..cut]
}

fn is_model_id(model: &str, max_bytes: usize, extra: &str) -> bool {
    !model.is_empty()
        && model.len() <= max_bytes
        && model.chars().all(|c| c.is_ascii_alphanumeric() || extra.contains(c))
}

pub(crate) fn user_message(question: &Question) -> String {
    let mut out = String::new();
    if !question.passages.is_empty() {
        out.push_str("Reference passages from the FO4IDE help:\n\n");
        for (title, text) in question.passages.iter().take(MAX_PASSAGES) {
            let title = truncate(title, MAX_TITLE_BYTES);
            let text = truncate(text, MAX_PASSAGE_BYTES);
            out.push_str(&format!("### {title}\n{text}\n\n"));
        }
    }
    if !question.context.is_empty() {
        let context = truncate(&question.context, MAX_CONTEXT_BYTES);
        out.push_str(&format!("The user currently has this record open in FO4IDE: {context}\n\n"));
    }
    out.push_str("Question: ");
    out.push_str(truncate(&question.question, MAX_QUESTION_BYTES));
    out
}

fn plan_anthropic(settings: &Settings, user: &str) -> Result<Plan, &'static str> {
    let key = trimmed(&settings.anthropic_api_key);
    if key.is_empty() {
        return Err("Add your Anthropic API key in Settings > AI Provider.");
    }
    let model = match trimmed(&settings.model) {
        "" => DEFAULT_ANTHROPIC_MODEL,
        model => model,
    };
    let mut plan = Plan::new(Provider::Anthropic, model.to_string());
    plan.url = "https://api.anthropic.com/v1/messages".to_string();
    plan.headers = vec![
        ("x-api-key", key.to_string()),
        ("anthropic-version", "2023-06-01".to_string()),
        ("content-type", "application/json".to_string()),
    ];
    plan.body = json!({
        "model": model,
        "max_tokens": MAX_ANSWER_TOKENS,
        "system": SYSTEM_PROMPT,
        "messages": [{ "role": "user", "content": user }],
    })
    .to_string();
    plan.secret = key.to_string();
    Ok(plan)
}

fn plan_gemini(settings: &Settings, user: &str) -> Result<Plan, &'static str> {
    let key = trimmed(&settings.gemini_api_key);
    if key.is_empty() {
        return Err("Add your Gemini API key in Settings > AI Provider.");
    }
    let model = match trimmed(&settings.gemini_model) {
        "" => DEFAULT_GEMINI_MODEL,
        model => model,
    };
    if !is_model_id(model, 100, ".-_:") {
        return Err("The Gemini model id in Settings > AI Provider is not valid.");
    }
    let mut plan = Plan::new(Provider::Gemini, model.to_string());
    plan.url = format!("https://generativelanguage.googleapis.com/v1beta/models/{model}:generateContent");
    plan.headers = vec![
        ("x-goog-api-key", key.to_string()),
        ("content-type", "application/json".to_string()),
    ];
    plan.body = json!({
        "systemInstruction": { "parts": [{ "text": SYSTEM_PROMPT }] },
        "contents": [{ "role": "user", "parts": [{ "text": user }] }],
        "generationConfig": { "maxOutputTokens": MAX_ANSWER_TOKENS },
    })
    .to_string();
    plan.secret = key.to_string();
    Ok(plan)
}

fn plan_ollama(settings: &Settings, user: &str) -> Result<Plan, &'static str> {
    let model = trimmed(&settings.ollama_model);
    if model.is_empty() {
        return Err("Set an Ollama model in Settings > AI Provider.");
    }
    let base = match trimmed(&settings.ollama_url) {
        "" => DEFAULT_OLLAMA_URL,
        url => url,
    }
    .trim_end_matches('/');
    if !base.starts_with("http://") && !base.starts_with("https://") {
        return Err("The Ollama URL in Settings > AI Provider must start with http:// or https://.");
    }
    let mut plan = Plan::new(Provider::Ollama, model.to_string());
    plan.url = format!("{base}/api/chat");
    plan.headers = vec![("content-type", "application/json".to_string())];
    plan.body = json!({
        "model": model,
        "stream": false,
        "messages": [
            { "role": "system", "content": SYSTEM_PROMPT },
            { "role": "user", "content": user },
        ],
    })
    .to_string();
    Ok(plan)
}

fn plan_open_code(settings: &Settings) -> Result<Plan, &'static str> {
    let model = trimmed(&settings.open_code_model);
    if !model.is_empty() && (model.starts_with('-') || !is_model_id(model, 128, ".-_:/")) {
        return Err("The OpenCode model id in Settings > AI Provider is not valid.");
    }
    Ok(Plan::new(Provider::OpenCode, model.to_string()))
}

pub(crate) fn plan(settings: &Settings, question: &Question) -> Result<Plan, &'static str> {
    let mut provider = trimmed(&settings.ai_provider).to_ascii_lowercase();
    if provider.is_empty() {
        if !trimmed(&settings.anthropic_api_key).is_empty() {
            provider = "anthropic".to_string();
        } else if !trimmed(&settings.gemini_api_key).is_empty() {
            provider = "gemini".to_string();
        }
    }
    let user = user_message(question);
    match provider.as_str() {
        "anthropic" => plan_anthropic(settings, &user),
        "gemini" => plan_gemini(settings, &user),
        "ollama" => plan_ollama(settings, &user),
        "opencode" => plan_open_code(settings),
        "claudecode" => Err("The helper cannot use Claude Code (CLI). Choose Claude (Anthropic API), Gemini or Ollama in Settings > AI Provider."),
        _ => Err("To get AI answers, add an Anthropic or Gemini API key (or an Ollama model) in Settings > AI Provider."),
    }
}

fn error_detail(parsed: &Value) -> &str {
    let error = &parsed["error"];
    error
        .as_str()
        .or_else(|| error["message"].as_str())
        .filter(|message| !message.is_empty())
        .unwrap_or("no details")
}

fn text_parts(parts: &Value, only_type: Option<&str>) -> String {
    parts
        .as_array()
        .into_iter()
        .flatten()
        .filter(|part| only_type.is_none_or(|kind| part["type"] == kind))
        .filter_map(|part| part["text"].as_str())
        .collect()
}

pub(crate) fn parse_reply(provider: Provider, status: u16, body: &str) -> Result<String, String> {
    let parsed: Value = serde_json::from_str(body).unwrap_or(Value::Null);
    let name = provider.name();
    if !(200..300).contains(&status) {
        return Err(format!("{name} returned HTTP {status}: {}", error_detail(&parsed)));
    }
    if !parsed.is_object() {
        return Err(format!("{name} returned an unreadable reply."));
    }
    let answer = match provider {
        Provider::Anthropic => text_parts(&parsed["content"], Some("text")),
        Provider::Gemini => text_parts(&parsed["candidates"][0]["content"]["parts"], None),
        Provider::Ollama => parsed["message"]["content"].as_str().unwrap_or_default().to_string(),
        Provider::OpenCode => String::new(),
    };
    match trimmed(&answer) {
        "" => Err(format!("{name} returned an empty answer.")),
        answer => Ok(answer.to_string()),
    }
}
