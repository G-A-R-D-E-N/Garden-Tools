#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/FomodTarget.hpp>
#include <fo4ide/fomod/Fomod.hpp>
#include <fo4ide/fomod/Xml.hpp>

#include "../helpers/TempRoot.hpp"

namespace fs = std::filesystem;
using namespace fo4ide;

namespace {

const char* kModuleConfig = R"(<?xml version="1.0" encoding="UTF-8"?>
<config xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="http://qconsulting.ca/fo3/ModConfig5.0.xsd">
  <moduleName position="Left" colour="FF0000">Test &amp; Demo</moduleName>
  <moduleImage path="fomod/banner.png" showFade="true"/>
  <moduleDependencies operator="And">
    <fileDependency file="Base.esp" state="Active"/>
  </moduleDependencies>
  <requiredInstallFiles>
    <file source="Core.esp" destination="Core.esp" alwaysInstall="true"/>
    <folder source="Meshes" destination="Meshes" priority="2"/>
  </requiredInstallFiles>
  <installSteps order="Explicit">
    <installStep name="Style">
      <optionalFileGroups order="Explicit">
        <group name="Look" type="SelectExactlyOne">
          <plugins order="Explicit">
            <plugin name="Red">
              <description>Red look.
Second line.</description>
              <image path="fomod/red.png"/>
              <files><file source="Red.esp" destination="Red.esp"/></files>
              <conditionFlags><flag name="Look">Red</flag></conditionFlags>
              <typeDescriptor><type name="Recommended"/></typeDescriptor>
              <vendorNote kind="x">kept</vendorNote>
            </plugin>
            <plugin name="Blue">
              <description>Blue look.</description>
              <files><file source="Blue.esp" destination="Blue.esp"/></files>
              <conditionFlags><flag name="Look">Blue</flag></conditionFlags>
              <typeDescriptor>
                <dependencyType>
                  <defaultType name="Optional"/>
                  <patterns>
                    <pattern>
                      <dependencies operator="Or"><flagDependency flag="Look" value="Red"/></dependencies>
                      <type name="NotUsable"/>
                    </pattern>
                  </patterns>
                </dependencyType>
              </typeDescriptor>
            </plugin>
          </plugins>
        </group>
      </optionalFileGroups>
    </installStep>
  </installSteps>
  <conditionalFileInstalls>
    <patterns>
      <pattern>
        <dependencies operator="And"><flagDependency flag="Look" value="Red"/></dependencies>
        <files><file source="Extra.esp" destination="Extra.esp"/></files>
      </pattern>
    </patterns>
  </conditionalFileInstalls>
  <vendorBlock id="7"><child/></vendorBlock>
</config>
)";

void touch(const fs::path& path, const std::string& contents = "x") {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << contents;
}

void makeFixtureFiles(const fs::path& root) {
    for (const char* name : {"Core.esp", "Red.esp", "Blue.esp", "Extra.esp", "Meshes/a.nif", "fomod/banner.png", "fomod/red.png"}) {
        touch(root / name);
    }
}

bool hasFinding(const std::vector<fomod::Finding>& findings, const std::string& code) {
    for (const auto& finding : findings) {
        if (finding.code == code) return true;
    }
    return false;
}

class FakePlatform final : public platform::Services {
public:
    Result<fs::path> pickFile(const platform::FileDialogOptions&) override { return fs::path("picked"); }
    Result<fs::path> pickFolder(const platform::FileDialogOptions&) override { return fs::path("folder"); }
    Result<fs::path> pickSavePath(const platform::FileDialogOptions&) override { return fs::path("save"); }
    Result<void> openExternal(std::string_view) override { return {}; }
    Result<void> openFolder(const fs::path&) override { return {}; }
};

}

