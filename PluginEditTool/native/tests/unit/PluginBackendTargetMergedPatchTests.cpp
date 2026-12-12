#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>

namespace {

class MergedPatchBackend final : public fo4ide::plugin::IPluginBackend {
public:
    std::vector<std::string> loadedPlugins;
    std::vector<std::string> createAttempts;
    std::vector<std::string> discardAttempts;
    std::vector<nlohmann::json> mergeCalls;
    std::string mergeResult{"Merged patch Patch.esp: 1 record(s) merged."};

    fo4ide::plugin::Capabilities capabilities() const noexcept override {
        return {.available = true};
    }

    fo4ide::Result<nlohmann::json> invoke(std::string_view, const nlohmann::json&) override {
        return nlohmann::json("invoke");
    }

    fo4ide::Result<nlohmann::json> createPlugin(const nlohmann::json& args) override {
        const auto name = args.at(0).get<std::string>();
        createAttempts.push_back(name);
        if (std::ranges::find(loadedPlugins, name) != loadedPlugins.end()) {
            return std::unexpected(fo4ide::Error{"PluginAlreadyLoaded", "already loaded"});
        }
        loadedPlugins.push_back(name);
        return nlohmann::json("created");
    }

    fo4ide::Result<void> discardCreatedPlugin(std::string_view name) override {
        discardAttempts.emplace_back(name);
        std::erase(loadedPlugins, std::string(name));
        return {};
    }

    fo4ide::Result<nlohmann::json> createFullMergedPatch(const nlohmann::json& args) override {
        mergeCalls.push_back(args);
        return nlohmann::json(mergeResult);
    }
};

}  // namespace

TEST_CASE("CreateFullMergedPatch creates a missing patch only on apply and not for a dry run") {
    MergedPatchBackend backend;
    fo4ide::app::PluginBackendTarget target(backend, "backend");

    auto result = target.invoke("CreateFullMergedPatch", nlohmann::json::array({"A.esp,B.esp", "Patch", false}));
    REQUIRE(result.has_value());
    CHECK(backend.createAttempts.empty());
    REQUIRE(backend.mergeCalls.size() == 1);

    result = target.invoke("CreateFullMergedPatch", nlohmann::json::array({"A.esp,B.esp", "Patch", true}));
    REQUIRE(result.has_value());
    REQUIRE(backend.createAttempts.size() == 1);
    CHECK(backend.createAttempts[0] == "Patch.esp");
    REQUIRE(backend.mergeCalls.size() == 2);
    CHECK(backend.mergeCalls[1][1] == "Patch.esp");
    CHECK(backend.discardAttempts.empty());
    CHECK(backend.loadedPlugins == std::vector<std::string>{"Patch.esp"});
}

TEST_CASE("CreateFullMergedPatch with nothing to merge removes the patch it auto-created and says so") {
    MergedPatchBackend backend;
    backend.mergeResult = "No list needs merging into Patch.esp (0 record(s) merged); nothing to merge.";
    fo4ide::app::PluginBackendTarget target(backend, "backend");

    const auto result = target.invoke("CreateFullMergedPatch", nlohmann::json::array({"A.esp,B.esp", "Patch", true}));

    REQUIRE(result.has_value());
    CHECK(result->get<std::string>() == backend.mergeResult);
    CHECK(backend.discardAttempts == std::vector<std::string>{"Patch.esp"});
    CHECK(backend.loadedPlugins.empty());
}

TEST_CASE("CreateFullMergedPatch with nothing to merge keeps a patch that was already loaded") {
    MergedPatchBackend backend;
    backend.loadedPlugins.push_back("Patch.esp");
    backend.mergeResult = "No list needs merging into Patch.esp (0 record(s) merged); nothing to merge.";
    fo4ide::app::PluginBackendTarget target(backend, "backend");

    const auto result = target.invoke("CreateFullMergedPatch", nlohmann::json::array({"A.esp,B.esp", "Patch", true}));

    REQUIRE(result.has_value());
    CHECK(backend.discardAttempts.empty());
    CHECK(backend.loadedPlugins == std::vector<std::string>{"Patch.esp"});
}
