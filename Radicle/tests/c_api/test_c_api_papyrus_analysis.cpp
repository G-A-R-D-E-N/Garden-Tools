#include <fo4/c_api.h>
#include <fo4/c_api_papyrus_analysis.h>
#include <fo4/io/path_text.hpp>
#include <fo4/papyrus/code_generator.hpp>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using fo4::papyrus::AnalysisService;

namespace {

class ScratchRoot {
public:
  ScratchRoot()
      : path_(std::filesystem::temp_directory_path() /
              ("fo4re-analysis-c-api-" +
               std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
    std::filesystem::create_directories(path_);
  }

  ~ScratchRoot() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  std::string path() const { return path_.string(); }
  const std::filesystem::path& native_path() const { return path_; }

  std::string write(const std::string& relative, const std::string& content) const {
    const auto file = path_ / relative;
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << content;
    return file.string();
  }

private:
  std::filesystem::path path_;
};

std::string take_text(uint8_t* bytes, size_t size) {
  std::string text =
      bytes ? std::string(reinterpret_cast<const char*>(bytes), size) : std::string();
  radicle_free_bytes(bytes);
  return text;
}

const uint8_t* as_bytes(const std::string& text) {
  return reinterpret_cast<const uint8_t*>(text.data());
}

std::vector<const char*> pointers(const std::vector<std::string>& values) {
  std::vector<const char*> out;
  for (const auto& value : values) out.push_back(value.c_str());
  return out;
}

std::string check_export(const std::string& source, bool semantic,
                         const std::vector<std::string>& base_imports = {}) {
  const auto bases = pointers(base_imports);
  uint8_t* text = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_papyrus_check(source.c_str(), semantic ? 1 : 0, nullptr, bases.data(),
                                  bases.size(), &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return take_text(text, size);
}

std::string analyze_export(const std::string& buffer, const std::string* path) {
  uint8_t* text = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_papyrus_analyze_json(as_bytes(buffer), buffer.size(),
                                         path ? path->c_str() : nullptr, &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return take_text(text, size);
}

}  // namespace

TEST(PapyrusAnalysisCApi, LineColumnToOffsetMatchesServiceAndIsMinusOneOutsideText) {
  const std::string text = "abc\r\ndef";
  int32_t offset = 0;

  EXPECT_EQ(radicle_papyrus_line_column_to_offset(as_bytes(text), text.size(), 2, 1, &offset),
            RADICLE_STATUS_OK);
  EXPECT_EQ(offset, 5);
  EXPECT_EQ(offset, AnalysisService::lineColumnToOffset(text, 2, 1));

  EXPECT_EQ(radicle_papyrus_line_column_to_offset(as_bytes(text), text.size(), 1, 9, &offset),
            RADICLE_STATUS_OK);
  EXPECT_EQ(offset, -1);

  EXPECT_EQ(radicle_papyrus_line_column_to_offset(as_bytes(text), text.size(), 5, 1, &offset),
            RADICLE_STATUS_OK);
  EXPECT_EQ(offset, -1);
}

TEST(PapyrusAnalysisCApi, ScriptQualifiedSymbolQueryFiltersBeforeTheCap) {
  ScratchRoot root;
  root.write("Alpha.psc", "ScriptName Alpha\nFunction Ping()\nEndFunction\n");
  root.write("Beta.psc", "ScriptName Beta\nState Ready\n  Function Ping()\n  EndFunction\nEndState\n");
  const std::string imports = root.path();

  const auto json = AnalysisService::workspaceSymbolsJson("beta.ping", 1, &imports);
  EXPECT_NE(json.find("Beta.psc"), std::string::npos);
  EXPECT_EQ(json.find("Alpha.psc"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, CheckReportsUnresolvedNameAsPap0030AndMatchesService) {
  ScratchRoot root;
  const auto file =
      root.write("A.psc", "ScriptName A\nFunction F()\n    int n = nope\nEndFunction\n");

  const auto text = check_export(file, true);
  EXPECT_EQ(text, AnalysisService::check(file));
  EXPECT_NE(text.find("1 with name or type errors"), std::string::npos);
  EXPECT_NE(text.find("PAP0030"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, CheckWithSemanticOffSaysSyntaxOnly) {
  ScratchRoot root;
  const auto file =
      root.write("A.psc", "ScriptName A\nFunction F()\n    int n = nope\nEndFunction\n");

  const auto text = check_export(file, false);
  EXPECT_EQ(text, AnalysisService::check(file, true, false));
  EXPECT_NE(text.find("does not resolve names or check types"), std::string::npos);
  EXPECT_EQ(text.find("PAP0030"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, CheckForwardsBaseImportsSoInheritedMembersResolve) {
  ScratchRoot root;
  root.write("Base/Parent.psc", "ScriptName Parent\nFunction DoStuff()\nEndFunction\n");
  const auto child = root.write(
      "Src/Child.psc", "ScriptName Child extends Parent\nFunction F()\n  DoStuff()\nEndFunction\n");

  const auto with_base = check_export(child, true, {root.path() + "/Base"});
  EXPECT_TRUE(with_base.starts_with(
      "RESULT: 1 clean, 0 with syntax errors, 0 with name or type errors"));

  const auto without_base = check_export(child, true);
  EXPECT_NE(without_base.find("not on the roots"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, OutlineAndDefinitionMatchServiceAcrossInheritance) {
  ScratchRoot root;
  root.write("Parent.psc",
             "ScriptName Parent\nFunction DoStuff()\n{Parent version}\nEndFunction\n");
  const auto child = root.write(
      "Child.psc", "ScriptName Child extends Parent\nFunction F()\n  DoStuff()\nEndFunction\n");

  uint8_t* outline = nullptr;
  size_t outline_size = 0;
  ASSERT_EQ(radicle_papyrus_outline(child.c_str(), &outline, &outline_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(outline, outline_size), AnalysisService::outline(child));

  uint8_t* definition = nullptr;
  size_t definition_size = 0;
  ASSERT_EQ(radicle_papyrus_definition(child.c_str(), 3, 3, nullptr, nullptr, 0, &definition,
                                       &definition_size),
            RADICLE_STATUS_OK);
  const auto found = take_text(definition, definition_size);
  EXPECT_EQ(found, AnalysisService::definition(child, 3, 3));
  EXPECT_NE(found.find("in: Parent"), std::string::npos);
  EXPECT_NE(found.find("Parent.psc(2,10)"), std::string::npos);
  EXPECT_NE(found.find("Parent version"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, DefinitionRejectsPositionOutsideFileAsResultText) {
  ScratchRoot root;
  const auto file = root.write("A.psc", "ScriptName A\n");

  uint8_t* text = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_papyrus_definition(file.c_str(), 99, 1, nullptr, nullptr, 0, &text, &size),
            RADICLE_STATUS_OK);
  EXPECT_NE(take_text(text, size).find("outside"), std::string::npos);
}

TEST(PapyrusAnalysisCApi, AnalyzeJsonReadsBufferNotDiskAndReportsSyntaxErrors) {
  ScratchRoot root;
  const auto file = root.write("A.psc", "ScriptName A\n");

  const std::string buffer = "ScriptName A\nFunction Buffered()\nEndFunction\n";
  const auto json = nlohmann::json::parse(analyze_export(buffer, &file));
  bool found = false;
  for (const auto& symbol : json["symbols"]) found = found || symbol["name"] == "Buffered";
  EXPECT_TRUE(found);

  const std::string broken = "ScriptName A\nFunction F(\nEndFunction\n";
  EXPECT_EQ(analyze_export(broken, &file), AnalysisService::analyzeJson(broken, &file));
  const auto broken_json = nlohmann::json::parse(analyze_export(broken, &file));
  EXPECT_GT(broken_json["errorCount"].get<int>(), 0);
  EXPECT_TRUE(broken_json["diagnostics"][0]["code"].get<std::string>().starts_with("PAP"));
}

TEST(PapyrusAnalysisCApi, SymbolAtResolvesBufferOffsetAndAnswersUnresolvedWithoutError) {
  const std::string text =
      "ScriptName A\nint Property Health auto\nFunction F()\n  Health = 1\nEndFunction\n";
  const auto offset = static_cast<int32_t>(text.find("Health = 1"));

  uint8_t* resolved = nullptr;
  size_t resolved_size = 0;
  ASSERT_EQ(radicle_papyrus_symbol_at_json(as_bytes(text), text.size(), nullptr, offset, nullptr,
                                           nullptr, 0, &resolved, &resolved_size),
            RADICLE_STATUS_OK);
  const auto resolved_text = take_text(resolved, resolved_size);
  EXPECT_EQ(resolved_text, AnalysisService::symbolAtJson(text, nullptr, offset));
  const auto json = nlohmann::json::parse(resolved_text);
  EXPECT_TRUE(json["resolved"].get<bool>());
  EXPECT_EQ(json["kind"].get<std::string>(), "Property");
  EXPECT_EQ(json["line"].get<int>(), 2);

  const std::string unknown = "ScriptName A\nFunction F()\n  GetThing().Unknown()\nEndFunction\n";
  const auto unknown_offset = static_cast<int32_t>(unknown.find("Unknown"));
  uint8_t* answer = nullptr;
  size_t answer_size = 0;
  ASSERT_EQ(radicle_papyrus_symbol_at_json(as_bytes(unknown), unknown.size(), nullptr,
                                           unknown_offset, nullptr, nullptr, 0, &answer,
                                           &answer_size),
            RADICLE_STATUS_OK);
  const auto answer_text = take_text(answer, answer_size);
  EXPECT_EQ(answer_text, AnalysisService::symbolAtJson(unknown, nullptr, unknown_offset));
  EXPECT_FALSE(nlohmann::json::parse(answer_text)["resolved"].get<bool>());
}

TEST(PapyrusAnalysisCApi, CompilePathWritesPexToOutputFolderNotBesideSource) {
  ScratchRoot root;
  const auto file = root.write("Src/A.psc", "ScriptName A\nFunction F()\nEndFunction\n");
  const auto out_dir = root.path() + "/Out";

  uint8_t* text = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_papyrus_compile_path(file.c_str(), out_dir.c_str(), nullptr, 0, 0, nullptr,
                                         nullptr, 0, &text, &size),
            RADICLE_STATUS_OK);
  EXPECT_TRUE(take_text(text, size).starts_with("RESULT: 1 succeeded, 0 failed"));

  EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(out_dir) / "A.pex"));
  EXPECT_FALSE(std::filesystem::exists(std::filesystem::path(root.path()) / "Src" / "A.pex"));
}

TEST(PapyrusAnalysisCApi, CompilePathReadsUtf8SourceOutputAndImportPaths) {
  ScratchRoot root;
  const auto base = root.native_path() / fo4::io::from_utf8("\xC3\xA9\xE4\xB8\xAD");
  const auto write = [&](const std::filesystem::path& file, const std::string& content) {
    std::filesystem::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << content;
  };
  const auto file = base / "Src" / "A.psc";
  write(file, "ScriptName A\nFunction F(B other)\n  other.G()\nEndFunction\n");
  write(base / "Lib" / "B.psc", "ScriptName B\nFunction G()\nEndFunction\n");
  const auto out_dir = base / "Out";

  uint8_t* text = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_papyrus_compile_path(fo4::io::utf8(file).c_str(), fo4::io::utf8(out_dir).c_str(),
                                         fo4::io::utf8(base / "Lib").c_str(), 0, 0, nullptr, nullptr, 0,
                                         &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto report = take_text(text, size);
  EXPECT_TRUE(report.starts_with("RESULT: 1 succeeded, 0 failed")) << report;
  EXPECT_NE(report.find(fo4::io::utf8(out_dir)), std::string::npos) << report;
  EXPECT_TRUE(std::filesystem::exists(out_dir / "A.pex"));

  write(base / "Src" / fo4::io::from_utf8("notes.\xE4\xB8\xAD"), "x");
  ASSERT_EQ(radicle_papyrus_compile_path(fo4::io::utf8(base / "Src").c_str(), fo4::io::utf8(out_dir).c_str(),
                                         fo4::io::utf8(base / "Lib").c_str(), 0, 0, nullptr, nullptr, 0,
                                         &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto folder_report = take_text(text, size);
  EXPECT_TRUE(folder_report.starts_with("RESULT: 1 succeeded, 0 failed")) << folder_report;
}

// Regression: release or imports is dropped, or release and no_debug_info are crossed, on the way to the compiler.
TEST(PapyrusAnalysisCApi, CompilePathForwardsReleaseAndImports) {
  ScratchRoot root;
  const auto file = root.write("Src/A.psc", "ScriptName A\nFunction F(B other)\n  other.G()\nEndFunction\n");
  root.write("Lib/B.psc", "ScriptName B\nFunction G()\nEndFunction\n");
  const auto out_dir = root.path() + "/Out";
  const auto imports = root.path() + "/Lib";

  const auto compile = [&](int32_t release, int32_t no_debug_info) {
    uint8_t* text = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_papyrus_compile_path(file.c_str(), out_dir.c_str(), imports.c_str(), release, no_debug_info,
                                           nullptr, nullptr, 0, &text, &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return take_text(text, size);
  };

  const auto released = compile(1, 0);
  EXPECT_TRUE(released.starts_with("RESULT: 1 succeeded, 0 failed")) << released;
  EXPECT_NE(released.find("mode   : release"), std::string::npos) << released;
  const auto debug = compile(0, 1);
  EXPECT_TRUE(debug.starts_with("RESULT: 1 succeeded, 0 failed")) << debug;
  EXPECT_EQ(debug.find("mode   : release"), std::string::npos) << debug;
}

TEST(PapyrusAnalysisCApi, CompilePathCountedReportsFailedScriptsAndMinusOneWhenNothingRan) {
  ScratchRoot root;
  root.write("Src/Good.psc", "ScriptName Good\nFunction F()\nEndFunction\n");
  root.write("Src/Bad.psc", "ScriptName Bad\nFunction F(\nEndFunction\n");
  const auto out_dir = root.path() + "/Out";
  const auto folder = root.path() + "/Src";

  int32_t failed = 99;
  uint8_t* text = nullptr;
  size_t size = 0;
  const radicle_papyrus_compile_path_options to_out{out_dir.c_str(), nullptr, nullptr, 0, 0};
  ASSERT_EQ(radicle_papyrus_compile_path_counted(folder.c_str(), &to_out, nullptr, 0, &failed, &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(failed, 1);
  EXPECT_TRUE(take_text(text, size).starts_with("RESULT: 1 succeeded, 1 failed"));
  EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(out_dir) / "Good.pex"));

  const auto good = root.path() + "/Src/Good.psc";
  ASSERT_EQ(radicle_papyrus_compile_path_counted(good.c_str(), &to_out, nullptr, 0, &failed, &text, &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(failed, 0);
  take_text(text, size);

  const auto missing = root.path() + "/Nowhere";
  failed = 99;
  ASSERT_EQ(radicle_papyrus_compile_path_counted(missing.c_str(), nullptr, nullptr, 0, &failed, &text, &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(failed, -1);
  EXPECT_FALSE(take_text(text, size).starts_with("RESULT:"));

  text = nullptr;
  size = 0;
  EXPECT_EQ(radicle_papyrus_compile_path_counted(good.c_str(), nullptr, nullptr, 0, nullptr, &text, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(size, 0u);
}

TEST(PapyrusAnalysisCApi, NaturalRootsMatchServiceAndAddSourceUserFolder) {
  ScratchRoot root;
  root.write("Data/Scripts/Source/User/Keep.txt", "");
  const auto folder = root.path() + "/Data/Scripts/Source/Mod";

  char** rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_papyrus_natural_roots(folder.c_str(), &rows, &count), RADICLE_STATUS_OK);
  std::vector<std::string> exported;
  for (size_t index = 0; index < count; ++index) exported.emplace_back(rows[index]);
  radicle_free_string_array(rows, count);

  std::vector<std::string> expected;
  for (const auto& root_path : AnalysisService::naturalRootsFor(folder)) {
    expected.push_back(root_path.string());
  }
  EXPECT_EQ(exported, expected);
  EXPECT_EQ(exported.size(), 3u);
}

TEST(PapyrusAnalysisCApi, NullRequiredArgumentsAreRefusedWithOutParamsCleared) {
  uint8_t sentinel = 0;
  uint8_t* text = nullptr;
  size_t size = 0;
  auto arm = [&] {
    text = &sentinel;
    size = 7;
  };
  auto expect_refused = [&](radicle_status status) {
    EXPECT_EQ(status, RADICLE_STATUS_INVALID_ARGUMENT);
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(size, 0u);
  };

  arm();
  expect_refused(radicle_papyrus_check(nullptr, 1, nullptr, nullptr, 0, &text, &size));
  EXPECT_STREQ(radicle_last_error(), "source is required");

  arm();
  expect_refused(radicle_papyrus_outline(nullptr, &text, &size));
  arm();
  expect_refused(radicle_papyrus_definition(nullptr, 1, 1, nullptr, nullptr, 0, &text, &size));
  arm();
  expect_refused(radicle_papyrus_analyze_json(nullptr, 3, nullptr, &text, &size));
  arm();
  expect_refused(
      radicle_papyrus_symbol_at_json(nullptr, 3, nullptr, 0, nullptr, nullptr, 0, &text, &size));
  arm();
  expect_refused(radicle_papyrus_compile_path(nullptr, nullptr, nullptr, 0, 0, nullptr, nullptr, 0,
                                              &text, &size));

  int32_t offset = 7;
  EXPECT_EQ(radicle_papyrus_line_column_to_offset(nullptr, 0, 1, 1, &offset),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(offset, 0);

  char** rows = nullptr;
  size_t count = 5;
  EXPECT_EQ(radicle_papyrus_natural_roots(nullptr, &rows, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);

  EXPECT_EQ(radicle_papyrus_outline("A.psc", nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(PapyrusAnalysisCApi, BaseImportsRefuseNullEntryAndMissingArray) {
  uint8_t* text = nullptr;
  size_t size = 0;
  const char* with_null[] = {nullptr};

  EXPECT_EQ(radicle_papyrus_check("A.psc", 1, nullptr, with_null, 1, &text, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_papyrus_check("A.psc", 1, nullptr, nullptr, 2, &text, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
}

TEST(PapyrusAnalysisCApi, CompletionJsonRoundTripsBufferAndMatchesService) {
  const std::string text =
      "ScriptName A\nInt Property Health Auto\nFunction F()\n  he\nEndFunction\n";
  const auto offset = static_cast<int32_t>(text.find("he\n") + 2);

  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  ASSERT_EQ(radicle_papyrus_completion_json(as_bytes(text), text.size(), nullptr, offset, nullptr,
                                            nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply_text = take_text(reply, reply_size);
  EXPECT_EQ(reply_text, AnalysisService::completionJson(text, nullptr, offset));
  EXPECT_EQ(nlohmann::json::parse(reply_text)["replaceLength"].get<int>(), 2);
}

TEST(PapyrusAnalysisCApi, SignatureHelpJsonRoundTripsBufferAndMatchesService) {
  const std::string text =
      "ScriptName A\nFunction Pick(Int first, Int second)\nEndFunction\n"
      "Function F()\n  Pick(1, \nEndFunction\n";
  const auto offset = static_cast<int32_t>(text.find("Pick(1, ") + 8);

  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  ASSERT_EQ(radicle_papyrus_signature_help_json(as_bytes(text), text.size(), nullptr, offset,
                                                nullptr, nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply_text = take_text(reply, reply_size);
  EXPECT_EQ(reply_text, AnalysisService::signatureHelpJson(text, nullptr, offset));
  EXPECT_EQ(nlohmann::json::parse(reply_text)["activeParameter"].get<int>(), 1);
}

TEST(PapyrusAnalysisCApi, CheckTextJsonRoundTripsRevisionAndBufferNotDisk) {
  ScratchRoot root;
  const auto file = root.write("A.psc", "ScriptName A\nFunction F()\nEndFunction\n");
  const std::string buffer = "ScriptName A\nFunction F()\n    int n = nope\nEndFunction\n";

  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  ASSERT_EQ(radicle_papyrus_check_text_json(as_bytes(buffer), buffer.size(), file.c_str(), 9,
                                            nullptr, nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply_text = take_text(reply, reply_size);
  EXPECT_EQ(reply_text, AnalysisService::checkTextJson(buffer, &file, 9));
  const auto json = nlohmann::json::parse(reply_text);
  EXPECT_EQ(json["revision"].get<int>(), 9);
  EXPECT_EQ(json["errorCount"].get<int>(), 1);
}

TEST(PapyrusAnalysisCApi, BufferCompletionAndSignatureRefuseOffsetOutsideTheText) {
  const std::string text = "ScriptName A\n";
  const auto size = static_cast<int32_t>(text.size());
  uint8_t* reply = nullptr;
  size_t reply_size = 0;

  EXPECT_EQ(radicle_papyrus_completion_json(as_bytes(text), text.size(), nullptr, -1, nullptr,
                                            nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
  EXPECT_STREQ(radicle_last_error(), "offset is outside the text");

  EXPECT_EQ(radicle_papyrus_signature_help_json(as_bytes(text), text.size(), nullptr, size + 1,
                                                nullptr, nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);

  ASSERT_EQ(radicle_papyrus_completion_json(as_bytes(text), text.size(), nullptr, size, nullptr,
                                            nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  take_text(reply, reply_size);
}

TEST(PapyrusAnalysisCApi, BufferExportsRefuseNullTextWithOutParamsCleared) {
  uint8_t sentinel = 0;
  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  auto arm = [&] {
    reply = &sentinel;
    reply_size = 7;
  };

  arm();
  EXPECT_EQ(radicle_papyrus_completion_json(nullptr, 0, nullptr, 0, nullptr, nullptr, 0, &reply,
                                            &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
  EXPECT_STREQ(radicle_last_error(), "text is required");

  arm();
  EXPECT_EQ(radicle_papyrus_signature_help_json(nullptr, 0, nullptr, 0, nullptr, nullptr, 0,
                                                &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);

  arm();
  EXPECT_EQ(radicle_papyrus_check_text_json(nullptr, 0, nullptr, 1, nullptr, nullptr, 0, &reply,
                                            &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
}

TEST(PapyrusAnalysisCApi, NavigationExportsMatchServiceReplies) {
  ScratchRoot root;
  const std::string text = "ScriptName A\nFunction F()\n  Int n = 1\n  Int m = n\nEndFunction\n";
  const auto file = root.write("A.psc", text);
  root.write("Alpha.psc", "ScriptName Alpha\nFunction GetActor()\nEndFunction\n");
  const auto offset = static_cast<int32_t>(text.find("Int n = 1") + 4);
  const std::string imports = root.path();

  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  ASSERT_EQ(radicle_papyrus_references_json(as_bytes(text), text.size(), file.c_str(), offset,
                                            nullptr, nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_text(reply, reply_size), AnalysisService::referencesJson(text, &file, offset));

  ASSERT_EQ(radicle_papyrus_rename_json(as_bytes(text), text.size(), file.c_str(), offset, "total",
                                        nullptr, nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_text(reply, reply_size),
            AnalysisService::renameJson(text, &file, offset, "total"));

  ASSERT_EQ(radicle_papyrus_workspace_symbols_json("getactor", 100, imports.c_str(), nullptr, 0,
                                                   &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_text(reply, reply_size),
            AnalysisService::workspaceSymbolsJson("getactor", 100, &imports));

  root.write("Beta.psc",
             "ScriptName Beta\nInt Property GetActorCount Auto\nAuto State Busy\nFunction GetActorBusy()\n"
             "EndFunction\nEndState\n");
  const AnalysisService::WorkspaceSymbolFilter filter{"property", "Beta"};
  const radicle_papyrus_workspace_symbol_query filtered_req{
      "getactor", "property", "Beta", 1, imports.c_str(), nullptr, 0};
  ASSERT_EQ(radicle_papyrus_workspace_symbols_filtered_json(&filtered_req, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto filtered = take_text(reply, reply_size);
  EXPECT_EQ(filtered, AnalysisService::workspaceSymbolsJson("getactor", 1, &imports, {}, filter));
  EXPECT_NE(filtered.find("\"GetActorCount\""), std::string::npos);
  EXPECT_EQ(filtered.find("\"GetActor\""), std::string::npos);

  const radicle_papyrus_workspace_symbol_query all_req{
      "getactor", nullptr, nullptr, 100, imports.c_str(), nullptr, 0};
  ASSERT_EQ(radicle_papyrus_workspace_symbols_filtered_json(&all_req, &reply, &reply_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(take_text(reply, reply_size), AnalysisService::workspaceSymbolsJson("getactor", 100, &imports));

  reply = nullptr;
  const radicle_papyrus_workspace_symbol_query null_query_req{
      nullptr, nullptr, nullptr, 100, nullptr, nullptr, 0};
  EXPECT_EQ(radicle_papyrus_workspace_symbols_filtered_json(&null_query_req, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(radicle_papyrus_workspace_symbols_filtered_json(nullptr, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
}

TEST(PapyrusAnalysisCApi, NavigationExportsRefuseMissingArgumentsWithOutParamsCleared) {
  const std::string text = "ScriptName A\n";
  uint8_t sentinel = 0;
  uint8_t* reply = nullptr;
  size_t reply_size = 0;
  auto arm = [&] {
    reply = &sentinel;
    reply_size = 7;
  };

  arm();
  EXPECT_EQ(radicle_papyrus_references_json(as_bytes(text), text.size(), nullptr, -1, nullptr,
                                            nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
  EXPECT_STREQ(radicle_last_error(), "offset is outside the text");

  arm();
  EXPECT_EQ(radicle_papyrus_rename_json(as_bytes(text), text.size(), nullptr, 0, nullptr, nullptr,
                                        nullptr, 0, &reply, &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
  EXPECT_STREQ(radicle_last_error(), "new_name is required");

  arm();
  EXPECT_EQ(radicle_papyrus_workspace_symbols_json(nullptr, 100, nullptr, nullptr, 0, &reply,
                                                   &reply_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(reply, nullptr);
  EXPECT_EQ(reply_size, 0u);
  EXPECT_STREQ(radicle_last_error(), "query is required");
}

TEST(CApiPapyrusLanguageServer, RepliesArriveAsAJsonArrayAndTheExitCodeStaysUnsetUntilExit) {
  radicle_papyrus_lsp* server = nullptr;
  ASSERT_EQ(radicle_papyrus_lsp_create(nullptr, nullptr, 0, &server), RADICLE_STATUS_OK);
  ASSERT_NE(server, nullptr);

  const auto send = [&](const std::string& message, int32_t& exit_code) {
    uint8_t* reply = nullptr;
    size_t reply_size = 0;
    EXPECT_EQ(radicle_papyrus_lsp_handle(server, as_bytes(message), message.size(), &reply,
                                         &reply_size, &exit_code),
              RADICLE_STATUS_OK);
    return nlohmann::json::parse(take_text(reply, reply_size));
  };

  int32_t exit_code = 0;
  const auto replies =
      send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})", exit_code);
  ASSERT_EQ(replies.size(), 1u);
  EXPECT_EQ(replies[0]["result"]["serverInfo"]["name"], "radicle-papyrus");
  EXPECT_EQ(exit_code, -1);

  EXPECT_TRUE(send(R"({"jsonrpc":"2.0","method":"initialized","params":{}})", exit_code).empty());
  send(R"({"jsonrpc":"2.0","method":"exit"})", exit_code);
  EXPECT_EQ(exit_code, 1);
  radicle_papyrus_lsp_destroy(server);
}
