#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/pex/pex.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/papyrus/quest_fragment_source.hpp>
#include <fo4/schema/vmad.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../helpers/GraphTestSupport.hpp"
#include "plugin_bytes.hpp"

namespace {

std::filesystem::path tempRoot() {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("fo4ide_quest_author_" + std::to_string(id));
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

std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    REQUIRE(stream.good());
    const auto size = stream.tellg();
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    stream.seekg(0);
    if (!bytes.empty()) stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

std::vector<std::byte> emptyPlugin(std::uint32_t tes4Flags) {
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
    if (!result) FAIL(result.error().message);
    if (result->is_string()) return nlohmann::json::parse(result->get<std::string>());
    return *result;
}

void loadPatch(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& path) {
    REQUIRE(backend.invoke("environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json::array({{
        {"name", "Patch.esp"}, {"path", path.string()}, {"source", "QuestAuthor"}, {"resolved", true}}})}})
                .has_value());
}

std::vector<std::byte> rawBytes(std::string_view text) {
    std::vector<std::byte> bytes;
    bytes.reserve(text.size());
    for (const char ch : text) bytes.push_back(static_cast<std::byte>(ch));
    return bytes;
}

}  // namespace

namespace {

std::string readText(const std::filesystem::path& path) {
    const auto bytes = readBytes(path);
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

fo4::pex::PexFile readPex(const std::filesystem::path& path) {
    const auto bytes = readBytes(path);
    std::vector<std::uint8_t> raw;
    raw.reserve(bytes.size());
    for (const auto byte : bytes) raw.push_back(std::to_integer<std::uint8_t>(byte));
    return fo4::pex::PexFile::fromBytes(raw);
}

void copyImports(const std::filesystem::path& imports) {
    std::filesystem::copy(fo4::graph::test::baseStubs(), imports, std::filesystem::copy_options::recursive);
}

std::string createReply(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& quest) {
    const auto branch = parseResult(backend.invokeBackend("CreateDialogueBranch", nlohmann::json::array({
        "Patch.esp", quest, nlohmann::json{{"editorId", "CoBranch"}}}))).at("formKey").get<std::string>();
    const auto topic = parseResult(backend.invokeBackend("CreateDialogueTopic", nlohmann::json::array({
        "Patch.esp", quest, nlohmann::json{{"editorId", "CoTopic"}, {"branch", branch}}}))).at("formKey").get<std::string>();
    return parseResult(backend.invokeBackend("CreateInfo", nlohmann::json::array({
        "Patch.esp", topic, nlohmann::json{{"responses", nlohmann::json::array({{{"text", "Hi"}}})}}})))
        .at("formKey").get<std::string>();
}

nlohmann::json replyFragments(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& quest) {
    return parseResult(backend.invokeBackend("GetDialogue", nlohmann::json::array({"Patch.esp", quest})))
        .at("topics").at(0).at("infos").at(0).at("fragments");
}

nlohmann::json infoCodeArgs(const std::string& info, int index, const std::filesystem::path& root,
                            const std::filesystem::path& imports, const std::string& code, const std::string& kmyQuest) {
    return nlohmann::json::array({"Patch.esp", info, index, "TIF_CoReply", root.string(), imports.string(), code, kmyQuest});
}

void writeTopicInfoStub(const std::filesystem::path& imports) {
    std::ofstream out(imports / "TopicInfo.psc", std::ios::binary);
    out << "Scriptname TopicInfo extends Form Hidden Native\nQuest Function GetOwningQuest() native\n";
}

std::string createStagedQuest(fo4ide::plugin::RadiclePluginBackend& backend, const std::vector<int>& stageIndexes) {
    const auto created = parseResult(backend.invokeBackend("CreateRecord", nlohmann::json::array({
        "Patch.esp", "QUST", nlohmann::json{{"editorId", "CoWelcome"}}})));
    const auto key = created.at("formKey").get<std::string>();
    auto stages = nlohmann::json::array();
    for (const int index : stageIndexes) {
        stages.push_back({{"index", index}, {"logEntry", "Log " + std::to_string(index)}});
    }
    REQUIRE(backend.invokeBackend("SetQuestStages", nlohmann::json::array({"Patch.esp", key, stages})).has_value());
    return key;
}

nlohmann::json fragmentArgs(const std::string& key, int stage, const std::filesystem::path& root,
                            const std::filesystem::path& imports, const nlohmann::json& actions) {
    return nlohmann::json::array({"Patch.esp", key, stage, 0, "QF_CoWelcome", root.string(), imports.string(), actions});
}

nlohmann::json removeArgs(const std::string& key, int stage, const std::filesystem::path& root,
                          const std::filesystem::path& imports) {
    return nlohmann::json::array({"Patch.esp", key, stage, 0, "QF_CoWelcome", root.string(), imports.string()});
}

nlohmann::json listedFragments(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& key) {
    return parseResult(backend.invokeBackend("GetQuestFragments", nlohmann::json::array({"Patch.esp", key})));
}

}  // namespace

TEST_CASE("Native quest fragment bindings list and remove one binding without a journal") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10, 20});
    CHECK(listedFragments(backend, key).empty());
    const auto display = nlohmann::json::array({{{"kind", "display"}, {"value", 0}, {"visible", false}, {"force", true}}});
    const auto complete = nlohmann::json::array({{{"kind", "complete"}, {"value", 1}, {"completed", false}}});
    REQUIRE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, display)).has_value());
    REQUIRE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 20, root, imports, complete)).has_value());

    auto listed = listedFragments(backend, key);
    REQUIRE(listed.is_array());
    REQUIRE(listed.size() == 2u);
    CHECK(listed[0].at("stage").get<int>() == 10);
    CHECK(listed[0].at("logEntryIndex").get<int>() == 0);
    CHECK(listed[0].at("script").get<std::string>() == "QF_CoWelcome");
    CHECK(listed[0].at("function").get<std::string>() == "Fragment_Stage_0010_Item_00");
    CHECK(listed[0].at("fragmentScript").get<std::string>() == "QF_CoWelcome");
    CHECK(listed[1].at("stage").get<int>() == 20);
    CHECK(listed[1].at("function").get<std::string>() == "Fragment_Stage_0020_Item_00");

    REQUIRE(backend.invokeBackend("RemoveQuestFragment", removeArgs(key, 10, root, imports)).has_value());
    listed = listedFragments(backend, key);
    REQUIRE(listed.size() == 1u);
    CHECK(listed[0].at("stage").get<int>() == 20);
    const auto missing = backend.invokeBackend("RemoveQuestFragment", removeArgs(key, 10, root, imports));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().message.find("not found") != std::string::npos);
    CHECK(listedFragments(backend, key).size() == 1u);
    CHECK_FALSE(std::filesystem::exists(root / "QF_CoWelcome.psc"));
    REQUIRE(backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    CHECK(readBytes(path) == emptyPlugin(0u));
}

