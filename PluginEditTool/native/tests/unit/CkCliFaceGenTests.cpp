#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <nlohmann/json.hpp>

#include <fo4/nif/nif_import.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/TempRoot.hpp"
#include "../../apps/fo4ide/CkCli.hpp"
#include "../../apps/fo4ide/CliModes.hpp"
#include "env_node_fixture.hpp"

namespace ck_cli_facegen_tests {

namespace {

using fo4ide::app::CkArgs;
using fo4ide::app::CkMode;
namespace en = fo4::test::envnode;

void writeText(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream << text;
    REQUIRE(stream.good());
}

std::pair<bool, int> runCli(std::vector<std::string> words) {
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>("FO4RecordEditor"));
    for (auto& word : words) argv.push_back(word.data());
    int exitCode = -1;
    const bool handled = fo4ide::app::runCliModeIfRequested(static_cast<int>(argv.size()), argv.data(),
                                                            fo4ide::settings::Settings{}, exitCode);
    return {handled, exitCode};
}

}

TEST_CASE("The --export-facegen switch runs the export instead of refusing it", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_facegen_switch"};
    const auto data = root.path() / "Data";
    en::capi_lod::write_bytes(data / "Faces.esp", en::make_plugin({}, {
        en::top("NPC_", {en::rec("NPC_", 0x801u, {{.signature = "EDID", .data = en::zstring("NoFace")},
                                                  {.signature = "ACBS", .data = std::vector<std::byte>(20)}})})}));
    writeText(root.path() / "plugins.txt", "");
    const auto dataArg = data.string();
    const auto pluginsArg = (root.path() / "plugins.txt").string();

    CHECK(runCli({"--export-facegen", "Faces.esp", "--data", dataArg, "--plugins", pluginsArg, "--dry-run", "--json"}) ==
          std::pair{true, 0});
    CHECK(runCli({"--export-facegen", "Faces.esp", "--data", dataArg, "--plugins", pluginsArg, "--json"}) == std::pair{true, 1});
    CHECK_FALSE(std::filesystem::exists(data / "Meshes"));
    CHECK(runCli({"--export-facegen", "Missing.esp", "--data", dataArg, "--plugins", pluginsArg}) == std::pair{true, 2});
    CHECK(runCli({"--export-facegen", "--data", dataArg}) == std::pair{true, 2});
}

TEST_CASE("Export FaceGen reports each NPC, exits 1 when one cannot export and 2 with none or an outside output", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_facegen"};
    const auto data = root.path() / "Data";
    en::capi_lod::write_bytes(data / "Npcs.esp", en::make_plugin({}, {
        en::top("MISC", {en::rec("MISC", 0x800u, {{.signature = "EDID", .data = en::zstring("NotAnNpc")}})}),
        en::top("NPC_", {en::rec("NPC_", 0x801u, {{.signature = "EDID", .data = en::zstring("BareNpc")}})})}));
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setDataDirectory(data);
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json::array({nlohmann::json{
        {"name", "Npcs.esp"}, {"path", (data / "Npcs.esp").string()}, {"source", "test"}, {"resolved", true}}})}}).has_value());

    CkArgs args;
    args.mode = CkMode::ExportFacegen;
    args.subject = "Npcs.esp";
    args.dryRun = true;
    const auto status = fo4ide::app::runExportFacegen(backend, args);
    INFO("error: " << status.error << " text: " << status.text);
    CHECK(status.exitCode == 1);
    REQUIRE(status.data["npcs"].size() == 1);
    CHECK(status.data["npcs"][0]["editorId"] == "BareNpc");
    CHECK(status.data["npcs"][0]["state"] == "error");
    CHECK(status.data["mode"] == "export-facegen");
    CHECK(status.text.find("BareNpc: error") != std::string::npos);

    args.dryRun = false;
    const auto exported = fo4ide::app::runExportFacegen(backend, args);
    CHECK(exported.exitCode == 1);
    CHECK(exported.data["filesWritten"] == 0);
    CHECK_FALSE(std::filesystem::exists(data / "Meshes"));

    args.npcs = {"000800:Npcs.esp"};
    const auto notNpc = fo4ide::app::runExportFacegen(backend, args);
    CHECK(notNpc.exitCode == 1);
    CHECK(notNpc.data["npcs"][0]["error"] == "not an NPC_ record");

    args.npcs.clear();
    args.output = (root.path() / "Outside").string();
    const auto outside = fo4ide::app::runExportFacegen(backend, args);
    CHECK(outside.exitCode == 2);
    CHECK(outside.error.find("FaceGenOutputNotAllowed") != std::string::npos);

    args.output.clear();
    args.subject = "Missing.esp";
    const auto missing = fo4ide::app::runExportFacegen(backend, args);
    CHECK(missing.exitCode == 2);
}

