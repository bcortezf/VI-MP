// VI:MP's client scripts (see scripts.h). The Lua side is server/src/prelude.lua, shared with the
// server; this file is the host under it: msgpack and json, natives by FiveM name, resources,
// events, exports, state bags, convars, commands, key mappings and key-value storage.
//
// Scripts come from the server. They get no `io`, no `package`, no binary chunks and only the
// clock part of `os` (FiveM's sandbox): a server must not reach a player's files.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "scripts.h"
#include "voice.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <set>

#include <math.h>
extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#include "lgrit_lib.h"  // CfxLua's vectors: lua_tovector, lua_pushvector
}

#include "main.h"
#include "prelude_lua.h"  // kPreludeLua: server/src/prelude.lua, made by CMake
#include "prelude_compat_lua.h"  // kPreludeCompatLua: server/src/prelude_compat.lua

namespace scripts {
namespace {

// proto/src/blob.rs
enum : uint8_t { KIND_HELLO_SCRIPTS = 1, KIND_EVENT = 2, KIND_FILE = 3, KIND_START = 4, KIND_STOP = 5, KIND_STATE = 6, KIND_CONVAR = 7 };
constexpr int kFromServer = 65535;  // `source` of an event from the server, as in FiveM

struct NativeDef {
    const char* name;
    uint64_t id;
    char ret;
    const char* args;
};
const NativeDef kNatives[] = {
#include "natives_fivem.inc"
};
constexpr size_t kNativeCount = sizeof kNatives / sizeof kNatives[0];

struct Vm {
    std::string name;
    lua_State* L = nullptr;
    std::map<std::string, std::string> kvp;
    bool kvpDirty = false;
};

Env g_env;
std::string g_dataDir;
std::vector<std::unique_ptr<Vm>> g_vms;
// Files that came for each resource, until (and after) it starts: resource -> path -> bytes.
std::map<std::string, std::map<std::string, std::string>> g_files;
std::map<std::string, std::string> g_convars;
// bag -> key -> packed value
std::map<std::string, std::map<std::string, std::string>> g_states;
std::map<std::string, std::string> g_commands;  // command -> resource
struct KeyMap {
    std::string cmd;  // a command, or the raw keymap's name (raw: true)
    std::string res;
    int vk = 0;
    bool raw = false;
    bool down = false;
};
std::vector<KeyMap> g_keys;
std::string g_lastError;
uint64_t g_start = GetTickCount64();

// Entities are 16-byte references in GTA VI; scripts get small numbers for them, as in FiveM.
std::vector<Entity> g_ents{Entity{}};  // 0: none
std::map<std::pair<uint64_t, uint64_t>, int> g_entIds;

int handleOf(const Entity& e) {
    if (!e.valid()) return 0;
    auto k = std::make_pair(e.a, e.b);
    auto f = g_entIds.find(k);
    if (f != g_entIds.end()) return f->second;
    int id = static_cast<int>(g_ents.size());
    g_ents.push_back(e);
    g_entIds[k] = id;
    return id;
}

Entity entityOf(lua_Integer h) {
    if (h <= 0 || h >= static_cast<lua_Integer>(g_ents.size())) return Entity{};
    return g_ents[static_cast<size_t>(h)];
}

void logLine(const std::string& s) {
    if (g_env.log) g_env.log(s.c_str());
}

void putStr(std::vector<uint8_t>& out, const std::string& s) {
    uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 0xFFFF));
    out.push_back(static_cast<uint8_t>(n & 0xFF));
    out.push_back(static_cast<uint8_t>(n >> 8));
    out.insert(out.end(), s.begin(), s.begin() + n);
}

bool takeStr(const uint8_t*& p, size_t& n, std::string& out) {
    if (n < 2) return false;
    size_t len = p[0] | (p[1] << 8);
    if (n < 2 + len) return false;
    out.assign(reinterpret_cast<const char*>(p + 2), len);
    p += 2 + len;
    n -= 2 + len;
    return true;
}

uint32_t joaat(const std::string& s) {
    uint32_t h = 0;
    for (unsigned char c : s) {
        h += static_cast<uint32_t>(tolower(c));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

// ---- msgpack (server/src/luaval.rs, the same format) ---------------------------------------------
constexpr int8_t EXT_FUNCREF = 10, EXT_VEC2 = 20;

void be(std::string& o, uint64_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; --i) o.push_back(static_cast<char>((v >> (i * 8)) & 0xFF));
}

void putLen(std::string& o, size_t n, uint8_t fix, size_t fixMax, uint8_t b16, uint8_t b32) {
    if (n <= fixMax) o.push_back(static_cast<char>(fix | n));
    else if (n <= 0xFFFF) { o.push_back(static_cast<char>(b16)); be(o, n, 2); }
    else { o.push_back(static_cast<char>(b32)); be(o, n, 4); }
}

void putExt(std::string& o, int8_t ty, const std::string& d) {
    size_t n = d.size();
    if (n == 1) o.push_back('\xd4');
    else if (n == 2) o.push_back('\xd5');
    else if (n == 4) o.push_back('\xd6');
    else if (n == 8) o.push_back('\xd7');
    else if (n == 16) o.push_back('\xd8');
    else if (n <= 0xFF) { o.push_back('\xc7'); o.push_back(static_cast<char>(n)); }
    else if (n <= 0xFFFF) { o.push_back('\xc8'); be(o, n, 2); }
    else { o.push_back('\xc9'); be(o, n, 4); }
    o.push_back(static_cast<char>(ty));
    o += d;
}

void putInt(std::string& o, int64_t i) {
    if (i >= 0 && i < 128) o.push_back(static_cast<char>(i));
    else if (i < 0 && i >= -32) o.push_back(static_cast<char>(static_cast<int8_t>(i)));
    else if (i >= 0 && i <= 0xFFFFFFFFll) { o.push_back('\xce'); be(o, static_cast<uint64_t>(i), 4); }
    else if (i < 0 && i >= INT32_MIN) { o.push_back('\xd2'); be(o, static_cast<uint32_t>(static_cast<int32_t>(i)), 4); }
    else { o.push_back('\xd3'); be(o, static_cast<uint64_t>(i), 8); }
}

// The numbers of the CfxLua vector at `idx` (a type of its own, FiveM's): how many, 2 to 4, or 5 for
// a quaternion (x, y, z, w); 0 if it is not one.
int nativeVec(lua_State* L, int idx, float c[4]) {
    if (lua_type(L, idx) != LUA_TVECTOR) return 0;
    lua_Float4 f{};
    int n = 0;
    switch (lua_tovector(L, idx, V_NOTABLE, &f)) {
    case LUA_VVECTOR2: n = 2; break;
    case LUA_VVECTOR3: n = 3; break;
    case LUA_VVECTOR4: n = 4; break;
    case LUA_VQUAT: n = 5; break;
    default: return 0;
    }
    c[0] = static_cast<float>(f.x), c[1] = static_cast<float>(f.y), c[2] = static_cast<float>(f.z), c[3] = static_cast<float>(f.w);
    return n;
}

// The vector size of the table at `idx` (its metatable's __vimp_vec), or 0.
int vecSize(lua_State* L, int idx) {
    if (!lua_getmetatable(L, idx)) return 0;
    lua_getfield(L, -1, "__vimp_vec");
    int n = lua_isinteger(L, -1) ? static_cast<int>(lua_tointeger(L, -1)) : 0;
    lua_pop(L, 2);
    return n;
}

// Is the table at idx a sequence 1..n? -1 if not.
lua_Integer seqLen(lua_State* L, int idx) {
    idx = lua_absindex(L, idx);
    lua_Integer n = static_cast<lua_Integer>(lua_rawlen(L, idx)), count = 0;
    lua_pushnil(L);
    while (lua_next(L, idx)) {
        lua_pop(L, 1);
        if (!lua_isinteger(L, -1)) { lua_pop(L, 1); return -1; }
        lua_Integer k = lua_tointeger(L, -1);
        if (k < 1 || k > n) { lua_pop(L, 1); return -1; }
        ++count;
    }
    return count == n ? n : -1;
}

void pack(lua_State* L, int idx, std::string& o, int depth) {
    if (depth > 64) luaL_error(L, "msgpack: table nested too deep (a cycle?)");
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TNIL: o.push_back('\xc0'); break;
    case LUA_TBOOLEAN: o.push_back(lua_toboolean(L, idx) ? '\xc3' : '\xc2'); break;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) putInt(o, lua_tointeger(L, idx));
        else {
            double d = lua_tonumber(L, idx);
            uint64_t b;
            memcpy(&b, &d, 8);
            o.push_back('\xcb');
            be(o, b, 8);
        }
        break;
    case LUA_TSTRING: {
        size_t n;
        const char* s = lua_tolstring(L, idx, &n);
        if (n < 32) o.push_back(static_cast<char>(0xa0 | n));
        else if (n <= 0xFF) { o.push_back('\xd9'); o.push_back(static_cast<char>(n)); }
        else if (n <= 0xFFFF) { o.push_back('\xda'); be(o, n, 2); }
        else { o.push_back('\xdb'); be(o, n, 4); }
        o.append(s, n);
        break;
    }
    case LUA_TFUNCTION: {
        lua_getglobal(L, "__vimp_reffunc");
        lua_pushvalue(L, idx);
        lua_call(L, 1, 1);
        putExt(o, EXT_FUNCREF, lua_tostring(L, -1));
        lua_pop(L, 1);
        break;
    }
    case LUA_TVECTOR: {
        float c[4];
        int n = nativeVec(L, idx, c);
        if (!n) { o.push_back('\xc0'); break; }
        putExt(o, static_cast<int8_t>(EXT_VEC2 + n - 2), std::string(reinterpret_cast<const char*>(c), 4 * (n > 4 ? 4 : n)));
        break;
    }
    case LUA_TTABLE: {
        if (int n = vecSize(L, idx)) {
            std::string d;
            for (int i = 1; i <= n; ++i) {
                lua_rawgeti(L, idx, i);
                float f = static_cast<float>(lua_tonumber(L, -1));
                lua_pop(L, 1);
                d.append(reinterpret_cast<const char*>(&f), 4);
            }
            putExt(o, static_cast<int8_t>(EXT_VEC2 + n - 2), d);
            break;
        }
        lua_getfield(L, idx, "__cfx_functionReference");
        if (lua_type(L, -1) == LUA_TSTRING) {
            putExt(o, EXT_FUNCREF, lua_tostring(L, -1));
            lua_pop(L, 1);
            break;
        }
        lua_pop(L, 1);
        lua_Integer n = seqLen(L, idx);
        if (n >= 0) {
            putLen(o, static_cast<size_t>(n), 0x90, 15, 0xdc, 0xdd);
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(L, idx, i);
                pack(L, -1, o, depth + 1);
                lua_pop(L, 1);
            }
        } else {
            size_t count = 0;
            lua_pushnil(L);
            while (lua_next(L, idx)) { lua_pop(L, 1); ++count; }
            putLen(o, count, 0x80, 15, 0xde, 0xdf);
            lua_pushnil(L);
            while (lua_next(L, idx)) {
                pack(L, -2, o, depth + 1);
                pack(L, -1, o, depth + 1);
                lua_pop(L, 1);
            }
        }
        break;
    }
    default: o.push_back('\xc0');
    }
}