TEST_CASE("Native SetQuestFragment refuses malformed objective flags and stages nothing") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10});
    const std::vector<nlohmann::json> malformed{
        nlohmann::json::array({{{"kind", "display"}, {"value", 0}, {"visible", "yes"}}}),
        nlohmann::json::array({{{"kind", "complete"}, {"value", 0}, {"visible", true}}}),
        nlohmann::json::array({{{"kind", "display"}, {"value", 0}, {"completed", true}}}),
        nlohmann::json::array({{{"kind", "stage"}, {"value", 10}, {"force", false}}})};
    for (const auto& actions : malformed) {
        CHECK_FALSE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, actions)).has_value());
    }
    CHECK(listedFragments(backend, key).empty());
    CHECK_FALSE(std::filesystem::exists(root / "QF_CoWelcome.psc"));
    REQUIRE(backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"})).has_value());
}

TEST_CASE("Journal saves objective flags from JSON into the quest fragment script and PEX") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10});
    const auto actions = nlohmann::json::array({{{"kind", "display"}, {"value", 0}, {"visible", false}, {"force", true}},
                                                {{"kind", "complete"}, {"value", 1}, {"completed", false}},
                                                {{"kind", "stage"}, {"value", 10}}});
    REQUIRE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, actions)).has_value());
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto source = readText(root / "QF_CoWelcome.psc");
    CHECK(source.find("SetObjectiveDisplayed(0, false, true)") != std::string::npos);
    CHECK(source.find("SetObjectiveCompleted(1, false)") != std::string::npos);
    CHECK(source.find("SetStage(10)") != std::string::npos);
    const auto pex = readPex(root / "QF_CoWelcome.pex");
    REQUIRE(pex.objects.size() == 1u);
    CHECK(pex.objects[0].name == "QF_CoWelcome");
}

TEST_CASE("Journal saves free-form fragment code with kmyQuest into the script and PEX") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10});
    const auto actions = nlohmann::json::array(
        {{{"kind", "code"}, {"kmyQuest", "Quest"}, {"code", "If kmyQuest.IsRunning()\n    SetObjectiveDisplayed(0)\nEndIf"}},
         {{"kind", "stage"}, {"value", 10}}});
    REQUIRE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, actions)).has_value());
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto source = readText(root / "QF_CoWelcome.psc");
    CHECK(source.find("    Quest kmyQuest = __temp as Quest\n") != std::string::npos);
    CHECK(source.find("    If kmyQuest.IsRunning()\n        SetObjectiveDisplayed(0)\n    EndIf\n    SetStage(10)\n") !=
          std::string::npos);
    const auto pex = readPex(root / "QF_CoWelcome.pex");
    REQUIRE(pex.objects.size() == 1u);
    CHECK(pex.objects[0].name == "QF_CoWelcome");
}

