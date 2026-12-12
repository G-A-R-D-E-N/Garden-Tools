#include <chrono>
#include "../helpers/TempRoot.hpp"
#include <filesystem>
#include <fstream>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <httplib.h>

#include <fo4ide/core/Base64.hpp>
#include <fo4ide/core/PayloadLimits.hpp>
#include <fo4ide/events/EventBus.hpp>
#include <fo4ide/http/HttpServer.hpp>
#include <fo4ide/mcp/McpServer.hpp>
#include <fo4ide/rpc/RpcDispatcher.hpp>

#include "../../apps/fo4ide/McpAttach.hpp"

using namespace std::chrono_literals;

TEST_CASE("HTTP server can stop immediately after startup") {
    for (int iteration = 0; iteration < 50; ++iteration) {
        fo4ide::events::EventBus events;
        fo4ide::rpc::Dispatcher rpc;
        fo4ide::http::HttpServer server(rpc, events);
        REQUIRE(server.start({.host = "127.0.0.1", .port = 0, .webRoot = {}, .token = "test"}).has_value());
        server.stop();
        CHECK_FALSE(server.running());
    }
}

namespace {

constexpr const char* kToken = "0123456789abcdef0123456789abcdef";

class EchoTarget final : public fo4ide::rpc::Target {
public:
    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override {
        return nlohmann::json{{"method", method}, {"args", args}};
    }
};

struct ServerFixture {
    std::filesystem::path root;
    fo4ide::events::EventBus events;
    fo4ide::rpc::Dispatcher rpc;
    fo4ide::http::HttpServer server;
    int port{0};

    ServerFixture()
        : root(std::filesystem::temp_directory_path() /
               ("fo4ide_http_" + fo4ide_test::uniqueTempName())),
          server(rpc, events) {
        std::filesystem::create_directories(root / "assets");
        std::ofstream(root / "index.html") << "<html>native</html>";
        std::ofstream(root / "assets" / "app.js") << "console.log('native');";
        REQUIRE(rpc.registerTarget("echo", std::make_shared<EchoTarget>()).has_value());
        auto started = server.start({.host = "127.0.0.1", .port = 0, .webRoot = root, .token = kToken});
        REQUIRE(started.has_value());
        port = *started;
    }

    ~ServerFixture() {
        server.stop();
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

}

TEST_CASE("HTTP health reports native RPC targets") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    auto response = client.Get("/api/health");
    REQUIRE(response);
    REQUIRE(response->status == 200);
    const auto json = nlohmann::json::parse(response->body);
    CHECK(json.at("ok") == true);
    CHECK(json.at("targets")[0] == "echo");
}

TEST_CASE("HTTP RPC preserves the existing JSON envelope") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const nlohmann::json request{
        {"target", "echo"},
        {"method", "Run"},
        {"args", nlohmann::json::array({"one", 2})}
    };
    auto response = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", kToken}},
                                request.dump(), "application/json");
    REQUIRE(response);
    REQUIRE(response->status == 200);
    const auto json = nlohmann::json::parse(response->body);
    CHECK(json.at("ok") == true);
    CHECK(json.at("value").at("method") == "Run");
    CHECK(json.at("value").at("args")[0] == "one");
}

TEST_CASE("HTTP RPC refuses a missing or wrong access token") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);

    auto missing = client.Post("/rpc", std::string{}, "application/json");
    REQUIRE(missing);
    CHECK(missing->status == 401);

    auto wrong = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", "wrong"}}, std::string{},
                             "application/json");
    REQUIRE(wrong);
    CHECK(wrong->status == 401);
}

TEST_CASE("HTTP RPC requires an application/json content type") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const std::string body = R"({"target":"echo","method":"Run","args":[]})";

    auto plain = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", kToken}}, std::string{}, "text/plain");
    REQUIRE(plain);
    CHECK(plain->status == 415);

    auto charset = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", kToken}}, body,
                               "Application/JSON; charset=utf-8");
    REQUIRE(charset);
    CHECK(charset->status == 200);
}

