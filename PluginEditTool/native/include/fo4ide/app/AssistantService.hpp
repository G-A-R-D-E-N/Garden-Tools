#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>
#include <fo4ide/settings/Settings.hpp>

namespace fo4ide::app {

struct AssistantPassage {
    std::string title;
    std::string text;
};

struct AssistantQuestion {
    std::string question;
    std::string context;
    std::vector<AssistantPassage> passages;
};

enum class AssistantProvider { None, Anthropic, Gemini, Ollama };

struct AssistantHttpRequest {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
};

struct AssistantHttpResponse {
    int status{0};
    std::string body;
};

using AssistantHttpPost = std::function<Result<AssistantHttpResponse>(const AssistantHttpRequest&)>;

struct AssistantPlan {
    AssistantProvider provider{AssistantProvider::None};
    std::string model;
    std::string hint;
    AssistantHttpRequest request;
};

std::string_view assistantProviderName(AssistantProvider provider);
std::string assistantSystemPrompt();
std::string assistantUserMessage(const AssistantQuestion& question);
AssistantPlan planAssistantRequest(const settings::Settings& settings, const AssistantQuestion& question);
Result<std::string> parseAssistantResponse(AssistantProvider provider, int status, std::string_view body);
AssistantHttpPost platformAssistantHttpPost();

class AssistantTarget final : public rpc::Target {
public:
    AssistantTarget(settings::SharedSettings& settings, AssistantHttpPost post);

    Result<nlohmann::json> invoke(std::string_view method, const nlohmann::json& args) override;

private:
    settings::SharedSettings& settings_;
    AssistantHttpPost post_;
};

}  // namespace fo4ide::app