TEST_CASE("Native SetQuestFragment refuses malformed or uncompilable fragment code and stages nothing") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10});
    const std::vector<nlohmann::json> malformed{
        nlohmann::json::array({{{"kind", "code"}}}),
        nlohmann::json::array({{{"kind", "code"}, {"code", 7}}}),
        nlohmann::json::array({{{"kind", "code"}, {"code", "SetStage(10)"}, {"value", 0}}}),
        nlohmann::json::array({{{"kind", "code"}, {"code", "SetStage(10)"}, {"kmyQuest", true}}}),
        nlohmann::json::array({{{"kind", "code"}, {"code", "EndFunction\nFunction Evil()"}}}),
        nlohmann::json::array({{{"kind", "code"}, {"code", "NoSuchFunctionAnywhere()"}}})};
    for (const auto& actions : malformed) {
        CHECK_FALSE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, actions)).has_value());
    }
    CHECK(listedFragments(backend, key).empty());
    CHECK_FALSE(std::filesystem::exists(root / "QF_CoWelcome.psc"));
    REQUIRE(backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"})).has_value());
}

TEST_CASE("Journal saves topic info begin and end fragment code into one script and binds both") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports); writeTopicInfoStub(imports);
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto quest = createStagedQuest(backend, {10});
    const auto info = createReply(backend, quest);
    REQUIRE(backend.invokeBackend("SetInfoFragmentCode",
        infoCodeArgs(info, 1, root, imports, "kmyQuest.SetStage(10)", "Quest")).has_value());
    REQUIRE(backend.invokeBackend("SetInfoFragmentCode",
        infoCodeArgs(info, 0, root, imports, "If akSpeaker.IsInCombat()\n    GetOwningQuest().SetStage(10)\nEndIf", "")).has_value());
    const auto fragments = replyFragments(backend, quest);
    REQUIRE(fragments.size() == 2u);
    for (const auto& fragment : fragments) CHECK(fragment.at("script") == "TIF_CoReply");
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto source = readText(root / "TIF_CoReply.psc");
    CHECK(source.find("Extends TopicInfo Hidden Const") != std::string::npos);
    CHECK(source.find("Function Fragment_End(ObjectReference akSpeakerRef)\n    Actor akSpeaker = akSpeakerRef as Actor\n"
                      "    Quest kmyQuest = GetOwningQuest() as Quest\n    kmyQuest.SetStage(10)\n") != std::string::npos);
    CHECK(source.find("    If akSpeaker.IsInCombat()\n        GetOwningQuest().SetStage(10)\n    EndIf\n") != std::string::npos);
    const auto pex = readPex(root / "TIF_CoReply.pex");
    REQUIRE(pex.objects.size() == 1u);
    CHECK(pex.objects[0].name == "TIF_CoReply");
}

TEST_CASE("Native SetInfoFragmentCode refuses bad input, other records and uncompilable code and stages nothing") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports); writeTopicInfoStub(imports);
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto quest = createStagedQuest(backend, {10});
    const auto info = createReply(backend, quest);
    CHECK_FALSE(backend.invokeBackend("SetInfoFragmentCode", infoCodeArgs(info, 2, root, imports, "SetStage(1)", "")).has_value());
    CHECK_FALSE(backend.invokeBackend("SetInfoFragmentCode", infoCodeArgs(quest, 1, root, imports, "SetStage(1)", "")).has_value());
    CHECK_FALSE(backend.invokeBackend("SetInfoFragmentCode",
        infoCodeArgs(info, 1, root, imports, "EndFunction\nFunction Evil()", "")).has_value());
    CHECK_FALSE(backend.invokeBackend("SetInfoFragmentCode",
        infoCodeArgs(info, 1, root, imports, "NoSuchFunctionAnywhere()", "")).has_value());
    auto wrongType = infoCodeArgs(info, 1, root, imports, "SetStage(1)", "");
    wrongType[7] = 5;
    CHECK_FALSE(backend.invokeBackend("SetInfoFragmentCode", wrongType).has_value());
    CHECK(replyFragments(backend, quest).empty());
    CHECK_FALSE(std::filesystem::exists(root / "TIF_CoReply.psc"));
    REQUIRE(backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"})).has_value());
}

