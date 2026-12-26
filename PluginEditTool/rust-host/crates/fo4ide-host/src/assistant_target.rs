use std::{
    process::Command,
    sync::{Arc, RwLock},
};

use serde_json::{json, Value};

use crate::{
    assistant_open_code::{self as open_code, CliRun},
    assistant_prompt::{self as prompt, Plan, Provider, Question},
    assistant_transport as transport,
    rpc::{RpcError, RpcTarget},
    settings::Settings,
};

type HttpPost = Arc<dyn Fn(&Plan) -> Result<(u16, String), String> + Send + Sync>;

pub(crate) struct AssistantTarget {
    settings: Arc<RwLock<Settings>>,
    post: HttpPost,
    run: CliRun,
}

impl AssistantTarget {
    pub(crate) fn new(settings: Arc<RwLock<Settings>>) -> Self {
        Self::with_transport(
            settings,
            Arc::new(transport::http_post),
            Arc::new(|command: &mut Command, input: &str| transport::run_cli(command, input, open_code::TIMEOUT)),
        )
    }

    pub(crate) fn with_transport(settings: Arc<RwLock<Settings>>, post: HttpPost, run: CliRun) -> Self {
        Self { settings, post, run }
    }

    fn snapshot(&self) -> Settings {
        self.settings.read().expect("settings lock poisoned").clone()
    }

    fn status(&self) -> Value {
        match prompt::plan(&self.snapshot(), &Question::default()) {
            Ok(plan) => json!({ "configured": true, "provider": plan.provider.name(), "model": plan.model, "hint": "" }),
            Err(hint) => json!({ "configured": false, "provider": "none", "model": "", "hint": hint }),
        }
    }

    fn ask(&self, question: &Question) -> Value {
        let settings = self.snapshot();
        let plan = match prompt::plan(&settings, question) {
            Ok(plan) => plan,
            Err(hint) => return json!({ "configured": false, "hint": hint }),
        };
        let answer = if plan.provider == Provider::OpenCode {
            open_code::ask(&self.run, &settings.open_code_path, &plan.model, question)
        } else {
            (self.post)(&plan)
                .and_then(|(status, body)| prompt::parse_reply(plan.provider, status, &body))
                .map_err(|error| redact(error, &plan.secret))
        };
        let provider = plan.provider.name();
        match answer {
            Ok(answer) => json!({ "configured": true, "provider": provider, "model": plan.model, "answer": answer }),
            Err(error) => json!({ "configured": true, "provider": provider, "error": error }),
        }
    }
}

fn redact(text: String, secret: &str) -> String {
    if secret.is_empty() {
        text
    } else {
        text.replace(secret, "***")
    }
}

fn parse_question(argument: Option<&Value>) -> Result<Question, RpcError> {
    let invalid = |message: &str| RpcError::new("InvalidArgument", message);
    let request = match argument {
        Some(Value::String(text)) => serde_json::from_str(text).unwrap_or(Value::Null),
        Some(value) => value.clone(),
        None => Value::Null,
    };
    if !request.is_object() {
        return Err(invalid("Assistant request must be a JSON object."));
    }
    let text = |value: &Value| value.as_str().unwrap_or_default().to_string();
    let passages = request["passages"]
        .as_array()
        .into_iter()
        .flatten()
        .take(prompt::MAX_PASSAGES)
        .map(|row| (text(&row["title"]), text(&row["text"])))
        .collect();
    let question = Question {
        question: prompt::trimmed(&text(&request["question"])).to_string(),
        context: prompt::trimmed(&text(&request["context"])).to_string(),
        passages,
    };
    if question.question.is_empty() {
        return Err(invalid("Assistant question is empty."));
    }
    Ok(question)
}

impl RpcTarget for AssistantTarget {
    fn invoke(&self, method: &str, args: &[Value]) -> Result<Value, RpcError> {
        let reply = match method {
            "GetStatus" => self.status(),
            "Ask" => self.ask(&parse_question(args.first())?),
            _ => return Err(RpcError::unknown_method("assistant", method)),
        };
        Ok(Value::String(reply.to_string()))
    }
}

#[cfg(test)]
#[path = "assistant_target_tests.rs"]
mod tests;
