#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/texture/dds.hpp>
#include <fo4ide/app/AssetPipelineTarget.hpp>
#include <fo4ide/archive/ArchiveService.hpp>
#include <fo4ide/archive/RadicleArchiveBackend.hpp>
#include <fo4ide/assets/TextureResolver.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/settings/Settings.hpp>
#include <fo4ide/tools/ToolLocator.hpp>

#include "../helpers/ServiceTargetFakes.hpp"

using namespace fo4ide::app::test;

namespace {

void put(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void putText(const std::filesystem::path& path, std::string_view text) {
    put(path, std::vector<std::uint8_t>(text.begin(), text.end()));
}

std::vector<std::uint8_t> ddsFile(int width, int height, std::size_t payload, int pitch = 0) {
    const auto format = fo4::texture::lookup_format(28);
    fo4::texture::DdsInfo info{width, height, 1, false, 1, 1, 148, *format};
    auto bytes = fo4::texture::build_dds_header(info);
    if (pitch > 0) {
        bytes[8] = 0x0F;
        bytes[9] = 0x10;
        bytes[10] = 0x08;
        bytes[11] = 0x00;
        bytes[20] = static_cast<std::uint8_t>(pitch);
        bytes[21] = 0;
    }
    bytes.insert(bytes.end(), payload, 7);
    return bytes;
}

class RefsBackend final : public fo4ide::plugin::IPluginBackend {
public:
    fo4ide::plugin::Capabilities capabilities() const noexcept override { return {}; }

    fo4ide::Result<nlohmann::json> invoke(std::string_view operation, const nlohmann::json&) override {
        if (operation != "backend.CollectAssetReferences") {
            return std::unexpected(fo4ide::Error{"UnexpectedOperation", std::string(operation)});
        }
        return reply;
    }

    nlohmann::json reply;
};

fo4ide::settings::Settings modSettings(const std::filesystem::path& root) {
    fo4ide::settings::Settings settings;
    settings.mo2InstancePath = root;
    return settings;
}

nlohmann::json ref(std::string path) {
    return {{"path", std::move(path)}, {"records", nlohmann::json::array({"000801:Mod.esp", "000802:Mod.esp"})}};
}

struct Fixture {
    std::filesystem::path root = tempRoot();
    Cleanup cleanup{root};
    std::filesystem::path mod = root / "Mod";
    std::filesystem::path other = root / "Other";
    fo4ide::settings::Settings settings = modSettings(root);
    fo4ide::settings::SharedSettings shared{settings};
    FakeRunner runner;
    fo4ide::tools::Locator locator{shared, root / "fo4ide"};
    fo4ide::archive::RadicleArchiveBackend backend;
    fo4ide::archive::ArchiveService archives{runner, locator, backend};
    fo4ide::assets::TextureResolver textures{root / "cache"};
    RefsBackend plugins;
    fo4ide::app::AssetPipelineTarget target{archives, textures, plugins};

    Fixture() {
        putText(mod / "sound" / "fx" / "boom.xwm", "boom");
        put(mod / "textures" / "tex" / "ok.dds", ddsFile(4, 4, 64));
        put(mod / "textures" / "tex" / "padded.dds", ddsFile(4, 4, 96, 24));
        putText(other / "sound" / "fx" / "theirs.xwm", "theirs");
        textures.setSessionRoots({other});
        plugins.reply = {{"plugin", "Mod.esp"},
                         {"pluginDirectory", mod.string()},
                         {"nativeRecords", 3},
                         {"assets", nlohmann::json::array({ref("sound/fx/boom.xwm"), ref("textures/tex/ok.dds"),
                                                            ref("sound/fx/theirs.xwm"), ref("sound/fx/gone.xwm"),
                                                            ref("..\\evil.nif")})}};
    }
};

}

// Invariant: this test must fail on a dry run writing anything, or the counts and rows not matching what an apply would pack.
TEST_CASE("AssetPipelineTarget CollectPlugin dry run classifies and writes nothing") {
    Fixture fx;
    const auto out = fx.root / "out";
    const auto reply = fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp", out.string()}));
    REQUIRE(reply.has_value());
    CHECK(reply->at("referenced") == 5);
    CHECK(reply->at("packable") == 2);
    CHECK(reply->at("missing") == 1);
    CHECK(reply->at("unusable") == 1);
    CHECK(reply->at("outsidePluginFolder") == 1);
    CHECK(reply->at("applied") == false);
    CHECK(reply->at("mainArchive").at("name") == "Mod - Main.ba2");
    CHECK(reply->at("mainArchive").at("entries") == 1);
    CHECK(reply->at("textureArchive").at("entries") == 1);
    const auto& missing = reply->at("missingAssets");
    REQUIRE(missing.size() == 1);
    CHECK(missing[0].at("path") == "sound/fx/gone.xwm");
    CHECK(missing[0].at("recordCount") == 2);
    CHECK(reply->at("outsideAssets")[0].at("path") == "sound/fx/theirs.xwm");
    CHECK(reply->at("scripts") == 0);
    CHECK(reply->at("voiceFiles") == 0);
    CHECK_FALSE(reply->contains("note"));
    CHECK_FALSE(std::filesystem::exists(out));
}

// Invariant: this test must fail on the voice folder being skipped, which would leave dialogue out of the archive.
TEST_CASE("AssetPipelineTarget CollectPlugin packs the plugin's voice folder and warns only without data roots") {
    Fixture fx;
    putText(fx.mod / "sound" / "voice" / "mod.esp" / "npcmale" / "line.fuz", "fuz");
    const auto reply = fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp"}));
    REQUIRE(reply.has_value());
    CHECK(reply->at("voiceFiles") == 1);
    CHECK(reply->at("packable") == 3);
    CHECK(reply->at("mainArchive").at("entries") == 2);
    CHECK_FALSE(reply->contains("note"));

    fx.textures.setSessionRoots({});
    const auto bare = fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp"}));
    REQUIRE(bare.has_value());
    CHECK(bare->contains("note"));
}

// Invariant: this test must fail on a loose texture a BA2 cannot hold being packed, which would abort the whole archive write.
TEST_CASE("AssetPipelineTarget CollectPlugin flags an unpackable texture and apply packs only the plugin's own files") {
    Fixture fx;
    fx.plugins.reply["assets"].push_back(ref("textures/tex/padded.dds"));
    const auto out = fx.root / "out";
    const auto reply = fx.target.invoke(
        "CollectPlugin", nlohmann::json::array({"Mod.esp", out.string(), nullptr, true}));
    REQUIRE(reply.has_value());
    CHECK(reply->at("applied") == true);
    CHECK(reply->at("exported") == true);
    CHECK(reply->at("packable") == 2);
    CHECK(reply->at("unpackable") == 1);
    CHECK(reply->at("unpackableAssets")[0].at("path") == "textures/tex/padded.dds");
    CHECK(reply->at("export").at("mainArchiveCount") == 1);
    CHECK(reply->at("export").at("textureArchiveCount") == 1);
    CHECK(std::filesystem::is_regular_file(out / "Mod - Main.ba2"));
    CHECK(std::filesystem::is_regular_file(out / "Mod - Textures.ba2"));

    const auto again = fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp", out.string(), nullptr, true}));
    REQUIRE_FALSE(again.has_value());
    CHECK(again.error().type == "ModOutputExists");
}

// Invariant: this test must fail on another mod's loose file being packed without include_other_roots.
TEST_CASE("AssetPipelineTarget CollectPlugin packs other mods' files only on request and refuses bad input") {
    Fixture fx;
    const auto out = fx.root / "out";
    const auto reply = fx.target.invoke(
        "CollectPlugin", nlohmann::json::array({"Mod.esp", out.string(), "Custom", true, true}));
    REQUIRE(reply.has_value());
    CHECK(reply->at("packable") == 3);
    CHECK(std::filesystem::is_regular_file(out / "Custom - Main.ba2"));

    CHECK(fx.target.invoke("CollectPlugin", nlohmann::json::array({""})).error().type == "PluginMissing");
    CHECK(fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp", "", nullptr, true})).error().type ==
          "OutputMissing");
    fx.plugins.reply["pluginDirectory"] = "";
    CHECK(fx.target.invoke("CollectPlugin", nlohmann::json::array({"Mod.esp"})).error().type == "PluginFolderUnknown");
}

// Invariant: this test must fail on in-place optimisation, a dry run writing files, or a changed file not reaching the output folder.
TEST_CASE("AssetPipelineTarget OptimizeFolder is a dry run by default and writes only to the output folder") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    FakeRunner runner;
    fo4ide::settings::SharedSettings shared{modSettings(root)};
    fo4ide::tools::Locator locator{shared, root / "fo4ide"};
    fo4ide::archive::RadicleArchiveBackend backend;
    fo4ide::archive::ArchiveService archives{runner, locator, backend};
    fo4ide::assets::TextureResolver textures{root / "cache"};
    fo4ide::plugin::NullPluginBackend plugins;
    fo4ide::app::AssetPipelineTarget target{archives, textures, plugins};
    put(root / "in" / "textures" / "flat.dds", ddsFile(4, 4, 64));
    const auto out = root / "out";