TEST_CASE("Journal SetInfoFragmentCode refuses loose files, a second staged script, another script and unmanaged source") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports); writeTopicInfoStub(imports);
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto quest = createStagedQuest(backend, {10});
    const auto info = createReply(backend, quest);
    const auto refusal = [&](const std::string& reply, int index, const std::string& script) {
        auto args = infoCodeArgs(reply, index, root, imports, "GetOwningQuest().SetStage(10)", "");
        args[3] = script;
        const auto result = backend.invokeBackend("SetInfoFragmentCode", args);
        REQUIRE_FALSE(result.has_value());
        return result.error();
    };
    { std::ofstream(root / "TIF_Loose.psc") << "Scriptname TIF_Loose extends TopicInfo Hidden Const\n"; }
    { std::ofstream(root / "TIF_Loose.pex") << "pex"; }
    CHECK(refusal(info, 1, "TIF_Loose").message.find("not bound to this reply") != std::string::npos);
    REQUIRE(backend.invokeBackend("SetInfoFragmentCode",
        infoCodeArgs(info, 1, root, imports, "GetOwningQuest().SetStage(10)", "")).has_value());
    const auto topic = parseResult(backend.invokeBackend("GetDialogue", nlohmann::json::array({"Patch.esp", quest})))
        .at("topics").at(0).at("formKey").get<std::string>();
    const auto second = parseResult(backend.invokeBackend("CreateInfo", nlohmann::json::array({
        "Patch.esp", topic, nlohmann::json{{"responses", nlohmann::json::array({{{"text", "Bye"}}})}}})))
        .at("formKey").get<std::string>();
    CHECK(refusal(second, 1, "TIF_Second").message.find("already staged") != std::string::npos);
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    CHECK(refusal(info, 0, "TIF_Other").message.find("already use script TIF_CoReply") != std::string::npos);
    const std::string handWritten = "Scriptname TIF_CoReply extends TopicInfo Hidden Const\n"
        "Function Fragment_End(ObjectReference akSpeakerRef)\nEndFunction\n";
    { std::ofstream(root / "TIF_CoReply.psc", std::ios::binary | std::ios::trunc) << handWritten; }
    CHECK(refusal(info, 0, "TIF_CoReply").type == "UnmanagedInfoFragmentSource");
    CHECK(readText(root / "TIF_CoReply.psc") == handWritten);
    CHECK(replyFragments(backend, quest).size() == 1u);
}

TEST_CASE("Journal removes one quest fragment binding across save and reload") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    const auto display = nlohmann::json::array({{{"kind", "display"}, {"value", 0}}});
    const auto stage = nlohmann::json::array({{{"kind", "stage"}, {"value", 20}}});
    std::string key;
    {
        fo4ide::plugin::RadiclePluginBackend writer; writer.testSetJournalRoot(root / "journal");
        loadPatch(writer, path);
        key = createStagedQuest(writer, {10, 20});
        REQUIRE(writer.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, display)).has_value());
        REQUIRE(writer.invokeBackend("SetQuestFragment", fragmentArgs(key, 20, root, imports, stage)).has_value());
        REQUIRE(writer.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    }
    {
        fo4ide::plugin::RadiclePluginBackend remover; remover.testSetJournalRoot(root / "journal");
        loadPatch(remover, path);
        REQUIRE(listedFragments(remover, key).size() == 2u);
        REQUIRE(remover.invokeBackend("RemoveQuestFragment", removeArgs(key, 10, root, imports)).has_value());
        REQUIRE(remover.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    }
    {
        fo4ide::plugin::RadiclePluginBackend reader; reader.testSetJournalRoot(root / "journal");
        loadPatch(reader, path);
        const auto listed = listedFragments(reader, key);
        REQUIRE(listed.size() == 1u);
        CHECK(listed[0].at("function").get<std::string>() == "Fragment_Stage_0020_Item_00");
        const auto source = readText(root / "QF_CoWelcome.psc");
        CHECK(source.find("Fragment_Stage_0010_Item_00") == std::string::npos);
        CHECK(source.find("Fragment_Stage_0020_Item_00") != std::string::npos);
        const auto pex = readPex(root / "QF_CoWelcome.pex");
        REQUIRE(pex.objects.size() == 1u);
        CHECK(pex.objects[0].name == "QF_CoWelcome");
    }
}

TEST_CASE("Journal refuses to remove a binding backed by unmanaged script source") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    const auto display = nlohmann::json::array({{{"kind", "display"}, {"value", 0}}});
    std::string key;
    {
        fo4ide::plugin::RadiclePluginBackend writer; writer.testSetJournalRoot(root / "journal");
        loadPatch(writer, path);
        key = createStagedQuest(writer, {10});
        REQUIRE(writer.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, display)).has_value());
        REQUIRE(writer.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    }
    writeBytes(root / "QF_CoWelcome.psc", rawBytes("Scriptname QF_CoWelcome Extends Quest Hidden Const\n\n"
        "Function Fragment_Stage_0010_Item_00()\n    SetObjectiveDisplayed(0)\nEndFunction\n"));
    const auto scriptBefore = readBytes(root / "QF_CoWelcome.psc");
    const auto pexBefore = readBytes(root / "QF_CoWelcome.pex");
    fo4ide::plugin::RadiclePluginBackend reader; reader.testSetJournalRoot(root / "journal");
    loadPatch(reader, path);
    const auto pluginBefore = readBytes(path);
    const auto removed = reader.invokeBackend("RemoveQuestFragment", removeArgs(key, 10, root, imports));
    REQUIRE_FALSE(removed.has_value());
    CHECK(removed.error().type == "UnmanagedQuestFragmentSource");
    CHECK(readBytes(root / "QF_CoWelcome.psc") == scriptBefore);
    CHECK(readBytes(root / "QF_CoWelcome.pex") == pexBefore);
    CHECK(readBytes(path) == pluginBefore);
    CHECK(listedFragments(reader, key).size() == 1u);
}