// Detects: the XML reader must decode entities, CDATA and nesting, or every installer read from disk is corrupted.
TEST_CASE("Xml parse decodes entities, CDATA and attributes") {
    const auto doc = fomod::xml::parse("<?xml version=\"1.0\" encoding=\"UTF-16\"?><a x=\"1&amp;2\"><b>t&lt;&#65;<![CDATA[<raw>]]></b><!-- c --><c/></a>");
    REQUIRE(doc.has_value());
    CHECK(doc->root.attributeOr("x") == "1&2");
    REQUIRE(doc->root.child("b") != nullptr);
    CHECK(doc->root.child("b")->text == "t<A<raw>");
    CHECK(doc->root.children.size() == 2U);
}

// Detects: a malformed or hostile ModuleConfig.xml must be rejected and nesting must stay limited.
TEST_CASE("Xml parse rejects malformed and over-deep input") {
    CHECK_FALSE(fomod::xml::parse("<a><b></a>").has_value());
    CHECK_FALSE(fomod::xml::parse("<a x=1/>").has_value());
    CHECK_FALSE(fomod::xml::parse("<a>&unknown;</a>").has_value());
    CHECK_FALSE(fomod::xml::parse("").has_value());
    std::string deep;
    for (int i = 0; i < 200; ++i) deep += "<a>";
    CHECK_FALSE(fomod::xml::parse(deep).has_value());
}

// Detects: a read-write cycle must keep structure, description line breaks and unknown vendor elements.
TEST_CASE("ModuleConfig round trip keeps structure and unknown elements") {
    auto first = fomod::parseModuleConfig(kModuleConfig);
    REQUIRE(first.has_value());
    CHECK(first->moduleName == "Test & Demo");
    CHECK(first->nameColour == "FF0000");
    REQUIRE(first->steps.size() == 1U);
    const auto& group = first->steps[0].groups[0];
    CHECK(group.type == "SelectExactlyOne");
    REQUIRE(group.plugins.size() == 2U);
    CHECK(group.plugins[0].description == "Red look.\nSecond line.");
    CHECK(group.plugins[0].extras.elements.size() == 1U);
    CHECK(group.plugins[1].typeDescriptor.dynamic);
    CHECK(group.plugins[1].typeDescriptor.patterns[0].when.op == "Or");
    CHECK(first->conditionalInstalls.size() == 1U);
    CHECK(first->extras.elements.size() == 1U);

    const auto text = fomod::writeModuleConfig(*first);
    auto second = fomod::parseModuleConfig(text);
    REQUIRE(second.has_value());
    CHECK(fomod::toJson(*first) == fomod::toJson(*second));
    CHECK(fomod::writeModuleConfig(*second) == text);
    CHECK(text.find("<vendorNote kind=\"x\">kept</vendorNote>") != std::string::npos);
    CHECK(text.find("<vendorBlock id=\"7\">") != std::string::npos);
    CHECK(text.find("Test &amp; Demo") != std::string::npos);
}

// Detects: a single-flag step condition must be written inside <visible>, which a schema-validating manager requires.
TEST_CASE("A single-flag condition is wrapped in its container element") {
    fomod::ModuleConfig config;
    config.moduleName = "T";
    fomod::Step step;
    step.name = "S";
    fomod::Dependency condition;
    condition.kind = "flag";
    condition.name = "mode";
    condition.value = "full";
    step.visible = condition;
    config.steps.push_back(step);
    const auto text = fomod::writeModuleConfig(config);
    CHECK(text.find("<visible operator=\"And\">") != std::string::npos);
    CHECK(text.find("<flagDependency flag=\"mode\" value=\"full\"/>") != std::string::npos);
    const auto parsed = fomod::parseModuleConfig(text);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->steps[0].visible.has_value());
    CHECK(parsed->steps[0].visible->kind == "group");
    CHECK(parsed->steps[0].visible->children.size() == 1U);
}

