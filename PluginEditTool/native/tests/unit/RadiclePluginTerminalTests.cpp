#include <cstring>
#include "../helpers/TempRoot.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4/localization/strings.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using Pieces = std::vector<std::pair<std::string, Bytes>>;

constexpr std::string_view k_termKey = "000800:Patch.esp";
constexpr std::string_view k_miscKey = "000801:Patch.esp";

std::filesystem::path tempRoot() {
    return std::filesystem::temp_directory_path() / ("fo4ide_terminal_" + fo4ide_test::uniqueTempName());
}

struct Cleanup {
    std::filesystem::path root;
    ~Cleanup() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

void writeBytes(const std::filesystem::path& path, const Bytes& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream.good());
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    REQUIRE(stream.good());
}

Bytes rawBytes(std::string_view text) {
    Bytes bytes;
    for (const auto ch : text) bytes.push_back(std::byte{static_cast<unsigned char>(ch)});
    return bytes;
}

Bytes zbytes(std::string_view text) {
    auto bytes = rawBytes(text);
    bytes.push_back(std::byte{0});
    return bytes;
}

Bytes u32Bytes(std::uint32_t value) {
    fo4::test::ByteWriter out;
    out.u32(value);
    return out.bytes;
}

Bytes pluginBytes(std::uint32_t tes4Flags, const Pieces& term) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", tes4Flags, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(2);
    hedr.u32(0x802);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);

    const auto termGroup = fo4::test::begin_group(out, "TERM", 0);
    const auto termRecord = fo4::test::begin_record(out, "TERM", 0, 0x00000800, 131);
    for (const auto& [name, data] : term) fo4::test::write_subrecord(out, name, data);
    fo4::test::end_record(out, termRecord);
    fo4::test::end_group(out, termGroup);

    const auto miscGroup = fo4::test::begin_group(out, "MISC", 0);
    const auto miscRecord = fo4::test::begin_record(out, "MISC", 0, 0x00000801, 131);
    fo4::test::end_record(out, miscRecord);
    fo4::test::end_group(out, miscGroup);
    return out.bytes;
}

Bytes u16Bytes(std::uint16_t value) {
    fo4::test::ByteWriter out;
    out.u16(value);
    return out.bytes;
}

Bytes conditionBytes(std::uint16_t function) {
    Bytes bytes(32);
    bytes[8] = std::byte{static_cast<unsigned char>(function & 0xFF)};
    bytes[9] = std::byte{static_cast<unsigned char>(function >> 8)};
    return bytes;
}

Pieces oldTerminal(bool localized = false) {
    return {{"EDID", zbytes("TestTerminal")},
            {"WNAM", localized ? u32Bytes(50) : zbytes("Welcome")},
            {"BSIZ", u32Bytes(1)},
            {"BTXT", localized ? u32Bytes(60) : zbytes("Old body")},
            {"CTDA", conditionBytes(1)},
            {"ISIZ", u32Bytes(1)},
            {"ITXT", localized ? u32Bytes(61) : zbytes("Old item")},
            {"ANAM", Bytes{std::byte{4}}},
            {"ITID", u16Bytes(1)},
            {"CTDA", conditionBytes(2)}};
}

void load(fo4ide::plugin::RadiclePluginBackend& backend, const std::filesystem::path& path) {
    const auto result = backend.invoke(
        "environment.LoadMo2",
        nlohmann::json{{"plugins", nlohmann::json::array({{{"name", "Patch.esp"},
                                                            {"path", path.string()},
                                                            {"source", "TerminalTest"},
                                                            {"resolved", true}}})}});
    REQUIRE(result.has_value());
}

void save(fo4ide::plugin::RadiclePluginBackend& backend) {
    REQUIRE(backend.invoke("backend.SavePlugin", nlohmann::json::array({"Patch.esp"})).has_value());
}

std::vector<std::string> signaturesOf(const std::filesystem::path& path) {
    const auto plugin = fo4::read_plugin_file(path);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_termKey));
    REQUIRE(record != nullptr);
    std::vector<std::string> out;
    for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
    return out;
}

std::vector<Bytes> payloadsOf(const std::filesystem::path& path, std::string_view signature) {
    const auto plugin = fo4::read_plugin_file(path);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_termKey));
    REQUIRE(record != nullptr);
    std::vector<Bytes> out;
    for (const auto& subrecord : record->subrecords) {
        if (subrecord.signature.to_string() == signature) out.push_back(subrecord.data);
    }
    return out;
}

