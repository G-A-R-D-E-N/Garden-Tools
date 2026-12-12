#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include <fo4ide/app/ScriptTarget.hpp>
#include <fo4ide/script/ScriptRunner.hpp>

namespace {

using fo4ide::script::RunHooks;
using fo4ide::script::RunOptions;
using fo4ide::script::RunStatus;
using fo4ide::script::RunSummary;

class FakeBackend final : public fo4ide::plugin::IPluginBackend {
public:
    std::vector<std::pair<std::string, nlohmann::json>> calls;
    bool matrixGrowsOnCopy = false;
    nlohmann::json plugins = nlohmann::json::array({
        {{"Name", "Source.esp"}, {"Kind", "esp"}, {"LoadOrder", 0}, {"Editable", true}, {"Localized", false}},
        {{"Name", "Target.esp"}, {"Kind", "esp"}, {"LoadOrder", 1}, {"Editable", true}, {"Localized", false}},
    });

    fo4ide::plugin::Capabilities capabilities() const noexcept override {
        return {.available = true, .readPlugins = true, .writePlugins = true, .resolveReferences = true};
    }

    std::size_t count(const std::string& op) const {
        return static_cast<std::size_t>(std::count_if(
            calls.begin(), calls.end(), [&](const auto& call) { return call.first == op; }));
    }

    std::size_t writeCount() const {
        static const std::vector<std::string> writes{
            "backend.SetField", "backend.CopyAsOverride", "backend.CopyAsNewRecord", "backend.CreateRecord",
            "backend.DeleteRecord", "backend.AddMasters", "backend.AddListItem", "backend.RemoveListItem",
            "backend.AddFormListEntry", "backend.SetRecordName", "records.SetRecordFlags", "backend.CreatePlugin",
            "backend.SavePlugin"};
        return static_cast<std::size_t>(std::count_if(calls.begin(), calls.end(), [&](const auto& call) {
            return std::find(writes.begin(), writes.end(), call.first) != writes.end();
        }));
    }

    fo4ide::Result<nlohmann::json> invoke(std::string_view operation, const nlohmann::json& args) override {
        const std::string op(operation);
        calls.emplace_back(op, args);
        if (op == "backend.GetActivePlugins") return nlohmann::json(plugins.dump());
        if (op == "backend.GetEditablePlugins") return nlohmann::json(R"(["Source.esp","Target.esp"])");
        if (op == "backend.CreatePlugin") {
            const auto name = args.at(0).get<std::string>();
            for (const auto& existing : plugins) {
                if (existing.at("Name") == name) {
                    return std::unexpected(fo4ide::Error{"PluginAlreadyLoaded", name + " is already loaded"});
                }
            }
            plugins.push_back({{"Name", name}, {"Kind", "esp"}, {"LoadOrder", plugins.size()},
                               {"Editable", true}, {"Localized", false}});
            return nlohmann::json("created");
        }
        if (op == "backend.GetPluginRecordTypes") return nlohmann::json(R"j(["WEAP (2)"])j");
        if (op == "backend.GetRecordsGrid") {
            return nlohmann::json(nlohmann::json{
                {"columns", {"EditorID", "Damage"}},
                {"rows", {
                    {{"formKey", "000800:Source.esp"}, {"editorId", "Gun1"}, {"cells", {"Gun1", "10"}}, {"editable", {true, true}}},
                    {{"formKey", "000801:Source.esp"}, {"editorId", "Gun2"}, {"cells", {"Gun2", "20"}}, {"editable", {true, true}}},
                }},
                {"total", 2}}.dump());
        }
        if (op == "backend.GetRecordsOfType" || op == "backend.SearchRecords") {
            return nlohmann::json(R"([{"FormKey":"000800:Source.esp","EditorID":"Gun1","Type":"WEAP","Plugin":"Source.esp"}])");
        }
        if (op == "backend.ResolveEditorId") {
            return nlohmann::json(R"({"FormKey":"000801:Source.esp","EditorID":"Gun2","Type":"WEAP","Plugin":"Source.esp"})");
        }
        if (op == "backend.GetRecordDetails") {
            return nlohmann::json(nlohmann::json{{"FormKey", args.at(0)}, {"EditorId", "Gun1"}, {"Signature", "WEAP"},
                                                 {"File", "Source.esp"}, {"Winner", "Target.esp"}}.dump());
        }
        if (op == "backend.GetConflictMatrix" && matrixGrowsOnCopy && count("backend.CopyAsOverride") == 0) {
            return nlohmann::json(nlohmann::json{
                {"Plugins", {"Source.esp"}},
                {"Rows", nlohmann::json::array({nlohmann::json{
                    {"Field", "DNAM\\Damage"}, {"Values", {"10"}}, {"Editable", {true}}, {"Group", "Semantic"}}})}}.dump());
        }
        if (op == "backend.GetConflictMatrix") {
            return nlohmann::json(nlohmann::json{
                {"Plugins", {"Source.esp", "Target.esp"}},
                {"Rows", nlohmann::json::array({nlohmann::json{
                    {"Field", "DNAM\\Damage"}, {"Values", {"10", "30"}}, {"Editable", {true, true}}, {"Group", "Semantic"}}})}}.dump());
        }
        if (op == "backend.GetReferencedBy") {
            return nlohmann::json(R"([{"Plugin":"Target.esp","FormKey":"000802:Target.esp","EditorID":"Ref","Type":"COBJ"}])");
        }
        if (op == "masters.List") return nlohmann::json(R"({"masters":[{"name":"Fallout4.esm"}]})");
        if (op == "backend.CopyAsOverride") return nlohmann::json("Copied 000800:Source.esp as override.");
        if (op == "backend.CopyAsNewRecord") {
            return nlohmann::json("Copied 000800:Source.esp into Target.esp as NEW record 000803:Target.esp ('Gun1Copy').");
        }
        if (op == "backend.CreateRecord") {
            return nlohmann::json(R"({"ok":true,"plugin":"Target.esp","signature":"MISC","formKey":"000804:Target.esp"})");
        }
        return nlohmann::json("ok");
    }

