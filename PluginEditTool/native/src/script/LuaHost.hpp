#pragma once

#include <chrono>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>

#include <fo4ide/app/PluginBackendTarget.hpp>
#include <fo4ide/script/ScriptRunner.hpp>

namespace fo4ide::script {

enum class Halt { none, stop, timeout, writeCap, memory };

enum class CallOutcome { done, dryRun };

class LuaHost {
public:
    LuaHost(plugin::IPluginBackend& backend, const RunOptions& options, const RunHooks& hooks);
    ~LuaHost();
    LuaHost(const LuaHost&) = delete;
    LuaHost& operator=(const LuaHost&) = delete;

    static LuaHost& from(lua_State* L) noexcept;

    RunSummary execute();
    // Requires: runs inside lua_pcall, so any Lua error raised here is caught by execute().
    void runAll();

    void poll() noexcept;
    Halt halt() const noexcept { return halt_; }
    std::string haltMessage() const;
    void setHalt(Halt reason) noexcept;

    lua_State* state() const noexcept { return L_; }
    const RunOptions& options() const noexcept { return options_; }
    RunSummary& summary() noexcept { return summary_; }
    const std::vector<std::string>& writtenPlugins() const noexcept { return written_; }

    void log(std::string_view text) const;
    void progress(std::size_t done, std::size_t total, std::string_view text) const;

    CallOutcome invokeOperation(const std::string& operation, const nlohmann::json& args, nlohmann::json& out);

    // Requires: called only from the allocator, which must not throw.
    void* allocate(void* ptr, std::size_t oldSize, std::size_t newSize) noexcept;

private:
    std::string takeError();
    bool isEditablePlugin(const std::string& lowerName);

    plugin::IPluginBackend& backend_;
    app::PluginBackendTarget target_;
    RunOptions options_;
    RunHooks hooks_;
    RunSummary summary_;
    lua_State* L_{nullptr};
    Halt halt_{Halt::none};
    std::size_t usedBytes_{0};
    std::chrono::steady_clock::time_point deadline_{std::chrono::steady_clock::time_point::max()};
    std::set<std::string> writable_;
    std::set<std::string> editable_;
    std::vector<std::string> written_;
    bool editableLoaded_{false};
    int runRef_{LUA_NOREF};
};

[[noreturn]] void raise(lua_State* L, const std::string& message);

void registerXe(lua_State* L);
void openSandbox(lua_State* L);
void installHook(lua_State* L);
void jsonToLua(lua_State* L, const nlohmann::json& value, int depth = 0);
nlohmann::json luaToJson(lua_State* L, int index, int depth = 0);
std::string lowerAscii(std::string_view text);

const char* const* preludeChunks(std::size_t& count) noexcept;

}