TEST_CASE("Export FaceGen exits 0 when every NPC checks out, names each state and reports a plugin with no NPC", "[ck-cli]") {
    fo4ide_test::TempRoot root{"fo4ide_ck_cli_facegen_states"};
    const auto data = root.path() / "Data";
    const auto npc = [](std::uint32_t id, std::string_view name) {
        return en::rec("NPC_", id, {{.signature = "EDID", .data = en::zstring(name)},
                                    {.signature = "ACBS", .data = std::vector<std::byte>(20)}});
    };
    en::capi_lod::write_bytes(data / "Faces.esp", en::make_plugin({}, {
        en::top("NPC_", {npc(0x801u, "NoFace"), npc(0x802u, "OldFace"), npc(0x803u, "SameFace")})}));
    en::capi_lod::write_bytes(data / "Empty.esp", en::make_plugin({}, {
        en::top("MISC", {en::rec("MISC", 0x800u, {{.signature = "EDID", .data = en::zstring("NotAnNpc")}})})}));
    const auto faceDir = data / "Meshes" / "Actors" / "Character" / "FaceGenData" / "FaceGeom" / "Faces.esp";
    en::capi_lod::write_bytes(faceDir / "00000802.nif", std::vector<std::byte>(16, std::byte{0x5A}));
    const fo4::nif::ImportOptions options{.material = "",
                                          .tex_diffuse = {},
                                          .tex_normal = {},
                                          .box_collision = false,
                                          .hull_collision = false,
                                          .mesh_collision = false,
                                          .body_mass = 0.0f,
                                          .from_blender = false,
                                          .skeleton = {}};
    en::capi_lod::write_bytes(faceDir / "00000803.nif",
                              fo4::nif::import_obj("o tri\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", options));
    writeText(root.path() / "plugins.txt", "");

    fo4ide::app::CliArgs cli;
    cli.env.data = data.string();
    cli.env.plugins = (root.path() / "plugins.txt").string();
    CkArgs args;
    args.mode = CkMode::ExportFacegen;
    args.subject = "Faces.esp";
    args.dryRun = true;
    const auto checked = fo4ide::app::runCkMode(args, cli, fo4ide::settings::Settings{}, {});
    INFO("error: " << checked.error << " text: " << checked.text);
    CHECK(checked.exitCode == 0);
    REQUIRE(checked.data["npcs"].size() == 3);
    std::map<std::string, std::string> states;
    for (const auto& item : checked.data["npcs"]) states[item["editorId"]] = item["state"];
    CHECK(states["NoFace"] == "missing");
    CHECK(states["OldFace"] == "stale");
    CHECK(states["SameFace"] == "current");
    CHECK(checked.text.find("3 NPC(s) checked, 0 failed") != std::string::npos);

    args.output = "../escape";
    const auto escaped = fo4ide::app::runCkMode(args, cli, fo4ide::settings::Settings{}, {});
    CHECK(escaped.exitCode == 2);
    CHECK(escaped.error.find("FaceGenOutputNotAllowed") != std::string::npos);

    args.output.clear();
    args.dryRun = false;
    const auto exported = fo4ide::app::runCkMode(args, cli, fo4ide::settings::Settings{}, {});
    CHECK(exported.exitCode == 1);
    CHECK(exported.text.find("0 file(s) written to ") != std::string::npos);
    CHECK(exported.text.find("0 NPC(s) exported, 3 failed") != std::string::npos);

    args.subject = "Empty.esp";
    args.dryRun = true;
    const auto empty = fo4ide::app::runCkMode(args, cli, fo4ide::settings::Settings{}, {});
    CHECK(empty.exitCode == 2);
    CHECK(empty.error.rfind("NoNpcs:", 0) == 0);
}

}  // namespace ck_cli_facegen_tests
