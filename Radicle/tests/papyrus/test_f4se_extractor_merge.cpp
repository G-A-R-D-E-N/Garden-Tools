#include <gtest/gtest.h>
#include "fo4/f4se/type_map.hpp"
#include <string>
#include <vector>

namespace test_f4se_extractor {
namespace {

using fo4::f4se::CppScanner;
using fo4::f4se::F4SEModuleSchema;
using fo4::f4se::RegistrationExtractor;

RegistrationExtractor extractor;

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

std::size_t countOf(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        count++;
        pos += needle.size();
    }
    return count;
}

}

TEST(F4seExtractor, TheCompactStyleIsRecovered) {
    const auto schema = extractor.extract(R"(
        void papyrusActor::RegisterFuncs(VirtualMachine* vm)
        {
            vm->RegisterFunction(
                new NativeFunction2<Actor, WornItem, UInt32, bool>("GetWornItem", "Actor", papyrusActor::GetWornItem, vm));
        }
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    const auto& fn = schema.natives[0];
    EXPECT_TRUE(fn.functionName == "GetWornItem");
    EXPECT_TRUE(fn.papyrusClass == "Actor");
    EXPECT_TRUE(fn.cppBaseType == "Actor");
    EXPECT_TRUE(fn.cppFunctionName == "papyrusActor::GetWornItem");
    EXPECT_TRUE(fn.arity() == 2);
    EXPECT_FALSE(fn.isGlobal());
    EXPECT_FALSE(fn.isLatent);
}

TEST(F4seExtractor, TheSpacedStyleWithAStaticTagIsRecovered) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(
            new NativeFunction0 <StaticFunctionTag, TESObjectREFR*>("GetCurrentConsoleRef", "Game", papyrusGame::GetCurrentConsoleRef, vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    const auto& fn = schema.natives[0];
    EXPECT_TRUE(fn.functionName == "GetCurrentConsoleRef");
    EXPECT_TRUE(fn.isGlobal());
    EXPECT_TRUE(fn.returnType.toString() == "ObjectReference");
    EXPECT_TRUE(fn.arity() == 0);
}

TEST(F4seExtractor, ARegistrationSplitAcrossLinesIsRecovered) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(
            new NativeFunction1<
                TESForm,
                bool,
                BGSKeyword*
            >(
                "HasKeyword",
                "Form",
                papyrusForm::HasKeyword,
                vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].functionName == "HasKeyword");
}

TEST(F4seExtractor, ANestedTemplateArgumentIsSplitCorrectly) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction1<Actor, VMArray<BGSMod::Attachment::Mod*>, UInt32>("GetWornItemMods", "Actor", papyrusActor::GetWornItemMods, vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    const auto& fn = schema.natives[0];
    EXPECT_TRUE(fn.returnType.toString() == "ObjectMod[]");
    EXPECT_TRUE(fn.arity() == 1);
    EXPECT_TRUE(fn.parameters[0].type.toString() == "int");
}

TEST(F4seExtractor, AScopedCppTypeSurvivesIntact) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction0<BGSMod::Attachment::Mod, BSFixedString>("GetName", "ObjectMod", papyrusObjectMod::GetName, vm));
    )");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].cppBaseType == "BGSMod::Attachment::Mod");
}

TEST(F4seExtractor, APointerWithASpaceBeforeTheStarIsRecovered) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, TESObjectMISC *>("Get", "Thing", papyrusThing::Get, vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].returnType.toString() == "MiscObject");
}

TEST(F4seExtractor, ALatentRegistrationIsMarkedLatent) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new LatentNativeFunction3<StaticFunctionTag, bool, BSFixedString, BSFixedString, VMVariable>("Set", "UI", papyrusUI::Set, vm));
    )");
    ASSERT_TRUE(schema.natives.size() == 1);
    const auto& fn = schema.natives[0];
    EXPECT_TRUE(fn.isLatent);
    EXPECT_TRUE(fn.arity() == 3);
}

