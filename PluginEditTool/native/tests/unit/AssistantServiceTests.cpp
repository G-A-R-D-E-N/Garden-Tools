#include <string>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <fo4ide/app/AssistantService.hpp>
#include <fo4ide/settings/Settings.hpp>

namespace {

using fo4ide::Error;
using fo4ide::app::AssistantHttpPost;
using fo4ide::app::AssistantHttpRequest;
using fo4ide::app::AssistantHttpResponse;
using fo4ide::app::AssistantProvider;
using fo4ide::app::AssistantQuestion;
using fo4ide::app::AssistantTarget;
using fo4ide::app::parseAssistantResponse;
using fo4ide::app::planAssistantRequest;
using fo4ide::settings::SharedSettings;
using fo4ide::settings::Settings;

constexpr const char* kSecret = "sk-ant-SECRET-1234";

AssistantQuestion sampleQuestion() {
    AssistantQuestion q;
    q.question = "What is an ESL flag?";
    q.passages.push_back({"ESL", "Light plugins hold at most 4096 records."});
    return q;
}

Settings anthropicSettings() {
    Settings s;
    s.aiProvider = "anthropic";
    s.anthropicApiKey = kSecret;
    return s;
}

std::string headerValue(const AssistantHttpRequest& request, const std::string& name) {
    for (const auto& [key, value] : request.headers) {
        if (key == name) return value;
    }
    return {};
}

struct StubPost {
    int status{200};
    std::string body;
    int calls{0};
    AssistantHttpRequest last;

    AssistantHttpPost fn() {
        return [this](const AssistantHttpRequest& request) -> fo4ide::Result<AssistantHttpResponse> {
            ++calls;
            last = request;
            return AssistantHttpResponse{status, body};
        };
    }
};

}  // namespace

TEST_CASE("assistant builds an Anthropic request with the stored model default, system prompt and passages") {
    const auto plan = planAssistantRequest(anthropicSettings(), sampleQuestion());
    REQUIRE(plan.provider == AssistantProvider::Anthropic);
    CHECK(plan.model == "claude-sonnet-5-5");
    CHECK(plan.request.url == "https://api.anthropic.com/v1/messages");
    CHECK(headerValue(plan.request, "x-api-key") == kSecret);
    CHECK(headerValue(plan.request, "anthropic-version") == "2023-06-01");
    const auto body = nlohmann::json::parse(plan.request.body);
    CHECK(body["model"] == "claude-sonnet-5-5");
    CHECK(body["system"].get<std::string>().find("FO4IDE") != std::string::npos);
    const auto user = body["messages"][0]["content"].get<std::string>();
    CHECK(user.find("Light plugins hold at most 4096 records.") != std::string::npos);
    CHECK(user.find("Question: What is an ESL flag?") != std::string::npos);
    CHECK(plan.request.body.find(kSecret) == std::string::npos);

    auto chosen = anthropicSettings();
    chosen.model = "claude-opus-4-8";
    CHECK(planAssistantRequest(chosen, sampleQuestion()).model == "claude-opus-4-8");
}

TEST_CASE("assistant sends the open record only when a context string is supplied") {
    auto question = sampleQuestion();
    CHECK(fo4ide::app::assistantUserMessage(question).find("currently has this record open") == std::string::npos);
    question.context = "Iron Sword [00012345]";
    const auto message = fo4ide::app::assistantUserMessage(question);
    CHECK(message.find("Iron Sword [00012345]") != std::string::npos);
}

TEST_CASE("assistant builds Gemini and Ollama requests and keeps the key out of the URL and body") {
    Settings gemini;
    gemini.aiProvider = "gemini";
    gemini.geminiApiKey = "gem-SECRET";
    const auto g = planAssistantRequest(gemini, sampleQuestion());
    REQUIRE(g.provider == AssistantProvider::Gemini);
    CHECK(g.request.url == "https://generativelanguage.googleapis.com/v1beta/models/gemini-2.0-flash:generateContent");
    CHECK(headerValue(g.request, "x-goog-api-key") == "gem-SECRET");
    CHECK(g.request.url.find("gem-SECRET") == std::string::npos);
    CHECK(g.request.body.find("gem-SECRET") == std::string::npos);

    gemini.geminiModel = "../evil?x=1";
    CHECK(planAssistantRequest(gemini, sampleQuestion()).provider == AssistantProvider::None);

    Settings ollama;
    ollama.aiProvider = "ollama";
    ollama.ollamaModel = "llama3";
    ollama.ollamaUrl = "http://localhost:11434/";
    const auto o = planAssistantRequest(ollama, sampleQuestion());
    REQUIRE(o.provider == AssistantProvider::Ollama);
    CHECK(o.request.url == "http://localhost:11434/api/chat");
    CHECK(nlohmann::json::parse(o.request.body)["stream"] == false);

    ollama.ollamaModel.clear();
    CHECK(planAssistantRequest(ollama, sampleQuestion()).provider == AssistantProvider::None);
}

TEST_CASE("assistant is unconfigured without a key and says where to add one") {
    const auto none = planAssistantRequest(Settings{}, sampleQuestion());
    CHECK(none.provider == AssistantProvider::None);
    CHECK(none.hint.find("Settings") != std::string::npos);

    Settings cli;
    cli.aiProvider = "claudecode";
    cli.anthropicApiKey = kSecret;
    CHECK(planAssistantRequest(cli, sampleQuestion()).provider == AssistantProvider::None);

    Settings blankProvider;
    blankProvider.geminiApiKey = "gem";
    CHECK(planAssistantRequest(blankProvider, sampleQuestion()).provider == AssistantProvider::Gemini);
}

