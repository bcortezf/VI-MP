// The libraries of a client script's Lua state (script_sandbox.h).
#include "script_sandbox.h"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <initializer_list>

namespace script_sandbox {
namespace {

// `load` that reads text only, whatever mode the caller asks for.
int loadText(lua_State* L) {
    int n = lua_gettop(L);
    lua_pushvalue(L, lua_upvalueindex(1));  // the original load
    lua_pushvalue(L, 1);
    if (n >= 2) lua_pushvalue(L, 2); else lua_pushnil(L);
    lua_pushstring(L, "t");
    int args = 3;
    if (n >= 4) {
        lua_pushvalue(L, 4);
        args = 4;
    }
    lua_call(L, args, LUA_MULTRET);
    return lua_gettop(L) - n;
}

// Replaces global table `lib` with a new table holding only `keep` of its fields.
void keepOnly(lua_State* L, const char* lib, std::initializer_list<const char*> keep) {
    lua_getglobal(L, lib);
    lua_newtable(L);
    if (lua_istable(L, -2)) {
        for (const char* k : keep) {
            lua_getfield(L, -2, k);
            lua_setfield(L, -2, k);
        }
    }
    lua_setglobal(L, lib);
    lua_pop(L, 1);
    // The copy in package.loaded (luaL_requiref put it there) goes too: nothing may reach the original.
    lua_getfield(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
    if (lua_istable(L, -1)) {
        lua_getglobal(L, lib);
        lua_setfield(L, -2, lib);
    }
    lua_pop(L, 1);
}

}  // namespace

void open(lua_State* L) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_COLIBNAME, luaopen_coroutine, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    luaL_requiref(L, LUA_DBLIBNAME, luaopen_debug, 1);
    luaL_requiref(L, LUA_OSLIBNAME, luaopen_os, 1);
    lua_pop(L, 8);
    keepOnly(L, LUA_OSLIBNAME, {"clock", "date", "time", "difftime"});
    keepOnly(L, LUA_DBLIBNAME, {"traceback"});  // the prelude's error reports use it
    // string.dump only makes binary chunks, which load refuses; it goes as well. The strings' own
    // metatable points at the same table, so this covers ("").dump too.
    lua_getglobal(L, LUA_STRLIBNAME);
    lua_pushnil(L);
    lua_setfield(L, -2, "dump");
    lua_pop(L, 1);
    for (const char* k : {"dofile", "loadfile", "require", "package", "io", "ffi", "loadstring"}) {
        lua_pushnil(L);
        lua_setglobal(L, k);
    }
    lua_getglobal(L, "load");
    lua_pushcclosure(L, loadText, 1);
    lua_setglobal(L, "load");
}

}  // namespace script_sandbox