TEST_CASE("Quest fragment source edits carry objective flags and removals without a journal") {
    using namespace fo4::papyrus;
    const std::vector<QuestFragmentAction> stage10{
        {QuestFragmentActionKind::Display, 0, false, true, std::nullopt},
        {QuestFragmentActionKind::Complete, 1, std::nullopt, std::nullopt, false},
        {QuestFragmentActionKind::SetStage, 10, std::nullopt, std::nullopt, std::nullopt}};
    const std::vector<QuestFragmentAction> stage20{
        {QuestFragmentActionKind::Display, 0, true, std::nullopt, std::nullopt}};
    const auto first = updateQuestFragmentSource({}, "QF_CoWelcome", 10, 0, stage10);
    REQUIRE(first.has_value());
    CHECK(isManagedQuestFragmentSource(*first));
    CHECK(first->find("SetObjectiveDisplayed(0, false, true)") != std::string::npos);
    CHECK(first->find("SetObjectiveCompleted(1, false)") != std::string::npos);
    CHECK(first->find("SetStage(10)") != std::string::npos);
    CHECK(first->find("Fragment_Stage_0010_Item_00") != std::string::npos);
    const auto both = updateQuestFragmentSource(*first, "QF_CoWelcome", 20, 0, stage20);
    REQUIRE(both.has_value());
    const auto removed = removeQuestFragmentSource(*both, "QF_CoWelcome", 10, 0);
    REQUIRE(removed.has_value());
    CHECK(removed->find("Fragment_Stage_0010_Item_00") == std::string::npos);
    CHECK(removed->find("SetObjectiveCompleted(1, false)") == std::string::npos);
    CHECK(removed->find("Fragment_Stage_0020_Item_00") != std::string::npos);
    CHECK_FALSE(removeQuestFragmentSource(*removed, "QF_CoWelcome", 10, 0).has_value());
    const std::string unmanaged = "Scriptname QF_CoWelcome Extends Quest\n";
    CHECK_FALSE(isManagedQuestFragmentSource(unmanaged));
    CHECK_FALSE(removeQuestFragmentSource(unmanaged, "QF_CoWelcome", 10, 0).has_value());
}

TEST_CASE("Quest fragment objective flags stage in memory without a journal") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto key = createStagedQuest(backend, {10});
    const auto actions = nlohmann::json::array({{{"kind", "display"}, {"value", 0}, {"visible", false}, {"force", true}},
                                                {{"kind", "complete"}, {"value", 1}, {"completed", false}},
                                                {{"kind", "stage"}, {"value", 10}}});
    REQUIRE(backend.invokeBackend("SetQuestFragment", fragmentArgs(key, 10, root, imports, actions)).has_value());
    const auto listed = listedFragments(backend, key);
    REQUIRE(listed.size() == 1u);
    CHECK(listed[0].at("function").get<std::string>() == "Fragment_Stage_0010_Item_00");
    CHECK_FALSE(std::filesystem::exists(root / "QF_CoWelcome.psc"));
    CHECK_FALSE(std::filesystem::exists(root / "QF_CoWelcome.pex"));
}

namespace {

void writeOwnedStub(const std::filesystem::path& imports, const std::string& name) {
    std::ofstream out(imports / (name + ".psc"), std::ios::binary);
    out << "Scriptname " << name << " extends Form Hidden Native\nQuest Function GetOwningQuest() native\n";
}

std::string createPhasedScene(fo4ide::plugin::RadiclePluginBackend& backend, const std::string& quest) {
    const auto scene = parseResult(backend.invokeBackend("CreateScene", nlohmann::json::array({
        "Patch.esp", quest, nlohmann::json{{"editorId", "CoScene"}}}))).at("formKey").get<std::string>();
    for (const int phase : {0, 1}) {
        REQUIRE(backend.invokeBackend("AddScenePhase", nlohmann::json::array({
            "Patch.esp", scene, phase, nlohmann::json{{"name", "P" + std::to_string(phase)}}})).has_value());
    }
    return scene;
}

nlohmann::json sceneCodeArgs(const std::string& scene, int phase, int end, const std::filesystem::path& root,
                             const std::filesystem::path& imports, const std::string& code, const std::string& kmyQuest) {
    return nlohmann::json::array({"Patch.esp", scene, phase, end, "SF_CoScene", root.string(), imports.string(), code, kmyQuest});
}

nlohmann::json packageCodeArgs(const std::string& package, int event, const std::filesystem::path& root,
                               const std::filesystem::path& imports, const std::string& code, const std::string& kmyQuest) {
    return nlohmann::json::array({"Patch.esp", package, event, "PF_CoPackage", root.string(), imports.string(), code, kmyQuest});
}

}  // namespace