    fo4ide::Result<nlohmann::json> getFormListEntries(const nlohmann::json& args) const override {
        return nlohmann::json{{"formKey", args.at(1)}, {"count", 1}, {"entries", nlohmann::json::array({"000900:Source.esp"})}};
    }

    fo4ide::Result<nlohmann::json> addFormListEntry(const nlohmann::json& args) override {
        calls.emplace_back("backend.AddFormListEntry", args);
        return nlohmann::json("Added " + args.at(2).get<std::string>() + " to " + args.at(1).get<std::string>());
    }
};

struct Run {
    RunSummary summary;
    std::vector<std::string> log;
};

Run run(FakeBackend& backend, RunOptions options, const std::atomic<bool>* stop = nullptr) {
    Run out;
    RunHooks hooks;
    hooks.log = [&](std::string_view line) { out.log.emplace_back(line); };
    hooks.stop = stop;
    out.summary = fo4ide::script::runScript(backend, options, hooks);
    return out;
}

RunOptions sourceRun(std::string source) {
    RunOptions options;
    options.source = std::move(source);
    options.sourcePlugin = "Source.esp";
    options.targetPlugin = "Target.esp";
    return options;
}

bool logged(const Run& r, const std::string& line) {
    return std::find(r.log.begin(), r.log.end(), line) != r.log.end();
}

}

