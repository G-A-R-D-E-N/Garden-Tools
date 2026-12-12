#include "../helpers/TempRoot.hpp"
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/plugin/IPluginBackend.hpp>
#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "plugin_bytes.hpp"

namespace {

using Bytes = std::vector<std::byte>;
using Subrecords = std::vector<std::pair<std::string, Bytes>>;

constexpr std::uint32_t k_human = 0x800;
constexpr std::uint32_t k_addon = 0x801;
constexpr std::uint32_t k_armor = 0x802;
constexpr std::uint32_t k_mutant = 0x803;
constexpr std::uint32_t k_npc = 0x804;

Bytes text(std::string_view value) {
    Bytes out;
    for (const auto ch : value) out.push_back(std::byte{static_cast<unsigned char>(ch)});
    out.push_back(std::byte{0});
    return out;
}

Bytes u32s(std::initializer_list<std::uint32_t> values) {
    fo4::test::ByteWriter out;
    for (const auto value : values) out.u32(value);
    return out.bytes;
}

void record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t formId, const Subrecords& fields) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const auto header = fo4::test::begin_record(out, signature, 0, formId, 131);
    for (const auto& [name, data] : fields) fo4::test::write_subrecord(out, name, data);
    fo4::test::end_record(out, header);
    fo4::test::end_group(out, group);
}

Bytes pluginBytes() {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(5);
    hedr.u32(0x805);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto race = fo4::test::begin_group(out, "RACE", 0);
    for (const auto& [formId, editorId] : {std::pair{k_human, "HumanRace"}, std::pair{k_mutant, "SuperMutantRace"}}) {
        const auto header = fo4::test::begin_record(out, "RACE", 0, formId, 131);
        fo4::test::write_subrecord(out, "EDID", text(editorId));
        fo4::test::end_record(out, header);
    }
    fo4::test::end_group(out, race);
    record(out, "ARMA", k_addon, {{"EDID", text("TestBodyAA")}, {"BOD2", u32s({0x8, 0})}, {"RNAM", u32s({k_human})},
                                  {"MOD2", text("Armor\\Test\\BodyM.nif")}, {"MOD3", text("Armor\\Test\\BodyF.nif")},
                                  {"MODL", u32s({k_mutant})}});
    record(out, "ARMO", k_armor, {{"EDID", text("TestArmor")}, {"BOD2", u32s({0x8, 0})}, {"RNAM", u32s({k_human})},
                                  {"INDX", Bytes{std::byte{0}, std::byte{0}}}, {"MODL", u32s({k_addon})}});
    record(out, "NPC_", k_npc, {{"EDID", text("TestSettler")}, {"ACBS", u32s({0x1, 0, 0, 0, 0})},
                                {"RNAM", u32s({k_human})}, {"WNAM", u32s({k_armor})}});
    return out.bytes;
}

std::string key(std::uint32_t formId) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%06X", formId);
    return std::string(buffer) + ":Patch.esp";
}

}  // namespace

// Detects: get_form_visual must pick the armor's own race by default, list every race its addons fit, and pick the female model when asked.
// Detects: an actor's visual ignoring the picked race and body, losing its own race or female flag, or dropping its skin's worn model.
TEST_CASE("Form visual lists an armor's addon races and its worn models by race and sex") {
    const fo4ide_test::TempRoot root("fo4ide_form_visual");
    const auto path = root.path() / "Patch.esp";
    const auto bytes = pluginBytes();
    {
        std::ofstream stream(path, std::ios::binary | std::ios::trunc);
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(stream.good());
    }
    fo4ide::plugin::RadiclePluginBackend backend;
    REQUIRE(backend.invoke("environment.LoadMo2",
                           nlohmann::json{{"plugins", nlohmann::json::array({{{"name", "Patch.esp"},
                                                                              {"path", path.string()},
                                                                              {"source", "FormVisualTest"},
                                                                              {"resolved", true}}})}})
                .has_value());
    const fo4ide::plugin::IPluginBackend& typed = backend;

    const auto worn = typed.getFormVisual(nlohmann::json::array({key(k_armor), "", ""}));
    REQUIRE(worn.has_value());
    CHECK((*worn)["kind"] == "ARMO");
    CHECK((*worn)["race"]["editorId"] == "HumanRace");
    REQUIRE((*worn)["races"].size() == 2);
    CHECK((*worn)["races"][1]["formKey"] == key(k_mutant));
    CHECK((*worn)["models"] == nlohmann::json::array({"armor\\test\\bodym.nif"}));

    const auto female = typed.getFormVisual(nlohmann::json::array({key(k_armor), key(k_mutant), "female"}));
    REQUIRE(female.has_value());
    CHECK((*female)["race"]["editorId"] == "SuperMutantRace");
    CHECK((*female)["models"] == nlohmann::json::array({"armor\\test\\bodyf.nif"}));

    const auto actor = typed.getFormVisual(nlohmann::json::array({key(k_npc), key(k_mutant), "male"}));
    REQUIRE(actor.has_value());
    CHECK((*actor)["kind"] == "NPC_");
    CHECK((*actor)["race"]["formKey"] == key(k_human));
    CHECK((*actor)["race"]["editorId"] == "HumanRace");
    CHECK((*actor)["female"] == true);
    CHECK((*actor)["races"] == nlohmann::json::array());
    CHECK((*actor)["models"] == nlohmann::json::array({"armor\\test\\bodyf.nif"}));
    REQUIRE((*actor)["stubs"].is_array());
    CHECK_FALSE((*actor)["stubs"].empty());
    for (const auto& stub : (*actor)["stubs"]) CHECK(stub.is_string());

    const auto wrong = typed.getFormVisual(nlohmann::json::array({key(k_human), "", ""}));
    REQUIRE_FALSE(wrong.has_value());
    CHECK(wrong.error().type == "WrongRecordType");
    const auto badSex = typed.getFormVisual(nlohmann::json::array({key(k_armor), "", "other"}));
    REQUIRE_FALSE(badSex.has_value());
    CHECK(badSex.error().type == "InvalidArgument");
}