TEST_CASE("assistant parses provider replies and provider errors") {
    const auto anthropic = parseAssistantResponse(AssistantProvider::Anthropic, 200,
        R"({"content":[{"type":"text","text":"Hello "},{"type":"text","text":"there"}]})");
    REQUIRE(anthropic);
    CHECK(*anthropic == "Hello there");

    const auto gemini = parseAssistantResponse(AssistantProvider::Gemini, 200,
        R"({"candidates":[{"content":{"parts":[{"text":"Hi"}]}}]})");
    REQUIRE(gemini);
    CHECK(*gemini == "Hi");

    const auto ollama = parseAssistantResponse(AssistantProvider::Ollama, 200, R"({"message":{"role":"assistant","content":"Yo"}})");
    REQUIRE(ollama);
    CHECK(*ollama == "Yo");

    const auto denied = parseAssistantResponse(AssistantProvider::Anthropic, 401, R"({"error":{"message":"invalid x-api-key"}})");
    REQUIRE_FALSE(denied);
    CHECK(denied.error().message.find("401") != std::string::npos);
    CHECK_FALSE(parseAssistantResponse(AssistantProvider::Gemini, 200, "not json"));
    CHECK_FALSE(parseAssistantResponse(AssistantProvider::Ollama, 200, R"({"message":{"content":""}})"));
}

TEST_CASE("AssistantTarget answers through the injected client and never returns a key") {
    SharedSettings shared(anthropicSettings());
    StubPost stub;
    stub.body = R"({"content":[{"type":"text","text":"ESL means light plugin."}]})";
    AssistantTarget target(shared, stub.fn());

    const auto request = nlohmann::json{{"question", "What is ESL?"}, {"context", ""},
                                        {"passages", nlohmann::json::array({{{"title", "ESL"}, {"text", "Light."}}})}};
    const auto reply = target.invoke("Ask", nlohmann::json::array({request.dump()}));
    REQUIRE(reply);
    const auto text = reply->get<std::string>();
    const auto parsed = nlohmann::json::parse(text);
    CHECK(parsed["answer"] == "ESL means light plugin.");
    CHECK(parsed["configured"] == true);
    CHECK(text.find(kSecret) == std::string::npos);
    CHECK(stub.calls == 1);

    const auto status = target.invoke("GetStatus", nlohmann::json::array());
    REQUIRE(status);
    const auto statusText = status->get<std::string>();
    CHECK(nlohmann::json::parse(statusText)["provider"] == "anthropic");
    CHECK(statusText.find(kSecret) == std::string::npos);
}

TEST_CASE("AssistantTarget reports an unconfigured provider without calling the network") {
    SharedSettings shared{Settings{}};
    StubPost stub;
    AssistantTarget target(shared, stub.fn());
    const auto reply = target.invoke("Ask", nlohmann::json::array({nlohmann::json::object({{"question", "hi"}}).dump()}));
    REQUIRE(reply);
    const auto parsed = nlohmann::json::parse(reply->get<std::string>());
    CHECK(parsed["configured"] == false);
    CHECK(parsed["hint"].get<std::string>().find("Settings") != std::string::npos);
    CHECK(stub.calls == 0);
    CHECK_FALSE(target.invoke("Ask", nlohmann::json::array({nlohmann::json::object({{"question", " "}}).dump()})));
    CHECK_FALSE(target.invoke("Nope", nlohmann::json::array()));
}

// Constraint, detects a build with no HTTPS client (Linux) reporting the assistant as configured so every question fails.
TEST_CASE("AssistantTarget without an HTTP client reports itself unconfigured even with a key set") {
    SharedSettings shared(anthropicSettings());
    AssistantTarget target(shared, fo4ide::app::AssistantHttpPost{});
    const auto status = target.invoke("GetStatus", nlohmann::json::array());
    REQUIRE(status);
    const auto parsed = nlohmann::json::parse(status->get<std::string>());
    CHECK(parsed["configured"] == false);
    CHECK(parsed["provider"] == "none");
    CHECK_FALSE(parsed["hint"].get<std::string>().empty());
    const auto reply = target.invoke("Ask", nlohmann::json::array({nlohmann::json::object({{"question", "hi"}}).dump()}));
    REQUIRE(reply);
    CHECK(nlohmann::json::parse(reply->get<std::string>())["configured"] == false);
#if !defined(_WIN32)
    CHECK_FALSE(static_cast<bool>(fo4ide::app::platformAssistantHttpPost()));
#endif
}

TEST_CASE("AssistantTarget redacts the key from provider error text") {
    SharedSettings shared(anthropicSettings());
    StubPost stub;
    stub.status = 401;
    stub.body = std::string(R"({"error":{"message":"bad key )") + kSecret + R"("}})";
    AssistantTarget target(shared, stub.fn());
    const auto reply = target.invoke("Ask", nlohmann::json::array({nlohmann::json::object({{"question", "hi"}}).dump()}));
    REQUIRE(reply);
    const auto text = reply->get<std::string>();
    CHECK(text.find(kSecret) == std::string::npos);
    CHECK(nlohmann::json::parse(text).contains("error"));
}
