#include <algorithm>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

#include "../../apps/fo4ide/McpCatalog.hpp"

namespace {

class EchoTarget final : public fo4ide::rpc::Target {
public:
    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override {
        if (method != "Echo") {
            return std::unexpected(fo4ide::Error{"UnknownMethod", "unknown"});
        }
        return args;
    }
};

class ThrowingTool final : public fo4ide::mcp::Tool {
public:
    const fo4ide::mcp::ToolDefinition& definition() const noexcept override { return definition_; }
    fo4ide::mcp::ToolResult call(const nlohmann::json&) override {
        throw std::runtime_error("boom");
    }

private:
    fo4ide::mcp::ToolDefinition definition_{.name = "throws", .description = "throws"};
};

fo4ide::mcp::ToolDefinition echoDefinition() {
    return {
        .name = "echo",
        .description = "Echo one value",
        .inputSchema = {
            {"type", "object"},
            {"properties", {{"value", {{"type", "string"}}}}},
            {"required", nlohmann::json::array({"value"})}
        }
    };
}

}

TEST_CASE("MCP initialize matches the existing server contract") {
    fo4ide::mcp::Registry registry;
    fo4ide::mcp::StdioServer server(registry, "0.1.0-alpha.8");

    const auto response = server.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    REQUIRE(response.has_value());
    const auto json = nlohmann::json::parse(*response);
    CHECK(json.at("jsonrpc") == "2.0");
    CHECK(json.at("id") == 1);
    CHECK(json.at("result").at("protocolVersion") == "2024-11-05");
    CHECK(json.at("result").at("serverInfo").at("name") == "fo4editor");
    CHECK(json.at("result").at("serverInfo").at("version") == "0.1.0-alpha.8");
    CHECK(json.at("result").at("capabilities").contains("tools"));
}

TEST_CASE("MCP initialize never reports the old hardcoded version") {
    fo4ide::mcp::Registry registry;
    fo4ide::mcp::StdioServer server(registry);

    const auto response = server.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    REQUIRE(response.has_value());
    CHECK(nlohmann::json::parse(*response).at("result").at("serverInfo").at("version") != "1.0.0");
}

TEST_CASE("MCP notifications and malformed JSON produce no response") {
    fo4ide::mcp::Registry registry;
    fo4ide::mcp::StdioServer server(registry);

    CHECK_FALSE(server.handleLine("not-json").has_value());
    CHECK_FALSE(server.handleLine(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").has_value());
}

TEST_CASE("MCP tool definitions are sorted and callable") {
    fo4ide::mcp::Registry registry;
    auto zeta = std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "zeta", .description = "z"},
        [](const nlohmann::json&) { return fo4ide::mcp::ToolResult{"z", false}; });
    auto alpha = std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "alpha", .description = "a"},
        [](const nlohmann::json& args) {
            return fo4ide::mcp::ToolResult{args.value("text", std::string{}), false};
        });
    REQUIRE(registry.registerTool(zeta).has_value());
    REQUIRE(registry.registerTool(alpha).has_value());

    fo4ide::mcp::StdioServer server(registry);
    const auto listed = server.handleLine(R"({"jsonrpc":"2.0","id":"list","method":"tools/list"})");
    REQUIRE(listed.has_value());
    const auto listJson = nlohmann::json::parse(*listed);
    const auto& tools = listJson.at("result").at("tools");
    REQUIRE(tools.size() == 2);
    CHECK(tools.at(0).at("name") == "alpha");
    CHECK(tools.at(1).at("name") == "zeta");

    const auto called = server.handleLine(
        R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"alpha","arguments":{"text":"hello"}}})");
    REQUIRE(called.has_value());
    const auto callJson = nlohmann::json::parse(*called);
    CHECK_FALSE(callJson.at("result").at("isError").get<bool>());
    CHECK(callJson.at("result").at("content").at(0).at("text") == "hello");
}