TEST(F4seExtractor, ANoWaitFlagLandsOnTheFunctionItNames) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction0<TESObjectREFR, void>("AttachWire", "ObjectReference", papyrusObjectReference::AttachWire, vm));
        vm->RegisterFunction(new NativeFunction0<TESObjectREFR, void>("Other", "ObjectReference", papyrusObjectReference::Other, vm));
        vm->SetFunctionFlags("ObjectReference", "AttachWire", IFunction::kFunctionFlag_NoWait);
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 2);
    bool attachNoWait = false;
    bool otherNoWait = false;
    for (const auto& native : schema.natives) {
        if (native.functionName == "AttachWire") attachNoWait = native.noWait;
        if (native.functionName == "Other") otherNoWait = native.noWait;
    }
    EXPECT_TRUE(attachNoWait);
    EXPECT_FALSE(otherNoWait);
}

TEST(F4seExtractor, AFlagNamingAnUnregisteredFunctionIsReportedRatherThanIgnored) {
    const auto schema = extractor.extract(R"(
        vm->SetFunctionFlags("ObjectReference", "NotHere", IFunction::kFunctionFlag_NoWait);
    )");
    ASSERT_TRUE(schema.problems.size() == 1);
    EXPECT_TRUE(contains(schema.problems[0], "does not register"));
}

TEST(F4seExtractor, AStructDeclarationIsRecoveredWithItsOwningScript) {
    const struct {
        const char* source;
        const char* name;
        const char* owner;
    } cases[] = {
        {"DECLARE_STRUCT(WornItem, \"Actor\")", "WornItem", "Actor"},
        {"\tDECLARE_STRUCT(Owner, \"InstanceData\")", "Owner", "InstanceData"},
        {"DECLARE_STRUCT(RemapData, \"MatSwap\");", "RemapData", "MatSwap"},
    };
    for (const auto& entry : cases) {
        const auto schema = extractor.extract(entry.source);
        ASSERT_TRUE(schema.structs.size() == 1);
        EXPECT_TRUE(schema.structs[0].name == entry.name);
        EXPECT_TRUE(schema.structs[0].ownerScript == entry.owner);
        EXPECT_TRUE(schema.structs[0].vmTypeName() == std::string(entry.owner) + "#" + entry.name);
    }
}

TEST(F4seExtractor, ALineCommentedRegistrationIsNotRecovered) {
    const auto schema = extractor.extract(
        "// vm->RegisterFunction(new NativeFunction0<Actor, bool>(\"Ghost\", \"Actor\", "
        "papyrusActor::Ghost, vm));\n"
        "vm->RegisterFunction(new NativeFunction0<Actor, bool>(\"Real\", \"Actor\", "
        "papyrusActor::Real, vm));\n");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].functionName == "Real");
}

TEST(F4seExtractor, ABlockCommentedRegistrationIsNotRecovered) {
    const auto schema = extractor.extract(
        "/*\n"
        "vm->RegisterFunction(new NativeFunction0<Actor, bool>(\"Ghost\", \"Actor\", "
        "papyrusActor::Ghost, vm));\n"
        "*/\n"
        "vm->RegisterFunction(new NativeFunction0<Actor, bool>(\"Real\", \"Actor\", "
        "papyrusActor::Real, vm));\n");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].functionName == "Real");
}

TEST(F4seExtractor, ARegistrationNamedInsideAStringLiteralIsNotRecovered) {
    const auto schema = extractor.extract(
        "const char * help = \"new NativeFunction0<Actor, bool>(\\\"Fake\\\", \\\"Actor\\\", f, "
        "vm)\";\n");
    EXPECT_TRUE(schema.natives.empty());
}

TEST(F4seExtractor, AnArityThatDisagreesWithItsTypeNameIsRefused) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction2<Actor, bool, UInt32>("Wrong", "Actor", papyrusActor::Wrong, vm));
    )");
    EXPECT_TRUE(schema.natives.empty());
    ASSERT_TRUE(schema.problems.size() == 1);
    EXPECT_TRUE(contains(schema.problems[0], "carries 1 parameter types"));
}

