#include "LuaHost.hpp"

#include <array>
#include <cstring>
#include <exception>
#include <string>

namespace fo4ide::script {
namespace {

struct OperationRule {
    std::string_view name;
    int pluginArg;
};

constexpr std::array<OperationRule, 14> kReadOperations{{
    {"backend.GetEditablePlugins", -1},
    {"backend.GetActivePlugins", -1},
    {"backend.GetLoadOrderSummary", -1},
    {"backend.GetPluginRecordTypes", -1},
    {"backend.GetRecordsOfType", -1},
    {"backend.GetRecordsGrid", -1},
    {"backend.GetRecordDetails", -1},
    {"backend.GetConflictMatrix", -1},
    {"backend.GetReferencedBy", -1},
    {"backend.SearchRecords", -1},
    {"backend.ResolveEditorId", -1},
    {"backend.GetFormListEntries", -1},
    {"backend.GetRecordPluginMatrix", -1},
    {"masters.List", -1},
}};

constexpr std::array<OperationRule, 13> kWriteOperations{{
    {"backend.CreatePlugin", 0},
    {"backend.SetField", 0},
    {"backend.CopyAsOverride", 2},
    {"backend.CopyAsNewRecord", 2},
    {"backend.CreateRecord", 0},
    {"backend.DeleteRecord", 0},
    {"backend.AddMasters", 0},
    {"backend.AddListItem", 0},
    {"backend.RemoveListItem", 0},
    {"backend.AddFormListEntry", 0},
    {"backend.RemoveFormListEntry", 0},
    {"backend.SetRecordName", 0},
    {"records.SetRecordFlags", 0},
}};

const OperationRule* findRule(const std::string& name, bool& write) {
    for (const auto& rule : kReadOperations) {
        if (rule.name == name) {
            write = false;
            return &rule;
        }
    }
    for (const auto& rule : kWriteOperations) {
        if (rule.name == name) {
            write = true;
            return &rule;
        }
    }
    return nullptr;
}

std::string withExtension(std::string_view name) {
    std::string out(name);
    const auto lowered = lowerAscii(name);
    if (!lowered.ends_with(".esp") && !lowered.ends_with(".esm") && !lowered.ends_with(".esl")) {
        out += ".esp";
    }
    return out;
}

std::string normalizePluginName(std::string_view name) {
    return lowerAscii(withExtension(name));
}

std::string describeArgs(const nlohmann::json& args) {
    auto text = args.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    if (text.size() > 200) {
        text.resize(200);
        text += "...";
    }
    return text;
}

template <int (*Fn)(lua_State*, LuaHost&)>
int bound(lua_State* L) {
    std::string failure;
    int results = 0;
    try {
        results = Fn(L, LuaHost::from(L));
    } catch (const std::exception& error) {
        failure = error.what();
        if (failure.empty()) failure = "internal error";
    }
    if (!failure.empty()) raise(L, failure);
    return results;
}

int xeCall(lua_State* L, LuaHost& host) {
    const std::string operation = luaL_checkstring(L, 1);
    nlohmann::json args = nlohmann::json::array();
    if (!lua_isnoneornil(L, 2)) args = luaToJson(L, 2);
    nlohmann::json out;
    if (host.invokeOperation(operation, args, out) == CallOutcome::dryRun) {
        lua_pushnil(L);
        lua_pushliteral(L, "dry");
        return 2;
    }
    if (out.is_string()) {
        const auto& text = out.get_ref<const std::string&>();
        auto parsed = nlohmann::json::parse(text, nullptr, false);
        if (parsed.is_object() || parsed.is_array()) {
            if (parsed.is_object() && parsed.contains("error")) {
                const auto& reason = parsed["error"];
                raise(L, reason.is_string() ? reason.get<std::string>() : reason.dump());
            }
            jsonToLua(L, parsed);
            return 1;
        }
        lua_pushlstring(L, text.data(), text.size());
        return 1;
    }
    jsonToLua(L, out);
    return 1;
}

int xeLog(lua_State* L, LuaHost& host) {
    std::size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    host.log(std::string_view(text, length));
    return 0;
}

int xeProgress(lua_State* L, LuaHost& host) {
    const auto done = static_cast<std::size_t>(luaL_checkinteger(L, 1));
    const auto total = static_cast<std::size_t>(luaL_optinteger(L, 2, 0));
    std::size_t length = 0;
    const char* text = luaL_optlstring(L, 3, "", &length);
    host.progress(done, total, std::string_view(text, length));
    return 0;
}

int xeIsDry(lua_State* L, LuaHost& host) {
    lua_pushboolean(L, host.options().dryRun ? 1 : 0);
    return 1;
}

int xeStopped(lua_State* L, LuaHost& host) {
    host.poll();
    lua_pushboolean(L, host.halt() != Halt::none ? 1 : 0);
    return 1;
}

int xeStats(lua_State* L, LuaHost& host) {
    lua_pushinteger(L, static_cast<lua_Integer>(host.summary().writes));
    lua_pushinteger(L, static_cast<lua_Integer>(host.summary().wouldChange));
    return 2;
}

int xeCount(lua_State* L, LuaHost& host) {
    ++host.summary().processed;
    lua_pushinteger(L, static_cast<lua_Integer>(host.summary().processed));
    return 1;
}

}

void registerXe(lua_State* L) {
    lua_createtable(L, 0, 8);
    lua_pushlightuserdata(L, nullptr);
    lua_setfield(L, -2, "null");
    const auto add = [L](const char* name, lua_CFunction fn) {
        lua_pushcfunction(L, fn);
        lua_setfield(L, -2, name);
    };
    add("call", bound<xeCall>);
    add("log", bound<xeLog>);
    add("progress", bound<xeProgress>);
    add("isDry", bound<xeIsDry>);
    add("stopped", bound<xeStopped>);
    add("stats", bound<xeStats>);
    add("count", bound<xeCount>);
}

bool LuaHost::isEditablePlugin(const std::string& lowerName) {
    if (!editableLoaded_) {
        auto result = backend_.invoke("backend.GetEditablePlugins", nlohmann::json::array());
        if (!result) raise(L_, result.error().type + ": " + result.error().message);
        if (result->is_string()) {
            const auto parsed = nlohmann::json::parse(result->get<std::string>(), nullptr, false);
            if (parsed.is_array()) {
                for (const auto& item : parsed) {
                    if (item.is_string()) editable_.insert(lowerAscii(item.get<std::string>()));
                }
            }
        }
        editableLoaded_ = true;
    }
    return editable_.contains(lowerName);
}

CallOutcome LuaHost::invokeOperation(const std::string& operation,
                                     const nlohmann::json& args,
                                     nlohmann::json& out) {
    poll();
    if (halt_ != Halt::none) raise(L_, haltMessage());

    bool write = false;
    const auto* rule = findRule(operation, write);
    if (rule == nullptr) raise(L_, "operation is not available to scripts: " + operation);

    std::string pluginKey;
    const bool creating = operation == "backend.CreatePlugin";
    if (write) {
        const auto index = static_cast<std::size_t>(rule->pluginArg);
        if (!args.is_array() || args.size() <= index || !args[index].is_string()) {
            raise(L_, operation + " needs a plugin name argument");
        }
        const auto pluginName = args[index].get<std::string>();
        pluginKey = normalizePluginName(pluginName);
        if (!creating) {
            if (!writable_.contains(pluginKey)) {
                raise(L_, "plugin " + pluginName + " is not writable in this run; scripts write only to the target plugin or files they create");
            }
            if (!isEditablePlugin(pluginKey)) raise(L_, "plugin " + pluginName + " is read-only");
        }
        if (summary_.writes + summary_.wouldChange >= options_.maxWrites) {
            setHalt(Halt::writeCap);
            raise(L_, haltMessage());
        }
        if (options_.dryRun) {
            ++summary_.wouldChange;
            log("[dry run] would " + operation.substr(operation.find('.') + 1) + " " + describeArgs(args));
            if (creating) {
                writable_.insert(pluginKey);
                editable_.insert(pluginKey);
            }
            return CallOutcome::dryRun;
        }
    }

    auto result = operation.starts_with("backend.")
        ? target_.invoke(std::string_view(operation).substr(8), args)
        : backend_.invoke(operation, args);
    if (!result) raise(L_, result.error().type + ": " + result.error().message);
    out = std::move(*result);
    if (write) {
        ++summary_.writes;
        bool known = false;
        for (const auto& existing : written_) known = known || lowerAscii(existing) == pluginKey;
        if (!known) written_.push_back(withExtension(args[static_cast<std::size_t>(rule->pluginArg)].get<std::string>()));
        if (creating) {
            writable_.insert(pluginKey);
            editable_.insert(pluginKey);
        }
    }
    return CallOutcome::done;
}

void LuaHost::runAll() {
    if (!options_.targetPlugin.empty()) writable_.insert(normalizePluginName(options_.targetPlugin));

    lua_newtable(L_);
    registerXe(L_);
    lua_setfield(L_, -2, "xe");
    const nlohmann::json optionsJson{
        {"targetPlugin", options_.targetPlugin},
        {"sourcePlugin", options_.sourcePlugin},
        {"formKeys", options_.formKeys},
        {"signatures", options_.signatures},
        {"dryRun", options_.dryRun},
        {"maxWrites", options_.maxWrites}};
    jsonToLua(L_, optionsJson);
    lua_setfield(L_, -2, "options");

    std::size_t count = 0;
    const char* const* chunks = preludeChunks(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::string name = "=prelude" + std::to_string(i + 1);
        if (luaL_loadbufferx(L_, chunks[i], std::strlen(chunks[i]), name.c_str(), "t") != LUA_OK) {
            lua_error(L_);
        }
        lua_pushvalue(L_, -2);
        lua_call(L_, 1, 1);
        if (i + 1 == count) {
            if (!lua_isfunction(L_, -1)) raise(L_, "the script runtime did not start");
            runRef_ = luaL_ref(L_, LUA_REGISTRYINDEX);
        } else {
            lua_pop(L_, 1);
        }
    }
    lua_pop(L_, 1);

    std::string_view source = options_.source;
    if (source.starts_with("\xEF\xBB\xBF")) source.remove_prefix(3);
    const std::string chunkName = "=" + options_.chunkName;
    if (luaL_loadbufferx(L_, source.data(), source.size(), chunkName.c_str(), "t") != LUA_OK) {
        lua_error(L_);
    }
    lua_call(L_, 0, 0);

    lua_rawgeti(L_, LUA_REGISTRYINDEX, static_cast<lua_Integer>(runRef_));
    lua_call(L_, 0, 0);
}

RunSummary LuaHost::execute() {
    summary_.dryRun = options_.dryRun;
    if (L_ == nullptr) {
        summary_.status = RunStatus::failed;
        summary_.error = "could not create the Lua state";
        return summary_;
    }
    deadline_ = std::chrono::steady_clock::now() + options_.timeLimit;
    lua_pushcfunction(L_, [](lua_State* L) {
        LuaHost::from(L).runAll();
        return 0;
    });
    if (lua_pcall(L_, 0, 0, 0) == LUA_OK) {
        summary_.status = RunStatus::completed;
        return summary_;
    }
    summary_.error = takeError();
    switch (halt_) {
        case Halt::stop: summary_.status = RunStatus::stopped; break;
        case Halt::timeout: summary_.status = RunStatus::timedOut; break;
        case Halt::writeCap: summary_.status = RunStatus::writeCapReached; break;
        case Halt::memory: summary_.status = RunStatus::outOfMemory; break;
        case Halt::none: summary_.status = RunStatus::failed; break;
    }
    if (halt_ != Halt::none) summary_.error = haltMessage();
    return summary_;
}

}