// Detects: a UTF-16 installer must be rewritten as UTF-16, as managers that expect the original encoding require.
TEST_CASE("UTF-16 files decode and re-encode") {
    fomod::Info info;
    info.name = "Caf\xC3\xA9 \xF0\x9F\x98\x80";
    info.version = "1.0";
    const auto bytes = fomod::encodeBytes(fomod::writeInfo(info, fomod::Encoding::Utf16), fomod::Encoding::Utf16);
    REQUIRE(bytes.size() > 2);
    CHECK(static_cast<unsigned char>(bytes[0]) == 0xFF);
    CHECK(static_cast<unsigned char>(bytes[1]) == 0xFE);
    const auto decoded = fomod::decodeBytes(bytes);
    REQUIRE(decoded.has_value());
    CHECK(decoded->encoding == fomod::Encoding::Utf16);
    const auto parsed = fomod::parseInfo(decoded->utf8);
    REQUIRE(parsed.has_value());
    CHECK(parsed->name == info.name);
}

// Detects: a path that leaves the mod folder must not resolve, and a wrong-case path must resolve on a case-sensitive disk.
TEST_CASE("resolveInFolder is case-insensitive and refuses escapes") {
    fo4ide_test::TempRoot root("fo4ide_fomod_test");
    touch(root.path() / "Textures" / "Sky.dds");
    CHECK(fomod::resolveInFolder(root.path(), "textures\\SKY.dds").has_value());
    CHECK_FALSE(fomod::resolveInFolder(root.path(), "textures/missing.dds").has_value());
    CHECK_FALSE(fomod::resolveInFolder(root.path(), "..\\outside.txt").has_value());
    CHECK_FALSE(fomod::resolveInFolder(root.path(), "C:\\Windows\\win.ini").has_value());
    CHECK(fomod::unsafeRelativePath("/abs").has_value());
}

// Detects: the validator must report missing files, bad group setup and inconsistent flags in one pass.
TEST_CASE("validateFomod reports path, group and flag problems") {
    fo4ide_test::TempRoot root("fo4ide_fomod_test");
    makeFixtureFiles(root.path());
    auto config = fomod::parseModuleConfig(kModuleConfig);
    REQUIRE(config.has_value());
    fomod::FomodDocument document;
    document.config = *config;

    SECTION("a clean document has no errors") {
        for (const auto& finding : fomod::validateFomod(document, root.path())) {
            INFO(finding.code << " " << finding.message);
            CHECK(finding.severity != "error");
        }
    }
    SECTION("missing files, images and unsafe paths are errors") {
        fs::remove(root.path() / "Red.esp");
        fs::remove(root.path() / "fomod" / "red.png");
        fomod::FileItem evil;
        evil.source = "..\\evil.esp";
        evil.destination = "x.esp";
        document.config->requiredFiles.push_back(evil);
        const auto findings = fomod::validateFomod(document, root.path());
        CHECK(hasFinding(findings, "file.missing"));
        CHECK(hasFinding(findings, "image.missing"));
        CHECK(hasFinding(findings, "path.unsafe"));
    }
    SECTION("exactly-one groups need options") {
        document.config->steps[0].groups[0].plugins.clear();
        CHECK(hasFinding(fomod::validateFomod(document, root.path()), "group.noOptions"));
    }
    SECTION("invalid group and option types are errors") {
        document.config->steps[0].groups[0].type = "SelectSome";
        document.config->steps[0].groups[0].plugins[0].typeDescriptor.type = "Maybe";
        const auto findings = fomod::validateFomod(document, root.path());
        CHECK(hasFinding(findings, "group.type.invalid"));
        CHECK(hasFinding(findings, "plugin.type.invalid"));
    }
    SECTION("flags: tested but never set, case mismatch, set but never tested") {
        document.config->conditionalInstalls[0].when.children[0].name = "Missing";
        document.config->steps[0].groups[0].plugins[0].flags.push_back({"Unused", "1"});
        auto findings = fomod::validateFomod(document, root.path());
        CHECK(hasFinding(findings, "flag.neverSet"));
        CHECK(hasFinding(findings, "flag.neverTested"));
        document.config->conditionalInstalls[0].when.children[0].name = "look";
        findings = fomod::validateFomod(document, root.path());
        CHECK(hasFinding(findings, "flag.caseMismatch"));
    }
    SECTION("a missing mod folder is one error") {
        const auto findings = fomod::validateFomod(document, root.path() / "nope");
        REQUIRE(findings.size() == 1U);
        CHECK(findings[0].severity == "error");
    }
}