TEST_CASE("HTTP refuses Host headers that are not this loopback server") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const std::string evil = "evil.example:" + std::to_string(fixture.port);

    auto rpc = client.Post("/rpc", httplib::Headers{{"Host", evil}, {"X-FO4IDE-Token", kToken}},
                           std::string{}, "application/json");
    REQUIRE(rpc);
    CHECK(rpc->status == 403);

    auto page = client.Get("/", httplib::Headers{{"Host", evil}});
    REQUIRE(page);
    CHECK(page->status == 403);

    auto local = client.Get("/api/health",
                            httplib::Headers{{"Host", "localhost:" + std::to_string(fixture.port)}});
    REQUIRE(local);
    CHECK(local->status == 200);
}

TEST_CASE("HTTP RPC accepts a body carrying the largest dropped file", "[large]") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const std::vector<std::byte> file(fo4ide::core::kMaxDroppedFileBytes);
    const std::string body = R"({"target":"echo","method":"Run","args":[")" +
                             fo4ide::core::encodeBase64(file) + R"("]})";

    const auto response = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", kToken}},
                                      body, "application/json");
    REQUIRE(response);
    CHECK(response->status == 200);
}

TEST_CASE("HTTP RPC refuses request bodies over the body cap") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const std::string body = R"({"target":"echo","method":"Run","args":[")" +
                             std::string(fo4ide::core::kMaxRequestBytes, 'a') + R"("]})";

    const auto response = client.Post("/rpc", httplib::Headers{{"X-FO4IDE-Token", kToken}},
                                      body, "application/json");
    const bool accepted = response && response->status == 200;
    CHECK_FALSE(accepted);
}

TEST_CASE("HTTP refuses an unauthenticated oversized RPC body before reading it") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    const std::string body(fo4ide::core::kMaxRequestBytes + 1, 'a');

    const auto response = client.Post("/rpc", body, "application/json");
    const bool sizeRejected = response && response->status == 413;
    CHECK_FALSE(sizeRejected);
    const bool accepted = response && response->status == 200;
    CHECK_FALSE(accepted);
}

TEST_CASE("HTTP accepts the bracketed IPv6 loopback Host only when bound to ::1") {
    fo4ide::events::EventBus events;
    fo4ide::rpc::Dispatcher rpc;
    fo4ide::http::HttpServer server(rpc, events);
    auto started = server.start({.host = "::1", .port = 0, .webRoot = {}, .token = kToken});
    REQUIRE(started.has_value());

    httplib::Client client("::1", *started);
    auto local = client.Get("/api/health",
                            httplib::Headers{{"Host", "[::1]:" + std::to_string(*started)}});
    REQUIRE(local);
    CHECK(local->status == 200);

    auto foreign = client.Get("/api/health",
                              httplib::Headers{{"Host", "evil.example:" + std::to_string(*started)}});
    REQUIRE(foreign);
    CHECK(foreign->status == 403);
}

TEST_CASE("HTTP events require the access token in a header") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    client.set_read_timeout(2s);

    std::string body;
    static_cast<void>(client.Get("/events", [&](const char* data, std::size_t length) {
        body.append(data, length);
        return false;
    }));
    CHECK(body.find("Unauthorized") != std::string::npos);

    body.clear();
    static_cast<void>(client.Get("/events?t=" + std::string(kToken), [&](const char* data, std::size_t length) {
        body.append(data, length);
        return false;
    }));
    CHECK(body.find("Unauthorized") != std::string::npos);
}

TEST_CASE("HTTP HEAD on events requires the access token") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);

    auto head = client.Head("/events");
    REQUIRE(head);
    CHECK(head->status == 401);
}

TEST_CASE("SSE emits existing Type plus payload fields") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);
    client.set_read_timeout(2s);

    std::string received;
    std::jthread publisher([&fixture] {
        for (int i = 0; i < 100 && fixture.events.subscriberCount() == 0; ++i) {
            std::this_thread::sleep_for(5ms);
        }
        fixture.events.publish({"SetStatus", {{"Text", "Loading"}}});
    });

    static_cast<void>(client.Get("/events", httplib::Headers{{"X-FO4IDE-Token", kToken}},
                                 [&](const char* data, std::size_t length) {
        received.append(data, length);
        return received.find("data: ") == std::string::npos;
    }));

    CHECK(received.find("\"Type\":\"SetStatus\"") != std::string::npos);
    CHECK(received.find("\"Text\":\"Loading\"") != std::string::npos);
}

