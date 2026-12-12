#include <fo4ide/app/AssistantService.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>

namespace fo4ide::app {
namespace {

constexpr std::size_t kMaxQuestionBytes = 4000;
constexpr std::size_t kMaxContextBytes = 2000;
constexpr std::size_t kMaxPassages = 6;
constexpr std::size_t kMaxPassageBytes = 2500;
constexpr int kMaxAnswerTokens = 1024;
constexpr std::string_view kDefaultAnthropicModel = "claude-sonnet-5-5";
constexpr std::string_view kDefaultGeminiModel = "gemini-2.0-flash";
constexpr std::string_view kDefaultOllamaUrl = "http://localhost:11434";

std::string trimmed(std::string value) {
    const auto notSpace = [](unsigned char ch) { return !std::isspace(ch); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(), value.end());
    return value;
}

std::string truncateUtf8(std::string value, std::size_t maxBytes) {
    if (value.size() <= maxBytes) return value;
    std::size_t cut = maxBytes;
    while (cut > 0 && (static_cast<unsigned char>(value[cut]) & 0xC0u) == 0x80u) --cut;
    value.resize(cut);
    return value;
}

std::string dumpJson(const nlohmann::json& value) {
    return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

bool isModelIdSafe(const std::string& model) {
    if (model.empty() || model.size() > 100) return false;
    return std::all_of(model.begin(), model.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '.' || ch == '-' || ch == '_' || ch == ':';
    });
}

std::string redact(std::string text, const std::string& secret) {
    if (secret.empty()) return text;
    for (std::size_t at = text.find(secret); at != std::string::npos; at = text.find(secret, at + 3)) {
        text.replace(at, secret.size(), "***");
    }
    return text;
}

std::string providerErrorMessage(const nlohmann::json& parsed) {
    if (!parsed.is_object()) return {};
    const auto it = parsed.find("error");
    if (it == parsed.end()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_object()) {
        const auto message = it->find("message");
        if (message != it->end() && message->is_string()) return message->get<std::string>();
    }
    return {};
}

AssistantPlan unconfigured(std::string hint) {
    AssistantPlan plan;
    plan.hint = std::move(hint);
    return plan;
}

std::string stringOf(const nlohmann::json& object, const char* key) {
    if (!object.is_object()) return {};
    const auto it = object.find(key);
    return it != object.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

constexpr char kAddKeyHint[] =
    "To get AI answers, add an Anthropic or Gemini API key (or an Ollama model) in Settings > AI Provider.";
constexpr char kNoHttpClientHint[] =
    "AI answers need the HTTPS client that only the Windows build bundles.";

}  // namespace

std::string_view assistantProviderName(AssistantProvider provider) {
    switch (provider) {
        case AssistantProvider::Anthropic: return "anthropic";
        case AssistantProvider::Gemini: return "gemini";
        case AssistantProvider::Ollama: return "ollama";
        case AssistantProvider::None: break;
    }
    return "none";
}

std::string assistantSystemPrompt() {
    return "You are the friendly robot helper inside FO4IDE, a Fallout 4 modding tool. "
           "Answer questions about Fallout 4 modding (plugins, masters, load order, FormIDs, ESL flag, "
           "cleaning ITM and UDR records, BA2 archives, previs, Papyrus) and about using FO4IDE. "
           "Prefer the reference passages supplied with the question; if they do not cover it, say so "
           "instead of guessing. Be short and practical, use markdown, and never ask for API keys or passwords.";
}

std::string assistantUserMessage(const AssistantQuestion& question) {
    std::string out;
    if (!question.passages.empty()) {
        out += "Reference passages from the FO4IDE help:\n\n";
        std::size_t count = 0;
        for (const auto& passage : question.passages) {
            if (count++ == kMaxPassages) break;
            out += "### " + truncateUtf8(passage.title, 200) + "\n" + truncateUtf8(passage.text, kMaxPassageBytes) + "\n\n";
        }
    }
    if (!question.context.empty()) {
        out += "The user currently has this record open in FO4IDE: " +
               truncateUtf8(question.context, kMaxContextBytes) + "\n\n";
    }
    out += "Question: " + truncateUtf8(question.question, kMaxQuestionBytes);
    return out;
}

AssistantPlan planAssistantRequest(const settings::Settings& settings, const AssistantQuestion& question) {
    auto provider = trimmed(settings.aiProvider);
    std::transform(provider.begin(), provider.end(), provider.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    const auto anthropicKey = trimmed(settings.anthropicApiKey);
    const auto geminiKey = trimmed(settings.geminiApiKey);
    if (provider.empty()) provider = !anthropicKey.empty() ? "anthropic" : !geminiKey.empty() ? "gemini" : "";

    AssistantPlan plan;
    const auto systemPrompt = assistantSystemPrompt();
    const auto user = assistantUserMessage(question);

    if (provider == "anthropic") {
        if (anthropicKey.empty()) return unconfigured("Add your Anthropic API key in Settings > AI Provider.");
        plan.provider = AssistantProvider::Anthropic;
        plan.model = trimmed(settings.model);
        if (plan.model.empty()) plan.model = std::string(kDefaultAnthropicModel);
        plan.request.url = "https://api.anthropic.com/v1/messages";
        plan.request.headers = {{"x-api-key", anthropicKey},
                                {"anthropic-version", "2023-06-01"},
                                {"content-type", "application/json"}};
        plan.request.body = dumpJson({
            {"model", plan.model},
            {"max_tokens", kMaxAnswerTokens},
            {"system", systemPrompt},
            {"messages", nlohmann::json::array({{{"role", "user"}, {"content", user}}})},
        });
        return plan;
    }
    if (provider == "gemini") {
        if (geminiKey.empty()) return unconfigured("Add your Gemini API key in Settings > AI Provider.");
        plan.provider = AssistantProvider::Gemini;
        plan.model = trimmed(settings.geminiModel);
        if (plan.model.empty()) plan.model = std::string(kDefaultGeminiModel);
        if (!isModelIdSafe(plan.model)) return unconfigured("The Gemini model id in Settings > AI Provider is not valid.");
        plan.request.url = "https://generativelanguage.googleapis.com/v1beta/models/" + plan.model + ":generateContent";
        plan.request.headers = {{"x-goog-api-key", geminiKey}, {"content-type", "application/json"}};
        plan.request.body = dumpJson({
            {"systemInstruction", {{"parts", nlohmann::json::array({{{"text", systemPrompt}}})}}},
            {"contents", nlohmann::json::array({{{"role", "user"}, {"parts", nlohmann::json::array({{{"text", user}}})}}})},
            {"generationConfig", {{"maxOutputTokens", kMaxAnswerTokens}}},
        });
        return plan;
    }
    if (provider == "ollama") {
        plan.model = trimmed(settings.ollamaModel);
        if (plan.model.empty()) return unconfigured("Set an Ollama model in Settings > AI Provider.");
        auto base = trimmed(settings.ollamaUrl);
        if (base.empty()) base = std::string(kDefaultOllamaUrl);
        while (!base.empty() && base.back() == '/') base.pop_back();
        if (base.rfind("http://", 0) != 0 && base.rfind("https://", 0) != 0) {
            return unconfigured("The Ollama URL in Settings > AI Provider must start with http:// or https://.");
        }
        plan.provider = AssistantProvider::Ollama;
        plan.request.url = base + "/api/chat";
        plan.request.headers = {{"content-type", "application/json"}};
        plan.request.body = dumpJson({
            {"model", plan.model},
            {"stream", false},
            {"messages", nlohmann::json::array({{{"role", "system"}, {"content", systemPrompt}},
                                                {{"role", "user"}, {"content", user}}})},
        });
        return plan;
    }
    if (provider == "claudecode") {
        return unconfigured(
            "The robot cannot use Claude Code (CLI). Choose Claude (Anthropic API), Gemini or Ollama in Settings > AI Provider.");
    }
    return unconfigured(kAddKeyHint);
}

Result<std::string> parseAssistantResponse(AssistantProvider provider, int status, std::string_view body) {
    nlohmann::json parsed = nlohmann::json::parse(std::string(body), nullptr, false);
    const auto name = std::string(assistantProviderName(provider));
    if (status < 200 || status >= 300) {
        auto message = providerErrorMessage(parsed);
        if (message.empty()) message = "no details";
        return std::unexpected(Error{"ProviderError", name + " returned HTTP " + std::to_string(status) + ": " + message});
    }
    if (!parsed.is_object()) return std::unexpected(Error{"ProviderError", name + " returned an unreadable reply."});

    std::string answer;
    if (provider == AssistantProvider::Anthropic) {
        if (const auto content = parsed.find("content"); content != parsed.end() && content->is_array()) {
            for (const auto& part : *content) {
                if (stringOf(part, "type") == "text") answer += stringOf(part, "text");
            }
        }
    } else if (provider == AssistantProvider::Gemini) {
        if (const auto candidates = parsed.find("candidates"); candidates != parsed.end() &&
            candidates->is_array() && !candidates->empty() && (*candidates)[0].is_object()) {
            const auto& content = (*candidates)[0].contains("content") ? (*candidates)[0]["content"] : nlohmann::json{};
            if (const auto parts = content.find("parts"); parts != content.end() && parts->is_array()) {
                for (const auto& part : *parts) answer += stringOf(part, "text");
            }
        }
    } else if (provider == AssistantProvider::Ollama) {
        if (const auto message = parsed.find("message"); message != parsed.end() && message->is_object()) {
            answer = stringOf(*message, "content");
        }
    }
    answer = trimmed(std::move(answer));
    if (answer.empty()) return std::unexpected(Error{"ProviderError", name + " returned an empty answer."});
    return answer;
}

AssistantTarget::AssistantTarget(settings::SharedSettings& settings, AssistantHttpPost post)
    : settings_(settings), post_(std::move(post)) {}

Result<nlohmann::json> AssistantTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "GetStatus") {
        if (!post_) return dumpJson({{"configured", false}, {"provider", "none"}, {"model", ""}, {"hint", kNoHttpClientHint}});
        const auto plan = planAssistantRequest(settings_.snapshot(), {});
        return dumpJson({
            {"configured", plan.provider != AssistantProvider::None},
            {"provider", std::string(assistantProviderName(plan.provider))},
            {"model", plan.model},
            {"hint", plan.hint},
        });
    }
    if (method != "Ask") return std::unexpected(Error{"UnknownMethod", "Unknown assistant RPC method: " + std::string(method)});