TEST(F4seExtractor, ARecoveredBindingCarriesTheLineItCameFrom) {
    const auto schema = extractor.extract(
        "// one\n"
        "// two\n"
        "vm->RegisterFunction(new NativeFunction0<Actor, bool>(\"Third\", \"Actor\", "
        "papyrusActor::Third, vm));\n");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].sourceLine == 3);
}

TEST(F4seExtractor, BlankingCommentsPreservesEveryOffset) {
    const auto source = std::string("a /* two */ b\n") + "// tail\nc";
    const auto blanked = CppScanner::blankComments(source);
    EXPECT_TRUE(blanked.size() == source.size());
    EXPECT_TRUE(countOf(blanked, "\n") == 2);
    EXPECT_TRUE(blanked.rfind("a ", 0) == 0);
    EXPECT_TRUE(contains(blanked, "b"));
    EXPECT_TRUE(blanked.back() == 'c');
    EXPECT_FALSE(contains(blanked, "two"));
    EXPECT_FALSE(contains(blanked, "tail"));
}

TEST(F4seExtractor, AStructTheSameFileDeclaresIsMappedInSignatures) {
    const auto schema = extractor.extract(R"(
        DECLARE_STRUCT(WornItem, "Actor")
        vm->RegisterFunction(new NativeFunction2<Actor, WornItem, UInt32, bool>("GetWornItem", "Actor", papyrusActor::GetWornItem, vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].returnType.toString() == "WornItem");
}

TEST(F4seExtractor, AStructDeclaredInAnotherTranslationUnitIsMapped) {
    const auto schema = extractor.extract(R"(
        DECLARE_EXTERN_STRUCT(Owner)
        vm->RegisterFunction(new NativeFunction1<StaticFunctionTag, float, Owner>("GetAttackDamage", "InstanceData", papyrusInstanceData::GetAttackDamage, vm));
    )");
    EXPECT_TRUE(schema.problems.empty());
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].parameters[0].type.toString() == "Owner");
    EXPECT_TRUE(schema.structs.empty());
}

TEST(F4seExtractor, AStructNameSuppliedByTheCallerIsMapped) {
    const auto schema = extractor.extract(
        R"(
        vm->RegisterFunction(new NativeFunction0<StaticFunctionTag, VMArray<PluginInfo>>("GetInstalledPlugins", "Game", papyrusGame::GetInstalledPlugins, vm));
        )",
        "", {"PluginInfo"});
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].returnType.toString() == "PluginInfo[]");
}

TEST(F4seExtractor, AnUnmappedTypeIsKeptAndMarkedRatherThanDropped) {
    const auto schema = extractor.extract(R"(
        vm->RegisterFunction(new NativeFunction1<Actor, bool, TESObjectTREE*>("Odd", "Actor", papyrusActor::Odd, vm));
    )");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].parameters[0].type.name == RegistrationExtractor::kUnknownTypeName);
}

TEST(F4seExtractor, ALessThanThatIsAComparisonDoesNotSwallowTheFile) {
    const auto schema = extractor.extract(R"(
        if (a < b) { doThing(); }
        vm->RegisterFunction(new NativeFunction0<Actor, bool>("Real", "Actor", papyrusActor::Real, vm));
    )");
    ASSERT_TRUE(schema.natives.size() == 1);
    EXPECT_TRUE(schema.natives[0].functionName == "Real");
}
} // namespace test_f4se_extractor

