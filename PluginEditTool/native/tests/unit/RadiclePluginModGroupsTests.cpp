#include <algorithm>
#include "../helpers/TempRoot.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

std::filesystem::path groupsTempRoot() {
    return std::filesystem::temp_directory_path() / ("fo4ide_mod_groups_" + fo4ide_test::uniqueTempName());
}

struct GroupsCleanup {
    std::filesystem::path root;
    ~GroupsCleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void groupsWriteBytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

void groupsHeader(fo4::test::ByteWriter& out, std::uint32_t nextFormId, std::initializer_list<std::string_view> masters = {}) {
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(0);
    hedr.u32(nextFormId);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    for (const auto master : masters) {
        std::vector<std::byte> name;
        for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
        name.push_back(std::byte{0});
        fo4::test::write_subrecord(out, "MAST", name);
        fo4::test::ByteWriter data;
        data.u32(0);
        data.u32(0);
        fo4::test::write_subrecord(out, "DATA", data.bytes);
    }
    fo4::test::end_record(out, tes4);
}

std::vector<std::byte> groupsColorBytes(std::string_view editorId) {
    fo4::test::ByteWriter out;
    groupsHeader(out, 0x801);
    const auto group = fo4::test::begin_group(out, "CLFM", 0);
    const auto record = fo4::test::begin_record(out, "CLFM", 0, 0x00000800u, 131);
    std::string text(editorId);
    text.push_back('\0');
    fo4::test::write_subrecord(out, "EDID", std::string_view{text.data(), text.size()});
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
    return out.bytes;
}

std::vector<std::byte> groupsEmptyBytes() {
    fo4::test::ByteWriter out;
    groupsHeader(out, 0x800);
    return out.bytes;
}

std::vector<std::byte> groupsMasterBytes() {
    fo4::test::ByteWriter out;
    groupsHeader(out, 0x800, {"Base.esm"});
    return out.bytes;
}

nlohmann::json groupsEntry(std::string name, const std::filesystem::path& path) {
    return {{"name", std::move(name)}, {"path", path.string()}, {"source", "ModGroupsTest"}, {"resolved", true}};
}

struct MemoryStore {
    std::string profile{"Default"};
    nlohmann::json all = nlohmann::json::object();

    fo4ide::plugin::RadiclePluginBackend::ModGroupsStore store() {
        return {
            [this] { return profile; },
            [this](const std::string& name) { return all.contains(name) ? all.at(name) : nlohmann::json::array(); },
            [this](const std::string& name, const nlohmann::json& groups) -> fo4ide::Result<void> {
                all[name] = groups;
                return {};
            },
        };
    }
};

void loadPlugins(fo4ide::plugin::RadiclePluginBackend& backend, std::vector<nlohmann::json> entries) {
    const auto loaded = backend.invoke(
        "environment.LoadMo2", nlohmann::json{{"plugins", nlohmann::json(std::move(entries))}});
    REQUIRE(loaded.has_value());
}

}  // namespace