    const auto dry = target.invoke("OptimizeFolder", nlohmann::json::array({(root / "in").string(), out.string()}));
    REQUIRE(dry.has_value());
    CHECK(dry->at("ddsFiles") == 1);
    CHECK(dry->at("generatedMips") == 1);
    CHECK(dry->at("written") == 0);
    CHECK_FALSE(std::filesystem::exists(out));

    const auto applied = target.invoke(
        "OptimizeFolder", nlohmann::json::array({(root / "in").string(), out.string(), true, true, true}));
    REQUIRE(applied.has_value());
    CHECK(applied->at("written") == 1);
    CHECK(std::filesystem::is_regular_file(out / "textures" / "flat.dds"));

    const auto compressed = target.invoke(
        "OptimizeFolder", nlohmann::json::array({(root / "in").string(), (root / "packed").string(), false, true,
                                                 false, 200, true}));
    REQUIRE(compressed.has_value());
    CHECK(compressed->at("converted") == 1);
    CHECK(compressed->at("items")[0].at("action") == "converted");

    CHECK(target.invoke("OptimizeFolder", nlohmann::json::array({(root / "in").string(), (root / "in").string()}))
              .error().type == "OptimizeInvalid");
    CHECK(target.invoke("OptimizeFolder", nlohmann::json::array({(root / "in").string(), ""})).error().type ==
          "OutputMissing");
}