TEST_CASE("Lua sandbox removes io os debug package and loaders") {
    FakeBackend backend;
    const auto r = run(backend, sourceRun(R"(
        for _, name in ipairs({"io", "os", "debug", "package", "load", "loadfile", "dofile", "require", "collectgarbage", "coroutine", "xe", "X"}) do
          if _G[name] ~= nil then error("still present: " .. name) end
        end
        if string.dump ~= nil then error("string.dump present") end
        if load ~= nil then error("load present") end
        Log("sandbox ok")
    )"));
    CHECK(r.summary.status == RunStatus::completed);
    CHECK(logged(r, "sandbox ok"));
}

TEST_CASE("Lua lifecycle runs Initialize Process per record and Finalize in order") {
    FakeBackend backend;
    const auto r = run(backend, sourceRun(R"(
        function Initialize() Log("init") end
        function Process(rec) Log("process " .. rec:EditorID()) end
        function Finalize() Log("final") end
    )"));
    REQUIRE(r.summary.status == RunStatus::completed);
    CHECK(r.log == std::vector<std::string>{"init", "process Gun1", "process Gun2", "final"});
    CHECK(r.summary.processed == 2);
}

TEST_CASE("Lua Process returning false stops the iteration and Filter skips records") {
    FakeBackend backend;
    const auto stopped = run(backend, sourceRun(R"(
        function Process(rec) Log(rec:EditorID()) return false end
    )"));
    CHECK(stopped.log == std::vector<std::string>{"Gun1"});

    const auto filtered = run(backend, sourceRun(R"(
        function Filter(rec) return rec:EditorID() == "Gun2" end
        function Process(rec) Log(rec:EditorID()) end
    )"));
    CHECK(filtered.log == std::vector<std::string>{"Gun2"});
}

TEST_CASE("Lua dry run reports changes and writes nothing") {
    FakeBackend backend;
    auto options = sourceRun(R"(
        function Process(rec) rec:CopyAsOverride(TargetFile()):Set("Damage", 99) end
    )");
    options.dryRun = true;
    options.save = true;
    const auto r = run(backend, options);
    REQUIRE(r.summary.status == RunStatus::completed);
    CHECK(r.summary.writes == 0);
    CHECK(r.summary.wouldChange == 4);
    CHECK(backend.writeCount() == 0);
    CHECK(r.summary.saved.empty());
}

TEST_CASE("Lua writes are gated to the target plugin") {
    FakeBackend backend;
    const auto r = run(backend, sourceRun(R"(
        function Process(rec) rec:Set("Damage", 1) end
    )"));
    CHECK(r.summary.status == RunStatus::failed);
    CHECK(r.summary.error.find("not writable") != std::string::npos);
    CHECK(backend.writeCount() == 0);
}

TEST_CASE("Lua write cap halts the run and pcall cannot swallow it") {
    FakeBackend backend;
    auto options = sourceRun(R"(
        function Process(rec)
          pcall(function() rec:CopyAsOverride(TargetFile()) end)
          Log("after " .. rec:EditorID())
        end
    )");
    options.maxWrites = 1;
    const auto r = run(backend, options);
    CHECK(r.summary.status == RunStatus::writeCapReached);
    CHECK(r.summary.writes == 1);
    CHECK(backend.count("backend.CopyAsOverride") == 1);
    CHECK_FALSE(logged(r, "after Gun2"));
}

TEST_CASE("Lua time limit stops an endless loop and pcall cannot swallow it") {
    FakeBackend backend;
    auto options = sourceRun(R"(
        pcall(function() while true do end end)
        Log("survived")
    )");
    options.timeLimit = std::chrono::milliseconds(100);
    const auto r = run(backend, options);
    CHECK(r.summary.status == RunStatus::timedOut);
    CHECK_FALSE(logged(r, "survived"));
}

TEST_CASE("Lua stop flag cancels a running script") {
    FakeBackend backend;
    std::atomic<bool> stop{true};
    const auto r = run(backend, sourceRun("while true do end"), &stop);
    CHECK(r.summary.status == RunStatus::stopped);
}

TEST_CASE("Lua memory cap stops a runaway allocation") {
    FakeBackend backend;
    auto options = sourceRun("local t = {} while true do t[#t + 1] = string.rep('x', 1000) end");
    options.memoryLimit = 8u * 1024u * 1024u;
    const auto r = run(backend, options);
    CHECK(r.summary.status == RunStatus::outOfMemory);
}

TEST_CASE("Lua script syntax and runtime errors fail the run with a message") {
    FakeBackend backend;
    const auto syntax = run(backend, sourceRun("this is not lua"));
    CHECK(syntax.summary.status == RunStatus::failed);
    CHECK_FALSE(syntax.summary.error.empty());

    const auto runtime = run(backend, sourceRun("error('boom')"));
    CHECK(runtime.summary.status == RunStatus::failed);
    CHECK(runtime.summary.error.find("boom") != std::string::npos);
}

TEST_CASE("Lua read API answers from the backend") {
    FakeBackend backend;
    const auto r = run(backend, sourceRun(R"(
        local f = FileByName("source.esp")
        Log("files " .. FileCount() .. " " .. f:Name() .. " " .. tostring(f:IsEditable()))
        Log("types " .. table.concat(f:RecordTypes(), ","))
        Log("count " .. f:RecordCount("WEAP") .. " " .. f:RecordCount())
        Log("records " .. #f:Records("WEAP"))
        Log("masters " .. table.concat(f:Masters(), ","))
        Log("hasmaster " .. tostring(f:HasMaster("fallout4.esm")))
        local g = RecordByEditorID("Gun2")
        Log("byedid " .. g:FormID() .. " " .. g:Signature())
        Log("search " .. #Search("Gun", "WEAP", 10) .. " " .. #Records("WEAP"))
        local rec = RecordByFormID("000800:Source.esp")
        Log("byform " .. rec:EditorID() .. " " .. tostring(rec:Get("Damage")) .. " " .. tostring(rec:GetNumber("Damage")))
        Log("overrides " .. rec:OverrideCount() .. " " .. tostring(rec:IsWinner()) .. " " .. tostring(rec:IsMaster()))
        Log("winner " .. rec:Winner():File().name .. " " .. rec:Master():File().name)
        Log("refs " .. #rec:ReferencedBy())
        Log("formlist " .. #rec:FormListEntries())
        Log("has " .. tostring(rec:Has("Damage")) .. " " .. tostring(rec:Has("Nope")))
        Log("fields " .. table.concat(rec:Fields(), ","))
        Log("hex " .. IntToHex(255, 4) .. " " .. tostring(ContainsText("AbC", "b")) .. " " .. Trim("  x "))
    )"));
    REQUIRE(r.summary.status == RunStatus::completed);
    CHECK(logged(r, "files 2 Source.esp true"));
    CHECK(logged(r, "types WEAP"));
    CHECK(logged(r, "count 2 2"));
    CHECK(logged(r, "records 2"));
    CHECK(logged(r, "masters Fallout4.esm"));
    CHECK(logged(r, "hasmaster true"));
    CHECK(logged(r, "byedid 000801:Source.esp WEAP"));
    CHECK(logged(r, "search 1 1"));
    CHECK(logged(r, "byform Gun1 30 30"));
    CHECK(logged(r, "overrides 1 true false"));
    CHECK(logged(r, "winner Target.esp Source.esp"));
    CHECK(logged(r, "refs 1"));
    CHECK(logged(r, "formlist 1"));
    CHECK(logged(r, "has true false"));
    CHECK(logged(r, "hex 00FF true x"));
    CHECK(backend.writeCount() == 0);
}

TEST_CASE("Lua write API calls the matching backend operations on the target plugin") {
    FakeBackend backend;
    auto options = sourceRun(R"(
        function Process(rec)
          if rec:EditorID() ~= "Gun1" then return end
          local t = TargetFile()
          t:AddMaster("Source.esp")
          local ov = rec:CopyAsOverride(t)
          ov:Set("Damage", 42)
          ov:SetEditorID("Gun1Renamed")
          ov:SetName("Rifle")
          ov:SetFlags({ persistent = true })
          ov:AddToList("Keywords", "000A00:Source.esp")
          ov:RemoveFromList("Keywords", "000A00:Source.esp")
          ov:AddFormListEntry("000900:Source.esp")
          local copy = rec:CopyAsNew(t, "Gun1Copy")
          Log("copy " .. copy:FormID())
          local made = t:AddRecord("MISC", "NewMisc")
          Log("made " .. made:FormID())
          made:Remove()
          local file = AddNewFile("Fresh")
          Log("fresh " .. file:Name())
        end
    )");
    const auto r = run(backend, options);
    REQUIRE(r.summary.status == RunStatus::completed);
    CHECK(logged(r, "copy 000803:Target.esp"));
    CHECK(logged(r, "made 000804:Target.esp"));
    CHECK(logged(r, "fresh Fresh.esp"));
    for (const char* op : {"backend.AddMasters", "backend.CopyAsOverride", "backend.SetField", "backend.SetRecordName",
                           "records.SetRecordFlags", "backend.AddListItem", "backend.RemoveListItem",
                           "backend.AddFormListEntry", "backend.CopyAsNewRecord", "backend.CreateRecord",
                           "backend.DeleteRecord", "backend.CreatePlugin"}) {
        INFO(op);
        CHECK(backend.count(op) >= 1);
    }
    for (const auto& call : backend.calls) {
        if (call.first == "backend.SetField") {
            CHECK(call.second.at(0) == "Target.esp");
        }
    }
}

TEST_CASE("Lua Set on a fresh override works after the source matrix was read") {
    FakeBackend backend;
    backend.matrixGrowsOnCopy = true;
    auto options = sourceRun(R"(
        function Process(rec)
          if rec:EditorID() ~= "Gun1" then return end
          Log("before " .. rec:Get("DNAM\\Damage"))
          rec:CopyAsOverride(TargetFile()):Set("Damage", 55)
        end
    )");
    const auto r = run(backend, options);
    REQUIRE(r.summary.status == RunStatus::completed);
    CHECK(logged(r, "before 10"));
    REQUIRE(backend.count("backend.SetField") == 1);
    for (const auto& call : backend.calls) {
        if (call.first == "backend.SetField") {
            CHECK(call.second == nlohmann::json::array({"Target.esp", "000800:Source.esp", "DNAM\\Damage", "55"}));
        }
    }
}

TEST_CASE("Lua save writes each touched plugin only after a completed real run") {
    FakeBackend backend;
    auto options = sourceRun("function Process(rec) rec:CopyAsOverride(TargetFile()) end");
    options.save = true;
    const auto saved = run(backend, options);
    REQUIRE(saved.summary.status == RunStatus::completed);
    CHECK(backend.count("backend.SavePlugin") == 1);
    CHECK(saved.summary.saved == std::vector<std::string>{"Target.esp"});

    FakeBackend failing;
    auto bad = sourceRun("function Process(rec) rec:CopyAsOverride(TargetFile()) error('late') end");
    bad.save = true;
    const auto failed = run(failing, bad);
    CHECK(failed.summary.status == RunStatus::failed);
    CHECK(failing.count("backend.SavePlugin") == 0);
}

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        path = std::filesystem::temp_directory_path() /
               ("fo4ide_script_target_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

nlohmann::json startArgs(const std::string& source) {
    return nlohmann::json::array({nlohmann::json{
        {"source", source}, {"sourcePlugin", "Source.esp"}, {"targetPlugin", "Target.esp"}, {"dryRun", true}}});
}

nlohmann::json pollArgs(const std::string& runId, std::size_t cursor) {
    return nlohmann::json::array({runId, cursor});
}

nlohmann::json waitUntilFinished(fo4ide::app::ScriptTarget& target, const std::string& runId) {
    for (int i = 0; i < 2000; ++i) {
        auto polled = target.invoke("Poll", pollArgs(runId, 0));
        REQUIRE(polled.has_value());
        if (!polled->at("running").get<bool>()) return *polled;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    FAIL("script run did not finish");
    return {};
}

}

TEST_CASE("ScriptTarget refuses unsafe script names and keeps files inside the user folder") {
    FakeBackend backend;
    TempDir dir;
    const auto user = dir.path / "user";
    fo4ide::app::ScriptTarget target(backend, nullptr, {.bundledDirectory = dir.path / "bundled", .userDirectory = user});

    const std::string tooLong(101, 'a');
    for (const std::string& name : {std::string("../evil"), std::string("..\\evil"), std::string("sub/evil"), std::string(".hidden"),
                                    std::string("a..b"), std::string(""), std::string("bad:name"), tooLong}) {
        INFO(name);
        for (const char* method : {"SaveScript", "ReadScript", "DeleteScript"}) {
            INFO(method);
            const auto r = target.invoke(method, nlohmann::json::array({name, "x"}));
            REQUIRE_FALSE(r.has_value());
            CHECK(r.error().type == "InvalidScriptName");
        }
    }
    CHECK_FALSE(std::filesystem::exists(dir.path / "evil.lua"));
    CHECK_FALSE(std::filesystem::exists(user));

    const auto saved = target.invoke("SaveScript", nlohmann::json::array({"My Script (1)", "-- hello\nLog('x')"}));
    REQUIRE(saved.has_value());
    CHECK(saved->at("file") == "My Script (1).lua");
    CHECK(std::filesystem::exists(user / "My Script (1).lua"));
    const auto read = target.invoke("ReadScript", nlohmann::json::array({"My Script (1)", "user"}));
    REQUIRE(read.has_value());
    CHECK(read->at("text") == "-- hello\nLog('x')");
}

TEST_CASE("ScriptTarget refuses Start and RunSync while a run is active") {
    FakeBackend backend;
    TempDir dir;
    fo4ide::app::ScriptTarget target(backend, nullptr, {.bundledDirectory = dir.path / "bundled", .userDirectory = dir.path / "user"});

    const auto first = target.invoke("Start", startArgs("while true do end"));
    REQUIRE(first.has_value());
    const auto runId = first->at("runId").get<std::string>();

    const auto second = target.invoke("Start", startArgs("Log('second')"));
    REQUIRE_FALSE(second.has_value());
    CHECK(second.error().type == "ScriptBusy");
    const auto sync = target.invoke("RunSync", startArgs("Log('sync')"));
    REQUIRE_FALSE(sync.has_value());
    CHECK(sync.error().type == "ScriptBusy");

    const auto stopped = target.invoke("Stop", nlohmann::json::array({runId}));
    REQUIRE(stopped.has_value());
    const auto done = waitUntilFinished(target, runId);
    CHECK(done.at("summary").at("status") == "stopped");

    const auto synced = target.invoke("RunSync", startArgs("Log('sync')"));
    REQUIRE(synced.has_value());
    CHECK(synced->at("status") == "completed");
    CHECK(synced->at("dryRun") == true);
    CHECK(synced->at("log") == nlohmann::json::array({"sync"}));
    CHECK(synced->at("logOmitted") == 0);
}

TEST_CASE("ScriptTarget Poll returns only lines after the cursor and the final summary") {
    FakeBackend backend;
    TempDir dir;
    fo4ide::app::ScriptTarget target(backend, nullptr, {.bundledDirectory = dir.path / "bundled", .userDirectory = dir.path / "user"});

    const auto started = target.invoke("Start", startArgs(R"lua(Log("a") Log("b") Log("c"))lua"));
    REQUIRE(started.has_value());
    const auto runId = started->at("runId").get<std::string>();
    const auto all = waitUntilFinished(target, runId);
    CHECK(all.at("lines") == nlohmann::json::array({"a", "b", "c"}));
    CHECK(all.at("cursor").get<std::size_t>() == 3);
    CHECK(all.at("summary").at("status") == "completed");

    const auto tail = target.invoke("Poll", pollArgs(runId, 2));
    REQUIRE(tail.has_value());
    CHECK(tail->at("lines") == nlohmann::json::array({"c"}));
    CHECK(tail->at("cursor").get<std::size_t>() == 3);
    CHECK(tail->at("summary").at("status") == "completed");

    for (const std::size_t cursor : {std::size_t{3}, std::size_t{99}}) {
        const auto empty = target.invoke("Poll", pollArgs(runId, cursor));
        REQUIRE(empty.has_value());
        CHECK(empty->at("lines").empty());
        CHECK(empty->at("cursor").get<std::size_t>() == 3);
        CHECK(empty->contains("summary"));
    }

    const auto unknown = target.invoke("Poll", pollArgs("run-999", 0));
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error().type == "UnknownScriptRun");
}
