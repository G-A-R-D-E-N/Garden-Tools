#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>

namespace {

class ElementRoutingBackend final : public fo4ide::plugin::IPluginBackend {
public:
    std::string routed;

    fo4ide::plugin::Capabilities capabilities() const noexcept override {
        return {.available = true};
    }

    fo4ide::Result<nlohmann::json> invoke(
        std::string_view operation,
        const nlohmann::json&) override {
        routed = std::string(operation);
        return nlohmann::json("fallback");
    }

    fo4ide::Result<nlohmann::json> describeElement(const nlohmann::json&) const override {
        const_cast<ElementRoutingBackend*>(this)->routed = "DescribeElement";
        return nlohmann::json(R"({"count":2})");
    }

    fo4ide::Result<nlohmann::json> addElement(const nlohmann::json&) override {
        routed = "AddElement";
        return nlohmann::json("added");
    }

    fo4ide::Result<nlohmann::json> removeElement(const nlohmann::json&) override {
        routed = "RemoveElement";
        return nlohmann::json("removed");
    }

    fo4ide::Result<nlohmann::json> moveElement(const nlohmann::json&) override {
        routed = "MoveElement";
        return nlohmann::json("moved");
    }

    fo4ide::Result<nlohmann::json> clearElement(const nlohmann::json&) override {
        routed = "ClearElement";
        return nlohmann::json("cleared");
    }

    fo4ide::Result<nlohmann::json> resetElement(const nlohmann::json&) override {
        routed = "ResetElement";
        return nlohmann::json("reset");
    }

    fo4ide::Result<nlohmann::json> changeElementMember(const nlohmann::json&) override {
        routed = "ChangeElementMember";
        return nlohmann::json("changed");
    }

    fo4ide::Result<nlohmann::json> cleanUnusedMasters(const nlohmann::json& args) override {
        routed = "CleanUnusedMasters:" + args.dump();
        return nlohmann::json("cleaned");
    }

    fo4ide::Result<nlohmann::json> editNavmesh(const nlohmann::json& args) override {
        routed = "EditNavmesh:" + args.dump();
        return nlohmann::json("edited");
    }

    fo4ide::Result<nlohmann::json> checkNavmesh(const nlohmann::json& args) const override {
        const_cast<ElementRoutingBackend*>(this)->routed = "CheckNavmesh:" + args.dump();
        return nlohmann::json("checked");
    }
};

}  // namespace

TEST_CASE("PluginBackendTarget routes legacy ElementService calls to native element seams") {
    ElementRoutingBackend backend;
    fo4ide::app::PluginBackendTarget target(backend, "backend");

    REQUIRE(target.invoke("DescribeElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "DescribeElement");
    REQUIRE(target.invoke("AddElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "AddElement");
    REQUIRE(target.invoke("RemoveElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "RemoveElement");
    REQUIRE(target.invoke("MoveElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "MoveElement");
    REQUIRE(target.invoke("ClearElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "ClearElement");
    REQUIRE(target.invoke("ResetElement", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "ResetElement");
    REQUIRE(target.invoke("ChangeElementMember", nlohmann::json::array()).has_value());
    CHECK(backend.routed == "ChangeElementMember");
}

TEST_CASE("PluginBackendTarget routes the masters panel Clean Masters call") {
    ElementRoutingBackend backend;
    fo4ide::app::PluginBackendTarget target(backend, "masters");

    REQUIRE(target.invoke("CleanUnused", nlohmann::json::array({"Mod.esp", false})).has_value());
    CHECK(backend.routed == R"(CleanUnusedMasters:["Mod.esp",false])");
    REQUIRE(target.invoke("List", nlohmann::json::array({"Mod.esp"})).has_value());
    CHECK(backend.routed == "masters.List");
}

TEST_CASE("PluginBackendTarget routes the navmesh edit methods with their operation first") {
    ElementRoutingBackend backend;
    fo4ide::app::PluginBackendTarget target(backend, "cell");
    const auto args = nlohmann::json::array({"Patch.esp", "000800:Base.esm", "000801:Patch.esp"});
    const std::vector<std::pair<std::string, std::string>> edits{
        {"SetNavmeshGeometry", "setGeometry"}, {"GenerateNavmesh", "generate"}, {"FinalizeNavmesh", "finalize"},
        {"FindNavmeshCover", "findCover"}, {"SetNavmeshCover", "setCover"}, {"DropNavmeshToGround", "dropToGround"},
        {"SinkNavmesh", "sink"}, {"DeleteNavmesh", "delete"}, {"CreateNavmesh", "create"}};
    for (const auto& [method, op] : edits) {
        const auto result = target.invoke(method, args);
        REQUIRE(result.has_value());
        CHECK(*result == "edited");
        auto expected = nlohmann::json::array({op});
        for (const auto& item : args) expected.push_back(item);
        CHECK(backend.routed == "EditNavmesh:" + expected.dump());
    }
    const auto check = target.invoke("CheckNavmesh", nlohmann::json::array({"000801:Patch.esp"}));
    REQUIRE(check.has_value());
    CHECK(*check == "checked");
    CHECK(backend.routed == R"(CheckNavmesh:["000801:Patch.esp"])");
}