TEST_CASE("Journal saves whole-scene and phase fragment code into one scene script and binds both") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports); writeOwnedStub(imports, "Scene");
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto quest = createStagedQuest(backend, {10});
    const auto scene = createPhasedScene(backend, quest);
    REQUIRE(backend.invokeBackend("SetSceneFragmentCode",
        sceneCodeArgs(scene, -1, 0, root, imports, "kmyQuest.SetStage(10)", "Quest")).has_value());
    REQUIRE(backend.invokeBackend("SetSceneFragmentCode",
        sceneCodeArgs(scene, 1, 1, root, imports, "GetOwningQuest().SetStage(10)", "")).has_value());
    REQUIRE(backend.invokeBackend("SetSceneFragmentCode",
        sceneCodeArgs(scene, 1, 1, root, imports, "GetOwningQuest().Stop()", "")).has_value());
    const auto read = parseResult(backend.invokeBackend("GetScene", nlohmann::json::array({"Patch.esp", scene})));
    CHECK(read.at("fragmentScript") == "SF_CoScene");
    CHECK(read.at("beginFragment").at("function") == "Fragment_Begin");
    CHECK_FALSE(read.contains("endFragment"));
    CHECK(read.at("phases").at(1).at("completionFragment").at("function") == "Fragment_Phase_02_End");
    CHECK_FALSE(read.at("phases").at(0).contains("completionFragment"));
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto source = readText(root / "SF_CoScene.psc");
    CHECK(source.find("Extends Scene Hidden Const") != std::string::npos);
    CHECK(source.find("Function Fragment_Begin()\n    Quest kmyQuest = GetOwningQuest() as Quest\n    kmyQuest.SetStage(10)\n")
          != std::string::npos);
    CHECK(source.find("Function Fragment_Phase_02_End()\n    GetOwningQuest().Stop()\nEndFunction\n") != std::string::npos);
    CHECK(source.find("SetStage(10)\nEndFunction\n\nFunction Fragment_Phase_02_End") != std::string::npos);
    const auto pex = readPex(root / "SF_CoScene.pex");
    REQUIRE(pex.objects.size() == 1u);
    CHECK(pex.objects[0].name == "SF_CoScene");
}

TEST_CASE("Journal saves package begin and change fragment code and reads both bindings back") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports); writeOwnedStub(imports, "Package");
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto package = parseResult(backend.invokeBackend("CreateRecord", nlohmann::json::array({
        "Patch.esp", "PACK", nlohmann::json{{"editorId", "CoPackage"}, {"location", {{"type", "near_self"}}}}}))).at("formKey").get<std::string>();
    CHECK(parseResult(backend.invokeBackend("GetPackageFragments", nlohmann::json::array({"Patch.esp", package})))
              .at("fragments").empty());
    REQUIRE(backend.invokeBackend("SetPackageFragmentCode",
        packageCodeArgs(package, 2, root, imports, "If akActor.IsInCombat()\n    GetOwningQuest().SetStage(10)\nEndIf", ""))
                .has_value());
    REQUIRE(backend.invokeBackend("SetPackageFragmentCode",
        packageCodeArgs(package, 0, root, imports, "kmyQuest.SetStage(20)", "Quest")).has_value());
    const auto read = parseResult(backend.invokeBackend("GetPackageFragments", nlohmann::json::array({"Patch.esp", package})));
    CHECK(read.at("script") == "PF_CoPackage");
    REQUIRE(read.at("fragments").size() == 2u);
    CHECK(read.at("fragments").at(0).at("event") == 0);
    CHECK(read.at("fragments").at(0).at("function") == "Fragment_Begin");
    CHECK(read.at("fragments").at(1).at("event") == 2);
    CHECK(read.at("fragments").at(1).at("function") == "Fragment_Change");
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto source = readText(root / "PF_CoPackage.psc");
    CHECK(source.find("Extends Package Hidden Const") != std::string::npos);
    CHECK(source.find("Function Fragment_Change(Actor akActor)\n    If akActor.IsInCombat()\n") != std::string::npos);
    CHECK(source.find("Function Fragment_Begin(Actor akActor)\n    Quest kmyQuest = GetOwningQuest() as Quest\n")
          != std::string::npos);
    CHECK(readPex(root / "PF_CoPackage.pex").objects.size() == 1u);
}