struct Rd {
    const uint8_t* b;
    size_t n, i = 0;
    uint64_t get(lua_State* L, int bytes) {
        if (i + bytes > n) luaL_error(L, "msgpack: truncated");
        uint64_t v = 0;
        for (int k = 0; k < bytes; ++k) v = (v << 8) | b[i++];
        return v;
    }
    const char* take(lua_State* L, size_t k) {
        if (i + k > n) luaL_error(L, "msgpack: truncated");
        const char* p = reinterpret_cast<const char*>(b + i);
        i += k;
        return p;
    }
};

void unpackOne(lua_State* L, Rd& r, int depth);

void unpackArr(lua_State* L, Rd& r, size_t n, int depth) {
    lua_createtable(L, static_cast<int>(std::min<size_t>(n, 1024)), 0);
    for (size_t k = 1; k <= n; ++k) {
        unpackOne(L, r, depth + 1);
        lua_rawseti(L, -2, static_cast<lua_Integer>(k));
    }
}

void unpackMap(lua_State* L, Rd& r, size_t n, int depth) {
    lua_createtable(L, 0, static_cast<int>(std::min<size_t>(n, 1024)));
    for (size_t k = 0; k < n; ++k) {
        unpackOne(L, r, depth + 1);
        unpackOne(L, r, depth + 1);
        if (lua_isnil(L, -2)) lua_pop(L, 2);
        else lua_rawset(L, -3);
    }
}

void unpackExt(lua_State* L, Rd& r, size_t n) {
    int8_t ty = static_cast<int8_t>(r.get(L, 1));
    const char* d = r.take(L, n);
    if (ty == EXT_FUNCREF) {
        lua_getglobal(L, "__vimp_makeref");
        lua_pushlstring(L, d, n);
        lua_call(L, 1, 1);
        return;
    }
    if (ty == EXT_VEC2 + 3) {  // a quaternion (FiveM's number for it): x, y, z, w
        float q[4] = {};
        if (n >= 16) memcpy(q, d, 16);
        lua_Float4 f{};
        f.x = q[0], f.y = q[1], f.z = q[2], f.w = q[3];
        lua_pushvector(L, f, LUA_VQUAT);
        return;
    }
    if (ty >= EXT_VEC2 && ty <= EXT_VEC2 + 2) {
        int c = ty - EXT_VEC2 + 2;
        char fn[16];
        snprintf(fn, sizeof fn, "vector%d", c);
        lua_getglobal(L, fn);
        for (int k = 0; k < c; ++k) {
            float f = 0;
            if (static_cast<size_t>(k * 4 + 4) <= n) memcpy(&f, d + k * 4, 4);
            lua_pushnumber(L, f);
        }
        lua_call(L, c, 1);
        return;
    }
    lua_pushnil(L);
}

void unpackOne(lua_State* L, Rd& r, int depth) {
    if (depth > 64) luaL_error(L, "msgpack: nested too deep");
    luaL_checkstack(L, 4, "msgpack");
    uint8_t t = static_cast<uint8_t>(r.get(L, 1));
    if (t <= 0x7f) { lua_pushinteger(L, t); return; }
    if (t >= 0xe0) { lua_pushinteger(L, static_cast<int8_t>(t)); return; }
    if (t >= 0x80 && t <= 0x8f) { unpackMap(L, r, t & 0x0f, depth); return; }
    if (t >= 0x90 && t <= 0x9f) { unpackArr(L, r, t & 0x0f, depth); return; }
    if (t >= 0xa0 && t <= 0xbf) { size_t k = t & 0x1f; lua_pushlstring(L, r.take(L, k), k); return; }
    switch (t) {
    case 0xc0: lua_pushnil(L); return;
    case 0xc2: lua_pushboolean(L, 0); return;
    case 0xc3: lua_pushboolean(L, 1); return;
    case 0xc4: case 0xd9: { size_t k = r.get(L, 1); lua_pushlstring(L, r.take(L, k), k); return; }
    case 0xc5: case 0xda: { size_t k = r.get(L, 2); lua_pushlstring(L, r.take(L, k), k); return; }
    case 0xc6: case 0xdb: { size_t k = r.get(L, 4); lua_pushlstring(L, r.take(L, k), k); return; }
    case 0xc7: unpackExt(L, r, r.get(L, 1)); return;
    case 0xc8: unpackExt(L, r, r.get(L, 2)); return;
    case 0xc9: unpackExt(L, r, r.get(L, 4)); return;
    case 0xca: { uint32_t b = static_cast<uint32_t>(r.get(L, 4)); float f; memcpy(&f, &b, 4); lua_pushnumber(L, f); return; }
    case 0xcb: { uint64_t b = r.get(L, 8); double d; memcpy(&d, &b, 8); lua_pushnumber(L, d); return; }
    case 0xcc: lua_pushinteger(L, static_cast<lua_Integer>(r.get(L, 1))); return;
    case 0xcd: lua_pushinteger(L, static_cast<lua_Integer>(r.get(L, 2))); return;
    case 0xce: lua_pushinteger(L, static_cast<lua_Integer>(r.get(L, 4))); return;
    case 0xcf: lua_pushinteger(L, static_cast<lua_Integer>(r.get(L, 8))); return;
    case 0xd0: lua_pushinteger(L, static_cast<int8_t>(r.get(L, 1))); return;
    case 0xd1: lua_pushinteger(L, static_cast<int16_t>(r.get(L, 2))); return;
    case 0xd2: lua_pushinteger(L, static_cast<int32_t>(r.get(L, 4))); return;
    case 0xd3: lua_pushinteger(L, static_cast<int64_t>(r.get(L, 8))); return;
    case 0xd4: unpackExt(L, r, 1); return;
    case 0xd5: unpackExt(L, r, 2); return;
    case 0xd6: unpackExt(L, r, 4); return;
    case 0xd7: unpackExt(L, r, 8); return;
    case 0xd8: unpackExt(L, r, 16); return;
    case 0xdc: unpackArr(L, r, r.get(L, 2), depth); return;
    case 0xdd: unpackArr(L, r, r.get(L, 4), depth); return;
    case 0xde: unpackMap(L, r, r.get(L, 2), depth); return;
    case 0xdf: unpackMap(L, r, r.get(L, 4), depth); return;
    default: luaL_error(L, "msgpack: bad byte 0x%02x", t);
    }
}

int l_pack(lua_State* L) {
    std::string o;
    pack(L, 1, o, 0);
    lua_pushlstring(L, o.data(), o.size());
    return 1;
}

int l_pack_args(lua_State* L) {
    int n = lua_gettop(L);
    std::string o;
    putLen(o, static_cast<size_t>(n), 0x90, 15, 0xdc, 0xdd);
    for (int i = 1; i <= n; ++i) pack(L, i, o, 0);
    lua_pushlstring(L, o.data(), o.size());
    return 1;
}