    nlohmann::json request = args.is_array() && !args.empty() ? args[0] : args;
    if (request.is_string()) request = nlohmann::json::parse(request.get<std::string>(), nullptr, false);
    if (!request.is_object()) return std::unexpected(Error{"InvalidArgument", "Assistant request must be a JSON object."});

    AssistantQuestion question;
    question.question = trimmed(stringOf(request, "question"));
    question.context = trimmed(stringOf(request, "context"));
    if (question.question.empty()) return std::unexpected(Error{"InvalidArgument", "Assistant question is empty."});
    if (const auto passages = request.find("passages"); passages != request.end() && passages->is_array()) {
        for (const auto& row : *passages) {
            if (question.passages.size() >= kMaxPassages) break;
            question.passages.push_back({stringOf(row, "title"), stringOf(row, "text")});
        }
    }

    if (!post_) return dumpJson({{"configured", false}, {"hint", kNoHttpClientHint}});

    const auto snapshot = settings_.snapshot();
    const auto plan = planAssistantRequest(snapshot, question);
    if (plan.provider == AssistantProvider::None) {
        return dumpJson({{"configured", false}, {"hint", plan.hint}});
    }

    const std::string secret = plan.provider == AssistantProvider::Anthropic ? trimmed(snapshot.anthropicApiKey)
                             : plan.provider == AssistantProvider::Gemini ? trimmed(snapshot.geminiApiKey)
                             : std::string{};
    const auto name = std::string(assistantProviderName(plan.provider));
    auto reply = post_(plan.request);
    Result<std::string> answer = reply ? parseAssistantResponse(plan.provider, reply->status, reply->body)
                                       : Result<std::string>(std::unexpected(reply.error()));
    if (!answer) {
        return dumpJson({{"configured", true}, {"provider", name}, {"error", redact(answer.error().message, secret)}});
    }
    return dumpJson({{"configured", true}, {"provider", name}, {"model", plan.model}, {"answer", *answer}});
}

}  // namespace fo4ide::app