std::uint32_t wordOf(const Bytes& data) {
    REQUIRE(data.size() >= 4);
    std::uint32_t value = 0;
    std::memcpy(&value, data.data(), sizeof(value));
    return value;
}

nlohmann::json getEntries(fo4ide::plugin::RadiclePluginBackend& backend, std::string_view record = k_termKey) {
    fo4ide::plugin::IPluginBackend& typed = backend;
    const auto result = typed.getTerminalEntries(nlohmann::json::array({"Patch.esp", std::string(record)}));
    INFO((result.has_value() ? std::string{} : result.error().type + ": " + result.error().message));
    REQUIRE(result.has_value());
    return *result;
}

fo4ide::Result<nlohmann::json> setEntries(fo4ide::plugin::RadiclePluginBackend& backend, std::string_view record,
                                          const nlohmann::json& entries) {
    fo4ide::plugin::IPluginBackend& typed = backend;
    return typed.setTerminalEntries(nlohmann::json::array({"Patch.esp", std::string(record), entries}));
}

std::string errorType(const fo4ide::Result<nlohmann::json>& result) {
    REQUIRE_FALSE(result.has_value());
    return result.error().type;
}

}  // namespace

TEST_CASE("Native terminal entries read and rewrite body texts and menu items with a saved round trip") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "Patch.esp";
    writeBytes(path, pluginBytes(0u, oldTerminal()));

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto before = getEntries(backend);
    CHECK(before.at("localized") == false);
    CHECK(before.at("header").is_null());
    CHECK(before.at("welcome").at("text") == "Welcome");
    REQUIRE(before.at("body").size() == 1u);
    CHECK(before.at("body")[0].at("text").at("text") == "Old body");
    CHECK(before.at("body")[0].at("conditions") == 1);
    REQUIRE(before.at("items").size() == 1u);
    CHECK(before.at("items")[0].at("text").at("text") == "Old item");
    CHECK(before.at("items")[0].at("type") == 4);
    CHECK(before.at("items")[0].at("id") == 1);
    CHECK(before.at("items")[0].at("submenu").is_null());
    CHECK(before.at("items")[0].at("conditions") == 1);
    CHECK(before.at("fragmentScript").is_null());
    CHECK(before.at("fragments").empty());

    const nlohmann::json entries = {
        {"header", "Head"},
        {"welcome", {{"text", "Hi"}}},
        {"body", nlohmann::json::array({{{"text", "New first"}}, {{"text", "Kept"}, {"from", 0}}})},
        {"items", nlohmann::json::array({{{"text", "Go"},
                                          {"response", "Going"},
                                          {"type", 5},
                                          {"id", 2},
                                          {"image", "img.dds"},
                                          {"submenu", std::string(k_termKey)},
                                          {"from", 0}}})}};
    const auto written = setEntries(backend, k_termKey, entries.dump());
    INFO((written.has_value() ? std::string{} : written.error().type + ": " + written.error().message));
    REQUIRE(written.has_value());
    CHECK(signaturesOf(path).size() == 10u);

    save(backend);
    CHECK(signaturesOf(path) == std::vector<std::string>{"EDID", "NAM0", "WNAM", "BSIZ", "BTXT", "BTXT", "CTDA", "ISIZ",
                                                          "ITXT", "RNAM", "ANAM", "ITID", "VNAM", "TNAM", "CTDA"});
    CHECK(payloadsOf(path, "BTXT") == std::vector<Bytes>{zbytes("New first"), zbytes("Kept")});
    CHECK(wordOf(payloadsOf(path, "BSIZ").at(0)) == 2u);
    CHECK(wordOf(payloadsOf(path, "TNAM").at(0)) == 0x800u);

    const auto after = getEntries(backend);
    CHECK(after.at("header").at("text") == "Head");
    CHECK(after.at("body")[0].at("conditions") == 0);
    CHECK(after.at("body")[1].at("conditions") == 1);
    CHECK(after.at("items")[0].at("response").at("text") == "Going");
    CHECK(after.at("items")[0].at("image") == "img.dds");
    CHECK_FALSE(after.at("items")[0].at("submenu").is_null());
    CHECK(after.at("items")[0].at("conditions") == 1);
}