int l_unpack(lua_State* L) {
    size_t n;
    const char* s = luaL_checklstring(L, 1, &n);
    if (n == 0) { lua_pushnil(L); return 1; }
    Rd r{reinterpret_cast<const uint8_t*>(s), n};
    unpackOne(L, r, 0);
    return 1;
}

int l_unpack_args(lua_State* L) {
    size_t n;
    const char* s = luaL_checklstring(L, 1, &n);
    if (n == 0) return 0;
    Rd r{reinterpret_cast<const uint8_t*>(s), n};
    uint8_t t = static_cast<uint8_t>(s[0]);
    size_t count;
    if (t >= 0x90 && t <= 0x9f) { r.i = 1; count = t & 0x0f; }
    else if (t == 0xdc) { r.i = 1; count = r.get(L, 2); }
    else if (t == 0xdd) { r.i = 1; count = r.get(L, 4); }
    else { unpackOne(L, r, 0); return 1; }
    luaL_checkstack(L, static_cast<int>(std::min<size_t>(count, 200)) + 4, "msgpack: too many arguments");
    for (size_t k = 0; k < count; ++k) unpackOne(L, r, 0);
    return static_cast<int>(count);
}

// ---- json ----------------------------------------------------------------------------------------
void jsonStr(std::string& o, const char* s, size_t n) {
    o.push_back('"');
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
        case '"': o += "\\\""; break;
        case '\\': o += "\\\\"; break;
        case '\n': o += "\\n"; break;
        case '\r': o += "\\r"; break;
        case '\t': o += "\\t"; break;
        default:
            if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
            else o.push_back(static_cast<char>(c));
        }
    }
    o.push_back('"');
}

void jsonEnc(lua_State* L, int idx, std::string& o, int depth) {
    if (depth > 64) luaL_error(L, "json: nested too deep");
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN: o += lua_toboolean(L, idx) ? "true" : "false"; return;
    case LUA_TNUMBER: {
        if (lua_isinteger(L, idx)) { o += std::to_string(lua_tointeger(L, idx)); return; }
        double d = lua_tonumber(L, idx);
        if (!std::isfinite(d)) { o += "null"; return; }
        char b[32];
        if (d == std::floor(d) && std::fabs(d) < 1e15) snprintf(b, sizeof b, "%lld", static_cast<long long>(d));
        else snprintf(b, sizeof b, "%.14g", d);
        o += b;
        return;
    }
    case LUA_TSTRING: { size_t n; const char* s = lua_tolstring(L, idx, &n); jsonStr(o, s, n); return; }
    case LUA_TVECTOR: {  // an object of its numbers, as FiveM's json writes it
        float c[4];
        int vn = nativeVec(L, idx, c);
        if (!vn) { o += "null"; return; }
        static const char* const names[4] = {"x", "y", "z", "w"};
        o.push_back('{');
        for (int k = 0; k < (vn > 4 ? 4 : vn); ++k) {
            if (k) o.push_back(',');
            o.push_back('"'), o += names[k], o += "\":";
            lua_pushnumber(L, c[k]);
            jsonEnc(L, -1, o, depth + 1);
            lua_pop(L, 1);
        }
        o.push_back('}');
        return;
    }
    case LUA_TTABLE: {
        int vn = vecSize(L, idx);
        lua_Integer n = vn ? vn : seqLen(L, idx);
        if (n > 0) {
            o.push_back('[');
            for (lua_Integer i = 1; i <= n; ++i) {
                if (i > 1) o.push_back(',');
                lua_rawgeti(L, idx, i);
                jsonEnc(L, -1, o, depth + 1);
                lua_pop(L, 1);
            }
            o.push_back(']');
            return;
        }
        if (n == 0) { o += "[]"; return; }
        o.push_back('{');
        bool first = true;
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            int kt = lua_type(L, -2);
            if (lua_type(L, -1) != LUA_TFUNCTION && (kt == LUA_TSTRING || kt == LUA_TNUMBER)) {
                if (!first) o.push_back(',');
                first = false;
                lua_pushvalue(L, -2);
                size_t kn;
                const char* ks = lua_tolstring(L, -1, &kn);
                jsonStr(o, ks, kn);
                lua_pop(L, 1);
                o.push_back(':');
                jsonEnc(L, -1, o, depth + 1);
            }
            lua_pop(L, 1);
        }
        o.push_back('}');
        return;
    }
    default: o += "null";
    }
}

struct Jd {
    const char* s;
    size_t n, i = 0;
    void ws() { while (i < n && isspace(static_cast<unsigned char>(s[i]))) ++i; }
};

bool jsonDec(lua_State* L, Jd& d, int depth) {
    if (depth > 128) return false;
    luaL_checkstack(L, 4, "json");
    d.ws();
    if (d.i >= d.n) return false;
    char c = d.s[d.i];
    if (c == '{') {
        ++d.i;
        lua_newtable(L);
        d.ws();
        if (d.i < d.n && d.s[d.i] == '}') { ++d.i; return true; }
        while (true) {
            d.ws();
            if (!jsonDec(L, d, depth + 1) || !lua_isstring(L, -1)) return false;
            d.ws();
            if (d.i >= d.n || d.s[d.i] != ':') return false;
            ++d.i;
            if (!jsonDec(L, d, depth + 1)) return false;
            lua_rawset(L, -3);
            d.ws();
            if (d.i < d.n && d.s[d.i] == ',') { ++d.i; continue; }
            if (d.i < d.n && d.s[d.i] == '}') { ++d.i; return true; }
            return false;
        }
    }
    if (c == '[') {
        ++d.i;
        lua_newtable(L);
        d.ws();
        if (d.i < d.n && d.s[d.i] == ']') { ++d.i; return true; }
        for (lua_Integer k = 1;; ++k) {
            if (!jsonDec(L, d, depth + 1)) return false;
            lua_rawseti(L, -2, k);
            d.ws();
            if (d.i < d.n && d.s[d.i] == ',') { ++d.i; continue; }
            if (d.i < d.n && d.s[d.i] == ']') { ++d.i; return true; }
            return false;
        }
    }
    if (c == '"') {
        ++d.i;
        std::string out;
        while (d.i < d.n) {
            char ch = d.s[d.i++];
            if (ch == '"') { lua_pushlstring(L, out.data(), out.size()); return true; }
            if (ch != '\\') { out.push_back(ch); continue; }
            if (d.i >= d.n) return false;
            char e = d.s[d.i++];
            switch (e) {
            case 'n': out.push_back('\n'); break;
            case 't': out.push_back('\t'); break;
            case 'r': out.push_back('\r'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'u': {
                if (d.i + 4 > d.n) return false;
                unsigned cp = static_cast<unsigned>(strtoul(std::string(d.s + d.i, 4).c_str(), nullptr, 16));
                d.i += 4;
                if (cp < 0x80) out.push_back(static_cast<char>(cp));
                else if (cp < 0x800) { out.push_back(static_cast<char>(0xC0 | (cp >> 6))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                else { out.push_back(static_cast<char>(0xE0 | (cp >> 12))); out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F))); out.push_back(static_cast<char>(0x80 | (cp & 0x3F))); }
                break;
            }
            default: out.push_back(e);
            }
        }
        return false;
    }
    if (!strncmp(d.s + d.i, "true", std::min<size_t>(4, d.n - d.i)) && d.n - d.i >= 4) { d.i += 4; lua_pushboolean(L, 1); return true; }
    if (!strncmp(d.s + d.i, "false", std::min<size_t>(5, d.n - d.i)) && d.n - d.i >= 5) { d.i += 5; lua_pushboolean(L, 0); return true; }
    if (!strncmp(d.s + d.i, "null", std::min<size_t>(4, d.n - d.i)) && d.n - d.i >= 4) { d.i += 4; lua_pushnil(L); return true; }
    size_t st = d.i;
    bool isFloat = false;
    while (d.i < d.n && (isdigit(static_cast<unsigned char>(d.s[d.i])) || strchr("+-.eE", d.s[d.i]))) {
        if (strchr(".eE", d.s[d.i])) isFloat = true;
        ++d.i;
    }
    if (st == d.i) return false;
    std::string num(d.s + st, d.i - st);
    if (isFloat) lua_pushnumber(L, strtod(num.c_str(), nullptr));
    else lua_pushinteger(L, strtoll(num.c_str(), nullptr, 10));
    return true;
}

int l_json_encode(lua_State* L) {
    std::string o;
    jsonEnc(L, 1, o, 0);
    lua_pushlstring(L, o.data(), o.size());
    return 1;
}

int l_json_decode(lua_State* L) {
    size_t n;
    const char* s = luaL_checklstring(L, 1, &n);
    Jd d{s, n};
    int top = lua_gettop(L);
    if (!jsonDec(L, d, 0)) {
        lua_settop(L, top);
        lua_pushnil(L);
    }
    return 1;
}

// ---- natives -------------------------------------------------------------------------------------
const NativeDef* findNative(const char* name) {
    auto it = std::lower_bound(kNatives, kNatives + kNativeCount, name,
                               [](const NativeDef& d, const char* n) { return strcmp(d.name, n) < 0; });
    if (it != kNatives + kNativeCount && !strcmp(it->name, name)) return it;
    return nullptr;
}