// Detects: Write must back up an existing installer and must not write during a dry run.
TEST_CASE("FomodTarget reads, dry-runs and writes with a backup") {
    fo4ide_test::TempRoot root("fo4ide_fomod_test");
    makeFixtureFiles(root.path());
    touch(root.path() / "fomod" / "ModuleConfig.xml", kModuleConfig);
    FakePlatform platform;
    app::FomodTarget target(platform);
    const auto folder = root.string();

    const auto read = target.invoke("Read", nlohmann::json::array({folder}));
    REQUIRE(read.has_value());
    CHECK((*read)["moduleExists"] == true);
    CHECK((*read)["infoExists"] == false);
    auto document = (*read)["document"];
    REQUIRE(document["module"].is_object());
    CHECK(document["module"]["moduleName"] == "Test & Demo");

    document["info"] = {{"name", "Demo"}, {"version", "2.0"}};
    document["module"]["moduleName"] = "Renamed";

    const auto dry = target.invoke("Write", nlohmann::json::array({folder, document, true}));
    REQUIRE(dry.has_value());
    CHECK((*dry)["moduleXml"].get<std::string>().find("Renamed") != std::string::npos);
    CHECK_FALSE(fs::exists(root.path() / "fomod" / "info.xml"));

    const auto written = target.invoke("Write", nlohmann::json::array({folder, document, false}));
    REQUIRE(written.has_value());
    CHECK((*written)["written"].size() == 2U);
    CHECK(fs::exists(root.path() / "fomod" / "info.xml"));
    CHECK(fs::exists(root.path() / "fomod" / "ModuleConfig.xml.bak"));
    const auto again = target.invoke("Read", nlohmann::json::array({folder}));
    REQUIRE(again.has_value());
    CHECK((*again)["document"]["module"]["moduleName"] == "Renamed");
    CHECK((*again)["document"]["info"]["name"] == "Demo");
}

// Detects: ListDirectory and ReadImage must stay inside the mod folder and serve images only.
TEST_CASE("FomodTarget lists and previews only inside the mod folder") {
    fo4ide_test::TempRoot root("fo4ide_fomod_test");
    makeFixtureFiles(root.path());
    FakePlatform platform;
    app::FomodTarget target(platform);
    const auto folder = root.string();

    const auto listing = target.invoke("ListDirectory", nlohmann::json::array({folder, ""}));
    REQUIRE(listing.has_value());
    CHECK((*listing)["entries"][0]["isDirectory"] == true);
    CHECK_FALSE(target.invoke("ListDirectory", nlohmann::json::array({folder, "..\\"})).has_value());

    const auto image = target.invoke("ReadImage", nlohmann::json::array({folder, "fomod/banner.png"}));
    REQUIRE(image.has_value());
    CHECK((*image)["dataUri"].get<std::string>().starts_with("data:image/png;base64,"));
    CHECK_FALSE(target.invoke("ReadImage", nlohmann::json::array({folder, "Core.esp"})).has_value());
    CHECK_FALSE(target.invoke("ReadImage", nlohmann::json::array({folder, "..\\x.png"})).has_value());
    CHECK_FALSE(target.invoke("Read", nlohmann::json::array({"relative/path"})).has_value());
}

TEST_CASE("writeFomodFolder restores info.xml when the ModuleConfig write fails") {
    fo4ide_test::TempRoot root("fo4ide_fomod_test");
    const auto folder = root.path() / "fomod";
    touch(folder / "info.xml", "<fomod><Name>Old</Name></fomod>");
    fs::create_directories(folder / "ModuleConfig.xml");

    fomod::FomodDocument document;
    document.info = fomod::Info{};
    document.info->name = "New";
    document.config = fomod::ModuleConfig{};

    const auto result = fomod::writeFomodFolder(root.path(), document, false);
    CHECK_FALSE(result.has_value());
    std::ifstream stream(folder / "info.xml", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    CHECK(text == "<fomod><Name>Old</Name></fomod>");
}
