#include "papyrus_test_support.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <string>
#include <utility>
#include <vector>

using fo4::papyrus::AnalysisService;

using fo4::papyrus::test::ScratchRoot;

TEST(PapyrusAnalysisService, WorkspaceSymbolsRanksExactBeforePrefix) {
  ScratchRoot root("analysis-symbols");
  root.write("Alpha.psc",
             "ScriptName Alpha\nFunction GetActorValue()\nEndFunction\nFunction GetActor()\n"
             "EndFunction\nFunction ActorGet()\nEndFunction\n");
  const std::string imports = root.path().string();

  const auto json =
      nlohmann::json::parse(AnalysisService::workspaceSymbolsJson("getactor", 100, &imports));
  ASSERT_EQ(json["results"].size(), 2u);
  EXPECT_EQ(json["results"][0]["name"].get<std::string>(), "GetActor");
  EXPECT_EQ(json["results"][1]["name"].get<std::string>(), "GetActorValue");
  EXPECT_FALSE(json["truncated"].get<bool>());
}

TEST(PapyrusAnalysisService, WorkspaceSymbolsMatchInitialsAtWordStarts) {
  ScratchRoot root("analysis-symbols");
  root.write("Alpha.psc",
             "ScriptName Alpha\nFunction GetActorValue()\nEndFunction\nFunction ActorGet()\n"
             "EndFunction\n");
  const std::string imports = root.path().string();

  const auto json =
      nlohmann::json::parse(AnalysisService::workspaceSymbolsJson("gav", 100, &imports));
  ASSERT_EQ(json["results"].size(), 1u);
  EXPECT_EQ(json["results"][0]["name"].get<std::string>(), "GetActorValue");
}

TEST(PapyrusAnalysisService, WorkspaceSymbolsReportsTruncationAtLimit) {
  ScratchRoot root("analysis-symbols");
  root.write("Alpha.psc",
             "ScriptName Alpha\nFunction GetActorValue()\nEndFunction\nFunction GetActor()\n"
             "EndFunction\n");
  const std::string imports = root.path().string();

  const auto json =
      nlohmann::json::parse(AnalysisService::workspaceSymbolsJson("getactor", 1, &imports));
  EXPECT_TRUE(json["truncated"].get<bool>());
  ASSERT_EQ(json["results"].size(), 1u);
  EXPECT_EQ(json["results"][0]["name"].get<std::string>(), "GetActor");
}

TEST(PapyrusAnalysisService, WorkspaceSymbolsFilterByKindAndContainerBeforeTheLimit) {
  ScratchRoot root("analysis-symbols");
  root.write("Alpha.psc",
             "ScriptName Alpha\nFunction GetActor()\nEndFunction\nInt Property GetActorCount Auto\n"
             "Auto State Busy\nFunction GetActorBusy()\nEndFunction\nEndState\n");
  const std::string imports = root.path().string();
  auto names = [&](const std::string& kind, const std::string& container, int limit) {
    const auto json = nlohmann::json::parse(AnalysisService::workspaceSymbolsJson(
        "getactor", limit, &imports, {}, AnalysisService::WorkspaceSymbolFilter{kind, container}));
    std::vector<std::string> out;
    for (const auto& row : json["results"]) out.push_back(row["name"].get<std::string>());
    return std::make_pair(out, json["truncated"].get<bool>());
  };

  EXPECT_EQ(names("", "", 1).first, (std::vector<std::string>{"GetActor"}));
  EXPECT_EQ(names("property", "", 1), std::make_pair(std::vector<std::string>{"GetActorCount"}, false));
  EXPECT_EQ(names("", "BUSY", 1), std::make_pair(std::vector<std::string>{"GetActorBusy"}, false));
  EXPECT_EQ(names("Function", "alpha", 5), std::make_pair(std::vector<std::string>{"GetActor"}, false));
  EXPECT_TRUE(names("event", "", 5).first.empty());
}