const NativeDef* findNativeById(uint64_t id) {
    static std::map<uint64_t, const NativeDef*> byId;
    if (byId.empty())
        for (size_t i = 0; i < kNativeCount; ++i) byId[kNatives[i].id] = &kNatives[i];
    auto f = byId.find(id);
    return f == byId.end() ? nullptr : f->second;
}

void push32(uint32_t v) { nativePush64(v); }
void pushF(float f) {
    uint32_t b;
    memcpy(&b, &f, 4);
    nativePush64(b);
}
void pushVec(float x, float y, float z) {
    uint64_t c0 = 0, c1 = 0;
    memcpy(&c0, &x, 4);
    memcpy(reinterpret_cast<char*>(&c0) + 4, &y, 4);
    memcpy(&c1, &z, 4);
    nativePush64(c0);
    nativePush64(c1);
}

// An int argument: integers, numbers, booleans, and strings as their hash (GTA VI takes hashes
// where GTA V took names: anim dicts, models).
uint32_t argInt(lua_State* L, int i) {
    switch (lua_type(L, i)) {
    case LUA_TBOOLEAN: return lua_toboolean(L, i) ? 1u : 0u;
    case LUA_TNUMBER: return lua_isinteger(L, i) ? static_cast<uint32_t>(lua_tointeger(L, i)) : static_cast<uint32_t>(static_cast<int64_t>(lua_tonumber(L, i)));
    case LUA_TSTRING: return joaat(lua_tostring(L, i));
    default: return 0;
    }
}

// Pushes the result of a native in Lua, by its result code.
int pushResult(lua_State* L, char ret, const uint64_t* r) {
    switch (ret) {
    case '-': return 0;
    case 'b': lua_pushboolean(L, (r[0] & 0xFF) != 0); return 1;
    case 'i': lua_pushinteger(L, static_cast<int32_t>(r[0])); return 1;
    case 'h': lua_pushinteger(L, static_cast<int32_t>(r[0])); return 1;
    case 'f': { float f; memcpy(&f, r, 4); lua_pushnumber(L, f); return 1; }
    case 'e': { Entity e; memcpy(&e, r, sizeof e); lua_pushinteger(L, handleOf(e)); return 1; }
    case 'v': {
        Vector3 v;
        memcpy(&v, r, sizeof v);
        lua_getglobal(L, "vector3");
        lua_pushnumber(L, v.x);
        lua_pushnumber(L, v.y);
        lua_pushnumber(L, v.z);
        lua_call(L, 3, 1);
        return 1;
    }
    case 's': lua_pushstring(L, reinterpret_cast<const char*>(r[0])); return 1;
    default: lua_pushinteger(L, static_cast<lua_Integer>(r[0])); return 1;
    }
}

// Calls native `d` with Lua arguments from `first` on.
int callTyped(lua_State* L, const NativeDef* d, int first) {
    nativeInit(d->id);
    int i = first;
    for (const char* a = d->args; *a; ++a) {
        switch (*a) {
        case 'i':
        case 'h': push32(argInt(L, i++)); break;
        case 'f': pushF(static_cast<float>(lua_tonumber(L, i++))); break;
        case 'b': nativePush64(lua_toboolean(L, i++) ? 1 : 0); break;
        case 'e': {
            Entity e = entityOf(lua_tointeger(L, i++));
            nativePush64(e.a);
            nativePush64(e.b);
            break;
        }
        case 'v': {
            // A vector3, or three numbers (how FiveM's GTA V natives took coordinates).
            float nv[4];
            if (nativeVec(L, i, nv) >= 3) {
                ++i;
                pushVec(nv[0], nv[1], nv[2]);
            } else if (lua_type(L, i) == LUA_TTABLE) {
                float c[3];
                for (int k = 0; k < 3; ++k) {
                    lua_rawgeti(L, i, k + 1);
                    c[k] = static_cast<float>(lua_tonumber(L, -1));
                    lua_pop(L, 1);
                }
                ++i;
                pushVec(c[0], c[1], c[2]);
            } else {
                pushVec(static_cast<float>(lua_tonumber(L, i)), static_cast<float>(lua_tonumber(L, i + 1)),
                        static_cast<float>(lua_tonumber(L, i + 2)));
                i += 3;
            }
            break;
        }
        default: {  // 'a': a raw cell; strings as a pointer to their bytes (alive while on the stack)
            uint64_t c = 0;
            switch (lua_type(L, i)) {
            case LUA_TSTRING: c = reinterpret_cast<uint64_t>(lua_tostring(L, i)); break;
            case LUA_TBOOLEAN: c = lua_toboolean(L, i) ? 1 : 0; break;
            case LUA_TNUMBER:
                if (lua_isinteger(L, i)) c = static_cast<uint64_t>(lua_tointeger(L, i));
                else { float f = static_cast<float>(lua_tonumber(L, i)); memcpy(&c, &f, 4); }
                break;
            default: break;
            }
            ++i;
            nativePush64(c);
        }
        }
    }
    return pushResult(L, d->ret, nativeCall());
}

int l_native(lua_State* L) {
    auto d = static_cast<const NativeDef*>(lua_touserdata(L, lua_upvalueindex(1)));
    return callTyped(L, d, 1);
}

// Result markers for Citizen.InvokeNative (Citizen.ResultAsInteger() and friends).
char kResInt = 'i', kResFloat = 'f', kResString = 's', kResVector = 'v', kResLong = 'a';

int l_result_marker(lua_State* L) {
    lua_pushlightuserdata(L, lua_touserdata(L, lua_upvalueindex(1)));
    return 1;
}

// Citizen.InvokeNative(id, ...): typed when the id is a known native; else every argument is a cell
// (integers, floats, booleans, strings as pointers, vectors as two cells).
int l_invoke(lua_State* L) {
    uint64_t id = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    if (const NativeDef* d = findNativeById(id)) return callTyped(L, d, 2);
    char ret = 'i';
    int top = lua_gettop(L);
    nativeInit(id);
    for (int i = 2; i <= top; ++i) {
        switch (lua_type(L, i)) {
        case LUA_TLIGHTUSERDATA: ret = *static_cast<char*>(lua_touserdata(L, i)); break;
        case LUA_TBOOLEAN: nativePush64(lua_toboolean(L, i) ? 1 : 0); break;
        case LUA_TNUMBER:
            if (lua_isinteger(L, i)) nativePush64(static_cast<uint64_t>(lua_tointeger(L, i)));
            else pushF(static_cast<float>(lua_tonumber(L, i)));
            break;
        case LUA_TSTRING: nativePush64(reinterpret_cast<uint64_t>(lua_tostring(L, i))); break;
        case LUA_TVECTOR: {
            float nv[4];
            if (nativeVec(L, i, nv) >= 3) pushVec(nv[0], nv[1], nv[2]);
            else nativePush64(0);
            break;
        }
        case LUA_TTABLE:
            if (vecSize(L, i) >= 3) {
                float c[3];
                for (int k = 0; k < 3; ++k) {
                    lua_rawgeti(L, i, k + 1);
                    c[k] = static_cast<float>(lua_tonumber(L, -1));
                    lua_pop(L, 1);
                }
                pushVec(c[0], c[1], c[2]);
            } else nativePush64(0);
            break;
        default: nativePush64(0);
        }
    }
    return pushResult(L, ret, nativeCall());
}

// ---- resources and the host functions --------------------------------------------------------------
Vm* vmOf(lua_State* L) { return static_cast<Vm*>(lua_touserdata(L, lua_upvalueindex(1))); }

Vm* findVm(const std::string& name) {
    for (auto& v : g_vms)
        if (v->name == name) return v.get();
    return nullptr;
}

void reportError(const std::string& res, const std::string& e) {
    g_lastError = "[" + res + "] " + e;
    logLine("script error: " + g_lastError);
}