TEST_CASE("Native scene and package fragment code refuses bad slots, missing phases, other records and unbacked bindings") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, emptyPlugin(0u));
    const auto imports = root / "imports"; copyImports(imports);
    writeOwnedStub(imports, "Scene"); writeOwnedStub(imports, "Package");
    fo4ide::plugin::RadiclePluginBackend backend; loadPatch(backend, path);
    const auto quest = createStagedQuest(backend, {10});
    const auto scene = createPhasedScene(backend, quest);
    const auto package = parseResult(backend.invokeBackend("CreateRecord", nlohmann::json::array({
        "Patch.esp", "PACK", nlohmann::json{{"editorId", "CoPackage"}, {"location", {{"type", "near_self"}}}}}))).at("formKey").get<std::string>();
    const auto refused = [&](const char* method, const nlohmann::json& args) {
        CHECK_FALSE(backend.invokeBackend(method, args).has_value());
    };
    refused("SetSceneFragmentCode", sceneCodeArgs(scene, -1, 2, root, imports, "Stop()", ""));
    refused("SetSceneFragmentCode", sceneCodeArgs(scene, 2, 0, root, imports, "Stop()", ""));
    refused("SetSceneFragmentCode", sceneCodeArgs(scene, -2, 0, root, imports, "Stop()", ""));
    refused("SetSceneFragmentCode", sceneCodeArgs(package, -1, 0, root, imports, "Stop()", ""));
    refused("SetSceneFragmentCode", sceneCodeArgs(scene, -1, 0, root, imports, "NoSuchFunctionAnywhere()", ""));
    refused("SetPackageFragmentCode", packageCodeArgs(package, 3, root, imports, "Stop()", ""));
    refused("SetPackageFragmentCode", packageCodeArgs(scene, 0, root, imports, "Stop()", ""));
    auto wrongType = packageCodeArgs(package, 0, root, imports, "Stop()", "");
    wrongType[2] = "0";
    refused("SetPackageFragmentCode", wrongType);
    REQUIRE(backend.invokeBackend("SetScenePhaseFragment", nlohmann::json::array({
        "Patch.esp", scene, 0, 1, "SF_CoScene", "Fragment_Hand"})).has_value());
    refused("SetSceneFragmentCode", sceneCodeArgs(scene, 0, 0, root, imports, "GetOwningQuest().Stop()", ""));
    CHECK_FALSE(std::filesystem::exists(root / "SF_CoScene.psc"));
    CHECK_FALSE(std::filesystem::exists(root / "PF_CoPackage.psc"));
    CHECK(parseResult(backend.invokeBackend("GetPackageFragments", nlohmann::json::array({"Patch.esp", package})))
              .at("fragments").empty());
    REQUIRE(backend.invoke("backend.DiscardPlugin", nlohmann::json::array({"Patch.esp"})).has_value());
}

namespace {

std::vector<std::byte> terminalAndPerkPlugin() {
    auto out = fo4::test::ByteWriter{};
    out.bytes = emptyPlugin(0u);
    for (const auto* type : {"TERM", "PERK"}) {
        const auto group = fo4::test::begin_group(out, type, 0);
        const auto record = fo4::test::begin_record(out, type, 0, std::string_view(type) == "TERM" ? 0x800u : 0x801u);
        fo4::test::write_subrecord(out, "EDID", std::string("Co") + type);
        if (std::string_view(type) == "TERM") {
            fo4::test::write_subrecord(out, "ITXT", std::string_view("Open\0", 5));
            fo4::test::ByteWriter id;
            id.u16(3);
            fo4::test::write_subrecord(out, "ITID", id.bytes);
        }
        fo4::test::end_record(out, record);
        fo4::test::end_group(out, group);
    }
    return out.bytes;
}

nlohmann::json indexedCodeArgs(const char* record, int index, const char* script, const std::filesystem::path& root,
                               const std::filesystem::path& imports, const std::string& code) {
    return nlohmann::json::array({"Patch.esp", record, index, script, root.string(), imports.string(), code});
}

}  // namespace

