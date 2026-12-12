#include "LuaHost.hpp"

#include <cstdlib>
#include <cstring>
#include <exception>

namespace fo4ide::script {
namespace {

constexpr int kHookInterval = 1000;
constexpr int kMaxJsonDepth = 32;

void* luaAllocator(void* ud, void* ptr, std::size_t osize, std::size_t nsize) {
    return static_cast<LuaHost*>(ud)->allocate(ptr, ptr == nullptr ? 0 : osize, nsize);
}

void countHook(lua_State* L, lua_Debug*) {
    auto& host = LuaHost::from(L);
    host.poll();
    if (host.halt() != Halt::none) raise(L, host.haltMessage());
}

int guardedPcall(lua_State* L) {
    luaL_checkany(L, 1);
    const int status = lua_pcall(L, lua_gettop(L) - 1, LUA_MULTRET, 0);
    auto& host = LuaHost::from(L);
    if (host.halt() != Halt::none) raise(L, host.haltMessage());
    if (status != LUA_OK) {
        lua_pushboolean(L, 0);
        lua_insert(L, -2);
        return 2;
    }
    lua_pushboolean(L, 1);
    lua_insert(L, 1);
    return lua_gettop(L);
}

void openLibrary(lua_State* L, const char* name, lua_CFunction opener) {
    luaL_requiref(L, name, opener, 1);
    lua_pop(L, 1);
}

void clearGlobal(lua_State* L, const char* name) {
    lua_pushnil(L);
    lua_setglobal(L, name);
}

}

void raise(lua_State* L, const std::string& message) {
    lua_pushlstring(L, message.data(), message.size());
    lua_error(L);
    std::abort();
}

std::string lowerAscii(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string sanitizeUtf8(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t length = 0;
        if (lead < 0x80) length = 1;
        else if (lead >= 0xC2 && lead <= 0xDF) length = 2;
        else if (lead >= 0xE0 && lead <= 0xEF) length = 3;
        else if (lead >= 0xF0 && lead <= 0xF4) length = 4;
        bool valid = length != 0 && i + length <= text.size();
        for (std::size_t k = 1; valid && k < length; ++k) {
            valid = (static_cast<unsigned char>(text[i + k]) & 0xC0) == 0x80;
        }
        if (valid && length == 3) {
            const auto second = static_cast<unsigned char>(text[i + 1]);
            valid = !(lead == 0xE0 && second < 0xA0) && !(lead == 0xED && second > 0x9F);
        }
        if (valid && length == 4) {
            const auto second = static_cast<unsigned char>(text[i + 1]);
            valid = !(lead == 0xF0 && second < 0x90) && !(lead == 0xF4 && second > 0x8F);
        }
        if (valid) {
            out.append(text.substr(i, length));
            i += length;
        } else {
            out.push_back('?');
            ++i;
        }
    }
    return out;
}

void jsonToLua(lua_State* L, const nlohmann::json& value, int depth) {
    if (depth > kMaxJsonDepth) raise(L, "JSON value is nested too deeply");
    luaL_checkstack(L, 4, "json");
    switch (value.type()) {
        case nlohmann::json::value_t::null:
        case nlohmann::json::value_t::discarded:
            lua_pushnil(L);
            return;
        case nlohmann::json::value_t::boolean:
            lua_pushboolean(L, value.get<bool>() ? 1 : 0);
            return;
        case nlohmann::json::value_t::number_integer:
            lua_pushinteger(L, static_cast<lua_Integer>(value.get<long long>()));
            return;
        case nlohmann::json::value_t::number_unsigned:
            lua_pushinteger(L, static_cast<lua_Integer>(value.get<unsigned long long>()));
            return;
        case nlohmann::json::value_t::number_float:
            lua_pushnumber(L, static_cast<lua_Number>(value.get<double>()));
            return;
        case nlohmann::json::value_t::string: {
            const auto& text = value.get_ref<const std::string&>();
            lua_pushlstring(L, text.data(), text.size());
            return;
        }
        case nlohmann::json::value_t::array: {
            lua_createtable(L, static_cast<int>(value.size()), 0);
            lua_Integer index = 1;
            for (const auto& item : value) {
                jsonToLua(L, item, depth + 1);
                lua_rawseti(L, -2, index++);
            }
            return;
        }
        case nlohmann::json::value_t::object: {
            lua_createtable(L, 0, static_cast<int>(value.size()));
            for (auto it = value.begin(); it != value.end(); ++it) {
                jsonToLua(L, it.value(), depth + 1);
                lua_setfield(L, -2, it.key().c_str());
            }
            return;
        }
        case nlohmann::json::value_t::binary:
            lua_pushnil(L);
            return;
    }
    lua_pushnil(L);
}

nlohmann::json luaToJson(lua_State* L, int index, int depth) {
    if (depth > kMaxJsonDepth) raise(L, "table is nested too deeply to send");
    index = lua_absindex(L, index);
    switch (lua_type(L, index)) {
        case LUA_TNIL:
            return nullptr;
        case LUA_TBOOLEAN:
            return lua_toboolean(L, index) != 0;
        case LUA_TNUMBER:
            if (lua_isinteger(L, index)) return static_cast<long long>(lua_tointeger(L, index));
            return static_cast<double>(lua_tonumber(L, index));
        case LUA_TSTRING: {
            std::size_t length = 0;
            const char* text = lua_tolstring(L, index, &length);
            return std::string(text, length);
        }
        case LUA_TTABLE: {
            luaL_checkstack(L, 4, "json");
            const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
            lua_Integer entries = 0;
            bool isArray = true;
            lua_pushnil(L);
            while (lua_next(L, index) != 0) {
                ++entries;
                if (!lua_isinteger(L, -2) || lua_tointeger(L, -2) < 1 || lua_tointeger(L, -2) > count) {
                    isArray = false;
                }
                lua_pop(L, 1);
            }
            if (entries != count) isArray = false;
            if (isArray) {
                auto out = nlohmann::json::array();
                for (lua_Integer i = 1; i <= count; ++i) {
                    lua_rawgeti(L, index, i);
                    out.push_back(luaToJson(L, -1, depth + 1));
                    lua_pop(L, 1);
                }
                return out;
            }
            auto out = nlohmann::json::object();
            lua_pushnil(L);
            while (lua_next(L, index) != 0) {
                if (lua_type(L, -2) != LUA_TSTRING) raise(L, "table keys sent to the editor must be strings");
                std::size_t length = 0;
                const char* key = lua_tolstring(L, -2, &length);
                out[std::string(key, length)] = luaToJson(L, -1, depth + 1);
                lua_pop(L, 1);
            }
            return out;
        }
        case LUA_TLIGHTUSERDATA:
            if (lua_touserdata(L, index) == nullptr) return nullptr;
            raise(L, "a userdata value cannot be sent to the editor");
        default:
            raise(L, std::string("a ") + luaL_typename(L, index) + " value cannot be sent to the editor");
    }
}

void openSandbox(lua_State* L) {
    openLibrary(L, LUA_GNAME, luaopen_base);
    openLibrary(L, LUA_TABLIBNAME, luaopen_table);
    openLibrary(L, LUA_STRLIBNAME, luaopen_string);
    openLibrary(L, LUA_MATHLIBNAME, luaopen_math);
    openLibrary(L, LUA_UTF8LIBNAME, luaopen_utf8);
    for (const char* name : {"load", "loadfile", "dofile", "collectgarbage", "xpcall", "warn", "print"}) {
        clearGlobal(L, name);
    }
    lua_pushcfunction(L, guardedPcall);
    lua_setglobal(L, "pcall");
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
}

void installHook(lua_State* L) {
    lua_sethook(L, countHook, LUA_MASKCOUNT, kHookInterval);
}

LuaHost::LuaHost(plugin::IPluginBackend& backend, const RunOptions& options, const RunHooks& hooks)
    : backend_(backend), target_(backend, "backend"), options_(options), hooks_(hooks) {
    L_ = lua_newstate(luaAllocator, this);
    if (L_ == nullptr) return;
    *static_cast<LuaHost**>(lua_getextraspace(L_)) = this;
    openSandbox(L_);
    installHook(L_);
}

LuaHost::~LuaHost() {
    if (L_ != nullptr) lua_close(L_);
}

LuaHost& LuaHost::from(lua_State* L) noexcept {
    return **static_cast<LuaHost**>(lua_getextraspace(L));
}

void* LuaHost::allocate(void* ptr, std::size_t oldSize, std::size_t newSize) noexcept {
    if (newSize == 0) {
        usedBytes_ -= oldSize;
        std::free(ptr);
        return nullptr;
    }
    if (newSize > oldSize && usedBytes_ - oldSize + newSize > options_.memoryLimit) {
        if (halt_ == Halt::none) halt_ = Halt::memory;
        return nullptr;
    }
    void* grown = std::realloc(ptr, newSize);
    if (grown == nullptr) {
        if (newSize <= oldSize) return ptr;
        if (halt_ == Halt::none) halt_ = Halt::memory;
        return nullptr;
    }
    usedBytes_ = usedBytes_ - oldSize + newSize;
    return grown;
}

void LuaHost::poll() noexcept {
    if (halt_ != Halt::none) return;
    if (hooks_.stop != nullptr && hooks_.stop->load(std::memory_order_relaxed)) {
        halt_ = Halt::stop;
        return;
    }
    if (std::chrono::steady_clock::now() >= deadline_) halt_ = Halt::timeout;
}

void LuaHost::setHalt(Halt reason) noexcept {
    if (halt_ == Halt::none) halt_ = reason;
}

std::string LuaHost::haltMessage() const {
    switch (halt_) {
        case Halt::stop: return "script stopped";
        case Halt::timeout: return "script time limit reached";
        case Halt::writeCap:
            return "write limit of " + std::to_string(options_.maxWrites) + " reached";
        case Halt::memory: return "script memory limit reached";
        case Halt::none: break;
    }
    return "script halted";
}

void LuaHost::log(std::string_view text) const {
    if (hooks_.log) hooks_.log(sanitizeUtf8(text));
}

void LuaHost::progress(std::size_t done, std::size_t total, std::string_view text) const {
    if (hooks_.progress) hooks_.progress(done, total, text);
}

std::string LuaHost::takeError() {
    std::string message = "script error";
    if (lua_type(L_, -1) == LUA_TSTRING) {
        std::size_t length = 0;
        const char* text = lua_tolstring(L_, -1, &length);
        message.assign(text, length);
    }
    lua_pop(L_, 1);
    return message;
}

}