TEST_CASE("HTTP server serves the existing web bundle shape") {
    ServerFixture fixture;
    httplib::Client client("127.0.0.1", fixture.port);

    auto index = client.Get("/");
    REQUIRE(index);
    CHECK(index->status == 200);
    CHECK(index->body == "<html>native</html>");

    auto asset = client.Get("/assets/app.js");
    REQUIRE(asset);
    CHECK(asset->status == 200);
    CHECK(asset->body == "console.log('native');");
}

TEST_CASE("HTTP refuses non-loopback binds") {
    fo4ide::events::EventBus events;
    fo4ide::rpc::Dispatcher rpc;
    fo4ide::http::HttpServer server(rpc, events);
    auto result = server.start({.host = "0.0.0.0", .port = 0, .webRoot = {}, .token = {}});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "UnsafeHttpBind");
}

TEST_CASE("HTTP server refuses to start without an access token") {
    fo4ide::events::EventBus events;
    fo4ide::rpc::Dispatcher rpc;
    fo4ide::http::HttpServer server(rpc, events);
    auto result = server.start({.host = "127.0.0.1", .port = 0, .webRoot = {}, .token = {}});
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().type == "HttpTokenMissing");
}

TEST_CASE("HTTP port argument accepts only whole port numbers") {
    CHECK(fo4ide::http::parsePort("8080") == 8080);
    CHECK(fo4ide::http::parsePort("0") == 0);
    CHECK(fo4ide::http::parsePort("65535") == 65535);
    CHECK_FALSE(fo4ide::http::parsePort("65536").has_value());
    CHECK_FALSE(fo4ide::http::parsePort("-1").has_value());
    CHECK_FALSE(fo4ide::http::parsePort("abc").has_value());
    CHECK_FALSE(fo4ide::http::parsePort("80x").has_value());
    CHECK_FALSE(fo4ide::http::parsePort("").has_value());
}

namespace {

class CellStubTarget final : public fo4ide::rpc::Target {
public:
    fo4ide::Result<nlohmann::json> invoke(std::string_view method,
                                          const nlohmann::json& args) override {
        if (args.is_array() && !args.empty() && args.at(0) == "fail") {
            return std::unexpected(fo4ide::Error{"ExpectedFailure", "boom"});
        }
        return nlohmann::json{{"method", method}};
    }
};

httplib::Headers rpcHeaders(bool fromMcp) {
    httplib::Headers headers{{"X-FO4IDE-Token", kToken}};
    if (fromMcp) headers.emplace("X-FO4IDE-Client", "mcp");
    return headers;
}

nlohmann::json rpcCall(const std::string& method, const nlohmann::json& args, const std::string& target = "cell") {
    return nlohmann::json{{"target", target}, {"method", method}, {"args", args}};
}

}

TEST_CASE("HTTP RPC publishes PluginChanged for an MCP plugin mutation") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("cell", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const auto body = rpcCall("PlaceReference", nlohmann::json::array({"Patch.esp", "0ABC"})).dump();
    auto response = client.Post("/rpc", rpcHeaders(true), body, "application/json");
    REQUIRE(response);
    REQUIRE(response->status == 200);

    const auto event = subscription.waitPop(2s);
    REQUIRE(event.has_value());
    CHECK(event->type == "PluginChanged");
    CHECK(event->payload.at("Type") == "PluginChanged");
    CHECK(event->payload.at("Plugin") == "Patch.esp");
    CHECK(event->payload.at("Target") == "cell");
    CHECK(event->payload.at("Method") == "PlaceReference");
}

TEST_CASE("HTTP RPC does not publish PluginChanged for non-MCP or read-only calls") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("cell", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const auto mutation = rpcCall("PlaceReference", nlohmann::json::array({"Patch.esp"})).dump();
    const auto read = rpcCall("GetCell", nlohmann::json::array({"Patch.esp"})).dump();

    auto plain = client.Post("/rpc", rpcHeaders(false), mutation, "application/json");
    REQUIRE(plain);
    CHECK(plain->status == 200);
    CHECK_FALSE(subscription.waitPop(200ms).has_value());

    auto readOnly = client.Post("/rpc", rpcHeaders(true), read, "application/json");
    REQUIRE(readOnly);
    CHECK(readOnly->status == 200);
    CHECK_FALSE(subscription.waitPop(200ms).has_value());
}