TEST_CASE("Journal saves terminal menu item and perk fragment code and refuses a missing item or a kmyQuest") {
    const auto root = tempRoot(); Cleanup cleanup{root}; const auto path = root / "Patch.esp";
    writeBytes(path, terminalAndPerkPlugin());
    const auto imports = root / "imports"; copyImports(imports);
    fo4ide::plugin::RadiclePluginBackend backend; backend.testSetJournalRoot(root / "journal");
    loadPatch(backend, path);
    const auto terminal = "000800:Patch.esp";
    const auto perk = "000801:Patch.esp";
    const auto refused = [&](const char* method, const nlohmann::json& args) {
        const auto result = backend.invokeBackend(method, args);
        REQUIRE_FALSE(result.has_value());
        return result.error().message;
    };
    CHECK(refused("SetTerminalFragmentCode", indexedCodeArgs(terminal, 4, "TERM_CoTerm", root, imports,
                                                             "akTerminalRef.Activate(akTerminalRef)"))
              .find("menu item 4 does not exist") != std::string::npos);
    auto withQuest = indexedCodeArgs(terminal, 3, "TERM_CoTerm", root, imports, "akTerminalRef.Activate(akTerminalRef)");
    withQuest.push_back("Quest");
    CHECK(refused("SetTerminalFragmentCode", withQuest).find("kmyQuest is not allowed") != std::string::npos);
    CHECK(refused("SetPerkFragmentCode", indexedCodeArgs(terminal, 0, "PRKF_CoPerk", root, imports, "akActor.Kill()")) ==
          "perk not found");
    CHECK(refused("SetPerkFragmentCode", indexedCodeArgs(perk, 65536, "PRKF_CoPerk", root, imports, "akActor.Kill()")) ==
          "perk fragment index must be 0 to 65535");

    REQUIRE(backend.invokeBackend("SetTerminalFragmentCode", indexedCodeArgs(terminal, 3, "TERM_CoTerm", root, imports,
                                                                             "akTerminalRef.Activate(akTerminalRef)")).has_value());
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto entries = backend.getTerminalEntries(nlohmann::json::array({"Patch.esp", terminal}));
    REQUIRE(entries.has_value());
    CHECK(entries->at("fragmentScript") == "TERM_CoTerm");
    REQUIRE(entries->at("fragments").size() == 1u);
    CHECK(entries->at("fragments")[0].at("id") == 3);
    CHECK(entries->at("fragments")[0].at("script") == "TERM_CoTerm");
    CHECK(entries->at("fragments")[0].at("function") == "Fragment_Terminal_03");
    REQUIRE(backend.invokeBackend("SetPerkFragmentCode", indexedCodeArgs(perk, 0, "PRKF_CoPerk", root, imports,
                                                                         "akActor.Kill()")).has_value());
    REQUIRE(backend.invokeBackend("SetPerkFragmentCode", indexedCodeArgs(perk, 1, "PRKF_CoPerk", root, imports,
                                                                         "akActor.AddItem(akTargetRef)")).has_value());
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto effects = backend.getPerkEffects(nlohmann::json::array({"Patch.esp", perk}));
    REQUIRE(effects.has_value());
    CHECK(effects->at("fragmentScript") == "PRKF_CoPerk");
    REQUIRE(effects->at("fragments").size() == 2u);
    CHECK(effects->at("fragments")[1].at("id") == 1);
    CHECK(effects->at("fragments")[1].at("function") == "Fragment_Entry_01");

    const auto terminalSource = readText(root / "TERM_CoTerm.psc");
    CHECK(terminalSource.find("Extends Terminal Hidden Const") != std::string::npos);
    CHECK(terminalSource.find("Function Fragment_Terminal_03(ObjectReference akTerminalRef)\n    akTerminalRef.Activate(akTerminalRef)\n")
          != std::string::npos);
    const auto perkSource = readText(root / "PRKF_CoPerk.psc");
    CHECK(perkSource.find("Extends Perk Hidden Const") != std::string::npos);
    CHECK(perkSource.find("Function Fragment_Entry_00(ObjectReference akTargetRef, Actor akActor)\n    akActor.Kill()\n")
          != std::string::npos);
    CHECK(perkSource.find("Function Fragment_Entry_01(ObjectReference akTargetRef, Actor akActor)\n") != std::string::npos);
    CHECK(readPex(root / "TERM_CoTerm.pex").objects.size() == 1u);
    CHECK(readPex(root / "PRKF_CoPerk.pex").objects.size() == 1u);

    const auto saved = fo4::read_plugin_file(path);
    const auto fragments = [&](std::uint32_t id) {
        const auto* found = fo4::find_record(saved, fo4::RawFormId{id});
        REQUIRE(found != nullptr);
        for (const auto& sub : found->subrecords) {
            if (sub.signature != fo4::Signature::from_string("VMAD")) continue;
            const auto scripts = fo4::read_vmad_scripts(sub.data);
            const auto tail = std::span<const std::byte>(sub.data).last(scripts.trailing_bytes);
            return found->header.signature == fo4::sig_term ? fo4::read_term_vmad_extras(tail, scripts.object_format)
                                                            : fo4::read_perk_vmad_extras(tail, scripts.object_format);
        }
        FAIL("no VMAD");
        return fo4::IndexedVmadExtras{};
    };
    const auto terminalRead = fragments(0x800);
    CHECK(terminalRead.fully_consumed);
    CHECK(terminalRead.script_name == "TERM_CoTerm");
    REQUIRE(terminalRead.fragments.size() == 1u);
    CHECK(terminalRead.fragments[0].index == 3u);
    CHECK(terminalRead.fragments[0].function == "Fragment_Terminal_03");
    const auto perkRead = fragments(0x801);
    CHECK(perkRead.script_name == "PRKF_CoPerk");
    REQUIRE(perkRead.fragments.size() == 2u);
    CHECK(perkRead.fragments[0].function == "Fragment_Entry_00");
    CHECK(perkRead.fragments[1].index == 1u);
}