// Calls global `fn` of `vm` with the arguments `push` puts on the stack; errors are reported.
template <typename F>
bool callIn(Vm* vm, const char* fn, F push, int nres = 0) {
    lua_State* L = vm->L;
    lua_getglobal(L, fn);
    if (!lua_isfunction(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    int n = push(L);
    if (lua_pcall(L, n, nres, 0) != LUA_OK) {
        reportError(vm->name, lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
        lua_pop(L, 1);
        return false;
    }
    return true;
}

void dispatch(const std::string& name, const std::string& payload, int src, bool net, const char* invoker) {
    // Snapshot: a handler may start or stop resources.
    std::vector<Vm*> vms;
    for (auto& v : g_vms) vms.push_back(v.get());
    for (Vm* vm : vms) {
        callIn(vm, "__vimp_dispatch", [&](lua_State* L) {
            lua_pushlstring(L, name.data(), name.size());
            lua_pushlstring(L, payload.data(), payload.size());
            if (src) lua_pushinteger(L, src); else lua_pushnil(L);
            lua_pushboolean(L, net);
            if (invoker) lua_pushstring(L, invoker); else lua_pushnil(L);
            return 5;
        });
    }
}

std::string packOneString(const std::string& s) {
    std::string o;
    o.push_back('\x91');
    if (s.size() < 32) o.push_back(static_cast<char>(0xa0 | s.size()));
    else { o.push_back('\xda'); be(o, s.size(), 2); }
    o += s;
    return o;
}

void stateChanged(const std::string& bag, const std::string& key, const std::string& value, bool replicated) {
    std::vector<Vm*> vms;
    for (auto& v : g_vms) vms.push_back(v.get());
    for (Vm* vm : vms) {
        callIn(vm, "__vimp_statechange", [&](lua_State* L) {
            lua_pushlstring(L, bag.data(), bag.size());
            lua_pushlstring(L, key.data(), key.size());
            lua_pushlstring(L, value.data(), value.size());
            lua_pushboolean(L, replicated);
            return 4;
        });
    }
}

void setState(const std::string& bag, const std::string& key, const std::string& value, bool replicated) {
    if (value == "\xc0") g_states[bag].erase(key);
    else g_states[bag][key] = value;
    stateChanged(bag, key, value, replicated);
}

void runCommand(const std::string& line) {
    std::string l = line;
    while (!l.empty() && (l[0] == '/' || l[0] == ' ')) l.erase(0, 1);
    std::string cmd = l.substr(0, l.find(' '));
    std::transform(cmd.begin(), cmd.end(), cmd.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    auto f = g_commands.find(cmd);
    if (f == g_commands.end()) return;
    if (Vm* vm = findVm(f->second)) {
        callIn(vm, "__vimp_command", [&](lua_State* L) {
            lua_pushstring(L, cmd.c_str());
            lua_pushinteger(L, 0);
            lua_pushstring(L, l.c_str());
            return 3;
        });
    }
}

// FiveM's keyboard names (RegisterKeyMapping's last argument) to virtual keys.
int vkOf(std::string k) {
    std::transform(k.begin(), k.end(), k.begin(), [](unsigned char c) { return static_cast<char>(toupper(c)); });
    if (k.size() == 1 && ((k[0] >= 'A' && k[0] <= 'Z') || (k[0] >= '0' && k[0] <= '9'))) return k[0];
    if (k.size() >= 2 && k[0] == 'F' && isdigit(static_cast<unsigned char>(k[1]))) {
        int n = atoi(k.c_str() + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (k.rfind("NUMPAD", 0) == 0 && k.size() == 7 && isdigit(static_cast<unsigned char>(k[6]))) return VK_NUMPAD0 + (k[6] - '0');
    static const std::map<std::string, int> names = {
        {"LMENU", VK_LMENU}, {"RMENU", VK_RMENU}, {"LCONTROL", VK_LCONTROL}, {"RCONTROL", VK_RCONTROL},
        {"LSHIFT", VK_LSHIFT}, {"RSHIFT", VK_RSHIFT}, {"TAB", VK_TAB}, {"CAPITAL", VK_CAPITAL},
        {"SPACE", VK_SPACE}, {"RETURN", VK_RETURN}, {"ESCAPE", VK_ESCAPE}, {"BACK", VK_BACK},
        {"INSERT", VK_INSERT}, {"DELETE", VK_DELETE}, {"HOME", VK_HOME}, {"END", VK_END},
        {"PAGEUP", VK_PRIOR}, {"PAGEDOWN", VK_NEXT}, {"UP", VK_UP}, {"DOWN", VK_DOWN},
        {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}, {"MULTIPLY", VK_MULTIPLY}, {"ADD", VK_ADD},
        {"SUBTRACT", VK_SUBTRACT}, {"DECIMAL", VK_DECIMAL}, {"DIVIDE", VK_DIVIDE}, {"GRAVE", VK_OEM_3},
        {"MINUS", VK_OEM_MINUS}, {"EQUALS", VK_OEM_PLUS}, {"PLUS", VK_OEM_PLUS}, {"LBRACKET", VK_OEM_4},
        {"RBRACKET", VK_OEM_6}, {"SEMICOLON", VK_OEM_1}, {"APOSTROPHE", VK_OEM_7}, {"COMMA", VK_OEM_COMMA},
        {"PERIOD", VK_OEM_PERIOD}, {"SLASH", VK_OEM_2}, {"BACKSLASH", VK_OEM_5}, {"NUMLOCK", VK_NUMLOCK},
        {"SCROLL", VK_SCROLL}, {"PAUSE", VK_PAUSE}, {"CAPSLOCK", VK_CAPITAL}, {"LALT", VK_LMENU},
        {"RALT", VK_RMENU}, {"LCTRL", VK_LCONTROL}, {"RCTRL", VK_RCONTROL},
    };
    auto f = names.find(k);
    return f == names.end() ? 0 : f->second;
}

std::string kvpPath(const Vm* vm) { return g_dataDir + "vimp-kvp-" + vm->name + ".txt"; }

void kvpLoad(Vm* vm) {
    FILE* f = fopen(kvpPath(vm).c_str(), "rb");
    if (!f) return;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) all.append(buf, n);
    fclose(f);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(all.data());
    size_t left = all.size();
    std::string k, v;
    while (takeStr(p, left, k) && takeStr(p, left, v)) vm->kvp[k] = v;
}

void kvpSave(Vm* vm) {
    std::vector<uint8_t> out;
    for (auto& kv : vm->kvp) {
        putStr(out, kv.first);
        putStr(out, kv.second);
    }
    if (FILE* f = fopen(kvpPath(vm).c_str(), "wb")) {
        fwrite(out.data(), 1, out.size(), f);
        fclose(f);
    }
    vm->kvpDirty = false;
}

int h_resource_name(lua_State* L) { lua_pushstring(L, vmOf(L)->name.c_str()); return 1; }
int h_is_server(lua_State* L) { lua_pushboolean(L, 0); return 1; }
int h_now(lua_State* L) { lua_pushinteger(L, static_cast<lua_Integer>(GetTickCount64() - g_start)); return 1; }
int h_print(lua_State* L) { logLine("[" + vmOf(L)->name + "] " + luaL_checkstring(L, 1)); return 0; }
int h_error(lua_State* L) { reportError(vmOf(L)->name, luaL_checkstring(L, 1)); return 0; }

int h_trigger_local(lua_State* L) {
    size_t n;
    const char* p = luaL_checklstring(L, 2, &n);
    dispatch(luaL_checkstring(L, 1), std::string(p, n), 0, false, vmOf(L)->name.c_str());
    return 0;
}

int h_trigger_server(lua_State* L) {
    size_t n;
    const char* p = luaL_checklstring(L, 2, &n);
    std::vector<uint8_t> body;
    putStr(body, luaL_checkstring(L, 1));
    body.insert(body.end(), p, p + n);
    if (g_env.sendBlob) g_env.sendBlob(KIND_EVENT, body);
    return 0;
}

// Runs global `fn` of resource `target` with (s1, payload, s3) and returns its packed result.
int callOther(lua_State* L, const char* fn, const std::string& target, const std::string& a, const std::string& payload, const std::string& c) {
    Vm* other = findVm(target);
    if (!other) return luaL_error(L, "no such resource %s", target.c_str());
    lua_State* O = other->L;
    lua_getglobal(O, fn);
    lua_pushlstring(O, a.data(), a.size());
    lua_pushlstring(O, payload.data(), payload.size());
    lua_pushlstring(O, c.data(), c.size());
    if (lua_pcall(O, 3, 1, 0) != LUA_OK) {
        std::string e = lua_tostring(O, -1) ? lua_tostring(O, -1) : "?";
        lua_pop(O, 1);
        return luaL_error(L, "%s", e.c_str());
    }
    size_t n;
    const char* r = lua_tolstring(O, -1, &n);
    std::string out(r ? r : "", r ? n : 0);
    lua_pop(O, 1);
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

int h_call_export(lua_State* L) {
    size_t n;
    const char* p = luaL_checklstring(L, 3, &n);
    return callOther(L, "__vimp_export", luaL_checkstring(L, 1), luaL_checkstring(L, 2), std::string(p, n), vmOf(L)->name);
}

int h_call_ref(lua_State* L) {
    std::string ref = luaL_checkstring(L, 1);
    size_t n;
    const char* p = luaL_checklstring(L, 2, &n);
    size_t colon = ref.rfind(':');
    if (colon == std::string::npos) return luaL_error(L, "bad function reference");
    // __vimp_callref takes (id, payload): the third argument is ignored.
    return callOther(L, "__vimp_callref", ref.substr(0, colon), ref.substr(colon + 1), std::string(p, n), "");
}

int h_register_command(lua_State* L) { g_commands[luaL_checkstring(L, 1)] = vmOf(L)->name; return 0; }
int h_execute(lua_State* L) { runCommand(luaL_checkstring(L, 1)); return 0; }

int h_get_convar(lua_State* L) {
    auto f = g_convars.find(luaL_checkstring(L, 1));
    if (f == g_convars.end()) lua_pushnil(L);
    else lua_pushstring(L, f->second.c_str());
    return 1;
}

int h_set_convar(lua_State*) { return 0; }  // clients cannot set convars

int h_state_get(lua_State* L) {
    auto b = g_states.find(luaL_checkstring(L, 1));
    if (b == g_states.end()) { lua_pushnil(L); return 1; }
    auto k = b->second.find(luaL_checkstring(L, 2));
    if (k == b->second.end()) { lua_pushnil(L); return 1; }
    lua_pushlstring(L, k->second.data(), k->second.size());
    return 1;
}

// A client may set its own player bag; replicated keys go to the server, which tells the others.
int h_state_set(lua_State* L) {
    std::string bag = luaL_checkstring(L, 1), key = luaL_checkstring(L, 2);
    size_t n;
    const char* p = luaL_checklstring(L, 3, &n);
    bool rep = lua_toboolean(L, 4);
    std::string value(p, n);
    int me = g_env.myServerId ? g_env.myServerId() : -1;
    if (rep && bag == "player:" + std::to_string(me) && g_env.sendBlob) {
        std::vector<uint8_t> body;
        putStr(body, bag);
        putStr(body, key);
        body.insert(body.end(), value.begin(), value.end());
        g_env.sendBlob(KIND_STATE, body);
    }
    setState(bag, key, value, rep);
    return 0;
}

int h_players(lua_State* L) {
    lua_newtable(L);
    if (!g_env.remotes) return 1;
    int i = 1;
    for (auto& r : g_env.remotes()) {
        lua_pushinteger(L, r.id);
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int h_player_name(lua_State* L) {
    lua_Integer id = luaL_checkinteger(L, 1);
    if (g_env.myServerId && id == g_env.myServerId()) {
        lua_pushstring(L, g_env.myName ? g_env.myName().c_str() : "");
        return 1;
    }
    if (g_env.remotes)
        for (auto& r : g_env.remotes())
            if (r.id == id) { lua_pushstring(L, r.name.c_str()); return 1; }
    lua_pushnil(L);
    return 1;
}

int h_player_ped(lua_State* L) {
    lua_Integer id = luaL_checkinteger(L, 1);
    if (g_env.remotes)
        for (auto& r : g_env.remotes())
            if (r.id == id && r.ped.valid()) { lua_pushinteger(L, handleOf(r.ped)); return 1; }
    lua_pushnil(L);
    return 1;
}

int h_native(lua_State* L) {
    const NativeDef* d = findNative(luaL_checkstring(L, 1));
    if (!d) { lua_pushnil(L); return 1; }
    lua_pushlightuserdata(L, const_cast<NativeDef*>(d));
    lua_pushcclosure(L, l_native, 1);
    return 1;
}

int h_load_file(lua_State* L) {
    auto r = g_files.find(luaL_checkstring(L, 1));
    if (r == g_files.end()) { lua_pushnil(L); return 1; }
    auto f = r->second.find(luaL_checkstring(L, 2));
    if (f == r->second.end()) { lua_pushnil(L); return 1; }
    lua_pushlstring(L, f->second.data(), f->second.size());
    return 1;
}

int h_resource_state(lua_State* L) {
    std::string n = luaL_checkstring(L, 1);
    lua_pushstring(L, findVm(n) ? "started" : (g_files.count(n) ? "stopped" : "missing"));
    return 1;
}

int h_resource_path(lua_State* L) { lua_pushstring(L, ""); return 1; }

int h_resources(lua_State* L) {
    lua_newtable(L);
    int i = 1;
    for (auto& v : g_vms) {
        lua_pushstring(L, v->name.c_str());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int h_joaat(lua_State* L) { lua_pushinteger(L, static_cast<int32_t>(joaat(luaL_checkstring(L, 1)))); return 1; }
int h_my_server_id(lua_State* L) { lua_pushinteger(L, g_env.myServerId ? g_env.myServerId() : -1); return 1; }

// ---- voice: what the prelude's Mumble functions keep, handed over (server/src/prelude.lua) ----
// The keys of a set-like table field ({[k] = true}) as numbers.
template <typename T> std::vector<T> keysOf(lua_State* L, int t, const char* field) {
    std::vector<T> v;
    lua_getfield(L, t, field);
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_isnumber(L, -2) && lua_toboolean(L, -1)) v.push_back(static_cast<T>(lua_tointeger(L, -2)));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return v;
}

int h_voice(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    voice::Scripted& s = voice::scripted();
    s.active = true;
    lua_getfield(L, 1, "channel");
    s.channel = static_cast<int32_t>(lua_tointeger(L, -1));
    lua_getfield(L, 1, "proximity");
    s.proximity = static_cast<float>(lua_tonumber(L, -1));
    lua_getfield(L, 1, "muted");
    s.muted = lua_toboolean(L, -1) != 0;
    lua_getfield(L, 1, "target");
    lua_Integer target = lua_tointeger(L, -1);
    lua_pop(L, 4);
    s.listens = keysOf<int32_t>(L, 1, "listens");
    s.hasTarget = false;
    s.targetChannels.clear();
    s.targetPlayers.clear();
    if (target != 0) {
        lua_getfield(L, 1, "targets");
        if (lua_istable(L, -1)) {
            lua_rawgeti(L, -1, target);
            if (lua_istable(L, -1)) {
                int t = lua_gettop(L);
                s.hasTarget = true;
                s.targetChannels = keysOf<int32_t>(L, t, "channels");
                s.targetPlayers = keysOf<uint16_t>(L, t, "players");
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
    s.overrides.clear();
    lua_getfield(L, 1, "overrides");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            if (lua_isnumber(L, -2) && lua_isnumber(L, -1) && lua_tonumber(L, -1) >= 0)
                s.overrides[static_cast<uint16_t>(lua_tointeger(L, -2))] = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    s.radio.clear();
    for (uint16_t id : keysOf<uint16_t>(L, 1, "submixes")) s.radio.insert(id);
    return 0;
}
int h_voice_ptt(lua_State*) {
    voice::scripted().pttUntil = GetTickCount64() + 150;
    return 0;
}
int h_voice_talking(lua_State* L) {
    lua_pushboolean(L, voice::talkingFn && voice::talkingFn(static_cast<int>(luaL_checkinteger(L, 1))));
    return 1;
}

int h_key_mapping(lua_State* L) {
    std::string cmd = luaL_checkstring(L, 1), mapper = luaL_checkstring(L, 2), key = luaL_checkstring(L, 3);
    std::transform(mapper.begin(), mapper.end(), mapper.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    if (mapper != "keyboard") return 0;  // pads and mice: not yet
    int vk = vkOf(key);
    if (!vk) {
        logLine("[" + vmOf(L)->name + "] RegisterKeyMapping: unknown key " + key + " for " + cmd);
        return 0;
    }
    g_keys.push_back(KeyMap{cmd, vmOf(L)->name, vk, false, false});
    return 0;
}

int h_raw_keymap(lua_State* L) {
    int vk = static_cast<int>(luaL_checkinteger(L, 2));
    if (vk) g_keys.push_back(KeyMap{luaL_checkstring(L, 1), vmOf(L)->name, vk, true, false});
    return 0;
}

int h_kvp_get(lua_State* L) {
    Vm* vm = vmOf(L);
    auto f = vm->kvp.find(luaL_checkstring(L, 1));
    if (f == vm->kvp.end()) lua_pushnil(L);
    else lua_pushlstring(L, f->second.data(), f->second.size());
    return 1;
}

int h_kvp_set(lua_State* L) {
    Vm* vm = vmOf(L);
    if (lua_isnil(L, 2)) vm->kvp.erase(luaL_checkstring(L, 1));
    else vm->kvp[luaL_checkstring(L, 1)] = luaL_checkstring(L, 2);
    vm->kvpDirty = true;
    return 0;
}

// ---- interaction prompts and 3D text (AddInteractionPrompt, DrawPrompt3D, DrawText3D) -------------------
// The game's UI_PROMPT natives register prompts but draw nothing, so VI:MP draws them in its overlay (ui.h).
// A prompt is anchored to a place, an entity or a player; ui.h projects it, draws the nearest to the middle of
// the screen as the one that takes the key, and calls promptPressed.
struct PromptRec {
    std::string res;
    int kind = 0;             // 0 a place, 1 an entity, 2 a player (server id)
    Vector3 at{};             // the place, or the offset from the entity or player
    Entity ent{};
    int player = 0;
    std::string key, text;
    int vk = 0;
    float distance = 2.0f, range = 10.0f;
    bool pressed = false;     // pressed since the last tick: IsInteractionPromptJustPressed
};
std::map<int, PromptRec> g_prompts;
int g_nextPrompt = 1;
std::vector<std::pair<std::string, Prompt>> g_frameDraws;  // (resource, what it drew this tick)
std::vector<int> g_pressQueue;

// A vector3 (CfxLua's), or a table {x, y, z} / {x = , y = , z = }.
bool readVec(lua_State* L, int idx, Vector3& out) {
    float nv[4];
    if (nativeVec(L, idx, nv) >= 3) { out.x = nv[0]; out.y = nv[1]; out.z = nv[2]; return true; }
    if (lua_type(L, idx) != LUA_TTABLE) return false;
    float c[3];
    for (int k = 0; k < 3; ++k) {
        if (lua_getfield(L, idx, k == 0 ? "x" : (k == 1 ? "y" : "z")) != LUA_TNUMBER) {
            lua_pop(L, 1);
            lua_rawgeti(L, idx, k + 1);
        }
        if (!lua_isnumber(L, -1)) { lua_pop(L, 1); return false; }
        c[k] = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
    }
    out.x = c[0]; out.y = c[1]; out.z = c[2];
    return true;
}

// GET_ENTITY_COORDS; false for no entity (or one that is gone: the game answers zeros).
bool entityPos(const Entity& e, Vector3& out) {
    static const NativeDef* gec = findNative("GetEntityCoords");
    if (!e.valid() || !gec) return false;
    nativeInit(gec->id);
    nativePush64(e.a);
    nativePush64(e.b);
    nativePush64(0);
    memcpy(&out, nativeCall(), sizeof out);
    return out.x != 0 || out.y != 0 || out.z != 0;
}

bool playerPos(int id, Vector3& out) {
    if (g_env.myServerId && id == g_env.myServerId()) {
        static const NativeDef* me = findNative("PlayerPedId");
        if (!me) return false;
        nativeInit(me->id);
        Entity e;
        memcpy(&e, nativeCall(), sizeof e);
        return entityPos(e, out);
    }
    if (g_env.remotes)
        for (auto& r : g_env.remotes())
            if (r.id == id) return entityPos(r.ped, out);
    return false;
}

// AddInteractionPrompt({ coords | entity | player, offset, key, text, distance, range }) -> id
int h_prompt_add(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    PromptRec p;
    p.res = vmOf(L)->name;
    if (lua_getfield(L, 1, "coords"); !lua_isnil(L, -1)) {
        if (!readVec(L, lua_gettop(L), p.at)) return luaL_error(L, "AddInteractionPrompt: coords is not a vector3");
        p.kind = 0;
    } else if (lua_getfield(L, 1, "entity"); !lua_isnil(L, -1)) {
        p.kind = 1;
        p.ent = entityOf(lua_tointeger(L, -1));
        if (!p.ent.valid()) return luaL_error(L, "AddInteractionPrompt: no such entity");
    } else if (lua_getfield(L, 1, "player"); !lua_isnil(L, -1)) {
        p.kind = 2;
        p.player = static_cast<int>(lua_tointeger(L, -1));
    } else {
        return luaL_error(L, "AddInteractionPrompt: give coords, entity or player");
    }
    lua_settop(L, 1);
    if (p.kind != 0 && lua_getfield(L, 1, "offset") != LUA_TNIL) readVec(L, 2, p.at);
    lua_settop(L, 1);
    lua_getfield(L, 1, "key");
    p.key = lua_isstring(L, -1) ? lua_tostring(L, -1) : "F";
    lua_getfield(L, 1, "text");
    p.text = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
    lua_getfield(L, 1, "distance");
    if (lua_isnumber(L, -1)) p.distance = static_cast<float>(lua_tonumber(L, -1));
    lua_getfield(L, 1, "range");
    if (lua_isnumber(L, -1)) p.range = static_cast<float>(lua_tonumber(L, -1));
    p.range = std::max(p.range, p.distance);
    p.vk = vkOf(p.key);
    if (!p.vk) return luaL_error(L, "AddInteractionPrompt: unknown key %s", p.key.c_str());
    int id = g_nextPrompt++;
    g_prompts[id] = p;
    lua_pushinteger(L, id);
    return 1;
}

// A prompt of the calling resource (another's is not its to change).
PromptRec* ownPrompt(lua_State* L, int idx) {
    auto f = g_prompts.find(static_cast<int>(luaL_checkinteger(L, idx)));
    return f != g_prompts.end() && f->second.res == vmOf(L)->name ? &f->second : nullptr;
}

int h_prompt_remove(lua_State* L) {
    if (ownPrompt(L, 1)) g_prompts.erase(static_cast<int>(lua_tointeger(L, 1)));
    return 0;
}

int h_prompt_text(lua_State* L) {
    if (PromptRec* p = ownPrompt(L, 1)) p->text = luaL_checkstring(L, 2);
    return 0;
}

int h_prompt_pressed(lua_State* L) {
    PromptRec* p = ownPrompt(L, 1);
    lua_pushboolean(L, p && p->pressed);
    return 1;
}

// DrawPrompt3D / DrawText3D: (x, y, z, key, text), for this tick only.
int h_draw3d(lua_State* L) {
    Prompt d;
    d.pos.x = static_cast<float>(luaL_checknumber(L, 1));
    d.pos.y = static_cast<float>(luaL_checknumber(L, 2));
    d.pos.z = static_cast<float>(luaL_checknumber(L, 3));
    d.key = luaL_optstring(L, 4, "");
    d.text = luaL_optstring(L, 5, "");
    if (g_frameDraws.size() < 256) g_frameDraws.push_back({vmOf(L)->name, d});
    return 0;
}

// Presses ui.h reported, at the start of a tick: the flag, onPress (in the prompt's resource) and the event.
void runPromptPresses() {
    for (auto& [id, p] : g_prompts) p.pressed = false;
    std::vector<int> q;
    q.swap(g_pressQueue);
    for (int id : q) {
        auto f = g_prompts.find(id);
        if (f == g_prompts.end()) continue;
        f->second.pressed = true;
        std::string res = f->second.res;
        if (Vm* vm = findVm(res))
            callIn(vm, "__vimp_prompt", [&](lua_State* L) {
                lua_pushinteger(L, id);
                return 1;
            });
        std::string args("\x91");
        putInt(args, id);
        dispatch("vimp:promptPressed", args, 0, false, res.c_str());
    }
}

// `load` without binary chunks: a server must not hand players bytecode.
int l_load_text(lua_State* L) {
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

void sandbox(lua_State* L) {
    luaL_requiref(L, LUA_GNAME, luaopen_base, 1);
    luaL_requiref(L, LUA_COLIBNAME, luaopen_coroutine, 1);
    luaL_requiref(L, LUA_TABLIBNAME, luaopen_table, 1);
    luaL_requiref(L, LUA_STRLIBNAME, luaopen_string, 1);
    luaL_requiref(L, LUA_MATHLIBNAME, luaopen_math, 1);
    luaL_requiref(L, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    luaL_requiref(L, LUA_DBLIBNAME, luaopen_debug, 1);
    luaL_requiref(L, LUA_OSLIBNAME, luaopen_os, 1);
    lua_pop(L, 8);
    // os: the clock only.
    lua_getglobal(L, "os");
    for (const char* k : {"execute", "exit", "getenv", "remove", "rename", "tmpname", "setlocale"}) {
        lua_pushnil(L);
        lua_setfield(L, -2, k);
    }
    lua_pop(L, 1);
    for (const char* k : {"dofile", "loadfile"}) {
        lua_pushnil(L);
        lua_setglobal(L, k);
    }
    lua_getglobal(L, "load");
    lua_pushcclosure(L, l_load_text, 1);
    lua_setglobal(L, "load");
}

void stopResource(const std::string& name);

bool startResource(const std::string& name, const std::vector<std::string>& scriptsList) {
    // A START of a resource that runs replaces it (the server's restart): the old state is closed
    // first, with its threads, handlers, commands and key mappings, and the new files run.
    if (findVm(name)) stopResource(name);
    logLine("scripts: starting " + name);
    auto vm = std::make_unique<Vm>();
    vm->name = name;
    lua_State* L = luaL_newstate();
    vm->L = L;
    Vm* raw = vm.get();
    sandbox(L);
    // msgpack, json
    lua_newtable(L);
    lua_pushcfunction(L, l_pack); lua_setfield(L, -2, "pack");
    lua_pushcfunction(L, l_unpack); lua_setfield(L, -2, "unpack");
    lua_pushcfunction(L, l_pack_args); lua_setfield(L, -2, "pack_args");
    lua_pushcfunction(L, l_unpack_args); lua_setfield(L, -2, "unpack_args");
    lua_setglobal(L, "msgpack");
    lua_newtable(L);
    lua_pushcfunction(L, l_json_encode); lua_setfield(L, -2, "encode");
    lua_pushcfunction(L, l_json_decode); lua_setfield(L, -2, "decode");
    lua_setglobal(L, "json");
    // __host
    const std::pair<const char*, lua_CFunction> fns[] = {
        {"resource_name", h_resource_name}, {"is_server", h_is_server}, {"now", h_now}, {"print", h_print},
        {"error", h_error}, {"trigger_local", h_trigger_local}, {"trigger_server", h_trigger_server},
        {"call_export", h_call_export}, {"call_ref", h_call_ref}, {"register_command", h_register_command},
        {"execute", h_execute}, {"get_convar", h_get_convar}, {"set_convar", h_set_convar},
        {"state_get", h_state_get}, {"state_set", h_state_set}, {"players", h_players},
        {"player_name", h_player_name}, {"player_ped", h_player_ped}, {"native", h_native},
        {"load_file", h_load_file}, {"resource_state", h_resource_state}, {"resource_path", h_resource_path},
        {"resources", h_resources}, {"joaat", h_joaat}, {"my_server_id", h_my_server_id},
        {"voice", h_voice}, {"voice_ptt", h_voice_ptt}, {"voice_talking", h_voice_talking},
        {"key_mapping", h_key_mapping}, {"raw_keymap", h_raw_keymap}, {"kvp_get", h_kvp_get}, {"kvp_set", h_kvp_set},
        {"prompt_add", h_prompt_add}, {"prompt_remove", h_prompt_remove}, {"prompt_text", h_prompt_text},
        {"prompt_pressed", h_prompt_pressed}, {"draw3d", h_draw3d},
    };
    lua_newtable(L);
    for (auto& f : fns) {
        lua_pushlightuserdata(L, raw);
        lua_pushcclosure(L, f.second, 1);
        lua_setfield(L, -2, f.first);
    }
    lua_pushvalue(L, -1);
    int hostRef = luaL_ref(L, LUA_REGISTRYINDEX);  // the prelude takes __host away; the second layer gets it again
    lua_setglobal(L, "__host");
    if (luaL_loadbuffer(L, kPreludeLua, strlen(kPreludeLua), "@vimp/prelude.lua") != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        reportError(name, std::string("prelude: ") + (lua_tostring(L, -1) ? lua_tostring(L, -1) : "?"));
        lua_close(L);
        return false;
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, hostRef);
    lua_setglobal(L, "__host");
    luaL_unref(L, LUA_REGISTRYINDEX, hostRef);
    if (luaL_loadbuffer(L, kPreludeCompatLua, strlen(kPreludeCompatLua), "@vimp/prelude_compat.lua") != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        reportError(name, std::string("prelude_compat: ") + (lua_tostring(L, -1) ? lua_tostring(L, -1) : "?"));
        lua_close(L);
        return false;
    }
    // Citizen.InvokeNative and its result markers.
    lua_getglobal(L, "Citizen");
    lua_pushcfunction(L, l_invoke);
    lua_setfield(L, -2, "InvokeNative");
    const std::pair<const char*, char*> markers[] = {{"ResultAsInteger", &kResInt}, {"ResultAsFloat", &kResFloat},
                                                     {"ResultAsString", &kResString}, {"ResultAsVector", &kResVector},
                                                     {"ResultAsLong", &kResLong}};
    for (auto& m : markers) {
        lua_pushlightuserdata(L, m.second);
        lua_pushcclosure(L, l_result_marker, 1);
        lua_setfield(L, -2, m.first);
    }
    lua_pop(L, 1);
    kvpLoad(raw);
    g_vms.push_back(std::move(vm));
    const auto& files = g_files[name];
    for (const auto& path : scriptsList) {
        auto f = files.find(path);
        if (f == files.end()) {
            reportError(name, path + ": not received");
            continue;
        }
        std::string chunkName = "@" + name + "/" + path;
        // Through the prelude: FiveM's `hash` literals become numbers first.
        lua_getglobal(L, "__vimp_load");
        lua_pushlstring(L, f->second.data(), f->second.size());
        lua_pushstring(L, chunkName.c_str());
        if (lua_pcall(L, 2, 2, 0) != LUA_OK || lua_isnil(L, -2)) {
            reportError(name, lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
            lua_pop(L, 2);
            continue;
        }
        lua_pop(L, 1);  // the error slot (nil)
        // Run it as a thread, so its top level may Wait (as on the server).
        lua_getglobal(L, "CreateThread");
        lua_insert(L, -2);
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
            reportError(name, lua_tostring(L, -1) ? lua_tostring(L, -1) : "?");
            lua_pop(L, 1);
        }
    }
    logLine("scripts: started " + name + " (" + std::to_string(scriptsList.size()) + " scripts)");
    std::string arg = packOneString(name);
    dispatch("onClientResourceStart", arg, 0, false, name.c_str());
    dispatch("onResourceStart", arg, 0, false, name.c_str());
    return true;
}

void stopResource(const std::string& name) {
    auto it = std::find_if(g_vms.begin(), g_vms.end(), [&](auto& v) { return v->name == name; });
    if (it == g_vms.end()) return;
    std::string arg = packOneString(name);
    dispatch("onClientResourceStop", arg, 0, false, name.c_str());
    dispatch("onResourceStop", arg, 0, false, name.c_str());
    it = std::find_if(g_vms.begin(), g_vms.end(), [&](auto& v) { return v->name == name; });
    if (it == g_vms.end()) return;
    if ((*it)->kvpDirty) kvpSave(it->get());
    lua_close((*it)->L);
    g_vms.erase(it);
    for (auto c = g_commands.begin(); c != g_commands.end();) c = c->second == name ? g_commands.erase(c) : std::next(c);
    g_keys.erase(std::remove_if(g_keys.begin(), g_keys.end(), [&](const KeyMap& k) { return k.res == name; }), g_keys.end());
    for (auto p = g_prompts.begin(); p != g_prompts.end();) p = p->second.res == name ? g_prompts.erase(p) : std::next(p);
    g_frameDraws.erase(std::remove_if(g_frameDraws.begin(), g_frameDraws.end(), [&](const auto& d) { return d.first == name; }),
                       g_frameDraws.end());
    logLine("scripts: stopped " + name);
}

bool gameFocused() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

}  // namespace

void init(const Env& env, const std::string& dataDir) {
    g_env = env;
    g_dataDir = dataDir;
}

void onBlob(uint8_t kind, const std::vector<uint8_t>& body) {
    const uint8_t* p = body.data();
    size_t n = body.size();
    switch (kind) {
    case KIND_FILE: {
        std::string res, path;
        if (takeStr(p, n, res) && takeStr(p, n, path)) g_files[res][path] = std::string(reinterpret_cast<const char*>(p), n);
        break;
    }
    case KIND_START: {
        std::string res, s;
        std::vector<std::string> list;
        if (!takeStr(p, n, res)) break;
        while (n && takeStr(p, n, s)) list.push_back(s);
        if (!startResource(res, list)) logLine("scripts: could not start " + res);
        break;
    }
    case KIND_STOP: {
        std::string res(reinterpret_cast<const char*>(p), n);
        stopResource(res);
        // A restart sends the files again; a file the new version dropped must not linger.
        g_files.erase(res);
        break;
    }
    case KIND_EVENT: {
        std::string name;
        if (takeStr(p, n, name)) dispatch(name, std::string(reinterpret_cast<const char*>(p), n), kFromServer, true, nullptr);
        break;
    }
    case KIND_STATE: {
        std::string bag, key;
        if (takeStr(p, n, bag) && takeStr(p, n, key)) setState(bag, key, std::string(reinterpret_cast<const char*>(p), n), true);
        break;
    }
    case KIND_CONVAR: {
        std::string name, value;
        if (takeStr(p, n, name) && takeStr(p, n, value)) g_convars[name] = value;
        break;
    }
    default: break;
    }
}

void tick() {
    // What DrawPrompt3D and DrawText3D drew last tick has been shown; this tick draws again.
    g_frameDraws.clear();
    if (g_vms.empty()) return;
    runPromptPresses();
    bool focused = gameFocused();
    for (size_t i = 0; i < g_keys.size(); ++i) {
        KeyMap k = g_keys[i];
        bool down = focused && (GetAsyncKeyState(k.vk) & 0x8000) != 0;
        if (down == k.down) continue;
        g_keys[i].down = down;
        if (k.raw) {
            if (Vm* vm = findVm(k.res))
                callIn(vm, "__vimp_rawkey", [&](lua_State* L) {
                    lua_pushstring(L, k.cmd.c_str());
                    lua_pushboolean(L, down);
                    return 2;
                });
        } else if (!k.cmd.empty() && k.cmd[0] == '+') {
            runCommand(down ? k.cmd : "-" + k.cmd.substr(1));
        } else if (down) {
            runCommand(k.cmd);
        }
    }
    std::vector<Vm*> vms;
    for (auto& v : g_vms) vms.push_back(v.get());
    for (Vm* vm : vms) callIn(vm, "__vimp_tick", [](lua_State*) { return 0; });
    static uint64_t lastSave = 0;
    if (GetTickCount64() - lastSave > 5000) {
        lastSave = GetTickCount64();
        for (auto& v : g_vms)
            if (v->kvpDirty) kvpSave(v.get());
    }
}

void reset() {
    while (!g_vms.empty()) stopResource(g_vms.back()->name);
    g_files.clear();
    g_convars.clear();
    g_states.clear();
}

size_t running() { return g_vms.size(); }

std::vector<Prompt> prompts() {
    std::vector<Prompt> out;
    for (auto& [id, p] : g_prompts) {
        Prompt o;
        o.id = id;
        bool ok = true;
        if (p.kind == 0) o.pos = p.at;
        else {
            ok = p.kind == 1 ? entityPos(p.ent, o.pos) : playerPos(p.player, o.pos);
            o.pos.x += p.at.x;
            o.pos.y += p.at.y;
            o.pos.z += p.at.z;
        }
        if (!ok) continue;
        o.key = p.key;
        o.text = p.text;
        o.vk = p.vk;
        o.distance = p.distance;
        o.range = p.range;
        out.push_back(o);
    }
    for (auto& d : g_frameDraws) out.push_back(d.second);
    return out;
}

void promptPressed(int id) {
    if (g_prompts.count(id) && g_pressQueue.size() < 16) g_pressQueue.push_back(id);
}
std::string lastError() { return g_lastError; }

}  // namespace scripts
