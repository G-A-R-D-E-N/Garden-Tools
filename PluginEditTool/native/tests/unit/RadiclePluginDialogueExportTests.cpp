#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("fo4ide_bulk_" + std::to_string(id));
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void writeBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

std::vector<std::byte> emptyPlugin(std::uint32_t tes4Flags = 0) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", tes4Flags, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(0x800);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    return out.bytes;
}

nlohmann::json parseResult(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE(result.has_value());
    if (result->is_string()) return nlohmann::json::parse(result->get<std::string>());
    return *result;
}

std::string errorType(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE(!result.has_value());
    return result.error().type;
}

void openPatch(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& root,
               std::uint32_t tes4Flags = 0) {
    writeBytes(root / "Patch.esp", emptyPlugin(tes4Flags));
    const auto entry = nlohmann::json{{"name", "Patch.esp"}, {"path", (root / "Patch.esp").string()},
                                      {"source", "BulkTests"}, {"resolved", true}};
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json::array({entry})}})
                .has_value());
}

std::string freshQuest(fo4ide::plugin::RadiclePluginBackend& backend) {
    return parseResult(backend.invokeBackend("CreateRecord", nlohmann::json::array({
        "Patch.esp", "QUST", nlohmann::json{{"editorId", "BulkQuest"}}}))).at("formKey").get<std::string>();
}

nlohmann::json dialogueOf(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& quest) {
    return parseResult(backend.invokeBackend("GetDialogue", nlohmann::json::array({"Patch.esp", quest})));
}


std::string firstInfo(const nlohmann::json& created) {
    return created.at("infos").at(0).at("formKey").get<std::string>();
}

}

TEST_CASE("Dialogue export lists one row per response and import applies edited text") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    openPatch(backend, root);
    const auto quest = freshQuest(backend);
    const auto created = parseResult(backend.invokeBackend("CreateDialogueTopicBulk", nlohmann::json::array({
        "Patch.esp", quest, nlohmann::json{{"editorId", "ExportTopic"},
                                           {"lines", nlohmann::json::array({"Hello there."})}}})));

    const auto exported = parseResult(backend.invokeBackend("ExportDialogue", nlohmann::json::array({"Patch.esp", quest})));
    CHECK(exported.at("rows") == 1);
    auto text = exported.at("text").get<std::string>();
    CHECK(text.rfind("LINE ID\tSPEAKER", 0) == 0);
    const auto at = text.find("Hello there.");
    REQUIRE(at != std::string::npos);

    auto edited = text;
    edited.replace(at, std::string("Hello there.").size(), "Goodbye now.");
    const auto preview = parseResult(backend.invokeBackend("ImportDialogue", nlohmann::json::array({"Patch.esp", edited, false})));
    CHECK(preview.at("applied") == 1);
    CHECK(preview.at("staged") == false);
    CHECK(dialogueOf(backend, quest).at("topics").at(0).at("infos").at(0).at("responses").at(0).at("text") == "Hello there.");

    const auto applied = parseResult(backend.invokeBackend("ImportDialogue", nlohmann::json::array({"Patch.esp", edited, true})));
    CHECK(applied.at("applied") == 1);
    CHECK(applied.at("staged") == true);
    CHECK(applied.at("issues").empty());
    CHECK(dialogueOf(backend, quest).at("topics").at(0).at("infos").at(0).at("responses").at(0).at("text") == "Goodbye now.");

    const auto again = parseResult(backend.invokeBackend("ImportDialogue", nlohmann::json::array({"Patch.esp", edited, true})));
    CHECK(again.at("applied") == 0);
    CHECK(again.at("unchanged") == 1);
}

TEST_CASE("Dialogue import reports bad files and unknown plugins") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    openPatch(backend, root);
    const auto bad = parseResult(backend.invokeBackend("ImportDialogue", nlohmann::json::array({"Patch.esp", "TOPIC\tPROMPT\nx\ty\n", true})));
    CHECK(bad.at("applied") == 0);
    CHECK(!bad.at("errors").empty());
    CHECK(errorType(backend.invokeBackend("ImportDialogue", nlohmann::json::array({"Patch.esp", "", true}))) ==
          "InvalidDialogueArgument");
    CHECK(errorType(backend.invokeBackend("ExportDialogue", nlohmann::json::array({"Missing.esp", ""}))) == "PluginNotLoaded");
}

TEST_CASE("Voice report lists expected voice files and lip generation returns a parsable lip") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    fo4ide::plugin::RadiclePluginBackend backend;
    openPatch(backend, root);
    const auto quest = freshQuest(backend);
    const auto created = parseResult(backend.invokeBackend("CreateDialogueTopicBulk", nlohmann::json::array({
        "Patch.esp", quest, nlohmann::json{{"lines", nlohmann::json::array({"Hello there, friend."})}}})));

    const auto report = parseResult(backend.invokeBackend("GetVoiceReport", nlohmann::json::array({"Patch.esp", ""})));
    REQUIRE(report.at("lines").size() == 1);
    CHECK(report.at("lines").at(0).at("fuzFound") == false);
    CHECK(report.at("lines").at(0).at("text") == "Hello there, friend.");

    const auto lip = parseResult(backend.invokeBackend("GenerateLip", nlohmann::json::array({
        "Patch.esp", firstInfo(created), 1, 2.5})));
    CHECK(lip.at("frames") == 90);
    CHECK(lip.at("durationSource") == "requested");
    CHECK(lip.at("fileName").get<std::string>().ends_with("_1.lip"));
    CHECK(!lip.at("lipBase64").get<std::string>().empty());
    CHECK(errorType(backend.invokeBackend("GenerateLip", nlohmann::json::array({
        "Patch.esp", firstInfo(created), 9, 2.5}))) == "RecordNotFound");
}