TEST_CASE("MCP unknown method and unknown tool report structured errors") {
    fo4ide::mcp::Registry registry;
    fo4ide::mcp::StdioServer server(registry);

    const auto method = server.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"nope"})");
    REQUIRE(method.has_value());
    const auto methodJson = nlohmann::json::parse(*method);
    CHECK(methodJson.at("error").at("code") == -32601);

    const auto tool = server.handleLine(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"missing","arguments":{}}})");
    REQUIRE(tool.has_value());
    const auto toolJson = nlohmann::json::parse(*tool);
    CHECK(toolJson.at("result").at("isError").get<bool>());
    CHECK(toolJson.at("result").at("content").at(0).at("text").get<std::string>().find("Unknown MCP tool") != std::string::npos);
}

TEST_CASE("RPC-backed MCP tools map named arguments to positional RPC arguments") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoTarget>()).has_value());

    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Echo", {"value"});
    const auto result = tool.call({{"value", "hello"}});
    CHECK_FALSE(result.isError);
    CHECK(result.text == R"(["hello"])");
}

namespace {

class EchoArgsTarget final : public fo4ide::rpc::Target {
public:
    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override {
        if (method == "Args") return args;
        if (method == "Text") return args.at(0);
        if (method == "Fail") return std::unexpected(fo4ide::Error{"NifEditFailed", "block 6 has no key data"});
        return std::unexpected(fo4ide::Error{"UnknownMethod", "unknown"});
    }
};

}

TEST_CASE("RPC-backed MCP tools pass named arguments in declared order and null for absent optionals") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());

    auto optional = echoDefinition();
    optional.inputSchema.erase("required");
    fo4ide::mcp::RpcTool tool(optional, dispatcher, "test", "Args", {"b", "a", "c"});
    const auto result = tool.call({{"a", 1}, {"b", "x"}});
    CHECK_FALSE(result.isError);
    CHECK(result.text == R"(["x",1,null])");
}

TEST_CASE("RPC-backed MCP tools refuse an omitted or null required argument before dispatch") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());
    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Args", {"value"});

    const auto omitted = tool.call({{"other", "x"}});
    CHECK(omitted.isError);
    CHECK(omitted.text == "Missing argument: value");
    const auto nulled = tool.call({{"value", nullptr}});
    CHECK(nulled.isError);
    CHECK(nulled.text == "Missing argument: value");
    CHECK(tool.call(nlohmann::json::object()).text == "Missing argument: value");
    CHECK_FALSE(tool.call({{"value", "x"}}).isError);
}

TEST_CASE("RPC-backed MCP tools flag EXISTS: conflicts as failures and keep their text") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());
    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Text", {"value"});

    const auto conflict = tool.call({{"value", "EXISTS: Refusing to replace an existing file"}});
    CHECK(conflict.isError);
    CHECK(conflict.text == "EXISTS: Refusing to replace an existing file");
    CHECK_FALSE(tool.call({{"value", "Saved: EXISTS: not a prefix"}}).isError);
}

TEST_CASE("RPC-backed MCP tools flag Error: and ERR: text results as failures like catalog tools") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());
    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Text", {"value"});

    const auto failed = tool.call({{"value", "Error: nope"}});
    CHECK(failed.isError);
    CHECK(failed.text == "Error: nope");
    CHECK(tool.call({{"value", "ERR: bad"}}).isError);
    CHECK_FALSE(tool.call({{"value", "Errors are not a prefix match"}}).isError);
    CHECK_FALSE(tool.call({{"value", "Done: ok"}}).isError);
}

TEST_CASE("RPC-backed MCP tools report a ServiceTargets error envelope as an isError failure") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());
    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Fail", {"value"});

    const auto failed = tool.call({{"value", "x"}});
    CHECK(failed.isError);
    CHECK(failed.text == "NifEditFailed: block 6 has no key data");
}

TEST_CASE("RPC-backed MCP tools keep a GetGeometryBatch JSON string error envelope as text") {
    fo4ide::rpc::Dispatcher dispatcher;
    REQUIRE(dispatcher.registerTarget("test", std::make_shared<EchoArgsTarget>()).has_value());
    fo4ide::mcp::RpcTool tool(echoDefinition(), dispatcher, "test", "Text", {"value"});

    const auto reply = tool.call({{"value", R"({"error":"Error: GetGeometryBatch expects a JSON array of model paths."})"}});
    CHECK_FALSE(reply.isError);
    CHECK(reply.text == R"({"error":"Error: GetGeometryBatch expects a JSON array of model paths."})");
}