TEST_CASE("Native ModGroups import, list, pin CRCs and keep each profile apart") {
    const auto root = groupsTempRoot();
    GroupsCleanup cleanup{root};
    groupsWriteBytes(root / "Base.esm", groupsColorBytes("Base"));
    groupsWriteBytes(root / "Other.esm", groupsColorBytes("Other"));
    groupsWriteBytes(root / "Mod.esp", groupsColorBytes("Mod"));

    MemoryStore memory;
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setModGroupsStore(memory.store());
    loadPlugins(backend, {groupsEntry("Base.esm", root / "Base.esm"),
                          groupsEntry("Other.esm", root / "Other.esm"),
                          groupsEntry("Mod.esp", root / "Mod.esp")});

    const auto empty = backend.invoke("plugin.GetModGroups", nlohmann::json::array());
    REQUIRE(empty.has_value());
    CHECK(empty->at("groups").empty());
    CHECK(empty->at("hides").empty());

    const auto imported = backend.invoke(
        "plugin.ImportModGroups", nlohmann::json::array({"[Pack]\nBase.esm\nOther.esm\nMod.esp\n"}));
    REQUIRE(imported.has_value());
    REQUIRE(imported->at("groups").size() == 1);
    const auto& group = imported->at("groups").at(0);
    CHECK(group.at("name") == "Pack");
    CHECK(group.at("valid").get<bool>());
    CHECK(group.at("items").size() == 3);
    CHECK_FALSE(imported->at("hides").empty());
    for (const auto& hide : imported->at("hides")) {
        const auto names = std::vector<std::string>{"Base.esm", "Other.esm", "Mod.esp"};
        CHECK(std::find(names.begin(), names.end(), hide.at("source").get<std::string>()) != names.end());
        CHECK(std::find(names.begin(), names.end(), hide.at("target").get<std::string>()) != names.end());
    }
    REQUIRE(memory.all.at("Default").size() == 1);

    const auto pinned = backend.invoke("plugin.UpdateModGroupCrcs", nlohmann::json::array({"Pack"}));
    REQUIRE(pinned.has_value());
    CHECK(pinned->at("changedGroups") == 1);
    for (const auto& item : pinned->at("groups").at(0).at("items")) {
        CHECK(item.at("crcs").size() == 1);
        CHECK(item.at("crcs").at(0) == item.at("currentCrc"));
    }
    const auto again = backend.invoke("plugin.UpdateModGroupCrcs", nlohmann::json::array({"Pack"}));
    REQUIRE(again.has_value());
    CHECK(again->at("changedGroups") == 0);
    const auto missing = backend.invoke("plugin.UpdateModGroupCrcs", nlohmann::json::array({"Nope"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "ModGroupNotFound");

    memory.profile = "Other";
    const auto otherProfile = backend.invoke("plugin.GetModGroups", nlohmann::json::array());
    REQUIRE(otherProfile.has_value());
    CHECK(otherProfile->at("profile") == "Other");
    CHECK(otherProfile->at("groups").empty());
}

TEST_CASE("Native ModGroups import refuses empty text and unreadable stored data without wiping stored groups") {
    MemoryStore memory;
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setModGroupsStore(memory.store());
    REQUIRE(backend.invoke("plugin.ImportModGroups", nlohmann::json::array({"[Pack]\nBase.esm\n"})).has_value());
    const auto before = memory.all.at("Default");

    const auto emptyReplace = backend.invoke("plugin.ImportModGroups", nlohmann::json::array({"garbage", true}));
    REQUIRE_FALSE(emptyReplace.has_value());
    CHECK(emptyReplace.error().type == "NoModGroupsFound");
    CHECK(memory.all.at("Default") == before);

    memory.all["Default"] = nlohmann::json::array({nlohmann::json{{"bogus", 1}}});
    const auto corrupt = backend.invoke("plugin.ImportModGroups", nlohmann::json::array({"[Pack]\nBase.esm\n"}));
    REQUIRE_FALSE(corrupt.has_value());
    CHECK(corrupt.error().type == "InvalidModGroup");
    CHECK(memory.all.at("Default") == nlohmann::json::array({nlohmann::json{{"bogus", 1}}}));
}

TEST_CASE("Native ModGroups read a .modgroups file beside a loaded plugin and keep it read only") {
    const auto root = groupsTempRoot();
    GroupsCleanup cleanup{root};
    groupsWriteBytes(root / "Base.esm", groupsColorBytes("Base"));
    groupsWriteBytes(root / "Mod.esp", groupsColorBytes("Mod"));
    { std::ofstream(root / "Mod.modgroups") << "[Pack]\nBase.esm\nMod.esp\n"; }

    MemoryStore memory;
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setModGroupsStore(memory.store());
    loadPlugins(backend, {groupsEntry("Base.esm", root / "Base.esm"), groupsEntry("Mod.esp", root / "Mod.esp")});

    const auto listed = backend.invoke("plugin.GetModGroups", nlohmann::json::array());
    REQUIRE(listed.has_value());
    REQUIRE(listed->at("groups").size() == 1);
    CHECK(listed->at("groups").at(0).at("source") == "file");
    CHECK(listed->at("groups").at(0).at("active").get<bool>());
    CHECK_FALSE(listed->at("hides").empty());

    auto rows = listed->at("groups");
    rows[0]["enabled"] = false;
    const auto saved = backend.invoke("plugin.SetModGroups", nlohmann::json::array({rows}));
    REQUIRE(saved.has_value());
    CHECK_FALSE(saved->at("groups").at(0).at("active").get<bool>());
    CHECK(saved->at("hides").empty());
    REQUIRE(memory.all.at("Default").size() == 1);
    CHECK(memory.all.at("Default").at(0).at("items").empty());

    const auto missing = backend.invoke("plugin.UpdateModGroupCrcs", nlohmann::json::array({"Pack"}));
    REQUIRE_FALSE(missing.has_value());
    CHECK(missing.error().type == "ModGroupNotFound");
}

TEST_CASE("Native ModGroups reject duplicate names, empty names and bad plugin names") {
    MemoryStore memory;
    fo4ide::plugin::RadiclePluginBackend backend;
    backend.setModGroupsStore(memory.store());

    const auto item = nlohmann::json{{"file", "A.esp"}};
    const auto duplicate = backend.invoke(
        "plugin.SetModGroups",
        nlohmann::json::array({nlohmann::json::array({
            nlohmann::json{{"name", "G"}, {"items", nlohmann::json::array({item})}},
            nlohmann::json{{"name", "g"}, {"items", nlohmann::json::array({item})}}})}));
    REQUIRE_FALSE(duplicate.has_value());
    CHECK(duplicate.error().type == "InvalidModGroup");

    const auto unnamed = backend.invoke(
        "plugin.SetModGroups",
        nlohmann::json::array({nlohmann::json::array({
            nlohmann::json{{"name", ""}, {"items", nlohmann::json::array({item})}}})}));
    REQUIRE_FALSE(unnamed.has_value());

    const auto badFile = backend.invoke(
        "plugin.SetModGroups",
        nlohmann::json::array({nlohmann::json::array({
            nlohmann::json{{"name", "G"}, {"items", nlohmann::json::array({nlohmann::json{{"file", "dir/A.esp"}}})}}})}));
    REQUIRE_FALSE(badFile.has_value());
    CHECK(memory.all.empty());

    const auto stored = backend.invoke(
        "plugin.SetModGroups",
        nlohmann::json::array({nlohmann::json::array({
            nlohmann::json{{"name", "G"}, {"enabled", false}, {"items", nlohmann::json::array({item})}}})}));
    REQUIRE(stored.has_value());
    CHECK_FALSE(stored->at("groups").at(0).at("enabled").get<bool>());
    CHECK(stored->at("groups").at(0).at("active") == false);
}

TEST_CASE("Native CreateDeltaPatch previews, fills an empty patch and refuses a non-empty one") {
    const auto root = groupsTempRoot();
    GroupsCleanup cleanup{root};
    groupsWriteBytes(root / "Old.esp", groupsColorBytes("Same"));
    groupsWriteBytes(root / "New.esp", groupsColorBytes("Changed"));
    groupsWriteBytes(root / "Patch.esp", groupsEmptyBytes());
    groupsWriteBytes(root / "Masters.esp", groupsMasterBytes());

    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugins(backend, {groupsEntry("Old.esp", root / "Old.esp"), groupsEntry("New.esp", root / "New.esp"),
                          groupsEntry("Patch.esp", root / "Patch.esp"), groupsEntry("Masters.esp", root / "Masters.esp")});

    const auto preview = backend.invoke(
        "plugin.CreateDeltaPatch", nlohmann::json::array({"Old.esp", "New.esp", "Patch.esp", false}));
    REQUIRE(preview.has_value());
    CHECK(preview->get<std::string>().starts_with("DRY RUN:"));
    CHECK(preview->get<std::string>().find("1 record(s) kept") != std::string::npos);

    const auto sameMasters = backend.invoke(
        "plugin.CreateDeltaPatch", nlohmann::json::array({"Old.esp", "Masters.esp", "Patch.esp", false}));
    REQUIRE_FALSE(sameMasters.has_value());
    CHECK(sameMasters.error().type == "DeltaPatchFailed");

    const auto notEmpty = backend.invoke(
        "plugin.CreateDeltaPatch", nlohmann::json::array({"Old.esp", "New.esp", "Old.esp", false}));
    REQUIRE_FALSE(notEmpty.has_value());

    const auto applied = backend.invoke(
        "plugin.CreateDeltaPatch", nlohmann::json::array({"Old.esp", "New.esp", "Patch.esp", true}));
    REQUIRE(applied.has_value());
    CHECK(applied->get<std::string>().starts_with("Created delta patch Patch.esp"));
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
    const auto saved = fo4::read_plugin_file(root / "Patch.esp");
    CHECK(fo4::find_record(saved, fo4::FormKey::parse("000800:Patch.esp")) != nullptr);

    const auto filled = backend.invoke(
        "plugin.CreateDeltaPatch", nlohmann::json::array({"Old.esp", "New.esp", "Patch.esp", true}));
    REQUIRE_FALSE(filled.has_value());
    CHECK(filled.error().type == "DeltaPatchTargetNotEmpty");
}

TEST_CASE("Native BatchChangeReferencingRecords reports each list line and skips bad ones") {
    const auto root = groupsTempRoot();
    GroupsCleanup cleanup{root};
    groupsWriteBytes(root / "Base.esm", groupsColorBytes("FromColor"));
    groupsWriteBytes(root / "Other.esm", groupsColorBytes("ToColor"));
    groupsWriteBytes(root / "Patch.esp", groupsEmptyBytes());

    fo4ide::plugin::RadiclePluginBackend backend;
    loadPlugins(backend, {groupsEntry("Base.esm", root / "Base.esm"), groupsEntry("Other.esm", root / "Other.esm"),
                          groupsEntry("Patch.esp", root / "Patch.esp")});

    const std::string csv =
        "Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID\r\n"
        "CLFM,Base.esm,2048,FromColor,ToColor,Other.esm,2048\r\n"
        "CLFM,Base.esm,99999999,A,B,Other.esm,1\r\n";
    const auto preview = backend.invoke(
        "plugin.BatchChangeReferencingRecords", nlohmann::json::array({csv, "Patch.esp", false}));
    REQUIRE(preview.has_value());
    CHECK(preview->at("dryRun").get<bool>());
    REQUIRE(preview->at("entries").size() == 1);
    CHECK(preview->at("entries").at(0).at("from") == "000800:Base.esm");
    CHECK(preview->at("entries").at(0).at("to") == "000800:Other.esm");
    CHECK(preview->at("entries").at(0).at("ok").get<bool>());
    CHECK(preview->at("messages").size() == 1);
    CHECK(preview->at("skipped").get<std::size_t>() == 1);
    CHECK(preview->at("failed").get<std::size_t>() == 1);

    const std::string onlyBad =
        "Signature,OldMaster,OldFormID,OldEditorID,NewEditorID,NewMaster,NewFormID\r\n"
        "CLFM,Base.esm,99999999,A,B,Other.esm,1\r\n";
    const auto skippedOnly = backend.invoke(
        "plugin.BatchChangeReferencingRecords", nlohmann::json::array({onlyBad, "Patch.esp", false}));
    REQUIRE(skippedOnly.has_value());
    CHECK(skippedOnly->at("entries").empty());
    CHECK(skippedOnly->at("skipped").get<std::size_t>() == 1);
    CHECK(skippedOnly->at("failed").get<std::size_t>() == 1);

    const auto missing = backend.invoke(
        "plugin.BatchChangeReferencingRecords", nlohmann::json::array({"", "Patch.esp"}));
    REQUIRE_FALSE(missing.has_value());
}