TEST_CASE("Native terminal entries keep string ids and add new strings in a localized plugin") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "Patch.esp";
    writeBytes(path, pluginBytes(fo4::RecordFlags::localized, oldTerminal(true)));
    std::filesystem::create_directories(root / "Strings");
    fo4::localization::write_string_table_file(
        {fo4::localization::StringTableKind::strings,
         {{50, rawBytes("Welcome")}, {60, rawBytes("Body")}, {61, rawBytes("Item")}, {100, rawBytes("Other")}}},
        root / "Strings" / "Patch_en.STRINGS");
    fo4::localization::write_string_table_file({fo4::localization::StringTableKind::dlstrings, {}},
                                               root / "Strings" / "Patch_en.DLSTRINGS");
    fo4::localization::write_string_table_file({fo4::localization::StringTableKind::ilstrings, {}},
                                               root / "Strings" / "Patch_en.ILSTRINGS");

    fo4ide::plugin::RadiclePluginBackend backend;
    backend.testSetJournalRoot(root / "journal");
    load(backend, path);

    const auto before = getEntries(backend);
    CHECK(before.at("localized") == true);
    CHECK(before.at("welcome").at("id") == 50);
    CHECK(before.at("welcome").at("text") == "Welcome");
    CHECK(before.at("body")[0].at("text").at("text") == "Body");

    const nlohmann::json entries = {
        {"welcome", {{"id", 50}}},
        {"body", nlohmann::json::array({{{"text", {{"id", 60}}}, {"from", 0}}, {{"text", "Added"}}})},
        {"items", nlohmann::json::array({{{"text", {{"id", 61}}}, {"type", 4}, {"id", 1}, {"from", 0}}})}};
    const auto written = setEntries(backend, k_termKey, entries);
    INFO((written.has_value() ? std::string{} : written.error().type + ": " + written.error().message));
    REQUIRE(written.has_value());
    save(backend);

    const auto btxt = payloadsOf(path, "BTXT");
    REQUIRE(btxt.size() == 2u);
    CHECK(wordOf(btxt[0]) == 60u);
    const auto added = wordOf(btxt[1]);
    CHECK(added > 100u);
    const auto table = fo4::localization::read_string_table_file(root / "Strings" / "Patch_en.STRINGS",
                                                                 fo4::localization::StringTableKind::strings);
    const auto* entry = fo4::localization::find_string(table, added);
    REQUIRE(entry != nullptr);
    CHECK(std::string(reinterpret_cast<const char*>(entry->text.data()), entry->text.size()) == "Added");
    CHECK(fo4::localization::find_string(table, 100) != nullptr);
    CHECK(wordOf(payloadsOf(path, "WNAM").at(0)) == 50u);
}

TEST_CASE("Native terminal entries refuse invalid input and other record types") {
    const auto root = tempRoot();
    Cleanup cleanup{root};
    const auto path = root / "Patch.esp";
    writeBytes(path, pluginBytes(0u, oldTerminal()));

    fo4ide::plugin::RadiclePluginBackend backend;
    load(backend, path);

    const auto item = [](nlohmann::json extra) {
        nlohmann::json value = {{"text", "Go"}};
        value.update(extra);
        return nlohmann::json{{"items", nlohmann::json::array({value})}};
    };
    CHECK(errorType(setEntries(backend, k_termKey, "not json")) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json::array())) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json{{"body", "x"}})) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json{{"body", nlohmann::json::array({""})}})) ==
          "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json{{"body", nlohmann::json::array({{{"text", "a"}, {"from", 3}}})}})) ==
          "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json{{"welcome", {{"id", 5}}}})) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, item({{"type", 256}, {"id", 1}}))) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, item({{"type", 4}, {"id", 70000}}))) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, item({{"type", 4}}))) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, item({{"id", 1}}))) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, item({{"type", 4}, {"id", 1}, {"submenu", "000900:Other.esp"}}))) == "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_termKey, nlohmann::json{{"items", nlohmann::json::array({{{"type", 1}}})}})) ==
          "InvalidTerminalEntries");
    CHECK(errorType(setEntries(backend, k_miscKey, nlohmann::json::object())) == "WrongRecordType");
    CHECK(errorType(setEntries(backend, "000999:Patch.esp", nlohmann::json::object())) == "RecordNotFound");

    save(backend);
    CHECK(signaturesOf(path) == std::vector<std::string>{"EDID", "WNAM", "BSIZ", "BTXT", "CTDA", "ISIZ", "ITXT", "ANAM",
                                                          "ITID", "CTDA"});
}