TEST_CASE("HTTP RPC does not publish PluginChanged for a failed MCP mutation") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("cell", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const auto body = rpcCall("SetCellProperties", nlohmann::json::array({"fail"})).dump();
    auto response = client.Post("/rpc", rpcHeaders(true), body, "application/json");
    REQUIRE(response);
    CHECK(response->status == 200);
    CHECK(nlohmann::json::parse(response->body).at("ok") == false);
    CHECK_FALSE(subscription.waitPop(200ms).has_value());
}

// Constraint, detects place_asset, build_room and align_references (targets assets and layout) never refreshing the open cell.
TEST_CASE("HTTP RPC publishes PluginChanged for each listed mutation and not for read-only names") {
    ServerFixture fixture;
    for (const auto* target : {"cell", "assets", "layout", "records", "masters", "backend", "strings", "plugin"}) {
        REQUIRE(fixture.rpc.registerTarget(target, std::make_shared<CellStubTarget>()).has_value());
    }
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const std::vector<std::pair<std::string, std::string>> mutations{
        {"cell", "CleanPlugin"}, {"cell", "CleanUnused"},
        {"cell", "CleanUnusedMasters"}, {"cell", "InsertFormLinkListElement"}, {"cell", "RepairHedrCount"},
        {"cell", "ResolveConflict"}, {"cell", "EditPlacedReferences"}, {"cell", "ApplyPlacedBatch"}, {"cell", "CreateCollection"}, {"cell", "CreateAuthoredReference"}, {"cell", "ApplyMultibound"},
        {"cell", "ApplyWorkshopSetup"},
        {"assets", "PlaceAsset"}, {"layout", "BuildRoom"}, {"layout", "AlignReferences"},
        {"records", "SetRecordFlags"}, {"records", "SetRecordFlagBits"}, {"masters", "SetMaster"},
        {"masters", "Reorder"}, {"backend", "ChangeElementMember"}, {"backend", "ResetElement"},
        {"backend", "PatchRulesApply"}, {"backend", "FlagEslBatch"}, {"cell", "GenerateNavmesh"},
        {"cell", "FinalizeNavmesh"}, {"cell", "FindNavmeshCover"}, {"cell", "DropNavmeshToGround"},
        {"cell", "SinkNavmesh"}, {"strings", "LocalizePlugin"}, {"strings", "DelocalizePlugin"},
        {"strings", "ImportStrings"}, {"plugin", "SetNextObjectId"}};
    for (const auto& [target, method] : mutations) {
        auto response = client.Post("/rpc", rpcHeaders(true),
                                    rpcCall(method, nlohmann::json::array({"Patch.esp"}), target).dump(),
                                    "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
        const auto event = subscription.waitPop(2s);
        REQUIRE(event.has_value());
        CHECK(event->payload.at("Method") == method);
        CHECK(event->payload.at("Target") == target);
    }

    const std::vector<std::pair<std::string, std::string>> readOnly{
        {"cell", "ResolveFormKeyLabels"}, {"cell", "ResolveWorldspace"}, {"cell", "ResolveWorldspaceId"},
        {"cell", "PlanCellCleanup"}, {"cell", "ReleaseMemory"}, {"cell", "FindPlacedBatchTargets"}, {"cell", "PlanCollection"}, {"cell", "ValidateWorkshopSetup"},
        {"assets", "BrowseCategories"}, {"assets", "BrowseFolder"}, {"assets", "SearchAssets"},
        {"assets", "GetAssetDetails"}, {"layout", "GetModelBounds"}, {"layout", "DescribeKit"},
        {"layout", "SnapTransform"}, {"layout", "CheckOverlaps"}, {"records", "GetRecordFlags"}, {"masters", "List"},
        {"plugin", "GetModGroups"}, {"plugin", "SetModGroups"}, {"plugin", "UpdateModGroupCrcs"},
        {"plugin", "ExportInnr"}, {"backend", "PatchRulesPreview"}, {"strings", "TranslationCollect"}};
    for (const auto& [target, method] : readOnly) {
        auto response = client.Post("/rpc", rpcHeaders(true),
                                    rpcCall(method, nlohmann::json::array({"Patch.esp"}), target).dump(),
                                    "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
        CHECK_FALSE(subscription.waitPop(200ms).has_value());
    }
}

// Constraint, detects a blueprint dry run announcing a plugin change, or a real placement announcing none or the wrong plugin.
TEST_CASE("HTTP RPC publishes PluginChanged for a blueprint import only when it places") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("cell", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    for (const auto& args : {nlohmann::json::array({"Bp.json", "Patch.esp"}),
                             nlohmann::json::array({"Bp.json", "Patch.esp", "", true})}) {
        auto response = client.Post("/rpc", rpcHeaders(true),
                                    rpcCall("ImportSettlementBlueprint", args, "cell").dump(), "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
        CHECK_FALSE(subscription.waitPop(200ms).has_value());
    }
    auto placed = client.Post("/rpc", rpcHeaders(true),
                              rpcCall("ImportSettlementBlueprint",
                                      nlohmann::json::array({"Bp.json", "Patch.esp", "", false}), "cell").dump(),
                              "application/json");
    REQUIRE(placed);
    CHECK(placed->status == 200);
    const auto event = subscription.waitPop(2s);
    REQUIRE(event.has_value());
    CHECK(event->payload.at("Method") == "ImportSettlementBlueprint");
    CHECK(event->payload.at("Plugin") == "Patch.esp");
}

// Constraint, detects a form-key-first method (set_placed_reference_transform and siblings) publishing the form key as Plugin, which the open cell drops.
TEST_CASE("HTTP RPC publishes the patch plugin, not the form key, for form-key-first mutations") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("cell", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const std::vector<std::pair<std::string, nlohmann::json>> calls{
        {"SetPlacedReferenceTransform", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", 1, 2, 3, 0, 0, 0})},
        {"EditPlacedReference", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", nlohmann::json::object()})},
        {"DuplicatePlacedReference", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp"})},
        {"DeletePlacedReference", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp"})},
        {"SetPlacedReferencesPersistent", nlohmann::json::array({nlohmann::json::array({"000ABC:Base.esm"}), "Patch.esp", true})},
        {"SetCellProperties", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", nlohmann::json::object()})},
        {"ApplyCellCleanup", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", "all"})},
        {"PlaceReference", nlohmann::json::array({"Patch.esp", "000ABC:Base.esm"})},
        {"UndoCellEdit", nlohmann::json::array({"Patch.esp"})},
        {"CopyAsOverride", nlohmann::json::array({"Base.esm", "000ABC:Base.esm", "Patch.esp", true, false})},
        {"CopyAsDisabledOverride", nlohmann::json::array({"Base.esm", "000ABC:Base.esm", "Patch.esp", true})},
        {"CopyAsWrapper", nlohmann::json::array({"Base.esm", "000ABC:Base.esm", "Patch.esp", "Wrap"})},
        {"CopyAsOverrideMany", nlohmann::json::array({"[]", "Patch.esp", true})},
        {"RevertOverrides", nlohmann::json::array({"Bad.esp", "Patch.esp", "", "", true})},
        {"MoveCellToGrid", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", 1, 2})},
        {"SetCellLand", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", "[]"})},
        {"SetWorldProperties", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp", nlohmann::json::object()})},
        {"DisableCellPrevis", nlohmann::json::array({"000ABC:Base.esm", "Patch.esp"})}};
    for (const auto& [method, args] : calls) {
        auto response = client.Post("/rpc", rpcHeaders(true), rpcCall(method, args).dump(), "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
        const auto event = subscription.waitPop(2s);
        REQUIRE(event.has_value());
        CHECK(event->payload.at("Method") == method);
        CHECK(event->payload.at("Plugin") == "Patch.esp");
    }
}

// Constraint, detects --mcp --attach wiring that loses the MCP client marker, so an MCP edit never reaches the open GUI as PluginChanged.
TEST_CASE("Attached MCP client publishes exactly one PluginChanged per mutation and none for a read") {
    ServerFixture fixture;
    for (const auto* target : {"app", "cell", "assets"}) {
        REQUIRE(fixture.rpc.registerTarget(target, std::make_shared<CellStubTarget>()).has_value());
    }
    auto subscription = fixture.events.subscribe();

    fo4ide::rpc::Dispatcher remote;
    const auto outcome = attachMcpToGui({}, AttachOptions{true, fixture.port, kToken}, remote);
    REQUIRE(outcome.attached);
    CHECK_FALSE(subscription.waitPop(200ms).has_value());

    fo4ide::mcp::Registry registry;
    REQUIRE(registry.registerTool(std::make_shared<fo4ide::mcp::RpcTool>(
        fo4ide::mcp::ToolDefinition{"place_asset", ""}, remote, "assets", "PlaceAsset",
        std::vector<std::string>{"patch_plugin", "cell_id", "asset"})).has_value());
    REQUIRE(registry.registerTool(std::make_shared<fo4ide::mcp::RpcTool>(
        fo4ide::mcp::ToolDefinition{"delete_placed_reference", ""}, remote, "cell", "DeletePlacedReference",
        std::vector<std::string>{"form_key", "patch_plugin"})).has_value());
    REQUIRE(registry.registerTool(std::make_shared<fo4ide::mcp::RpcTool>(
        fo4ide::mcp::ToolDefinition{"search_assets", ""}, remote, "assets", "SearchAssets",
        std::vector<std::string>{"text"})).has_value());

    const auto placed = registry.call("place_asset", {{"patch_plugin", "Patch.esp"}, {"cell_id", "000ABC:Base.esm"},
                                                      {"asset", "000DEF:Base.esm"}});
    REQUIRE_FALSE(placed.isError);
    const auto event = subscription.waitPop(2s);
    REQUIRE(event.has_value());
    CHECK(event->type == "PluginChanged");
    CHECK(event->payload.at("Plugin") == "Patch.esp");
    CHECK(event->payload.at("Method") == "PlaceAsset");
    CHECK(event->payload.at("Target") == "assets");
    CHECK_FALSE(subscription.waitPop(200ms).has_value());

    const auto deleted = registry.call("delete_placed_reference", {{"form_key", "000ABC:Base.esm"},
                                                                   {"patch_plugin", "Patch.esp"}});
    REQUIRE_FALSE(deleted.isError);
    const auto deleteEvent = subscription.waitPop(2s);
    REQUIRE(deleteEvent.has_value());
    CHECK(deleteEvent->payload.at("Plugin") == "Patch.esp");
    CHECK(deleteEvent->payload.at("Method") == "DeletePlacedReference");
    CHECK_FALSE(subscription.waitPop(200ms).has_value());

    const auto read = registry.call("search_assets", nlohmann::json::object({{"text", "wall"}}));
    REQUIRE_FALSE(read.isError);
    CHECK_FALSE(subscription.waitPop(200ms).has_value());
}

// Constraint, detects an MCP preview (dry_run, or apply left false) announcing PluginChanged, which drops the open plugin's undo history.
TEST_CASE("HTTP RPC publishes PluginChanged for a preview-capable MCP mutation only when it applies") {
    ServerFixture fixture;
    for (const auto* target : {"cell", "backend", "strings", "plugin", "masters", "records"}) {
        REQUIRE(fixture.rpc.registerTarget(target, std::make_shared<CellStubTarget>()).has_value());
    }
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const auto post = [&](const std::string& target, const std::string& method, const nlohmann::json& args) {
        auto response = client.Post("/rpc", rpcHeaders(true), rpcCall(method, args, target).dump(), "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
    };
    struct Case {
        std::string target;
        std::string method;
        std::vector<nlohmann::json> previews;
        nlohmann::json applied;
    };
    const nlohmann::json null;
    const std::vector<Case> cases{
        {"backend", "BatchPatchRecords",
         {nlohmann::json::array({"Patch.esp", "Src.esp", "COBJ"}),
          nlohmann::json::array({"Patch.esp", "Src.esp", "COBJ", "[]", null, null, true})},
         nlohmann::json::array({"Patch.esp", "Src.esp", "COBJ", "[]", null, null, false})},
        {"cell", "PlaceAsset",
         {nlohmann::json::array({"Patch.esp", "0ABC", "Asset", null, null, null, null, null, null, null, null, null, true})},
         nlohmann::json::array({"Patch.esp", "0ABC", "Asset"})},
        {"strings", "TranslationApply",
         {nlohmann::json::array({"Patch.esp", "[]", null, null, null, true})},
         nlohmann::json::array({"Patch.esp", "[]"})},
        {"backend", "CleanUnusedMasters", {nlohmann::json::array({"Patch.esp", false})}, nlohmann::json::array({"Patch.esp"})},
        {"backend", "StampCellPrevis",
         {nlohmann::json::array({"Patch.esp", "000ABC:Base.esm", null, 1, 2, null, false})},
         nlohmann::json::array({"Patch.esp", "000ABC:Base.esm", null, 1, 2})},
        {"backend", "MergePlugins", {nlohmann::json::array({"A.esp", "Patch.esp"})}, nlohmann::json::array({"A.esp", "Patch.esp", true})},
        {"records", "SetVwdFromMeshes", {nlohmann::json::array({"Patch.esp"})}, nlohmann::json::array({"Patch.esp", true})},
        {"cell", "ChangeReferencingRecords", {nlohmann::json::array({"A:Base.esm", "B:Base.esm", "Patch.esp"})},
         nlohmann::json::array({"A:Base.esm", "B:Base.esm", "Patch.esp", true})},
        {"backend", "RevertOverrides", {nlohmann::json::array({"Bad.esp", "Patch.esp"})},
         nlohmann::json::array({"Bad.esp", "Patch.esp", "", "", true})},
        {"plugin", "MergeInnr",
         {nlohmann::json::array({"A.esp,B.esp", "Patch.esp"}), nlohmann::json::array({"A.esp,B.esp", "Patch.esp", false})},
         nlohmann::json::array({"A.esp,B.esp", "Patch.esp", true})},
        {"plugin", "BatchChangeReferencingRecords", {nlohmann::json::array({"a,b", "Patch.esp"})}, nlohmann::json::array({"a,b", "Patch.esp", true})},
        {"plugin", "CreateDeltaPatch", {nlohmann::json::array({"Old.esp", "New.esp", "Patch.esp"})},
         nlohmann::json::array({"Old.esp", "New.esp", "Patch.esp", true})},
        {"cell", "ImportWorldHeightmap", {nlohmann::json::array({"Wrld", "Patch.esp", "h.png"})},
         nlohmann::json::array({"Wrld", "Patch.esp", "h.png", null, true})}};
    for (const auto& item : cases) {
        INFO(item.method);
        for (const auto& args : item.previews) {
            post(item.target, item.method, args);
            CHECK_FALSE(subscription.waitPop(200ms).has_value());
        }
        post(item.target, item.method, item.applied);
        const auto event = subscription.waitPop(2s);
        REQUIRE(event.has_value());
        CHECK(event->payload.at("Method") == item.method);
        CHECK(event->payload.at("Plugin") == "Patch.esp");
    }
}

// Constraint, detects a mutation that edits several plugins naming one of them (or an element path) as Plugin, so the others keep stale undo entries.
TEST_CASE("HTTP RPC names no Plugin for MCP mutations that edit several plugins") {
    ServerFixture fixture;
    REQUIRE(fixture.rpc.registerTarget("backend", std::make_shared<CellStubTarget>()).has_value());
    auto subscription = fixture.events.subscribe();
    httplib::Client client("127.0.0.1", fixture.port);
    const std::vector<std::pair<std::string, nlohmann::json>> calls{
        {"CopyElementToSelected", nlohmann::json::array({"Src.esp", "000ABC:Base.esm", "EDID", "[]"})},
        {"RemoveElementFromSelected", nlohmann::json::array({"EDID", "[]"})},
        {"FlagEslBatch", nlohmann::json::array({"A.esp,B.esp"})},
        {"CleanPluginsBatch", nlohmann::json::array({"A.esp,B.esp", true, true, true})}};
    for (const auto& [method, args] : calls) {
        auto response = client.Post("/rpc", rpcHeaders(true), rpcCall(method, args, "backend").dump(), "application/json");
        REQUIRE(response);
        CHECK(response->status == 200);
        const auto event = subscription.waitPop(2s);
        REQUIRE(event.has_value());
        CHECK(event->payload.at("Method") == method);
        CHECK_FALSE(event->payload.contains("Plugin"));
    }
}