TEST_CASE("MCP stdio loop is newline-delimited") {
    fo4ide::mcp::Registry registry;
    fo4ide::mcp::StdioServer server(registry);
    std::istringstream input(
        "\n"
        R"({"jsonrpc":"2.0","id":1,"method":"ping"})" "\n"
        R"({"jsonrpc":"2.0","method":"notifications/initialized"})" "\n");
    std::ostringstream output;

    server.run(input, output);
    const auto text = output.str();
    REQUIRE_FALSE(text.empty());
    CHECK(text.back() == '\n');
    CHECK(std::count(text.begin(), text.end(), '\n') == 1);
}

TEST_CASE("MCP invalid UTF-8 tool output is replaced and the stdio loop keeps answering") {
    fo4ide::mcp::Registry registry;
    REQUIRE(registry.registerTool(std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "bad", .description = "bad"},
        [](const nlohmann::json&) { return fo4ide::mcp::ToolResult{std::string("ok\xff\xfe"), false}; })).has_value());
    fo4ide::mcp::StdioServer server(registry);
    std::istringstream input(
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"bad","arguments":{}}})" "\n"
        R"({"jsonrpc":"2.0","id":2,"method":"ping"})" "\n");
    std::ostringstream output;

    server.run(input, output);
    std::istringstream lines(output.str());
    std::string first;
    std::string second;
    REQUIRE(std::getline(lines, first));
    REQUIRE(std::getline(lines, second));

    const auto callJson = nlohmann::json::parse(first);
    const auto text = callJson.at("result").at("content").at(0).at("text").get<std::string>();
    CHECK(text.starts_with("ok"));
    CHECK(text.find("\xEF\xBF\xBD") != std::string::npos);
    CHECK(nlohmann::json::parse(second).at("id") == 2);
}

TEST_CASE("MCP tool exception becomes a JSON-RPC internal error and the stdio loop keeps answering") {
    fo4ide::mcp::Registry registry;
    REQUIRE(registry.registerTool(std::make_shared<ThrowingTool>()).has_value());
    fo4ide::mcp::StdioServer server(registry);
    std::istringstream input(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"throws","arguments":{}}})" "\n"
        R"({"jsonrpc":"2.0","id":4,"method":"ping"})" "\n");
    std::ostringstream output;

    server.run(input, output);
    std::istringstream lines(output.str());
    std::string first;
    std::string second;
    REQUIRE(std::getline(lines, first));
    REQUIRE(std::getline(lines, second));

    const auto failedJson = nlohmann::json::parse(first);
    CHECK(failedJson.at("id") == 3);
    CHECK(failedJson.at("error").at("code") == -32603);
    CHECK(failedJson.at("error").at("message") == "boom");
    CHECK(nlohmann::json::parse(second).at("id") == 4);
}

TEST_CASE("MCP before-first-call hook runs only for known tool calls and retries until it succeeds") {
    fo4ide::mcp::Registry registry;
    int hookRuns = 0;
    int handlerRuns = 0;
    bool failing = true;
    registry.setBeforeFirstCall([&]() -> std::optional<std::string> {
        ++hookRuns;
        if (failing) return std::string("load failed");
        return std::nullopt;
    });
    REQUIRE(registry.registerTool(std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "probe", .description = "probe"},
        [&](const nlohmann::json&) {
            ++handlerRuns;
            return fo4ide::mcp::ToolResult{"ran", false};
        })).has_value());
    fo4ide::mcp::StdioServer server(registry);

    REQUIRE(server.handleLine(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})").has_value());
    REQUIRE(server.handleLine(R"({"jsonrpc":"2.0","id":2,"method":"tools/list"})").has_value());
    CHECK(hookRuns == 0);

    const auto unknown = server.handleLine(
        R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"missing","arguments":{}}})");
    REQUIRE(unknown.has_value());
    CHECK(nlohmann::json::parse(*unknown).at("result").at("isError").get<bool>());
    CHECK(hookRuns == 0);

    const auto callProbe = [&server](int id) {
        const auto response = server.handleLine(
            R"({"jsonrpc":"2.0","id":)" + std::to_string(id) +
            R"(,"method":"tools/call","params":{"name":"probe","arguments":{}}})");
        REQUIRE(response.has_value());
        return nlohmann::json::parse(*response).at("result");
    };

    const auto failed = callProbe(4);
    CHECK(failed.at("isError").get<bool>());
    CHECK(failed.at("content").at(0).at("text") == "load failed");
    CHECK(hookRuns == 1);
    CHECK(handlerRuns == 0);

    failing = false;
    const auto retried = callProbe(5);
    CHECK_FALSE(retried.at("isError").get<bool>());
    CHECK(retried.at("content").at(0).at("text") == "ran");
    CHECK(hookRuns == 2);
    CHECK(handlerRuns == 1);

    const auto again = callProbe(6);
    CHECK_FALSE(again.at("isError").get<bool>());
    CHECK(hookRuns == 2);
    CHECK(handlerRuns == 2);
}