namespace test_f4se_region_merge {
namespace {

using fo4::f4se::F4SEEmitOptions;
using fo4::f4se::F4SEEmitter;
using fo4::f4se::F4SETypeMap;
using fo4::f4se::ModuleBinding;
using fo4::f4se::NativeBinding;
using fo4::f4se::PapyrusTypeText;
using fo4::f4se::PluginBinding;
using fo4::f4se::RegionMerge;

std::string generated(const std::string& name, const std::string& stub = "\t\tSTUB;") {
    std::string text;
    text += "void " + name + "(StaticFunctionTag * base)\n";
    text += "{\n";
    text += "\t\t" + RegionMerge::begin(name) + "\n";
    text += stub + "\n";
    text += "\t\t" + RegionMerge::end(name) + "\n";
    text += "}\n";
    return text;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

std::string trim(std::string value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) {
        value.erase(value.begin());
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) {
        value.pop_back();
    }
    return value;
}

}

TEST(F4seRegionMerge, NewBodyMarkersArePreprocessorDirectives) {
    EXPECT_TRUE(RegionMerge::begin("Alpha") == "#pragma region FO4IDE_BODY Alpha");
    EXPECT_TRUE(RegionMerge::end("Alpha") == "#pragma endregion FO4IDE_BODY Alpha");
}

TEST(F4seRegionMerge, ALegacyCommentMarkedBodySurvivesRegeneration) {
    const std::string previous =
        "void Alpha(StaticFunctionTag * base)\n{\n\t\t// >>> body: Alpha\n\t\tkept();\n\t\t"
        "// <<< body: Alpha\n}\n";
    const auto merged = RegionMerge::merge(generated("Alpha"), previous);
    EXPECT_TRUE(contains(merged, "kept();"));
}

TEST(F4seRegionMerge, AFirstEmitWithNoPreviousFileIsUnchanged) {
    const auto text = generated("Alpha");
    const auto normalized = [](std::string s) {
        std::string out;
        for (std::size_t i = 0; i < s.size(); i++) {
            if (s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n') continue;
            out.push_back(s[i]);
        }
        return out;
    };
    EXPECT_TRUE(RegionMerge::merge(text, "") == normalized(text));
}

TEST(F4seRegionMerge, AHandWrittenBodySurvivesRegeneration) {
    const auto previous = generated("Alpha", "\t\treturn DoTheRealThing();");
    const auto merged = RegionMerge::merge(generated("Alpha"), previous);
    EXPECT_TRUE(contains(merged, "return DoTheRealThing();"));
    EXPECT_FALSE(contains(merged, "STUB;"));
}

TEST(F4seRegionMerge, EverythingOutsideARegionIsMachineOwnedAndOverwritten) {
    const std::string previous =
        "void Alpha(int oldSignature)\n{\n\t\t" + RegionMerge::begin("Alpha") +
        "\n\t\tkept();\n\t\t" + RegionMerge::end("Alpha") + "\n}\n// a stale trailing comment\n";
    const auto merged = RegionMerge::merge(generated("Alpha"), previous);
    EXPECT_TRUE(contains(merged, "kept();"));
    EXPECT_FALSE(contains(merged, "a stale trailing comment"));
    EXPECT_FALSE(contains(merged, "oldSignature"));
}

TEST(F4seRegionMerge, AChangedSignatureKeepsTheBodyAndGainsABanner) {
    const std::string previous =
        "void Alpha(StaticFunctionTag * base, int extra)\n{\n\t\t" +
        RegionMerge::begin("Alpha") + "\n\t\tkept();\n\t\t" + RegionMerge::end("Alpha") + "\n}\n";
    const auto merged = RegionMerge::merge(generated("Alpha"), previous);
    EXPECT_TRUE(contains(merged, "kept();"));
    EXPECT_TRUE(contains(merged, "preserved body signature changed"));
}

TEST(F4seRegionMerge, AnUnchangedSignatureGetsNoBanner) {
    const auto previous = generated("Alpha", "\t\tkept();");
    const auto merged = RegionMerge::merge(generated("Alpha"), previous);
    EXPECT_TRUE(contains(merged, "kept();"));
    EXPECT_FALSE(contains(merged, "preserved body signature changed"));
    EXPECT_FALSE(contains(merged, RegionMerge::signatureChangedBanner()));
}

TEST(F4seRegionMerge, SeveralRegionsAreMatchedByNameNotByOrder) {
    const auto previous = generated("Alpha", "\t\talphaBody();") + "\n" +
                          generated("Beta", "\t\tbetaBody();");
    const auto regenerated = generated("Beta") + "\n" + generated("Alpha");
    const auto merged = RegionMerge::merge(regenerated, previous);
    EXPECT_TRUE(contains(merged, "alphaBody();"));
    EXPECT_TRUE(contains(merged, "betaBody();"));
    EXPECT_TRUE(merged.find("betaBody();") < merged.find("alphaBody();"));
}

TEST(F4seRegionMerge, ABodyWhoseFunctionIsGoneIsReportedRatherThanSilentlyDropped) {
    const auto previous = generated("Alpha", "\t\tkept();") + "\n" +
                          generated("Removed", "\t\torphan();");
    const auto orphans = RegionMerge::orphaned(generated("Alpha"), previous);
    ASSERT_TRUE(orphans.size() == 1);
    EXPECT_TRUE(orphans[0] == "Removed");
}

TEST(F4seRegionMerge, ANewFunctionAddedSinceTheLastEmitKeepsItsStub) {
    const auto previous = generated("Alpha", "\t\tkept();");
    const auto merged = RegionMerge::merge(generated("Alpha") + "\n" + generated("Fresh"),
                                           previous);
    EXPECT_TRUE(contains(merged, "kept();"));
    EXPECT_TRUE(contains(merged, "STUB;"));
}

TEST(F4seRegionMerge, ReadingAFileRecoversEachRegionWithItsSignatureLine) {
    const auto regions = RegionMerge::read(generated("Alpha", "\t\tbody();"));
    ASSERT_TRUE(regions.find("Alpha") != regions.end());
    EXPECT_TRUE(trim(regions.at("Alpha").body) == "body();");
    EXPECT_TRUE(regions.at("Alpha").signatureLine == "void Alpha(StaticFunctionTag * base)");
}

TEST(F4seRegionMerge, AnEndMarkerWithNoBeginningIsIgnoredRatherThanPairedWrongly) {
    const std::string damaged = "\t\t" + RegionMerge::end("Alpha") + "\n\t\tloose();\n";
    EXPECT_TRUE(RegionMerge::read(damaged).empty());
}

TEST(F4seRegionMerge, WindowsLineEndingsInThePreviousFileDoNotCorruptTheMerge) {
    auto previous = generated("Alpha", "\t\tkept();");
    std::string crlf;
    for (std::size_t i = 0; i < previous.size(); i++) {
        crlf.push_back(previous[i]);
        if (previous[i] == '\n') crlf.insert(crlf.size() - 1, 1, '\r');
    }
    const auto merged = RegionMerge::merge(generated("Alpha"), crlf);
    EXPECT_TRUE(contains(merged, "kept();"));
    EXPECT_FALSE(contains(merged, "\r"));
}

TEST(F4seRegionMerge, TheEmitterPreservesABodyWhenHandedThePreviousFile) {
    PluginBinding plugin;
    plugin.name = "Preserve";
    ModuleBinding module;
    module.name = "Util";
    module.scriptName = "PreserveUtil";
    NativeBinding answer;
    answer.functionName = "Answer";
    answer.papyrusClass = "PreserveUtil";
    answer.cppBaseType = F4SETypeMap::kStaticFunctionTag;
    answer.returnType = PapyrusTypeText{"int", false};
    answer.cppFunctionName = "Answer";
    module.natives.push_back(std::move(answer));
    plugin.modules.push_back(std::move(module));

    const F4SEEmitter emitter;
    const std::string path = "src/PapyrusPreserveUtil.cpp";

    const auto first = emitter.emit(plugin);
    ASSERT_TRUE(first.file(path) != nullptr);
    auto edited = first.file(path)->text;
    const auto marker = edited.find("return SInt32();");
    ASSERT_TRUE(marker != std::string::npos);
    edited.replace(marker, 15, "return 42;");

    F4SEEmitOptions options;
    options.existing[path] = edited;
    const auto second = emitter.emit(plugin, &options);

    ASSERT_TRUE(second.file(path) != nullptr);
    EXPECT_TRUE(contains(second.file(path)->text, "return 42;"));
    EXPECT_TRUE(second.orphanedBodies.empty());
}

TEST(F4seRegionMerge, TheEmitterReportsAnOrphanedBodyWhenANativeIsRemoved) {
    const auto makeNative = [](const std::string& name) {
        NativeBinding out;
        out.functionName = name;
        out.papyrusClass = "OrphanUtil";
        out.cppBaseType = F4SETypeMap::kStaticFunctionTag;
        out.cppFunctionName = name;
        return out;
    };

    PluginBinding withBoth;
    withBoth.name = "Orphan";
    ModuleBinding module;
    module.name = "Util";
    module.scriptName = "OrphanUtil";
    module.natives.push_back(makeNative("Kept"));
    module.natives.push_back(makeNative("Dropped"));
    withBoth.modules.push_back(std::move(module));

    PluginBinding withOne;
    withOne.name = "Orphan";
    ModuleBinding oneModule;
    oneModule.name = "Util";
    oneModule.scriptName = "OrphanUtil";
    oneModule.natives.push_back(makeNative("Kept"));
    withOne.modules.push_back(std::move(oneModule));

    const F4SEEmitter emitter;
    const std::string path = "src/PapyrusOrphanUtil.cpp";
    const auto previous = emitter.emit(withBoth);
    ASSERT_TRUE(previous.file(path) != nullptr);

    F4SEEmitOptions options;
    options.existing[path] = previous.file(path)->text;
    const auto result = emitter.emit(withOne, &options);

    ASSERT_TRUE(result.orphanedBodies.size() == 1);
    EXPECT_TRUE(contains(result.orphanedBodies[0], "Dropped"));
}
} // namespace test_f4se_region_merge

namespace test_f4se_cross_check {
namespace {

using fo4::f4se::CrossCheck;
using fo4::f4se::CrossCheckResult;
using fo4::f4se::F4SETypeMap;
using fo4::f4se::NativeBinding;
using fo4::f4se::NativeParameter;
using fo4::f4se::OracleNative;
using fo4::f4se::PapyrusTypeText;

PapyrusTypeText t(const std::string& written) {
    if (written.size() >= 2 && written.compare(written.size() - 2, 2, "[]") == 0) {
        return PapyrusTypeText{written.substr(0, written.size() - 2), true};
    }
    return PapyrusTypeText{written, false};
}

NativeBinding binding(std::string cls, std::string name, std::string ret = "None",
                      std::string cppBase = "TESForm",
                      const std::vector<std::string>& parameters = {}) {
    NativeBinding out;
    out.functionName = std::move(name);
    out.papyrusClass = std::move(cls);
    out.cppBaseType = std::move(cppBase);
    out.returnType = t(ret);
    for (std::size_t i = 0; i < parameters.size(); i++) {
        NativeParameter parameter;
        parameter.name = "a" + std::to_string(i);
        parameter.type = t(parameters[i]);
        out.parameters.push_back(std::move(parameter));
    }
    out.cppFunctionName = "papyrusX::" + out.functionName;
    return out;
}

OracleNative native(std::string cls, std::string name, std::string ret = "None",
                    bool global = false, const std::vector<std::string>& parameters = {}) {
    OracleNative out;
    out.script = std::move(cls);
    out.name = std::move(name);
    out.returnType = t(ret);
    out.isGlobal = global;
    for (const auto& parameter : parameters) out.parameterTypes.push_back(t(parameter));
    return out;
}

}

TEST(F4seCrossCheck, MatchingSignaturesAgree) {
    const auto result = CrossCheck::compare(
        {binding("Actor", "IsProtected", "bool")},
        {native("Actor", "IsProtected", "bool")});
    EXPECT_TRUE(result.agrees());
    EXPECT_TRUE(result.matched == 1);
}

TEST(F4seCrossCheck, AnOwnerQualifiedStructNameMatchesTheBareCppTypedef) {
    const auto result = CrossCheck::compare(
        {binding("ObjectReference", "ApplyMaterialSwap", "RemapData[]")},
        {native("ObjectReference", "ApplyMaterialSwap", "MatSwap:RemapData[]")});
    EXPECT_TRUE(result.mismatches.empty());
}

TEST(F4seCrossCheck, TwoDifferentQualifiedStructNamesStillDisagree) {
    const auto result = CrossCheck::compare(
        {binding("X", "F", "A:Thing")},
        {native("X", "F", "B:Thing")});
    ASSERT_TRUE(result.mismatches.size() == 1);
    EXPECT_TRUE(result.mismatches[0].what == "return");
}

TEST(F4seCrossCheck, ADifferingArityIsReportedAndStopsFurtherComparison) {
    const auto result = CrossCheck::compare(
        {binding("Actor", "F", "None", "TESForm", {"int"})},
        {native("Actor", "F")});
    ASSERT_TRUE(result.mismatches.size() == 1);
    EXPECT_TRUE(result.mismatches[0].what == "arity");
}

TEST(F4seCrossCheck, ADifferingParameterTypeIsReportedByPosition) {
    const auto result = CrossCheck::compare(
        {binding("Actor", "F", "None", "TESForm", {"int", "float"})},
        {native("Actor", "F", "None", false, {"int", "bool"})});
    ASSERT_TRUE(result.mismatches.size() == 1);
    EXPECT_TRUE(result.mismatches[0].what == "parameter 1");
}

TEST(F4seCrossCheck, ADifferingGlobalFlagIsReported) {
    const auto result = CrossCheck::compare(
        {binding("Game", "GetPlayer", "Actor", F4SETypeMap::kStaticFunctionTag)},
        {native("Game", "GetPlayer", "Actor")});
    ASSERT_TRUE(result.mismatches.size() == 1);
    EXPECT_TRUE(result.mismatches[0].what == "global");
}

TEST(F4seCrossCheck, ARegistrationWithNoDeclarationIsReportedAsCppOnly) {
    const auto result = CrossCheck::compare(
        {binding("F4SE", "TestInventoryFunc", "None", F4SETypeMap::kStaticFunctionTag,
                 {"ObjectReference"})},
        {native("F4SE", "GetVersion", "int", true)});
    ASSERT_TRUE(result.cppOnly.size() == 1);
    EXPECT_TRUE(result.cppOnly[0].functionName == "TestInventoryFunc");
    ASSERT_TRUE(result.pscOnly.size() == 1);
    EXPECT_TRUE(result.pscOnly[0].name == "GetVersion");
    EXPECT_FALSE(result.agrees());
}

TEST(F4seCrossCheck, LatencyAndNoWaitAreCountedButNeverCompared) {
    auto latent = binding("UI", "Set", "bool", F4SETypeMap::kStaticFunctionTag, {"string"});
    latent.isLatent = true;
    latent.noWait = true;

    const auto result = CrossCheck::compare(
        {latent},
        {native("UI", "Set", "bool", true, {"string"})});
    EXPECT_TRUE(result.mismatches.empty());
    EXPECT_TRUE(result.latentOnlyInCpp == 1);
    EXPECT_TRUE(result.noWaitOnlyInCpp == 1);
}

TEST(F4seCrossCheck, ClassAndFunctionNamesMatchCaseInsensitively) {
    const auto result = CrossCheck::compare(
        {binding("actor", "isprotected", "bool")},
        {native("Actor", "IsProtected", "bool")});
    EXPECT_TRUE(result.matched == 1);
    EXPECT_TRUE(result.agrees());
}
} // namespace test_f4se_cross_check