TEST_CASE("MCP tool image results add an image content block after the text block") {
    fo4ide::mcp::Registry registry;
    auto picture = std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "picture", .description = "returns an image"},
        [](const nlohmann::json&) {
            fo4ide::mcp::ToolResult result{"{\"drawn\":3}", false, std::nullopt};
            result.image = fo4ide::mcp::ToolImage{"image/png", "iVBORw0KGgo="};
            return result;
        });
    auto plain = std::make_shared<fo4ide::mcp::FunctionTool>(
        fo4ide::mcp::ToolDefinition{.name = "plain", .description = "text only"},
        [](const nlohmann::json&) { return fo4ide::mcp::ToolResult{"text", false}; });
    REQUIRE(registry.registerTool(picture).has_value());
    REQUIRE(registry.registerTool(plain).has_value());

    fo4ide::mcp::StdioServer server(registry);
    const auto withImage = server.handleLine(
        R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"picture","arguments":{}}})");
    REQUIRE(withImage.has_value());
    const auto imageContent = nlohmann::json::parse(*withImage).at("result").at("content");
    REQUIRE(imageContent.size() == 2);
    CHECK(imageContent.at(0).at("type") == "text");
    CHECK(imageContent.at(0).at("text") == "{\"drawn\":3}");
    CHECK(imageContent.at(1).at("type") == "image");
    CHECK(imageContent.at(1).at("mimeType") == "image/png");
    CHECK(imageContent.at(1).at("data") == "iVBORw0KGgo=");

    const auto textOnly = server.handleLine(
        R"({"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"plain","arguments":{}}})");
    REQUIRE(textOnly.has_value());
    const auto textContent = nlohmann::json::parse(*textOnly).at("result").at("content");
    CHECK(textContent.size() == 1);
    CHECK(textContent.at(0).at("type") == "text");
}

// Detects: the generate_cell_previs catalog fields must keep the positional order generateCellPrevis reads (patch, cell, source, shell, min_instances, apply, copy_vanilla_tome, lod_targets, patch_into_data).
TEST_CASE("generate_cell_previs catalog argument order matches the backend positions") {
    for (const auto& tool : fo4ide::app::editCatalogTools()) {
        if (tool.name != "generate_cell_previs") continue;
        CHECK(tool.fields == "patch_plugin:string,cell:string,source_plugin:string?,oc_shell:rpath?,min_instances:integer?,apply:boolean?,copy_vanilla_tome:boolean?,lod_targets:json?,patch_into_data:boolean?");
        return;
    }
    FAIL("generate_cell_previs is not in the edit catalog");
}

// Detects: the precombine_plan catalog fields must keep the positional order precombinePlan reads (cell, plugin, min_instances, lod_targets, group_limit, include_instances).
TEST_CASE("precombine_plan catalog argument order matches the backend positions") {
    for (const auto& tool : fo4ide::app::editCatalogTools()) {
        if (tool.name != "precombine_plan") continue;
        CHECK(tool.fields == "cell:string,plugin:string,min_instances:integer?,lod_targets:json?,group_limit:integer?,include_instances:boolean?");
        return;
    }
    FAIL("precombine_plan is not in the edit catalog");
}
